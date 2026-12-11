import SceneKit
import UIKit
import simd

enum HumanRole { case civilian, tourist, jogger, cop, player }
enum HumanState { case walking, idle, fleeing, dead, inCar, arresting, knocked }

final class Human {
    let node = SCNNode()
    let role: HumanRole
    private let hips = SCNNode()
    private let torso = SCNNode()
    private let headN = SCNNode()
    private let armL = SCNNode(), armR = SCNNode(), legL = SCNNode(), legR = SCNNode()
    private let elbowL = SCNNode(), elbowR = SCNNode(), kneeL = SCNNode(), kneeR = SCNNode()
    private let footL = SCNNode(), footR = SCNNode()
    private let gun = SCNNode()
    /// 0 none, 1 pistol, 2 SMG, 3 rifle, 4 shotgun, 5 bat: drives the pose and the weapon in the hand.
    var weaponPose = 0 { didSet { if oldValue != weaponPose { updateGunModel() } } }
    var aiming = false
    var recoil: Float = 0
    /// 0..1 progress of a reload (0 = not reloading).
    var reload: Float = 0
    /// Seconds left with hands raised (civilian held at gunpoint).
    var handsUp: Float = 0
    // look (player characters)
    private var skinMat = SCNMaterial(), shirtMat = SCNMaterial(), pantsMat = SCNMaterial(), hairMat = SCNMaterial()
    private let longHair = SCNNode()
    private var shortHair: SCNNode?
    private var bust: [SCNNode] = []
    // realistic skinned body (HumanSkin): the pivots above are its bones
    private let torsoBone = SCNNode()
    private var skinNode: SCNNode?
    private var restHipY: Float = 0
    private var headOffset = V3(0, 0, 0)
    private var lookMats: [String: SCNMaterial] = [:]
    private var female = false
    private var bulk: Float = 1
    private var torsoLen: Float = 0.5
    private var lean: Float = 0
    private var lastHeading: Float = 0
    private var turnRate: Float = 0
    let height: Float

    var pos = V2(0, 0)
    var y: Float = 0
    var vy: Float = 0
    var heading: Float = 0
    var vel = V2(0, 0)
    var state: HumanState = .walking
    var health: Float = 100
    var armor: Float = 0
    var phase: Float = 0
    var punchTimer: Float = 0
    var deadTimer: Float = 0
    var stateTimer: Float = 0
    weak var car: Car?
    var tumble: Float = 0
    var tumbleAxis: Float = 1

    // sidewalk wandering
    var edge = -1
    var forward = true
    var along: Float = 0
    var side: Float = 1
    var idleSpot = V2(0, 0)
    var panicFrom = V2(0, 0)
    var walkSpeed: Float = 1.35
    var pose = 0   // idle pose: 0 stand, 1 sit (beach), 2 lie (towel)

    var isDead: Bool { return state == .dead }

    init(role: HumanRole, seed: UInt64, miami: Bool) {
        self.role = role
        var r = RNG(seed)
        height = role == .player ? 1.8 : r.range(1.58, 1.92)
        let skins: [UInt32] = [0xF1C27D, 0xE0AC69, 0xC68642, 0x8D5524, 0x5C3A1E, 0xFFDBAC, 0xD9A066, 0x704214]
        let skin = UIColor(hex: skins[r.int(skins.count)])
        var shirtC: UIColor
        var pantsC: UIColor
        switch role {
        case .cop:
            shirtC = UIColor(hex: 0x1A2A4F); pantsC = UIColor(hex: 0x141C33)
        case .player:
            shirtC = UIColor(hex: 0x2B2B2B); pantsC = UIColor(hex: 0x37474F)
        case .jogger:
            shirtC = UIColor(hex: [0xFF5252, 0x40C4FF, 0x69F0AE, 0xFFD740, 0xE040FB][r.int(5)]); pantsC = UIColor(hex: 0x212121)
        default:
            let shirts: [UInt32] = miami ? [0xFFFFFF, 0xFF8A80, 0x80D8FF, 0xFFFF8D, 0xB9F6CA, 0xFF80AB, 0xFFD180, 0x1DE9B6, 0xF5F5F5]
                                         : [0x212121, 0x424242, 0x37474F, 0x5D4037, 0x1A237E, 0x880E4F, 0xECEFF1, 0x455A64, 0x6D4C41, 0x263238]
            let pants: [UInt32] = miami ? [0xF5F5DC, 0x1565C0, 0x8D6E63, 0xFFFFFF, 0x26A69A] : [0x1B1B1B, 0x263238, 0x3E2723, 0x283593, 0x424242]
            shirtC = UIColor(hex: shirts[r.int(shirts.count)]); pantsC = UIColor(hex: pants[r.int(pants.count)])
        }
        let hairC = UIColor(hex: [0x1B1B1B, 0x3E2723, 0x5D4037, 0xA1887F, 0xD7CCC8, 0x212121, 0xBF8040][r.int(7)])
        let skinM = Mat.pbr(skin, rough: 0.6)
        let shirtM = Mat.pbr(shirtC, rough: 0.85)
        let pantsM = Mat.pbr(pantsC, rough: 0.9)
        let hairM = Mat.pbr(hairC, rough: 0.8)
        let shoeM = Mat.pbr(UIColor(white: 0.08, alpha: 1), rough: 0.6)
        let soleM = Mat.pbr(UIColor(white: r.chance(0.6) ? 0.92 : 0.15, alpha: 1), rough: 0.8)
        skinMat = skinM; shirtMat = shirtM; pantsMat = pantsM; hairMat = hairM
        // fabric weave (CC0 scans): jersey on shirts, denim on trousers; skin a little glossier
        for (m, tex, k) in [(shirtM, "ph_jersey_nrm", Float(7)), (pantsM, "ph_denim_nrm", Float(5))] {
            if let n = Tex.bundled(tex) {
                m.normal.contents = n
                m.normal.intensity = 0.7
                m.normal.wrapS = .repeat; m.normal.wrapT = .repeat
                m.normal.contentsTransform = SCNMatrix4MakeScale(k, k, 1)
                m.normal.mipFilter = .linear
            }
        }
        skinM.roughness.contents = 0.48
        hairM.roughness.contents = 0.55
        hairM.metalness.contents = 0.08

        let H = height
        let legLen = H * 0.47, torsoLen = H * 0.3, headR = H * 0.062
        let bulk = r.range(0.92, 1.12) * (role == .cop ? 1.08 : 1)
        hips.position = SCNVector3(0, legLen, 0)
        restHipY = legLen
        node.addChildNode(hips)
        hips.addChildNode(torsoBone)
        // torso: one smooth mesh from the pelvis to the neck (shirt above the belt, pants below)
        female = role == .player ? false : (role != .cop && r.chance(0.45))
        self.bulk = bulk
        self.torsoLen = torsoLen
        torso.geometry = BodyMesh.instance(BodyMesh.torso(female: female), [shirtM, pantsM])
        torso.scale = SCNVector3(bulk, torsoLen, bulk)
        hips.addChildNode(torso)
        for z: Float in [-0.068, 0.068] {
            let b = SCNNode(geometry: BodyMesh.instance(BodyMesh.bust, [shirtM]))
            b.position = SCNVector3(0.075, 0.69, z / bulk)
            b.scale = SCNVector3(1 / bulk, 1 / torsoLen, 1 / bulk)
            torso.addChildNode(b)
            bust.append(b)
            b.isHidden = !female
        }
        // shirt collar and belt
        let collar = SCNNode(geometry: SCNTorus(ringRadius: CGFloat(0.068), pipeRadius: 0.014))
        collar.geometry?.materials = [shirtM]
        collar.position = SCNVector3(0, torsoLen * 0.985, 0)
        collar.scale = SCNVector3(0.95, 1, 1.15)
        hips.addChildNode(collar)
        if role != .jogger {
            // belt hugging the waist (child of the torso, so it follows its lean and the body width)
            let belt = SCNNode(geometry: SCNTorus(ringRadius: 0.162, pipeRadius: 0.016))
            belt.geometry?.materials = [shoeM]
            belt.position = SCNVector3(0, 0.11, 0)
            belt.scale = SCNVector3(0.61, 1 / torsoLen, 1)
            torso.addChildNode(belt)
        }
        // neck + head + face + hair
        let neck = SCNNode(geometry: SCNCylinder(radius: 0.052, height: 0.15))
        neck.geometry?.materials = [skinM]
        neck.position = SCNVector3(0, torsoLen + 0.05, 0)
        hips.addChildNode(neck)
        headN.position = SCNVector3(0, torsoLen + 0.1 + headR, 0)
        hips.addChildNode(headN)
        let skull = SCNNode(geometry: BodyMesh.instance(BodyMesh.head, [skinM]))
        skull.scale = SCNVector3(headR, headR, headR)
        headN.addChildNode(skull)
        let features = SCNNode()
        _ = BodyMesh.addFace(to: features, skin: skinM, hair: hairM, female: female)
        let flatFace = features.flattenedClone()
        flatFace.scale = SCNVector3(headR, headR, headR)
        flatFace.castsShadow = false
        headN.addChildNode(flatFace)
        let hair = SCNNode(geometry: SCNSphere(radius: CGFloat(headR * 1.04)))
        hair.geometry?.materials = [hairM]
        hair.position = SCNVector3(-headR * 0.14, headR * 0.3, 0)
        hair.scale = SCNVector3(1.02, 0.82, 0.92)
        headN.addChildNode(hair)
        shortHair = hair
        if role != .cop {
            // long hair: crown + fall down the back + two front locks
            let crown = SCNNode(geometry: SCNSphere(radius: CGFloat(headR * 1.08)))
            crown.geometry?.materials = [hairM]
            crown.position = SCNVector3(-headR * 0.15, headR * 0.24, 0)
            crown.scale = SCNVector3(1.02, 0.88, 0.95)
            longHair.addChildNode(crown)
            let fall = SCNNode(geometry: SCNCapsule(capRadius: CGFloat(headR * 0.78), height: CGFloat(headR * 3.6)))
            fall.geometry?.materials = [hairM]
            fall.position = SCNVector3(-headR * 0.62, -headR * 0.9, 0)
            fall.scale = SCNVector3(0.55, 1, 1.15)
            fall.eulerAngles.z = -0.12
            longHair.addChildNode(fall)
            for side: Float in [-1, 1] {
                let lock = SCNNode(geometry: SCNCapsule(capRadius: CGFloat(headR * 0.28), height: CGFloat(headR * 2.4)))
                lock.geometry?.materials = [hairM]
                lock.position = SCNVector3(-headR * 0.1, -headR * 0.6, side * headR * 0.86)
                longHair.addChildNode(lock)
            }
            longHair.isHidden = !female
            hair.isHidden = female
            headN.addChildNode(longHair)
        }
        if role == .cop {
            let cap = SCNNode(geometry: SCNCylinder(radius: CGFloat(headR * 1.08), height: CGFloat(headR * 0.7)))
            cap.name = "hat"
            cap.geometry?.materials = [pantsM]
            cap.position = SCNVector3(0, headR * 0.75, 0)
            headN.addChildNode(cap)
            let brim = SCNNode(geometry: SCNBox(width: CGFloat(headR * 1.2), height: 0.01, length: CGFloat(headR * 1.6), chamferRadius: 0))
            brim.name = "hat"
            brim.geometry?.materials = [shoeM]
            brim.position = SCNVector3(headR * 0.95, headR * 0.45, 0)
            headN.addChildNode(brim)
        } else if role == .tourist && r.chance(0.6) {
            let hat = SCNNode(geometry: SCNCylinder(radius: CGFloat(headR * 1.9), height: 0.02))
            hat.name = "hat"
            hat.geometry?.materials = [Mat.pbr(UIColor(hex: 0xE8D9A8), rough: 0.9)]
            hat.position = SCNVector3(0, headR * 0.85, 0)
            headN.addChildNode(hat)
        }
        // arms & legs hang from pivots (muscle-shaped limb meshes)
        let armLen = H * 0.36
        let upperLen = armLen * 0.5, foreLen = armLen * 0.5
        let shortSleeves = miami && role != .cop
        let sleeve = shortSleeves ? skinM : shirtM
        for (pivot, elbow, side) in [(armL, elbowL, Float(-1)), (armR, elbowR, Float(1))] {
            pivot.position = SCNVector3(0, torsoLen * 0.9, side * 0.212 * bulk)
            let upper = SCNNode(geometry: BodyMesh.instance(BodyMesh.upperArm, [shirtM, sleeve]))
            upper.scale = SCNVector3(bulk, upperLen, bulk)
            pivot.addChildNode(upper)
            elbow.position = SCNVector3(0, -upperLen, 0)
            pivot.addChildNode(elbow)
            let elbowBall = SCNNode(geometry: SCNSphere(radius: CGFloat(0.043 * bulk)))
            elbowBall.geometry?.materials = [shortSleeves ? skinM : shirtM]
            elbow.addChildNode(elbowBall)
            let fore = SCNNode(geometry: BodyMesh.instance(BodyMesh.forearm, [shortSleeves ? skinM : shirtM]))
            fore.scale = SCNVector3(bulk, foreLen, bulk)
            elbow.addChildNode(fore)
            // shoulder (deltoid) rounding the joint into the torso
            let delt = SCNNode(geometry: SCNSphere(radius: CGFloat(0.068 * bulk)))
            delt.geometry?.materials = [shirtM]
            delt.scale = SCNVector3(0.95, 0.9, 1.0)
            delt.position = SCNVector3(0, -0.01, 0)
            pivot.addChildNode(delt)
            if shortSleeves {
                // sleeve hem
                let hem = SCNNode(geometry: SCNTorus(ringRadius: CGFloat(0.052 * bulk), pipeRadius: 0.009))
                hem.geometry?.materials = [shirtM]
                hem.position = SCNVector3(0, -upperLen * 0.42, 0)
                pivot.addChildNode(hem)
            }
            // hand: palm, four fingers and a thumb, flattened into one node
            let handRoot = SCNNode()
            let palm = SCNNode(geometry: SCNBox(width: 0.075, height: 0.085, length: 0.03, chamferRadius: 0.014))
            palm.position = SCNVector3(0, -0.045, 0)
            handRoot.addChildNode(palm)
            for f in 0..<4 {
                let len: CGFloat = [0.07, 0.078, 0.074, 0.06][f]
                let finger = SCNNode(geometry: SCNCapsule(capRadius: 0.0085, height: len))
                finger.position = SCNVector3(-0.027 + Float(f) * 0.018, -0.088 - Float(len) * 0.45, 0.004)
                finger.eulerAngles.z = Float(f - 1) * 0.04
                handRoot.addChildNode(finger)
            }
            let thumb = SCNNode(geometry: SCNCapsule(capRadius: 0.011, height: 0.058))
            thumb.position = SCNVector3(0.036, -0.05, -side * 0.012)
            thumb.eulerAngles.z = 0.7
            handRoot.addChildNode(thumb)
            handRoot.enumerateChildNodes { n, _ in n.geometry?.materials = [skinM] }
            let hand = handRoot.flattenedClone()
            hand.position = SCNVector3(0, -foreLen + 0.01, 0)
            hand.scale = SCNVector3(bulk, bulk, bulk)
            elbow.addChildNode(hand)
            hips.addChildNode(pivot)
        }
        gun.position = SCNVector3(0, -foreLen - 0.03, 0)
        elbowR.addChildNode(gun)
        let shorts = miami && (role == .tourist || role == .jogger || r.chance(0.4))
        let thighLen = legLen * 0.5, shinLen = legLen * 0.5 - 0.05
        for (pivot, knee, foot, side) in [(legL, kneeL, footL, Float(-1)), (legR, kneeR, footR, Float(1))] {
            pivot.position = SCNVector3(0, 0, side * 0.092 * bulk)
            let thigh = SCNNode(geometry: BodyMesh.instance(BodyMesh.thigh, [pantsM, shorts ? skinM : pantsM]))
            thigh.scale = SCNVector3(bulk, thighLen, bulk)
            pivot.addChildNode(thigh)
            knee.position = SCNVector3(0, -thighLen, 0)
            pivot.addChildNode(knee)
            let kneeBall = SCNNode(geometry: SCNSphere(radius: CGFloat(0.062 * bulk)))
            kneeBall.geometry?.materials = [shorts ? skinM : pantsM]
            knee.addChildNode(kneeBall)
            let shin = SCNNode(geometry: BodyMesh.instance(BodyMesh.shin, [shorts ? skinM : pantsM]))
            shin.scale = SCNVector3(bulk, shinLen, bulk)
            knee.addChildNode(shin)
            foot.position = SCNVector3(0, -shinLen - 0.02, 0)
            knee.addChildNode(foot)
            // shoe: rounded sole + toe cap
            let shoe = SCNNode(geometry: SCNBox(width: 0.25, height: 0.075, length: 0.1, chamferRadius: 0.035))
            shoe.geometry?.materials = [shoeM]
            shoe.position = SCNVector3(0.055, -0.025, 0)
            foot.addChildNode(shoe)
            let toe = SCNNode(geometry: SCNSphere(radius: 0.052))
            toe.geometry?.materials = [shoeM]
            toe.position = SCNVector3(0.15, -0.025, 0)
            toe.scale = SCNVector3(1.1, 0.72, 0.96)
            foot.addChildNode(toe)
            // rubber sole
            let sole = SCNNode(geometry: SCNBox(width: 0.31, height: 0.025, length: 0.108, chamferRadius: 0.012))
            sole.geometry?.materials = [soleM]
            sole.position = SCNVector3(0.07, -0.062, 0)
            foot.addChildNode(sole)
            // trouser cuff over the ankle
            if !shorts {
                let cuff = SCNNode(geometry: SCNCylinder(radius: CGFloat(0.052 * bulk), height: 0.05))
                cuff.geometry?.materials = [pantsM]
                cuff.position = SCNVector3(0, -shinLen + 0.03, 0)
                knee.addChildNode(cuff)
            }
            hips.addChildNode(pivot)
        }
        walkSpeed = role == .jogger ? 3.2 : r.range(1.15, 1.6)
        node.castsShadow = true

        // ---- realistic skinned body replaces the primitive parts when the baked mesh is bundled
        let eyeM = Mat.pbr(UIColor.white, rough: 0.06)
        let irisName = ["iris_brown", "iris_brown", "iris_hazel", "iris_blue"][r.int(4)]
        if let iris = Tex.bundled(irisName) { eyeM.diffuse.contents = iris }
        if let hn = Tex.bundled("hair_strands_nrm") {
            hairM.normal.contents = hn
            hairM.normal.intensity = 0.8
            hairM.normal.wrapS = .repeat; hairM.normal.wrapT = .repeat
            hairM.normal.contentsTransform = SCNMatrix4MakeScale(5, 3, 1)
        }
        let teethM = Mat.pbr(UIColor(white: 0.88, alpha: 1), rough: 0.3)
        let lashM = Mat.pbr(UIColor(white: 0.05, alpha: 1), rough: 0.7)
        lashM.isDoubleSided = true
        let armSkin = shortSleeves ? skinM : shirtM
        let legSkin = shorts ? skinM : pantsM
        lookMats = ["skin": skinM, "shirt": shirtM, "sleeve": shirtM, "upperArmLow": armSkin, "forearm": armSkin,
                    "pants": pantsM, "thighLow": legSkin, "shin": legSkin, "shoes": shoeM, "eyes": eyeM,
                    "hair": hairM, "teeth": teethM, "lashes": lashM]
        if rig(female: female) {
            stripPrimitives()
            for c in headN.childNodes where c.name == "hat" {
                let old = V3(Float(c.position.x), Float(c.position.y), Float(c.position.z))
                c.position = SCNVector3(headOffset + old * 0.82)
                c.scale = SCNVector3(0.82, 0.82, 0.82)
            }
        }
    }

    /// Bind the baked realistic mesh to the pivot skeleton. The A-pose arms are rotated to hang at the sides
    /// (and the forearms straightened), the legs brought to a natural stance; pivots move to the mesh joints.
    @discardableResult
    private func rig(female fem: Bool) -> Bool {
        let base = fem ? "human_female" : "human_male"
        let hero: HumanMeshData? = role == .player ? HumanSkin.load(base + "_hero") : nil
        guard let d = hero ?? HumanSkin.load(base) else { return false }
        let H = height
        let zero = V3(0, 0, 0)
        func j(_ k: String) -> V3 { return (d.joints[k] ?? zero) * H }
        let bones: [SCNNode] = [hips, torsoBone, headN, armL, elbowL, armR, elbowR, legL, kneeL, footL, legR, kneeR, footR]
        for b in bones { b.eulerAngles = SCNVector3(0, 0, 0) }
        torso.eulerAngles = SCNVector3(0, 0, 0)
        let S = HumanSkin.scale(H)
        let pelvis = j("pelvis")
        hips.position = SCNVector3(pelvis)
        restHipY = pelvis.y
        torsoBone.position = SCNVector3(0, 0, 0)
        let neck = j("neck")
        headN.position = SCNVector3(neck - pelvis)
        let eyeMid: V3 = (j("eyeL") + j("eyeR")) * 0.5
        headOffset = eyeMid + V3(-0.03 * H, 0.008 * H, 0) - neck
        var rest = [simd_float4x4](repeating: S, count: bones.count)
        let arms: [(String, SCNNode, SCNNode, Int, Float)] = [("L", armL, elbowL, 3, -1), ("R", armR, elbowR, 5, 1)]
        for (side, arm, elbow, ai, sg) in arms {
            let sh = j("shoulder" + side), el = j("elbow" + side), hand = j("hand" + side)
            let down = V3(0, -1, 0.12 * sg)
            let mArm: simd_float4x4 = HumanSkin.about(sh, HumanSkin.align(el - sh, down))
            let el2 = HumanSkin.apply(mArm, el)
            let hand2 = HumanSkin.apply(mArm, hand)
            let mFore: simd_float4x4 = HumanSkin.about(el2, HumanSkin.align(hand2 - el2, down)) * mArm
            arm.position = SCNVector3(sh - pelvis)
            elbow.position = SCNVector3(el2 - sh)
            rest[ai] = mArm * S
            rest[ai + 1] = mFore * S
            if side == "R" { gun.position = SCNVector3(0, -len3(hand - el) - 0.02, 0) }
        }
        let legs: [(String, SCNNode, SCNNode, SCNNode, Int, Float)] = [("L", legL, kneeL, footL, 7, -1), ("R", legR, kneeR, footR, 10, 1)]
        for (side, leg, knee, foot, li, sg) in legs {
            let hp = j("hip" + side), kn = j("knee" + side), an = j("ankle" + side)
            let mLeg: simd_float4x4 = HumanSkin.about(hp, HumanSkin.align(kn - hp, V3(0, -1, 0.025 * sg)))
            let kn2 = HumanSkin.apply(mLeg, kn)
            let an2 = HumanSkin.apply(mLeg, an)
            let mShin: simd_float4x4 = HumanSkin.about(kn2, HumanSkin.align(an2 - kn2, V3(0, -1, 0))) * mLeg
            let an3 = HumanSkin.apply(mShin, an)
            leg.position = SCNVector3(hp - pelvis)
            knee.position = SCNVector3(kn2 - hp)
            foot.position = SCNVector3(an3 - kn2)
            rest[li] = mLeg * S
            rest[li + 1] = mShin * S
            rest[li + 2] = mShin * S
        }
        var inv: [NSValue] = []
        for (i, b) in bones.enumerated() {
            let g = simd_float4x4(b.convertTransform(SCNMatrix4Identity, to: node))
            let m: simd_float4x4 = simd_inverse(g) * rest[i]
            inv.append(NSValue(scnMatrix4: SCNMatrix4(m)))
        }
        let geo = SCNGeometry(sources: d.sources, elements: d.elements.map { $0.element })
        let fallback = lookMats["skin"] ?? SCNMaterial()
        geo.materials = d.elements.map { lookMats[$0.section] ?? fallback }
        let sk = SCNSkinner(baseGeometry: geo, bones: bones, boneInverseBindTransforms: inv,
                            boneWeights: d.weights, boneIndices: d.indices)
        sk.skeleton = node
        skinNode?.removeFromParentNode()
        let sn = SCNNode(geometry: geo)
        sn.skinner = sk
        sn.castsShadow = true
        node.addChildNode(sn)
        skinNode = sn
        return true
    }

    /// Remove the primitive body parts (keeps the pivots, the weapon and hats).
    private func stripPrimitives() {
        torso.geometry = nil
        var doomed: [SCNNode] = []
        func walk(_ n: SCNNode) {
            for c in n.childNodes {
                if c === gun || c.name == "hat" { continue }
                if c.geometry != nil { doomed.append(c) } else { walk(c) }
            }
        }
        walk(hips)
        doomed.forEach { $0.removeFromParentNode() }
    }

    /// Player character look: hair style, skin, outfit and build.
    func applyLook(skin: UInt32, hair: UInt32, shirt: UInt32, pants: UInt32, female: Bool) {
        skinMat.diffuse.contents = UIColor(hex: skin)
        hairMat.diffuse.contents = UIColor(hex: hair)
        shirtMat.diffuse.contents = UIColor(hex: shirt)
        pantsMat.diffuse.contents = UIColor(hex: pants)
        longHair.isHidden = !female
        shortHair?.isHidden = female
        if female != self.female {
            self.female = female
            if skinNode != nil {
                rig(female: female)
            } else {
                torso.geometry = BodyMesh.instance(BodyMesh.torso(female: female), [shirtMat, pantsMat])
            }
        }
        bust.forEach { $0.isHidden = !female }
        node.scale = female ? SCNVector3(0.94, 0.94, 0.94) : SCNVector3(1, 1, 1)
    }

    func place(_ p: V2, heading h: Float) {
        pos = p
        heading = h
        sync(0)
    }

    /// Pose & limb animation.
    func sync(_ dt: Float) {
        defer { torsoBone.eulerAngles = torso.eulerAngles }
        node.position = SCNVector3(pos.x, y, pos.y)
        if state == .dead || state == .knocked {
            node.eulerAngles = SCNVector3(0, -heading, tumble * tumbleAxis)
            return
        }
        node.eulerAngles = SCNVector3(0, -heading, 0)
        let spd = len2(vel)
        if state == .idle && spd < 0.1 {
            if pose == 1 {
                hips.position.y = height * 0.25
                legL.eulerAngles.z = 1.5; legR.eulerAngles.z = 1.5
                kneeL.eulerAngles.z = -1.45; kneeR.eulerAngles.z = -1.45
                armL.eulerAngles.z = 0.3; armR.eulerAngles.z = 0.3
                return
            } else if pose == 2 {
                hips.position.y = 0.12
                hips.eulerAngles.z = 1.55
                return
            }
        }
        hips.eulerAngles.z = 0
        if state == .inCar { return }
        // ---- procedural gait: stride length grows with speed, cadence ~1.8 Hz walk → 2.9 Hz sprint
        let run = clampf((spd - 2.2) / 2.5, 0, 1)
        let strideLen: Float = 0.75 + 0.6 * run + 0.15 * clampf(spd / 6, 0, 1)
        phase += spd / (strideLen * 2) * dt * 2 * Float.pi
        let moving = clampf(spd / 0.6, 0, 1)
        let s0 = sin(phase), c0 = cos(phase)
        let hipAmp = (0.42 + 0.38 * run) * moving
        // thighs swing; knees bend most while the leg swings through, feet roll
        legL.eulerAngles.z = s0 * hipAmp + 0.12 * run
        legR.eulerAngles.z = -s0 * hipAmp + 0.12 * run
        let kneeBase: Float = 0.08 + 0.12 * run
        let kneeAmp = (0.55 + 0.95 * run) * moving
        kneeL.eulerAngles.z = -(kneeBase + max(0, -c0) * kneeAmp + max(0, s0) * 0.1 * moving)
        kneeR.eulerAngles.z = -(kneeBase + max(0, c0) * kneeAmp + max(0, -s0) * 0.1 * moving)
        footL.eulerAngles.z = (-legL.eulerAngles.z - kneeL.eulerAngles.z) * 0.6 * moving
        footR.eulerAngles.z = (-legR.eulerAngles.z - kneeR.eulerAngles.z) * 0.6 * moving
        // body: double-frequency bob, forward lean with speed, lean into turns, counter-rotation
        let dh = wrapAngle(heading - lastHeading)
        lastHeading = heading
        if dt > 0 { turnRate += (dh / dt - turnRate) * damp(6, dt) }
        lean += (clampf(-turnRate * spd * 0.03, -0.25, 0.25) - lean) * damp(5, dt)
        let bob = abs(c0) * (0.025 + 0.06 * run) * moving
        hips.position.y = restHipY - (0.02 + 0.05 * run) * moving + bob
        hips.eulerAngles.x = lean
        hips.eulerAngles.y = s0 * 0.12 * moving
        torso.eulerAngles.z = -(0.06 + 0.22 * run) * moving
        torso.eulerAngles.y = -s0 * 0.16 * moving
        headN.eulerAngles.y = s0 * 0.1 * moving   // head stays facing forward
        recoil = max(0, recoil - dt * 6)
        handsUp = max(0, handsUp - dt)
        let twoHanded = weaponPose >= 2 && weaponPose <= 4
        if y > 0.05 {
            // airborne: tuck the legs, arms out for balance
            legL.eulerAngles.z = 0.75; legR.eulerAngles.z = 0.35
            kneeL.eulerAngles.z = -1.25; kneeR.eulerAngles.z = -0.7
        }
        if handsUp > 0 {
            armL.eulerAngles = SCNVector3(0.35, 0, 2.75)
            armR.eulerAngles = SCNVector3(-0.35, 0, 2.75)
            elbowL.eulerAngles.z = 0.55; elbowR.eulerAngles.z = 0.55
        } else if punchTimer > 0 && weaponPose == 5 {
            // bat swing: wind-up over the shoulder, then a flat swing across the body
            let k = 1 - punchTimer / 0.6
            let swing = k < 0.35 ? k / 0.35 : 1 - (k - 0.35) / 0.65
            armR.eulerAngles = SCNVector3(-1.2 + 2.2 * (1 - swing), 0.4 - 1.2 * (1 - swing), 1.2 + 0.9 * swing)
            elbowR.eulerAngles.z = 0.4 + 0.8 * swing
            armL.eulerAngles = SCNVector3(-0.9 + 1.8 * (1 - swing), 0.2, 1.1 + 0.6 * swing)
            elbowL.eulerAngles.z = 0.9
            torso.eulerAngles.y = -0.7 * swing + 0.9 * (1 - swing)
        } else if punchTimer > 0 {
            armR.eulerAngles = SCNVector3(0, 0, 1.55 * (punchTimer / 0.35))
            elbowR.eulerAngles.z = 0.2
            armL.eulerAngles = SCNVector3(0, 0, 0.6)
            elbowL.eulerAngles.z = 1.6
        } else if reload > 0 && weaponPose >= 1 && weaponPose <= 4 {
            // reload: weapon tilted in front of the chest, off hand swaps the magazine
            let k = reload
            let dip = sin(k * Float.pi)
            armR.eulerAngles = SCNVector3(-0.1, 0.25, 0.85)
            elbowR.eulerAngles.z = 1.25
            armL.eulerAngles = SCNVector3(0.3, 0.3, 0.55 + 0.6 * (1 - dip))
            elbowL.eulerAngles.z = 1.2 + 0.6 * dip
            headN.eulerAngles.z = -0.35
        } else if weaponPose > 0 && weaponPose < 5 && aiming {
            // two-handed (or one-handed pistol) aim straight ahead, kick on recoil
            let kick = recoil * (weaponPose == 1 ? 0.35 : (weaponPose == 4 ? 0.45 : 0.2))
            armR.eulerAngles = SCNVector3(-0.15, -0.12, 1.5 + kick)
            elbowR.eulerAngles.z = 0.05 + kick
            if weaponPose == 1 {
                armL.eulerAngles = SCNVector3(0.35, 0.35, 1.35)
                elbowL.eulerAngles.z = 0.35
            } else {
                armL.eulerAngles = SCNVector3(0.45, 0.5, 1.15)
                elbowL.eulerAngles.z = 0.75
            }
            torso.eulerAngles.y = 0
            hips.eulerAngles.y = 0
            headN.eulerAngles.z = 0
        } else {
            let armAmp = (0.38 + 0.55 * run) * moving
            let carry: Float = twoHanded ? 0.5 : (weaponPose == 5 ? 0.25 : 0)
            armL.eulerAngles = SCNVector3(0.08, 0, -s0 * armAmp + 0.05)
            armR.eulerAngles = SCNVector3(-0.08, 0, s0 * armAmp * (twoHanded ? 0.4 : 1) + 0.05 + carry)
            let elbowBend: Float = 0.25 + 1.15 * run
            elbowL.eulerAngles.z = elbowBend + max(0, -s0) * 0.3 * moving
            elbowR.eulerAngles.z = elbowBend + max(0, s0) * 0.3 * moving + (twoHanded ? 0.6 : 0)
            headN.eulerAngles.z = 0
            if y > 0.05 { armL.eulerAngles.x = 0.9; armR.eulerAngles.x = -0.9 }
        }
    }

    /// Simple weapon meshes held in the right hand (barrel pointing along the forearm's "down" = aim direction).
    private func updateGunModel() {
        gun.childNodes.forEach { $0.removeFromParentNode() }
        guard weaponPose > 0 else { return }
        let metal = Mat.pbr(UIColor(white: 0.08, alpha: 1), rough: 0.35, metal: 0.8)
        let grip = Mat.pbr(UIColor(white: 0.04, alpha: 1), rough: 0.8)
        if weaponPose == 5 {
            // wooden bat held down along the forearm direction
            let wood = Mat.pbr(UIColor(hex: 0xB07A45), rough: 0.55)
            let bat = SCNNode(geometry: SCNCone(topRadius: 0.018, bottomRadius: 0.04, height: 0.84))
            bat.geometry?.materials = [wood]
            bat.position = SCNVector3(0.02, -0.38, 0)
            gun.addChildNode(bat)
            let tape = SCNNode(geometry: SCNCylinder(radius: 0.021, height: 0.16))
            tape.geometry?.materials = [grip]
            tape.position = SCNVector3(0.02, 0.0, 0)
            gun.addChildNode(tape)
            return
        }
        let len = Human.gunLength(weaponPose)
        let body = SCNNode(geometry: SCNBox(width: 0.045, height: CGFloat(len), length: 0.035, chamferRadius: 0.01))
        body.geometry?.materials = [metal]
        body.position = SCNVector3(0.02, -len * 0.35, 0)
        gun.addChildNode(body)
        let handle = SCNNode(geometry: SCNBox(width: 0.1, height: 0.035, length: 0.03, chamferRadius: 0.008))
        handle.geometry?.materials = [grip]
        handle.position = SCNVector3(-0.03, 0.01, 0)
        gun.addChildNode(handle)
        if weaponPose == 2 || weaponPose == 3 {
            let mag = SCNNode(geometry: SCNBox(width: 0.12, height: 0.035, length: 0.03, chamferRadius: 0.005))
            mag.geometry?.materials = [metal]
            mag.position = SCNVector3(-0.07, -len * 0.3, 0)
            gun.addChildNode(mag)
        }
        if weaponPose == 3 || weaponPose == 4 {
            let wood = Mat.pbr(weaponPose == 4 ? UIColor(hex: 0x6D4C30) : UIColor(white: 0.04, alpha: 1), rough: 0.7)
            let stock = SCNNode(geometry: SCNBox(width: 0.08, height: 0.22, length: 0.035, chamferRadius: 0.01))
            stock.geometry?.materials = [wood]
            stock.position = SCNVector3(-0.01, 0.12, 0)
            gun.addChildNode(stock)
        }
        if weaponPose == 4 {
            // pump forend + second barrel tube
            let pump = SCNNode(geometry: SCNBox(width: 0.06, height: 0.16, length: 0.045, chamferRadius: 0.012))
            pump.geometry?.materials = [Mat.pbr(UIColor(hex: 0x5D4030), rough: 0.7)]
            pump.position = SCNVector3(0.0, -len * 0.55, 0)
            gun.addChildNode(pump)
            let tube = SCNNode(geometry: SCNCylinder(radius: 0.012, height: CGFloat(len * 0.7)))
            tube.geometry?.materials = [metal]
            tube.position = SCNVector3(-0.012, -len * 0.45, 0)
            gun.addChildNode(tube)
        }
    }

    static func gunLength(_ pose: Int) -> Float {
        switch pose { case 1: return 0.19; case 2: return 0.42; case 3: return 0.82; case 4: return 0.74; default: return 0.2 }
    }

    /// World position of the muzzle (for flashes and tracers).
    var muzzleWorld: V3 {
        let len = Human.gunLength(weaponPose)
        let p = gun.convertPosition(SCNVector3(0.02, -len * 0.85, 0), to: nil)
        return V3(Float(p.x), Float(p.y), Float(p.z))
    }

    func knockDown(impulse: V2, lethal: Bool) {
        if state == .dead { return }
        vel = impulse
        vy = min(6, len2(impulse) * 0.35)
        tumbleAxis = Bool.random() ? 1 : -1
        state = lethal ? .dead : .knocked
        stateTimer = lethal ? 0 : 3.5
        if lethal { health = 0 }
    }

    /// Ragdoll-lite: flies, tumbles, slides and lies on the ground.
    func updateFallen(_ dt: Float, colliders: Colliders) {
        vy -= 9.81 * dt
        y = max(0, y + vy * dt)
        pos += vel * dt
        colliders.resolve(&pos, radius: 0.35)
        if y <= 0 {
            vy = 0
            vel *= exp(-4 * dt)
        }
        tumble += (Float.pi / 2 - tumble) * damp(y > 0.05 ? 6 : 12, dt)
        if state == .knocked {
            stateTimer -= dt
            if stateTimer <= 0 {
                state = .fleeing
                stateTimer = 8
                tumble = 0
            }
        } else {
            deadTimer += dt
        }
        sync(dt)
    }
}
