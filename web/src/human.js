// Realistic skinned humans: MakeHuman-based meshes (CC0) exported by tools/export_web_humans.py with a 31-bone rig,
// a baked anatomical skin atlas (pores, wrinkles, brows / stubble in the alpha channel tinted with the hair colour),
// shell + card hair, textured irises, facial expressions (blink, smile, frown, brow raise, open mouth), eye gaze,
// outfits and accessories, and fully procedural animation (idle, walk, run, sprint, jump, fall, crouch, sit, eat,
// talk, drive, phone, hands up, knocked down / get up, punch, aim) blended per bone.
import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import * as SkeletonUtils from 'three/addons/utils/SkeletonUtils.js';

const TEX = 'assets/tex/';
const texLoader = new THREE.TextureLoader();
const texCache = new Map();
export function tex(name, srgb = true, repeat = null) {
  const key = name + (repeat ? repeat.join('x') : '') + srgb;
  if (texCache.has(key)) return texCache.get(key);
  const t = texLoader.load(TEX + name);
  if (srgb) t.colorSpace = THREE.SRGBColorSpace;
  t.anisotropy = 4;
  if (repeat) { t.wrapS = t.wrapT = THREE.RepeatWrapping; t.repeat.set(repeat[0], repeat[1]); }
  texCache.set(key, t);
  return t;
}

const gltfCache = new Map();
const loader = new GLTFLoader();
export function loadHumanModel(name) {
  if (!gltfCache.has(name)) {
    gltfCache.set(name, new Promise((res, rej) => loader.load(`assets/humans/${name}.glb`, g => res(g), undefined, rej)));
  }
  return gltfCache.get(name);
}

// ---------------------------------------------------------------- materials
function skinMaterial(female, skin, hair) {
  const s = female ? 'female' : 'male';
  const m = new THREE.MeshPhysicalMaterial({
    map: tex(`skin_${s}_albedo.png`), normalMap: tex(`skin_${s}_normal.jpg`, false),
    roughnessMap: tex(`skin_${s}_rough.jpg`, false), roughness: 1.25, metalness: 0,
    sheen: 0.35, sheenRoughness: 0.55, sheenColor: new THREE.Color(0xffc8b0), specularIntensity: 0.55,
    color: new THREE.Color(skin).multiplyScalar(1.06),
  });
  m.normalScale.set(0.9, 0.9);
  m.userData.hair = { value: new THREE.Color(hair).multiplyScalar(0.45) };
  m.userData.flush = { value: 0 };   // exertion / sunburn flush
  m.userData.beard = { value: 0.5 }; // facial hair growth 0 (fresh shave) .. 1 (full stubble)
  m.onBeforeCompile = (sh) => {
    sh.uniforms.uHair = m.userData.hair;
    sh.uniforms.uFlush = m.userData.flush;
    sh.uniforms.uBeard = m.userData.beard;
    sh.fragmentShader = sh.fragmentShader
      .replace('#include <common>', '#include <common>\nuniform vec3 uHair; uniform float uFlush; uniform float uBeard;')
      .replace('#include <map_fragment>', `#include <map_fragment>
        // alpha = 1 - hair mask: brows, beard follicles take the hair colour
        diffuseColor.rgb = mix(uHair, diffuseColor.rgb, mix(1.0, sampledDiffuseColor.a, clamp(0.35 + 0.75 * uBeard + step(0.75, 1.0 - sampledDiffuseColor.a) * 0.5, 0.0, 1.0)));
        diffuseColor.rgb *= mix(vec3(1.0), vec3(1.08, 0.9, 0.86), uFlush);
        diffuseColor.a = 1.0;`)
      // cheap subsurface: light wraps around the terminator and picks up a red tint
      .replace('#include <lights_fragment_end>', `#include <lights_fragment_end>
        reflectedLight.directDiffuse += reflectedLight.indirectDiffuse * vec3(0.1, 0.04, 0.03) + reflectedLight.directDiffuse * vec3(0.04, 0.005, -0.01);`);
  };
  m.customProgramCacheKey = () => 'skin';
  return m;
}

function hairShellMaterial(hair) {
  const m = new THREE.MeshStandardMaterial({
    map: tex('hair_shell.png', false, [15, 15]), color: new THREE.Color(hair), roughness: 0.55,
    side: THREE.DoubleSide, vertexColors: true, alphaTest: 0.5,
  });
  m.userData.len = { value: 1 };     // hair length multiplier (grows over in-game days, barber cuts it)
  m.onBeforeCompile = (sh) => {
    sh.uniforms.uLen = m.userData.len;
    sh.fragmentShader = sh.fragmentShader
      .replace('#include <common>', '#include <common>\nuniform float uLen;')
      .replace('#include <map_fragment>', `
        float hh = vColor.a;
        vec2 su = vMapUv + vec2(0.0, hh * 0.06);
        float len = texture2D(map, su).r;
        float keep = len * uLen - hh * (0.6 + 0.4 * uLen);
        diffuseColor.rgb *= (0.62 + 0.38 * hh) * (0.85 + 0.3 * fract(len * 37.0)) * (0.45 + 0.55 * hh);
        diffuseColor.a = (keep > 0.0 || hh < 0.08) ? 1.0 : 0.0;`)
      .replace('#include <color_fragment>', '');
  };
  m.customProgramCacheKey = () => 'hairshell';
  return m;
}

const IRIS = ['iris_brown.png', 'iris_hazel.png', 'iris_blue.png'];
function cloth(color, nrm = 'ph_jersey_nrm.jpg', rough = 0.9, rep = 6) {
  const m = new THREE.MeshPhysicalMaterial({ color, roughness: rough, metalness: 0, normalMap: tex(nrm, false, [rep, rep]), sheen: 0.6, sheenRoughness: 0.8, sheenColor: new THREE.Color(color).lerp(new THREE.Color(0xffffff), 0.5) });
  m.normalScale.set(0.9, 0.9);
  return m;
}

// ---------------------------------------------------------------- printed fabrics (canvas tiles, original designs)
// Miami streetwear: resort florals, palm leaves, breton stripes, flannel check, camo, tie-dye, synthwave stripes,
// ripped denim. Each tile repeats across the garment's UVs; colours come from the outfit (base + accent).
const printCache = new Map();
const hx = (n) => '#' + new THREE.Color(n).getHexString();
export const PRINTS = ['floral', 'palm', 'stripes', 'check', 'camo', 'tiedye', 'synth', 'ripped', 'sport'];
function printTex(kind, base, accent = 0xffffff) {
  const key = kind + base + '_' + accent;
  if (printCache.has(key)) return printCache.get(key);
  const S = 256, c = document.createElement('canvas'); c.width = c.height = S; const g = c.getContext('2d');
  let seed = 7; const rnd = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
  g.fillStyle = hx(base); g.fillRect(0, 0, S, S);
  const A = hx(accent), dark = hx(new THREE.Color(base).multiplyScalar(0.55)), light = hx(new THREE.Color(base).lerp(new THREE.Color(0xffffff), 0.45));
  const wrap = (fn) => { for (const ox of [-S, 0, S]) for (const oy of [-S, 0, S]) { g.save(); g.translate(ox, oy); fn(); g.restore(); } };
  if (kind === 'floral') {
    for (let i = 0; i < 9; i++) { const x = rnd() * S, y = rnd() * S, r = 14 + rnd() * 12, a = rnd() * 6;
      wrap(() => { // leaves then a five-petal hibiscus
        g.fillStyle = dark; for (let k = 0; k < 3; k++) { g.save(); g.translate(x, y); g.rotate(a + k * 2.1); g.beginPath(); g.ellipse(r * 1.3, 0, r * 0.9, r * 0.35, 0, 0, 7); g.fill(); g.restore(); }
        g.fillStyle = i % 3 ? A : light; for (let k = 0; k < 5; k++) { g.save(); g.translate(x, y); g.rotate(a + k * 1.2566); g.beginPath(); g.ellipse(r * 0.6, 0, r * 0.62, r * 0.42, 0, 0, 7); g.fill(); g.restore(); }
        g.fillStyle = '#ffd34a'; g.beginPath(); g.arc(x, y, r * 0.18, 0, 7); g.fill(); }); }
  } else if (kind === 'palm') {
    for (let i = 0; i < 7; i++) { const x = rnd() * S, y = rnd() * S, a = rnd() * 6, L = 40 + rnd() * 30;
      wrap(() => { g.save(); g.translate(x, y); g.rotate(a); g.strokeStyle = i % 2 ? A : dark; g.lineWidth = 2; g.beginPath(); g.moveTo(0, 0); g.lineTo(L, 0); g.stroke();
        g.fillStyle = i % 2 ? A : dark; for (let t = 0.15; t < 1; t += 0.1) for (const sd of [-1, 1]) { g.beginPath(); g.moveTo(L * t, 0); g.quadraticCurveTo(L * t + 6, sd * 12, L * t + 10, sd * (16 - t * 10)); g.lineTo(L * t + 4, 0); g.fill(); }
        g.restore(); }); }
  } else if (kind === 'stripes') {
    g.fillStyle = A; for (let y = 0; y < S; y += 32) g.fillRect(0, y, S, 12);
  } else if (kind === 'check') {
    g.globalAlpha = 0.55; g.fillStyle = A; for (let i = 0; i < S; i += 64) { g.fillRect(i, 0, 26, S); g.fillRect(0, i, S, 26); }
    g.globalAlpha = 0.35; g.fillStyle = dark; for (let i = 32; i < S; i += 64) { g.fillRect(i, 0, 6, S); g.fillRect(0, i, S, 6); } g.globalAlpha = 1;
  } else if (kind === 'camo') {
    for (const col of [dark, A, light]) for (let i = 0; i < 14; i++) { const x = rnd() * S, y = rnd() * S; wrap(() => { g.fillStyle = col; g.beginPath(); for (let k = 0; k < 8; k++) { const a = k / 8 * 6.283, r = 10 + rnd() * 16; g.lineTo(x + Math.cos(a) * r * 1.4, y + Math.sin(a) * r); } g.fill(); }); }
  } else if (kind === 'tiedye') {
    for (let r = S; r > 0; r -= 18) { g.fillStyle = (r / 18) % 3 < 1 ? A : (r / 18) % 3 < 2 ? light : hx(base); g.beginPath(); for (let k = 0; k <= 40; k++) { const a = k / 40 * 6.283; const rr = r * (1 + 0.12 * Math.sin(a * 5 + r * 0.05)); g.lineTo(S / 2 + Math.cos(a) * rr, S / 2 + Math.sin(a) * rr); } g.fill(); }
  } else if (kind === 'synth') {   // sunset gradient bands
    const gr = g.createLinearGradient(0, 0, 0, S); gr.addColorStop(0, hx(base)); gr.addColorStop(0.5, A); gr.addColorStop(1, hx(base)); g.fillStyle = gr; g.fillRect(0, 0, S, S);
    g.fillStyle = 'rgba(0,0,0,0.25)'; for (let y = 8; y < S; y += 22) g.fillRect(0, y, S, 4 + y * 0.02);
  } else if (kind === 'ripped') {   // faded denim with worn patches and threads
    for (let i = 0; i < 1400; i++) { g.fillStyle = `rgba(255,255,255,${rnd() * 0.08})`; g.fillRect(rnd() * S, rnd() * S, 1, 4 + rnd() * 8); }
    for (let i = 0; i < 4; i++) { const x = rnd() * S, y = rnd() * S; g.fillStyle = light; g.beginPath(); g.ellipse(x, y, 16, 6, 0, 0, 7); g.fill(); g.strokeStyle = '#f2efe6'; g.lineWidth = 1.2; for (let k = -12; k < 12; k += 3) { g.beginPath(); g.moveTo(x + k, y - 4); g.lineTo(x + k + 1, y + 4); g.stroke(); } }
  } else if (kind === 'sport') {    // athletic panels with contrast piping
    g.fillStyle = A; g.fillRect(0, 0, 18, S); g.fillRect(S / 2, 0, 18, S); g.fillStyle = light; g.fillRect(18, 0, 4, S); g.fillRect(S / 2 + 18, 0, 4, S);
  }
  // fabric grain
  const img = g.getImageData(0, 0, S, S), d = img.data; for (let i = 0; i < d.length; i += 4) { const n = (Math.random() - 0.5) * 10; d[i] += n; d[i + 1] += n; d[i + 2] += n; } g.putImageData(img, 0, 0);
  const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; t.wrapS = t.wrapT = THREE.RepeatWrapping; t.anisotropy = 4;
  printCache.set(key, t); return t;
}
function printed(m, kind, base, accent, rep) {
  if (!kind) return m;
  const t = printTex(kind, base, accent).clone(); t.needsUpdate = true; t.repeat.set(rep, rep);
  m.map = t; m.color.set(0xffffff); m.sheenColor.set(0xdddddd); m.userData.print = kind; return m;
}

// ---------------------------------------------------------------- accessories
function makeCap(color, backwards) {
  const g = new THREE.Group();
  const mat = new THREE.MeshStandardMaterial({ color, roughness: 0.8 });
  const dome = new THREE.Mesh(new THREE.SphereGeometry(0.103, 24, 12, 0, Math.PI * 2, 0, Math.PI * 0.52), mat);
  dome.scale.set(1.0, 0.86, 1.1);
  g.add(dome);
  const brim = new THREE.Mesh(new THREE.CylinderGeometry(0.095, 0.095, 0.008, 24, 1, false, -Math.PI * 0.5, Math.PI), mat);
  brim.scale.set(1.05, 1, 0.85);
  brim.position.set(0, 0.004, 0.065);
  brim.rotation.x = 0.12;
  g.add(brim);
  const band = new THREE.Mesh(new THREE.TorusGeometry(0.06, 0.006, 6, 16, Math.PI), new THREE.MeshStandardMaterial({ color: 0x222222, roughness: 0.6 }));
  band.position.set(0, 0.03, -0.103); band.rotation.set(0, 0, Math.PI);
  g.add(band);
  if (backwards) g.rotation.y = Math.PI;
  return g;
}
function makeChain() {
  const pts = [];
  for (let i = 0; i <= 40; i++) {
    const a = (i / 40) * Math.PI * 2;
    pts.push(new THREE.Vector3(Math.sin(a) * 0.072, -Math.max(0, Math.cos(a)) * 0.075 + 0.0, Math.cos(a) * 0.062));
  }
  const m = new THREE.Mesh(new THREE.TubeGeometry(new THREE.CatmullRomCurve3(pts, true), 80, 0.0028, 6, true),
    new THREE.MeshStandardMaterial({ color: 0xc8c2b4, metalness: 1, roughness: 0.25 }));
  return m;
}
function makeSunglasses() {
  const g = new THREE.Group();
  const lens = new THREE.MeshStandardMaterial({ color: 0x080808, metalness: 0.6, roughness: 0.05 });
  for (const s of [-1, 1]) {
    const l = new THREE.Mesh(new THREE.CircleGeometry(0.022, 16), lens);
    l.position.set(s * 0.032, 0, 0); g.add(l);
  }
  const bar = new THREE.Mesh(new THREE.BoxGeometry(0.11, 0.004, 0.004), new THREE.MeshStandardMaterial({ color: 0x111111 }));
  bar.position.y = 0.012; g.add(bar);
  return g;
}

// ---------------------------------------------------------------- the human
const tmpQ = new THREE.Quaternion(), tmpE = new THREE.Euler(), tmpV = new THREE.Vector3();
const BONE_NAMES = ['hips', 'spine', 'chest', 'neck', 'head', 'jaw', 'clavL', 'armL', 'forearmL', 'handL', 'fingersL',
  'clavR', 'armR', 'forearmR', 'handR', 'fingersR', 'thighL', 'shinL', 'footL', 'toeL', 'thighR', 'shinR', 'footR', 'toeR',
  'eyeL', 'eyeR'];

/**
 * look: { model, female, skin, hair, top, bottom, shoes, eye, sleeves:'long'|'short'|'none', shorts, cap, capColor,
 *         chain, glasses, swim }
 */
export class Human {
  static async create(look) {
    const gltf = await loadHumanModel(look.model);
    const h = new Human();
    h.init(gltf, look);
    return h;
  }

  init(gltf, look) {
    this.look = look;
    this.root = new THREE.Group();
    this.model = SkeletonUtils.clone(gltf.scene);
    this.root.add(this.model);
    this.bones = {};
    this.meshes = [];
    this.model.traverse(o => {
      if (o.isBone) this.bones[o.name] = o;
      if (o.isSkinnedMesh) { this.meshes.push(o); o.frustumCulled = false; }
    });
    this.restPos = {};
    for (const n in this.bones) this.restPos[n] = this.bones[n].position.clone();
    this.applyLook(look);
    // morph target indices (expressions)
    const m0 = this.meshes[0];
    this.morph = m0.morphTargetDictionary || {};
    this.expr = { blinkL: 0, blinkR: 0, smile: 0, browUp: 0, frown: 0, mouthOpen: 0 };
    this.exprTarget = { smile: 0, browUp: 0, frown: 0, mouthOpen: 0 };
    // animation state
    this.state = 'idle';
    this.speed = 0; this.phase = Math.random() * 10;
    this.blinkT = 1 + Math.random() * 3; this.blinkPhase = -1;
    this.talkT = 0; this.gaze = null; this.time = Math.random() * 100;
    this.knock = 0;                 // knocked-down blend 0..1
    this.cur = {};                  // current bone rotations (euler xyz) for smoothing
    for (const n of BONE_NAMES) this.cur[n] = new THREE.Vector3();
    this.hipsY = 0; this.lean = 0; this.turnRate = 0;
    this.lod = 0; this.skip = 0;
  }

  applyLook(look) {
    const female = !!look.female;
    this.skinMat = skinMaterial(female, look.skin ?? 0xd9a07c, look.hair ?? 0x2a1b12);
    const skinM = this.skinMat;
    const hairColor = new THREE.Color(look.hair ?? 0x2a1b12);
    const mats = {};
    const top = look.swim ? cloth(look.top, 'ph_jersey_nrm.jpg', 0.45, 14) : cloth(look.top ?? 0x445566, 'ph_jersey_nrm.jpg', look.topRough ?? 0.92);
    const bottom = cloth(look.bottom ?? 0x2b3546, look.swim ? 'ph_jersey_nrm.jpg' : 'ph_denim_nrm.jpg', 0.92, 5);
    printed(top, look.print, look.top ?? 0x445566, look.accent ?? 0xffffff, look.printRep ?? 7);
    printed(bottom, look.bprint, look.bottom ?? 0x2b3546, look.baccent ?? 0xffffff, look.bprintRep ?? 6);
    this.topMat = top; this.bottomMat = bottom;
    const shoes = new THREE.MeshStandardMaterial({ color: look.shoes ?? 0x222222, roughness: 0.5 });
    this.shoeMat = shoes;
    const sleeves = look.sleeves ?? 'short';
    for (const mesh of this.meshes) {
      const list = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
      const out = list.map(src => {
        const n = src.name;
        if (mats[n]) return mats[n];
        let m;
        switch (n) {
          case 'skin': m = skinM; break;
          case 'shirt': m = top; break;
          case 'sleeve': m = sleeves === 'none' ? skinM : top; break;
          case 'upperArmLow': case 'forearm': m = sleeves === 'long' ? top : skinM; break;
          case 'pants': m = bottom; break;
          case 'thighLow': case 'shin': m = look.shorts || look.swim ? skinM : bottom; break;
          case 'shoes': m = shoes; break;
          case 'eyes': m = new THREE.MeshPhysicalMaterial({ map: tex(IRIS[(look.eye ?? 0) % 3]), roughness: 0.08, clearcoat: 1, clearcoatRoughness: 0.02 }); break;
          case 'hair': {
            const t = tex('hair_strands.png', true, [5, 3]);
            m = new THREE.MeshStandardMaterial({ map: t, color: hairColor, roughness: 0.55 });
            break;
          }
          case 'hairCards': m = new THREE.MeshStandardMaterial({ map: tex('hair_cards.png'), color: hairColor, roughness: 0.5, alphaTest: 0.5, side: THREE.DoubleSide }); break;
          case 'hairShell': m = hairShellMaterial(hairColor); break;
          case 'teeth': m = new THREE.MeshStandardMaterial({ color: new THREE.Color(0.55, 0.52, 0.48), roughness: 0.3 }); break;
          case 'lashes': m = new THREE.MeshStandardMaterial({ color: hairColor.clone().multiplyScalar(0.4), roughness: 0.6, side: THREE.DoubleSide }); break;
          default: m = skinM;
        }
        m.name = n;
        mats[n] = m;
        return m;
      });
      mesh.material = Array.isArray(mesh.material) ? out : out[0];
      mesh.castShadow = true;
    }
    this.mats = mats;
    // accessories attached to bones
    if (this.acc) for (const a of this.acc) a.parent && a.parent.remove(a);
    this.acc = [];
    const head = this.bones.head, chest = this.bones.neck || this.bones.chest;
    const hs = (look.height ?? 1.8) / 1.8;
    if (look.cap) {
      const cap = makeCap(look.capColor ?? 0x1c1c1c, look.cap === 'back');
      cap.position.set(0, 0.105 * hs, 0.004);
      cap.scale.setScalar(hs);
      head.add(cap); this.acc.push(cap);
      // the cap replaces the hair shells on top; keep side hair
      if (mats.hairShell) mats.hairShell.visible = true;
    }
    if (look.chain) {
      const c = makeChain(); c.position.set(0, -0.015 * hs, 0.012 * hs); c.scale.setScalar(hs * 1.18);
      chest.add(c); this.acc.push(c);
    }
    if (look.glasses) {
      const g = makeSunglasses(); g.position.set(0, 0.04 * hs, 0.095 * hs); g.scale.setScalar(hs);
      head.add(g); this.acc.push(g);
    }
  }

  /** body shape driven by gameplay: fat 0..1, muscle -1..1 (relative to the character's base build), hair 0.2..1.8, beard 0..1 */
  setBody({ fat = 0, muscle = 0, hair = 1, beard = 0.5 } = {}) {
    const set = (n, v) => { const i = this.morph?.[n]; if (i === undefined) return; for (const m of this.meshes) if (m.morphTargetInfluences) m.morphTargetInfluences[i] = v; };
    set('heavy', Math.max(0, fat) * 1.5);
    set('thin', Math.max(0, 0.18 - fat) * 2.2);
    set('muscle', muscle * 0.7);
    if (this.mats.hairShell?.userData.len) this.mats.hairShell.userData.len.value = hair;
    if (this.skinMat.userData.beard) this.skinMat.userData.beard.value = beard;
    // heavier bodies sway a little more and walk a touch wider
    this.bodyFat = fat; this.bodyMuscle = muscle;
  }

  setOutfit(top, bottom, shoes) {
    if (top != null && !this.topMat.userData.print) this.topMat.color.set(top);
    if (bottom != null && !this.bottomMat.userData.print) this.bottomMat.color.set(bottom);
    if (shoes != null) this.shoeMat.color.set(shoes);
  }

  setMood(mood) {
    const t = this.exprTarget;
    t.smile = t.browUp = t.frown = t.mouthOpen = 0;
    if (mood === 'happy') t.smile = 0.85;
    else if (mood === 'angry') { t.frown = 0.9; }
    else if (mood === 'afraid') { t.browUp = 1; t.mouthOpen = 0.45; }
    else if (mood === 'sad') { t.frown = 0.35; t.browUp = 0.4; }
    else if (mood === 'eat') { t.mouthOpen = 0.3; }
  }

  // ---------------------------------------------------------------- animation
  /** state: idle walk run sprint jump fall crouch crouchWalk sit eat drive ride phone handsUp down getup punch aim talk dead */
  update(dt, cam) {
    this.time += dt;
    if (this.lod >= 2) { if ((this.skip = (this.skip + 1) % 3)) return; dt *= 3; }
    const st = this.state, sp = this.speed;
    // gait phase advances with distance travelled (stride ~ 1.4 m walking, 2.4 m running)
    const stride = sp < 2.2 ? 1.35 : (sp < 5 ? 2.2 : 2.7);
    if (st === 'walk' || st === 'run' || st === 'sprint' || st === 'crouchWalk') this.phase += dt * sp / stride * Math.PI * 2;
    else if (st === 'swim') this.phase += dt * 3;
    const P = this.phase, T = this.time;
    const tgt = {};
    for (const n of BONE_NAMES) tgt[n] = [0, 0, 0];
    let hipsY = 0, hipsZ = 0, lean = 0;
    const breathe = Math.sin(T * 1.6) * 0.012;
    tgt.chest[0] = -breathe - 0.04; tgt.armL[2] = 0.27; tgt.armR[2] = -0.27; tgt.armL[1] = 0.12; tgt.armR[1] = -0.12;
    tgt.forearmL[0] = -0.32; tgt.forearmR[0] = -0.32; tgt.handL[2] = 0.1; tgt.handR[2] = -0.1; tgt.neck[0] = 0.04;
    const gait = (amp, knee, arm, elbow, bob, leanF) => {
      const s = Math.sin(P), c = Math.cos(P);
      tgt.thighL[0] = -amp * s; tgt.thighR[0] = amp * s;
      // knee bends during the swing (leg moving forward) and a little at contact
      tgt.shinL[0] = knee * Math.max(0, c) + knee * 0.18; tgt.shinR[0] = knee * Math.max(0, -c) + knee * 0.18;
      tgt.footL[0] = -0.25 * amp * Math.max(0, -s) + 0.2 * amp * Math.max(0, s) - knee * 0.15 * Math.max(0, c);
      tgt.footR[0] = -0.25 * amp * Math.max(0, s) + 0.2 * amp * Math.max(0, -s) - knee * 0.15 * Math.max(0, -c);
      tgt.armL[0] = arm * s; tgt.armR[0] = -arm * s;
      tgt.forearmL[0] = -elbow - elbow * 0.6 * Math.max(0, -s); tgt.forearmR[0] = -elbow - elbow * 0.6 * Math.max(0, s);
      tgt.spine[1] = 0.12 * amp * s; tgt.chest[1] = 0.16 * amp * s; tgt.neck[1] = -0.18 * amp * s;
      tgt.hips[1] = -0.14 * amp * s; tgt.hips[2] = 0.04 * Math.sin(P);
      hipsY = -bob * 0.5 + bob * Math.abs(Math.cos(P)) - knee * 0.04;
      lean = leanF;
      tgt.armL[2] = 0.16; tgt.armR[2] = -0.16;
    };
    switch (st) {
      case 'walk': gait(0.42, 0.75, 0.36, 0.25, 0.035, 0.04); break;
      case 'run': gait(0.75, 1.45, 0.8, 1.2, 0.06, 0.16); break;
      case 'sprint': gait(0.95, 1.8, 1.05, 1.45, 0.07, 0.3); break;
      case 'crouch': case 'crouchWalk': {
        if (st === 'crouchWalk') gait(0.35, 0.4, 0.2, 0.5, 0.02, 0.0);
        tgt.thighL[0] += -1.25; tgt.thighR[0] += -1.25; tgt.shinL[0] += 1.9; tgt.shinR[0] += 1.9;
        tgt.footL[0] += -0.65; tgt.footR[0] += -0.65; tgt.spine[0] = 0.45; tgt.neck[0] = -0.35;
        tgt.armL[0] -= 0.6; tgt.armR[0] -= 0.6; tgt.forearmL[0] = -1.2; tgt.forearmR[0] = -1.2;
        hipsY += -0.42; lean = 0.15; break;
      }
      case 'jump': case 'fall': {
        const up = st === 'jump';
        tgt.thighL[0] = up ? -0.9 : -0.3; tgt.thighR[0] = up ? -0.2 : 0.2; tgt.shinL[0] = up ? 1.4 : 0.6; tgt.shinR[0] = up ? 0.6 : 0.5;
        tgt.armL[0] = up ? -0.9 : -0.4; tgt.armR[0] = up ? 0.5 : -0.4; tgt.armL[2] = 0.5; tgt.armR[2] = -0.5;
        tgt.forearmL[0] = -0.8; tgt.forearmR[0] = -0.6;
        if (!up) { tgt.armL[2] = 1.0 + Math.sin(T * 9) * 0.2; tgt.armR[2] = -1.0 - Math.sin(T * 9) * 0.2; }
        break;
      }
      case 'sit': case 'eat': case 'drive': case 'ride': {
        tgt.thighL[0] = -1.5; tgt.thighR[0] = -1.5; tgt.shinL[0] = 1.45; tgt.shinR[0] = 1.45;
        tgt.thighL[1] = 0.1; tgt.thighR[1] = -0.1;
        tgt.spine[0] = -0.05;
        hipsY = -0.44; hipsZ = 0.0;
        if (st === 'drive') {
          tgt.armL[0] = -1.05; tgt.armR[0] = -1.05; tgt.forearmL[0] = -0.55; tgt.forearmR[0] = -0.55;
          tgt.armL[2] = -0.25; tgt.armR[2] = 0.25;
          const steer = this.steer || 0;
          tgt.armL[0] += steer * 0.25; tgt.armR[0] -= steer * 0.25; tgt.neck[1] = -steer * 0.25;
        } else if (st === 'ride') {
          tgt.armL[0] = -1.2; tgt.armR[0] = -1.2; tgt.forearmL[0] = -0.3; tgt.forearmR[0] = -0.3;
          tgt.armL[2] = -0.35; tgt.armR[2] = 0.35; tgt.spine[0] = 0.35; tgt.thighL[1] = 0.25; tgt.thighR[1] = -0.25;
        } else if (st === 'eat') {
          // fork / burger to the mouth every ~3 s
          const k = Math.max(0, Math.sin(T * 2.1));
          tgt.armR[0] = -0.55 - k * 0.6; tgt.forearmR[0] = -1.1 - k * 1.0; tgt.armR[2] = 0.15;
          tgt.armL[0] = -0.6; tgt.forearmL[0] = -1.2; tgt.armL[2] = -0.15;
          tgt.neck[0] = 0.15 - k * 0.1; tgt.jaw[0] = k > 0.85 ? 0.12 * Math.abs(Math.sin(T * 14)) : 0;
        } else {
          tgt.armL[0] = -0.5; tgt.armR[0] = -0.5; tgt.forearmL[0] = -1.0; tgt.forearmR[0] = -1.0;
          tgt.armL[2] = -0.12; tgt.armR[2] = 0.12;
        }
        break;
      }
      case 'phone': {
        tgt.armR[0] = -0.35; tgt.armR[2] = -0.55; tgt.forearmR[0] = -2.35; tgt.forearmR[1] = 0.3; tgt.neck[2] = 0.12;
        break;
      }
      case 'handsUp': {
        tgt.armL[2] = 2.6; tgt.armR[2] = -2.6; tgt.forearmL[2] = 0.4; tgt.forearmR[2] = -0.4; break;
      }
      case 'talk': {
        const g1 = Math.sin(T * 2.3), g2 = Math.sin(T * 1.7 + 1);
        tgt.armR[0] = -0.4 - 0.25 * g1; tgt.forearmR[0] = -1.2 - 0.3 * g2; tgt.armR[2] = 0.1;
        tgt.armL[0] = -0.15 - 0.15 * g2; tgt.forearmL[0] = -0.6;
        tgt.neck[1] = 0.12 * g2; tgt.head[0] = 0.05 * g1;
        break;
      }
      case 'punch': {
        const k = Math.max(0, Math.sin(Math.min(1, this.actionT / 0.35) * Math.PI));
        tgt.armR[0] = -1.5 * k - 0.3; tgt.forearmR[0] = -1.4 + 1.2 * k; tgt.chest[1] = -0.5 * k; tgt.spine[1] = -0.2 * k;
        tgt.armL[0] = -1.1; tgt.forearmL[0] = -1.8; tgt.thighL[0] = -0.25; tgt.thighR[0] = 0.25; tgt.shinR[0] = 0.3;
        break;
      }
      case 'aim': {
        tgt.armR[0] = -1.5; tgt.armR[2] = 0.15; tgt.forearmR[0] = -0.05; tgt.armL[0] = -1.35; tgt.armL[2] = -0.35;
        tgt.forearmL[0] = -0.45; tgt.chest[1] = 0.15; tgt.neck[1] = -0.1;
        if (sp > 0.5) gait(0.35, 0.6, 0, 0, 0.02, 0.0), tgt.armR[0] = -1.5, tgt.armL[0] = -1.35, tgt.forearmR[0] = -0.05, tgt.forearmL[0] = -0.45;
        break;
      }
      case 'swim': {
        const s = Math.sin(P);
        tgt.armL[0] = -2.6 * (0.5 + 0.5 * s); tgt.armR[0] = -2.6 * (0.5 - 0.5 * s);
        tgt.thighL[0] = 0.25 * s; tgt.thighR[0] = -0.25 * s; hipsY = -1.05; lean = 1.35; break;
      }
      case 'idle': default: {
        // weight shifts and small head movements
        const w = Math.sin(T * 0.37);
        tgt.hips[2] = 0.025 * w; tgt.thighL[2] = -0.025 * w; tgt.thighR[2] = -0.025 * w;
        tgt.shinL[0] = 0.06 + 0.05 * Math.max(0, w); tgt.shinR[0] = 0.06 + 0.05 * Math.max(0, -w);
        tgt.neck[1] = 0.12 * Math.sin(T * 0.21); tgt.head[0] = 0.04 * Math.sin(T * 0.29);
        tgt.armL[0] = 0.03; tgt.armR[0] = 0.03;
      }
    }
    // knocked down: lying on the back, then getting up (blend)
    const kd = this.knock;
    if (kd > 0) {
      lean = THREE.MathUtils.lerp(lean, -1.5, kd);
      hipsY = THREE.MathUtils.lerp(hipsY, -0.82, kd);
      for (const n of ['armL', 'armR']) tgt[n][2] = THREE.MathUtils.lerp(tgt[n][2], n === 'armL' ? 1.3 : -1.3, kd);
      tgt.thighL[0] = THREE.MathUtils.lerp(tgt.thighL[0], -0.3, kd); tgt.shinL[0] = THREE.MathUtils.lerp(tgt.shinL[0], 0.7, kd);
      tgt.neck[0] = THREE.MathUtils.lerp(tgt.neck[0], -0.3, kd);
    }
    // turn lean (into the curve) when moving fast
    tgt.spine[2] += -this.turnRate * Math.min(sp, 6) * 0.02;
    // smoothing toward the targets (critically damped feel)
    const k = 1 - Math.exp(-dt * (st === 'punch' ? 30 : 14));
    for (const n of BONE_NAMES) {
      const b = this.bones[n]; if (!b) continue;
      const c = this.cur[n], t = tgt[n];
      c.x += (t[0] - c.x) * k; c.y += (t[1] - c.y) * k; c.z += (t[2] - c.z) * k;
      if (n === 'eyeL' || n === 'eyeR') continue;
      b.rotation.set(c.x, c.y, c.z);
    }
    this.hipsY += (hipsY - this.hipsY) * k;
    this.lean += (lean - this.lean) * k;
    const hb = this.bones.hips;
    hb.position.copy(this.restPos.hips);
    hb.position.y += this.hipsY;
    hb.position.z += hipsZ;
    hb.rotation.x += this.lean;
    // ---------------- face
    if (this.lod <= 1) this.facial(dt, cam);
  }

  facial(dt, cam) {
    const e = this.expr;
    // blinking: every 2-6 s, sometimes a double blink; 0.16 s close / open
    this.blinkT -= dt;
    if (this.blinkT <= 0 && this.blinkPhase < 0) { this.blinkPhase = 0; this.blinkT = 2 + Math.random() * 4; if (Math.random() < 0.15) this.blinkT = 0.35; }
    let blink = 0;
    if (this.blinkPhase >= 0) {
      this.blinkPhase += dt / 0.16;
      blink = Math.sin(Math.min(1, this.blinkPhase) * Math.PI);
      if (this.blinkPhase >= 1) this.blinkPhase = -1;
    }
    if (this.state === 'dead') blink = 0.6;
    e.blinkL = e.blinkR = Math.max(blink, e.squint || 0);
    const k = 1 - Math.exp(-dt * 9);
    for (const n in this.exprTarget) e[n] += (this.exprTarget[n] - e[n]) * k;
    // talking moves the jaw
    if (this.talkT > 0) {
      this.talkT -= dt;
      e.mouthOpen = Math.max(e.mouthOpen, 0.35 * Math.abs(Math.sin(this.time * 11)) * Math.abs(Math.sin(this.time * 3.3)));
    }
    for (const mesh of this.meshes) {
      const inf = mesh.morphTargetInfluences; if (!inf) continue;
      for (const n in e) { const i = this.morph[n]; if (i !== undefined) inf[i] = e[n]; }
    }
    // eyes: look at the gaze target (camera / another character) within limits, with small saccades
    const eL = this.bones.eyeL, eR = this.bones.eyeR;
    if (eL && eR) {
      let yaw = 0, pitch = 0;
      if (this.gaze) {
        this.bones.head.getWorldPosition(tmpV);
        const d = this.gaze.clone().sub(tmpV);
        const inv = new THREE.Quaternion(); this.bones.head.getWorldQuaternion(inv); inv.invert();
        d.applyQuaternion(inv);
        yaw = THREE.MathUtils.clamp(Math.atan2(d.x, d.z), -0.6, 0.6);
        pitch = THREE.MathUtils.clamp(-Math.atan2(d.y, Math.hypot(d.x, d.z)), -0.4, 0.4);
      }
      if (Math.random() < dt * 1.5) this.sacc = [(Math.random() - 0.5) * 0.12, (Math.random() - 0.5) * 0.06];
      const s = this.sacc || [0, 0];
      for (const b of [eL, eR]) b.rotation.set(pitch + s[1], yaw + s[0], 0);
    }
  }

  /** world-space position of a bone (e.g. 'handR' for props) */
  bonePos(name, out = new THREE.Vector3()) { return this.bones[name].getWorldPosition(out); }
}
