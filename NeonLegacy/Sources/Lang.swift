import Foundation

/// Player-facing settings, persisted in UserDefaults.
enum Settings {
    private static let d = UserDefaults.standard

    /// English is the original language; Arabic is the optional translation.
    static var arabic: Bool {
        get { return d.bool(forKey: "lang_ar") }
        set { d.set(newValue, forKey: "lang_ar"); NotificationCenter.default.post(name: Settings.changed, object: nil) }
    }
    /// Target frame rate: 30, 60 or 120 (ProMotion).
    static var fps: Int {
        get { let v = d.integer(forKey: "fps"); return [30, 60, 120].contains(v) ? v : 60 }
        set { d.set(newValue, forKey: "fps"); NotificationCenter.default.post(name: Settings.changed, object: nil) }
    }
    /// 0 = performance (battery), 1 = quality.
    static var quality: Int {
        get { return d.object(forKey: "quality") == nil ? 1 : d.integer(forKey: "quality") }
        set { d.set(newValue, forKey: "quality"); NotificationCenter.default.post(name: Settings.changed, object: nil) }
    }
    static let changed = Notification.Name("NeonSettingsChanged")
}

/// Localised string: English original, Arabic translation.
@inline(__always) func L(_ en: String, _ ar: String) -> String { return Settings.arabic ? ar : en }
