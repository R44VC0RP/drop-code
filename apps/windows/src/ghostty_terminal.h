#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <ghostty/vt.h>

struct TerminalRenderCell {
    std::uint16_t column;
    std::uint16_t row;
    std::string text;
    GhosttyColorRgb foreground;
    GhosttyColorRgb background;
    bool bold;
    bool selected;
    bool inverse;
    bool italic;
    bool faint;
    bool strikethrough;
    bool underline;
};

struct TerminalRenderFrame {
    // True when Ghostty reports no dirty rows: the caller can skip drawing.
    bool clean = false;
    // True when the whole viewport must be erased and redrawn.
    bool fullRedraw = false;
    GhosttyColorRgb background;
    GhosttyColorRgb foreground;
    GhosttyRenderStateCursor cursor;
    std::vector<std::uint16_t> dirtyRows;
    std::vector<TerminalRenderCell> cells;
};

class GhosttyTerminalState final {
public:
    GhosttyTerminalState(std::uint16_t columns, std::uint16_t rows);
    ~GhosttyTerminalState();

    GhosttyTerminalState(const GhosttyTerminalState&) = delete;
    GhosttyTerminalState& operator=(const GhosttyTerminalState&) = delete;
    GhosttyTerminalState(GhosttyTerminalState&&) = delete;
    GhosttyTerminalState& operator=(GhosttyTerminalState&&) = delete;

    void write(const std::uint8_t* bytes, std::size_t length);
    void reset();
    void resize(
        std::uint16_t columns,
        std::uint16_t rows,
        std::uint32_t cellWidthPixels,
        std::uint32_t cellHeightPixels);
    [[nodiscard]] TerminalRenderFrame createRenderFrame();
    [[nodiscard]] std::vector<std::uint8_t> encodeKey(
        GhosttyKey key,
        GhosttyMods modifiers,
        bool repeated,
        const char* text = nullptr,
        std::size_t textLength = 0);
    [[nodiscard]] std::vector<std::uint8_t> encodePaste(std::string_view text);
    void beginSelection(
        std::uint16_t column,
        std::uint16_t row,
        double x,
        double y,
        std::uint32_t columns,
        std::uint32_t screenHeightPixels,
        std::uint32_t cellWidthPixels);
    void updateSelection(
        std::uint16_t column,
        std::uint16_t row,
        double x,
        double y,
        std::uint32_t columns,
        std::uint32_t screenHeightPixels,
        std::uint32_t cellWidthPixels);
    void endSelection(std::uint16_t column, std::uint16_t row);
    void clearSelection();
    void selectAll();
    [[nodiscard]] std::string selectedText();
    [[nodiscard]] std::string hyperlinkAt(
        std::uint16_t column,
        std::uint16_t row);
    void scrollViewport(std::intptr_t rowDelta);
    [[nodiscard]] bool kittyReportAllKeys();
    [[nodiscard]] bool mouseTrackingActive();
    void setTerminalOption(std::uint32_t option, const void* value);
    [[nodiscard]] std::string currentTitle();
    [[nodiscard]] std::vector<std::uint8_t> encodeMouse(        GhosttyMouseAction action,
        bool hasButton,
        GhosttyMouseButton button,
        float x,
        float y,
        GhosttyMods modifiers,
        std::uint32_t screenWidthPixels,
        std::uint32_t screenHeightPixels,
        std::uint32_t cellWidthPixels,
        std::uint32_t cellHeightPixels);

    [[nodiscard]] GhosttyTerminal terminalHandle() const noexcept;
    [[nodiscard]] GhosttyRenderState renderStateHandle() const noexcept;

private:
    GhosttyTerminal terminal_ = nullptr;
    GhosttyRenderState renderState_ = nullptr;
    GhosttyKeyEncoder keyEncoder_ = nullptr;
    GhosttyKeyEvent keyEvent_ = nullptr;
    GhosttySelectionGesture selectionGesture_ = nullptr;
    GhosttySelectionGestureEvent selectionPressEvent_ = nullptr;
    GhosttySelectionGestureEvent selectionDragEvent_ = nullptr;
    GhosttySelectionGestureEvent selectionReleaseEvent_ = nullptr;
    GhosttyMouseEncoder mouseEncoder_ = nullptr;
    GhosttyMouseEvent mouseEvent_ = nullptr;
    std::uint16_t columns_ = 0;
    std::uint16_t rows_ = 0;
    std::mutex mutex_;
};
