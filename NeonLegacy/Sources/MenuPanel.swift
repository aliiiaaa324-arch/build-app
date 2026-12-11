import UIKit

/// Shop / phone / wardrobe menu. Rebuilds its rows after every tap so prices and states stay live.
final class MenuPanel: UIView {
    private let card = UIView()
    private let titleL = UILabel()
    private let subL = UILabel()
    private let scroll = UIScrollView()
    private let close = UIButton(type: .system)
    private var spec: MenuSpec?
    var onClose: (() -> Void)?

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = UIColor(white: 0, alpha: 0.45)
        card.backgroundColor = UIColor(red: 0.04, green: 0.05, blue: 0.1, alpha: 0.94)
        card.layer.cornerRadius = 22
        card.layer.borderWidth = 2
        card.layer.borderColor = UIColor(red: 1, green: 0.25, blue: 0.7, alpha: 0.9).cgColor
        addSubview(card)
        titleL.font = UIFont.systemFont(ofSize: 24, weight: .black)
        titleL.textColor = .white
        subL.font = UIFont.systemFont(ofSize: 15, weight: .bold)
        subL.textColor = UIColor(red: 0.35, green: 1, blue: 0.45, alpha: 1)
        for l in [titleL, subL] { l.adjustsFontSizeToFitWidth = true; l.minimumScaleFactor = 0.6; card.addSubview(l) }
        close.setTitle("✕", for: .normal)
        close.titleLabel?.font = UIFont.systemFont(ofSize: 24, weight: .heavy)
        close.tintColor = .white
        close.addTarget(self, action: #selector(closeTapped), for: .touchUpInside)
        card.addSubview(close)
        scroll.showsVerticalScrollIndicator = true
        scroll.indicatorStyle = .white
        card.addSubview(scroll)
    }
    required init?(coder: NSCoder) { fatalError() }

    func show(_ s: MenuSpec) {
        spec = s
        rebuild()
    }

    @objc private func closeTapped() { onClose?() }

    override func layoutSubviews() {
        super.layoutSubviews()
        let W = min(bounds.width * 0.6, 560), H = bounds.height * 0.84
        card.frame = CGRect(x: (bounds.width - W) / 2, y: (bounds.height - H) / 2, width: W, height: H)
        titleL.frame = CGRect(x: 22, y: 14, width: W - 90, height: 30)
        subL.frame = CGRect(x: 22, y: 44, width: W - 90, height: 20)
        close.frame = CGRect(x: W - 62, y: 10, width: 50, height: 50)
        scroll.frame = CGRect(x: 12, y: 72, width: W - 24, height: H - 84)
        layoutRows()
    }

    private var rows: [UIButton] = []
    private var items: [MenuItem] = []

    private func rebuild() {
        guard let s = spec else { return }
        titleL.text = s.title
        subL.text = s.subtitle()
        rows.forEach { $0.removeFromSuperview() }
        items = s.items()
        rows = items.enumerated().map { (i, it) -> UIButton in
            let b = UIButton(type: .custom)
            b.tag = i
            b.layer.cornerRadius = 12
            b.backgroundColor = it.enabled ? UIColor(white: 1, alpha: 0.08) : UIColor(white: 1, alpha: 0.03)
            b.contentHorizontalAlignment = Settings.arabic ? .right : .left
            b.titleLabel?.numberOfLines = 2
            let t = NSMutableAttributedString(string: it.title, attributes: [.font: UIFont.systemFont(ofSize: 17, weight: .heavy),
                                                                              .foregroundColor: it.enabled ? UIColor.white : UIColor(white: 1, alpha: 0.35)])
            if !it.detail.isEmpty {
                t.append(NSAttributedString(string: "\n" + it.detail, attributes: [.font: UIFont.systemFont(ofSize: 12, weight: .semibold),
                                                                                   .foregroundColor: UIColor(white: 1, alpha: it.enabled ? 0.65 : 0.3)]))
            }
            b.setAttributedTitle(t, for: .normal)
            b.contentEdgeInsets = UIEdgeInsets(top: 6, left: 16, bottom: 6, right: 16)
            b.isEnabled = it.enabled
            b.addTarget(self, action: #selector(rowTapped(_:)), for: .touchUpInside)
            scroll.addSubview(b)
            return b
        }
        layoutRows()
    }

    private func layoutRows() {
        let w = scroll.bounds.width
        var y: CGFloat = 0
        for b in rows {
            b.frame = CGRect(x: 0, y: y, width: w, height: 58)
            y += 64
        }
        scroll.contentSize = CGSize(width: w, height: y)
    }

    @objc private func rowTapped(_ b: UIButton) {
        guard b.tag < items.count else { return }
        items[b.tag].action()
        if superview != nil && !isHidden { rebuild() }
    }
}
