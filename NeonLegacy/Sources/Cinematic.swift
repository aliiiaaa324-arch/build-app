import SceneKit
import UIKit

/// Film look: colour grading LUT (teal shadows, warm highlights, soft S-curve), grain,
/// speed-driven motion blur and depth of field for close interior shots.
enum Cinematic {
    /// 3D LUT laid out as a horizontal strip (N slices of N×N, blue picks the slice).
    static func gradingLUT(miami: Bool, n: Int = 16) -> UIImage {
        let w = n * n, h = n
        var px = [UInt8](repeating: 255, count: w * h * 4)
        func curve(_ x: Float) -> Float {          // gentle filmic S-curve
            let s = x * x * (3 - 2 * x)
            return x + (s - x) * 0.35
        }
        for b in 0..<n {
            for g in 0..<n {
                for r in 0..<n {
                    var c = V3(Float(r), Float(g), Float(b)) / Float(n - 1)
                    let luma = dot3(c, V3(0.2126, 0.7152, 0.0722))
                    c = V3(curve(c.x), curve(c.y), curve(c.z))
                    // split toning: teal shadows, warm highlights (Miami warmer, New York cooler)
                    let shadow = max(0, 1 - luma * 2.2), high = max(0, luma * 1.6 - 0.6) * max(0, 1 - max(0, luma - 0.85) * 6)
                    let warmTone = miami ? V3(1.04, 1.0, 0.93) : V3(1.02, 1.0, 0.96)
                    let tealTone = miami ? V3(0.9, 1.0, 1.06) : V3(0.88, 0.98, 1.08)
                    c = c * (V3(1, 1, 1) + (tealTone - V3(1, 1, 1)) * shadow * 0.8 + (warmTone - V3(1, 1, 1)) * high)
                    // gentle vibrance
                    let l2 = dot3(c, V3(0.2126, 0.7152, 0.0722))
                    c = V3(l2, l2, l2) + (c - V3(l2, l2, l2)) * 1.06
                    let i = (g * w + b * n + r) * 4
                    px[i] = UInt8(clampf(c.x, 0, 1) * 255)
                    px[i + 1] = UInt8(clampf(c.y, 0, 1) * 255)
                    px[i + 2] = UInt8(clampf(c.z, 0, 1) * 255)
                }
            }
        }
        let cs = CGColorSpaceCreateDeviceRGB()
        let ctx = CGContext(data: &px, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: cs,
                            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
        return UIImage(cgImage: ctx.makeImage()!)
    }
}

extension World {
    func setupCinematic(miami: Bool) {
        guard let cam = cameraNode.camera else { return }
        cam.colorGrading.contents = Cinematic.gradingLUT(miami: miami)
        cam.colorGrading.intensity = 1
        cam.grainIntensity = 0.06
        cam.grainScale = 1.2
        cam.grainIsColored = false
        cam.wantsDepthOfField = false
        cam.focalBlurSampleCount = 12
    }

    /// Per-frame cinematic tuning (after the camera has moved).
    func updateCinematic(_ dt: Float) {
        guard let cam = cameraNode.camera else { return }
        let hq = Settings.quality == 1
        // motion blur only at speed in a car
        var blur: Float = 0
        if hq, let c = playerCar { blur = clampf((c.speed - 18) / 30, 0, 1) * 0.55 }
        cam.motionBlurIntensity = CGFloat(blur)
        // shallow depth of field indoors / when aiming close: focus on the player
        let dof = hq && playerCar == nil && (eco.inside != nil || aimBlend > 0.6)
        if cam.wantsDepthOfField != dof { cam.wantsDepthOfField = dof }
        if dof {
            let fd = len3(camPos - V3(player.pos.x, 1.4 + player.y, player.pos.y))
            cam.focusDistance = CGFloat(max(0.5, fd))
            cam.fStop = eco.inside != nil ? 2.8 : 4
        }
        cam.grainIntensity = CGFloat(0.04 + 0.05 * night)
    }
}
