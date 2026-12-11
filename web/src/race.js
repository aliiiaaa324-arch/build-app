// Street racing: start markers around the map, entry menu, rolling grid with AI racers, 3-2-1 countdown,
// checkpoints (sprint, circuit laps, off-road on the beach, drag strip on the runway), live positions, slipstream
// (drafting boost), catch-up for AI, respawn of stuck AI, results with prize money and best times.
import * as THREE from 'three';
import { PITCH, BEACH_X0, AIRPORT } from './city.js';
import { Vehicle, loadVehicle, CATALOG } from './vehicles.js';
import { clamp, angDiff, Rng, fmtMoney } from './util.js';
import { ui } from './ui.js';
import { Human } from './human.js';

const g = (k, m) => [k * PITCH, m * PITCH];
export const RACES = [
  { id: 'downtown', name: 'Downtown Sprint', type: 'Sprint', laps: 1, fee: 500, prize: 6000, pts: [g(4, 4), g(6, 4), g(6, 2), g(8, 2), g(8, 5), g(9, 5), g(9, 1)] },
  { id: 'midtown', name: 'Midtown Circuit', type: 'Circuit', laps: 3, fee: 1000, prize: 12000, pts: [g(3, 3), g(6, 3), g(6, 6), g(3, 6)] },
  { id: 'harbor', name: 'Harbor Run', type: 'Sprint', laps: 1, fee: 750, prize: 8000, pts: [g(1, 1), g(1, 5), g(2, 5), g(2, 9), g(5, 9), g(5, 10), g(10, 10)] },
  { id: 'dunes', name: 'Dune Rush (off-road)', type: 'Off-road', laps: 1, fee: 600, prize: 7000, offroad: true,
    pts: [[BEACH_X0 + 40, 60], [BEACH_X0 + 25, 200], [BEACH_X0 + 55, 330], [BEACH_X0 + 30, 470], [BEACH_X0 + 58, 610], [BEACH_X0 + 35, 720]] },
  { id: 'runway', name: 'Runway Drag', type: 'Drag', laps: 1, fee: 300, prize: 3500, pts: [[AIRPORT.x0 + 30, AIRPORT.z0 + 190], [AIRPORT.x0 + 270, AIRPORT.z0 + 190], [AIRPORT.x0 + 490, AIRPORT.z0 + 190]] },
];
const OPP = {
  sports: ['sports_red', 'sports_blue', 'sports_yellow', 'sports_orange', 'supercar', 'gt_coupe', 'muscle', 'sports_white'],
  offroad: ['offroad_baja', 'offroad_rally', 'offroad_lifted', 'landcruiser_gold', 'lux_suv', 'atv'],
  bike: ['sportbike', 'dirtbike', 'cruiser', 'sportbike'],
  street: ['kaprees_90', 'kaprees', 'lux_sedan', 'fastback', 'rally_sedan', 'drift_sedan', 'lux_sedan_brown', 'muscle'],
};
const NAMES = ['Rami', 'Khalid', 'Sofia', 'Diego', 'Noor', 'Jay', 'Faisal', 'Lena'];
const CP_R = 13;   // checkpoint radius (m)

function markerTex() {
  const c = document.createElement('canvas'); c.width = c.height = 128; const x = c.getContext('2d');
  for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) { x.fillStyle = (i + j) % 2 ? '#111' : '#fff'; x.fillRect(24 + i * 20, 24 + j * 20, 20, 20); }
  x.strokeStyle = '#ffcc00'; x.lineWidth = 6; x.strokeRect(21, 21, 86, 86);
  const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; return t;
}

export class Races {
  constructor(ctx) {
    this.ctx = ctx;   // { scene, world, traffic, state, toast, getCar, setCar, save }
    this.active = null;
    this.best = ctx.saved?.best || {};
    this.wins = ctx.saved?.wins || 0;
    this.rng = new Rng(7);
    const scene = ctx.scene;
    // street meetups: rivals wait on the grid; the empty grid slot is where you pull in to join (ground ring + small flag)
    this.markers = [];
    this.meet = null;   // { r, cars: [{v,name,skill}], starter }
    const ringGeo = new THREE.RingGeometry(2.6, 3.0, 40);
    const ringMat = new THREE.MeshBasicMaterial({ color: 0xffb000, transparent: true, opacity: 0.8, side: THREE.DoubleSide, depthWrite: false, blending: THREE.AdditiveBlending });
    const flagMat = new THREE.SpriteMaterial({ map: markerTex(), depthWrite: false });
    const lc = document.createElement('canvas'); lc.width = 448; lc.height = 48; const lx2 = lc.getContext('2d');
    for (let i = 0; i < 28; i++) for (let j = 0; j < 3; j++) { lx2.fillStyle = (i + j) % 2 ? '#111' : '#eee'; lx2.fillRect(i * 16, j * 16, 16, 16); }
    const lt = new THREE.CanvasTexture(lc); lt.colorSpace = THREE.SRGBColorSpace;
    const lineMat = new THREE.MeshStandardMaterial({ map: lt, roughness: 0.8, polygonOffset: true, polygonOffsetFactor: -2 });
    for (const r of RACES) {
      const sl = this.slots(r)[5];
      const grp = new THREE.Group(); grp.position.set(sl.x, 0.06, sl.z);
      const ring = new THREE.Mesh(ringGeo, ringMat); ring.rotation.x = -Math.PI / 2; grp.add(ring);
      const flag = new THREE.Sprite(flagMat); flag.scale.set(1.4, 1.4, 1); flag.position.y = 2.6; grp.add(flag);
      grp.userData = { race: r, flag }; scene.add(grp); this.markers.push(grp);
      const s0 = this.startPose(r);
      const line = new THREE.Mesh(new THREE.PlaneGeometry(14, 1.6), lineMat);
      line.rotation.set(-Math.PI / 2, 0, 0); line.rotateZ(s0.yaw);   // across the road
      line.position.set(s0.x + s0.fx * 4.5, 0.035, s0.z + s0.fz * 4.5); line.renderOrder = 1; scene.add(line);
    }
    // checkpoint visuals (reused): next = yellow cylinder + ground ring with arrow; following = faint
    const cpMat = new THREE.MeshBasicMaterial({ color: 0xffd000, transparent: true, opacity: 0.22, depthWrite: false, side: THREE.DoubleSide, blending: THREE.AdditiveBlending });
    const cpMat2 = cpMat.clone(); cpMat2.opacity = 0.08;
    const finMat = new THREE.MeshBasicMaterial({ map: markerTex(), transparent: true, opacity: 0.6, side: THREE.DoubleSide, depthWrite: false });
    const cyl = new THREE.CylinderGeometry(CP_R * 0.7, CP_R * 0.7, 9, 32, 1, true);
    this.cp1 = new THREE.Mesh(cyl, cpMat); this.cp2 = new THREE.Mesh(cyl, cpMat2); this.fin = new THREE.Mesh(new THREE.PlaneGeometry(16, 4), finMat);
    const arrowShape = new THREE.Shape([new THREE.Vector2(0, 3), new THREE.Vector2(2.2, 0), new THREE.Vector2(0.8, 0), new THREE.Vector2(0.8, -2.5), new THREE.Vector2(-0.8, -2.5), new THREE.Vector2(-0.8, 0), new THREE.Vector2(-2.2, 0)]);
    this.arrow = new THREE.Mesh(new THREE.ShapeGeometry(arrowShape), new THREE.MeshBasicMaterial({ color: 0xffd000, transparent: true, opacity: 0.85, side: THREE.DoubleSide, depthWrite: false }));
    for (const o of [this.cp1, this.cp2, this.fin, this.arrow]) { o.visible = false; scene.add(o); }
    // the chevron above the player's car pointing to the next checkpoint
    this.chev = this.arrow.clone(); this.chev.material = this.arrow.material.clone(); this.chev.scale.setScalar(0.28); this.chev.visible = false; scene.add(this.chev);
  }

  startPose(r) {
    const [ax, az] = r.pts[0], [bx, bz] = r.pts[1];
    const d = Math.hypot(bx - ax, bz - az), fx = (bx - ax) / d, fz = (bz - az) / d;
    const o = Math.min(40, d * 0.3);   // grid sits mid-block, clear of the junction
    return { x: ax + fx * o, z: az + fz * o, fx, fz, yaw: Math.atan2(fx, fz) };
  }
  /** grid: 3 rows x 2 behind the start line; slot 5 (back right) is the player's */
  slots(r) {
    const s = this.startPose(r), lx = -s.fz, lz = s.fx, out = [];
    for (let i = 0; i < 6; i++) { const row = Math.floor(i / 2), side = i % 2 ? 1 : -1; out.push({ x: s.x - s.fx * row * 8 + lx * side * 3.2, z: s.z - s.fz * row * 8 + lz * side * 3.2 }); }
    return out;
  }
  rivalPool(r, car) {
    if (car?.isBike) return OPP.bike;
    if (r.offroad) return OPP.offroad;
    return r.type === 'Drag' || r.id === 'midtown' ? OPP.sports : OPP.street;
  }
  /** spawn the waiting rivals (and a starter) when the player comes near a meetup; remove them when they leave */
  async updateMeet(px, pz) {
    if (this.meetBusy) return;
    let near = null, bd = 170;
    for (const m of this.markers) { const d = Math.hypot(m.position.x - px, m.position.z - pz); if (d < bd) { bd = d; near = m.userData.race; } }
    if (this.meet && (this.meet.r !== near) && !this.active) {
      const far = !near || Math.hypot(this.markers[RACES.indexOf(this.meet.r)].position.x - px, this.markers[RACES.indexOf(this.meet.r)].position.z - pz) > 230;
      if (far || near) this.clearMeet();
    }
    if (!near || this.meet || this.active) return;
    this.meetBusy = true;
    const { scene, world, traffic } = this.ctx, r = near, s = this.startPose(r), slots = this.slots(r);
    const pool = this.rivalPool(r, null);
    const ids = Array.from({ length: 5 }, (_, i) => pool[(i * 3 + RACES.indexOf(r)) % pool.length]);
    const models = await Promise.all(ids.map(loadVehicle));
    const cars = ids.map((id, i) => {
      const v = new Vehicle(id, models[i], world);
      v.place(slots[i].x, slots[i].z, s.yaw); v.driver = 'racer'; v.keep = true; v.lightsOn = true; scene.add(v.root); traffic.cars.push(v);
      return { v, name: NAMES[(i + RACES.indexOf(r) * 2) % NAMES.length], skill: 0.9 + this.rng.range(0, 0.14) };
    });
    // the starter stands at the side of the start line
    let starter = null;
    try {
      starter = await Human.create({ model: 'crowd_f1', female: true, skin: 0xd9a582, hair: 0x1a1a1a, top: 0xffffff, bottom: 0x111111, shoes: 0x111111, sleeves: 'none' });
      const lx = -s.fz, lz = s.fx;
      starter.root.position.set(s.x + s.fx * 3 + lx * 7.5, 0.15, s.z + s.fz * 3 + lz * 7.5);
      starter.root.rotation.y = Math.atan2(-lx, -lz);
      starter.state = 'idle'; scene.add(starter.root);
    } catch (e) { starter = null; }
    // a few spectators on the pavement
    const spect = [];
    const looks = [
      { model: 'crowd_m1', skin: 0xc68f6a, hair: 0x2b1b10, top: 0x111111, bottom: 0x2b2f38, shoes: 0xffffff, sleeves: 'short' },
      { model: 'crowd_m2', skin: 0x7a4a32, hair: 0x111111, top: 0xb03030, bottom: 0x1d2a44, shoes: 0x222222, sleeves: 'long' },
      { model: 'crowd_f2', female: true, skin: 0x8d5a3b, hair: 0x1a1a1a, top: 0xf1c40f, bottom: 0x222222, shoes: 0x111111, sleeves: 'short' },
      { model: 'crowd_m3', skin: 0xe2b28c, hair: 0x0e0e0e, top: 0x2f5d8a, bottom: 0xc8b48a, shoes: 0x333333, sleeves: 'short' },
    ];
    try {
      const hs = await Promise.all(looks.map(l => Human.create(l)));
      const lx = -s.fz, lz = s.fx;
      hs.forEach((h, i) => {
        const along = 8 + i * 3.5, side = i % 2 ? -1 : 1;   // past the start line, clear of the default spawn point
        h.root.position.set(s.x + s.fx * along + lx * side * 10.2, 0.15, s.z + s.fz * along + lz * side * 10.2);
        h.root.rotation.y = Math.atan2(-lx * side, -lz * side) + (Math.random() - 0.5) * 0.6;
        h.state = i === 2 ? 'phone' : 'idle'; scene.add(h.root); spect.push(h);
      });
    } catch (e) { /* crowd models missing */ }
    this.meet = { r, cars, starter, spect };
    this.meetBusy = false;
  }
  clearMeet() {
    const { scene, traffic } = this.ctx, M = this.meet; if (!M) return;
    for (const c of M.cars) { scene.remove(c.v.root); const k = traffic.cars.indexOf(c.v); if (k >= 0) traffic.cars.splice(k, 1); }
    if (M.starter) scene.remove(M.starter.root);
    for (const h of M.spect || []) scene.remove(h.root);
    this.meet = null;
  }

  checkpoints(r) {
    // expand grid corners into a checkpoint every intersection (~1 per block) so routes are easy to follow
    const out = [];
    const pts = r.type === 'Circuit' ? [...r.pts, r.pts[0]] : r.pts;
    for (let i = 1; i < pts.length; i++) {
      const [ax, az] = pts[i - 1], [bx, bz] = pts[i];
      const d = Math.hypot(bx - ax, bz - az), n = r.offroad || r.type === 'Drag' ? 1 : Math.max(1, Math.round(d / PITCH));
      for (let k = 1; k <= n; k++) out.push({ x: ax + (bx - ax) * k / n, z: az + (bz - az) * k / n });
    }
    const all = [];
    for (let l = 0; l < r.laps; l++) all.push(...out);
    return all;
  }

  /** world prompt when the player is near a start marker */
  nearMarker(x, z, inCar) {
    if (this.active) return null;
    for (const m of this.markers) if (Math.hypot(m.position.x - x, m.position.z - z) < 4.5) return m.userData.race;
    return null;
  }
  openMenu(r) {
    const { state } = this.ctx, car = this.ctx.getCar();
    const best = this.best[r.id];
    ui.openMenu(r.name, `${r.type}${r.laps > 1 ? ' · ' + r.laps + ' laps' : ''} · ${this.checkpoints(r).length} checkpoints${best ? ' · best ' + fmtT(best) : ''}`, [
      { label: 'Join the race', sub: car ? `${car.spec.name} vs ${this.meet?.r === r ? this.meet.cars.map(c => c.name).join(', ') : '5 rivals'} · 1st wins ${fmtMoney(r.prize)}` : 'You need a vehicle', right: fmtMoney(r.fee),
        disabled: !car || state.money < r.fee || car.isBoat || this.meet?.r !== r, onClick: (close) => { close(); this.start(r); } },
      ...(this.meet?.r === r ? this.meet.cars.map(c => ({ label: c.name, sub: c.v.spec.name, head: true })) : []),
      { label: 'Prize money', sub: `1st ${fmtMoney(r.prize)} · 2nd ${fmtMoney(Math.round(r.prize * 0.45))} · 3rd ${fmtMoney(Math.round(r.prize * 0.2))}`, head: true },
      { label: 'Races won', sub: String(this.wins), head: true },
    ]);
  }

  async start(r) {
    const { scene, world, traffic, state } = this.ctx;
    const car = this.ctx.getCar(); if (!car) return;
    state.money -= r.fee;
    const s = this.startPose(r);
    const cps = this.checkpoints(r);
    // clear civilian traffic around the grid
    for (let i = traffic.cars.length - 1; i >= 0; i--) {
      const c = traffic.cars[i];
      if (c.ai && Math.hypot(c.pos.x - s.x, c.pos.z - s.z) < 70) { scene.remove(c.root); traffic.cars.splice(i, 1); }
    }
    // the drivers waiting at the meetup are the ones you race
    const M = this.meet; if (!M || M.r !== r) return;
    const slots = this.slots(r);
    const racers = M.cars.map((c, i) => { c.v.place(slots[i].x, slots[i].z, s.yaw); return { v: c.v, name: c.name, skill: c.skill, cp: 0, lane: this.rng.range(-3, 3), stuck: 0, rev: 0, done: 0, ai: true }; });
    const sl = slots[5];
    car.place(sl.x, sl.z, s.yaw); car.vel.set(0, 0, 0); car.speed = 0;
    racers.push({ v: car, name: 'You', cp: 0, done: 0, ai: false });
    this.starter = M.starter; this.spect = M.spect || []; M.cars = []; M.starter = null; this.meet = null;
    this.active = { r, cps, racers, t: -3.5, phase: 'countdown', lastBeat: 4, me: racers[racers.length - 1], finishOrder: [], away: 0 };
    document.getElementById('race').style.display = 'block';
    this.ctx.toast(`${r.name}: get ready`);
  }

  progress(rc) {
    const cps = this.active.cps, c = cps[Math.min(rc.cp, cps.length - 1)];
    if (rc.done) return 1e6 - rc.done;
    return rc.cp * 1000 - Math.hypot(rc.v.pos.x - c.x, rc.v.pos.z - c.z);
  }

  update(dt, playerCar) {
    const A = this.active;
    for (const m of this.markers) { m.visible = !A; m.userData.flag.position.y = 2.6 + Math.sin(performance.now() * 0.002) * 0.15; }
    const pp = playerCar ? playerCar.pos : this.ctx.player.root.position;
    this.updateMeet(pp.x, pp.z);
    const st = this.meet?.starter || this.starter;
    if (st) {
      // the starter raises her arms for the countdown and drops them on GO
      st.state = A && A.phase === 'countdown' ? 'handsUp' : (A ? 'idle' : 'talk');
      if (!A && Math.random() < dt * 0.3) st.talkT = 1.2;
      st.update(dt, this.ctx.camera);
    }
    // spectators cheer (hands up) during the countdown and launch
    for (const h of this.meet?.spect || this.spect || []) {
      if (A && A.t < 3) h.state = 'handsUp'; else if (h.state === 'handsUp') h.state = 'idle';
      h.update(dt, this.ctx.camera);
    }
    if (!A) return;
    A.t += dt;
    const { cps } = A;
    // countdown: everyone holds the brake
    if (A.phase === 'countdown') {
      const beat = Math.ceil(-A.t);
      if (beat !== A.lastBeat && beat >= 1 && beat <= 3) { ui.big(String(beat), 700); A.lastBeat = beat; }
      for (const rc of A.racers) { rc.v.vel.set(0, 0, 0); if (rc.ai) { rc.v.control(0, 0, true); rc.v.physics(dt); rc.v.sync(dt); } }
      if (A.t >= 0) { A.phase = 'racing'; ui.big('GO!', 800, '#7dff9a'); }
      this.visuals(A.me);
      return;
    }
    // slipstream: tucked in behind another racer at speed gives a growing boost
    for (const rc of A.racers) {
      const v = rc.v; let draft = false;
      if (Math.abs(v.speed) > 14) for (const o of A.racers) {
        if (o === rc) continue;
        const dx = o.v.pos.x - v.pos.x, dz = o.v.pos.z - v.pos.z, d = Math.hypot(dx, dz);
        if (d > 4 && d < 24) { const f = v.forward(); if ((dx * f.x + dz * f.z) / d > 0.96) { draft = true; break; } }
      }
      rc.slip = clamp((rc.slip || 0) + (draft ? dt * 0.5 : -dt * 0.8), 0, 1);
      v.boost = 1 + rc.slip * 0.12;
    }
    const ranked = [...A.racers].sort((a, b) => this.progress(b) - this.progress(a));
    const myPos = ranked.indexOf(A.me);
    for (const rc of A.racers) {
      if (rc.done) { if (rc.ai) { rc.v.control(0, 0, true); rc.v.physics(dt); rc.v.sync(dt); } continue; }
      const c = cps[rc.cp];
      if (Math.hypot(rc.v.pos.x - c.x, rc.v.pos.z - c.z) < CP_R) {
        rc.cp++;
        if (!rc.ai) this.ctx.sfx?.('cp');
        if (rc.cp >= cps.length) { rc.done = A.finishOrder.length + 1; rc.time = A.t; A.finishOrder.push(rc); if (!rc.ai) this.finish(rc); continue; }
      }
      if (rc.ai) this.driveAI(rc, dt, ranked.indexOf(rc), myPos);
    }
    // racer-vs-racer contact (the player's car is handled by the main collision code)
    for (let i = 0; i < A.racers.length; i++) for (let j = i + 1; j < A.racers.length; j++) {
      const a = A.racers[i].v, b = A.racers[j].v;
      if (!A.racers[i].ai && !A.racers[j].ai) continue;
      const dx = a.pos.x - b.pos.x, dz = a.pos.z - b.pos.z, d = Math.hypot(dx, dz), min = (a.width + b.width) / 2 + 0.6;
      if (d < min && d > 0.01) {
        const nx = dx / d, nz = dz / d, push = (min - d) / 2, wa = b.mass / (a.mass + b.mass), wb = 1 - wa;
        if (A.racers[i].ai) { a.pos.x += nx * push * 2 * wa; a.pos.z += nz * push * 2 * wa; }
        if (A.racers[j].ai) { b.pos.x -= nx * push * 2 * wb; b.pos.z -= nz * push * 2 * wb; }
        const rel = (a.vel.x - b.vel.x) * nx + (a.vel.z - b.vel.z) * nz;
        if (rel < 0) { a.vel.x -= rel * nx * wa; a.vel.z -= rel * nz * wa; b.vel.x += rel * nx * wb; b.vel.z += rel * nz * wb; if (-rel > 6) { a.damage(rel * rel); b.damage(rel * rel); } }
      }
    }
    // the player leaving the car abandons the race after a grace period
    if (!A.me.done) {
      if (playerCar !== A.me.v) { A.away += dt; if (A.away > 10) return this.abort('You left your vehicle'); if (Math.floor(A.away * 2) % 2 === 0) this.ctx.toast(`Get back in your car! ${Math.ceil(10 - A.away)}`, 0.6); }
      else A.away = 0;
      if (A.me.v.dead) return this.abort('Vehicle wrecked');
    }
    // HUD
    const lapLen = cps.length / A.r.laps;
    document.getElementById('rpos').innerHTML = `${myPos + 1}<small>/${A.racers.length}</small>`;
    document.getElementById('rlap').textContent = A.r.laps > 1 ? `LAP ${Math.min(A.r.laps, Math.floor(A.me.cp / lapLen) + 1)}/${A.r.laps}` : A.r.type.toUpperCase();
    document.getElementById('rcp').textContent = `CP ${Math.min(A.me.cp, cps.length)}/${cps.length}`;
    document.getElementById('rtime').textContent = fmtT(A.me.done ? A.me.time : A.t);
    document.getElementById('slip').textContent = A.me.slip > 0.15 ? 'SLIPSTREAM ' + '▮'.repeat(Math.ceil(A.me.slip * 5)) : '';
    this.visuals(A.me);
    // everyone done (or long after the player) -> clean up
    if (A.me.done && (A.finishOrder.length === A.racers.length || A.t - A.me.time > 25)) this.cleanup();
  }

  /** AI racer: follow checkpoints on a lane offset, brake for corners, catch-up, stuck recovery */
  driveAI(rc, dt, pos, myPos) {
    const A = this.active, v = rc.v, cps = A.cps;
    const c = cps[rc.cp], n = cps[Math.min(rc.cp + 1, cps.length - 1)], p = rc.cp > 0 ? cps[rc.cp - 1] : this.startPose(A.r);
    // segment direction and the turn at this checkpoint
    const sx = c.x - p.x, sz = c.z - p.z, sl = Math.hypot(sx, sz) || 1, ux = sx / sl, uz = sz / sl;
    const nx = n.x - c.x, nz = n.z - c.z, nl = Math.hypot(nx, nz) || 1;
    const turn = rc.cp + 1 < cps.length ? Math.acos(clamp((ux * nx + uz * nz) / nl, -1, 1)) : 0;
    const dist = Math.hypot(c.x - v.pos.x, c.z - v.pos.z);
    // aim: lane offset on straights, swing through the corner onto the next road
    let tx = c.x + (-uz) * rc.lane * clamp(dist / 60, 0, 1), tz = c.z + ux * rc.lane * clamp(dist / 60, 0, 1);
    if (dist < 18 && turn > 0.4) { tx = c.x + nx / nl * 10; tz = c.z + nz / nl * 10; }
    const want = Math.atan2(tx - v.pos.x, tz - v.pos.z);
    const err = angDiff(v.yaw, want);
    // corner speed from the available grip: v = sqrt(mu * g * R)
    const mu = v.surf === 'asphalt' ? 1 : v.surf === 'wet asphalt' ? 0.7 : 0.55;
    const cornerV = turn > 0.4 ? Math.sqrt(mu * 9.81 * (turn > 1.2 ? 11 : 20)) * rc.skill : 99;
    const brakeDist = Math.max(0, (v.speed * v.speed - cornerV * cornerV) / (2 * 7 * mu));
    // catch-up: rivals behind the player push a bit harder, those far ahead ease off
    const rubber = pos > myPos ? 1.06 : pos < myPos - 1 ? 0.95 : 1;
    v.boost = (v.boost || 1) * rubber;
    let throttle = dist - 6 < brakeDist ? -1 : 1;
    if (Math.abs(err) > 0.9 && v.speed > 12) throttle = -0.6;
    let steer = clamp(err * 2.4, -1, 1);
    // stuck: reverse out, then respawn at the last checkpoint if still stuck
    if (A.phase === 'racing' && Math.abs(v.speed) < 1.2) rc.stuck += dt; else rc.stuck = Math.max(0, rc.stuck - dt * 2);
    if (rc.stuck > 2 && rc.rev <= 0) rc.rev = 1.3;
    if (rc.rev > 0) { rc.rev -= dt; throttle = -1; steer = -steer; }
    if (rc.stuck > 7) { v.place(p.x, p.z, Math.atan2(ux, uz)); rc.stuck = 0; rc.rev = 0; }
    v.control(throttle, steer, false);
    v.physics(dt); v.sync(dt);
  }

  visuals(me) {
    const A = this.active, cps = A.cps;
    const i = Math.min(me.cp, cps.length - 1), c = cps[i], n = cps[i + 1];
    const last = i === cps.length - 1;
    this.cp1.visible = !me.done && !last; this.cp1.position.set(c.x, 4.5, c.z);
    this.fin.visible = !me.done && last; this.fin.position.set(c.x, 3, c.z);
    if (last) { const p = cps[i - 1] || this.startPose(A.r); this.fin.rotation.y = Math.atan2(c.x - p.x, c.z - p.z) + Math.PI / 2; }
    this.cp2.visible = !me.done && !!n; if (n) this.cp2.position.set(n.x, 4.5, n.z);
    this.arrow.visible = !me.done && !!n && !last;
    if (n) { this.arrow.position.set(c.x, 0.15, c.z); this.arrow.rotation.set(-Math.PI / 2, 0, Math.atan2(n.x - c.x, n.z - c.z) + Math.PI); }
    const v = me.v;
    this.chev.visible = !me.done;
    this.chev.position.set(v.pos.x, v.pos.y + v.height + 1.2, v.pos.z);
    this.chev.rotation.set(-Math.PI / 2, 0, Math.atan2(c.x - v.pos.x, c.z - v.pos.z) + Math.PI);
  }

  finish(rc) {
    const A = this.active, place = rc.done, r = A.r;
    const prize = place === 1 ? r.prize : place === 2 ? Math.round(r.prize * 0.45) : place === 3 ? Math.round(r.prize * 0.2) : 0;
    this.ctx.state.money += prize;
    const pb = !this.best[r.id] || rc.time < this.best[r.id];
    if (pb) this.best[r.id] = rc.time;
    if (place === 1) this.wins++;
    ui.big(place === 1 ? 'WINNER!' : ordinal(place), 1800, place === 1 ? '#ffd84a' : '#fff');
    this.ctx.save?.();
    setTimeout(() => {
      const ranked = [...A.racers].sort((a, b) => this.progress(b) - this.progress(a));
      ui.openMenu(`${r.name}: ${ordinal(place)}`, `${fmtT(rc.time)}${pb ? ' · NEW BEST' : ''} · prize ${fmtMoney(prize)}`,
        ranked.map((x, k) => ({ label: `${k + 1}. ${x.name}`, sub: x.v.spec.name, right: x.done ? fmtT(x.time) : 'racing…' }))
          .concat([{ label: 'Continue', onClick: (close) => { close(); this.cleanup(); } }]));
    }, 1600);
  }
  abort(msg) { this.ctx.toast('Race failed: ' + msg, 3); ui.big('FAILED', 1500, '#ff5050'); this.cleanup(); }
  cleanup() {
    const A = this.active; if (!A) return;
    const { scene, traffic } = this.ctx;
    for (const rc of A.racers) if (rc.ai) { scene.remove(rc.v.root); const k = traffic.cars.indexOf(rc.v); if (k >= 0) traffic.cars.splice(k, 1); }
    if (this.starter) { scene.remove(this.starter.root); this.starter = null; }
    for (const h of this.spect || []) scene.remove(h.root); this.spect = [];
    A.me.v.boost = 1;
    for (const o of [this.cp1, this.cp2, this.fin, this.arrow, this.chev]) o.visible = false;
    document.getElementById('race').style.display = 'none';
    this.active = null;
    // let traffic refill the gaps
    for (let k = 0; k < 5; k++) traffic.spawn(false);
  }
  drawMinimap(g) {
    const A = this.active;
    if (!A) { for (const m of this.markers) { g.fillStyle = '#ffb000'; g.fillRect(m.position.x - 9, m.position.z - 9, 18, 18); g.fillStyle = '#111'; g.fillRect(m.position.x - 9, m.position.z - 9, 9, 9); g.fillRect(m.position.x, m.position.z, 9, 9); } return; }
    g.strokeStyle = '#ffd000'; g.lineWidth = 6; g.beginPath();
    const me = A.me; g.moveTo(me.v.pos.x, me.v.pos.z);
    for (let i = me.cp; i < A.cps.length; i++) g.lineTo(A.cps[i].x, A.cps[i].z);
    g.stroke();
    for (const rc of A.racers) if (rc.ai) { g.fillStyle = '#ff4040'; g.beginPath(); g.arc(rc.v.pos.x, rc.v.pos.z, 6, 0, 7); g.fill(); }
  }
}
function fmtT(t) { t = Math.max(0, t); const m = Math.floor(t / 60), s = t - m * 60; return `${m}:${s.toFixed(2).padStart(5, '0')}`; }
function ordinal(n) { return n + (['th', 'st', 'nd', 'rd'][n % 10 > 3 || Math.floor(n / 10) === 1 ? 0 : n % 10] || 'th'); }
