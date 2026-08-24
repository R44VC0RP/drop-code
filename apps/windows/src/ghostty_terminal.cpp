#include "ghostty_terminal.h"

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

void requireGhosttySuccess(GhosttyResult result, const char* operation) {
    if (result != GHOSTTY_SUCCESS) {
        throw std::runtime_error(operation);
    }
}

bool startsWithHttpScheme(std::string_view value) {
    constexpr std::string_view http = "http://";
    constexpr std::string_view https = "https://";
    const auto startsWithIgnoringCase = [value](std::string_view prefix) {
        if (value.size() < prefix.size()) return false;
        for (std::size_t index = 0; index < prefix.size(); ++index) {
            char character = value[index];
            if (character >= 'A' && character <= 'Z') {
                character = static_cast<char>(character - 'A' + 'a');
            }
            if (character != prefix[index]) return false;
        }
        return true;
    };
    return startsWithIgnoringCase(http) || startsWithIgnoringCase(https);
}

bool debugLogEnabled() {
    static const bool enabled = [] {
        char value[8]{};
        const DWORD size = sizeof(value);
        return GetEnvironmentVariableA("DROPCODE_DEBUG", value, size) == 1 &&
               value[0] == '1';
    }();
    return enabled;
}

void debugLogHex(const char* label, const std::uint8_t* bytes, std::size_t length) {
    if (!debugLogEnabled()) return;
    char tempPath[MAX_PATH]{};
    if (GetTempPathA(MAX_PATH, tempPath) == 0) return;
    std::string path = std::string(tempPath) + "dropcode.log";
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "a") != 0 || file == nullptr) return;
    fprintf(file, "%s [%zu]:", label, length);
    for (std::size_t i = 0; i < length && i < 64; ++i) {
        fprintf(file, " %02x", bytes[i]);
    }
    fprintf(file, "\n");
    fclose(file);
}

} // namespace

GhosttyTerminalState::GhosttyTerminalState(
    std::uint16_t columns,
    std::uint16_t rows) : columns_(columns), rows_(rows) {
    requireGhosttySuccess(
        ghostty_terminal_new(nullptr, &terminal_, columns, rows),
        "DropCode: failed to create Ghostty terminal state");

    const auto renderResult = ghostty_render_state_new(nullptr, &renderState_);
    if (renderResult != GHOSTTY_SUCCESS) {
        ghostty_terminal_free(terminal_);
        terminal_ = nullptr;
        throw std::runtime_error(
            "DropCode: failed to create Ghostty render state");
    }
    try {
    requireGhosttySuccess(
        ghostty_key_encoder_new(nullptr, &keyEncoder_),
        "DropCode: failed to create Ghostty key encoder");
    requireGhosttySuccess(
        ghostty_key_event_new(nullptr, &keyEvent_),
        "DropCode: failed to create Ghostty key event");
    requireGhosttySuccess(
        ghostty_selection_gesture_new(nullptr, &selectionGesture_),
        "DropCode: failed to create Ghostty selection gesture");
    requireGhosttySuccess(
        ghostty_selection_gesture_event_new(
            nullptr,
            &selectionPressEvent_,
            GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS),
        "DropCode: failed to create selection press event");
    requireGhosttySuccess(
        ghostty_selection_gesture_event_new(
            nullptr,
            &selectionDragEvent_,
            GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG),
        "DropCode: failed to create selection drag event");
    requireGhosttySuccess(
        ghostty_selection_gesture_event_new(
            nullptr,
            &selectionReleaseEvent_,
            GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE),
        "DropCode: failed to create selection release event");
    requireGhosttySuccess(
        ghostty_mouse_encoder_new(nullptr, &mouseEncoder_),
        "DropCode: failed to create Ghostty mouse encoder");
    requireGhosttySuccess(
        ghostty_mouse_event_new(nullptr, &mouseEvent_),
        "DropCode: failed to create Ghostty mouse event");
    } catch (...) {
        ghostty_selection_gesture_event_free(selectionReleaseEvent_);
        ghostty_selection_gesture_event_free(selectionDragEvent_);
        ghostty_selection_gesture_event_free(selectionPressEvent_);
        if (selectionGesture_ != nullptr) {
            ghostty_selection_gesture_free(selectionGesture_, terminal_);
        }
        ghostty_mouse_event_free(mouseEvent_);
        ghostty_mouse_encoder_free(mouseEncoder_);
        ghostty_key_event_free(keyEvent_);
        ghostty_key_encoder_free(keyEncoder_);
        ghostty_render_state_free(renderState_);
        ghostty_terminal_free(terminal_);
        throw;
    }
}

GhosttyTerminalState::~GhosttyTerminalState() {
    ghostty_selection_gesture_event_free(selectionReleaseEvent_);
    ghostty_selection_gesture_event_free(selectionDragEvent_);
    ghostty_selection_gesture_event_free(selectionPressEvent_);
    ghostty_selection_gesture_free(selectionGesture_, terminal_);
    ghostty_mouse_event_free(mouseEvent_);
    ghostty_mouse_encoder_free(mouseEncoder_);
    ghostty_key_event_free(keyEvent_);
    ghostty_key_encoder_free(keyEncoder_);
    ghostty_render_state_free(renderState_);
    ghostty_terminal_free(terminal_);
}

void GhosttyTerminalState::write(
    const std::uint8_t* bytes,
    std::size_t length) {
    const std::scoped_lock lock(mutex_);
    ghostty_terminal_vt_write(terminal_, bytes, length);
}

void GhosttyTerminalState::reset() {
    const std::scoped_lock lock(mutex_);
    ghostty_terminal_reset(terminal_);
}

void GhosttyTerminalState::resize(
    std::uint16_t columns,
    std::uint16_t rows,
    std::uint32_t cellWidthPixels,
    std::uint32_t cellHeightPixels) {
    const std::scoped_lock lock(mutex_);
    requireGhosttySuccess(
        ghostty_terminal_resize(
            terminal_,
            columns,
            rows,
            cellWidthPixels,
            cellHeightPixels),
        "DropCode: failed to resize Ghostty terminal state");
    columns_ = columns;
    rows_ = rows;
}

TerminalRenderFrame GhosttyTerminalState::createRenderFrame() {
    const std::scoped_lock lock(mutex_);
    requireGhosttySuccess(
        ghostty_render_state_update(renderState_, terminal_),
        "DropCode: failed to update Ghostty render state");

    GhosttyRenderStateDirty dirty = GHOSTTY_RENDER_STATE_DIRTY_FALSE;
    requireGhosttySuccess(
        ghostty_render_state_get(
            renderState_,
            GHOSTTY_RENDER_STATE_DATA_DIRTY,
            &dirty),
        "DropCode: failed to read Ghostty dirty state");
    if (dirty == GHOSTTY_RENDER_STATE_DIRTY_FALSE) {
        TerminalRenderFrame clean;
        clean.clean = true;
        return clean;
    }

    GhosttyRenderStateColors colors =
        GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
    requireGhosttySuccess(
        ghostty_render_state_get(
            renderState_,
            GHOSTTY_RENDER_STATE_DATA_COLORS,
            &colors),
        "DropCode: failed to read Ghostty render colors");

    TerminalRenderFrame frame{};
    frame.clean = false;
    // Frames are retained for hide/show and render-target recovery, so each
    // dirty update is materialized as a complete viewport snapshot.
    frame.fullRedraw = true;
    frame.background = colors.background;
    frame.foreground = colors.foreground;
    frame.cursor = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
    requireGhosttySuccess(
        ghostty_render_state_get(
            renderState_,
            GHOSTTY_RENDER_STATE_DATA_CURSOR,
            &frame.cursor),
        "DropCode: failed to read Ghostty cursor state");

    GhosttyRenderStateRowIterator rows = nullptr;
    GhosttyRenderStateRowCells cells = nullptr;
    requireGhosttySuccess(
        ghostty_render_state_row_iterator_new(nullptr, &rows),
        "DropCode: failed to create Ghostty row iterator");
    requireGhosttySuccess(
        ghostty_render_state_row_cells_new(nullptr, &cells),
        "DropCode: failed to create Ghostty cell iterator");
    requireGhosttySuccess(
        ghostty_render_state_get(
            renderState_,
            GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR,
            &rows),
        "DropCode: failed to read Ghostty terminal rows");

    // Visit every row so the frame remains independently replayable.
    std::uint16_t row = 0;
    for (;;) {
        if (!ghostty_render_state_row_iterator_next(rows)) break;
        requireGhosttySuccess(
            ghostty_render_state_row_get(
                rows,
                GHOSTTY_RENDER_STATE_ROW_DATA_CELLS,
                &cells),
            "DropCode: failed to read Ghostty terminal cells");
        std::uint16_t column = 0;
        while (ghostty_render_state_row_cells_next(cells)) {
            std::uint32_t graphemeLength = 0;
            requireGhosttySuccess(
                ghostty_render_state_row_cells_get(
                    cells,
                    GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_LEN,
                    &graphemeLength),
                "DropCode: failed to read Ghostty terminal text");
            GhosttyColorRgb foreground = colors.foreground;
            GhosttyColorRgb background = colors.background;
            bool bold = false;
            bool inverse = false;
            bool italic = false;
            bool faint = false;
            bool strikethrough = false;
            bool underline = false;
            GhosttyStyle style = GHOSTTY_INIT_SIZED(GhosttyStyle);
            requireGhosttySuccess(
                ghostty_render_state_row_cells_get(
                    cells,
                    GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE,
                    &style),
                "DropCode: failed to read Ghostty terminal style");
            bold = style.bold;
            inverse = style.inverse;
            italic = style.italic;
            faint = style.faint;
            strikethrough = style.strikethrough != 0;
            underline = style.underline != 0;

            const auto foregroundResult = ghostty_render_state_row_cells_get(
                cells,
                GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR,
                &foreground);
            if (foregroundResult != GHOSTTY_SUCCESS &&
                foregroundResult != GHOSTTY_INVALID_VALUE) {
                requireGhosttySuccess(
                    foregroundResult,
                    "DropCode: failed to read terminal foreground");
            }
            const auto backgroundResult = ghostty_render_state_row_cells_get(
                cells,
                GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR,
                &background);
            if (backgroundResult != GHOSTTY_SUCCESS &&
                backgroundResult != GHOSTTY_INVALID_VALUE) {
                requireGhosttySuccess(
                    backgroundResult,
                    "DropCode: failed to read terminal background");
            }

            std::string text;
            if (graphemeLength > 0) {
                GhosttyBuffer textBuffer{nullptr, 0, 0};
                auto textResult = ghostty_render_state_row_cells_get(
                    cells,
                    GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8,
                    &textBuffer);
                text.resize(textBuffer.len);
                if (textResult == GHOSTTY_OUT_OF_SPACE) {
                    textBuffer.ptr = reinterpret_cast<std::uint8_t*>(text.data());
                    textBuffer.cap = text.size();
                    requireGhosttySuccess(
                        ghostty_render_state_row_cells_get(
                            cells,
                            GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8,
                            &textBuffer),
                        "DropCode: failed to copy terminal text");
                }
            }
            frame.cells.push_back({
                column,
                row,
                std::move(text),
                foreground,
                background,
                bold,
                false,
                inverse,
                italic,
                faint,
                strikethrough,
                underline});
            bool selected = false;
            const auto selectedResult = ghostty_render_state_row_cells_get(
                cells,
                GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_SELECTED,
                &selected);
            if (selectedResult == GHOSTTY_SUCCESS) {
                frame.cells.back().selected = selected;
            } else if (selectedResult != GHOSTTY_NO_VALUE &&
                       selectedResult != GHOSTTY_INVALID_VALUE) {
                requireGhosttySuccess(
                    selectedResult,
                    "DropCode: failed to read terminal selection");
            }
            ++column;
        }
        ++row;
    }

    ghostty_render_state_row_cells_free(cells);
    ghostty_render_state_row_iterator_free(rows);
    ghostty_render_state_clean(renderState_);
    return frame;
}

std::vector<std::uint8_t> GhosttyTerminalState::encodeKey(
    GhosttyKey key,
    GhosttyMods modifiers,
    bool repeated,
    const char* text,
    std::size_t textLength) {
    const std::scoped_lock lock(mutex_);
    ghostty_key_encoder_setopt_from_terminal(keyEncoder_, terminal_);
    ghostty_key_event_set_action(
        keyEvent_,
        repeated ? GHOSTTY_KEY_ACTION_REPEAT : GHOSTTY_KEY_ACTION_PRESS);
    ghostty_key_event_set_key(keyEvent_, key);
    ghostty_key_event_set_mods(keyEvent_, modifiers);
    ghostty_key_event_set_consumed_mods(keyEvent_, 0);
    std::uint32_t unshiftedCodepoint = 0;
    if (text != nullptr && textLength == 1) {
        const auto byte = static_cast<unsigned char>(text[0]);
        if (byte < 0x80) {
            unshiftedCodepoint = byte;
        }
    }
    ghostty_key_event_set_unshifted_codepoint(keyEvent_, unshiftedCodepoint);
    if (text != nullptr && textLength > 0) {
        ghostty_key_event_set_utf8(keyEvent_, text, textLength);
    } else {
        ghostty_key_event_set_utf8(keyEvent_, nullptr, 0);
    }

    std::vector<std::uint8_t> output(128);
    std::size_t outputLength = 0;
    auto result = ghostty_key_encoder_encode(
        keyEncoder_,
        keyEvent_,
        reinterpret_cast<char*>(output.data()),
        output.size(),
        &outputLength);
    if (result == GHOSTTY_OUT_OF_SPACE) {
        output.resize(outputLength);
        result = ghostty_key_encoder_encode(
            keyEncoder_,
            keyEvent_,
            reinterpret_cast<char*>(output.data()),
            output.size(),
            &outputLength);
    }
    requireGhosttySuccess(result, "DropCode: failed to encode terminal key");
    output.resize(outputLength);
    debugLogHex("key-encode", output.data(), output.size());
    // Insurance for tmux-style leaders: if the encoder produced nothing for
    // a plain Ctrl+letter, emit the classic control byte (Ctrl+A -> 0x01).
    if (output.empty() && (modifiers & GHOSTTY_MODS_CTRL) != 0 &&
        (modifiers & (GHOSTTY_MODS_ALT | GHOSTTY_MODS_SUPER)) == 0 &&
        key >= GHOSTTY_KEY_A && key <= GHOSTTY_KEY_Z) {
        output.push_back(static_cast<std::uint8_t>(key - GHOSTTY_KEY_A + 1));
        debugLogHex("key-fallback", output.data(), output.size());
    }
    return output;
}

std::vector<std::uint8_t> GhosttyTerminalState::encodePaste(
    std::string_view text) {
    const std::scoped_lock lock(mutex_);
    GhosttyTerminalModeConfig mode{GHOSTTY_MODE_BRACKETED_PASTE, false};
    requireGhosttySuccess(
        ghostty_terminal_get(terminal_, GHOSTTY_TERMINAL_DATA_MODE, &mode),
        "DropCode: failed to read bracketed paste mode");

    std::vector<char> input(text.begin(), text.end());
    std::vector<std::uint8_t> output(input.size() + (mode.value ? 12 : 0));
    std::size_t outputLength = 0;
    requireGhosttySuccess(
        ghostty_paste_encode(
            input.data(),
            input.size(),
            mode.value,
            reinterpret_cast<char*>(output.data()),
            output.size(),
            &outputLength),
        "DropCode: failed to encode pasted text");
    output.resize(outputLength);
    return output;
}

std::vector<std::uint8_t> GhosttyTerminalState::encodeMouse(
    GhosttyMouseAction action,
    bool hasButton,
    GhosttyMouseButton button,
    float x,
    float y,
    GhosttyMods modifiers,
    std::uint32_t screenWidthPixels,
    std::uint32_t screenHeightPixels,
    std::uint32_t cellWidthPixels,
    std::uint32_t cellHeightPixels) {
    const std::scoped_lock lock(mutex_);
    bool tracking = false;
    requireGhosttySuccess(
        ghostty_terminal_get(
            terminal_,
            GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING,
            &tracking),
        "DropCode: failed to read mouse tracking mode");
    if (!tracking) {
        return {};
    }

    ghostty_mouse_encoder_setopt_from_terminal(mouseEncoder_, terminal_);
    GhosttyMouseEncoderSize size =
        GHOSTTY_INIT_SIZED(GhosttyMouseEncoderSize);
    size.screen_width = screenWidthPixels;
    size.screen_height = screenHeightPixels;
    size.cell_width = cellWidthPixels;
    size.cell_height = cellHeightPixels;
    ghostty_mouse_encoder_setopt(
        mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
    const bool anyButtonPressed = action != GHOSTTY_MOUSE_ACTION_RELEASE &&
        hasButton;
    ghostty_mouse_encoder_setopt(
        mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED,
        &anyButtonPressed);

    ghostty_mouse_event_set_action(mouseEvent_, action);
    if (hasButton) {
        ghostty_mouse_event_set_button(mouseEvent_, button);
    } else {
        ghostty_mouse_event_clear_button(mouseEvent_);
    }
    ghostty_mouse_event_set_mods(mouseEvent_, modifiers);
    ghostty_mouse_event_set_position(mouseEvent_, {x, y});

    std::vector<std::uint8_t> output(64);
    std::size_t outputLength = 0;
    auto result = ghostty_mouse_encoder_encode(
        mouseEncoder_,
        mouseEvent_,
        reinterpret_cast<char*>(output.data()),
        output.size(),
        &outputLength);
    if (result != GHOSTTY_SUCCESS || outputLength == 0) {
        return {};
    }
    output.resize(outputLength);
    debugLogHex("mouse-encode", output.data(), output.size());
    return output;
}

void GhosttyTerminalState::beginSelection(
    std::uint16_t column,
    std::uint16_t row,
    double x,
    double y,
    std::uint32_t columns,
    std::uint32_t screenHeightPixels,
    std::uint32_t cellWidthPixels) {
    const std::scoped_lock lock(mutex_);
    GhosttyGridRef ref{};
    const GhosttyPoint point{
        GHOSTTY_POINT_TAG_VIEWPORT,
        {.coordinate = {column, row}}};
    // Clicks can land outside the grid (e.g. padding below the last row).
    if (ghostty_terminal_grid_ref(terminal_, point, &ref) != GHOSTTY_SUCCESS) {
        return;
    }
    const GhosttySurfacePosition position{x, y};
    const GhosttySelectionGestureGeometry geometry{
        columns,
        cellWidthPixels,
        0,
        screenHeightPixels};
    ghostty_selection_gesture_event_set(
        selectionPressEvent_,
        GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF,
        &ref);
    ghostty_selection_gesture_event_set(
        selectionPressEvent_,
        GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION,
        &position);
    ghostty_selection_gesture_event_set(
        selectionPressEvent_,
        GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY,
        &geometry);
    GhosttySelection selection = GHOSTTY_INIT_SIZED(GhosttySelection);
    // A press may legitimately produce no selection; ignore that result.
    if (ghostty_selection_gesture_event(
            selectionGesture_,
            terminal_,
            selectionPressEvent_,
            &selection) != GHOSTTY_SUCCESS) {
        return;
    }
    ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
}

void GhosttyTerminalState::updateSelection(
    std::uint16_t column,
    std::uint16_t row,
    double x,
    double y,
    std::uint32_t columns,
    std::uint32_t screenHeightPixels,
    std::uint32_t cellWidthPixels) {
    const std::scoped_lock lock(mutex_);
    GhosttyGridRef ref{};
    const GhosttyPoint point{
        GHOSTTY_POINT_TAG_VIEWPORT,
        {.coordinate = {column, row}}};
    if (ghostty_terminal_grid_ref(terminal_, point, &ref) != GHOSTTY_SUCCESS) return;
    const GhosttySurfacePosition position{x, y};
    const GhosttySelectionGestureGeometry geometry{
        columns,
        cellWidthPixels,
        0,
        screenHeightPixels};
    ghostty_selection_gesture_event_set(
        selectionDragEvent_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
    ghostty_selection_gesture_event_set(
        selectionDragEvent_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &position);
    ghostty_selection_gesture_event_set(
        selectionDragEvent_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geometry);
    GhosttySelection selection = GHOSTTY_INIT_SIZED(GhosttySelection);
    if (ghostty_selection_gesture_event(
            selectionGesture_, terminal_, selectionDragEvent_, &selection) ==
        GHOSTTY_SUCCESS) {
        ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
    }
}

void GhosttyTerminalState::endSelection(
    std::uint16_t column,
    std::uint16_t row) {
    const std::scoped_lock lock(mutex_);
    GhosttyGridRef ref{};
    const GhosttyPoint point{
        GHOSTTY_POINT_TAG_VIEWPORT,
        {.coordinate = {column, row}}};
    if (ghostty_terminal_grid_ref(terminal_, point, &ref) == GHOSTTY_SUCCESS) {
        ghostty_selection_gesture_event_set(
            selectionReleaseEvent_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
    } else {
        ghostty_selection_gesture_event_set(
            selectionReleaseEvent_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, nullptr);
    }
    ghostty_selection_gesture_event(
        selectionGesture_, terminal_, selectionReleaseEvent_, nullptr);
}

void GhosttyTerminalState::clearSelection() {
    const std::scoped_lock lock(mutex_);
    ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
    ghostty_selection_gesture_reset(selectionGesture_, terminal_);
}

void GhosttyTerminalState::selectAll() {
    const std::scoped_lock lock(mutex_);
    GhosttySelection selection = GHOSTTY_INIT_SIZED(GhosttySelection);
    if (ghostty_terminal_select_all(terminal_, &selection) == GHOSTTY_SUCCESS) {
        ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
    }
}

std::string GhosttyTerminalState::selectedText() {
    const std::scoped_lock lock(mutex_);
    GhosttyTerminalSelectionFormatOptions options =
        GHOSTTY_INIT_SIZED(GhosttyTerminalSelectionFormatOptions);
    options.emit = GHOSTTY_FORMATTER_FORMAT_PLAIN;
    options.unwrap = true;
    options.trim = true;
    options.selection = nullptr;
    std::size_t length = 0;
    auto result = ghostty_terminal_selection_format_buf(
        terminal_, options, nullptr, 0, &length);
    if (result == GHOSTTY_NO_VALUE) return {};
    if (result != GHOSTTY_OUT_OF_SPACE) {
        requireGhosttySuccess(result, "DropCode: failed to size selected text");
    }
    std::string text(length, '\0');
    requireGhosttySuccess(
        ghostty_terminal_selection_format_buf(
            terminal_,
            options,
            reinterpret_cast<std::uint8_t*>(text.data()),
            text.size(),
            &length),
        "DropCode: failed to copy selected text");
    text.resize(length);
    return text;
}

std::string GhosttyTerminalState::hyperlinkAt(
    std::uint16_t column,
    std::uint16_t row) {
    const std::scoped_lock lock(mutex_);
    if (column >= columns_ || row >= rows_) return {};

    const auto gridRefAt = [this, row](std::uint16_t currentColumn,
                                       GhosttyGridRef& ref) {
        const GhosttyPoint point{
            GHOSTTY_POINT_TAG_VIEWPORT,
            {.coordinate = {currentColumn, row}}};
        return ghostty_terminal_grid_ref(terminal_, point, &ref) ==
            GHOSTTY_SUCCESS;
    };

    GhosttyGridRef clickedRef{};
    if (!gridRefAt(column, clickedRef)) return {};

    std::size_t uriLength = 0;
    auto uriResult = ghostty_grid_ref_hyperlink_uri(
        &clickedRef, nullptr, 0, &uriLength);
    if (uriResult == GHOSTTY_OUT_OF_SPACE && uriLength > 0) {
        std::string uri(uriLength, '\0');
        requireGhosttySuccess(
            ghostty_grid_ref_hyperlink_uri(
                &clickedRef,
                reinterpret_cast<std::uint8_t*>(uri.data()),
                uri.size(),
                &uriLength),
            "DropCode: failed to read terminal hyperlink");
        uri.resize(uriLength);
        return uri;
    }
    if (uriResult != GHOSTTY_SUCCESS) return {};

    // Detect visible HTTP(S) URLs when the producer did not emit OSC 8.
    // URLs are ASCII, so one representative byte per terminal cell is enough
    // to locate the token under the pointer.
    std::string rowText(columns_, ' ');
    for (std::uint16_t currentColumn = 0;
         currentColumn < columns_;
         ++currentColumn) {
        GhosttyGridRef ref{};
        if (!gridRefAt(currentColumn, ref)) continue;
        std::uint32_t codepoint = 0;
        std::size_t graphemeLength = 0;
        const auto result = ghostty_grid_ref_graphemes(
            &ref, &codepoint, 1, &graphemeLength);
        if (result == GHOSTTY_SUCCESS && graphemeLength > 0 &&
            codepoint < 0x80) {
            rowText[currentColumn] = static_cast<char>(codepoint);
        }
    }

    constexpr std::string_view delimiters = " \t\r\n\"'`<>";
    const auto tokenStart = rowText.find_last_of(delimiters, column);
    const std::size_t start = tokenStart == std::string::npos
        ? 0
        : tokenStart + 1;
    auto end = rowText.find_first_of(delimiters, column);
    if (end == std::string::npos) end = rowText.size();
    while (end > start &&
           std::string_view(".,;!?").find(rowText[end - 1]) !=
               std::string_view::npos) {
        --end;
    }
    if (column >= end) return {};

    const std::string_view token(rowText.data() + start, end - start);
    if (!startsWithHttpScheme(token)) {
        return {};
    }
    return std::string(token);
}

void GhosttyTerminalState::scrollViewport(std::intptr_t rowDelta) {
    const std::scoped_lock lock(mutex_);
    GhosttyTerminalScrollViewport behavior{};
    behavior.tag = GHOSTTY_SCROLL_VIEWPORT_DELTA;
    behavior.value.delta = rowDelta;
    ghostty_terminal_scroll_viewport(terminal_, behavior);
}

bool GhosttyTerminalState::kittyReportAllKeys() {
    const std::scoped_lock lock(mutex_);
    std::uint8_t flags = 0;
    if (ghostty_terminal_get(
            terminal_,
            GHOSTTY_TERMINAL_DATA_KITTY_KEYBOARD_FLAGS,
            &flags) != GHOSTTY_SUCCESS) {
        return false;
    }
    return (flags & GHOSTTY_KITTY_KEY_REPORT_ALL) != 0;
}

bool GhosttyTerminalState::mouseTrackingActive() {
    const std::scoped_lock lock(mutex_);
    bool tracking = false;
    if (ghostty_terminal_get(
            terminal_,
            GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING,
            &tracking) != GHOSTTY_SUCCESS) {
        return false;
    }
    return tracking;
}

void GhosttyTerminalState::setTerminalOption(
    std::uint32_t option,
    const void* value) {
    const std::scoped_lock lock(mutex_);
    requireGhosttySuccess(
        ghostty_terminal_set(
            terminal_,
            static_cast<GhosttyTerminalOption>(option),
            value),
        "DropCode: failed to configure terminal option");
}

std::string GhosttyTerminalState::currentTitle() {
    const std::scoped_lock lock(mutex_);
    GhosttyString title{};
    if (ghostty_terminal_get(
            terminal_,
            GHOSTTY_TERMINAL_DATA_TITLE,
            &title) != GHOSTTY_SUCCESS ||
        title.len == 0 || title.ptr == nullptr) {
        return {};
    }
    return {reinterpret_cast<const char*>(title.ptr), title.len};
}

GhosttyTerminal GhosttyTerminalState::terminalHandle() const noexcept {
    return terminal_;
}

GhosttyRenderState GhosttyTerminalState::renderStateHandle() const noexcept {
    return renderState_;
}
