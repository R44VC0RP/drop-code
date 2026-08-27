import AppKit

enum TabShortcut {
    case new
    case close
    case select(Int)
    case previous
    case next

    init?(event: NSEvent) {
        let flags = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
        guard let key = event.charactersIgnoringModifiers?.lowercased() else {
            return nil
        }

        switch (flags, key) {
        case ([.command], "t"):
            self = .new
        case ([.command], "w"):
            self = .close
        case ([.command, .shift], "["), ([.command, .shift], "{"):
            self = .previous
        case ([.command, .shift], "]"), ([.command, .shift], "}"):
            self = .next
        case ([.command], let value):
            guard let number = Int(value), (1...9).contains(number) else {
                return nil
            }
            self = .select(number - 1)
        default:
            return nil
        }
    }
}
