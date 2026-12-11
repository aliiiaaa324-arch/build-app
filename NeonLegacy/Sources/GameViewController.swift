import UIKit
import SceneKit

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?

    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        let w = UIWindow(frame: UIScreen.main.bounds)
        w.rootViewController = GameViewController()
        w.makeKeyAndVisible()
        window = w
        UIApplication.shared.isIdleTimerDisabled = true
        return true
    }
}

final class GameViewController: UIViewController {
    private var scnView: SCNView!
    private(set) var world: World!
    private(set) var hud: HUDView!
    private var link: CADisplayLink?
    private var last: CFTimeInterval = 0
    private var autoShot: AutoShot?
    private var intro: IntroDirector?
    private var started = false

    override var prefersStatusBarHidden: Bool { return true }
    override var prefersHomeIndicatorAutoHidden: Bool { return true }
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { return .landscape }
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { return .all }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black
        // cover art splash while the city builds
        let splash = UIView(frame: view.bounds)
        splash.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        splash.tag = 99
        let cover = UIImageView(frame: splash.bounds)
        cover.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        cover.contentMode = .scaleAspectFill
        cover.clipsToBounds = true
        cover.image = UIImage(named: "cover.jpg")
        splash.addSubview(cover)
        let loading = UILabel()
        loading.text = L("Loading...", "جاري التحميل...")
        loading.font = UIFont.systemFont(ofSize: 16, weight: .bold)
        loading.textColor = .white
        loading.textAlignment = .center
        loading.layer.shadowColor = UIColor.black.cgColor
        loading.layer.shadowRadius = 4
        loading.layer.shadowOpacity = 0.9
        loading.layer.shadowOffset = .zero
        loading.frame = CGRect(x: 0, y: splash.bounds.height - 44, width: splash.bounds.width, height: 24)
        loading.autoresizingMask = [.flexibleWidth, .flexibleTopMargin]
        splash.addSubview(loading)
        UIView.animate(withDuration: 0.7, delay: 0, options: [.autoreverse, .repeat]) { loading.alpha = 0.3 }
        view.addSubview(splash)
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        guard !started else { return }
        started = true
        if ShotGate.enabled {
            try? FileManager.default.removeItem(at: ShotGate.docs.appendingPathComponent("done"))
        }
        // Build after the splash is on screen (hold the cover a moment so it is seen).
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.2) { self.startGame() }
    }

    private func startGame() {
        world = World()
        let v = SCNView(frame: view.bounds, options: [SCNView.Option.preferredRenderingAPI.rawValue: NSNumber(value: SCNRenderingAPI.metal.rawValue)])
        v.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        v.scene = world.scene
        v.pointOfView = world.cameraNode
        v.antialiasingMode = .multisampling2X
        v.preferredFramesPerSecond = 60
        v.isPlaying = true
        v.rendersContinuously = true
        v.isJitteringEnabled = false
        v.backgroundColor = .black
        scnView = v
        view.insertSubview(v, at: 0)
        if let splash = view.viewWithTag(99) {
            view.bringSubviewToFront(splash)
            UIView.animate(withDuration: 0.8, delay: 0.3, options: [], animations: { splash.alpha = 0 }) { _ in splash.removeFromSuperview() }
        }

        hud = HUDView(world: world)
        hud.frame = view.bounds
        hud.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(hud)

        let audio = GameAudio()
        GameAudio.shared = audio
        audio.start()

        let l = CADisplayLink(target: self, selector: #selector(tick(_:)))
        l.add(to: .main, forMode: .common)
        link = l
        applySettings()
        NotificationCenter.default.addObserver(forName: Settings.changed, object: nil, queue: .main) { [weak self] _ in self?.applySettings() }
        NotificationCenter.default.addObserver(forName: UIApplication.willResignActiveNotification, object: nil, queue: .main) { [weak self] _ in
            guard let w = self?.world, w.eco.loaded, w.missionTitle.isEmpty else { return }
            w.saveGame()
        }

        if let splash = view.viewWithTag(99) { view.bringSubviewToFront(splash) }
        let skipIntro = ProcessInfo.processInfo.arguments.contains("-nointro")
        if skipIntro {
            GameAudio.shared?.enableDefaultRadio()
            if ShotGate.enabled { startAutoShot() } else { world.loadGame() }
        } else {
            let intro = IntroDirector(world: world, view: v, hud: hud, host: view)
            intro.onFinish = { [weak self] in
                guard let self = self else { return }
                self.intro = nil
                GameAudio.shared?.enableDefaultRadio()
                if ShotGate.enabled { self.startAutoShot() } else { self.world.loadGame() }
            }
            self.intro = intro
            intro.start()
            if let splash = view.viewWithTag(99) { view.bringSubviewToFront(splash) }
        }
    }

    private func startAutoShot() {
        guard let v = scnView else { return }
        autoShot = AutoShot(world: world, view: v, hud: hud)
        autoShot?.start()
    }

    /// Frame rate (30/60/120) and graphics quality from the phone settings.
    private func applySettings() {
        let fps = Settings.fps
        scnView?.preferredFramesPerSecond = fps
        if #available(iOS 15.0, *) {
            link?.preferredFrameRateRange = CAFrameRateRange(minimum: Float(min(30, fps)), maximum: Float(fps), preferred: Float(fps))
        } else {
            link?.preferredFramesPerSecond = fps
        }
        let hq = Settings.quality == 1
        scnView?.antialiasingMode = hq ? .multisampling2X : .none
        scnView?.contentScaleFactor = UIScreen.main.nativeScale * (hq ? 1 : 0.8)
        world?.applyQuality(high: hq)
        hud?.setNeedsLayout()
    }

    @objc private func tick(_ l: CADisplayLink) {
        let now = l.timestamp
        let dt = last == 0 ? 1.0 / 60 : now - last
        last = now
        intro?.update(Float(min(dt, 1.0 / 20)))
        if !hud.menuOpen { world.update(Float(dt)) }
        GameAudio.shared?.update(world: world, dt: Float(dt))
        hud.refresh(dt: dt)
    }
}
