#include "directwrite_terminal_renderer.h"

#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

void requireSucceeded(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        throw std::runtime_error(operation);
    }
}

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        text.data(),
        static_cast<int>(text.size()),
        nullptr,
        0);
    if (length <= 0) {
        return L"?";
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        text.data(),
        static_cast<int>(text.size()),
        result.data(),
        length);
    return result;
}

D2D1_COLOR_F systemColor(int colorIndex) {
    const COLORREF color = GetSysColor(colorIndex);
    return D2D1::ColorF(
        GetRValue(color) / 255.0F,
        GetGValue(color) / 255.0F,
        GetBValue(color) / 255.0F,
        1.0F);
}

} // namespace

namespace {

// Preferred families in order, then any legacy or current Nerd Font family.
constexpr const wchar_t* preferredFontFamilies[] = {
    L"JetBrainsMono NF",
    L"JetBrainsMono NFM",
    L"JetBrainsMono Nerd Font",
    L"JetBrainsMonoNL Nerd Font",
    L"CaskaydiaCove NF",
    L"CaskaydiaCove NFM",
    L"CaskaydiaCove Nerd Font",
    L"Hack NF",
    L"Hack NFM",
    L"Hack Nerd Font",
    L"FiraCode NF",
    L"FiraCode NFM",
    L"FiraCode Nerd Font",
    L"MesloLGM NF",
    L"MesloLGM NFM",
    L"MesloLGM Nerd Font",
};

bool isNerdFontFamilyName(const std::wstring& name) {
    return name.find(L"Nerd Font") != std::wstring::npos ||
           name.ends_with(L" NF") || name.ends_with(L" NFM");
}

std::wstring resolveTerminalFontFamily(IDWriteFactory* factory) {
    // Explicit override wins: DROPCODE_FONT=<exact family name>.
    char envValue[128]{};
    if (GetEnvironmentVariableA("DROPCODE_FONT", envValue, sizeof(envValue)) > 0) {
        wchar_t wide[128]{};
        const int len = MultiByteToWideChar(
            CP_UTF8, 0, envValue, -1, wide, 128);
        if (len > 1) return std::wstring(wide);
    }

    Microsoft::WRL::ComPtr<IDWriteFontCollection> collection;
    if (FAILED(factory->GetSystemFontCollection(&collection))) {
        return L"Cascadia Mono";
    }

    std::wstring firstNerdFont;
    for (UINT32 i = 0; i < collection->GetFontFamilyCount(); ++i) {
        Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
        if (FAILED(collection->GetFontFamily(i, &family))) continue;
        Microsoft::WRL::ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(family->GetFamilyNames(names.GetAddressOf()))) continue;
        UINT32 length = 0;
        if (FAILED(names->GetStringLength(0, &length)) || length == 0) continue;
        std::wstring name(length + 1, L'\0');
        if (FAILED(names->GetString(0, name.data(), length + 1))) continue;
        name.resize(length);

        for (const wchar_t* preferred : preferredFontFamilies) {
            if (_wcsicmp(name.c_str(), preferred) == 0) return name;
        }
        if (firstNerdFont.empty() && isNerdFontFamilyName(name)) {
            firstNerdFont = name;
        }
    }
    return !firstNerdFont.empty() ? firstNerdFont : std::wstring(L"Cascadia Mono");
}

std::wstring resolveNerdFontFamily(IDWriteFactory* factory) {
    Microsoft::WRL::ComPtr<IDWriteFontCollection> collection;
    if (FAILED(factory->GetSystemFontCollection(&collection))) {
        return {};
    }
    for (UINT32 i = 0; i < collection->GetFontFamilyCount(); ++i) {
        Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
        if (FAILED(collection->GetFontFamily(i, &family))) continue;
        Microsoft::WRL::ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(family->GetFamilyNames(names.GetAddressOf()))) continue;
        UINT32 length = 0;
        if (FAILED(names->GetStringLength(0, &length)) || length == 0) continue;
        std::wstring name(length + 1, L'\0');
        if (FAILED(names->GetString(0, name.data(), length + 1))) continue;
        name.resize(length);
        for (const wchar_t* preferred : preferredFontFamilies) {
            if (_wcsicmp(name.c_str(), preferred) == 0) return name;
        }
    }
    for (UINT32 i = 0; i < collection->GetFontFamilyCount(); ++i) {
        Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
        if (FAILED(collection->GetFontFamily(i, &family))) continue;
        Microsoft::WRL::ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(family->GetFamilyNames(names.GetAddressOf()))) continue;
        UINT32 length = 0;
        if (FAILED(names->GetStringLength(0, &length)) || length == 0) continue;
        std::wstring name(length + 1, L'\0');
        if (FAILED(names->GetString(0, name.data(), length + 1))) continue;
        name.resize(length);
        if (isNerdFontFamilyName(name)) return name;
    }
    return {};
}

bool isSymbolCodepoint(std::uint32_t codepoint) {
    // Nerd Fonts PUA plus common symbol/emoji blocks used by TUI icons.
    return (codepoint >= 0xE000 && codepoint <= 0xF8FF) ||
           (codepoint >= 0x1F300 && codepoint <= 0x1FBFF) ||
           (codepoint >= 0x2600 && codepoint <= 0x27BF);
}

std::pair<std::uint32_t, UINT32> decodeCodepoint(
    std::wstring_view text,
    UINT32 offset) {
    const auto first = static_cast<std::uint32_t>(text[offset]);
    if (first < 0xD800 || first > 0xDBFF || offset + 1 >= text.size()) {
        return {first, 1};
    }
    const auto second = static_cast<std::uint32_t>(text[offset + 1]);
    if (second < 0xDC00 || second > 0xDFFF) return {first, 1};
    return {
        0x10000 + ((first - 0xD800) << 10) + (second - 0xDC00),
        2};
}

} // namespace

DirectWriteTerminalRenderer::DirectWriteTerminalRenderer(HWND window)
    : window_(window) {
    requireSucceeded(
        D2D1CreateFactory(
            D2D1_FACTORY_TYPE_SINGLE_THREADED,
            d2dFactory_.GetAddressOf()),
        "DropCode: failed to create Direct2D factory");
    requireSucceeded(
        DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(writeFactory_.GetAddressOf())),
        "DropCode: failed to create DirectWrite factory");

    const std::wstring fontFamily = resolveTerminalFontFamily(writeFactory_.Get());
    nerdFontFamily_ = resolveNerdFontFamily(writeFactory_.Get());
    if (!nerdFontFamily_.empty()) {
        char tempPath[MAX_PATH]{};
        if (GetTempPathA(MAX_PATH, tempPath) != 0) {
            if (FILE* f = nullptr;
                fopen_s(&f, (std::string(tempPath) + "dropcode.log").c_str(), "a") == 0 && f) {
                fprintf(f, "fonts: primary='%ls' nerd='%ls'\n",
                        fontFamily.c_str(), nerdFontFamily_.c_str());
                fclose(f);
            }
        }
    }

    requireSucceeded(
        writeFactory_->CreateTextFormat(
            fontFamily.c_str(),
            nullptr,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            14.0F,
            L"en-us",
            textFormat_.GetAddressOf()),
        "DropCode: failed to create DirectWrite text format");
    requireSucceeded(
        writeFactory_->CreateTextFormat(
            fontFamily.c_str(),
            nullptr,
            DWRITE_FONT_WEIGHT_BOLD,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            14.0F,
            L"en-us",
            boldTextFormat_.GetAddressOf()),
        "DropCode: failed to create bold DirectWrite text format");
    requireSucceeded(
        writeFactory_->CreateTextFormat(
            fontFamily.c_str(),
            nullptr,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_ITALIC,
            DWRITE_FONT_STRETCH_NORMAL,
            14.0F,
            L"en-us",
            italicTextFormat_.GetAddressOf()),
        "DropCode: failed to create italic DirectWrite text format");

    Microsoft::WRL::ComPtr<IDWriteTextLayout> measurement;
    // Measure ten glyphs and divide: identical to a single-glyph advance for
    // a monospace font, but immune to per-call metric rounding.
    requireSucceeded(
        writeFactory_->CreateTextLayout(
            L"MMMMMMMMMM",
            10,
            textFormat_.Get(),
            1000.0F,
            100.0F,
            measurement.GetAddressOf()),
        "DropCode: failed to measure terminal font");
    DWRITE_TEXT_METRICS metrics{};
    requireSucceeded(
        measurement->GetMetrics(&metrics),
        "DropCode: failed to read terminal font metrics");
    cellWidthDips_ = metrics.widthIncludingTrailingWhitespace / 10.0F;
    // Exact fractional line pitch: rounding up here accumulates into
    // visible gaps between rows.
    cellHeightDips_ = metrics.height;
}

bool DirectWriteTerminalRenderer::draw(const TerminalRenderFrame& frame) {
    if (frame.clean) {
        return false;
    }
    createRenderTarget();
    renderTarget_->BeginDraw();
    renderTarget_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    renderTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    if (frame.fullRedraw) {
        renderTarget_->Clear(convertColor(frame.background));
    } else {
        // Partial redraw: erase each dirty row strip so removed text and
        // the previous cursor position disappear, then draw its cells.
        brush_->SetColor(convertColor(frame.background));
        const float stripWidth = renderTarget_->GetSize().width;
        for (const std::uint16_t row : frame.dirtyRows) {
            renderTarget_->FillRectangle(
                D2D1::RectF(
                    0.0F,
                    row * cellHeightDips_,
                    stripWidth,
                    (row + 1) * cellHeightDips_),
                brush_.Get());
        }
    }

    // Group backgrounds and decorations, but place text by terminal cell.
    // Shaping a whole row collapses empty cells and lets font advances drift
    // away from the fixed grid used for cursor and mouse hit testing.
    constexpr float decorationThicknessScale = 12.0F;
    const float decorationThickness =
        (std::max)(1.0F, cellHeightDips_ / decorationThicknessScale);
    float dpiX = 96.0F;
    float dpiY = 96.0F;
    renderTarget_->GetDpi(&dpiX, &dpiY);
    const float horizontalOverlap = 96.0F / dpiX;
    const float verticalOverlap = 96.0F / dpiY;
    std::size_t i = 0;
    while (i < frame.cells.size()) {
        const TerminalRenderCell& first = frame.cells[i];
        const UINT32 startColumn = first.column;
        UINT32 endColumn = first.column;
        std::size_t j = i;
        while (j < frame.cells.size()) {
            const TerminalRenderCell& cell = frame.cells[j];
            if (cell.row != first.row || cell.column != endColumn) break;
            const bool sameStyle =
                cell.foreground.r == first.foreground.r &&
                cell.foreground.g == first.foreground.g &&
                cell.foreground.b == first.foreground.b &&
                cell.background.r == first.background.r &&
                cell.background.g == first.background.g &&
                cell.background.b == first.background.b &&
                cell.bold == first.bold &&
                cell.italic == first.italic &&
                cell.faint == first.faint &&
                cell.inverse == first.inverse &&
                cell.selected == first.selected &&
                cell.underline == first.underline &&
                cell.strikethrough == first.strikethrough;
            if (j != i && !sameStyle) break;
            ++endColumn;
            ++j;
        }

        const float left = startColumn * cellWidthDips_;
        const float top = first.row * cellHeightDips_;
        const float width =
            static_cast<float>(endColumn - startColumn) * cellWidthDips_;
        const D2D1_RECT_F bounds =
            D2D1::RectF(left, top, left + width, top + cellHeightDips_);
        const D2D1_RECT_F backgroundBounds = D2D1::RectF(
            bounds.left,
            bounds.top,
            bounds.right + horizontalOverlap,
            bounds.bottom + verticalOverlap);

        GhosttyColorRgb fg = first.foreground;
        GhosttyColorRgb bg = first.background;
        if (first.inverse) {
            std::swap(fg, bg);
        }
        const D2D1_COLOR_F backgroundColor = first.selected
            ? systemColor(COLOR_HIGHLIGHT)
            : convertColor(bg);
        brush_->SetColor(backgroundColor);
        renderTarget_->FillRectangle(backgroundBounds, brush_.Get());

        D2D1_COLOR_F foregroundColor = first.selected
            ? systemColor(COLOR_HIGHLIGHTTEXT)
            : convertColor(fg);
        if (first.faint && !first.selected) foregroundColor.a *= 0.5F;
        brush_->SetColor(foregroundColor);

        IDWriteTextFormat* format = textFormat_.Get();
        if (first.bold) {
            format = boldTextFormat_.Get();
        } else if (first.italic) {
            format = italicTextFormat_.Get();
        }

        for (std::size_t cellIndex = i; cellIndex < j; ++cellIndex) {
            const std::wstring cellText = utf8ToWide(frame.cells[cellIndex].text);
            if (cellText.empty()) continue;
            const float cellLeft = frame.cells[cellIndex].column * cellWidthDips_;
            Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
            requireSucceeded(
                writeFactory_->CreateTextLayout(
                    cellText.data(),
                    static_cast<UINT32>(cellText.size()),
                    format,
                    cellWidthDips_,
                    cellHeightDips_,
                    layout.GetAddressOf()),
                "DropCode: failed to create text layout");

            // Route Private Use Area / icon codepoints to the detected
            // Nerd Font; DirectWrite will not fall back for PUA on its own.
            if (!nerdFontFamily_.empty()) {
                UINT32 rangeStart = 0;
                const UINT32 length = static_cast<UINT32>(cellText.size());
                while (rangeStart < length) {
                    const auto [codepoint, codeUnitCount] =
                        decodeCodepoint(cellText, rangeStart);
                    if (!isSymbolCodepoint(codepoint)) {
                        rangeStart += codeUnitCount;
                        continue;
                    }
                    UINT32 rangeEnd = rangeStart + codeUnitCount;
                    while (rangeEnd < length) {
                        const auto [nextCodepoint, nextCodeUnitCount] =
                            decodeCodepoint(cellText, rangeEnd);
                        if (!isSymbolCodepoint(nextCodepoint)) break;
                        rangeEnd += nextCodeUnitCount;
                    }
                    layout->SetFontFamilyName(
                        nerdFontFamily_.c_str(),
                        DWRITE_TEXT_RANGE{rangeStart, rangeEnd - rangeStart});
                    rangeStart = rangeEnd;
                }
            }

            renderTarget_->DrawTextLayout(
                D2D1::Point2F(cellLeft, top),
                layout.Get(),
                brush_.Get(),
                D2D1_DRAW_TEXT_OPTIONS_NONE);
        }

        if (first.underline) {
            renderTarget_->FillRectangle(
                D2D1::RectF(
                    left,
                    top + cellHeightDips_ - decorationThickness * 1.5F,
                    left + width,
                    top + cellHeightDips_ - decorationThickness * 0.5F),
                brush_.Get());
        }
        if (first.strikethrough) {
            const float middle = top + cellHeightDips_ * 0.5F;
            renderTarget_->FillRectangle(
                D2D1::RectF(
                    left,
                    middle - decorationThickness * 0.5F,
                    left + width,
                    middle + decorationThickness * 0.5F),
                brush_.Get());
        }
        i = j;
    }

    if (frame.cursor.visible && frame.cursor.viewport_has_value) {
        const float left = frame.cursor.viewport_x * cellWidthDips_;
        const float top = frame.cursor.viewport_y * cellHeightDips_;
        brush_->SetColor(convertColor(frame.foreground));
        renderTarget_->FillRectangle(
            D2D1::RectF(
                left,
                top + cellHeightDips_ - 2.0F,
                left + cellWidthDips_,
                top + cellHeightDips_),
            brush_.Get());
    }

    const HRESULT result = renderTarget_->EndDraw();
    if (result == D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        renderTarget_.Reset();
        return true;
    } else {
        requireSucceeded(result, "DropCode: Direct2D frame rendering failed");
    }
    return false;
}

void DirectWriteTerminalRenderer::resize() noexcept {
    if (renderTarget_ == nullptr) {
        return;
    }
    RECT clientArea{};
    if (GetClientRect(window_, &clientArea) != FALSE) {
        renderTarget_->Resize(D2D1::SizeU(
            static_cast<UINT32>(clientArea.right - clientArea.left),
            static_cast<UINT32>(clientArea.bottom - clientArea.top)));
    }
}

int DirectWriteTerminalRenderer::cellWidthPixels() const noexcept {
    const UINT dpi = GetDpiForWindow(window_);
    return static_cast<int>(std::ceil(cellWidthDips_ * dpi / 96.0F));
}

int DirectWriteTerminalRenderer::cellHeightPixels() const noexcept {
    const UINT dpi = GetDpiForWindow(window_);
    return static_cast<int>(std::ceil(cellHeightDips_ * dpi / 96.0F));
}

float DirectWriteTerminalRenderer::cellPitchWidthPixels() const noexcept {
    const UINT dpi = GetDpiForWindow(window_);
    return cellWidthDips_ * static_cast<float>(dpi) / 96.0F;
}

float DirectWriteTerminalRenderer::cellPitchHeightPixels() const noexcept {
    const UINT dpi = GetDpiForWindow(window_);
    return cellHeightDips_ * static_cast<float>(dpi) / 96.0F;
}

void DirectWriteTerminalRenderer::createRenderTarget() {
    if (renderTarget_ != nullptr) {
        return;
    }
    RECT clientArea{};
    GetClientRect(window_, &clientArea);
    const float dpi = static_cast<float>(GetDpiForWindow(window_));
    requireSucceeded(
        d2dFactory_->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(),
                dpi,
                dpi),
            D2D1::HwndRenderTargetProperties(
                window_,
                D2D1::SizeU(
                    static_cast<UINT32>(clientArea.right - clientArea.left),
                    static_cast<UINT32>(clientArea.bottom - clientArea.top))),
            renderTarget_.GetAddressOf()),
        "DropCode: failed to create Direct2D render target");
    requireSucceeded(
        renderTarget_->CreateSolidColorBrush(
            D2D1::ColorF(D2D1::ColorF::White),
            brush_.GetAddressOf()),
        "DropCode: failed to create Direct2D brush");
}

D2D1_COLOR_F DirectWriteTerminalRenderer::convertColor(
    GhosttyColorRgb color) const noexcept {
    return D2D1::ColorF(
        color.r / 255.0F,
        color.g / 255.0F,
        color.b / 255.0F,
        1.0F);
}
