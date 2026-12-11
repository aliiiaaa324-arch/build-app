// Detailed vehicle lighting. Per car two draw calls:
//  1. housings: physical lens/reflector quads (chrome bowls, projector lenses, red ribbed tail lenses, amber and
//     white sections) that read as real lamps in daylight;
//  2. emissive: one additive mesh holding every lit element: low beam projectors, daytime-running strips, tail LEDs,
//     brake overlay, reverse lamps, front/rear indicators, a directional glow per lamp and the light pool cast on the
//     road. Each element has a channel; the car sets channel intensities each frame (lights, brake, reverse, turn
//     signals with blink, hazards). The glow fades with view angle so lamps flare when they face the camera.
// Lamp placement is measured on the actual model: rays find the front/rear body surface and the hood/trunk line so
// the lamps sit on the body, sized to the car. Measured once per model and cached.
import * as THREE from 'three';

export const CH = { head: 0, drl: 1, tail: 2, brake: 3, rev: 4, indL: 5, indR: 6, pool: 7 };

// ------------------------------------------------------------------ textures (canvas, generated once)
let EMI = null, HOU = null;
function emissiveAtlas() {
  if (EMI) return EMI;
  const c = document.createElement('canvas'); c.width = c.height = 512; const g = c.getContext('2d');
  g.fillStyle = '#000'; g.fillRect(0, 0, 512, 512);
  const glow = (x, y, r, a = 1) => { const gr = g.createRadialGradient(x, y, 0, x, y, r); gr.addColorStop(0, `rgba(255,255,255,${a})`); gr.addColorStop(0.35, `rgba(255,255,255,${a * 0.75})`); gr.addColorStop(1, 'rgba(255,255,255,0)'); g.fillStyle = gr; g.beginPath(); g.arc(x, y, r, 0, 7); g.fill(); };
  // A (0,0)-(256,128): twin projector low beams with reflector ring
  for (const x of [80, 176]) { glow(x, 64, 46, 0.55); g.fillStyle = '#fff'; g.beginPath(); g.arc(x, 64, 20, 0, 7); g.fill(); g.strokeStyle = 'rgba(255,255,255,.6)'; g.lineWidth = 4; g.beginPath(); g.arc(x, 64, 30, 0, 7); g.stroke(); }
  // B (256,0)-(512,128): daytime-running LED strip (an L shaped light guide)
  g.save(); g.translate(256, 0); g.shadowColor = '#fff'; g.shadowBlur = 14; g.strokeStyle = '#fff'; g.lineCap = 'round'; g.lineWidth = 9;
  g.beginPath(); g.moveTo(26, 30); g.lineTo(226, 30); g.lineTo(234, 96); g.stroke(); g.restore();
  // C (0,128)-(256,256): tail lamp: segmented LED bar + C-shaped light guide
  g.save(); g.translate(0, 128); g.shadowColor = '#fff'; g.shadowBlur = 12; g.fillStyle = '#fff';
  for (let i = 0; i < 12; i++) { g.beginPath(); g.arc(24 + i * 18, 40, 6, 0, 7); g.fill(); }
  g.strokeStyle = '#fff'; g.lineWidth = 8; g.beginPath(); g.moveTo(230, 70); g.lineTo(40, 70); g.quadraticCurveTo(20, 70, 20, 92); g.lineTo(20, 110); g.stroke(); g.restore();
  // D (256,128)-(384,256): soft round glow / flare
  glow(320, 192, 62, 1);
  // E (384,128)-(512,256): small lamp (indicator / reverse): rounded rectangle with bloom
  g.save(); g.shadowColor = '#fff'; g.shadowBlur = 18; g.fillStyle = '#fff'; g.beginPath(); g.roundRect(404, 172, 88, 40, 12); g.fill(); g.restore();
  // F (0,256)-(512,512): light pool on the road, brightest close to the car, spreading forward
  const gr = g.createRadialGradient(256, 470, 0, 256, 430, 240); gr.addColorStop(0, 'rgba(255,255,255,0.9)'); gr.addColorStop(0.45, 'rgba(255,255,255,0.4)'); gr.addColorStop(1, 'rgba(255,255,255,0)');
  g.fillStyle = gr; g.fillRect(0, 256, 512, 256);
  // feather every edge so the pool never shows a hard border (near the bumper especially)
  const fade = (x0, y0, x1, y1) => { const lg = g.createLinearGradient(x0, y0, x1, y1); lg.addColorStop(0, 'rgba(0,0,0,1)'); lg.addColorStop(1, 'rgba(0,0,0,0)'); return lg; };
  g.fillStyle = fade(0, 512, 0, 440); g.fillRect(0, 440, 512, 72);
  g.fillStyle = fade(0, 256, 0, 330); g.fillRect(0, 256, 512, 74);
  g.fillStyle = fade(0, 0, 110, 0); g.fillRect(0, 256, 110, 256);
  g.fillStyle = fade(512, 0, 402, 0); g.fillRect(402, 256, 110, 256);
  EMI = new THREE.CanvasTexture(c); EMI.colorSpace = THREE.SRGBColorSpace;
  return EMI;
}
function housingAtlas() {
  if (HOU) return HOU;
  const c = document.createElement('canvas'); c.width = 512; c.height = 256; const g = c.getContext('2d');
  // head housing (0,0)-(256,128): dark chrome bezel, two reflector bowls with projector lenses, clear outer lens
  let gr = g.createLinearGradient(0, 0, 0, 128); gr.addColorStop(0, '#2a2d31'); gr.addColorStop(0.5, '#6d727a'); gr.addColorStop(1, '#1c1e21');
  g.fillStyle = gr; g.beginPath(); g.roundRect(2, 6, 252, 116, 26); g.fill();
  for (const x of [80, 176]) {
    const b = g.createRadialGradient(x - 8, 56, 2, x, 64, 40); b.addColorStop(0, '#ffffff'); b.addColorStop(0.3, '#c9ced6'); b.addColorStop(0.75, '#7a8089'); b.addColorStop(1, '#2b2e33');
    g.fillStyle = b; g.beginPath(); g.arc(x, 64, 38, 0, 7); g.fill();
    const l = g.createRadialGradient(x - 6, 58, 1, x, 64, 18); l.addColorStop(0, '#f4f8ff'); l.addColorStop(0.6, '#9fb3c8'); l.addColorStop(1, '#3b4552');
    g.fillStyle = l; g.beginPath(); g.arc(x, 64, 18, 0, 7); g.fill();
  }
  g.strokeStyle = '#e8ecf2'; g.lineWidth = 6; g.beginPath(); g.moveTo(26, 30); g.lineTo(226, 30); g.lineTo(234, 96); g.stroke();   // DRL light guide
  g.fillStyle = '#d9881a'; g.fillRect(232, 40, 18, 46);   // amber indicator section
  // tail housing (256,0)-(512,128): deep red ribbed lens, clear reverse section, amber indicator
  gr = g.createLinearGradient(0, 0, 0, 128); gr.addColorStop(0, '#5a0006'); gr.addColorStop(0.5, '#9a0a12'); gr.addColorStop(1, '#3a0004');
  g.fillStyle = gr; g.beginPath(); g.roundRect(258, 6, 252, 116, 18); g.fill();
  g.strokeStyle = 'rgba(255,90,90,.35)'; g.lineWidth = 2; for (let y = 14; y < 120; y += 7) { g.beginPath(); g.moveTo(262, y); g.lineTo(506, y); g.stroke(); }
  g.fillStyle = '#d8d8d8'; g.fillRect(262, 82, 70, 32);     // reverse (inboard)
  g.fillStyle = '#c8701a'; g.fillRect(440, 82, 66, 32);     // indicator (outboard)
  g.fillStyle = 'rgba(255,255,255,.18)'; g.fillRect(258, 8, 252, 20);   // lens highlight
  HOU = new THREE.CanvasTexture(c); HOU.colorSpace = THREE.SRGBColorSpace;
  return HOU;
}
const R = { A: [0, 0, 256, 128], B: [256, 0, 256, 128], C: [0, 128, 256, 128], D: [256, 128, 128, 128], E: [384, 128, 128, 128], F: [0, 256, 512, 256] };
const HR = { head: [0, 0, 256, 128], tail: [256, 0, 256, 128] };

// ------------------------------------------------------------------ placement measured on the model
const ray = new THREE.Raycaster();
export function measureRig(model, size) {
  model.updateMatrixWorld(true);
  const meshes = []; model.traverse(o => { if (o.isMesh && !o.name.startsWith('wheel_') && !o.userData.cabin && !o.userData.glass) meshes.push(o); });
  const L = size[2] / 2, W = size[0] / 2, H = size[1];
  const probe = (x, y, front) => {
    ray.set(new THREE.Vector3(x, y, front ? L + 3 : -L - 3), new THREE.Vector3(0, 0, front ? -1 : 1));
    ray.far = L * 1.5 + 3;
    const h = ray.intersectObjects(meshes, false)[0];
    if (!h) return null;
    const n = h.face ? h.face.normal.clone().transformDirection(h.object.matrixWorld) : new THREE.Vector3(0, 0, front ? 1 : -1);
    return { z: h.point.z, n };
  };
  const side = (front) => {
    const x = W * 0.62, rows = [];
    for (let k = 3; k <= 26; k++) { const y = H * k / 28; rows.push({ y, p: probe(x, y, front) }); }
    const ext = front ? Math.max(...rows.filter(r => r.p).map(r => r.p.z)) : Math.min(...rows.filter(r => r.p).map(r => r.p.z));
    if (!isFinite(ext)) return null;
    // hood / trunk line: highest row still on the front (rear) face of the body
    let line = null;
    for (const r of rows) if (r.p && Math.abs(r.p.z - ext) < 0.5) line = r;
    if (!line) return null;
    const y = Math.max(H * 0.28, line.y - Math.min(0.16, H * 0.09));
    const p = probe(x, y, front) || line.p;
    const n = p.n.clone(); n.y *= 0.4; n.x *= 0.5; n.z = front ? Math.max(0.5, n.z) : Math.min(-0.5, n.z); n.normalize();
    return { x, y, z: p.z + (front ? 0.012 : -0.012), n, faceY: line.y };
  };
  return { front: side(true), rear: side(false) };
}

// ------------------------------------------------------------------ geometry builder
function quadInto(arr, center, n, w, h, rect, atlasW, atlasH, color, ch, flat = false) {
  // basis: n is the facing direction; u across (horizontal), v up
  const up = flat ? new THREE.Vector3(0, 0, 1) : new THREE.Vector3(0, 1, 0);
  const u = new THREE.Vector3().crossVectors(up, n).normalize();
  const v = new THREE.Vector3().crossVectors(n, u).normalize();
  const [rx, ry, rw, rh] = rect;
  const u0 = rx / atlasW, u1 = (rx + rw) / atlasW, v0 = 1 - (ry + rh) / atlasH, v1 = 1 - ry / atlasH;
  const corners = [[-1, -1, u0, v0], [1, -1, u1, v0], [1, 1, u1, v1], [-1, 1, u0, v1]];
  const base = arr.pos.length / 3;
  for (const [a, b, cu, cv] of corners) {
    arr.pos.push(center.x + u.x * a * w / 2 + v.x * b * h / 2, center.y + u.y * a * w / 2 + v.y * b * h / 2, center.z + u.z * a * w / 2 + v.z * b * h / 2);
    arr.uv.push(cu, cv); arr.nrm.push(n.x, n.y, n.z);
    if (arr.col) arr.col.push(color[0], color[1], color[2]);
    if (arr.ch) arr.ch.push(ch);
  }
  arr.idx.push(base, base + 1, base + 2, base, base + 2, base + 3);
}
function toGeo(arr) {
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(arr.pos, 3));
  g.setAttribute('uv', new THREE.Float32BufferAttribute(arr.uv, 2));
  g.setAttribute('normal', new THREE.Float32BufferAttribute(arr.nrm, 3));
  if (arr.col) g.setAttribute('color', new THREE.Float32BufferAttribute(arr.col, 3));
  if (arr.ch) g.setAttribute('ch', new THREE.Float32BufferAttribute(arr.ch, 1));
  g.setIndex(arr.idx);
  return g;
}

let housingMat = null;
function getHousingMat() {
  return housingMat || (housingMat = new THREE.MeshPhysicalMaterial({ map: housingAtlas(), roughness: 0.12, metalness: 0.35, clearcoat: 1, clearcoatRoughness: 0.03,
    polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2 }));
}
function emissiveMat() {
  return new THREE.ShaderMaterial({
    transparent: true, depthWrite: false, blending: THREE.AdditiveBlending,
    polygonOffset: true, polygonOffsetFactor: -4, polygonOffsetUnits: -4,
    uniforms: { map: { value: emissiveAtlas() }, uI: { value: new Float32Array(8) } },
    vertexShader: `attribute float ch; attribute vec3 color; varying vec2 vUv; varying vec3 vCol; varying float vI; uniform float uI[8];
      void main(){ vUv = uv; vCol = color; int c = int(ch + 0.5);
        float I = 0.0; for (int k = 0; k < 8; k++) if (k == c) I = uI[k];
        vec4 mv = modelViewMatrix * vec4(position, 1.0);
        vec3 n = normalize(normalMatrix * normal);
        float face = c == 7 ? 1.0 : 0.35 + 0.65 * pow(max(dot(n, normalize(-mv.xyz)), 0.0), 2.0);
        vI = I * face; gl_Position = projectionMatrix * mv; }`,
    fragmentShader: `uniform sampler2D map; varying vec2 vUv; varying vec3 vCol; varying float vI;
      void main(){ if (vI < 0.003) discard; vec3 t = texture2D(map, vUv).rgb; gl_FragColor = vec4(t * vCol * vI, 1.0); }`,
  });
}

/** build both meshes for a vehicle; returns { housing, emissive, I (intensity array), rig } */
export function buildCarLights(v, rig) {
  const L = v.length / 2, W = v.size[0] / 2, H = v.height;
  const fr = rig?.front || { x: W * 0.62, y: H * 0.45, z: L + 0.02, n: new THREE.Vector3(0, 0, 1) };
  const rr = rig?.rear || { x: W * 0.62, y: H * 0.5, z: -L - 0.02, n: new THREE.Vector3(0, 0, -1) };
  const bike = v.isBike;
  const hw = bike ? 0.2 : THREE.MathUtils.clamp(v.size[0] * 0.21, 0.28, 0.5), hh = hw * 0.42;
  const tw = bike ? 0.16 : THREE.MathUtils.clamp(v.size[0] * 0.2, 0.26, 0.48), th = tw * 0.4;
  const hou = { pos: [], uv: [], nrm: [], idx: [] };
  const emi = { pos: [], uv: [], nrm: [], idx: [], col: [], ch: [] };
  const WARM = [1, 0.95, 0.86], COOL = [0.92, 0.96, 1], RED = [1, 0.06, 0.04], AMB = [1, 0.5, 0.05], WHT = [1, 1, 1];
  const sides = bike ? [0] : [-1, 1];
  for (const s of sides) {
    // front: mirrored normal on the left side
    const fn = fr.n.clone(); fn.x *= s || 1;
    const fc = new THREE.Vector3((s || 0) * fr.x, fr.y, fr.z);
    const off = (n, d) => fc.clone().addScaledVector(n, d);
    quadInto(hou, fc, fn, hw, hh, HR.head, 512, 256);
    quadInto(emi, off(fn, 0.004), fn, hw * 0.92, hh * 0.86, R.A, 512, 512, COOL, CH.head);
    quadInto(emi, off(fn, 0.006), fn, hw * 0.95, hh * 0.9, R.B, 512, 512, COOL, CH.drl);
    quadInto(emi, off(fn, 0.012), fn, hw * 2.6, hw * 1.6, R.D, 512, 512, WARM, CH.head);   // flare
    // front indicator at the outer edge of the lamp
    const ic = fc.clone(); ic.x += (s || 0) * hw * 0.42; ic.y -= hh * 0.05;
    const side = s > 0 ? CH.indL : CH.indR;
    quadInto(emi, ic.clone().addScaledVector(fn, 0.008), fn, hw * 0.22, hh * 0.55, R.E, 512, 512, AMB, bike ? CH.indL : side);
    quadInto(emi, ic.clone().addScaledVector(fn, 0.014), fn, hw * 0.9, hw * 0.9, R.D, 512, 512, AMB, bike ? CH.indL : side);
    // rear
    const rn = rr.n.clone(); rn.x *= s || 1;
    const rc = new THREE.Vector3((s || 0) * rr.x, rr.y, rr.z);
    const roff = (p, n, d) => p.clone().addScaledVector(n, d);
    quadInto(hou, rc, rn, tw, th, HR.tail, 512, 256);
    quadInto(emi, roff(rc, rn, 0.004), rn, tw * 0.95, th * 0.9, R.C, 512, 512, RED, CH.tail);
    quadInto(emi, roff(rc, rn, 0.006), rn, tw * 0.95, th * 0.9, R.C, 512, 512, RED, CH.brake);
    quadInto(emi, roff(rc, rn, 0.012), rn, tw * 2.2, tw * 1.3, R.D, 512, 512, RED, CH.brake);
    const rv = rc.clone(); rv.x -= (s || 0) * tw * 0.36; rv.y -= th * 0.3;
    quadInto(emi, roff(rv, rn, 0.008), rn, tw * 0.28, th * 0.32, R.E, 512, 512, WHT, CH.rev);
    quadInto(emi, roff(rv, rn, 0.014), rn, tw * 1.1, tw * 0.9, R.D, 512, 512, WHT, CH.rev);
    const ri = rc.clone(); ri.x += (s || 0) * tw * 0.36; ri.y -= th * 0.3;
    quadInto(emi, roff(ri, rn, 0.008), rn, tw * 0.26, th * 0.32, R.E, 512, 512, AMB, bike ? CH.indL : side);
    quadInto(emi, roff(ri, rn, 0.014), rn, tw * 1.0, tw * 0.8, R.D, 512, 512, AMB, bike ? CH.indL : side);
  }
  // light pool on the road ahead (flat, slightly above the asphalt)
  quadInto(emi, new THREE.Vector3(0, 0.06, L + 7.5), new THREE.Vector3(0, 1, 0), bike ? 4 : 7, 13, R.F, 512, 512, WARM, CH.pool, true);
  // faint red glow on the road behind
  quadInto(emi, new THREE.Vector3(0, 0.06, -L - 1.0), new THREE.Vector3(0, 1, 0), v.size[0] * 1.4, 2.4, R.D, 512, 512, RED, CH.brake, true);
  const housing = new THREE.Mesh(toGeo(hou), getHousingMat());
  const em = emissiveMat();
  const emissive = new THREE.Mesh(toGeo(emi), em);
  emissive.renderOrder = 2; emissive.frustumCulled = false;
  return { housing, emissive, I: em.uniforms.uI.value, front: fr, rear: rr };
}
