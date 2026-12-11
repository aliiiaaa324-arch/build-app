import UIKit

/// All textures are painted at runtime with CoreGraphics (no external art needed).
enum Tex {
    static let bayWidth: Float = 3.4      // metres per window bay
    static let floorHeight: Float = 3.5   // metres per floor
    static let baysPerTile: Float = 4     // texture holds 4 x 4 bays

    private static var cache: [String: UIImage] = [:]

    private static func render(_ key: String, _ w: Int, _ h: Int, opaque: Bool = true, _ draw: (CGContext, CGSize) -> Void) -> UIImage {
        if let c = cache[key] { return c }
        let fmt = UIGraphicsImageRendererFormat()
        fmt.scale = 1; fmt.preferredRange = .standard
        fmt.opaque = opaque
        let size = CGSize(width: w, height: h)
        let img = UIGraphicsImageRenderer(size: size, format: fmt).image { ctx in draw(ctx.cgContext, size) }.rgba
        cache[key] = img
        return img
    }

    static func noise(_ ctx: CGContext, _ size: CGSize, count: Int, alpha: CGFloat, seed: UInt64, dark: Bool = true, maxSize: CGFloat = 3) {
        var r = RNG(seed)
        for _ in 0..<count {
            let x = CGFloat(r.float()) * size.width, y = CGFloat(r.float()) * size.height
            let s = CGFloat(r.range(1, Float(maxSize)))
            let v = dark ? CGFloat(r.range(0, 0.3)) : CGFloat(r.range(0.7, 1))
            ctx.setFillColor(UIColor(white: v, alpha: alpha * CGFloat(r.float())).cgColor)
            ctx.fill(CGRect(x: x, y: y, width: s, height: s))
        }
    }

    // MARK: facades — style: 0 masonry (NY prewar), 1 glass curtain wall, 2 Miami art deco, 3 brick walk-up
    struct Facade { let diffuse: UIImage; let emission: UIImage; let roughness: UIImage; let metalness: UIImage; let normal: UIImage }

    /// Loads a bundled jpg once, as RGBA8.
    static func bundled(_ name: String) -> UIImage? {
        if let c = cache[name] { return c }
        guard let path = Bundle.main.path(forResource: name, ofType: "jpg"), let img = UIImage(contentsOfFile: path) else { return nil }
        let out = img.rgba
        cache[name] = out
        return out
    }

    /// Tangent-space normal map (OpenGL convention) from a height image (white = high).
    static func normalMap(fromHeight img: UIImage, strength: Float, key: String) -> UIImage {
        if let c = cache[key] { return c }
        guard let cg = img.cgImage else { return img }
        let w = cg.width, h = cg.height
        var src = [UInt8](repeating: 0, count: w * h * 4)
        let cs = CGColorSpaceCreateDeviceRGB()
        let info = CGImageAlphaInfo.premultipliedLast.rawValue
        src.withUnsafeMutableBytes { buf in
            if let ctx = CGContext(data: buf.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: cs, bitmapInfo: info) {
                ctx.draw(cg, in: CGRect(x: 0, y: 0, width: w, height: h))
            }
        }
        func hgt(_ x: Int, _ y: Int) -> Float {
            let xx = (x + w) % w, yy = (y + h) % h
            return Float(src[(yy * w + xx) * 4]) / 255
        }
        var dst = [UInt8](repeating: 255, count: w * h * 4)
        for y in 0..<h {
            for x in 0..<w {
                let dx = (hgt(x + 1, y) - hgt(x - 1, y)) * strength
                let dy = (hgt(x, y + 1) - hgt(x, y - 1)) * strength
                // memory row 0 is the top of the image: +y in memory is down, OpenGL normal maps want green = up
                var n = V3(-dx, dy, 1)
                n = norm3(n)
                let i = (y * w + x) * 4
                dst[i] = UInt8(clampf(n.x * 0.5 + 0.5, 0, 1) * 255)
                dst[i + 1] = UInt8(clampf(n.y * 0.5 + 0.5, 0, 1) * 255)
                dst[i + 2] = UInt8(clampf(n.z * 0.5 + 0.5, 0, 1) * 255)
                dst[i + 3] = 255
            }
        }
        var out = img
        dst.withUnsafeMutableBytes { buf in
            if let ctx = CGContext(data: buf.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: cs, bitmapInfo: info),
               let made = ctx.makeImage() {
                out = UIImage(cgImage: made)
            }
        }
        cache[key] = out
        return out
    }

    static func facade(_ style: Int) -> Facade {
        // photo-real atlases (CC0 wall scans + composited windows) when bundled
        if let d = bundled("fc_\(style)_d"), let n = bundled("fc_\(style)_n"), let r = bundled("fc_\(style)_r"),
           let m = bundled("fc_\(style)_m"), let e = bundled("fc_\(style)_e") {
            return Facade(diffuse: d, emission: e, roughness: r, metalness: m, normal: n)
        }
        let S = 512
        let bay = CGFloat(S) / 4
        func windowRects(_ col: Int, _ row: Int) -> [CGRect] {
            let x = CGFloat(col) * bay, y = CGFloat(row) * bay
            switch style {
            case 1: return [CGRect(x: x + 3, y: y + 3, width: bay - 6, height: bay - 10)]
            case 2:
                // horizontal "eyebrow" windows typical of Miami Beach deco
                return [CGRect(x: x + bay * 0.14, y: y + bay * 0.3, width: bay * 0.72, height: bay * 0.42)]
            case 3: return [CGRect(x: x + bay * 0.22, y: y + bay * 0.18, width: bay * 0.24, height: bay * 0.55),
                            CGRect(x: x + bay * 0.56, y: y + bay * 0.18, width: bay * 0.24, height: bay * 0.55)]
            default: return [CGRect(x: x + bay * 0.2, y: y + bay * 0.16, width: bay * 0.6, height: bay * 0.6)]
            }
        }
        let diffuse = render("facade_d\(style)", S, S) { ctx, size in
            ctx.setFillColor(UIColor(white: style == 1 ? 0.75 : 0.92, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            noise(ctx, size, count: 3000, alpha: 0.10, seed: UInt64(style + 11))
            if style == 3 {   // brick courses
                ctx.setStrokeColor(UIColor(white: 0.6, alpha: 0.35).cgColor)
                ctx.setLineWidth(1)
                var y: CGFloat = 0
                while y < size.height { ctx.move(to: CGPoint(x: 0, y: y)); ctx.addLine(to: CGPoint(x: size.width, y: y)); y += 6 }
                ctx.strokePath()
            }
            if style == 2 {   // deco bands
                ctx.setFillColor(UIColor(white: 1, alpha: 0.9).cgColor)
                for row in 0..<4 { ctx.fill(CGRect(x: 0, y: CGFloat(row) * bay + bay * 0.78, width: size.width, height: bay * 0.07)) }
            }
            if style == 0 {   // cornice line per floor
                ctx.setFillColor(UIColor(white: 0.7, alpha: 0.6).cgColor)
                for row in 0..<4 { ctx.fill(CGRect(x: 0, y: CGFloat(row) * bay + bay * 0.88, width: size.width, height: 4)) }
            }
            var r = RNG(UInt64(style + 3))
            for row in 0..<4 {
                for col in 0..<4 {
                    for w in windowRects(col, row) {
                        let tone = CGFloat(r.range(0.10, 0.22))
                        let glass = style == 1 ? UIColor(red: tone * 0.9, green: tone * 1.15, blue: tone * 1.45, alpha: 1)
                                               : UIColor(red: tone, green: tone * 1.08, blue: tone * 1.2, alpha: 1)
                        ctx.setFillColor(glass.cgColor)
                        ctx.fill(w)
                        // sky reflection gradient on the upper part
                        ctx.setFillColor(UIColor(red: 0.6, green: 0.7, blue: 0.85, alpha: style == 1 ? 0.10 : 0.05).cgColor)
                        ctx.fill(CGRect(x: w.minX, y: w.minY, width: w.width, height: w.height * 0.35))
                        // blinds / curtains
                        if r.chance(0.35) {
                            ctx.setFillColor(UIColor(white: CGFloat(r.range(0.55, 0.85)), alpha: 0.5).cgColor)
                            ctx.fill(CGRect(x: w.minX, y: w.minY, width: w.width, height: w.height * CGFloat(r.range(0.2, 0.7))))
                        }
                        ctx.setStrokeColor(UIColor(white: style == 1 ? 0.85 : 0.35, alpha: 1).cgColor)
                        ctx.setLineWidth(style == 1 ? 3 : 2)
                        ctx.stroke(w)
                        if style != 1 {   // mullion
                            ctx.move(to: CGPoint(x: w.midX, y: w.minY)); ctx.addLine(to: CGPoint(x: w.midX, y: w.maxY))
                            ctx.strokePath()
                        }
                    }
                }
            }
        }
        let emission = render("facade_e\(style)", S, S) { ctx, size in
            ctx.setFillColor(UIColor.black.cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            var r = RNG(UInt64(style * 7 + 5))
            for row in 0..<4 {
                for col in 0..<4 {
                    for w in windowRects(col, row) where r.chance(style == 1 ? 0.5 : 0.42) {
                        let warm = r.chance(0.8)
                        let k = CGFloat(r.range(0.55, 1))
                        let c = warm ? UIColor(red: k, green: k * 0.78, blue: k * 0.48, alpha: 1)
                                     : UIColor(red: k * 0.7, green: k * 0.85, blue: k, alpha: 1)
                        ctx.setFillColor(c.cgColor)
                        ctx.fill(w.insetBy(dx: 2, dy: 2))
                    }
                }
            }
        }
        let rough = render("facade_r\(style)", S, S) { ctx, size in
            ctx.setFillColor(UIColor(white: style == 1 ? 0.5 : 0.85, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            ctx.setFillColor(UIColor(white: 0.08, alpha: 1).cgColor)
            for row in 0..<4 { for col in 0..<4 { for w in windowRects(col, row) { ctx.fill(w) } } }
        }
        // glass is reflective, walls are not
        let metal = render("facade_m\(style)", S, S) { ctx, size in
            ctx.setFillColor(UIColor(white: style == 1 ? 0.15 : 0.0, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            ctx.setFillColor(UIColor(white: style == 1 ? 0.75 : 0.55, alpha: 1).cgColor)
            for row in 0..<4 { for col in 0..<4 { for w in windowRects(col, row) { ctx.fill(w.insetBy(dx: 2, dy: 2)) } } }
        }
        // relief: walls proud, frames slightly lower, glass recessed; floor ledges stick out
        let height = render("facade_h\(style)", S, S) { ctx, size in
            ctx.setFillColor(UIColor(white: 0.75, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            if style == 0 || style == 2 {
                ctx.setFillColor(UIColor(white: 1, alpha: 1).cgColor)
                for row in 0..<4 { ctx.fill(CGRect(x: 0, y: CGFloat(row) * bay + bay * (style == 2 ? 0.78 : 0.88), width: size.width, height: style == 2 ? bay * 0.07 : 5)) }
            }
            if style == 3 {
                ctx.setFillColor(UIColor(white: 0.62, alpha: 1).cgColor)
                var y: CGFloat = 0
                while y < size.height { ctx.fill(CGRect(x: 0, y: y, width: size.width, height: 1)); y += 6 }
            }
            for row in 0..<4 {
                for col in 0..<4 {
                    for w in windowRects(col, row) {
                        ctx.setFillColor(UIColor(white: 0.45, alpha: 1).cgColor)
                        ctx.fill(w)
                        ctx.setFillColor(UIColor(white: 0.15, alpha: 1).cgColor)
                        ctx.fill(w.insetBy(dx: 3, dy: 3))
                    }
                }
            }
        }
        let normal = normalMap(fromHeight: height, strength: style == 1 ? 2 : 4, key: "facade_n\(style)")
        return Facade(diffuse: diffuse, emission: emission, roughness: rough, metalness: metal, normal: normal)
    }

    // MARK: ground
    static func asphalt() -> UIImage {
        return render("asphalt", 256, 256) { ctx, size in
            ctx.setFillColor(UIColor(white: 0.20, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            noise(ctx, size, count: 6000, alpha: 0.35, seed: 1)
            noise(ctx, size, count: 2500, alpha: 0.18, seed: 2, dark: false, maxSize: 2)
            var r = RNG(9)   // cracks & patches
            for _ in 0..<5 {
                ctx.setFillColor(UIColor(white: CGFloat(r.range(0.12, 0.17)), alpha: 0.6).cgColor)
                ctx.fill(CGRect(x: CGFloat(r.range(0, 220)), y: CGFloat(r.range(0, 220)), width: CGFloat(r.range(20, 60)), height: CGFloat(r.range(20, 60))))
            }
        }
    }

    static func sidewalk(miami: Bool) -> UIImage {
        return render("sidewalk\(miami)", 256, 256) { ctx, size in
            ctx.setFillColor((miami ? UIColor(red: 0.80, green: 0.77, blue: 0.72, alpha: 1) : UIColor(white: 0.62, alpha: 1)).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            noise(ctx, size, count: 4000, alpha: 0.18, seed: 3)
            ctx.setStrokeColor(UIColor(white: 0.35, alpha: 0.45).cgColor)
            ctx.setLineWidth(2)
            for i in 0...4 {
                let p = CGFloat(i) * size.width / 4
                ctx.move(to: CGPoint(x: p, y: 0)); ctx.addLine(to: CGPoint(x: p, y: size.height))
                ctx.move(to: CGPoint(x: 0, y: p)); ctx.addLine(to: CGPoint(x: size.width, y: p))
            }
            ctx.strokePath()
        }
    }

    static func grass() -> UIImage {
        return render("grass", 256, 256) { ctx, size in
            ctx.setFillColor(UIColor(red: 0.24, green: 0.42, blue: 0.16, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            var r = RNG(4)
            for _ in 0..<5000 {
                let g = CGFloat(r.range(0.3, 0.6))
                ctx.setFillColor(UIColor(red: g * 0.5, green: g, blue: g * 0.3, alpha: 0.5).cgColor)
                ctx.fill(CGRect(x: CGFloat(r.float()) * size.width, y: CGFloat(r.float()) * size.height, width: 1, height: CGFloat(r.range(1, 4))))
            }
        }
    }

    static func sand() -> UIImage {
        return render("sand", 256, 256) { ctx, size in
            ctx.setFillColor(UIColor(red: 0.91, green: 0.84, blue: 0.68, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            noise(ctx, size, count: 7000, alpha: 0.18, seed: 5, maxSize: 2)
            noise(ctx, size, count: 3000, alpha: 0.25, seed: 6, dark: false, maxSize: 2)
        }
    }

    static func plaza(miami: Bool) -> UIImage {
        return render("plaza\(miami)", 256, 256) { ctx, size in
            ctx.setFillColor((miami ? UIColor(red: 0.85, green: 0.78, blue: 0.70, alpha: 1) : UIColor(red: 0.55, green: 0.42, blue: 0.40, alpha: 1)).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            noise(ctx, size, count: 3000, alpha: 0.15, seed: 7)
            ctx.setStrokeColor(UIColor(white: 0.9, alpha: 0.35).cgColor)
            ctx.setLineWidth(1.5)
            for i in 0...8 {
                let p = CGFloat(i) * size.width / 8
                ctx.move(to: CGPoint(x: p, y: 0)); ctx.addLine(to: CGPoint(x: p, y: size.height))
                ctx.move(to: CGPoint(x: 0, y: p)); ctx.addLine(to: CGPoint(x: size.width, y: p))
            }
            ctx.strokePath()
        }
    }

    // MARK: advertising — fictional brands
    static let brands: [(name: String, tag: String, bg1: UInt32, bg2: UInt32, fg: UInt32)] = [
        ("NEON COLA", "Taste the night", 0xC8102E, 0x5A0010, 0xFFFFFF),
        ("SKYLINE AIR", "Miami  ✈  New York  •  hourly", 0x0B3D91, 0x1E88E5, 0xFFFFFF),
        ("VOLTA GT", "0-100 in 2.9s. Electric.", 0x111111, 0x3A3A3A, 0x00E5FF),
        ("LUXE No.9", "Parfum", 0x1A1A1A, 0x6B5B3E, 0xE8D3A2),
        ("PULSE", "Music. Everywhere.", 0x7B1FA2, 0xE040FB, 0xFFFFFF),
        ("ORBIT X", "The phone that sees in the dark", 0x000000, 0x263238, 0xFFFFFF),
        ("STARLIGHT", "Now playing on Broadway", 0x4A148C, 0x000000, 0xFFD54F),
        ("KAI RUNNERS", "Run the city", 0xFF6F00, 0xFFA000, 0x111111),
        ("BANCO DORADO", "Your money. Golden.", 0x1B5E20, 0x0D3311, 0xFFD700),
        ("OCEAN BREEZE", "Caribbean rum", 0x00838F, 0x4DD0E1, 0xFFFFFF),
        ("METRO NEWS 24", "The truth, live", 0xB71C1C, 0x212121, 0xFFFFFF),
        ("KANE INDUSTRIES", "Building tomorrow", 0x263238, 0x546E7A, 0xCFD8DC),
        ("NOVA BURGER", "Open 24/7", 0xFFC107, 0xFF5722, 0x3E2723),
        ("METRO TAXI", "Tap. Ride. Arrive.", 0xFDD835, 0xF9A825, 0x111111),
        ("SOLEIL", "Sunglasses", 0xFF8A65, 0xFFD180, 0x3E2723),
        ("NEON LEGACY", "The city never forgets", 0x0D0221, 0x7A00FF, 0xFF2EA6),
    ]

    static func ad(_ index: Int, wide: Bool = true) -> UIImage {
        let b = brands[((index % brands.count) + brands.count) % brands.count]
        let w = wide ? 512 : 256, h = wide ? 256 : 512
        return render("ad\(index % brands.count)_\(wide)", w, h) { ctx, size in
            let cs = CGColorSpaceCreateDeviceRGB()
            let colors = [UIColor(hex: b.bg1).cgColor, UIColor(hex: b.bg2).cgColor] as CFArray
            if let g = CGGradient(colorsSpace: cs, colors: colors, locations: [0, 1]) {
                ctx.drawLinearGradient(g, start: .zero, end: CGPoint(x: size.width, y: size.height), options: [])
            }
            // decorative shapes
            var r = RNG(UInt64(index + 100))
            for _ in 0..<6 {
                ctx.setFillColor(UIColor(white: 1, alpha: CGFloat(r.range(0.03, 0.12))).cgColor)
                let s = CGFloat(r.range(60, 260))
                ctx.fillEllipse(in: CGRect(x: CGFloat(r.float()) * size.width - s / 2, y: CGFloat(r.float()) * size.height - s / 2, width: s, height: s))
            }
            let para = NSMutableParagraphStyle()
            para.alignment = .center
            let titleSize: CGFloat = wide ? (b.name.count > 10 ? 58 : 76) : 52
            let font = UIFont(name: "AvenirNext-Heavy", size: titleSize) ?? UIFont.systemFont(ofSize: titleSize, weight: .black)
            let shadow = NSShadow()
            shadow.shadowColor = UIColor(hex: b.fg, alpha: 0.8)
            shadow.shadowBlurRadius = 14
            let title = NSAttributedString(string: b.name, attributes: [.font: font, .foregroundColor: UIColor(hex: b.fg), .paragraphStyle: para, .shadow: shadow])
            let tsz = title.boundingRect(with: CGSize(width: size.width - 20, height: size.height), options: .usesLineFragmentOrigin, context: nil)
            title.draw(with: CGRect(x: 10, y: size.height * 0.42 - tsz.height / 2, width: size.width - 20, height: tsz.height), options: .usesLineFragmentOrigin, context: nil)
            let tagFont = UIFont(name: "AvenirNext-DemiBold", size: wide ? 26 : 24) ?? UIFont.systemFont(ofSize: 26, weight: .semibold)
            let tag = NSAttributedString(string: b.tag, attributes: [.font: tagFont, .foregroundColor: UIColor(hex: b.fg, alpha: 0.9), .paragraphStyle: para])
            tag.draw(with: CGRect(x: 10, y: size.height * 0.72, width: size.width - 20, height: 80), options: .usesLineFragmentOrigin, context: nil)
            ctx.setStrokeColor(UIColor(white: 0, alpha: 0.6).cgColor)
            ctx.setLineWidth(8)
            ctx.stroke(CGRect(origin: .zero, size: size))
        }
    }

    /// Neon sign text on black (used as emission so only the letters glow).
    static func neon(_ text: String, color: UInt32, script: Bool = true) -> UIImage {
        return render("neon_\(text)_\(color)", 1024, 256) { ctx, size in
            ctx.setFillColor(UIColor.black.cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            let para = NSMutableParagraphStyle()
            para.alignment = .center
            let fname = script ? "SnellRoundhand-Black" : "Futura-CondensedExtraBold"
            let font = UIFont(name: fname, size: 150) ?? UIFont.systemFont(ofSize: 140, weight: .heavy)
            for (blur, alpha) in [(CGFloat(40), CGFloat(0.9)), (CGFloat(14), CGFloat(1)), (CGFloat(0), CGFloat(1))] {
                let sh = NSShadow()
                sh.shadowColor = UIColor(hex: color, alpha: alpha)
                sh.shadowBlurRadius = blur
                let fg: UIColor = blur == 0 ? UIColor(white: 1, alpha: 0.95) : UIColor(hex: color)
                let s = NSAttributedString(string: text, attributes: [.font: font, .foregroundColor: fg, .shadow: sh, .paragraphStyle: para])
                let r = s.boundingRect(with: size, options: .usesLineFragmentOrigin, context: nil)
                s.draw(with: CGRect(x: 0, y: (size.height - r.height) / 2, width: size.width, height: r.height), options: .usesLineFragmentOrigin, context: nil)
            }
        }
    }

    static func streetSign(_ text: String) -> UIImage {
        return render("sign_\(text)", 256, 64) { ctx, size in
            ctx.setFillColor(UIColor(red: 0.0, green: 0.42, blue: 0.24, alpha: 1).cgColor)
            ctx.fill(CGRect(origin: .zero, size: size))
            ctx.setStrokeColor(UIColor.white.cgColor)
            ctx.setLineWidth(3)
            ctx.stroke(CGRect(origin: .zero, size: size).insetBy(dx: 4, dy: 4))
            let para = NSMutableParagraphStyle(); para.alignment = .center
            let f = UIFont(name: "HelveticaNeue-Bold", size: 30) ?? UIFont.boldSystemFont(ofSize: 30)
            NSAttributedString(string: text, attributes: [.font: f, .foregroundColor: UIColor.white, .paragraphStyle: para])
                .draw(in: CGRect(x: 4, y: 14, width: size.width - 8, height: 40))
        }
    }

    // MARK: sky (equirectangular gradient: top row = zenith, middle = horizon)
    static func sky(zenith: UIColor, horizon: UIColor, ground: UIColor, sunDir: V3?, sunColor: UIColor, stars: Float,
                    clouds: Float = 0.3, cloudLit: UIColor = .white, cloudShade: UIColor = .gray, drift: Float = 0) -> UIImage {
        let fmt = UIGraphicsImageRendererFormat()
        fmt.scale = 1; fmt.preferredRange = .standard
        fmt.opaque = true
        let size = CGSize(width: 1024, height: 512)
        let img = UIGraphicsImageRenderer(size: size, format: fmt).image { c in
            let ctx = c.cgContext
            let cs = CGColorSpaceCreateDeviceRGB()
            defer {
                // cumulus / overcast layer above the horizon, drifting slowly with time
                if clouds > 0.02 {
                    var r = RNG(901)
                    let count = Int(40 + 220 * clouds)
                    let shift = CGFloat(drift).truncatingRemainder(dividingBy: size.width)
                    for i in 0..<count {
                        let cy = CGFloat(r.range(0.16, 0.47)) * size.height
                        let near = (cy / (size.height * 0.5))                // closer to horizon = flatter, smaller
                        let w = CGFloat(r.range(40, 150)) * (1.2 - near * 0.6) * CGFloat(0.7 + clouds * 0.6)
                        let h = w * CGFloat(r.range(0.25, 0.45)) * (1.1 - near * 0.5)
                        var cx = CGFloat(r.float()) * size.width + shift * (0.6 + near * 0.4)
                        cx = cx.truncatingRemainder(dividingBy: size.width)
                        let puffs = 3 + i % 4
                        for k in 0..<puffs {
                            let ox = CGFloat(k) * w * 0.28 - w * 0.4
                            let oy = -CGFloat(r.range(0, 0.35)) * h
                            let rect = CGRect(x: cx + ox, y: cy + oy - h / 2, width: w * 0.6, height: h)
                            let a = CGFloat(0.10 + 0.22 * clouds)
                            ctx.setFillColor(cloudShade.withAlphaComponent(a).cgColor)
                            ctx.fillEllipse(in: rect.offsetBy(dx: 0, dy: h * 0.18))
                            ctx.setFillColor(cloudLit.withAlphaComponent(a * 0.9).cgColor)
                            ctx.fillEllipse(in: rect.insetBy(dx: w * 0.05, dy: h * 0.12).offsetBy(dx: 0, dy: -h * 0.08))
                            if cx + ox + w > size.width {   // wrap around the seam
                                ctx.fillEllipse(in: rect.offsetBy(dx: -size.width, dy: 0))
                            }
                        }
                    }
                    if clouds > 0.6 {   // overcast sheet
                        ctx.setFillColor(cloudShade.withAlphaComponent(CGFloat((clouds - 0.6) * 1.6)).cgColor)
                        ctx.fill(CGRect(x: 0, y: 0, width: size.width, height: size.height * 0.5))
                    }
                }
            }
            if let g = CGGradient(colorsSpace: cs, colors: [zenith.cgColor, horizon.cgColor] as CFArray, locations: [0, 1]) {
                ctx.drawLinearGradient(g, start: CGPoint(x: 0, y: 0), end: CGPoint(x: 0, y: size.height * 0.5), options: [])
            }
            if let g = CGGradient(colorsSpace: cs, colors: [horizon.cgColor, ground.cgColor] as CFArray, locations: [0, 1]) {
                ctx.drawLinearGradient(g, start: CGPoint(x: 0, y: size.height * 0.5), end: CGPoint(x: 0, y: size.height * 0.62), options: [.drawsAfterEndLocation])
            }
            if stars > 0.05 {
                var r = RNG(77)
                for _ in 0..<900 {
                    let y = CGFloat(r.float()) * size.height * 0.45
                    let a = CGFloat(stars) * CGFloat(r.range(0.3, 1))
                    ctx.setFillColor(UIColor(white: 1, alpha: a).cgColor)
                    ctx.fill(CGRect(x: CGFloat(r.float()) * size.width, y: y, width: 1, height: 1))
                }
            }
            if let s = sunDir, s.y > -0.15 {
                // equirect: u = atan2(x, -z) ... SceneKit maps -Z to the image centre.
                let u = CGFloat(0.5 + atan2(s.x, -s.z) / (2 * Float.pi)) * size.width
                let v = CGFloat(0.5 - asin(clampf(s.y, -1, 1)) / Float.pi) * size.height
                for (rad, alpha) in [(CGFloat(120), CGFloat(0.16)), (CGFloat(44), CGFloat(0.42)), (CGFloat(11), CGFloat(1))] {
                    ctx.setFillColor(sunColor.withAlphaComponent(alpha).cgColor)
                    ctx.fillEllipse(in: CGRect(x: u - rad, y: v - rad, width: rad * 2, height: rad * 2))
                }
            }
        }
        return img.rgba
    }

    /// Soft streak used by rain particles.
    static func raindrop() -> UIImage {
        return render("raindrop", 8, 64, opaque: false) { ctx, size in
            let cs = CGColorSpaceCreateDeviceRGB()
            let cols = [UIColor(white: 1, alpha: 0).cgColor, UIColor(white: 1, alpha: 0.9).cgColor, UIColor(white: 1, alpha: 0).cgColor] as CFArray
            if let g = CGGradient(colorsSpace: cs, colors: cols, locations: [0, 0.6, 1]) {
                ctx.drawLinearGradient(g, start: CGPoint(x: 0, y: 0), end: CGPoint(x: 0, y: size.height), options: [])
            }
        }
    }
}
