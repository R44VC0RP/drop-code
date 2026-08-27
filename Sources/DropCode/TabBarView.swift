import AppKit

@MainActor
protocol TabBarViewDelegate: AnyObject {
    func tabBarDidSelectTab(at index: Int)
    func tabBarDidCloseTab(at index: Int)
    func tabBarDidRequestNewTab()
}

@MainActor
final class TabItemView: NSView {
    var onSelect: (() -> Void)?
    var onClose: (() -> Void)?

    var isActive = false {
        didSet { renderSelection() }
    }

    private let titleLabel: NSTextField

    init(title: String) {
        titleLabel = NSTextField(labelWithString: title)
        super.init(frame: .zero)

        wantsLayer = true
        layer?.cornerRadius = 5

        titleLabel.lineBreakMode = .byTruncatingMiddle
        titleLabel.font = .systemFont(ofSize: 11)
        titleLabel.textColor = .secondaryLabelColor

        let closeButton = NSButton(
            image: NSImage(
                systemSymbolName: "xmark",
                accessibilityDescription: "Close Tab"
            ) ?? NSImage(),
            target: self,
            action: #selector(closeClicked)
        )
        closeButton.isBordered = false
        closeButton.contentTintColor = .secondaryLabelColor
        closeButton.alphaValue = 0.7
        closeButton.toolTip = "Close Tab (⌘W)"

        let row = NSStackView(views: [titleLabel, closeButton])
        row.orientation = .horizontal
        row.alignment = .centerY
        row.spacing = 4
        row.translatesAutoresizingMaskIntoConstraints = false
        addSubview(row)

        NSLayoutConstraint.activate([
            row.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 9),
            row.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -7),
            row.centerYAnchor.constraint(equalTo: centerYAnchor),
            widthAnchor.constraint(greaterThanOrEqualToConstant: 76),
            heightAnchor.constraint(equalToConstant: 24),
            titleLabel.widthAnchor.constraint(lessThanOrEqualToConstant: 150),
        ])

        renderSelection()
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    override func mouseDown(with event: NSEvent) {
        onSelect?()
    }

    private func renderSelection() {
        layer?.backgroundColor = isActive
            ? NSColor.controlAccentColor.withAlphaComponent(0.22).cgColor
            : NSColor.clear.cgColor
        titleLabel.textColor = isActive ? .labelColor : .secondaryLabelColor
        titleLabel.font = .systemFont(
            ofSize: 11,
            weight: isActive ? .semibold : .regular
        )
    }

    @objc private func closeClicked() {
        onClose?()
    }
}

@MainActor
final class TabBarView: NSView {
    weak var delegate: TabBarViewDelegate?

    private let stack = NSStackView()
    private let plusButton = NSButton(
        image: NSImage(
            systemSymbolName: "plus",
            accessibilityDescription: "New Tab"
        ) ?? NSImage(),
        target: nil,
        action: nil
    )
    private var items: [TabItemView] = []

    init() {
        super.init(frame: .zero)

        wantsLayer = true
        layer?.backgroundColor = NSColor.windowBackgroundColor.cgColor

        stack.orientation = .horizontal
        stack.alignment = .centerY
        stack.spacing = 4
        stack.edgeInsets = NSEdgeInsets(top: 3, left: 6, bottom: 3, right: 4)
        stack.translatesAutoresizingMaskIntoConstraints = false
        addSubview(stack)

        plusButton.isBordered = false
        plusButton.contentTintColor = .secondaryLabelColor
        plusButton.toolTip = "New Tab (⌘T)"
        plusButton.target = self
        plusButton.action = #selector(newTabClicked)

        let hairline = NSView()
        hairline.wantsLayer = true
        hairline.layer?.backgroundColor = NSColor.separatorColor.cgColor
        hairline.translatesAutoresizingMaskIntoConstraints = false
        addSubview(hairline)

        NSLayoutConstraint.activate([
            stack.topAnchor.constraint(equalTo: topAnchor),
            stack.leadingAnchor.constraint(equalTo: leadingAnchor),
            stack.bottomAnchor.constraint(equalTo: bottomAnchor),
            hairline.leadingAnchor.constraint(equalTo: leadingAnchor),
            hairline.trailingAnchor.constraint(equalTo: trailingAnchor),
            hairline.bottomAnchor.constraint(equalTo: bottomAnchor),
            hairline.heightAnchor.constraint(equalToConstant: 1),
        ])
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    func reload(titles: [String], activeIndex: Int) {
        items.forEach { $0.removeFromSuperview() }
        items = titles.enumerated().map { index, title in
            let item = TabItemView(title: title)
            item.isActive = index == activeIndex
            item.onSelect = { [weak self] in
                self?.delegate?.tabBarDidSelectTab(at: index)
            }
            item.onClose = { [weak self] in
                self?.delegate?.tabBarDidCloseTab(at: index)
            }
            return item
        }
        stack.setViews(items + [plusButton], in: .leading)
    }

    @objc private func newTabClicked() {
        delegate?.tabBarDidRequestNewTab()
    }
}
