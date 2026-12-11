// Weapons: a radial weapon wheel (hold / tap WPN, or Q on a keyboard) to pick fists, knife, bat, pistol, SMG,
// shotgun or rifle; the weapon model sits in the character's right hand; aiming pose; firing with muzzle flash,
// tracers, recoil, spread and ammo / reload; hits knock down pedestrians, damage cars, scare the crowd and raise
// the wanted level. Gunshot sounds are synthesised with WebAudio.
import * as THREE from 'three';

export const WEAPONS = {
  fists:   { name: 'Fists',   icon: '✊', melee: true, range: 1.6, dmg: 25, rate: 0.45 },
  knife:   { name: 'Knife',   icon: '🔪', melee: true, range: 1.8, dmg: 60, rate: 0.5 },
  bat:     { name: 'Bat',     icon: '🏏', melee: true, range: 2.1, dmg: 70, rate: 0.7 },
  pistol:  { name: 'Pistol',  icon: '🔫', range: 45, dmg: 40, rate: 0.28, mag: 12, spread: 0.03, ammo: 72 },
  smg:     { name: 'SMG',     icon: 'SMG', range: 40, dmg: 22, rate: 0.08, mag: 30, spread: 0.07, auto: true, ammo: 180 },
  shotgun: { name: 'Shotgun', icon: 'SG', range: 22, dmg: 25, rate: 0.9, mag: 6, spread: 0.12, pellets: 7, ammo: 36 },
  rifle:   { name: 'Rifle',   icon: 'AR', range: 80, dmg: 45, rate: 0.12, mag: 30, spread: 0.025, auto: true, ammo: 150 },
};
const ORDER = ['fists', 'knife', 'bat', 'pistol', 'smg', 'shotgun', 'rifle'];

const metal = new THREE.MeshStandardMaterial({ color: 0x1b1d20, metalness: 0.85, roughness: 0.35 });
const polymer = new THREE.MeshStandardMaterial({ color: 0x232426, metalness: 0.1, roughness: 0.7 });
const wood = new THREE.MeshStandardMaterial({ color: 0x6b4429, roughness: 0.6 });
const steel = new THREE.MeshStandardMaterial({ color: 0xc9ccd1, metalness: 1, roughness: 0.2 });
const box = (w, h, d, m, x = 0, y = 0, z = 0) => { const o = new THREE.Mesh(new THREE.BoxGeometry(w, h, d), m); o.position.set(x, y, z); o.castShadow = true; return o; };
const cyl = (r, l, m, x = 0, y = 0, z = 0) => { const o = new THREE.Mesh(new THREE.CylinderGeometry(r, r, l, 10), m); o.rotation.x = Math.PI / 2; o.position.set(x, y, z); o.castShadow = true; return o; };

/** weapon model: barrel along +z, grip down (-y), origin at the grip */
function gunMesh(id) {
  const g = new THREE.Group();
  const add = (o, rx = 0) => { o.rotation.x += rx; g.add(o); return o; };
  const guard = (z, y, r = 0.022) => { const t = new THREE.Mesh(new THREE.TorusGeometry(r, 0.003, 6, 14, Math.PI), metal); t.rotation.set(0, Math.PI / 2, Math.PI); t.position.set(0, y, z); return t; };
  const grip = (y, z, h = 0.1, m = polymer, w = 0.03) => { const o = box(w, h, 0.042, m, 0, y, z); o.rotation.x = 0.28; return o; };
  switch (id) {
    case 'pistol':
      add(box(0.03, 0.032, 0.19, metal, 0, 0.05, 0.065));                     // slide
      for (let k = 0; k < 6; k++) add(box(0.031, 0.026, 0.003, steel, 0, 0.05, -0.015 + k * 0.007));   // serrations
      add(box(0.028, 0.022, 0.15, polymer, 0, 0.024, 0.07));                  // frame
      add(grip(-0.02, -0.005, 0.105)); add(box(0.032, 0.012, 0.046, polymer, 0, -0.072, -0.02));   // grip + mag base
      add(guard(0.035, 0.014)); add(box(0.004, 0.018, 0.005, steel, 0, 0.012, 0.03));               // trigger guard + trigger
      add(cyl(0.007, 0.012, steel, 0, 0.05, 0.162)); add(box(0.005, 0.008, 0.006, metal, 0, 0.069, 0.15)); add(box(0.016, 0.008, 0.006, metal, 0, 0.069, -0.02));
      break;
    case 'smg':
      add(box(0.042, 0.055, 0.28, metal, 0, 0.05, 0.08)); add(box(0.03, 0.02, 0.2, polymer, 0, 0.088, 0.08));
      add(grip(-0.012, 0, 0.1)); add(guard(0.04, 0.016)); { const m = box(0.024, 0.15, 0.034, metal, 0, -0.04, 0.115); m.rotation.x = -0.12; add(m); }
      add(cyl(0.017, 0.12, metal, 0, 0.055, 0.28)); add(box(0.012, 0.02, 0.2, metal, 0, 0.04, -0.15)); add(box(0.03, 0.05, 0.012, polymer, 0, 0.03, -0.25));
      break;
    case 'shotgun':
      add(box(0.044, 0.06, 0.24, metal, 0, 0.05, 0.08)); add(cyl(0.012, 0.5, metal, 0, 0.068, 0.45)); add(cyl(0.011, 0.42, metal, 0, 0.038, 0.4));
      { const pump = box(0.05, 0.045, 0.16, wood, 0, 0.038, 0.34); add(pump); for (let k = 0; k < 6; k++) add(box(0.052, 0.004, 0.006, wood, 0, 0.06, 0.28 + k * 0.025)); }
      add(guard(0.03, 0.012)); add(grip(-0.01, -0.02, 0.09, wood, 0.034));
      { const st = new THREE.Mesh(new THREE.CylinderGeometry(0.02, 0.034, 0.3, 4, 1), wood); st.rotation.set(Math.PI / 2 + 0.12, Math.PI / 4, 0); st.scale.set(1, 1, 2.2); st.position.set(0, 0.015, -0.2); st.castShadow = true; add(st); }
      add(box(0.006, 0.008, 0.006, steel, 0, 0.082, 0.68));
      break;
    case 'rifle':
      add(box(0.042, 0.05, 0.28, metal, 0, 0.065, 0.1)); add(box(0.038, 0.045, 0.2, metal, 0, 0.022, 0.07));     // upper / lower receiver
      add(box(0.05, 0.05, 0.24, polymer, 0, 0.06, 0.34)); for (let k = 0; k < 7; k++) add(box(0.054, 0.006, 0.012, metal, 0, 0.088, 0.24 + k * 0.032));   // handguard + rail
      add(cyl(0.01, 0.2, metal, 0, 0.062, 0.55)); add(cyl(0.015, 0.05, metal, 0, 0.062, 0.67));                      // barrel + flash hider
      { for (let k = 0; k < 4; k++) { const m = box(0.026, 0.05, 0.05, metal, 0, -0.02 - k * 0.042, 0.14 + k * 0.012); m.rotation.x = -0.1 - k * 0.06; add(m); } }   // curved magazine
      add(grip(-0.012, -0.005, 0.1)); add(guard(0.04, 0.0));
      add(box(0.024, 0.09, 0.03, polymer, 0, 0.05, -0.08)); add(box(0.038, 0.075, 0.22, polymer, 0, 0.045, -0.2)); add(box(0.042, 0.09, 0.02, polymer, 0, 0.04, -0.31));   // stock
      add(cyl(0.017, 0.07, metal, 0, 0.115, 0.12)); add(box(0.02, 0.02, 0.03, metal, 0, 0.098, 0.12));             // red-dot sight
      { const lens = new THREE.Mesh(new THREE.CircleGeometry(0.013, 12), new THREE.MeshBasicMaterial({ color: 0xff3020 })); lens.position.set(0, 0.115, 0.156); add(lens); }
      break;
    case 'knife': {
      const sh = new THREE.Shape(); sh.moveTo(0, 0); sh.lineTo(0.018, 0); sh.quadraticCurveTo(0.03, 0.12, 0.0, 0.2); sh.lineTo(-0.008, 0.12); sh.lineTo(0, 0);
      const blade = new THREE.Mesh(new THREE.ExtrudeGeometry(sh, { depth: 0.003, bevelEnabled: true, bevelThickness: 0.0015, bevelSize: 0.002, bevelSegments: 1 }), steel);
      blade.rotation.set(Math.PI / 2, 0, Math.PI / 2); blade.position.set(0, 0.005, 0.06); blade.castShadow = true; add(blade);
      add(box(0.012, 0.045, 0.012, metal, 0, 0.012, 0.055)); add(box(0.022, 0.028, 0.11, polymer, 0, 0.01, 0));
      break;
    }
    case 'bat': {
      const pts = []; for (let k = 0; k <= 12; k++) { const t = k / 12; pts.push(new THREE.Vector2(t < 0.05 ? 0.024 : 0.014 + 0.024 * Math.pow(Math.max(0, t - 0.25) / 0.75, 1.6), t * 0.85)); }
      pts.push(new THREE.Vector2(0, 0.85));
      const b = new THREE.Mesh(new THREE.LatheGeometry(pts, 16), wood); b.rotation.x = Math.PI / 2; b.position.z = -0.08; b.castShadow = true; add(b);
      const tape = new THREE.Mesh(new THREE.CylinderGeometry(0.016, 0.016, 0.16, 12), polymer); tape.rotation.x = Math.PI / 2; tape.position.z = 0.0; add(tape);
      break;
    }
  }
  return g;
}

/** small studio renders of each weapon for the wheel (rendered once from the same 3D models) */
function renderIcons(models) {
  const icons = {};
  try {
    const W = 192, H = 112;
    const r = new THREE.WebGLRenderer({ alpha: true, antialias: true, preserveDrawingBuffer: true });
    r.setSize(W, H); r.setPixelRatio(1); r.toneMapping = THREE.ACESFilmicToneMapping; r.outputColorSpace = THREE.SRGBColorSpace;
    const sc = new THREE.Scene();
    sc.add(new THREE.HemisphereLight(0xffffff, 0x404040, 1.4));
    const key = new THREE.DirectionalLight(0xffffff, 2.5); key.position.set(1, 2, 2); sc.add(key);
    const rim = new THREE.DirectionalLight(0xaaccff, 1.5); rim.position.set(-2, 1, -1); sc.add(rim);
    for (const k in models) {
      const m = models[k].clone(); m.visible = true; m.rotation.set(0, Math.PI / 2, 0); m.position.set(0, 0, 0);
      sc.add(m);
      const bb = new THREE.Box3().setFromObject(m), c = bb.getCenter(new THREE.Vector3()), sz = bb.getSize(new THREE.Vector3());
      const span = Math.max(sz.x * H / W, sz.y) * 0.62;
      const cam = new THREE.OrthographicCamera(-span * W / H, span * W / H, span, -span, 0.01, 10);
      cam.position.set(c.x, c.y + 0.05, c.z + 2); cam.lookAt(c);
      r.render(sc, cam);
      icons[k] = r.domElement.toDataURL('image/png');
      sc.remove(m);
    }
    r.dispose(); r.forceContextLoss();
  } catch (e) { console.warn('weapon icons', e); }
  return icons;
}

// ---------------------------------------------------------------- audio
let actx = null;
function audio() { if (!actx) { try { actx = new (window.AudioContext || window.webkitAudioContext)(); } catch (e) { } } return actx; }
function shotSound(kind) {
  const a = audio(); if (!a) return;
  if (a.state === 'suspended') a.resume();
  const len = kind === 'shotgun' ? 0.45 : 0.22, buf = a.createBuffer(1, a.sampleRate * len, a.sampleRate), d = buf.getChannelData(0);
  for (let i = 0; i < d.length; i++) { const t = i / a.sampleRate; d[i] = (Math.random() * 2 - 1) * Math.exp(-t * (kind === 'shotgun' ? 9 : 22)) + Math.sin(t * 2 * Math.PI * 80) * Math.exp(-t * 30) * 0.6; }
  const src = a.createBufferSource(); src.buffer = buf;
  const f = a.createBiquadFilter(); f.type = 'lowpass'; f.frequency.value = kind === 'pistol' ? 3500 : 2600;
  const g = a.createGain(); g.gain.value = (kind === 'rifle' ? 0.8 : 0.6) * (window.NL_VOL?.sfx ?? 1);
  src.connect(f).connect(g).connect(a.destination); src.start();
}
function swingSound() {
  const a = audio(); if (!a) return;
  const o = a.createOscillator(), g = a.createGain(); o.type = 'triangle'; o.frequency.setValueAtTime(420, a.currentTime); o.frequency.exponentialRampToValueAtTime(90, a.currentTime + 0.15);
  g.gain.setValueAtTime(0.18 * (window.NL_VOL?.sfx ?? 1) + 0.0001, a.currentTime); g.gain.exponentialRampToValueAtTime(0.0001, a.currentTime + 0.18); o.connect(g).connect(a.destination); o.start(); o.stop(a.currentTime + 0.2);
}

export class Weapons {
  constructor(ctx) {
    Object.assign(this, ctx);   // scene, camera, player (Human), peds, traffic, state, toast, city, getPlayer()
    this.current = 'fists';
    this.owned = new Set(['fists', 'pistol', 'bat']);
    this.ammo = {}; this.clip = {};
    for (const k of ORDER) { const w = WEAPONS[k]; this.ammo[k] = w.ammo || 0; this.clip[k] = w.mag || 0; }
    this.cool = 0; this.reload = 0; this.aimT = 0; this.flashT = 0;
    this.models = {};
    for (const k of ORDER) if (k !== 'fists') { const m = gunMesh(k); m.visible = false; this.models[k] = m; }
    this.icons = renderIcons(this.models);
    this.attachTo(this.player);
    this.flash = new THREE.PointLight(0xffb060, 0, 8); this.scene.add(this.flash);
    const fm = new THREE.MeshBasicMaterial({ color: 0xffd28a, transparent: true, opacity: 0, blending: THREE.AdditiveBlending, depthWrite: false });
    this.flashMesh = new THREE.Mesh(new THREE.SphereGeometry(0.07, 8, 6), fm); this.scene.add(this.flashMesh);
    this.tracers = [];
    this.buildWheel();
  }

  attachTo(h) {
    const hand = h.bones.handR;
    for (const k in this.models) {
      const m = this.models[k];
      m.parent && m.parent.remove(m);
      // weapon barrel along the fingers (-y of the hand bone), grip in the palm
      m.rotation.set(Math.PI / 2, 0, 0); m.position.set(0, -0.085, 0.012);
      hand.add(m);
    }
    this.holder = h;
    this.select(this.current, true);
  }

  give(id, ammo = 0) { this.owned.add(id); this.ammo[id] = (this.ammo[id] || 0) + ammo; this.refreshWheel(); }

  select(id, silent) {
    if (!this.owned.has(id)) return;
    this.current = id;
    for (const k in this.models) this.models[k].visible = k === id;
    if (!silent) this.toast(`${WEAPONS[id].name}${WEAPONS[id].mag ? `  ${this.clip[id]}/${this.ammo[id]}` : ''}`, 1.2);
    this.refreshWheel(); this.updateAmmoHud();
  }

  // ---------------- weapon wheel UI
  buildWheel() {
    const w = document.createElement('div'); w.id = 'wheel';
    Object.assign(w.style, { position: 'fixed', inset: '0', display: 'none', alignItems: 'center', justifyContent: 'center', background: 'rgba(0,0,0,.35)', zIndex: 5, pointerEvents: 'auto' });
    const ring = document.createElement('div');
    Object.assign(ring.style, { position: 'relative', width: '300px', height: '300px', transform: 'scale(1.15)', borderRadius: '50%', background: 'radial-gradient(circle, rgba(20,20,26,.2) 30%, rgba(20,20,26,.78) 31%)', border: '2px solid rgba(255,255,255,.25)' });
    const center = document.createElement('div'); center.id = 'wheelName';
    Object.assign(center.style, { position: 'absolute', left: '50%', top: '50%', transform: 'translate(-50%,-50%)', textAlign: 'center', fontWeight: 800, fontSize: '16px', textShadow: '0 1px 3px #000' });
    ring.appendChild(center);
    this.slots = {};
    ORDER.forEach((k, i) => {
      const a = i / ORDER.length * Math.PI * 2 - Math.PI / 2, r = 112;
      const s = document.createElement('div');
      Object.assign(s.style, { position: 'absolute', left: `${150 + Math.cos(a) * r - 38}px`, top: `${150 + Math.sin(a) * r - 38}px`, width: '76px', height: '76px', borderRadius: '50%',
        display: 'flex', flexDirection: 'column', alignItems: 'center', justifyContent: 'center', fontSize: '22px', fontWeight: 800, border: '2px solid rgba(255,255,255,.2)', background: 'rgba(0,0,0,.4)' });
      s.innerHTML = (this.icons && this.icons[k] ? `<img src="${this.icons[k]}" style="width:64px;height:38px;object-fit:contain;filter:drop-shadow(0 2px 2px rgba(0,0,0,.5))">` : `<span>${WEAPONS[k].icon}</span>`) + `<small style="font-size:10px;font-weight:600"></small>`;
      const pick = (e) => { e.preventDefault(); e.stopPropagation(); this.select(k); this.closeWheel(); };
      s.addEventListener('touchstart', pick, { passive: false }); s.addEventListener('mousedown', pick);
      ring.appendChild(s); this.slots[k] = s;
    });
    w.appendChild(ring);
    const close = (e) => { if (e.target === w) { e.preventDefault(); this.closeWheel(); } };
    w.addEventListener('touchstart', close, { passive: false }); w.addEventListener('mousedown', close);
    document.body.appendChild(w);
    this.wheel = w;
    // ammo readout
    const am = document.createElement('div'); am.id = 'ammo';
    Object.assign(am.style, { position: 'absolute', right: 'calc(14px + env(safe-area-inset-right))', top: '92px', fontSize: '15px', fontWeight: 800, textShadow: '0 1px 3px #000', textAlign: 'right' });
    document.getElementById('hud').appendChild(am);
    this.ammoEl = am;
    this.refreshWheel(); this.updateAmmoHud();
  }
  refreshWheel() {
    if (!this.slots) return;
    for (const k of ORDER) {
      const s = this.slots[k], own = this.owned.has(k);
      s.style.opacity = own ? 1 : 0.3;
      s.style.borderColor = k === this.current ? '#ff8a3c' : 'rgba(255,255,255,.2)';
      s.style.background = k === this.current ? 'radial-gradient(circle, rgba(255,190,120,.95), rgba(255,120,40,.7))' : 'radial-gradient(circle, rgba(235,238,245,.92), rgba(160,168,182,.75))'; s.style.color = '#111'; s.style.textShadow = 'none';
      s.querySelector('small').textContent = own ? (WEAPONS[k].mag ? `${this.clip[k]}/${this.ammo[k]}` : WEAPONS[k].name) : 'locked';
    }
    const n = document.getElementById('wheelName'); if (n) n.textContent = WEAPONS[this.current].name;
  }
  openWheel() { this.refreshWheel(); this.wheel.style.display = 'flex'; this.state.slowmo = true; }
  closeWheel() { this.wheel.style.display = 'none'; this.state.slowmo = false; }
  toggleWheel() { this.wheel.style.display === 'flex' ? this.closeWheel() : this.openWheel(); }
  updateAmmoHud() {
    if (!this.ammoEl) return;
    const w = WEAPONS[this.current];
    if (this.icons && this.icons[this.current]) { this.ammoEl.innerHTML = `<img src="${this.icons[this.current]}" style="width:96px;height:56px;object-fit:contain;display:block;margin-left:auto;filter:drop-shadow(0 2px 3px #000)">`; this.ammoEl.appendChild(document.createTextNode(w.mag ? `${this.reload > 0 ? 'RELOADING' : this.clip[this.current] + ' / ' + this.ammo[this.current]}` : w.name)); return; }
    this.ammoEl.textContent = w.mag ? `${w.name}  ${this.reload > 0 ? 'RELOADING' : this.clip[this.current] + ' / ' + this.ammo[this.current]}` : w.name;
  }

  // ---------------- firing
  aimDir() {
    const f = new THREE.Vector3(); this.camera.getWorldDirection(f); f.y = 0; f.normalize(); return f;
  }
  findTarget(origin, dir, range, cone) {
    let best = null, bd = range;
    const test = (pos, obj, r) => {
      const dx = pos.x - origin.x, dz = pos.z - origin.z, d = Math.hypot(dx, dz);
      if (d > range || d < 0.3) return;
      const cos = (dx * dir.x + dz * dir.z) / d;
      if (cos < Math.cos(cone)) return;
      if (!this.city.grid.clear(origin.x, origin.z, pos.x, pos.z)) return;
      if (d < bd) { bd = d; best = { obj, pos, d, r }; }
    };
    for (const p of this.peds) if (p.down !== Infinity) test(p.h.root.position, p, 'ped');
    for (const c of this.traffic.cars) if (c !== this.vehicle?.()) test(c.pos, c, 'car');
    return best;
  }

  trigger(dt, down) {
    this.cool -= dt;
    if (this.reload > 0) { this.reload -= dt; if (this.reload <= 0) { const w = WEAPONS[this.current], need = w.mag - this.clip[this.current], take = Math.min(need, this.ammo[this.current]); this.clip[this.current] += take; this.ammo[this.current] -= take; this.updateAmmoHud(); } return; }
    if (!down) { this.held = false; return; }
    const w = WEAPONS[this.current];
    if (this.cool > 0 || (this.held && !w.auto && !w.melee)) return;
    this.held = true;
    this.cool = w.rate;
    const h = this.holder, origin = h.root.position.clone(); origin.y += 1.35;
    const dir = this.aimDir();
    this.aimT = 1.2;
    // face the aim direction
    this.face = Math.atan2(dir.x, dir.z);
    if (w.melee) {
      h.state = 'punch'; h.actionT = 0; swingSound();
      const t = this.findTarget(origin, dir, w.range, 0.9);
      if (t) this.hit(t, w.dmg * (this.strength || 1), dir);
      return;
    }
    if (this.clip[this.current] <= 0) {
      if (this.ammo[this.current] > 0) { this.reload = 1.4; this.updateAmmoHud(); } else this.toast('Out of ammo', 1);
      return;
    }
    this.clip[this.current]--;
    shotSound(this.current);
    const muzzle = new THREE.Vector3(); this.models[this.current].localToWorld(muzzle.set(0, 0.05, this.current === 'rifle' || this.current === 'shotgun' ? 0.62 : 0.24));
    this.flash.position.copy(muzzle); this.flash.intensity = 6; this.flashMesh.position.copy(muzzle); this.flashMesh.material.opacity = 1; this.flashT = 0.05;
    const n = w.pellets || 1;
    const t = this.findTarget(origin, dir, w.range, 0.22 + w.spread);
    for (let k = 0; k < n; k++) {
      const sp = (Math.random() - 0.5) * 2 * w.spread;
      const d = dir.clone().applyAxisAngle(new THREE.Vector3(0, 1, 0), sp);
      let end = muzzle.clone().addScaledVector(d, w.range);
      if (t && Math.random() < 0.85 - t.d / w.range * 0.4) { end = t.pos.clone(); end.y += t.r === 'ped' ? 1.1 : 0.8; this.hit(t, w.dmg, d); }
      this.tracer(muzzle, end);
    }
    this.alarm(origin, 45);
    this.state.wanted = Math.max(this.state.wanted, this.state.wanted >= 2 ? this.state.wanted : 2);
    this.updateAmmoHud();
    if (this.clip[this.current] === 0 && this.ammo[this.current] > 0) this.reload = 1.4;
  }

  hit(t, dmg, dir) {
    if (t.r === 'ped') {
      const p = t.obj;
      p.hp = (p.hp ?? 100) - dmg;
      if (p.hp <= 0) { p.down = Infinity; p.h.state = 'dead'; p.h.knock = 1; this.state.wanted = Math.max(this.state.wanted, 3); }
      else { p.down = 3; p.flee = 12; }
    } else {
      t.obj.damage(dmg * 6);
      if (t.obj.ai) { t.obj.ai.stall = 2; }
    }
  }

  alarm(pos, r) {
    for (const p of this.peds) {
      if (p.down) continue;
      const q = p.h.root.position;
      if (Math.hypot(q.x - pos.x, q.z - pos.z) < r) { p.flee = 10; p.h.setMood('afraid'); }
    }
  }

  tracer(a, b) {
    const g = new THREE.BufferGeometry().setFromPoints([a, b]);
    const l = new THREE.Line(g, new THREE.LineBasicMaterial({ color: 0xffe2a0, transparent: true, opacity: 0.9 }));
    this.scene.add(l); this.tracers.push({ l, t: 0.06 });
  }

  update(dt, firing, moving) {
    this.trigger(dt, firing);
    this.aimT -= dt;
    if (this.flashT > 0) { this.flashT -= dt; if (this.flashT <= 0) { this.flash.intensity = 0; this.flashMesh.material.opacity = 0; } }
    for (let i = this.tracers.length - 1; i >= 0; i--) { const t = this.tracers[i]; t.t -= dt; if (t.t <= 0) { this.scene.remove(t.l); t.l.geometry.dispose(); this.tracers.splice(i, 1); } }
    if (this.holder.state === 'punch') this.holder.actionT = (this.holder.actionT || 0) + dt;
    return this.aimT > 0;
  }
}
