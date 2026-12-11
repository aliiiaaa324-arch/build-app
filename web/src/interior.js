// Car interiors, one per car type. Built once per model from the measured window line (glass.js) and the car's
// size, then cloned with the car. Each style has its own materials: leather with stitched panels and grain,
// cloth/velour, Alcantara, carbon twill, wood veneer, brushed aluminium, soft-touch plastic, carpet; all canvas-
// generated textures with bump detail, PBR (MeshStandardMaterial).
// Parts: shaped seats (cushion, backrest, side bolsters, headrests; bench seats in the old sedans), rear bench,
// dashboard with instrument hood, vents, glovebox, a steering wheel (rim, three spokes, airbag hub) on a column,
// lit instrument cluster with moving speed and rpm needles, a centre screen (navigation) or an old-school radio,
// centre console with gear lever and cup holders (or a column shifter), three pedals, door panels with armrests
// and handles, carpet and headliner. Taxis get a meter, police cars a laptop.
// The steering wheel turns 1.5 turns lock to lock (ratio ~15:1), the needles follow speed and rpm.
import * as THREE from 'three';

// ------------------------------------------------------------------ styles
const STYLES = {
  // wheel: rim kind; amb: ambient light strip colour (null = none); big: large floating screen on the dash
  luxury: { clock: true, seat: ['leather', 0xc8b18e, 0xf1e6d0], trim: 0x2a2623, accent: 'wood', head: 0xd9d0c0, carpet: 0x3a3229, dash: 0x1e1b19, glow: '#cfe6ff', screen: 'nav', shift: 'console', bucket: false, wheel: 'wood', amb: 0xffb070, big: true },
  luxuryBlack: { clock: true, seat: ['leather', 0x1f1d1c, 0xb9a27a], trim: 0x1b1a19, accent: 'wood', head: 0x2c2a28, carpet: 0x1c1b1a, dash: 0x161514, glow: '#ffffff', screen: 'nav', shift: 'console', bucket: false, wheel: 'wood', amb: 0x6fb7ff, big: true },
  sport: { cluster: 'race', seat: ['alcantara', 0x1a1a1b, 0xd01c22], trim: 0x151516, accent: 'carbon', head: 0x1d1d1e, carpet: 0x141414, dash: 0x121213, glow: '#ff3a30', screen: 'nav', shift: 'paddles', bucket: true, wheel: 'sport', amb: 0xff2a20 },
  classic: { cluster: 'ribbon', seat: ['velour', 0x6b2a2e, 0x8a4448], trim: 0x4a2224, accent: 'woodOld', head: 0xb8ab98, carpet: 0x3d1d1f, dash: 0x2c1a1a, glow: '#7dff9a', screen: 'radio', shift: 'column', bucket: false, bench: true, wheel: 'classic' },
  classicBlue: { cluster: 'ribbon', seat: ['velour', 0x34425e, 0x4b5b7d], trim: 0x2a3449, accent: 'woodOld', head: 0xb9b2a4, carpet: 0x232b3b, dash: 0x1e2433, glow: '#7dff9a', screen: 'radio', shift: 'column', bucket: false, bench: true, wheel: 'classic' },
  offroad: { transfer: true, seat: ['cloth', 0x4a4d50, 0x6b6f73], trim: 0x2a2c2e, accent: 'alu', head: 0x8e8d88, carpet: 0x252627, dash: 0x1f2122, glow: '#ffb347', screen: 'nav', shift: 'console', bucket: false, wheel: 'std', grab: true },
  work: { seat: ['cloth', 0x3c3f44, 0x55595f], trim: 0x3a3c3f, accent: 'plastic', head: 0x9a988f, carpet: 0x2a2b2c, dash: 0x2a2c2e, glow: '#ffffff', screen: 'radio', shift: 'console', bucket: false, wheel: 'std', mats: 'rubber' },
  standard: { seat: ['leather', 0x262627, 0x5a5a5c], trim: 0x1f2021, accent: 'alu', head: 0x8f8b84, carpet: 0x1e1f20, dash: 0x18191a, glow: '#9fd0ff', screen: 'nav', shift: 'console', bucket: false, wheel: 'std' },
  police: { seat: ['cloth', 0x1c1d1f, 0x3a3c40], trim: 0x1d1e20, accent: 'plastic', head: 0x7d7b76, carpet: 0x18191a, dash: 0x161718, glow: '#9fd0ff', screen: 'nav', shift: 'console', bucket: false, wheel: 'std', mats: 'rubber' },
  taxi: { seat: ['leather', 0xbfa985, 0xe7dcc6], trim: 0x2c2a27, accent: 'alu', head: 0xcfc6b5, carpet: 0x2a2724, dash: 0x1c1b1a, glow: '#9fd0ff', screen: 'nav', shift: 'console', bucket: false, wheel: 'std', mats: 'rubber' },
};
export function styleFor(id) {
  if (/^landcruiser|^lux_suv|^suv_white/.test(id)) return ['luxury', STYLES.luxury];
  if (/^lux_sedan|^lux_coupe|^gt_coupe|^suv_black|^sedan_gold/.test(id)) return ['luxuryBlack', STYLES.luxuryBlack];
  if (/^sports_|^supercar|^hypercar|^muscle|^drift|^rally|^fastback/.test(id)) return ['sport', STYLES.sport];
  if (id === 'kaprees') return ['classic', STYLES.classic];
  if (/^police/.test(id)) return ['police', STYLES.police];
  if (/^taxi/.test(id)) return ['taxi', STYLES.taxi];
  if (/^kaprees_90|^sedan_90s/.test(id)) return ['classicBlue', STYLES.classicBlue];
  if (/^offroad_/.test(id)) return ['offroad', STYLES.offroad];
  if (/^van|^pickup|^minivan|^boxtruck|^semi|^ambulance|^firetruck|^bus/.test(id)) return ['work', STYLES.work];
  return ['standard', STYLES.standard];
}

// ------------------------------------------------------------------ textures (canvas, cached)
const texCache = new Map();
function canvasTex(key, size, draw, rep = 1) {
  if (texCache.has(key)) return texCache.get(key);
  const c = document.createElement('canvas'); c.width = c.height = size; const g = c.getContext('2d');
  draw(g, size);
  const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; t.wrapS = t.wrapT = THREE.RepeatWrapping; t.repeat.set(rep, rep);
  t.anisotropy = 4; texCache.set(key, t); return t;
}
const hex = (n) => '#' + n.toString(16).padStart(6, '0');
function grain(g, s, amt, scale = 1) {
  const img = g.getImageData(0, 0, s, s), d = img.data;
  for (let i = 0; i < d.length; i += 4) { const n = (Math.random() - 0.5) * amt; d[i] += n; d[i + 1] += n; d[i + 2] += n; }
  g.putImageData(img, 0, 0);
}
function seatTex(kind, base, stitch) {
  return canvasTex(`seat_${kind}_${base}_${stitch}`, 512, (g, s) => {
    g.fillStyle = hex(base); g.fillRect(0, 0, s, s);
    if (kind === 'velour' || kind === 'cloth') {
      // woven fabric: fine cross-hatch
      g.globalAlpha = kind === 'velour' ? 0.08 : 0.14;
      for (let i = 0; i < s; i += 3) { g.fillStyle = i % 6 ? '#000' : '#fff'; g.fillRect(i, 0, 1, s); g.fillRect(0, i, s, 1); }
      g.globalAlpha = 1; grain(g, s, kind === 'velour' ? 10 : 18);
    } else grain(g, s, kind === 'alcantara' ? 10 : 16);
    // centre insert panel: perforated (leather) or quilted channels
    const x0 = s * 0.28, x1 = s * 0.72;
    g.fillStyle = 'rgba(0,0,0,0.12)'; g.fillRect(x0, 0, x1 - x0, s);
    if (kind === 'leather') { g.fillStyle = 'rgba(0,0,0,0.35)'; for (let y = 8; y < s; y += 12) for (let x = x0 + 8; x < x1 - 4; x += 12) { g.beginPath(); g.arc(x + (y % 24 ? 6 : 0), y, 1.6, 0, 7); g.fill(); } }
    if (kind === 'velour') { g.fillStyle = 'rgba(0,0,0,0.25)'; for (let y = 0; y < s; y += 64) g.fillRect(x0, y, x1 - x0, 3); }
    // horizontal stitched seams across the centre insert
    if (kind === 'leather' || kind === 'alcantara') for (let y = s * 0.2; y < s; y += s * 0.2) {
      g.fillStyle = 'rgba(0,0,0,0.45)'; g.fillRect(x0, y - 1, x1 - x0, 2);
      g.fillStyle = hex(stitch); for (let x = x0 + 4; x < x1 - 4; x += 9) { g.fillRect(x, y - 5, 5, 1.6); g.fillRect(x, y + 4, 5, 1.6); }
    }
    // seams with contrast stitching on both sides
    for (const x of [x0, x1]) {
      g.fillStyle = 'rgba(0,0,0,0.55)'; g.fillRect(x - 1.5, 0, 3, s);
      g.fillStyle = hex(stitch);
      for (let y = 0; y < s; y += 9) { g.fillRect(x - 7, y, 2, 5); g.fillRect(x + 5, y, 2, 5); }
    }
    // edge piping
    g.fillStyle = 'rgba(0,0,0,0.4)'; g.fillRect(0, 0, s, 4); g.fillRect(0, s - 4, s, 4); g.fillRect(0, 0, 4, s); g.fillRect(s - 4, 0, 4, s);
  });
}
function accentTex(kind) {
  return canvasTex('acc_' + kind, 512, (g, s) => {
    if (kind === 'wood' || kind === 'woodOld') {
      g.fillStyle = kind === 'wood' ? '#4a2a17' : '#5b3a20'; g.fillRect(0, 0, s, s);
      for (let i = 0; i < 160; i++) {
        const y = Math.random() * s, a = Math.random() * 0.25;
        g.strokeStyle = `rgba(${Math.random() < 0.5 ? '20,8,2' : '140,90,50'},${a})`; g.lineWidth = 1 + Math.random() * 3;
        g.beginPath(); g.moveTo(0, y); for (let x = 0; x <= s; x += 16) g.lineTo(x, y + Math.sin(x * 0.02 + i) * 6 + Math.sin(x * 0.005 + i * 0.3) * 14); g.stroke();
      }
    } else if (kind === 'carbon') {
      g.fillStyle = '#0d0d0f'; g.fillRect(0, 0, s, s);
      const c = 16; for (let y = 0; y < s; y += c) for (let x = 0; x < s; x += c) {
        const k = ((x / c + y / c) % 4) < 2; const gr = g.createLinearGradient(x, y, k ? x + c : x, k ? y : y + c);
        gr.addColorStop(0, '#1b1c20'); gr.addColorStop(0.5, '#34363c'); gr.addColorStop(1, '#141417'); g.fillStyle = gr; g.fillRect(x + 1, y + 1, c - 2, c - 2);
      }
    } else if (kind === 'alu') {
      g.fillStyle = '#9ea2a6'; g.fillRect(0, 0, s, s);
      for (let y = 0; y < s; y++) { g.fillStyle = `rgba(${Math.random() < 0.5 ? '255,255,255' : '0,0,0'},${Math.random() * 0.12})`; g.fillRect(0, y, s, 1); }
    } else { g.fillStyle = '#2b2c2e'; g.fillRect(0, 0, s, s); grain(g, s, 14); }
  });
}
function plainTex(key, base, amt) { return canvasTex(key + base, 256, (g, s) => { g.fillStyle = hex(base); g.fillRect(0, 0, s, s); grain(g, s, amt); }); }

function climateTex(glow) {   // climate / switch panel: two dials, temperature read-outs, a row of buttons
  return canvasTex('clim' + glow, 256, (g, s) => {
    g.fillStyle = '#151617'; g.fillRect(0, 0, s, s);
    g.fillStyle = '#26282a'; for (let i = 0; i < 6; i++) g.fillRect(14 + i * 39, 170, 32, 40);
    g.fillStyle = glow; g.globalAlpha = 0.85; for (let i = 0; i < 6; i++) g.fillRect(24 + i * 39, 176, 12, 3);
    g.font = 'bold 30px sans-serif'; g.textAlign = 'center'; g.fillText('21.5', 48, 70); g.fillText('22.0', 208, 70);
    g.font = '18px sans-serif'; g.fillText('AUTO', 128, 64); g.fillText('A/C', 128, 120); g.globalAlpha = 1;
    g.strokeStyle = '#444'; g.lineWidth = 6; for (const x of [48, 208]) { g.beginPath(); g.arc(x, 128, 26, 0, 7); g.stroke(); }
  });
}
function matTex(base, rubber) {   // floor mats: ribbed rubber or bound carpet
  return canvasTex('mat' + base + rubber, 256, (g, s) => {
    g.fillStyle = hex(base); g.fillRect(0, 0, s, s); grain(g, s, rubber ? 10 : 34);
    if (rubber) { g.fillStyle = 'rgba(255,255,255,0.05)'; for (let y = 10; y < s; y += 18) g.fillRect(16, y, s - 32, 6); }
    g.strokeStyle = rubber ? 'rgba(255,255,255,0.06)' : 'rgba(0,0,0,0.5)'; g.lineWidth = 12; g.strokeRect(6, 6, s - 12, s - 12);
  });
}
function beltTex() { return canvasTex('belt', 128, (g, s) => { g.fillStyle = '#1b1c1e'; g.fillRect(0, 0, s, s); g.fillStyle = 'rgba(255,255,255,0.05)'; for (let x = 0; x < s; x += 4) g.fillRect(x, 0, 2, s); }); }

// 80s/90s American sedan: horizontal ribbon speedometer (0-85 mph) with fuel and temperature dials
function ribbonTex(glow) {
  return canvasTex('ribbon' + glow, 512, (g, s) => {
    g.fillStyle = '#0b0c0c'; g.fillRect(0, 0, s, s);
    g.strokeStyle = '#3a3a3a'; g.lineWidth = 4; g.strokeRect(40, 150, 432, 120);
    g.fillStyle = glow; g.font = 'bold 24px sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    for (let v = 0; v <= 85; v += 5) { const x = 60 + v / 85 * 392; g.fillRect(x - 1.5, 200, 3, v % 10 ? 14 : 26); if (v % 10 === 0) g.fillText(String(v), x, 180); }
    g.font = '16px sans-serif'; g.fillText('MPH', 256, 250);
    for (const [cx, l] of [[120, 'FUEL'], [392, 'TEMP']]) { g.beginPath(); g.arc(cx, 370, 54, Math.PI, 0); g.stroke(); g.fillText(l, cx, 395); }
    g.fillStyle = '#d0b070'; g.font = 'bold 18px serif'; g.fillText('BROUGHAM', 256, 450);
  });
}
// sports car: big central tachometer with a red line, digital speed read-out area
function raceTex(glow) {
  return canvasTex('race' + glow, 512, (g, s) => {
    g.fillStyle = '#060606'; g.fillRect(0, 0, s, s);
    g.lineWidth = 10; g.strokeStyle = '#222'; g.beginPath(); g.arc(372, 200, 108, Math.PI * 0.75, Math.PI * 2.25); g.stroke();
    g.strokeStyle = glow; g.beginPath(); g.arc(372, 200, 108, Math.PI * 0.75 + Math.PI * 1.5 * 0.8, Math.PI * 2.25); g.stroke();
    g.fillStyle = '#eee'; g.font = 'bold 22px sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    for (let v = 0; v <= 9; v++) { const a = Math.PI * 0.75 + v / 9 * Math.PI * 1.5; g.fillText(String(v), 372 + Math.cos(a) * 80, 200 + Math.sin(a) * 80); }
    g.strokeStyle = '#ddd'; g.lineWidth = 3; g.beginPath(); g.arc(140, 200, 100, Math.PI * 0.75, Math.PI * 2.25); g.stroke();
    for (let v = 0; v <= 320; v += 40) { const a = Math.PI * 0.75 + v / 320 * Math.PI * 1.5; g.fillText(String(v), 140 + Math.cos(a) * 74, 200 + Math.sin(a) * 74); }
    g.fillStyle = glow; g.font = 'bold 30px monospace'; g.fillText('SPORT+', 256, 420);
  });
}
function clockTex() {
  return canvasTex('clock', 256, (g, s) => {
    g.fillStyle = '#f2efe6'; g.beginPath(); g.arc(128, 128, 120, 0, 7); g.fill();
    g.fillStyle = '#222'; for (let i = 0; i < 12; i++) { const a = i / 12 * Math.PI * 2; g.save(); g.translate(128 + Math.sin(a) * 100, 128 - Math.cos(a) * 100); g.rotate(a); g.fillRect(-2, -8, 4, i % 3 ? 10 : 18); g.restore(); }
    g.lineWidth = 6; g.strokeStyle = '#111'; g.beginPath(); g.moveTo(128, 128); g.lineTo(128 + 50, 128 - 30); g.stroke();
    g.lineWidth = 4; g.beginPath(); g.moveTo(128, 128); g.lineTo(128 - 20, 128 - 80); g.stroke();
  });
}
function gaugeTex(glow) {
  return canvasTex('gauge' + glow, 512, (g, s) => {
    g.fillStyle = '#050608'; g.fillRect(0, 0, s, s);
    const dial = (cx, cy, r, max, step, label) => {
      g.strokeStyle = glow; g.lineWidth = 3; g.globalAlpha = 0.9;
      g.beginPath(); g.arc(cx, cy, r, Math.PI * 0.75, Math.PI * 2.25); g.stroke();
      g.font = 'bold 20px sans-serif'; g.fillStyle = glow; g.textAlign = 'center'; g.textBaseline = 'middle';
      for (let v = 0; v <= max; v += step) {
        const a = Math.PI * 0.75 + (v / max) * Math.PI * 1.5;
        g.beginPath(); g.moveTo(cx + Math.cos(a) * r, cy + Math.sin(a) * r); g.lineTo(cx + Math.cos(a) * (r - 14), cy + Math.sin(a) * (r - 14)); g.stroke();
        g.fillText(String(v), cx + Math.cos(a) * (r - 34), cy + Math.sin(a) * (r - 34));
      }
      g.font = '16px sans-serif'; g.fillText(label, cx, cy + r * 0.45); g.globalAlpha = 1;
    };
    dial(140, 200, 115, 240, 40, 'km/h'); dial(372, 200, 115, 8, 1, 'x1000 rpm');
    g.fillStyle = glow; g.globalAlpha = 0.5; g.fillRect(206, 420, 100, 30); g.globalAlpha = 1;
    g.fillStyle = '#000'; g.font = 'bold 22px monospace'; g.textAlign = 'center'; g.fillText('D', 256, 436);
  });
}
function screenTex(kind) {
  return canvasTex('scr_' + kind, 512, (g, s) => {
    if (kind === 'radio') {
      g.fillStyle = '#121212'; g.fillRect(0, 0, s, s);
      g.fillStyle = '#ff9a2a'; g.globalAlpha = 0.95; g.fillRect(60, 170, 392, 120); g.globalAlpha = 1;
      g.fillStyle = '#2a1500'; g.font = 'bold 72px monospace'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText('FM 101.5', 256, 232);
      g.fillStyle = '#3a3a3a'; for (let i = 0; i < 6; i++) g.fillRect(56 + i * 68, 330, 56, 40);
      g.fillStyle = '#555'; g.fillRect(140, 400, 232, 22);    // cassette slot
    } else if (kind === 'meter') {
      g.fillStyle = '#0a0a0a'; g.fillRect(0, 0, s, s); g.fillStyle = '#ff2a1a'; g.font = 'bold 120px monospace'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText('12.50', 256, 256);
      g.font = 'bold 50px sans-serif'; g.fillText('TAXI', 256, 120);
    } else if (kind === 'laptop') {
      g.fillStyle = '#0b1830'; g.fillRect(0, 0, s, s); g.fillStyle = '#2f6fe0'; g.fillRect(0, 0, s, 48);
      g.fillStyle = '#cfe0ff'; g.font = '22px monospace'; ['UNIT 12  ONLINE', 'PLATE CHECK  ----', 'CALLS  2 OPEN', 'BOLO: GREY SEDAN'].forEach((t, i) => g.fillText(t, 24, 100 + i * 40));
    } else {
      // navigation map
      g.fillStyle = '#0f1419'; g.fillRect(0, 0, s, s);
      g.strokeStyle = '#2b3642'; g.lineWidth = 10; for (let i = 0; i < 6; i++) { g.beginPath(); g.moveTo(0, 40 + i * 90); g.lineTo(s, 20 + i * 95); g.stroke(); g.beginPath(); g.moveTo(30 + i * 95, 0); g.lineTo(60 + i * 85, s); g.stroke(); }
      g.strokeStyle = '#3aa0ff'; g.lineWidth = 14; g.beginPath(); g.moveTo(256, 470); g.lineTo(250, 300); g.lineTo(380, 210); g.lineTo(400, 60); g.stroke();
      g.fillStyle = '#fff'; g.beginPath(); g.moveTo(256, 440); g.lineTo(240, 480); g.lineTo(272, 480); g.fill();
      g.fillStyle = 'rgba(20,24,30,0.9)'; g.fillRect(0, 0, s, 56); g.fillStyle = '#e8eef5'; g.font = 'bold 28px sans-serif'; g.fillText('250 m  Ocean Drive', 20, 38);
    }
  });
}

// ------------------------------------------------------------------ materials per style (shared by all cars of that style)
const matCache = new Map();
function materials(name, st) {
  if (matCache.has(name)) return matCache.get(name);
  const [kind, base, stitch] = st.seat;
  const seatT = seatTex(kind, base, stitch);
  const acc = accentTex(st.accent);
  const M = {
    seat: new THREE.MeshStandardMaterial({ map: seatT, bumpMap: seatT, bumpScale: 0.6, roughness: kind === 'leather' ? 0.48 : 0.92, metalness: 0 }),
    trim: new THREE.MeshStandardMaterial({ map: plainTex('trim', st.trim, 12), bumpMap: plainTex('trim', st.trim, 12), bumpScale: 0.3, roughness: 0.7 }),
    dash: new THREE.MeshStandardMaterial({ map: plainTex('dash', st.dash, 10), roughness: 0.62 }),
    accent: new THREE.MeshStandardMaterial({ map: acc, roughness: st.accent === 'alu' ? 0.32 : st.accent === 'carbon' ? 0.25 : 0.35, metalness: st.accent === 'alu' ? 0.9 : 0 }),
    head: new THREE.MeshStandardMaterial({ map: plainTex('head', st.head, 8), roughness: 0.95 }),
    carpet: new THREE.MeshStandardMaterial({ map: plainTex('carpet', st.carpet, 30), roughness: 1 }),
    chrome: new THREE.MeshStandardMaterial({ color: 0xd8d8d8, roughness: 0.15, metalness: 1 }),
    rubber: new THREE.MeshStandardMaterial({ color: 0x111111, roughness: 0.75 }),
    gauge: new THREE.MeshBasicMaterial({ map: st.cluster === 'ribbon' ? ribbonTex(st.glow) : st.cluster === 'race' ? raceTex(st.glow) : gaugeTex(st.glow) }),
    clockFace: new THREE.MeshBasicMaterial({ map: clockTex() }),
    screen: new THREE.MeshBasicMaterial({ map: screenTex(st.screen) }),
    meter: new THREE.MeshBasicMaterial({ map: screenTex('meter') }),
    laptop: new THREE.MeshBasicMaterial({ map: screenTex('laptop') }),
    needle: new THREE.MeshBasicMaterial({ color: 0xff3b1e }),
    amb: new THREE.MeshBasicMaterial({ color: new THREE.Color(st.amb || 0xffffff).multiplyScalar(2.2) }),
    mirror: new THREE.MeshStandardMaterial({ color: 0xbfc4c8, roughness: 0.04, metalness: 1 }),
    plastic: new THREE.MeshStandardMaterial({ map: plainTex('pl', 0x1a1b1c, 8), roughness: 0.55 }),
    climate: new THREE.MeshStandardMaterial({ map: climateTex(st.glow), emissiveMap: climateTex(st.glow), emissive: 0xffffff, emissiveIntensity: 0.6, roughness: 0.4 }),
    mat: new THREE.MeshStandardMaterial({ map: matTex(st.mats === 'rubber' ? 0x161616 : st.carpet, st.mats === 'rubber'), roughness: 1 }),
    belt: new THREE.MeshStandardMaterial({ map: beltTex(), roughness: 0.85 }),
    alloy: new THREE.MeshStandardMaterial({ color: 0x5a6068, roughness: 0.28, metalness: 0.85 }),
    glowBtn: new THREE.MeshBasicMaterial({ color: new THREE.Color(st.glow).multiplyScalar(0.9) }),
    reading: new THREE.MeshStandardMaterial({ color: 0xf2efe6, emissive: 0xfff4dc, emissiveIntensity: 0.25, roughness: 0.3 }),
    hazard: new THREE.MeshStandardMaterial({ color: 0xa50a10, roughness: 0.35, metalness: 0.2 }),
  };
  matCache.set(name, M); return M;
}

// ------------------------------------------------------------------ geometry helpers
/** box with rounded edges (radius r), so no part reads as a plain cube */
function rbox(w, h, d, r = 0.03, seg = 3) {
  const g = new THREE.BoxGeometry(w, h, d, seg, seg, seg), p = g.attributes.position, v = new THREE.Vector3(), inner = new THREE.Vector3();
  const hx = w / 2 - r, hy = h / 2 - r, hz = d / 2 - r;
  for (let i = 0; i < p.count; i++) {
    v.fromBufferAttribute(p, i);
    inner.set(Math.max(-hx, Math.min(hx, v.x)), Math.max(-hy, Math.min(hy, v.y)), Math.max(-hz, Math.min(hz, v.z)));
    v.sub(inner); if (v.lengthSq() > 1e-9) v.setLength(r); v.add(inner); p.setXYZ(i, v.x, v.y, v.z);
  }
  g.computeVertexNormals(); return g;
}
/** side profile pts [[z, y], ...] (smooth closed outline) extruded across the car (x) with soft rounded edges.
 *  UVs: u across the width (0..1, so stitched centre panels line up), v along the surface (metres) */
function slab(pts, w, bevel = 0.03, smooth = true) {
  const sh = new THREE.Shape();
  if (smooth) {
    const v = pts.map(([z, y]) => new THREE.Vector2(z, y));
    const curve = new THREE.SplineCurve([...v, v[0]]);
    sh.setFromPoints(curve.getPoints(pts.length * 8));
  } else { sh.moveTo(pts[0][0], pts[0][1]); for (const [z, y] of pts.slice(1)) sh.lineTo(z, y); }
  const d = Math.max(0.01, w - bevel * 2);
  const g = new THREE.ExtrudeGeometry(sh, { depth: d, bevelEnabled: true, bevelThickness: bevel, bevelSize: bevel * 0.8, bevelSegments: 4, curveSegments: 6 });
  g.rotateY(-Math.PI / 2); g.translate(d / 2, 0, 0);       // shape x -> car z, extrusion -> car x, centred
  const p = g.attributes.position, uv = g.attributes.uv;
  for (let i = 0; i < p.count; i++) uv.setXY(i, (p.getX(i) + w / 2) / w, (p.getY(i) + p.getZ(i)) * 1.6);
  g.computeVertexNormals();
  return g;
}

class Parts {
  constructor() { this.by = new Map(); }
  add(key, geo, x = 0, y = 0, z = 0, rx = 0, ry = 0, rz = 0) {
    if (rz) geo.rotateZ(rz); if (rx) geo.rotateX(rx); if (ry) geo.rotateY(ry);
    geo.translate(x, y, z);
    const g = geo.index ? geo.toNonIndexed() : geo;
    if (!this.by.has(key)) this.by.set(key, []);
    this.by.get(key).push(g); return g;
  }
  mesh(M, name) {
    const keys = [...this.by.keys()], lists = keys.map(k => this.by.get(k));
    let n = 0; for (const l of lists) for (const g of l) n += g.attributes.position.count;
    const P = new Float32Array(n * 3), N = new Float32Array(n * 3), U = new Float32Array(n * 2);
    const out = new THREE.BufferGeometry(); let o = 0;
    keys.forEach((k, ki) => {
      const start = o;
      for (const g of lists[ki]) {
        if (!g.attributes.normal) g.computeVertexNormals();
        P.set(g.attributes.position.array, o * 3); N.set(g.attributes.normal.array, o * 3);
        if (g.attributes.uv) U.set(g.attributes.uv.array, o * 2);
        o += g.attributes.position.count;
      }
      out.addGroup(start, o - start, ki);
    });
    out.setAttribute('position', new THREE.BufferAttribute(P, 3)); out.setAttribute('normal', new THREE.BufferAttribute(N, 3)); out.setAttribute('uv', new THREE.BufferAttribute(U, 2));
    const m = new THREE.Mesh(out, keys.map(k => M[k])); m.name = name; return m;
  }
}

// ------------------------------------------------------------------ the interior
/** c: measured cabin {x0,x1,z0,z1,sill,roof}; size: [w,h,l]; id: vehicle id */
export function buildInterior(c, size, id) {
  const [sname, st] = styleFor(id);
  const M = materials(sname, st);
  const L = size[2], W = Math.min(c.x1 - c.x0, size[0] * 0.84) * 0.92, cx = (c.x0 + c.x1) / 2;
  const cabH = c.roof - c.sill;
  // windscreen base: the front of the measured glass, unless the glass found was only at the back (trucks)
  const cabFwd = /^van|^bus|^boxtruck|^semi|^ambulance|^firetruck/.test(id);
  let zW = c.zW != null ? c.zW : (c.z1 > 0.2 ? c.z1 : L * 0.22);
  if (!cabFwd) zW = Math.min(zW, L * 0.5 - 1.1);   // a car always has a bonnet in front of the windscreen
  // seat height from the window line, but always leaving head room under the roof (low sports cars sit low)
  const seatY0 = Math.min(Math.max(0.28, c.sill - 0.62) + 0.2, c.roof - 0.95);
  const floor = Math.min(Math.max(0.28, c.sill - 0.62), seatY0 - 0.18);
  const zDash = zW - 0.22, zFront = zW - 1.05;
  const twoSeat = /^sports_|^supercar|^hypercar/.test(id);
  const zRear = zFront - 0.95, hasRear = !twoSeat && zRear - 0.4 > -L / 2 + 0.7 && c.z0 < zRear + 0.2;
  const zBack = hasRear ? zRear - 0.45 : zFront - 0.55;
  const drvX = cx + W * 0.24, pasX = cx - W * 0.24;
  const P = new Parts(), parts = new THREE.Group(); parts.name = 'cabin';
  const ambient = [];   // ambient light strips, lit with the engine

  // shell: carpet floor, door panels and bulkheads up to the window line, headliner
  const wallTop = c.sill + 0.04, len = zW - zBack;
  P.add('carpet', rbox(W, 0.04, len, 0.015), cx, floor, (zW + zBack) / 2);
  for (const s of [-1, 1]) {
    P.add('trim', rbox(0.05, wallTop - floor, len, 0.02), cx + s * W / 2, (floor + wallTop) / 2, (zW + zBack) / 2);
    // door panels: armrest, accent strip, chrome handle, speaker
    P.add('trim', rbox(0.1, 0.06, len * 0.55, 0.025), cx + s * (W / 2 - 0.06), c.sill - 0.2, zFront + 0.05);
    P.add('accent', rbox(0.02, 0.05, len * 0.6, 0.01), cx + s * (W / 2 - 0.03), c.sill - 0.05, zFront + 0.1);
    P.add('chrome', rbox(0.03, 0.025, 0.12, 0.01), cx + s * (W / 2 - 0.04), c.sill - 0.1, zFront + 0.45);
    P.add('rubber', new THREE.CylinderGeometry(0.07, 0.07, 0.015, 16), cx + s * (W / 2 - 0.03), floor + 0.22, zFront + 0.35, 0, 0, Math.PI / 2);
    P.add('chrome', new THREE.TorusGeometry(0.072, 0.006, 6, 24), cx + s * (W / 2 - 0.035), floor + 0.22, zFront + 0.35, 0, Math.PI / 2);
    P.add('trim', rbox(0.07, 0.05, len * 0.9, 0.024), cx + s * (W / 2 - 0.02), c.sill + 0.02, (zW + zBack) / 2);           // padded door cap
    P.add('seat', rbox(0.025, 0.2, len * 0.38, 0.02), cx + s * (W / 2 - 0.03), c.sill - 0.18, zFront - 0.05);                // leather / cloth door insert
    P.add('trim', rbox(0.06, 0.1, len * 0.4, 0.02), cx + s * (W / 2 - 0.05), floor + 0.1, zFront + 0.25);                   // map pocket
    P.add('plastic', rbox(0.06, 0.012, 0.16, 0.006), cx + s * (W / 2 - 0.08), c.sill - 0.165, zFront + 0.02);             // window switches
    for (let k = 0; k < (hasRear ? 4 : 2); k++) P.add('chrome', rbox(0.025, 0.006, 0.025, 0.003), cx + s * (W / 2 - 0.08), c.sill - 0.156, zFront - 0.04 + k * 0.035);
    if (st.amb) { const a = new THREE.Mesh(new THREE.BoxGeometry(0.004, 0.004, len * 0.6), M.amb); a.position.set(cx + s * (W / 2 - 0.045), c.sill - 0.03, zFront + 0.1); ambient.push(a); }
  }
  P.add('trim', rbox(W, wallTop - floor, 0.05, 0.02), cx, (floor + wallTop) / 2, zBack);
  // headliner ends at the top of the windscreen; A- and B-pillars (the exterior shell is invisible from inside)
  const zTop = zW - Math.min(0.75, cabH * 1.25), hlLen = zTop - zBack + 0.1;
  const hl = rbox(W * 0.98, 0.03, hlLen, 0.012); P.add('head', hl, cx, c.roof - 0.04, zBack + hlLen / 2 - 0.05);
  P.add('head', rbox(W * 0.9, 0.04, 0.12, 0.02), cx, c.roof - 0.07, zTop);            // windscreen header
  for (const s of [-1, 1]) {
    P.add('head', rbox(0.32, 0.018, 0.17, 0.008), cx + s * W * 0.24, c.roof - 0.065, zTop - 0.06, 0.1);               // sun visor
    P.add('mirror', rbox(0.1, 0.006, 0.06, 0.003), cx + s * W * 0.24, c.roof - 0.076, zTop - 0.05, 0.1);              // vanity mirror
    P.add('trim', rbox(0.025, 0.03, 0.22, 0.012), cx + s * (W / 2 - 0.04), c.roof - 0.1, zFront - 0.05);              // grab handle
  }
  // rear-view mirror on its stalk, dome / map light
  P.add('plastic', new THREE.CylinderGeometry(0.008, 0.01, 0.07, 6), cx, c.roof - 0.09, zTop + 0.02);
  P.add('plastic', rbox(0.27, 0.075, 0.035, 0.02), cx, c.roof - 0.15, zTop - 0.0, -0.08);
  P.add('mirror', rbox(0.25, 0.058, 0.004, 0.002), cx, c.roof - 0.15, zTop - 0.019, -0.08);
  P.add('plastic', rbox(0.3, 0.035, 0.2, 0.015), cx, c.roof - 0.065, zTop - 0.16);                 // overhead console
  for (const k of [-1, 1]) P.add('reading', rbox(0.06, 0.008, 0.07, 0.004), cx + k * 0.075, c.roof - 0.084, zTop - 0.18);   // reading lights
  if (st.grab) P.add('plastic', rbox(0.3, 0.035, 0.035, 0.015), pasX, c.sill - 0.02, zDash - 0.28);                     // off-road passenger grab bar

  // dashboard: main body, padded top, instrument hood, accent band, vents, glovebox
  const dashY = c.sill - 0.04;
  // main body: slopes up from the windscreen base, rounded padded lip, then a lower face curving into the footwell
  P.add('dash', slab([[0.3, 0.02], [0.05, 0.1], [-0.16, 0.1], [-0.25, 0.04], [-0.27, -0.08], [-0.2, -0.22], [0.05, -0.3], [0.3, -0.26]], W, 0.04), cx, dashY, zDash);
  P.add('trim', slab([[0.22, 0.09], [0.02, 0.14], [-0.17, 0.135], [-0.24, 0.1], [-0.2, 0.085], [0.0, 0.1]], W * 0.97, 0.02), cx, dashY - 0.01, zDash);   // stitched soft-touch top
  P.add('accent', slab([[-0.24, 0.035], [-0.27, -0.02], [-0.262, -0.06], [-0.235, -0.01]], W * 0.95, 0.008, false), cx, dashY, zDash);                  // full-width wood / carbon / aluminium band
  // two-tone lower dash: leather-wrapped knee panel in the seat colour on luxury cars, soft trim elsewhere
  P.add(st.big ? 'seat' : 'trim', slab([[-0.272, -0.07], [-0.282, -0.1], [-0.215, -0.24], [-0.2, -0.235], [-0.262, -0.1], [-0.258, -0.07]], W * 0.9, 0.01, false), cx, dashY, zDash);
  P.add('chrome', slab([[-0.262, -0.062], [-0.276, -0.066], [-0.274, -0.072], [-0.26, -0.068]], W * 0.9, 0.003, false), cx, dashY, zDash);   // bright seam line
  // instrument hood (binnacle) over the cluster
  P.add('dash', slab([[0.0, 0.12], [-0.06, 0.2], [-0.15, 0.215], [-0.21, 0.19], [-0.19, 0.17], [-0.1, 0.17], [-0.03, 0.12]], 0.46, 0.025), drvX, dashY, zDash);
  if (st.amb) for (const z0 of [zDash - 0.255]) { const a = new THREE.Mesh(new THREE.BoxGeometry(W * 0.9, 0.004, 0.004), M.amb); a.position.set(cx, dashY - 0.068, z0 + 0.012); ambient.push(a); }
  for (const vx of [cx + W * 0.42, cx + W * 0.1, cx - W * 0.1, cx - W * 0.42]) {
    P.add('chrome', rbox(0.13, 0.06, 0.02, 0.01), vx, dashY + 0.04, zDash - 0.26);
    for (let k = 0; k < 3; k++) P.add('rubber', rbox(0.11, 0.008, 0.015, 0.003), vx, dashY + 0.025 + k * 0.016, zDash - 0.262);
  }
  P.add('trim', rbox(0.42, 0.14, 0.03, 0.02), pasX, dashY - 0.1, zDash - 0.255);   // glovebox lid
  P.add('chrome', rbox(0.08, 0.015, 0.02, 0.006), pasX, dashY - 0.06, zDash - 0.27);

  // centre stack and console
  const stackX = cx;
  P.add('dash', rbox(0.3, 0.42, 0.32, 0.04), stackX, dashY - 0.28, zDash - 0.14);
  if (!st.bench) {
    P.add('trim', rbox(0.26, 0.2, len * 0.42, 0.05), stackX, floor + 0.12, zFront + 0.05);
    P.add('accent', rbox(0.22, 0.02, len * 0.3, 0.01), stackX, floor + 0.225, zFront + 0.08);
    for (const k of [-1, 1]) {
      P.add('rubber', new THREE.CylinderGeometry(0.035, 0.035, 0.03, 14), stackX + k * 0.055, floor + 0.235, zFront - 0.12);
      P.add('alloy', new THREE.TorusGeometry(0.037, 0.005, 6, 22), stackX + k * 0.055, floor + 0.251, zFront - 0.12, Math.PI / 2);
    }
    if (!st.mats && st.screen !== 'radio') P.add('rubber', rbox(0.14, 0.008, 0.12, 0.01), stackX, floor + 0.236, zFront + 0.12);   // wireless charging pad
    P.add('trim', slab([[-0.16, 0], [0.12, 0], [0.12, 0.05], [-0.16, 0.06]], 0.24, 0.03), stackX, seatY0 + 0.12, zFront - 0.12);   // armrest lid
    if (st.shift === 'paddles') {   // short sequential selector, start button
      P.add('accent', rbox(0.06, 0.05, 0.1, 0.02), stackX, floor + 0.27, zFront + 0.28);
      P.add('needle', new THREE.CylinderGeometry(0.018, 0.018, 0.01, 16), stackX + 0.08, floor + 0.24, zFront + 0.4, 0, 0, 0);
    } else if (st.big) {            // luxury: wooden T-handle selector on a chrome gate
      P.add('chrome', rbox(0.09, 0.008, 0.16, 0.004), stackX, floor + 0.232, zFront + 0.28);
      P.add('chrome', new THREE.CylinderGeometry(0.01, 0.01, 0.1, 8), stackX, floor + 0.29, zFront + 0.28);
      P.add('accent', rbox(0.05, 0.07, 0.09, 0.025), stackX, floor + 0.36, zFront + 0.28);
    } else {                        // manual / automatic lever with a leather boot
      P.add('seat', new THREE.ConeGeometry(0.05, 0.08, 10), stackX, floor + 0.27, zFront + 0.28);
      P.add('chrome', new THREE.CylinderGeometry(0.008, 0.008, st.mats ? 0.2 : 0.14, 8), stackX, floor + (st.mats ? 0.37 : 0.34), zFront + 0.28);
      P.add('accent', new THREE.SphereGeometry(0.03, 12, 10), stackX, floor + (st.mats ? 0.48 : 0.42), zFront + 0.28);
    }
    P.add('rubber', new THREE.CylinderGeometry(0.02, 0.02, 0.015, 14), stackX - 0.07, floor + 0.235, zFront + 0.42);   // drive-mode knob
  }
  // climate panel with two chrome knobs under the screen
  const clim = new THREE.PlaneGeometry(0.24, 0.12); clim.rotateY(Math.PI); clim.rotateX(-0.25);
  P.add('climate', clim, stackX, dashY - (st.screen === 'radio' ? 0.05 : 0.27), zDash - 0.31);
  const climY = dashY - (st.screen === 'radio' ? 0.05 : 0.27);
  for (const k of [-1, 0, 1]) {
    P.add('alloy', new THREE.CylinderGeometry(0.02, 0.022, 0.022, 20), stackX + k * 0.085, climY - 0.01, zDash - 0.322, Math.PI / 2 - 0.25);
    P.add('trim', new THREE.CylinderGeometry(0.01, 0.01, 0.006, 14), stackX + k * 0.085, climY - 0.01, zDash - 0.335, Math.PI / 2 - 0.25);
  }
  for (let i = 0; i < 6; i++) P.add(i === 0 ? 'hazard' : 'alloy', rbox(0.03, 0.016, 0.014, 0.004), stackX - 0.1 + i * 0.04, climY - 0.08, zDash - 0.3);
  if (st.bench) { P.add('chrome', rbox(0.22, 0.01, 0.01, 0.004), stackX, dashY - 0.28, zDash - 0.3); }   // ashtray lid

  // seats: sculpted cushion with raised thigh lip, backrest with lumbar curve, side bolsters (tall wings on
  // bucket seats), plastic side trim, adjustable headrest on chrome posts, seat belt from the B-pillar
  const seatY = seatY0, sw = W * 0.36;
  const seat = (x, z, w, bucket, bench) => {
    const cw = bucket || bench ? w : w - 0.1;
    P.add('seat', slab([[-0.24, -0.06], [0.2, -0.06], [0.27, 0.0], [0.25, 0.07], [0.05, 0.05], [-0.22, 0.06]], cw, 0.035), x, seatY - 0.02, z);
    // backrest: front surface with lumbar bulge, thick rounded back, reclined ~18 degrees
    P.add('seat', slab([[-0.24, 0.02], [-0.19, 0.22], [-0.24, 0.45], [-0.31, 0.66], [-0.39, 0.67], [-0.37, 0.4], [-0.35, 0.05]], cw, 0.04), x, seatY + 0.02, z);
    if (!bench) for (const k of [-1, 1]) {
      const bh = bucket ? 0.12 : 0.06, bx = x + k * (w / 2 - 0.045);
      P.add('seat', slab([[-0.22, -0.03], [0.22, -0.03], [0.24, 0.05], [0.0, 0.05 + bh], [-0.2, 0.06 + bh]], 0.1, 0.035), bx, seatY - 0.02, z);
      P.add('seat', slab([[-0.27, 0.06], [-0.17, 0.16], [-0.2, 0.42], [-0.27, 0.6 + (bucket ? 0.08 : 0)], [-0.36, 0.6], [-0.36, 0.1]], 0.1, 0.035), bx + k * 0.01, seatY + 0.04, z);
      P.add('plastic', rbox(0.02, 0.1, 0.42, 0.01), x + k * (w / 2 + 0.005), seatY - 0.07, z);
    }
    if (bucket) for (const k of [-1, 1]) P.add('accent', rbox(0.02, 0.08, 0.05, 0.01), x + k * 0.07, seatY + 0.66, z - 0.36);   // harness slots
    P.add('rubber', rbox(w * 0.7, 0.1, 0.4, 0.02), x, seatY - 0.13, z);
    P.add('chrome', rbox(0.025, 0.02, 0.45, 0.008), x + w * 0.3, floor + 0.03, z, 0); P.add('chrome', rbox(0.025, 0.02, 0.45, 0.008), x - w * 0.3, floor + 0.03, z);   // seat rails
  };
  const headrest = (x, z) => {
    P.add('seat', slab([[-0.04, 0], [0.03, 0.02], [0.02, 0.16], [-0.05, 0.18], [-0.07, 0.08]], 0.25, 0.035), x, seatY + 0.7, z - 0.37);
    for (const k of [-1, 1]) P.add('chrome', new THREE.CylinderGeometry(0.006, 0.006, 0.09, 6), x + k * 0.06, seatY + 0.68, z - 0.38);
  };
  if (st.bench) { seat(cx, zFront, W * 0.88, false, true); headrest(drvX, zFront); headrest(pasX, zFront); }
  else { seat(drvX, zFront, sw, st.bucket); seat(pasX, zFront, sw, st.bucket); if (!st.bucket) { headrest(drvX, zFront); headrest(pasX, zFront); } }
  // seat belts: B-pillar anchor, diagonal strap resting against the backrest, buckle by the cushion
  for (const [x, s] of [[drvX, 1], [pasX, -1]]) {
    const ax = cx + s * (W / 2 - 0.1), ay = seatY + 0.72, az = zFront - 0.38, bx = x - s * 0.12, by = seatY + 0.08, bz = zFront - 0.2;
    const len = Math.hypot(ax - bx, ay - by, az - bz);
    const b = new THREE.PlaneGeometry(0.05, len); const q = new THREE.Quaternion().setFromUnitVectors(new THREE.Vector3(0, 1, 0), new THREE.Vector3(ax - bx, ay - by, az - bz).normalize());
    b.applyQuaternion(q); P.add('belt', b, (ax + bx) / 2, (ay + by) / 2, (az + bz) / 2 - 0.02);
    P.add('chrome', rbox(0.04, 0.05, 0.02, 0.008), ax, ay, az + 0.02);
    P.add(st.bucket ? 'hazard' : 'plastic', rbox(0.04, 0.07, 0.03, 0.01), x - s * (sw / 2 + 0.02), seatY + 0.02, zFront - 0.2);
  }
  if (hasRear) {
    P.add('seat', slab([[-0.24, -0.06], [0.2, -0.06], [0.25, 0.0], [0.22, 0.07], [-0.22, 0.07]], W * 0.9, 0.04), cx, seatY, zRear);
    P.add('seat', slab([[-0.24, 0.02], [-0.2, 0.25], [-0.26, 0.6], [-0.36, 0.6], [-0.36, 0.05]], W * 0.9, 0.045), cx, seatY + 0.02, zRear);
    for (const hx of [cx - W * 0.3, cx, cx + W * 0.3]) P.add('seat', slab([[-0.035, 0], [0.025, 0.02], [0.015, 0.13], [-0.045, 0.14]], 0.22, 0.03), hx, seatY + 0.64, zRear - 0.32);
    if (!st.bench) P.add('trim', rbox(0.2, 0.06, 0.3, 0.025), cx, seatY + 0.2, zRear - 0.02);   // fold-down armrest
  }
  // floor mats
  for (const [x, z] of [[drvX, zFront + 0.45], [pasX, zFront + 0.45], ...(hasRear ? [[cx + W * 0.25, zRear + 0.42], [cx - W * 0.25, zRear + 0.42]] : [])]) P.add('mat', rbox(sw * 0.95, 0.012, 0.5, 0.005), x, floor + 0.026, z);

  // pedals
  const metalPedals = st.bucket || st.big;
  for (const [k, w] of [[0.07, 0.07], [0.0, 0.1], [-0.08, 0.07]]) {
    P.add(metalPedals ? 'alloy' : 'rubber', rbox(w, 0.1, 0.015, 0.008), drvX + k, floor + 0.14, zDash - 0.45, -0.5);
    if (metalPedals) for (let j = 0; j < 3; j++) P.add('rubber', rbox(w * 0.6, 0.008, 0.006, 0.002), drvX + k, floor + 0.11 + j * 0.028, zDash - 0.457 + j * 0.014, -0.5);
  }

  // screens: navigation / radio in the stack, taxi meter, police laptop
  const scr = new THREE.Mesh(new THREE.PlaneGeometry(st.screen === 'radio' ? 0.2 : st.big ? 0.32 : 0.24, st.screen === 'radio' ? 0.1 : st.big ? 0.15 : 0.15), M.screen);
  if (st.big) {   // tablet-style screen standing on top of the dash
    scr.position.set(stackX, dashY + 0.2, zDash - 0.105); scr.rotation.set(-0.12, Math.PI, 0);
    P.add('plastic', rbox(0.34, 0.17, 0.02, 0.012), stackX, dashY + 0.2, zDash - 0.093, -0.12);
  } else { scr.position.set(stackX, dashY - (st.screen === 'radio' ? 0.18 : 0.06), zDash - 0.305); scr.rotation.set(0.12, Math.PI, 0); }
  if (st.screen !== 'radio' && !st.big) P.add('plastic', rbox(0.27, 0.18, 0.012, 0.01), stackX, dashY - 0.06, zDash - 0.298, -0.12);
  const lit = new THREE.Group(); lit.name = 'lit'; lit.add(scr);
  if (/^taxi/.test(id)) { const t = new THREE.Mesh(new THREE.PlaneGeometry(0.16, 0.07), M.meter); t.position.set(cx, dashY + 0.19, zDash - 0.06); t.rotation.set(-0.3, Math.PI, 0); lit.add(t); P.add('rubber', rbox(0.17, 0.08, 0.06, 0.01), cx, dashY + 0.19, zDash - 0.03); }
  if (/^police/.test(id)) {
    P.add('chrome', new THREE.CylinderGeometry(0.012, 0.012, 0.3, 8), stackX - 0.12, floor + 0.35, zFront + 0.25);
    P.add('rubber', rbox(0.3, 0.02, 0.22, 0.01), stackX - 0.18, floor + 0.52, zFront + 0.2, -0.1, 0.5);
    const lp = new THREE.Mesh(new THREE.PlaneGeometry(0.28, 0.18), M.laptop); lp.position.set(stackX - 0.2, floor + 0.62, zFront + 0.3); lp.rotation.set(-0.2, Math.PI + 0.5, 0); lit.add(lp);
  }

  // instrument cluster with needles (lit group: shown while the engine runs)
  const cl = new THREE.Mesh(new THREE.PlaneGeometry(0.36, 0.18), M.gauge);
  cl.geometry.attributes.uv.array.set([0, 0.95, 1, 0.95, 0, 0.12, 1, 0.12]);
  cl.position.set(drvX, dashY + 0.12, zDash - 0.19); cl.rotation.set(-0.15, Math.PI, 0); lit.add(cl);
  const needle = (name, nx) => {
    const piv = new THREE.Group(); piv.name = name; piv.position.set(nx, 0.016, 0.003);
    const n = new THREE.Mesh(new THREE.PlaneGeometry(0.004, 0.065), M.needle); n.position.y = 0.028; piv.add(n); cl.add(piv); return piv;
  };
  // cluster plane faces the driver (rotated PI): local +x is the driver's right, as drawn in the texture
  if (st.cluster === 'ribbon') {
    const piv = new THREE.Group(); piv.name = 'ribbonS'; piv.position.set(-0.138, 0.016, 0.003);
    const n = new THREE.Mesh(new THREE.PlaneGeometry(0.004, 0.022), M.needle); piv.add(n); cl.add(piv);
  } else { needle('needleS', -0.082); needle('needleR', 0.082); }
  if (st.clock) {   // analog clock in the centre of the dash, chrome bezel
    const ck = new THREE.Mesh(new THREE.CircleGeometry(0.035, 24), M.clockFace); ck.position.set(cx, dashY + (st.big ? 0.04 : -0.02), zDash - 0.262); ck.rotation.y = Math.PI; parts.add(ck);
    P.add('chrome', new THREE.TorusGeometry(0.037, 0.005, 6, 24), cx, dashY + (st.big ? 0.04 : -0.02), zDash - 0.264);
  }
  if (st.transfer) {   // 4x4 transfer-case lever next to the gear lever
    P.add('chrome', new THREE.CylinderGeometry(0.007, 0.007, 0.12, 8), stackX - 0.07, floor + 0.3, zFront + 0.33);
    P.add('rubber', new THREE.SphereGeometry(0.022, 10, 8), stackX - 0.07, floor + 0.37, zFront + 0.33);
  }

  // steering wheel: column, then a spinning group with rim, three spokes and the airbag hub
  const col = new THREE.Group(); col.name = 'steerCol';
  col.position.set(drvX, dashY - 0.03, zDash - 0.4); col.rotation.x = 0.42;   // tilted back toward the driver
  const spin = new THREE.Group(); spin.name = 'steer'; col.add(spin);
  // rim kinds: sport = thick flat-bottomed Alcantara with a red top marker and carbon paddles; wood = leather with
  // wood upper and lower sections; classic = big thin rim with a chrome horn ring; std = leather, three spokes
  const kind = st.wheel || 'std', rimR = kind === 'sport' ? 0.17 : kind === 'classic' ? 0.21 : 0.19, rimT = kind === 'sport' ? 0.024 : kind === 'classic' ? 0.013 : 0.02;
  const SW = new Parts();
  if (kind === 'sport') {
    SW.add('seat', new THREE.TorusGeometry(rimR, rimT, 12, 40, Math.PI * 1.62), 0, 0, 0, 0, 0, -Math.PI * 0.31);
    SW.add('seat', rbox(rimR * 1.0, rimT * 2, rimT * 2, rimT * 0.9), 0, -rimR * 0.84, 0);   // flat bottom
    SW.add('needle', rbox(0.016, 0.04, 0.05, 0.006), 0, rimR, 0);
    for (const k of [-1, 1]) SW.add('accent', rbox(0.06, 0.12, 0.008, 0.004), k * 0.1, 0.02, 0.045);                   // shift paddles
  } else if (kind === 'wood') {
    SW.add('seat', new THREE.TorusGeometry(rimR, rimT, 12, 40));
    SW.add('accent', new THREE.TorusGeometry(rimR, rimT + 0.002, 12, 20, Math.PI * 0.5), 0, 0, 0, 0, 0, Math.PI * 0.25);
    SW.add('accent', new THREE.TorusGeometry(rimR, rimT + 0.002, 12, 14, Math.PI * 0.3), 0, 0, 0, 0, 0, Math.PI * 1.35);
  } else {
    SW.add(kind === 'classic' ? 'dash' : 'seat', new THREE.TorusGeometry(rimR, rimT, 10, 40));
    if (kind === 'classic') SW.add('chrome', new THREE.TorusGeometry(rimR * 0.62, 0.006, 6, 30), 0, 0, -0.01);
  }
  SW.add('dash', slab([[-0.03, -0.04], [0.03, -0.04], [0.035, 0.04], [-0.035, 0.04]], 0.12, 0.025), 0, 0, 0.01);   // airbag hub
  SW.add('accent', rbox(0.04, 0.016, 0.005, 0.004), 0, 0, -0.03);                                          // badge
  const spokes = kind === 'classic' ? [Math.PI * 0.08, Math.PI * 0.92] : [0, Math.PI, -Math.PI / 2];
  for (const a of spokes) {
    const sp = rbox(rimR - 0.04, kind === 'classic' ? 0.018 : 0.035, 0.014, 0.006); sp.translate((rimR - 0.04) / 2 + 0.03, 0, 0); SW.add(a === -Math.PI / 2 ? 'dash' : kind === 'classic' ? 'chrome' : 'plastic', sp, 0, 0, 0.005, 0, 0, a);
    if (kind !== 'classic' && (a === 0 || a === Math.PI)) for (let b = 0; b < 2; b++) for (const yy of [0.013, -0.009]) SW.add('glowBtn', rbox(0.015, 0.011, 0.004, 0.002), Math.cos(a) * (0.072 + b * 0.022), yy, -0.004);   // multifunction buttons
  }
  spin.add(SW.mesh(M, 'steerWheel'));
  const colGeo = new THREE.CylinderGeometry(0.03, 0.04, 0.3, 10); colGeo.rotateX(Math.PI / 2); colGeo.translate(0, 0, 0.17);
  const colMesh = new THREE.Mesh(colGeo, M.dash); col.add(colMesh);
  if (st.shift === 'column') { const stalk = new THREE.Mesh(new THREE.CylinderGeometry(0.007, 0.007, 0.2, 6), M.chrome); stalk.rotation.z = Math.PI / 2 - 0.3; stalk.position.set(-0.12, 0.03, 0.08); col.add(stalk); }

  const shell = P.mesh(M, 'cabinShell');
  for (const a of ambient) lit.add(a);
  parts.add(shell, lit, col);
  for (const o of [shell, colMesh]) { o.castShadow = false; o.receiveShadow = true; }
  parts.userData.cabin = true;
  parts.traverse(o => { o.userData.cabin = true; });
  parts.userData.seat = { x: drvX, y: seatY, z: zFront };
  parts.userData.eye = { x: drvX, y: seatY + 0.76, z: zFront - 0.22 };
  parts.userData.style = sname;
  parts.userData.rimR = rimR;
  parts.userData.trim = st.head;
  return parts;
}

/** per-frame: steering wheel 1.5 turns lock to lock, needles follow speed and rpm, lights with the engine */
export const STEER_RATIO = 15.2;
export function updateInterior(cab, v, engine, dt = 0.016) {
  const u = cab.userData; if (!u.steer) { u.steer = cab.getObjectByName('steer'); u.ns = cab.getObjectByName('needleS'); u.nr = cab.getObjectByName('needleR'); u.lit = cab.getObjectByName('lit'); }
  if (u.steer) u.steer.rotation.z = -v.steer * STEER_RATIO;
  if (u.lit) u.lit.visible = engine;
  // dial sweep as drawn: from bottom-left (135deg) clockwise through 270deg; the needle mesh points up at rotation 0
  const ang = (k) => Math.PI * 0.75 - k * Math.PI * 1.5;
  if (u.rb === undefined) u.rb = cab.getObjectByName('ribbonS') || 0;
  if (u.rb) u.rb.position.x = -0.138 + Math.min(1, Math.abs(v.speed) * 2.237 / 85) * 0.276;   // texture u runs along local +x
  if (u.ns) u.ns.rotation.z = ang(Math.min(1, Math.abs(v.speed) * 3.6 / 240));
  if (u.nr) u.nr.rotation.z = ang(Math.min(1, (engine ? v.rpm : 0) / 8000));
  // first-person hands while the player drives from the cockpit
  const want = v.cockpit && engine && v.world?.handsOn !== false;
  if (want && !u.hands) { const f = v.driverFig; u.hands = cockpitHands(f?.children[0]?.material.color.getHex(), f?.children[1]?.material.color.getHex()); cab.add(u.hands); }
  if (u.hands) { u.hands.visible = want; if (want) updateHands(cab, u.hands, dt); }
}

// ------------------------------------------------------------------ first-person hands on the wheel
// Two arms (sleeve, forearm skin, gripping hand) solved each frame with two-bone IK from the shoulders to grip
// points on the rim. The hands hold at roughly 9:15 and follow the rim as it turns; once a hand has travelled too
// far round it lets go and re-grips further back (hand-over-hand), so full lock looks like real steering.
const _v = [new THREE.Vector3(), new THREE.Vector3(), new THREE.Vector3(), new THREE.Vector3(), new THREE.Vector3()];
const _q = new THREE.Quaternion(), _Y = new THREE.Vector3(0, 1, 0), _m = new THREE.Matrix4();
let _handGeo = null;
function handGeos() {
  if (_handGeo) return _handGeo;
  // hand frame: x = radially outward from the wheel centre, y = along the rim, z = toward the dashboard
  const geos = [];
  for (let i = 0; i < 4; i++) {   // four fingers wrapped over the front of the rim (little finger slightly thinner)
    const f = new THREE.TorusGeometry(0.027, i === 3 ? 0.0085 : 0.0098, 7, 12, Math.PI * 1.35);
    f.rotateZ(-Math.PI * 0.35); f.rotateX(Math.PI / 2); f.translate(0, -0.03 + i * 0.02, 0); geos.push(f);
  }
  const back = rbox(0.03, 0.088, 0.075, 0.014); back.translate(0.032, 0.0, -0.012); geos.push(back);          // back of the hand, outside the rim
  const heel = rbox(0.03, 0.05, 0.04, 0.014); heel.translate(0.012, -0.02, -0.04); geos.push(heel);         // heel of the palm, driver side
  const thumb = new THREE.CapsuleGeometry(0.0105, 0.04, 3, 8); thumb.rotateX(0.5); thumb.translate(-0.006, 0.038, -0.03); geos.push(thumb);   // thumb along the rim
  const parts = geos.map(g => g.index ? g.toNonIndexed() : g);
  for (const g of parts) { g.deleteAttribute('uv'); }
  let n = 0; for (const g of parts) n += g.attributes.position.count;
  const P = new Float32Array(n * 3), N = new Float32Array(n * 3); let o = 0;
  for (const g of parts) { g.computeVertexNormals(); P.set(g.attributes.position.array, o * 3); N.set(g.attributes.normal.array, o * 3); o += g.attributes.position.count; }
  const hand = new THREE.BufferGeometry(); hand.setAttribute('position', new THREE.BufferAttribute(P, 3)); hand.setAttribute('normal', new THREE.BufferAttribute(N, 3));
  const limb = new THREE.CylinderGeometry(1, 0.85, 1, 12, 1); limb.translate(0, 0.5, 0);   // unit length along +y, scaled per frame
  _handGeo = { hand, limb }; return _handGeo;
}
export function cockpitHands(shirt = 0x2a2d33, skin = 0xb58263) {
  const G = handGeos(), g = new THREE.Group(); g.name = 'fpHands';
  const shirtM = new THREE.MeshStandardMaterial({ color: shirt, roughness: 0.85 }), skinM = new THREE.MeshStandardMaterial({ color: skin, roughness: 0.55 });
  g.userData.arms = [0, 1].map(i => {
    const up = new THREE.Mesh(G.limb, shirtM), fore = new THREE.Mesh(G.limb, shirtM), wrist = new THREE.Mesh(G.limb, skinM), hand = new THREE.Mesh(G.hand, skinM);
    for (const m of [up, fore, wrist, hand]) { m.frustumCulled = false; m.userData.cabin = true; g.add(m); }
    return { up, fore, wrist, hand, side: i === 0 ? 1 : -1, grip: i === 0 ? 0.25 : Math.PI - 0.25, shown: null };
  });
  g.userData.cabin = true;
  return g;
}
function limbBetween(mesh, a, b, r) {
  const d = _v[4].subVectors(b, a), len = d.length();
  mesh.position.copy(a); mesh.quaternion.setFromUnitVectors(_Y, d.multiplyScalar(1 / Math.max(1e-5, len))); mesh.scale.set(r, len, r);
}
export function updateHands(cab, hands, dt) {
  const u = cab.userData, spin = u.steer; if (!spin) return;
  const rimR = u.rimR || 0.19, seat = u.seat, rot = spin.rotation.z;
  cab.updateMatrixWorld(true);
  _m.copy(cab.matrixWorld).invert();
  for (const A of hands.userData.arms) {
    const rest = A.side > 0 ? 0.25 : Math.PI - 0.25;
    // hand-over-hand: re-grip when the hand has been carried more than ~75 degrees from its resting spot
    let world = A.grip + rot, diff = Math.atan2(Math.sin(world - rest), Math.cos(world - rest));
    if (Math.abs(diff) > 1.3) { A.grip = rest - Math.sign(diff) * 0.55 - rot; world = A.grip + rot; A.lift = 0.12; }
    A.lift = Math.max(0, (A.lift || 0) - dt);
    A.shown = A.shown == null ? world : A.shown + Math.atan2(Math.sin(world - A.shown), Math.cos(world - A.shown)) * Math.min(1, dt * 22);
    // grip point on the rim, in cabin space (spin's parent is the tilted column)
    const gp = _v[0].set(Math.cos(A.shown - rot) * rimR, Math.sin(A.shown - rot) * rimR, -0.01 - A.lift * 0.5).applyMatrix4(spin.matrixWorld).applyMatrix4(_m);
    const sh = _v[1].set(seat.x + A.side * 0.2, seat.y + 0.56, seat.z - 0.24);
    // two-bone IK, elbows hanging down and out
    const d = _v[2].subVectors(gp, sh), dist = d.length(), L = Math.max(0.27, dist * 0.56);
    const dn = d.clone().normalize(), a = Math.min(dist, L * 2 - 0.001) / 2, h = Math.sqrt(Math.max(0, L * L - a * a));
    const hint = _v[3].set(A.side * 0.6, -1, -0.2); hint.addScaledVector(dn, -hint.dot(dn)).normalize();
    const elbow = sh.clone().addScaledVector(dn, a).addScaledVector(hint, h);
    const wristP = gp.clone().addScaledVector(_v[4].subVectors(elbow, gp).normalize(), 0.06);
    limbBetween(A.up, sh, elbow, 0.052);
    limbBetween(A.fore, elbow, wristP.clone().addScaledVector(dn, -0.03), 0.042);
    limbBetween(A.wrist, wristP.clone().addScaledVector(dn, -0.035), gp, 0.026);
    // hand: orient to the wheel frame at the grip angle (local x radial, y tangent)
    A.hand.position.copy(gp);
    spin.getWorldQuaternion(_q); const cq = new THREE.Quaternion(); cab.getWorldQuaternion(cq);
    A.hand.quaternion.copy(cq.invert().multiply(_q)).multiply(new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 0, 1), A.shown - rot));
    if (A.side < 0) A.hand.scale.set(1, -1, 1); else A.hand.scale.set(1, 1, 1);
  }
}
