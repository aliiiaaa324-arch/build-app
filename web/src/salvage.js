// Scrapyard / salvage: abandoned and wrecked cars in a junkyard by the Industrial Docks. Each wreck has a state
// (abandoned, repairable, badly damaged, burnt, stripped) and real parts with condition, weight and value. You can
// inspect a car, take parts that are actually there (time-based, heavy parts need a transport vehicle nearby),
// store them in your inventory, install them on a compatible car (wheels, engine, battery, panels), repair a car
// back to drivable, and sell parts or scrap. Removing parts changes the car: wheels disappear and the body drops,
// no engine / battery means it will not start, mass and steering response change. Everything is saved.
import * as THREE from 'three';
import { PITCH } from './city.js';
import { Vehicle, loadVehicle, CATALOG } from './vehicles.js';
import { Rng, fmtMoney, clamp } from './util.js';
import { ui } from './ui.js';

export const PARTS = {
  engine: { name: 'Engine', kg: 180, value: 2200, secs: 6, big: true },
  gearbox: { name: 'Gearbox', kg: 70, value: 900, secs: 4.5, big: true },
  battery: { name: 'Battery', kg: 18, value: 140, secs: 1.5 },
  radiator: { name: 'Radiator', kg: 12, value: 220, secs: 2 },
  wheel_FL: { name: 'Wheel (front left)', kg: 22, value: 160, secs: 2, wheel: true }, wheel_FR: { name: 'Wheel (front right)', kg: 22, value: 160, secs: 2, wheel: true },
  wheel_RL: { name: 'Wheel (rear left)', kg: 22, value: 160, secs: 2, wheel: true }, wheel_RR: { name: 'Wheel (rear right)', kg: 22, value: 160, secs: 2, wheel: true },
  door_L: { name: 'Door (left)', kg: 30, value: 260, secs: 3 }, door_R: { name: 'Door (right)', kg: 30, value: 260, secs: 3 },
  hood: { name: 'Hood', kg: 18, value: 200, secs: 2.5 }, trunk: { name: 'Trunk lid', kg: 14, value: 160, secs: 2.5 },
  seats: { name: 'Seats', kg: 40, value: 240, secs: 3.5 }, glass: { name: 'Windscreen', kg: 14, value: 180, secs: 3 },
  lights: { name: 'Headlights', kg: 5, value: 110, secs: 1.5 },
};
const CARRY = 260;   // kg you can keep in your storage
const COND = ['new', 'used', 'worn', 'damaged'];
const COND_K = [1, 0.7, 0.45, 0.2];

// the yard: open ground west of the grid next to the docks
const YARD = { x0: -52, x1: -14, z0: 8 * PITCH + 10, z1: 9 * PITCH + 60 };
const WRECKS = [
  ['kaprees', 'repairable'], ['sedan_90s', 'abandoned'], ['landcruiser_white', 'badly damaged'], ['hatchback', 'burnt'],
  ['pickup', 'repairable'], ['taxi_white', 'stripped'], ['lux_sedan_navy', 'badly damaged'], ['van', 'abandoned'],
];

export class Salvage {
  constructor(ctx) {
    this.ctx = ctx;   // { scene, world, traffic, state, toast, player, getCar, save, saved }
    const sv = ctx.saved || {};
    this.inv = sv.inv || [];             // [{ part, cond }]
    this.saved = sv.wrecks || {};
    this.wrecks = [];
  }
  get kg() { return this.inv.reduce((s, it) => s + PARTS[it.part].kg, 0); }

  async init() {
    const { scene, world, traffic } = this.ctx;
    const R = new Rng(41);
    // yard ground, fence posts and sign
    const ground = new THREE.Mesh(new THREE.PlaneGeometry(YARD.x1 - YARD.x0, YARD.z1 - YARD.z0), new THREE.MeshStandardMaterial({ color: 0x6b5d4a, roughness: 1 }));
    ground.rotation.x = -Math.PI / 2; ground.position.set((YARD.x0 + YARD.x1) / 2, 0.02, (YARD.z0 + YARD.z1) / 2); ground.receiveShadow = true; scene.add(ground);
    const postG = new THREE.BoxGeometry(0.15, 2.4, 0.15), postM = new THREE.MeshStandardMaterial({ color: 0x777777, metalness: 0.6, roughness: 0.5 });
    const posts = new THREE.InstancedMesh(postG, postM, 64); let pi = 0; const M = new THREE.Matrix4();
    for (let z = YARD.z0; z <= YARD.z1 && pi < 64; z += 6) { M.makeTranslation(YARD.x0, 1.2, z); posts.setMatrixAt(pi++, M); }
    for (let x = YARD.x0; x <= YARD.x1 - 8 && pi < 64; x += 6) { M.makeTranslation(x, 1.2, YARD.z0); posts.setMatrixAt(pi++, M); if (pi < 64) { M.makeTranslation(x, 1.2, YARD.z1); posts.setMatrixAt(pi++, M); } }
    posts.count = pi; scene.add(posts);
    const c = document.createElement('canvas'); c.width = 512; c.height = 128; const x = c.getContext('2d');
    x.fillStyle = '#2b2b2b'; x.fillRect(0, 0, 512, 128); x.fillStyle = '#f2b233'; x.font = 'bold 64px Arial'; x.textAlign = 'center'; x.fillText('SCRAPYARD', 256, 70); x.font = '28px Arial'; x.fillStyle = '#ddd'; x.fillText('Parts · Repairs · Scrap', 256, 108);
    const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace;
    const sign = new THREE.Mesh(new THREE.PlaneGeometry(8, 2), new THREE.MeshStandardMaterial({ map: t, roughness: 0.8 }));
    sign.position.set(YARD.x1 - 1, 3.6, YARD.z0 + 4); sign.rotation.y = Math.PI / 2; scene.add(sign);
    this.signPos = { x: YARD.x1 - 1, z: YARD.z0 + 4 };
    // wrecks
    const models = await Promise.all(WRECKS.map(([id]) => loadVehicle(id)));
    WRECKS.forEach(([id, st0], i) => {
      const key = 'w' + i;
      if (this.saved[key] === 'crushed') { R.range(0, 1); return; }
      const st = this.saved[key + '_s'] || st0;
      const v = new Vehicle(id, models[i], world);
      const row = i % 4, col = Math.floor(i / 4);
      v.place(YARD.x0 + 9 + col * 16, YARD.z0 + 16 + row * 22, R.range(-0.5, 0.5) + (col ? Math.PI : 0));
      v.keep = true; v.wreck = key;
      // parts and their condition depend on the wreck state; saved state wins
      let parts = this.saved[key];
      if (!parts) {
        parts = {};
        for (const p in PARTS) {
          let present = true, cond = R.int(1, 3);
          if (st === 'burnt') { cond = 3; present = !['seats', 'glass', 'lights', 'battery'].includes(p) && R.chance(0.6); }
          if (st === 'stripped') present = !['engine', 'battery', 'wheel_FL', 'wheel_RR', 'seats', 'radiator'].includes(p) && R.chance(0.7);
          if (st === 'badly damaged' && ['hood', 'radiator', 'lights', 'glass', 'door_L'].includes(p)) cond = 3;
          if (st === 'repairable') { cond = R.int(1, 2); if (p === 'battery') present = false; }
          if (present) parts[p] = cond;
        }
        this.saved[key] = parts;
      }
      v.wreckState = st; v.parts = parts;
      this.dress(v, st, R);
      this.applyParts(v);
      scene.add(v.root); traffic.cars.push(v);
      this.wrecks.push(v);
    });
  }

  /** rust, dust, dents and soot: clone materials per wreck and age them */
  dress(v, st, R) {
    const rust = new THREE.Color(0x6e3b1f), soot = new THREE.Color(0x121212);
    v.model.traverse(o => {
      if (!o.isMesh) return;
      const mats = Array.isArray(o.material) ? o.material : [o.material];
      const out = mats.map(m => {
        const n = m.clone();
        if (n.color) n.color.lerp(st === 'burnt' ? soot : rust, st === 'burnt' ? 0.85 : R.range(0.25, 0.5));
        n.roughness = Math.max(n.roughness ?? 0.5, st === 'burnt' ? 0.95 : 0.75);
        if ('clearcoat' in n) n.clearcoat = 0;
        if (n.metalness !== undefined) n.metalness *= 0.5;
        if (n.transparent && st !== 'abandoned') n.opacity = Math.min(n.opacity, 0.25);   // broken / missing glass
        return n;
      });
      o.material = Array.isArray(o.material) ? out : out[0];
    });
    v.crumple = st === 'repaired' ? 0.1 : st === 'abandoned' || st === 'repairable' ? 0.25 : 0.85;
    v.health = st === 'repaired' ? 1000 : st === 'repairable' ? 420 : st === 'abandoned' ? 300 : st === 'burnt' ? 0 : 150;
    if (st === 'burnt') v.dead = true;
    v.fuel = st === 'repaired' ? 40 : st === 'repairable' ? 8 : 0;
  }

  /** what is fitted decides how the car behaves */
  applyParts(v) {
    const P = v.parts;
    let missing = 0;
    for (const w of v.wheels) { const has = P[w.name] !== undefined; w.visible = has; if (!has) missing++; }
    v.missingWheels = missing;
    v.noEngine = P.engine === undefined || P.gearbox === undefined || P.battery === undefined;
    if (!v.baseMass) v.baseMass = v.mass;
    let removed = 0; for (const p in PARTS) if (P[p] === undefined) removed += PARTS[p].kg;
    v.mass = Math.max(400, v.baseMass - removed);
    v.agility = clamp(1.6 - v.mass / 3000, 0.45, 1.3);
    // body sits on the ground where wheels are gone
    v.model.position.y = -0.18 * Math.min(missing, 2);
    // condition of the engine sets max health / performance
    if (P.engine !== undefined) v.spec = { ...CATALOG[v.id], power: (CATALOG[v.id]?.power || 7) * COND_K[P.engine] * 1.1 + 1 };
  }

  nearest(x, z) {
    let best = null, bd = 4.2;
    for (const v of this.wrecks) { const d = Math.hypot(v.pos.x - x, v.pos.z - z) - v.length / 2; if (d < bd) { bd = d; best = v; } }
    return best;
  }
  near(x, z) {
    if (Math.hypot(this.signPos.x - x, this.signPos.z - z) < 6) return { kind: 'counter' };
    const v = this.nearest(x, z); return v ? { kind: 'wreck', v } : null;
  }

  status(v) {
    const P = v.parts, have = (p) => P[p] !== undefined;
    const wheels = ['wheel_FL', 'wheel_FR', 'wheel_RL', 'wheel_RR'].filter(have).length;
    const body = Math.round(clamp(v.health / 1000, 0, 1) * 100);
    return `Body ${body}% · Engine ${have('engine') ? COND[P.engine] : 'missing'} · Battery ${have('battery') ? COND[P.battery] : 'missing'} · Wheels ${wheels}/4`;
  }

  inspect(v) {
    const P = v.parts, { state } = this.ctx;
    const transport = this.transportNearby();
    const items = [{ label: `${v.spec.name || v.id}: ${v.wreckState}`, sub: this.status(v), head: true }];
    for (const p in PARTS) {
      const d = PARTS[p];
      if (P[p] === undefined) continue;
      const blocked = d.big && !transport ? 'needs a pickup / van / SUV parked nearby' : (this.kg + d.kg > CARRY ? 'storage full' : '');
      items.push({ label: `Take ${d.name}`, sub: `${COND[P[p]]} · ${d.kg} kg · worth ${fmtMoney(Math.round(d.value * COND_K[P[p]]))}${blocked ? ' · ' + blocked : ''}`, right: d.secs + 's',
        disabled: !!blocked, onClick: (close) => { close(); this.take(v, p); } });
    }
    // install parts from storage
    for (const [k, it] of this.inv.entries()) {
      if (P[it.part] !== undefined || !this.compatible(v, it.part)) continue;
      items.push({ label: `Install ${PARTS[it.part].name}`, sub: `from storage · ${COND[it.cond]}`, right: PARTS[it.part].secs + 's', onClick: (close) => { close(); this.install(v, k); } });
    }
    const can = this.repairable(v);
    items.push({ label: 'Repair & make drivable', sub: can.ok ? `bodywork, fluids and fuel` : can.why, right: fmtMoney(can.cost), disabled: !can.ok || state.money < can.cost,
      onClick: (close) => { close(); this.repair(v, can.cost); } });
    const scrap = this.scrapValue(v);
    items.push({ label: 'Crush for scrap', sub: 'the car is gone for good', right: fmtMoney(scrap), onClick: (close) => { close(); this.crush(v, scrap); } });
    ui.openMenu('Inspect vehicle', `Storage ${this.kg}/${CARRY} kg`, items);
  }
  transportNearby() {
    const { traffic } = this.ctx, p = this.ctx.player.root.position;
    return traffic.cars.some(c => !c.wreck && !c.ai && ['suv', 'van', 'truck', 'offroad'].includes(c.spec.cls) && Math.hypot(c.pos.x - p.x, c.pos.z - p.z) < 30);
  }
  compatible(v, part) { return !(v.isBike && (part.startsWith('door') || part === 'hood' || part === 'trunk' || part === 'glass')); }
  repairable(v) {
    const P = v.parts, need = ['engine', 'gearbox', 'battery', 'wheel_FL', 'wheel_FR', 'wheel_RL', 'wheel_RR'].filter(p => P[p] === undefined);
    if (v.wreckState === 'burnt') return { ok: false, why: 'burnt out: parts only', cost: 0 };
    if (need.length) return { ok: false, why: 'missing: ' + need.map(p => PARTS[p].name).join(', '), cost: 0 };
    const cost = Math.round(600 + (1000 - v.health) * 2.2);
    return { ok: true, cost };
  }
  scrapValue(v) { let kg = 650; for (const p in v.parts) kg += PARTS[p].kg; return Math.round(kg * 0.35); }

  take(v, p) {
    const d = PARTS[p], { player } = this.ctx;
    player.state = 'crouch'; this.busy = true;
    ui.progress(`Removing ${d.name.toLowerCase()}…`, d.secs, () => {
      this.busy = false;
      if (v.parts[p] === undefined) return;            // no duplicates
      this.inv.push({ part: p, cond: v.parts[p] });
      delete v.parts[p];
      this.applyParts(v);
      this.ctx.toast(`${d.name} added to storage (${this.kg}/${CARRY} kg)`);
      this.ctx.save();
    });
  }
  install(v, k) {
    const it = this.inv[k]; if (!it) return;
    const d = PARTS[it.part];
    this.ctx.player.state = 'crouch'; this.busy = true;
    ui.progress(`Installing ${d.name.toLowerCase()}…`, d.secs, () => {
      this.busy = false;
      const idx = this.inv.indexOf(it); if (idx < 0 || v.parts[it.part] !== undefined) return;
      this.inv.splice(idx, 1);
      v.parts[it.part] = it.cond;
      if (!this.saved[v.wreck]) this.saved[v.wreck] = v.parts;
      this.applyParts(v);
      this.ctx.toast(`${d.name} installed`);
      this.ctx.save();
    });
  }
  repair(v, cost) {
    this.ctx.state.money -= cost;
    this.busy = true;
    ui.progress('Repairing…', 5, () => {
      this.busy = false;
      v.health = 1000; v.crumple = 0.1; v.dead = false; v.fuel = 40; v.wreckState = 'repaired'; this.saved[v.wreck + '_s'] = 'repaired';
      this.applyParts(v);
      this.ctx.toast('Repaired! The car is drivable: press CAR');
      this.ctx.save();
    });
  }
  crush(v, value) {
    const { scene, traffic, state } = this.ctx;
    state.money += value;
    scene.remove(v.root);
    const k = traffic.cars.indexOf(v); if (k >= 0) traffic.cars.splice(k, 1);
    this.wrecks.splice(this.wrecks.indexOf(v), 1);
    this.saved[v.wreck] = 'crushed';
    this.ctx.toast(`Crushed for ${fmtMoney(value)}`);
    this.ctx.save();
  }
  counter() {
    const items = [{ label: 'Sell parts', sub: `Storage ${this.kg}/${CARRY} kg`, head: true }];
    for (const it of this.inv) {
      const d = PARTS[it.part], price = Math.round(d.value * COND_K[it.cond] * 0.8);
      items.push({ label: d.name, sub: `${COND[it.cond]} · ${d.kg} kg`, right: fmtMoney(price), onClick: (close) => {
        const i = this.inv.indexOf(it); if (i < 0) return; this.inv.splice(i, 1); this.ctx.state.money += price; this.ctx.save(); close(); this.counter();
      } });
    }
    if (this.inv.length === 0) items.push({ label: 'Nothing in storage', sub: 'take parts from the wrecks in the yard', disabled: true });
    // repair your own car's wheels / engine with stored parts
    const car = this.ctx.lastCar?.();
    if (car && !car.wreck && car.parts) items.push({ label: 'Your vehicle', sub: this.status(car), head: true });
    ui.openMenu('Scrapyard counter', 'Buy-back at 80% of part value', items);
  }

  /** apply saved state: crushed wrecks are removed after init */
  restore() {
    for (const v of [...this.wrecks]) if (this.saved[v.wreck] === 'crushed') { this.ctx.scene.remove(v.root); const k = this.ctx.traffic.cars.indexOf(v); if (k >= 0) this.ctx.traffic.cars.splice(k, 1); this.wrecks.splice(this.wrecks.indexOf(v), 1); }
  }
  toJSON() { return { inv: this.inv, wrecks: this.saved }; }
}
