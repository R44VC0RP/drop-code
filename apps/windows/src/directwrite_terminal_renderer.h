#pragma once

#include "ghostty_terminal.h"

#include <d2d1.h>
#include <dwrite.h>
#include <windows.h>
#include <wrl/client.h>

class DirectWriteTerminalRenderer final {
public:
    explicit DirectWriteTerminalRenderer(HWND window);

    DirectWriteTerminalRenderer(const DirectWriteTerminalRenderer&) = delete;
    DirectWriteTerminalRenderer& operator=(const DirectWriteTerminalRenderer&) = delete;

    [[nodiscard]] bool draw(const TerminalRenderFrame& frame);
    void resize() noexcept;

    [[nodiscard]] int cellWidthPixels() const noexcept;
    [[nodiscard]] int cellHeightPixels() const noexcept;
    [[nodiscard]] float cellPitchWidthPixels() const noexcept;
    [[nodiscard]] float cellPitchHeightPixels() const noexcept;

private:
    void createRenderTarget();
    [[nodiscard]] D2D1_COLOR_F convertColor(GhosttyColorRgb color) const noexcept;

    HWND window_;
    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> writeFactory_;
    std::wstring nerdFontFamily_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> textFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> boldTextFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> italicTextFormat_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    float cellWidthDips_ = 8.0F;
    float cellHeightDips_ = 18.0F;
};
