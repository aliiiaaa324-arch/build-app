// Workshops (tuning garages): drive into the bay and modify the car you are in: repair, respray (solid, metallic,
// pearl, matte, chrome), engine stages, turbo, brakes, suspension (ride height + grip), neon underglow. The modified
// car becomes your own car: it is saved with its paint and upgrades and waits for you next to the start point.
import * as THREE from 'three';
import { PITCH, BEACH_X0, SIZE } from './city.js';
import { CATALOG } from './vehicles.js';
import { PAINTS } from './paint.js';
import { fmtMoney } from './util.js';
import { ui } from './ui.js';

export const SHOPS = [
  { name: 'Torque Garage', x: -30, z: 5 * PITCH + 50, yaw: Math.PI / 2 },             // west side, opens east onto the avenue
  { name: 'Coastline Customs', x: BEACH_X0 + 26, z: 2 * PITCH + 50, yaw: -Math.PI / 2 }, // by the beach, opens west
  { name: 'Desert Line Motors', x: 2.5 * PITCH, z: -30, yaw: 0 },                       // north edge, opens onto North Hwy
  { name: 'Al Noor Auto Works', x: 7.5 * PITCH, z: -30, yaw: 0 },                       // north-east, by the villas
  { name: 'Sahara 4x4 Offroad', x: -30, z: 2 * PITCH + 50, yaw: Math.PI / 2 },          // west edge, residential side
  { name: 'Southside Tuning', x: 0.6 * PITCH, z: SIZE + 38, yaw: Math.PI },             // south edge, opens onto South Hwy
  { name: 'Marina Performance', x: BEACH_X0 + 26, z: 9 * PITCH + 50, yaw: -Math.PI / 2 }, // south beach
];
const STAGES = { engine: [['Stock', 0, 0], ['Street', 0.1, 2500], ['Sport', 0.2, 6000], ['Race', 0.32, 14000]],
  brakes: [['Stock', 1, 0], ['Sport', 1.15, 1800], ['Race', 1.3, 4200]],
  susp: [['Stock', 0, 0], ['Lowered', 0.03, 1200], ['Sport', 0.05, 2600], ['Competition', 0.08, 5200]] };
const NEON = [['Off', null], ['White', 0xffffff], ['Ice blue', 0x3aa8ff], ['Purple', 0xa040ff], ['Green', 0x30ff70], ['Red', 0xff2030], ['Pink', 0xff40c0]];
const FINISH = [['Solid', 's', 300], ['Metallic', 'm', 600], ['Pearl', 'p', 900], ['Matte', 'x', 1200], ['Chrome', 'c', 6000]];

function signTex(text) {
  const c = document.createElement('canvas'); c.width = 512; c.height = 128; const g = c.getContext('2d');
  const gr = g.createLinearGradient(0, 0, 512, 0); gr.addColorStop(0, '#111'); gr.addColorStop(1, '#222'); g.fillStyle = gr; g.fillRect(0, 0, 512, 128);
  g.fillStyle = '#ff7a1a'; g.fillRect(0, 108, 512, 20);
  g.font = 'bold 58px Arial'; g.textAlign = 'center'; g.fillStyle = '#fff'; g.fillText(text.toUpperCase(), 256, 72);
  g.font = '22px Arial'; g.fillStyle = '#ffb070'; g.fillText('PAINT · PERFORMANCE · REPAIRS', 256, 100);
  const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; return t;
}
let glowTex = null;
function neonTex() {
  if (glowTex) return glowTex;
  const c = document.createElement('canvas'); c.width = c.height = 128; const g = c.getContext('2d');
  const gr = g.createRadialGradient(64, 64, 6, 64, 64, 64); gr.addColorStop(0, 'rgba(255,255,255,1)'); gr.addColorStop(0.5, 'rgba(255,255,255,.5)'); gr.addColorStop(1, 'rgba(255,255,255,0)');
  g.fillStyle = gr; g.fillRect(0, 0, 128, 128); glowTex = new THREE.CanvasTexture(c); return glowTex;
}

/** apply a car's upgrades to its physics and visuals */
export function applyUpgrades(v, up = {}) {
  v.up = { engine: 0, turbo: false, brakes: 0, susp: 0, neon: 0, ...up };
  const base = CATALOG[v.id] || { power: 7, top: 50 };
  const eng = STAGES.engine[v.up.engine][1] + (v.up.turbo ? 0.12 : 0);
  v.spec = { ...base, power: (base.power || 7) * (1 + eng), top: (base.top || 50) * (1 + eng * 0.35), grip: (base.grip || 1) * (1 + STAGES.susp[v.up.susp][1] * 1.3) };
  v.brakeK = STAGES.brakes[v.up.brakes][1];
  v.model.position.y = -STAGES.susp[v.up.susp][1];
  const col = NEON[v.up.neon][1];
  if (col && !v.neon) {
    v.neon = new THREE.Mesh(new THREE.PlaneGeometry(v.size[0] * 1.5, v.length * 1.2), new THREE.MeshBasicMaterial({ map: neonTex(), transparent: true, depthWrite: false, blending: THREE.AdditiveBlending }));
    v.neon.rotation.x = -Math.PI / 2; v.neon.position.y = 0.05; v.root.add(v.neon);
  }
  if (v.neon) { v.neon.visible = !!col; if (col) v.neon.material.color.setHex(col).multiplyScalar(1.6); }
}

export class Workshop {
  constructor(ctx) {
    this.ctx = ctx;   // { scene, city, state, toast, getCar, save, saved }
    this.my = ctx.saved || null;   // { id, paint, up, health }
    for (const s of SHOPS) this.build(s);
  }
  build(s) {
    const { scene, city } = this.ctx;
    const g = new THREE.Group(); g.position.set(s.x, 0, s.z); g.rotation.y = s.yaw;
    const conc = new THREE.MeshStandardMaterial({ color: 0x9a9690, roughness: 0.85 });
    const wallM = new THREE.MeshStandardMaterial({ color: 0xd8d4cc, roughness: 0.9 });
    const dark = new THREE.MeshStandardMaterial({ color: 0x24272b, roughness: 0.6, metalness: 0.4 });
    const red = new THREE.MeshStandardMaterial({ color: 0xb01c1c, roughness: 0.45, metalness: 0.3 });
    const lamp = new THREE.MeshStandardMaterial({ color: 0xffffff, emissive: 0xfff4e0, emissiveIntensity: 2.2 });
    const box = (w, h, d, x, y, z, m) => { const b = new THREE.Mesh(new THREE.BoxGeometry(w, h, d), m); b.position.set(x, y, z); b.castShadow = b.receiveShadow = true; g.add(b); return b; };
    // bay: 12 m wide, 14 m deep, open at +z (towards the road)
    box(12, 0.06, 14, 0, 0.03, 0, conc);
    box(12, 5, 0.3, 0, 2.5, -7, wallM); box(0.3, 5, 14, -6, 2.5, 0, wallM); box(0.3, 5, 14, 6, 2.5, 0, wallM);
    box(12.6, 0.3, 14.6, 0, 5.1, 0, dark);
    for (const x of [-3, 0, 3]) box(0.25, 0.06, 6, x, 4.92, 0, lamp);           // ceiling light strips
    // two-post lift, tool cabinets, tyre stacks
    box(0.3, 3, 0.3, -2.4, 1.5, -3.5, red); box(0.3, 3, 0.3, 2.4, 1.5, -3.5, red); box(5.1, 0.25, 0.3, 0, 3.05, -3.5, red);
    for (let i = 0; i < 4; i++) { box(1, 1.1, 0.55, -5.3, 0.55, -5.5 + i * 1.1, red); box(1, 0.04, 0.55, -5.3, 1.12, -5.5 + i * 1.1, dark); }
    const tyre = new THREE.CylinderGeometry(0.34, 0.34, 0.24, 20), tm = new THREE.MeshStandardMaterial({ color: 0x151515, roughness: 0.9 });
    for (let i = 0; i < 5; i++) { const t = new THREE.Mesh(tyre, tm); t.position.set(5.2, 0.12 + i * 0.25, -5.6); t.castShadow = true; g.add(t); }
    for (let i = 0; i < 3; i++) { const t = new THREE.Mesh(tyre, tm); t.position.set(5.2, 0.12 + i * 0.25, -4.6); g.add(t); }
    const sign = new THREE.Mesh(new THREE.PlaneGeometry(9, 2.25), new THREE.MeshStandardMaterial({ map: signTex(s.name), emissive: 0xffffff, emissiveMap: signTex(s.name), emissiveIntensity: 0.5 }));
    sign.position.set(0, 6.4, 7.35); g.add(sign);
    scene.add(g);
    // colliders for the three walls (world space)
    g.updateMatrixWorld(true);
    const wpt = (x, z) => new THREE.Vector3(x, 0, z).applyMatrix4(g.matrixWorld);
    for (const [ax, az, bx, bz] of [[-6, -7, 6, -6.7], [-6.2, -7, -5.8, 7], [5.8, -7, 6.2, 7]]) {
      const a = wpt(ax, az), b = wpt(bx, bz);
      city.addCollider(Math.min(a.x, b.x), Math.max(a.x, b.x), Math.min(a.z, b.z), Math.max(a.z, b.z), 5);
    }
    s.center = wpt(0, 1);
  }
  near(x, z) { for (const s of SHOPS) if (s.center && Math.hypot(s.center.x - x, s.center.z - z) < 6) return s; return null; }

  open(shop) {
    const v = this.ctx.getCar(); if (!v) return;
    if (!v.up) applyUpgrades(v);
    const st = this.ctx.state, up = v.up;
    const dmg = Math.round((1000 - v.health) * 1.6 + (v.crumple || 0) * 800);
    const item = (label, sub, price, fn, cur) => ({ label, sub, right: cur ? '✓' : fmtMoney(price), disabled: !cur && st.money < price, onClick: (close) => { if (cur) return; st.money -= price; fn(); this.adopt(v); close(); this.open(shop); } });
    const items = [
      { label: `${v.spec.name || v.id}${v.paintName ? ' · ' + v.paintName : ''}`, sub: `Body ${Math.round(v.health / 10)}% · engine ${STAGES.engine[up.engine][0]}${up.turbo ? ' + turbo' : ''} · brakes ${STAGES.brakes[up.brakes][0]} · suspension ${STAGES.susp[up.susp][0]}`, head: true },
      item('Repair', dmg ? 'body, glass and mechanicals' : 'no damage', dmg, () => { v.health = 1000; v.crumple = 0; v.dead = false; this.ctx.toast('Repaired'); }, dmg === 0),
      { label: 'Respray', sub: 'factory colours, metallic, pearl, matte or chrome', right: '›', onClick: () => this.paintMenu(shop, v) },
      { label: 'Engine', head: true },
      ...STAGES.engine.map(([n, k, p], i) => item(`Engine: ${n}`, `+${Math.round(k * 100)}% power`, p, () => { up.engine = i; }, up.engine === i)),
      item('Turbo', '+12% power, faster top speed', 9000, () => { up.turbo = true; }, up.turbo),
      { label: 'Brakes', head: true },
      ...STAGES.brakes.map(([n, k, p], i) => item(`Brakes: ${n}`, `${Math.round((k - 1) * 100)}% stronger`, p, () => { up.brakes = i; }, up.brakes === i)),
      { label: 'Suspension', head: true },
      ...STAGES.susp.map(([n, k, p], i) => item(`Suspension: ${n}`, `${Math.round(k * 100)} mm lower, more grip`, p, () => { up.susp = i; }, up.susp === i)),
      { label: 'Neon underglow', head: true },
      ...NEON.map(([n], i) => item(`Neon: ${n}`, '', i ? 1500 : 0, () => { up.neon = i; }, up.neon === i)),
    ];
    ui.openMenu(shop.name, `Money ${fmtMoney(st.money)}`, items);
  }
  paintMenu(shop, v) {
    const st = this.ctx.state;
    const cols = Object.values(PAINTS);
    const items = [];
    for (const [fname, fin, price] of FINISH) {
      items.push({ label: fname, head: true });
      const list = fin === 'c' ? [['Chrome', 0xdfe3e8]] : cols.map(c => [c[0], c[1]]);
      for (const [n, hex] of list) items.push({ label: `${n}`, sub: fname, right: fmtMoney(price), disabled: st.money < price || !v.paintInfo,
        onClick: (close) => { st.money -= price; v.setPaint([n + (fin === 's' ? '' : ' ' + fname), hex, fin]); this.adopt(v); close(); this.paintMenu(shop, v); this.ctx.toast(`Painted ${n} ${fname.toLowerCase()}`); } });
    }
    if (!v.paintInfo) items.unshift({ label: 'This vehicle has a factory livery', sub: 'it cannot be resprayed', disabled: true });
    ui.openMenu(`${shop.name}: respray`, 'Tap a colour', items.concat([{ label: '‹ Back', onClick: (close) => { close(); this.open(shop); } }]));
  }
  /** the car you modify becomes your own car (saved) */
  adopt(v) {
    applyUpgrades(v, v.up);
    v.owned = true; v.keep = true;
    this.my = { id: v.id, paint: v.paintArr || null, up: v.up, health: v.health };
    this.ctx.save();
  }
  toJSON() { return this.my; }
}
