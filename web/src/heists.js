// Crime: store hold-ups, a police response that scales with the wanted level (cruisers that chase, box you in and
// arrest you; you lose them by breaking line of sight long enough), and multi-stage heists planned from a contact:
// steal the getaway car, hit the target, lose the cops, deliver the take to the lock-up. All names are original.
import * as THREE from 'three';
import { Vehicle, loadVehicle } from './vehicles.js';
import { clamp, angDiff, fmtMoney } from './util.js';
import { ui } from './ui.js';

// store types that can be held up: [base take, hold time s, stars]
const ROB = { convenience: [900, 8, 2], supermarket: [1600, 10, 2], fastfood: [700, 7, 1], pizza: [600, 7, 1], cafe: [500, 6, 1],
  streetfood: [300, 5, 1], electronics: [3500, 12, 3], jewelry: [7000, 14, 3], bank: [14000, 18, 4] };
const COP_CARS = ['police', 'police_suv'];

export const HEISTS = [
  { id: 'aurum', name: 'The Aurum Job', target: 'jewelry', take: 28000, crew: 0.2, stars: 3, need: null,
    brief: 'Smash and grab at Aurum Jewels. A clean sports car is waiting in the parking garage.', car: 'sports_red', carAt: 'garage' },
  { id: 'circuit', name: 'Circuit Hub Truck', target: 'electronics', take: 42000, crew: 0.25, stars: 3, need: 'aurum',
    brief: 'Take the stock room at Circuit Hub. Use the box truck from the car wash so it all fits.', car: 'boxtruck', carAt: 'business' },
  { id: 'vault', name: 'First Solano Vault', target: 'bank', take: 120000, crew: 0.3, stars: 5, need: 'circuit',
    brief: 'The big one. Drill the vault at First Solano Bank, then outrun everything they send.', car: 'lux_suv', carAt: 'hotel' },
];

function beamMat(col) { return new THREE.MeshBasicMaterial({ color: col, transparent: true, opacity: 0.35, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide }); }

export class Crime {
  constructor(ctx) {
    this.ctx = ctx;   // { scene, world, traffic, state, toast, city, getCar, getPlayerPos, playerSpeed, weapons, save, onBusted }
    const sv = ctx.saved || {};
    this.done = new Set(sv.done || []); this.robbed = {};   // store key -> world time it was hit
    this.cops = []; this.lostT = 0; this.seen = false; this.bustT = 0; this.holdup = null; this.heist = null;
    this.time = 0; this.loading = false;
    const city = ctx.city;
    const club = city.pois.find(p => p.type === 'club') || city.pois[0];
    this.contact = { x: club.x + club.facing[0] * 3 + club.facing[1] * 6, z: club.z + club.facing[1] * 3 - club.facing[0] * 6 };
    const lockPoi = city.pois.find(p => p.type === 'garage') || club;
    this.lockup = { x: lockPoi.x + lockPoi.facing[0] * 7, z: lockPoi.z + lockPoi.facing[1] * 7 };
    // contact marker: purple ring + beam; objective beam (gold)
    const ring = new THREE.Mesh(new THREE.RingGeometry(1.4, 1.75, 40), beamMat(0xb04dff)); ring.rotation.x = -Math.PI / 2;
    ring.position.set(this.contact.x, 0.2, this.contact.z); ctx.scene.add(ring); this.ring = ring;
    const bg = new THREE.CylinderGeometry(1.2, 1.2, 60, 20, 1, true); bg.translate(0, 30, 0);
    this.beam = new THREE.Mesh(bg, beamMat(0xffc400)); this.beam.visible = false; ctx.scene.add(this.beam);
    // HUD: objective line
    const o = document.createElement('div'); o.id = 'crimeObj';
    o.style.cssText = 'position:fixed;top:calc(env(safe-area-inset-top) + 104px);left:50%;transform:translateX(-50%);padding:6px 14px;border-radius:10px;background:rgba(10,10,18,.62);color:#fff;font:600 13px system-ui;letter-spacing:.3px;display:none;z-index:30;pointer-events:none;text-align:center;max-width:70vw;border:1px solid rgba(255,196,0,.45)';
    document.body.appendChild(o); this.obj = o;
    this.siren = null;
  }
  serialize() { return { done: [...this.done] }; }

  // ---------------------------------------------------------------- prompts
  prompt(x, z, armed) {
    if (Math.hypot(this.contact.x - x, this.contact.z - z) < 3) return ['Heists: meet the crew', () => this.menu()];
    if (this.holdup) return ['', null];
    if (!armed) return null;
    if (this.heist && this.heist.stage === 'rob') return null;
    for (const p of this.ctx.city.pois) {
      if (!ROB[p.type] || Math.hypot(p.x - x, p.z - z) > 4.5) continue;
      return [`Rob: ${p.name}`, () => this.startHoldup(p)];
    }
    return null;
  }

  menu() {
    const { state } = this.ctx;
    const items = HEISTS.map(h => {
      const locked = h.need && !this.done.has(h.need), cut = Math.round(h.take * (1 - h.crew));
      return { label: (this.done.has(h.id) ? '✓ ' : '') + h.name, sub: locked ? `Locked: finish ${HEISTS.find(x => x.id === h.need).name} first` : h.brief,
        right: fmtMoney(cut), disabled: locked || !!this.heist || state.wanted > 0, action: () => { ui.closeMenu(); this.startHeist(h); } };
    });
    items.push({ label: 'How it works', sub: 'Steal the marked getaway car → hit the target (stay close until the bar fills) → lose the police → deliver to the lock-up. Getting arrested fails the job.', head: true });
    if (this.heist) items.push({ label: 'Abandon current job', sub: this.heist.h.name, action: () => { ui.closeMenu(); this.fail('Job abandoned'); } });
    ui.openMenu('The Crew', `Wanted ${'★'.repeat(state.wanted) || 'none'} · heists done ${this.done.size}/${HEISTS.length}`, items);
  }

  // ---------------------------------------------------------------- store hold-up
  startHoldup(p, heist = null) {
    const key = p.name, t = this.robbed[key];
    if (!heist && t != null && this.time - t < 300) { this.ctx.toast('They emptied the till after the last time. Come back later.'); return; }
    const [base, secs, stars] = heist ? [heist.take, ROB[p.type][1] + 8, heist.stars] : ROB[p.type];
    this.holdup = { p, secs, t: 0, base, stars, heist };
    this.ctx.state.wanted = Math.max(this.ctx.state.wanted, Math.min(stars, 2));   // silent alarm: more stars when you leave
    this.ctx.weapons.alarm?.(new THREE.Vector3(p.x, 0, p.z), 40);
    ui.big(heist ? 'HIT IT!' : 'HANDS UP!', 1000, '#ff3b3b');
    this.showObj(`${heist ? 'Grab the goods' : 'Empty the register'} — stay close`);
  }
  updateHoldup(dt, pos) {
    const H = this.holdup; if (!H) return;
    const d = Math.hypot(H.p.x - pos.x, H.p.z - pos.z);
    if (d > 9) {   // ran off early: partial take
      const got = Math.round(H.base * H.t / H.secs * 0.6);
      this.finishHoldup(got, true); return;
    }
    H.t += dt;
    this.showObj(`${H.heist ? 'Grabbing the goods' : 'Emptying the register'} ${Math.round(H.t / H.secs * 100)}% — ${fmtMoney(Math.round(H.base * H.t / H.secs))}`);
    if (H.t >= H.secs) this.finishHoldup(H.base, false);
  }
  finishHoldup(got, early) {
    const H = this.holdup, { state, toast } = this.ctx; this.holdup = null;
    this.robbed[H.p.name] = this.time;
    state.wanted = Math.max(state.wanted, H.stars);
    if (H.heist) {
      if (early && got < H.base * 0.25) { this.fail('You left with nothing'); return; }
      this.heist.bag = got; this.next();
    } else {
      state.money += got; toast(`${early ? 'Grabbed' : 'Took'} ${fmtMoney(got)} — lose the cops!`, 3); this.showObj('Lose the police');
    }
    this.ctx.save();
  }

  // ---------------------------------------------------------------- heists
  async startHeist(h) {
    const { city, scene, world, traffic, toast } = this.ctx;
    const at = city.pois.find(p => p.type === h.carAt) || city.pois[0];
    const x = at.x + at.facing[0] * 8.6, z = at.z + at.facing[1] * 8.6;
    const g = await loadVehicle(h.car);
    const v = new Vehicle(h.car, g, world); v.place(x, z, Math.atan2(at.facing[1], -at.facing[0])); v.keep = true;
    scene.add(v.root); traffic.cars.push(v);
    this.heist = { h, stage: 'steal', car: v, bag: 0, target: city.pois.find(p => p.type === h.target) };
    ui.big(h.name.toUpperCase(), 1600, '#ffc400');
    toast(h.brief, 4);
    this.objective();
  }
  objective() {
    const S = this.heist; if (!S) { this.beam.visible = false; return; }
    const at = S.stage === 'steal' ? S.car.pos : S.stage === 'goto' || S.stage === 'rob' ? S.target : S.stage === 'deliver' ? this.lockup : null;
    this.beam.visible = !!at; if (at) this.beam.position.set(at.x, 0, at.z);
    this.beam.material.color.set(S.stage === 'deliver' ? 0x35ff7a : 0xffc400);
    this.showObj({ steal: `Steal the getaway ${S.car.spec.name}`, goto: `Drive to ${S.target.name}`, rob: `Get out and hit ${S.target.name}`, escape: 'Lose the police', deliver: 'Take the haul to the lock-up' }[S.stage]);
  }
  next() {
    const S = this.heist; if (!S) return;
    S.stage = { steal: 'goto', goto: 'rob', rob: 'escape', escape: 'deliver' }[S.stage] || 'done';
    if (S.stage === 'done') return this.complete();
    this.objective();
  }
  updateHeist(dt, pos, car) {
    const S = this.heist; if (!S) return;
    if (S.car && S.car.broken) { this.fail('The getaway car is wrecked'); return; }
    const near = (p, r) => Math.hypot(p.x - pos.x, p.z - pos.z) < r;
    if (S.stage === 'steal' && car === S.car) { this.ctx.toast('Nice ride. Now go.'); this.next(); }
    else if (S.stage === 'goto' && near(S.target, 26)) this.next();
    else if (S.stage === 'rob' && !car && near(S.target, 4.5) && !this.holdup) this.startHoldup(S.target, S.h);
    else if (S.stage === 'escape' && this.ctx.state.wanted === 0) { this.ctx.toast('Clean. Head to the lock-up.'); this.next(); }
    else if (S.stage === 'deliver') {
      if (this.ctx.state.wanted > 0) { S.stage = 'escape'; this.objective(); }
      else if (near(this.lockup, 8)) this.complete();
    }
  }
  complete() {
    const S = this.heist, { state, toast } = this.ctx;
    const cut = Math.round(S.bag * (1 - S.h.crew));
    state.money += cut; this.done.add(S.h.id);
    ui.big('HEIST COMPLETE', 2200, '#35ff7a'); toast(`${S.h.name}: ${fmtMoney(S.bag)} taken, crew cut ${Math.round(S.h.crew * 100)}% → you keep ${fmtMoney(cut)}`, 5);
    if (S.car) S.car.keep = false;
    this.heist = null; this.objective(); this.hideObj(); this.ctx.save();
  }
  fail(msg) {
    const S = this.heist; if (!S) return;
    if (S.car && S.car !== this.ctx.getCar()) S.car.keep = false;
    this.heist = null; this.objective(); this.hideObj();
    ui.big('JOB FAILED', 1800, '#ff3b3b'); this.ctx.toast(msg, 3);
  }

  // ---------------------------------------------------------------- police
  async spawnCop(focus) {
    const city = this.ctx.city, { world, scene, traffic } = this.ctx;
    for (let k = 0; k < 40; k++) {
      const n = city.nodes[(Math.random() * city.nodes.length) | 0];
      if (n.spur) continue;
      const d = Math.hypot(n.x - focus.x, n.z - focus.z);
      if (d < 90 || d > 170) continue;
      const id = COP_CARS[(Math.random() * COP_CARS.length) | 0];
      const v = new Vehicle(id, await loadVehicle(id), world);
      v.place(n.x, n.z, Math.atan2(focus.x - n.x, focus.z - n.z));
      v.driver = 'police'; v.keep = true; v.siren = true; v.lightsOn = true;
      v.cop = { stuck: 0, rev: 0, leave: 0 };
      scene.add(v.root); traffic.cars.push(v); this.cops.push(v);
      return v;
    }
  }
  removeCop(v) {
    const { scene, traffic } = this.ctx;
    scene.remove(v.root); const i = traffic.cars.indexOf(v); if (i >= 0) traffic.cars.splice(i, 1);
    this.cops.splice(this.cops.indexOf(v), 1);
  }
  driveCop(v, dt, tgt, tgtSpeed) {
    const c = v.cop, dx = tgt.x - v.pos.x, dz = tgt.z - v.pos.z, d = Math.hypot(dx, dz);
    const want = c.leave > 0 ? Math.atan2(-dx, -dz) : Math.atan2(dx, dz);
    const err = angDiff(v.yaw, want);
    let throttle = 1, steer = clamp(err * 2.2, -1, 1);
    if (c.leave <= 0) {
      if (d < 14) throttle = clamp((d - 6) / 8, -1, 1) + tgtSpeed / 20;          // box in, don't ram at full speed
      if (Math.abs(err) > 1.2 && v.speed > 14) throttle = -0.7;
    }
    if (Math.abs(v.speed) < 1 && throttle > 0.3) c.stuck += dt; else c.stuck = Math.max(0, c.stuck - dt * 2);
    if (c.stuck > 1.8 && c.rev <= 0) c.rev = 1.2;
    if (c.rev > 0) { c.rev -= dt; throttle = -1; steer = -steer; }
    v.control(throttle, steer, false); v.physics(dt); v.sync(dt);
    return d;
  }
  updatePolice(dt, pos, car, onFootSpeed) {
    const { state } = this.ctx;
    const want = Math.min(state.wanted, 4) + (state.wanted >= 5 ? 1 : 0);
    const active = this.cops.filter(c => c.cop.leave <= 0);
    if (state.wanted > 0 && active.length < want && !this.loading && this.time - (this.lastSpawn || 0) > 2.5) {
      this.loading = true; this.lastSpawn = this.time;
      this.spawnCop(pos).finally(() => { this.loading = false; });
    }
    if (state.wanted === 0) for (const c of this.cops) if (c.cop.leave <= 0) { c.cop.leave = 18; c.siren = false; }
    let nearest = 1e9, seen = false;
    const tgtSpeed = car ? Math.abs(car.speed) : onFootSpeed;
    for (const c of [...this.cops]) {
      if (c.driver === 'player') { this.cops.splice(this.cops.indexOf(c), 1); c.siren = false; c.keep = false; state.wanted = Math.max(state.wanted, 3); continue; }
      if (c.cop.leave > 0) { c.cop.leave -= dt; if (c.cop.leave <= 0 || c.pos.distanceTo(pos) > 160) { this.removeCop(c); continue; } }
      if (c.pos.distanceTo(pos) > 260) {   // fell too far behind: comes back in from a closer road
        this.removeCop(c); continue;
      }
      const d = this.driveCop(c, dt, pos, tgtSpeed);
      if (c.cop.leave <= 0) { nearest = Math.min(nearest, d); if (d < 75) seen = true; }
    }
    // losing them: out of sight long enough, longer for more stars
    if (state.wanted > 0) {
      if (seen || this.holdup) this.lostT = 0; else this.lostT += dt;
      const need = 6 + state.wanted * 4;
      this.evading = !seen && !this.holdup;
      if (this.lostT > need) { state.wanted = 0; this.lostT = 0; this.ctx.toast('You lost the police', 2.5); if (!this.heist) this.hideObj(); }
      else if (!this.heist && !this.holdup) this.showObj(seen ? 'Lose the police' : `Hiding… ${Math.ceil(need - this.lostT)}s`);
      // arrest: a cruiser right next to you while you are (nearly) stopped
      const slow = car ? Math.abs(car.speed) < 1.5 : onFootSpeed < 1.2;
      if (nearest < (car ? 8 : 7) && slow) this.bustT += dt; else this.bustT = Math.max(0, this.bustT - dt);
      if (this.bustT > (car ? 4 : 2.5)) { this.bustT = 0; this.busted(); }
    } else this.evading = false;
    this.sirenSound(nearest);
    return nearest;
  }
  busted() {
    const { state } = this.ctx;
    const fine = Math.max(500, Math.round(state.money * 0.08));
    state.money = Math.max(0, state.money - fine); state.wanted = 0; this.holdup = null;
    for (const c of [...this.cops]) this.removeCop(c);
    if (this.heist) this.fail('Arrested');
    ui.big('BUSTED', 2200, '#4da3ff'); this.ctx.toast(`Arrested. Fine and lawyer: ${fmtMoney(fine)}`, 4);
    this.hideObj();
    this.ctx.onBusted?.(this.ctx.city.pois.find(p => p.type === 'police'));
  }
  sirenSound(nearest) {
    try {
      const vol = window.NL_VOL?.sfx ?? 1;
      const k = this.cops.some(c => c.siren) ? clamp(1 - nearest / 180, 0, 1) * 0.06 * vol : 0;
      if (!this.siren && k > 0) {
        const ac = this.ac = this.ac || new (window.AudioContext || window.webkitAudioContext)();
        const o = ac.createOscillator(), lfo = ac.createOscillator(), lg = ac.createGain(), g = ac.createGain();
        o.type = 'sawtooth'; o.frequency.value = 780; lfo.frequency.value = 0.55; lg.gain.value = 260;
        lfo.connect(lg).connect(o.frequency);
        const f = ac.createBiquadFilter(); f.type = 'lowpass'; f.frequency.value = 1800;
        g.gain.value = 0; o.connect(f).connect(g).connect(ac.destination); o.start(); lfo.start();
        this.siren = { o, lfo, g };
      }
      if (this.siren) this.siren.g.gain.setTargetAtTime(k, this.ac.currentTime, 0.2);
    } catch (e) { /* audio is optional */ }
  }

  showObj(t) { this.obj.textContent = t; this.obj.style.display = 'block'; }
  hideObj() { this.obj.style.display = 'none'; }

  update(dt, pos, car, footSpeed) {
    this.time += dt;
    this.ring.material.opacity = 0.4 + 0.25 * Math.sin(this.time * 3);
    this.beam.material.opacity = 0.22 + 0.1 * Math.sin(this.time * 4);
    if (this.heist?.stage === 'steal') this.beam.position.set(this.heist.car.pos.x, 0, this.heist.car.pos.z);
    this.updateHoldup(dt, pos);
    this.updateHeist(dt, pos, car);
    this.updatePolice(dt, pos, car, footSpeed);
  }

  drawMinimap(g) {
    g.fillStyle = '#b04dff'; g.beginPath(); g.arc(this.contact.x, this.contact.z, 9, 0, 7); g.fill();
    if (this.heist && this.beam.visible) { g.strokeStyle = '#ffc400'; g.lineWidth = 5; g.beginPath(); g.arc(this.beam.position.x, this.beam.position.z, 14, 0, 7); g.stroke(); }
    for (const c of this.cops) { const s = (Math.sin(this.time * 12) > 0); g.fillStyle = s ? '#ff2a2a' : '#2a6bff'; g.beginPath(); g.arc(c.pos.x, c.pos.z, 6, 0, 7); g.fill(); }
  }
}
