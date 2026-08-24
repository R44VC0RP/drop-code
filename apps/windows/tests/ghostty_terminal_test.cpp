#include "../src/ghostty_terminal.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

bool check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
    }
    return condition;
}

void write(GhosttyTerminalState& terminal, std::string_view text) {
    terminal.write(
        reinterpret_cast<const std::uint8_t*>(text.data()),
        text.size());
}

bool ctrlCProducesInput() {
    GhosttyTerminalState terminal(10, 2);
    const auto legacy = terminal.encodeKey(
        GHOSTTY_KEY_C,
        GHOSTTY_MODS_CTRL,
        false,
        "c",
        1);
    if (!check(legacy == std::vector<std::uint8_t>{0x03},
               "legacy Ctrl+C must produce ETX")) {
        return false;
    }

    write(terminal, "\x1b[>31u");
    const auto kitty = terminal.encodeKey(
        GHOSTTY_KEY_C,
        GHOSTTY_MODS_CTRL,
        false,
        "c",
        1);
    const std::string_view encoded(
        reinterpret_cast<const char*>(kitty.data()),
        kitty.size());
    return check(
        encoded == "\x1b[99;5u",
        "Kitty Ctrl+C must encode codepoint 99 with Ctrl");
}

bool emptyCellsKeepBackgroundColor() {
    GhosttyTerminalState terminal(10, 2);
    (void)terminal.createRenderFrame();
    write(terminal, "\x1b[48;2;17;34;51m\x1b[2K");
    const TerminalRenderFrame frame = terminal.createRenderFrame();
    const auto colored = std::find_if(
        frame.cells.begin(),
        frame.cells.end(),
        [](const TerminalRenderCell& cell) {
            return cell.text.empty() &&
                   cell.background.r == 17 &&
                   cell.background.g == 34 &&
                   cell.background.b == 51;
        });
    return check(
        colored != frame.cells.end(),
        "background-colored empty cells must retain their terminal color");
}

bool incrementalUpdatesProduceReplayableFullFrames() {
    GhosttyTerminalState terminal(10, 3);
    write(terminal, "first\r\nsecond");
    (void)terminal.createRenderFrame();
    write(terminal, "!");
    const TerminalRenderFrame frame = terminal.createRenderFrame();
    const bool hasFirstRow = std::any_of(
        frame.cells.begin(), frame.cells.end(),
        [](const TerminalRenderCell& cell) { return cell.row == 0; });
    const bool hasSecondRow = std::any_of(
        frame.cells.begin(), frame.cells.end(),
        [](const TerminalRenderCell& cell) { return cell.row == 1; });
    return check(frame.fullRedraw, "dirty updates must produce full frames") &&
        check(hasFirstRow && hasSecondRow,
              "full frames must contain clean and dirty terminal rows");
}

bool resetClearsTerminalModesAndContent() {
    GhosttyTerminalState terminal(10, 2);
    write(terminal, "stale\x1b[?1003h");
    terminal.reset();
    const TerminalRenderFrame frame = terminal.createRenderFrame();
    const bool hasStaleText = std::any_of(
        frame.cells.begin(), frame.cells.end(),
        [](const TerminalRenderCell& cell) { return cell.text == "s"; });
    return check(!terminal.mouseTrackingActive(),
                 "terminal reset must disable mouse tracking") &&
        check(!hasStaleText, "terminal reset must clear stale content");
}

bool hyperlinksCanBeLocated() {
    GhosttyTerminalState terminal(80, 2);
    write(terminal, "plain https://example.com/path. ");
    write(terminal, "\x1b]8;;https://example.org/target\x1b\\label\x1b]8;;\x1b\\");
    write(terminal, "\r\nHTTP://example.net");

    return check(
               terminal.hyperlinkAt(8, 0) == "https://example.com/path",
               "visible HTTP URLs must be located without trailing punctuation") &&
        check(
               terminal.hyperlinkAt(33, 0) == "https://example.org/target",
               "OSC 8 hyperlinks must resolve to their target URI") &&
        check(
               terminal.hyperlinkAt(0, 0).empty(),
               "ordinary text must not resolve as a hyperlink") &&
        check(
               terminal.hyperlinkAt(0, 1) == "HTTP://example.net",
               "visible URL scheme matching must be case-insensitive");
}

bool selectionWorksWhileMouseTrackingIsActive() {
    const auto selectText = [](bool enableMouseTracking) {
        GhosttyTerminalState terminal(20, 2);
        write(terminal, "select me");
        if (enableMouseTracking) write(terminal, "\x1b[?1003h");
        terminal.beginSelection(0, 0, 1, 1, 20, 36, 9);
        terminal.updateSelection(5, 0, 46, 1, 20, 36, 9);
        terminal.endSelection(5, 0);
        return terminal.selectedText();
    };
    const std::string withoutTracking = selectText(false);
    const std::string withTracking = selectText(true);
    return check(
        !withoutTracking.empty() && withTracking == withoutTracking,
        "selection must work while the child has mouse tracking enabled");
}

bool trackedMouseDragEncodesPressedButtonMotion() {
    GhosttyTerminalState terminal(20, 2);
    write(terminal, "\x1b[?1002h\x1b[?1006h");
    const auto encode = [&terminal](GhosttyMouseAction action, int x) {
        return terminal.encodeMouse(
            action,
            true,
            GHOSTTY_MOUSE_BUTTON_LEFT,
            static_cast<float>(x),
            1,
            0,
            180,
            36,
            9,
            18);
    };
    const auto press = encode(GHOSTTY_MOUSE_ACTION_PRESS, 1);
    const auto motion = encode(GHOSTTY_MOUSE_ACTION_MOTION, 46);
    const auto release = encode(GHOSTTY_MOUSE_ACTION_RELEASE, 46);
    const std::string_view motionText(
        reinterpret_cast<const char*>(motion.data()), motion.size());
    return check(!press.empty(), "tracked mouse press must be encoded") &&
        check(
            motionText == "\x1b[<32;6;1M",
            "tracked drag motion must retain the pressed left button") &&
        check(!release.empty(), "tracked mouse release must be encoded");
}

bool trackedRightClickIsEncoded() {
    GhosttyTerminalState terminal(20, 2);
    write(terminal, "\x1b[?1000h\x1b[?1006h");
    const auto encode = [&terminal](GhosttyMouseAction action) {
        return terminal.encodeMouse(
            action,
            true,
            GHOSTTY_MOUSE_BUTTON_RIGHT,
            1,
            1,
            0,
            180,
            36,
            9,
            18);
    };
    const auto press = encode(GHOSTTY_MOUSE_ACTION_PRESS);
    const auto release = encode(GHOSTTY_MOUSE_ACTION_RELEASE);
    return check(
               std::string_view(
                   reinterpret_cast<const char*>(press.data()), press.size()) ==
                   "\x1b[<2;1;1M",
               "tracked right-button press must use xterm button 2") &&
        check(
               std::string_view(
                   reinterpret_cast<const char*>(release.data()), release.size()) ==
                   "\x1b[<2;1;1m",
               "tracked right-button release must use xterm button 2");
}

bool pasteEncodingFollowsBracketedPasteMode() {
    GhosttyTerminalState terminal(20, 2);
    const auto plain = terminal.encodePaste("first\nsecond");
    write(terminal, "\x1b[?2004h");
    const auto bracketed = terminal.encodePaste("first\nsecond");
    return check(
               std::string_view(
                   reinterpret_cast<const char*>(plain.data()), plain.size()) ==
                   "first\rsecond",
               "plain paste must convert newlines to carriage returns") &&
        check(
            std::string_view(
                reinterpret_cast<const char*>(bracketed.data()), bracketed.size()) ==
                "\x1b[200~first\nsecond\x1b[201~",
            "bracketed paste must preserve newlines inside paste markers");
}

} // namespace

int main() {
    const bool passed = ctrlCProducesInput() && emptyCellsKeepBackgroundColor() &&
        incrementalUpdatesProduceReplayableFullFrames() &&
        resetClearsTerminalModesAndContent() &&
        hyperlinksCanBeLocated() && selectionWorksWhileMouseTrackingIsActive() &&
        trackedMouseDragEncodesPressedButtonMotion() &&
        trackedRightClickIsEncoded() && pasteEncodingFollowsBracketedPasteMode();
    return passed ? 0 : 1;
}
