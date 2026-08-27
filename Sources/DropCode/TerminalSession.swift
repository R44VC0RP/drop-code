import Foundation
import GhosttyTerminal

/// Per-surface delegate bridge. Ghostty's title and notification callbacks do
/// not identify their source, so each terminal session owns a dedicated bridge.
@MainActor
final class SessionEventBridge: NSObject,
    TerminalSurfaceTitleDelegate,
    TerminalSurfaceDesktopNotificationDelegate
{
    var onTitleChange: ((String) -> Void)?
    var onDesktopNotification: ((String, String) -> Void)?

    func terminalDidChangeTitle(_ title: String) {
        onTitleChange?(title)
    }

    func terminalDidRequestDesktopNotification(title: String, body: String) {
        onDesktopNotification?(title, body)
    }
}

@MainActor
final class TerminalSession {
    let view: TerminalView
    let bridge: SessionEventBridge
    var title = "New Tab"

    init(view: TerminalView, bridge: SessionEventBridge) {
        self.view = view
        self.bridge = bridge
    }
}
