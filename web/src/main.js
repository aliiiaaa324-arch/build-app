// NEON LEGACY web edition: boot, renderer (ACES HDR, shadows, image-based lighting, sky, fog, day/night), player
// on foot and driving, AI traffic, pedestrians, touch + keyboard controls, HUD and minimap.
import * as THREE from 'three';
import { City, PITCH, ROAD, SIZE, N, WATER_Y, BEACH_X0 } from './city.js';
import { Human, tex } from './human.js';
import { Vehicle, TrafficSystem, loadVehicle } from './vehicles.js';
import { clamp, damp, angDiff, Rng, fmtMoney, lerp } from './util.js';
import { Weapons } from './weapons.js';
import { Body, MENUS } from './body.js';
import { Races } from './race.js';
import { Salvage } from './salvage.js';
import { Weather } from './weather.js';
import { ui } from './ui.js';
import { Post, UPSCALE } from './post.js';
import { Workshop, applyUpgrades, SHOPS } from './workshop.js';
import { glassMaterial } from './glass.js';
import { CarFX } from './carfx.js';
import { collideCars, crashSound } from './collide.js';
import { GrassField, lawnVariation } from './grass.js';
import { waveHeight } from './ocean.js';
import { Crime } from './heists.js';
import { SURF } from './paint.js';
let workshop;
let body, races, crime, salvage, weather, lastCar = null;

// ---------------------------------------------------------------- save game (localStorage, autosave + manual)
const SAVE_KEY = 'neon_legacy_save_v1';
let saved = {};
try { saved = Q.get('fresh') ? {} : JSON.parse(localStorage.getItem(SAVE_KEY) || '{}'); } catch (e) { saved = {}; }
function saveGame(manual) {
  try {
    const data = { v: 1, t: Date.now(), money: state.money, hour: state.hour, body: body?.toJSON(), quality: state.quality, upscale: state.upscale, myCar: workshop?.toJSON() ?? saved.myCar, weather: weather?.forced || 'auto',
      race: races ? { best: races.best, wins: races.wins } : saved.race, crime: crime ? crime.serialize() : saved.crime, salvage: salvage ? salvage.toJSON() : saved.salvage,
      pos: playerCar ? null : { x: P.pos.x, z: P.pos.z, yaw: P.yaw }, outfit: state.outfit, hero: heroIdx, heroes: snapshotHeroes() };
    localStorage.setItem(SAVE_KEY + '_tmp', JSON.stringify(data));     // write-then-swap so a crash never leaves a half save
    localStorage.setItem(SAVE_KEY, localStorage.getItem(SAVE_KEY + '_tmp'));
    if (manual) toast('Game saved');
  } catch (e) { if (manual) toast('Save failed: ' + e.message); }
}

// ---------------------------------------------------------------- quality presets (kit: Low / Medium / High / Ultra)
const QUALITY = {
  low: { grass: 0, aniso: 2, pr: 1.0, shadow: 1024, shadowR: 45, drops: 1200, cars: 18, peds: 8, far: 650, up: 'performance', bloom: false, msaa: 0, ao: false },
  medium: { grass: 6000, aniso: 4, pr: 1.3, shadow: 1536, shadowR: 60, drops: 2500, cars: 26, peds: 12, far: 850, up: 'balanced', bloom: true, msaa: 0, ao: false },
  high: { grass: 12000, aniso: 8, pr: 1.6, shadow: 2048, shadowR: 70, drops: 4000, cars: 34, peds: 16, far: 1000, up: 'quality', bloom: true, msaa: 4, ao: true },
  ultra: { grass: 20000, aniso: 16, pr: 2.0, shadow: 4096, shadowR: 90, drops: 7000, cars: 42, peds: 22, far: 1300, up: 'native', bloom: true, msaa: 4, ao: true },
};
let weapons = null;

const Q = new URLSearchParams(location.search);
const $ = (id) => document.getElementById(id);
// ---------------------------------------------------------------- player settings (kept apart from the save game)
const SET_KEY = 'neonlegacy_settings';
const SET_DEF = {
  fps: 60, grass: 'auto', shadows: 'auto', ao: 'auto', bloom: 'auto', msaa: 'auto', reflections: true, grain: true, vignette: true, drawDist: 1, resCap: 'auto',
  fov: 62, fovCockpit: 72, showFps: false, hudScale: 1, minimap: true, units: 'kmh', shake: true, carView: 'chase', hands: true,
  layout: 'spread', btnSize: 1, btnOpacity: 0.9, steerSens: 1, camSens: 1, invertY: false, autoCam: true, pedals: true,
  master: 1, sfx: 1, ambient: 1, timeSpeed: 60, haptics: true,
};
const SET = { ...SET_DEF };
try { Object.assign(SET, JSON.parse(localStorage.getItem(SET_KEY) || '{}')); } catch (e) {}
const saveSettings = () => { try { localStorage.setItem(SET_KEY, JSON.stringify(SET)); } catch (e) {} };
window.NL_VOL = { get sfx() { return SET.master * SET.sfx; }, get ambient() { return SET.master * SET.ambient; } };
const setLoad = (f, t) => { $('lbar').firstElementChild.style.width = (f * 100) + '%'; if (t) $('ltext').textContent = t; };

// ---------------------------------------------------------------- renderer
const canvas = $('gl');
const renderer = new THREE.WebGLRenderer({ canvas, antialias: true, powerPreference: 'high-performance' });
let pixelRatio = Math.min(window.devicePixelRatio || 1, Q.get('pr') ? +Q.get('pr') : 1.5);
renderer.setPixelRatio(pixelRatio);
renderer.setSize(innerWidth, innerHeight, false);
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 1.0;
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;
const post = new Post(renderer);
const scene = new THREE.Scene();
const camera = new THREE.PerspectiveCamera(62, innerWidth / innerHeight, 0.1, 2200);
addEventListener('resize', () => { renderer.setSize(innerWidth, innerHeight, false); camera.aspect = innerWidth / innerHeight; camera.updateProjectionMatrix(); });

// sky dome: gradient + sun disc, colours from the time of day
const skyMat = new THREE.ShaderMaterial({
  side: THREE.BackSide, depthWrite: false, fog: false,
  uniforms: { top: { value: new THREE.Color() }, hor: { value: new THREE.Color() }, sunDir: { value: new THREE.Vector3() }, sunCol: { value: new THREE.Color() }, cloud: { value: 0.1 }, time: { value: 0 }, cloudCol: { value: new THREE.Color(1, 1, 1) }, flash: { value: 0 } },
  vertexShader: 'varying vec3 vD; void main(){ vD = normalize(position); gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.0); }',
  fragmentShader: `varying vec3 vD; uniform vec3 top, hor, sunDir, sunCol, cloudCol; uniform float cloud, time, flash;
    float hash(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
    float noise(vec2 p){ vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
      return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y); }
    float fbm(vec2 p){ float v = 0.0, a = 0.5; for (int i = 0; i < 5; i++) { v += a * noise(p); p = p * 2.03 + 17.0; a *= 0.5; } return v; }
    void main(){ vec3 d = normalize(vD); float h = max(d.y, 0.0); vec3 c = mix(hor, top, pow(h, 0.55));
      float s = max(dot(d, sunDir), 0.0); c += sunCol * (pow(s, 900.0) * 6.0 + pow(s, 12.0) * 0.35) * (1.0 - cloud * 0.85);
      // moving cloud layer: project onto a plane, fbm coverage thresholded by the weather's cloud amount
      if (d.y > 0.0) {
        vec2 uv = d.xz / (d.y + 0.12) * 1.6 + vec2(time * 0.012, time * 0.004);
        float n = fbm(uv);
        float cov = smoothstep(0.62 - cloud * 0.5, 0.92 - cloud * 0.42, n) * smoothstep(0.0, 0.18, d.y);
        vec3 cc = cloudCol * (0.75 + 0.35 * fbm(uv * 2.0 + 3.0)) + sunCol * pow(s, 6.0) * 0.4;
        c = mix(c, cc, cov * 0.92);
      }
      c += vec3(0.8, 0.85, 1.0) * flash;
      if (d.y < 0.0) c = hor * 0.8;
      gl_FragColor = vec4(pow(max(c, 0.0), vec3(2.2)) * 1.35, 1.0); }`,   // linear HDR for the post pipeline
});
const sky = new THREE.Mesh(new THREE.SphereGeometry(1800, 32, 16), skyMat);
scene.add(sky);
scene.fog = new THREE.Fog(0xbfd0e0, 120, 900);
const sun = new THREE.DirectionalLight(0xffffff, 2.5);
sun.castShadow = true;
sun.shadow.mapSize.set(2048, 2048);
Object.assign(sun.shadow.camera, { left: -70, right: 70, top: 70, bottom: -70, near: 1, far: 400 });
sun.shadow.bias = -0.0004; sun.shadow.normalBias = 0.03;
scene.add(sun, sun.target);
// real headlight beams: a fixed pool of spotlights (constant light count, no shader recompiles) given to the
// player's car and the nearest lit car each frame; every other car uses its baked light pool on the road
const headSpots = [0, 1, 2].map(() => { const s = new THREE.SpotLight(0xfff0dc, 0, 60, 0.5, 0.6, 1.5); scene.add(s, s.target); return s; });
const _ha = new THREE.Vector3();
function updateHeadSpots() {
  const cand = [];
  for (const c of traffic.cars) {
    if (!c.lamp || c.lamp.I[0] <= 0 || !c.root.visible) continue;
    const d = c.pos.distanceToSquared(camera.position);
    if (d < 90 * 90) cand.push([c === playerCar ? -1 : d, c]);
  }
  cand.sort((a, b) => a[0] - b[0]);
  // two beams for the player's car (left/right lamp), one for the nearest other car
  const list = [];
  for (const [, c] of cand) { if (c === playerCar) list.push([c, -1], [c, 1]); else list.push([c, 0]); if (list.length >= 3) break; }
  headSpots.forEach((s, i) => {
    const e = list[i];
    if (!e) { s.intensity = 0; return; }
    const [c, side] = e, f = c.forward(), lx = Math.cos(c.yaw), lz = -Math.sin(c.yaw);
    c.headAnchor(_ha);
    const sx = side ? side * c.lamp.front.x : 0;
    s.position.set(_ha.x + lx * sx, _ha.y, _ha.z + lz * sx);
    s.target.position.set(s.position.x + f.x * 22 + lx * sx * 0.6, 0, s.position.z + f.z * 22 + lz * sx * 0.6);
    s.intensity = (side ? 140 : 220) * (0.35 + 0.65 * world.nightK);
    s.angle = side ? 0.42 : 0.55;
  });
}
const hemi = new THREE.HemisphereLight(0xcfe3ff, 0x6a5a48, 0.45);
scene.add(hemi);
const pmrem = new THREE.PMREMGenerator(renderer);
const envMaps = {};
function loadEnv(name) {
  return new Promise(res => new THREE.TextureLoader().load(`assets/tex/ph_ibl_${name}.jpg`, t => {
    t.mapping = THREE.EquirectangularReflectionMapping; t.colorSpace = THREE.SRGBColorSpace;
    envMaps[name] = pmrem.fromEquirectangular(t).texture; res();
  }, undefined, () => res()));
}

// ---------------------------------------------------------------- world
const world = { scene, focus: new THREE.Vector3(), nightK: 0, wet: false, events: {}, time: 0 };
let city, traffic, player, playerCar = null, carfx = null, grass = null;
const peds = [];
const state = { upscale: saved.upscale || null, quality: Q.get('q') || saved.quality || 'high', outfit: saved.outfit || null, money: saved.money ?? 4200, health: 1, energy: 1, wanted: 0, hour: Q.get('hour') ? +Q.get('hour') : (saved.hour ?? 16.5), timeScale: 60, camYaw: 0, camPitch: 0.25, camDist: 4.6 };
const keys = {};
const input = { mx: 0, my: 0, run: false, jump: false, car: false, hand: false, fire: false };

function applyQuality(name) {
  const base = QUALITY[name] || QUALITY.high; state.quality = name;
  // individual settings override the preset
  const q = { ...base };
  if (SET.shadows !== 'auto') q.shadow = SET.shadows || 1024;
  if (SET.ao !== 'auto') q.ao = SET.ao;
  if (SET.bloom !== 'auto') q.bloom = SET.bloom;
  if (SET.msaa !== 'auto') q.msaa = SET.msaa;
  if (SET.resCap !== 'auto') q.pr = SET.resCap;
  q.far = base.far * SET.drawDist;
  sun.castShadow = SET.shadows !== 0;
  pixelRatio = Math.min(window.devicePixelRatio || 1, Q.get('pr') ? +Q.get('pr') : q.pr); renderer.setPixelRatio(pixelRatio);
  if (sun.shadow.mapSize.x !== q.shadow) { sun.shadow.mapSize.set(q.shadow, q.shadow); if (sun.shadow.map) { sun.shadow.map.dispose(); sun.shadow.map = null; } }
  Object.assign(sun.shadow.camera, { left: -q.shadowR, right: q.shadowR, top: q.shadowR, bottom: -q.shadowR }); sun.shadow.camera.updateProjectionMatrix();
  state.fogFar = q.far;
  weather?.setQuality(q.drops);
  post.configure({ scale: UPSCALE[state.upscale || q.up], bloom: q.bloom, msaa: q.msaa, ao: q.ao });
  carfx?.setQuality(SET.reflections ? name : 'medium');
  applyAniso(q.aniso);
  grass?.setCount(SET.grass === 'auto' ? q.grass : SET.grass);
  post.final.uniforms.vig.value = SET.vignette ? 1 : 0; post.final.uniforms.grain.value = SET.grain ? 1 : 0;
}
function toast(msg, t = 2.2) { const el = $('toast'); el.textContent = msg; el.style.opacity = 1; clearTimeout(toast.h); toast.h = setTimeout(() => el.style.opacity = 0, t * 1000); }

// ---------------------------------------------------------------- player controller (on foot)
const P = { pos: new THREE.Vector3(), yaw: 0, vy: 0, grounded: true, speed: 0 };

// ---------------------------------------------------------------- the three heroes (switch any time on foot or in a car)
// Each keeps their own place in the city, money, body (weight, muscle, hair growth) and clothes.
const HEROES = [
  { id: 'marco', name: 'Marco Reyes', bio: 'Street racer from Downtown, 30', color: '#ff3cac',
    look: { model: 'marco', skin: 0xb8876a, hair: 0x2a1a10, top: 0xf2efe8, bottom: 0x3a4250, bprint: 'ripped', shoes: 0xf2f2f2, sleeves: 'none', cap: 'back', capColor: 0x1d2329, chain: true, eye: 2, height: 1.83 },
    home: () => ({ x: 4 * PITCH + 38, z: 4 * PITCH + ROAD / 2 + 2.2, yaw: Math.PI / 2 }), money: 4200, body: { fat: 0.05, muscle: 0.95 } },   // muscular
  { id: 'dana', name: 'Dana Cole', bio: 'Getaway driver turned broker, 28', color: '#4ad8ff',
    look: { model: 'dana', female: true, skin: 0xe2b896, hair: 0x3a2214, top: 0xf1ead8, accent: 0x2f6b48, print: 'palm', bottom: 0x2f4262, shoes: 0xe8e4dc, sleeves: 'short', glasses: true, eye: 1, height: 1.71 },
    home: () => ({ x: 2 * PITCH + 38, z: 3 * PITCH + ROAD / 2 + 2.2, yaw: Math.PI / 2 }), money: 9800, body: { fat: 0.14, muscle: -0.45 } },  // ordinary, slim
  { id: 'theo', name: 'Theo Grant', bio: 'Ex-detective, Southside, 52', color: '#ffb347',
    look: { model: 'theo', skin: 0x6e4a36, hair: 0x151515, top: 0x6b1f24, accent: 0x15161a, print: 'check', bottom: 0x6f644e, shoes: 0x2a1c12, sleeves: 'long', eye: 0, height: 1.88 },
    home: () => ({ x: 6 * PITCH + 52, z: 9 * PITCH + ROAD / 2 + 2.2, yaw: -Math.PI / 2 }), money: 2600, body: { fat: 0.55, muscle: -0.25 } },  // heavy-set, not a gym body
];
const heroState = HEROES.map((h, i) => ({ ...(saved.heroes?.[i] || {}) }));
let heroIdx = saved.hero ?? 0;
const heroHumans = [];
function updateOnFoot(dt) {
  const mag = Math.min(1, Math.hypot(input.mx, input.my));
  const run = input.run && mag > 0.3 && body.wind > 0.02;
  const sprint = run && body.wind > 0.25 && mag > 0.85;
  const target = mag < 0.08 ? 0 : (sprint ? body.sprintSpeed : run ? body.runSpeed * 0.92 : (mag > 0.75 ? 3.4 * (1 - body.fat * 0.12) : 1.5));
  // inertia: build up speed gradually, stop a little quicker (heavier bodies accelerate slower)
  P.speed = damp(P.speed, target, target > P.speed ? 4.5 / (1 + body.fat * 0.6) : 7, dt);
  P.sprinting = sprint && P.speed > 5;
  if (mag > 0.08) {
    const want = state.camYaw + Math.atan2(input.mx, input.my);
    const d = angDiff(P.yaw, want);
    player.turnRate = d;
    P.yaw += d * Math.min(1, dt * 10);
  } else player.turnRate = 0;
  P.pos.x += Math.sin(P.yaw) * P.speed * dt; P.pos.z += Math.cos(P.yaw) * P.speed * dt;
  const r = city.grid.resolveCircle(P.pos.x, P.pos.z, 0.35, P.pos.y);
  P.pos.x = r.x; P.pos.z = r.z;
  // cars push the player
  for (const c of traffic.cars) {
    const dx = P.pos.x - c.pos.x, dz = P.pos.z - c.pos.z, d = Math.hypot(dx, dz), min = c.width / 2 + 0.35 + (c.length - c.width) * 0.3;
    if (d < min && d > 0.01) { P.pos.x += dx / d * (min - d); P.pos.z += dz / d * (min - d); }
  }
  const gy = city.groundY(P.pos.x, P.pos.z);
  const swim = city.isWater(P.pos.x, P.pos.z);
  if (input.jump && P.grounded && !swim && !salvage?.busy) { P.vy = body.jump; P.grounded = false; }
  P.swim = swim;
  P.vy -= 12 * dt; P.pos.y += P.vy * dt;
  const floor = swim ? WATER_Y + 0.05 + (P.pos.x > BEACH_X0 ? waveHeight(P.pos.x, P.pos.z, world.time, city.ocean.shoreX) : 0) : gy;
  if (P.pos.y <= floor) { P.pos.y = floor; P.vy = 0; P.grounded = true; }
  player.speed = P.speed;
  player.state = (salvage?.busy || P.busyT > 0) && P.grounded ? (P.busyAnim || 'crouch') : swim ? 'swim' : (!P.grounded ? (P.vy > 0 ? 'jump' : 'fall') : (P.speed < 0.2 ? 'idle' : (P.speed < 2.5 ? 'walk' : (P.speed < 5 ? 'run' : 'sprint'))));
  player.root.position.copy(P.pos);
  if (weapons && weapons.aimT > 0 && P.speed < 4) {   // aiming: turn to the aim direction, gun up
    P.yaw += angDiff(P.yaw, weapons.face) * Math.min(1, dt * 18);
    if (player.state !== 'jump' && player.state !== 'fall' && !(weapons.current in { fists: 1, knife: 1, bat: 1 })) player.state = 'aim';
    if (player.state === 'idle' || player.state === 'walk') { if (weapons.current in { fists: 1, knife: 1, bat: 1 } && player.actionT < 0.45) player.state = 'punch'; }
  }
  player.root.rotation.y = P.yaw;
}

function toggleCar() {
  if (playerCar) {   // exit to the left side
    const c = playerCar, l = new THREE.Vector3(Math.cos(c.yaw), 0, -Math.sin(c.yaw));
    P.pos.set(c.pos.x + l.x * (c.width / 2 + 0.7), c.pos.y, c.pos.z + l.z * (c.width / 2 + 0.7));
    P.yaw = c.yaw; c.driver = null; c.control(0, 0, true); c.keep = false;
    playerCar = null; player.root.visible = true; $('speedo').style.display = 'none';
    return;
  }
  const c = traffic.nearest(P.pos.x, P.pos.z, 5);
  if (!c) { toast('No vehicle nearby'); return; }
  if (c.dead) { toast('This vehicle is wrecked'); return; }
  if (c.ai) { traffic.release(c); toast('Vehicle stolen! ' + c.spec.name); state.wanted = Math.max(state.wanted, 1); }
  else toast(c.spec.name);
  c.driver = 'player'; c.keep = true; c.vel.copy(c.forward().multiplyScalar(c.speed || 0));
  playerCar = c; lastCar = c; player.root.visible = c.isBike; $('speedo').style.display = 'block';
  state.view = SET.carView;
}

function updateDriving(dt) {
  const c = playerCar;
  c.control(clamp(input.my + (input.gas ? 1 : 0) - (input.rev ? 1 : 0), -1, 1), clamp(-input.mx * SET.steerSens, -1, 1), input.hand);
  c.physics(dt);
  // hit pedestrians
  for (const p of peds) {
    if (p.down > 0) continue;
    const d = Math.hypot(p.h.root.position.x - c.pos.x, p.h.root.position.z - c.pos.z);
    if (d < c.width / 2 + 0.6 && Math.abs(c.speed) > 3) { p.down = 4; p.flee = 8; state.wanted = Math.max(state.wanted, 1); toast('Pedestrian hit!'); }
  }
  // collide with traffic cars: oriented boxes, contact point, spin, sparks
  for (const o of traffic.cars) {
    if (o === c || o.isBoat !== c.isBoat) continue;
    const imp = collideCars(c, o, carfx);
    if (imp > 0) {
      const nx = c.pos.x - o.pos.x, nz = c.pos.z - o.pos.z, nl = Math.hypot(nx, nz) || 1;
      if (o.ai && imp > 2) traffic.release(o);
      if (imp > 4) {
        const share = o.mass / (c.mass + o.mass);
        c.damage(imp * imp * 3.2 * share, nx / nl, nz / nl); o.damage(imp * imp * 3.2 * (1 - share), -nx / nl, -nz / nl);
        crashSound(imp, NL_VOL.sfx); state.shake = Math.min(1, (state.shake || 0) + imp / 16);
        if (SET.haptics) navigator.vibrate?.(Math.min(120, imp * 6));
      }
    }
  }
  c.sync(dt);
  P.pos.copy(c.pos); P.yaw = c.yaw;
  if (c.isBike) { player.state = 'ride'; player.root.position.set(c.pos.x, c.pos.y + c.height * 0.12, c.pos.z); player.root.rotation.set(0, c.yaw, 0); player.root.rotateZ(c.lean); }
  $('kmh').textContent = Math.round(Math.abs(c.speed) * (SET.units === 'mph' ? 2.237 : 3.6));
}

// ---------------------------------------------------------------- pedestrians (sidewalk graph walkers)
const crowdLooks = [
  { model: 'crowd_m1', skin: 0xd9a582, hair: 0x3a2a1c, top: 0x2f5d8a, bottom: 0x2b2f38, shoes: 0x222222, sleeves: 'short' },
  { model: 'crowd_m2', skin: 0x7a4a32, hair: 0x111111, top: 0xe8e2d6, bottom: 0x4b5563, shoes: 0xffffff, sleeves: 'short' },
  { model: 'crowd_m3', skin: 0xe2b28c, hair: 0x0e0e0e, top: 0x222222, bottom: 0x1d2a44, shoes: 0x333333, sleeves: 'long' },
  { model: 'crowd_f1', female: true, skin: 0xe8b996, hair: 0x6b4423, top: 0xc0392b, bottom: 0x1f2937, shoes: 0x111111, sleeves: 'none' },
  { model: 'crowd_f2', female: true, skin: 0x8d5a3b, hair: 0x1a1a1a, top: 0xf1c40f, bottom: 0xf5f5f5, shoes: 0xc49a6c, sleeves: 'short', shorts: true },
  { model: 'crowd_m1', skin: 0xc68f6a, hair: 0x2b1b10, top: 0x16a085, bottom: 0xc8b48a, shoes: 0x5a3d2b, sleeves: 'short', shorts: true },
  { model: 'crowd_f1', female: true, skin: 0xf0c9a8, hair: 0xd8b26a, top: 0x8e44ad, bottom: 0x2d3e50, shoes: 0xeeeeee, sleeves: 'short' },
];
const prng = new Rng(99);
const SKIN_TONES = [0xf1d0b5, 0xe8b996, 0xd9a582, 0xc68f6a, 0xb07a55, 0x8d5a3b, 0x6b4129, 0x4d2e1c];
const HAIR_COLS = [0x0e0e0e, 0x1a1410, 0x2b1b10, 0x3a2a1c, 0x5a3d26, 0x8a6a42, 0xc8a46a, 0x9a9a9a];
const TOP_COLS = [0xf2f0ea, 0x1d1f22, 0x2f3a4a, 0x6b7b8c, 0x8a1c24, 0x2d4a3a, 0xc9b79a, 0x24365e, 0xd8d0c0, 0x5a4636, 0xe8e2d6, 0x3b3b3b, 0x7a2f4a, 0x9fb3c8];
const BOTTOM_COLS = [0x1d2a44, 0x2b2f38, 0x3a4250, 0x1a1a1a, 0xc8b48a, 0x6d6252, 0x4b5563, 0x2a3c5a];
const SHOE_COLS = [0x111111, 0xf2f2f2, 0x3b2a1e, 0x5a3d2b, 0x2a2a2a, 0x8a8a8a];
async function spawnPed(near) {
  const wn = city.walkNodes;
  let n = null;
  for (let t = 0; t < 40; t++) { const c = wn[prng.int(0, wn.length - 1)]; const d = Math.hypot(c.x - near.x, c.z - near.z); if (d > 8 && d < 110) { n = c; break; } }
  if (!n) return;
  const look = { ...prng.pick(crowdLooks) };
  // natural variety: skin tone, everyday clothing colours, build and height
  look.skin = prng.pick(SKIN_TONES); look.hair = prng.pick(HAIR_COLS);
  look.top = prng.pick(TOP_COLS); look.bottom = prng.pick(BOTTOM_COLS); look.shoes = prng.pick(SHOE_COLS);
  if (!look.swim && prng.next() < 0.35) { const o = prng.pick(OUTFITS)[2]; if (!o.addon) for (const k of OUTFIT_KEYS) if (o[k] !== undefined) look[k] = o[k]; }
  const h = await Human.create(look);
  const r = prng.next();
  const r2 = prng.next();   // most people are ordinary; a few are heavy, a few are gym-built
  h.setBody({ fat: r < 0.25 ? prng.range(0.4, 0.9) : prng.range(0.05, 0.35), muscle: r2 < 0.15 ? prng.range(0.5, 0.95) : prng.range(-0.85, 0.1), hair: prng.range(0.6, 1.4), beard: look.female ? 0 : prng.range(0, 1) });
  h.root.scale.setScalar(prng.range(0.94, 1.06));
  const idx = wn.indexOf(n);
  h.root.position.set(n.x + prng.range(-1, 1), 0.15, n.z + prng.range(-1, 1));
  scene.add(h.root);
  peds.push({ h, at: idx, to: wn[idx].links[0]?.to ?? idx, speed: prng.range(1.1, 1.6), down: 0, flee: 0, wait: 0 });
}
function updatePeds(dt) {
  const wn = city.walkNodes;
  for (const p of peds) {
    const h = p.h, pos = h.root.position;
    const dcam = pos.distanceTo(camera.position);
    h.lod = dcam < 25 ? 0 : (dcam < 60 ? 1 : 2);
    h.root.visible = dcam < 140;
    if (p.down > 0) { p.down -= dt; h.knock = Math.min(1, h.knock + dt * 4); h.state = 'idle'; h.update(dt, camera); if (p.down <= 0) h.knock = 0; continue; }
    h.knock = Math.max(0, h.knock - dt * 2);
    const tgt = wn[p.to];
    const dx = tgt.x - pos.x, dz = tgt.z - pos.z, d = Math.hypot(dx, dz);
    if (p.wait > 0) { p.wait -= dt; h.state = 'idle'; h.speed = 0; }
    else if (d < 0.6) {
      p.at = p.to; const L = wn[p.at].links; const pick = L[prng.int(0, L.length - 1)];
      // wait for the walk signal before crossing
      if (pick.cross) { const st = traffic.sig[pick.cross]; if (st !== 2) p.wait = 1.5; }
      p.to = pick.to;
    } else {
      const sp = p.flee > 0 ? 4.5 : p.speed; p.flee -= dt;
      const yaw = Math.atan2(dx, dz);
      h.turnRate = angDiff(h.root.rotation.y, yaw);
      h.root.rotation.y += h.turnRate * Math.min(1, dt * 6);
      pos.x += Math.sin(h.root.rotation.y) * sp * dt; pos.z += Math.cos(h.root.rotation.y) * sp * dt;
      pos.y = city.groundY(pos.x, pos.z);
      h.speed = sp; h.state = sp > 3 ? 'run' : 'walk';
    }
    h.update(dt, camera);
  }
}

// ---------------------------------------------------------------- time of day, weather
function updateSky(dt) {
  state.hour = (state.hour + dt * state.timeScale / 3600) % 24;
  const t = state.hour;
  const sunAng = (t - 6) / 12 * Math.PI;           // 6h rise, 18h set
  const elev = Math.sin(sunAng);
  const dir = new THREE.Vector3(Math.cos(sunAng) * 0.8, Math.max(elev, -0.3), 0.45).normalize();
  const day = clamp(elev * 3 + 0.2, 0, 1), golden = clamp(1 - Math.abs(elev) * 4, 0, 1) * (elev > -0.1 ? 1 : 0);
  world.nightK = clamp(0.35 - elev * 3, 0, 1);
  const top = new THREE.Color(0x0a1022).lerp(new THREE.Color(0x3d7fd6), day);
  const hor = new THREE.Color(0x141826).lerp(new THREE.Color(0xc5d8ea), day).lerp(new THREE.Color(0xf2a06a), golden * 0.7);
  skyMat.uniforms.top.value.copy(top); skyMat.uniforms.hor.value.copy(hor);
  skyMat.uniforms.sunDir.value.copy(dir);
  skyMat.uniforms.sunCol.value.setRGB(1, 0.85 - golden * 0.3, 0.6 - golden * 0.35).multiplyScalar(day > 0 ? 1 : 0);
  // weather: overcast greys out the sky and dims the sun; fog closes in; lightning flashes light the scene
  const W = weather, cl = W ? W.cloud : 0.1, fogK = W ? Math.max(W.fog, W.rain * 0.6) : 0, fl = W ? W.flash : 0;
  world.fogK = fogK;
  const grey = new THREE.Color(0x8a9099).multiplyScalar(0.25 + 0.75 * day);
  top.lerp(grey, cl * 0.75); hor.lerp(grey.clone().multiplyScalar(1.1), cl * 0.6);
  skyMat.uniforms.top.value.copy(top); skyMat.uniforms.hor.value.copy(hor);
  skyMat.uniforms.cloud.value = cl; skyMat.uniforms.time.value = world.time; skyMat.uniforms.flash.value = fl;
  skyMat.uniforms.cloudCol.value.setRGB(1, 0.97, 0.94).lerp(new THREE.Color(0x5a6068), clamp((cl - 0.5) * 1.6, 0, 1)).multiplyScalar(0.12 + 0.88 * day).lerp(new THREE.Color(0xf0a070), golden * 0.4 * (1 - cl));
  scene.fog.color.copy(hor);
  scene.fog.near = lerp(120, 12, fogK); scene.fog.far = lerp(state.fogFar || 900, 140, fogK);
  sun.color.setRGB(1, 0.92 - golden * 0.35, 0.82 - golden * 0.5);
  sun.intensity = 3.0 * clamp(elev * 4, 0, 1) * (1 - cl * 0.72);
  hemi.intensity = 0.15 + 0.4 * day + fl * 2.5;
  hemi.color.copy(top).lerp(new THREE.Color(0xffffff), 0.4);
  renderer.toneMappingExposure = 0.95 - world.nightK * 0.35;
  hemi.color.lerp(new THREE.Color(0x1a2850), world.nightK * 0.8);
  const env = world.nightK > 0.6 ? envMaps.night : (golden > 0.5 ? envMaps.sunset || envMaps.golden : envMaps.day);
  if (env && scene.environment !== env) scene.environment = env;
  scene.environmentIntensity = 0.25 + 0.75 * day;
  const f = world.focus;
  sun.position.set(f.x + dir.x * 150, dir.y * 150, f.z + dir.z * 150);
  sun.target.position.copy(f);
  city.setNight(world.nightK);
  city.waterNormal.offset.x += dt * 0.004; city.waterNormal.offset.y += dt * 0.002;
  const hh = Math.floor(t), mm = Math.floor((t - hh) * 60);
  $('clock').textContent = `${String(hh).padStart(2, '0')}:${String(mm).padStart(2, '0')}`;
}

// from inside the cabin the glass is seen against a dark interior: much weaker reflections, clearer view
function setGlassView(inside) { const g = glassMaterial(); g.envMapIntensity = inside ? 0.25 : 2.2; g.opacity = inside ? 0.3 : 0.74; }
function toggleView() { state.view = state.view === 'cockpit' ? 'chase' : 'cockpit'; toast(state.view === 'cockpit' ? 'Cockpit view' : 'Chase view'); }
// ---------------------------------------------------------------- camera
function updateCamera(dt) {
  if (window.__camHold) { window.__camHold(camera); return; }   // test / photo-mode hook
  const tgt = new THREE.Vector3();
  let dist = state.camDist, h = 1.55;
  // cockpit view: the driver's eyes, looking out through the windscreen (drag to look around)
  const cab = playerCar && playerCar.cabin;
  for (const c of traffic.cars) if (c.cockpit && c !== playerCar) c.cockpit = false;
  if (playerCar) playerCar.cockpit = state.view === 'cockpit' && !!cab;
  if (playerCar && playerCar.cockpit) {
    const e = cab.userData.eye; playerCar.root.updateMatrixWorld(true);
    const eye = playerCar.model.localToWorld(new THREE.Vector3(e.x, e.y, e.z));
    if (!camDrag && SET.autoCam) state.camYaw = damp(state.camYaw, playerCar.yaw, 4, dt);
    const look = clamp(angDiff(state.camYaw, playerCar.yaw), -1.8, 1.8), yw = playerCar.yaw + look;
    camera.position.copy(eye);
    setGlassView(true);
    camera.lookAt(eye.x + Math.sin(yw) * 10, eye.y - 0.75 + playerCar.pitch * 4, eye.z + Math.cos(yw) * 10);
    if (camera.fov !== SET.fovCockpit) { camera.fov = SET.fovCockpit; camera.updateProjectionMatrix(); }
    sky.position.copy(camera.position); world.focus.copy(playerCar.pos);
    return;
  }
  if (camera.fov !== SET.fov) { camera.fov = SET.fov; camera.updateProjectionMatrix(); }
  setGlassView(false);
  if (playerCar) {
    dist = playerCar.length * 1.25 + 2.2; h = playerCar.height * 0.9 + 0.6;
    if (!camDrag && SET.autoCam) state.camYaw = damp(state.camYaw, playerCar.yaw + (playerCar.speed < -1 ? Math.PI : 0), 3, dt);
    tgt.copy(playerCar.pos).add(new THREE.Vector3(0, h, 0));
  } else {
    tgt.copy(P.pos).add(new THREE.Vector3(0, h, 0));
  }
  const cp = Math.cos(state.camPitch), sp = Math.sin(state.camPitch);
  const want = new THREE.Vector3(tgt.x - Math.sin(state.camYaw) * cp * dist, tgt.y + sp * dist, tgt.z - Math.cos(state.camYaw) * cp * dist);
  // keep the camera out of buildings
  const r = city.grid.resolveCircle(want.x, want.z, 0.3, want.y - 1);
  want.x = r.x; want.z = r.z;
  want.y = Math.max(want.y, city.groundY(want.x, want.z) + 0.4);
  camera.position.lerp(want, 1 - Math.exp(-dt * 12));
  camera.lookAt(tgt);
  if (state.shake > 0.01 && SET.shake) { const k = state.shake * 0.25; camera.position.x += (Math.random() - 0.5) * k; camera.position.y += (Math.random() - 0.5) * k; camera.rotation.z += (Math.random() - 0.5) * k * 0.2; }
  state.shake = (state.shake || 0) * Math.exp(-dt * 5);
  sky.position.copy(camera.position);   // the dome follows the camera (never clipped by the far plane)
  world.focus.copy(tgt);
}

// ---------------------------------------------------------------- minimap
const mini = $('mini').getContext('2d');
function drawMinimap() {
  const g = mini, W = 300, s = 0.9, px = P.pos.x, pz = P.pos.z;
  g.save(); g.fillStyle = '#2f3a2c'; g.fillRect(0, 0, W, W);
  g.translate(W / 2, W / 2); g.rotate(-(Math.PI - state.camYaw)); g.scale(s, s); g.translate(-px, -pz);
  g.fillStyle = '#1d4f66'; g.fillRect(SIZE + 90, -2000, 3000, 6000);
  g.fillRect(-60, 7 * PITCH + ROAD / 2, SIZE + 200, PITCH - ROAD);
  g.fillStyle = '#d8c48a'; g.fillRect(SIZE + ROAD / 2, -2000, 82, 6000);
  g.strokeStyle = '#8b8f96'; g.lineWidth = ROAD;
  g.beginPath();
  for (let k = 0; k <= N; k++) { g.moveTo(k * PITCH, -8); g.lineTo(k * PITCH, SIZE + 8); g.moveTo(-8, k * PITCH); g.lineTo(SIZE + 8, k * PITCH); }
  g.stroke();
  for (const p of city.pois) { g.fillStyle = p.color; g.beginPath(); g.arc(p.x, p.z, 7, 0, 7); g.fill(); }
  g.fillStyle = '#b5651d'; g.fillRect(-48, 8 * PITCH + 10, 34, 156);
  for (const ws of SHOPS) if (ws.center) {             // workshops: spanner badge
    g.fillStyle = '#111'; g.beginPath(); g.arc(ws.center.x, ws.center.z, 12, 0, 7); g.fill();
    g.strokeStyle = '#ffb020'; g.lineWidth = 4; g.beginPath(); g.moveTo(ws.center.x - 6, ws.center.z + 6); g.lineTo(ws.center.x + 6, ws.center.z - 6); g.stroke();
    g.beginPath(); g.arc(ws.center.x + 6, ws.center.z - 6, 4, 0, 7); g.stroke();
  }
  races?.drawMinimap(g);
  crime?.drawMinimap(g);
  g.fillStyle = '#ffcc00';
  for (const c of traffic.cars) if (c !== playerCar) g.fillRect(c.pos.x - 1.5, c.pos.z - 1.5, 3, 3);
  g.restore();
  g.fillStyle = '#fff'; g.beginPath(); g.moveTo(W / 2, W / 2 - 12); g.lineTo(W / 2 - 8, W / 2 + 8); g.lineTo(W / 2 + 8, W / 2 + 8); g.fill();
}

// ---------------------------------------------------------------- input: touch + keyboard
let camDrag = null;
const stick = $('stick'), knob = $('knob');
const isTouch = 'ontouchstart' in window || Q.get('touch');
// Two layouts. Spread (default): the thumbs never cover each other: movement on the left, actions fanned around
// the right thumb, rarely used buttons (car, weapon wheel) up top, the map moves to the top-left corner; in a car
// the right side turns into GAS and BRAKE/REVERSE pedals. Classic: the original cluster in the bottom-right corner.
const BTN = [];
function layoutButtons() {
  const C = $('controls');
  for (const b of BTN) b.remove(); BTN.length = 0;
  const spread = SET.layout === 'spread';
  document.body.classList.toggle('layout-spread', spread && !!isTouch);
  document.documentElement.style.setProperty('--bs', SET.btnSize); document.documentElement.style.setProperty('--bo', SET.btnOpacity);
  const add = (label, pos, mode, onDown, onUp, cls = '') => {
    const b = document.createElement('div'); b.className = 'btn ' + cls; b.textContent = label; b.dataset.mode = mode;
    for (const [k, v] of Object.entries(pos)) b.style[k] = typeof v === 'number' ? (k === 'left' || k === 'right' ? `calc(${v}px + env(safe-area-inset-${k}))` : v + 'px') : v;
    b.addEventListener('touchstart', e => { e.preventDefault(); e.stopPropagation(); b.classList.add('on'); if (SET.haptics) navigator.vibrate?.(8); onDown && onDown(); }, { passive: false });
    b.addEventListener('touchend', e => { e.preventDefault(); b.classList.remove('on'); onUp && onUp(); }, { passive: false });
    b.addEventListener('touchcancel', () => { b.classList.remove('on'); onUp && onUp(); });
    C.appendChild(b); BTN.push(b); return b;
  };
  if (spread) {
    add('RUN', { left: 190, bottom: 46 }, 'foot', () => input.run = true, () => input.run = false);
    add('JUMP', { right: 28, bottom: 36 }, 'foot', () => input.jump = true, () => input.jump = false);
    add('FIRE', { right: 112, bottom: 70 }, 'foot', () => input.fire = true, () => input.fire = false, 'big').style.background = 'rgba(200,40,40,.55)';
    add('WPN', { right: 28, top: 'calc(50% - 20px)' }, 'foot', () => weapons.toggleWheel());
    add('CAR', { right: 28, top: 124 }, 'any', () => toggleCar());
    if (SET.pedals) {
      add('GAS', { right: 28, bottom: 30 }, 'car', () => input.gas = true, () => input.gas = false, 'pedal').style.background = 'rgba(40,170,80,.5)';
      add('BRK', { right: 100, bottom: 30 }, 'car', () => input.rev = true, () => input.rev = false, 'pedal').style.background = 'rgba(200,60,40,.5)';
    }
    add('HAND', { right: SET.pedals ? 172 : 28, bottom: SET.pedals ? 40 : 36 }, 'car', () => input.hand = true, () => input.hand = false);
    add('HORN', { right: 100, top: 124 }, 'car', () => honk());
  } else {
    add('RUN', { right: 24, bottom: 104 }, 'foot', () => input.run = true, () => input.run = false);
    add('JUMP', { right: 98, bottom: 30 }, 'foot', () => input.jump = true, () => input.jump = false);
    add('CAR', { right: 24, bottom: 30 }, 'any', () => toggleCar());
    add('BRAKE', { right: 172, bottom: 30 }, 'any', () => input.hand = true, () => input.hand = false);
    add('FIRE', { right: 24, bottom: 178 }, 'foot', () => input.fire = true, () => input.fire = false).style.background = 'rgba(200,40,40,.55)';
    add('WPN', { right: 98, bottom: 104 }, 'foot', () => weapons.toggleWheel());
  }
  syncButtons(true);
}
let btnMode = null;
function syncButtons(force) {
  const m = playerCar ? 'car' : 'foot';
  if (m === btnMode && !force) return; btnMode = m;
  for (const b of BTN) b.classList.toggle('hide', !(b.dataset.mode === 'any' || b.dataset.mode === m || (SET.layout !== 'spread' && b.dataset.mode !== 'car')));
}
// horn: a short two-tone synth beep
let hornCtx = null;
function honk() {
  try {
    const a = hornCtx || (hornCtx = new (window.AudioContext || window.webkitAudioContext)());
    const g = a.createGain(); g.gain.setValueAtTime(0.25 * NL_VOL.sfx + 0.0001, a.currentTime); g.gain.exponentialRampToValueAtTime(0.001, a.currentTime + 0.5); g.connect(a.destination);
    for (const f of [392, 494]) { const o = a.createOscillator(); o.type = 'square'; o.frequency.value = f; o.connect(g); o.start(); o.stop(a.currentTime + 0.5); }
    for (const p of peds) if (p.h.root.position.distanceTo(playerCar.pos) < 12) p.scared = 2;
  } catch (e) {}
}
function makeButtons() {
  if (!isTouch) return;
  stick.style.display = 'block';
  layoutButtons();
  let sid = null;
  stick.addEventListener('touchstart', e => { e.preventDefault(); sid = e.changedTouches[0].identifier; }, { passive: false });
  addEventListener('touchmove', e => {
    for (const t of e.changedTouches) {
      if (t.identifier === sid) {
        const r = stick.getBoundingClientRect(), dx = (t.clientX - r.left - r.width / 2) / 50, dy = (t.clientY - r.top - r.height / 2) / 50;
        const m = Math.min(1, Math.hypot(dx, dy)), a = Math.atan2(dy, dx);
        input.mx = Math.cos(a) * m; input.my = -Math.sin(a) * m;
        knob.style.left = (40 + input.mx * 40) + 'px'; knob.style.top = (40 - input.my * 40) + 'px';
      } else if (camDrag && t.identifier === camDrag.id) {
        state.camYaw -= (t.clientX - camDrag.x) * 0.006 * SET.camSens; state.camPitch = clamp(state.camPitch + (t.clientY - camDrag.y) * 0.004 * SET.camSens * (SET.invertY ? -1 : 1), -0.2, 1.1);
        camDrag.x = t.clientX; camDrag.y = t.clientY;
      }
    }
  }, { passive: false });
  addEventListener('touchend', e => {
    for (const t of e.changedTouches) {
      if (t.identifier === sid) { sid = null; input.mx = input.my = 0; knob.style.left = knob.style.top = '40px'; }
      if (camDrag && t.identifier === camDrag.id) camDrag = null;
    }
  });
  canvas.addEventListener('touchstart', e => { const t = e.changedTouches[0]; if (t.clientX > innerWidth * 0.35) camDrag = { id: t.identifier, x: t.clientX, y: t.clientY }; }, { passive: true });
}
addEventListener('keydown', e => { keys[e.code] = true; if (e.code === 'KeyF') toggleCar(); if (e.code === 'KeyQ') weapons.toggleWheel(); if (e.code === 'KeyR') ui.use(); if (e.code === 'KeyV') toggleView(); if (e.code === 'KeyH') heroMenu(); if (e.code === 'Digit1' || e.code === 'Digit2' || e.code === 'Digit3') { if (!ui.menuOpen) switchHero(+e.code.slice(5) - 1); } if (e.code === 'Escape' || e.code === 'KeyP') openSettings(); });
addEventListener('keyup', e => keys[e.code] = false);
let mouseFire = false;
canvas.addEventListener('mousedown', e => { if (e.button === 2 || e.shiftKey) mouseFire = true; else camDrag = { id: 'm', x: e.clientX, y: e.clientY }; });
addEventListener('mouseup', () => mouseFire = false);
addEventListener('mouseup', () => camDrag = null);
addEventListener('mousemove', e => { if (camDrag && camDrag.id === 'm') { state.camYaw -= (e.clientX - camDrag.x) * 0.005 * SET.camSens; state.camPitch = clamp(state.camPitch + (e.clientY - camDrag.y) * 0.004 * SET.camSens * (SET.invertY ? -1 : 1), -0.2, 1.1); camDrag.x = e.clientX; camDrag.y = e.clientY; } });
function readKeys() {
  if (isTouch) return;
  input.mx = (keys.KeyD ? 1 : 0) - (keys.KeyA ? 1 : 0);
  input.my = (keys.KeyW ? 1 : 0) - (keys.KeyS ? 1 : 0);
  input.run = !!keys.ShiftLeft; input.jump = !!keys.Space; input.hand = !!keys.Space; input.fire = !!keys.KeyE || mouseFire;
}

// ---------------------------------------------------------------- HUD
function updateHud() {
  $('money').textContent = fmtMoney(state.money);
  $('stars').textContent = '★'.repeat(state.wanted) + '☆'.repeat(Math.max(0, 5 - state.wanted)).replace(/☆/g, state.wanted ? '☆' : '');
  $('street').textContent = city.streetAt(P.pos.x, P.pos.z);
  $('district').textContent = city.districtAt(P.pos.x, P.pos.z);
  $('hp').style.width = (state.health * 100) + '%'; $('en').style.width = ((1 - body.hunger) * 100) + '%'; $('wind').style.width = (body.wind * 100) + '%';
  $('bodyhud').textContent = `${body.label()} · ${body.hunger > 0.7 ? 'Hungry' : 'Fed'} · ${weatherLabel()}`;
}

// ---------------------------------------------------------------- interactions: shops, food, barber, gym, races, scrapyard
const GYM = { x: BEACH_X0 + 22, z: 4 * PITCH + 52 };
function buildGym() {
  const metal = new THREE.MeshStandardMaterial({ color: 0x9aa0a6, metalness: 0.8, roughness: 0.35 }), pad = new THREE.MeshStandardMaterial({ color: 0x1b1b1b, roughness: 0.8 });
  const g = new THREE.Group(); g.position.set(GYM.x, 0, GYM.z);
  const box = (w, h, d, x, y, z, m) => { const b = new THREE.Mesh(new THREE.BoxGeometry(w, h, d), m); b.position.set(x, y, z); b.castShadow = true; g.add(b); return b; };
  const bar = (len, x, y, z, rx, rz) => { const b = new THREE.Mesh(new THREE.CylinderGeometry(0.03, 0.03, len, 8), metal); b.position.set(x, y, z); b.rotation.set(rx || 0, 0, rz || 0); b.castShadow = true; g.add(b); return b; };
  // bench press
  box(0.32, 0.08, 1.3, 0, 0.45, 0, pad); bar(0.45, 0, 0.22, 0.5); bar(0.45, 0, 0.22, -0.5); bar(1.1, -0.45, 0.55, -0.45); bar(1.1, 0.45, 0.55, -0.45);
  bar(1.9, 0, 1.05, -0.45, 0, Math.PI / 2);
  for (const sx of [-0.75, 0.75]) { const pl = new THREE.Mesh(new THREE.CylinderGeometry(0.22, 0.22, 0.06, 20), pad); pl.rotation.z = Math.PI / 2; pl.position.set(sx, 1.05, -0.45); g.add(pl); }
  // pull-up frame
  bar(2.4, 2.2, 1.2, 0); bar(2.4, 3.6, 1.2, 0); bar(1.4, 2.9, 2.4, 0, 0, Math.PI / 2);
  // rubber floor
  const fl = new THREE.Mesh(new THREE.PlaneGeometry(7, 4), new THREE.MeshStandardMaterial({ color: 0x2a2f2a, roughness: 1 })); fl.rotation.x = -Math.PI / 2; fl.position.set(1.6, 0.02, 0); fl.receiveShadow = true; g.add(fl);
  scene.add(g);
}
// clothing catalogue: original Miami streetwear (prints are drawn in human.js)
const OUTFITS = [
  ['Classic white tank + jeans', 60, { top: 0xf2efe8, bottom: 0x3a4250, sleeves: 'none' }],
  ['Hibiscus resort shirt + chinos', 160, { top: 0x1d6f8a, accent: 0xff5a7a, print: 'floral', bottom: 0xc9b48c, sleeves: 'short' }],
  ['Sunset hibiscus shirt + white shorts', 175, { top: 0xf2e1c4, accent: 0xe8462e, print: 'floral', bottom: 0xf0eee8, sleeves: 'short', shorts: true }],
  ['Palm leaf shirt + linen trousers', 180, { top: 0xf1ead8, accent: 0x2f6b48, print: 'palm', bottom: 0xd8cdb4, sleeves: 'short' }],
  ['Midnight palms shirt', 190, { top: 0x14181f, accent: 0x2e8a6a, print: 'palm', bottom: 0x1e2128, sleeves: 'short', glasses: true }],
  ['Breton stripe tee + navy shorts', 95, { top: 0xf4f2ec, accent: 0x1f2c4a, print: 'stripes', bottom: 0x1f2c4a, sleeves: 'short', shorts: true }],
  ['Flannel shirt + work jeans', 130, { top: 0x7a1e22, accent: 0x111111, print: 'check', bottom: 0x2b3a55, bprint: 'ripped', sleeves: 'long' }],
  ['Camo cargo set', 150, { top: 0x2b2d28, sleeves: 'short', bottom: 0x5a5a40, baccent: 0x7a7550, bprint: 'camo', cap: 'back', capColor: 0x3b3d32 }],
  ['Tie-dye tee + cut-offs', 110, { top: 0xff4fa3, accent: 0x4ad8ff, print: 'tiedye', bottom: 0x4a6a96, bprint: 'ripped', shorts: true, sleeves: 'short' }],
  ['Synthwave tee + black jeans', 120, { top: 0x2a1048, accent: 0xff3cac, print: 'synth', bottom: 0x15161a, sleeves: 'short', chain: true }],
  ['Track suit (red)', 140, { top: 0xb0182a, accent: 0xf2f2f2, print: 'sport', bottom: 0xb0182a, baccent: 0xf2f2f2, bprint: 'sport', sleeves: 'long' }],
  ['Track suit (black)', 140, { top: 0x18191c, accent: 0xff3cac, print: 'sport', bottom: 0x18191c, baccent: 0xff3cac, bprint: 'sport', sleeves: 'long' }],
  ['Ripped denim + black tee', 105, { top: 0x1a1b1e, bottom: 0x5b7aa6, bprint: 'ripped', sleeves: 'short', chain: true }],
  ['Linen shirt + chinos', 140, { top: 0xe9e3d3, bottom: 0x2b2f38, sleeves: 'long' }],
  ['Red hoodie', 120, { top: 0xa3222a, bottom: 0x23262c, sleeves: 'long' }],
  ['Navy polo + shorts', 95, { top: 0x23365a, bottom: 0xc8b48a, sleeves: 'short', shorts: true }],
  ['Beach: tank + swim shorts', 70, { top: 0xf8f8f4, bottom: 0x1d8fbf, baccent: 0xffd34a, bprint: 'floral', shorts: true, sleeves: 'none', glasses: true }],
  ['Gym wear', 70, { top: 0x2a2a2a, bottom: 0x2a2a2a, sleeves: 'none', shorts: true }],
  ['Night out: black shirt + gold chain', 210, { top: 0x0f0f11, bottom: 0x1b1c20, sleeves: 'long', chain: true }],
  ['Street cap + sunglasses (add-on)', 45, { cap: 'back', capColor: 0x1d2329, glasses: true, addon: true }],
];
const OUTFIT_KEYS = ['top', 'bottom', 'sleeves', 'shorts', 'print', 'accent', 'bprint', 'baccent', 'cap', 'capColor', 'glasses', 'chain'];
function snapshotHeroes() {
  return heroState.map((h, i) => {
    const cur = i === heroIdx;
    return { pos: cur ? (playerCar ? h.pos || null : { x: P.pos.x, z: P.pos.z, yaw: P.yaw }) : h.pos || null, money: cur ? state.money : h.money ?? HEROES[i].money,
      body: cur ? body?.toJSON() : h.bodyObj ? h.bodyObj.toJSON() : h.body, look: heroHumans[i] ? Object.fromEntries(OUTFIT_KEYS.map(k => [k, heroHumans[i].look[k]]).filter(e => e[1] !== undefined)) : h.look };
  });
}
function heroMenu() {
  if (ui.menuOpen) { ui.closeMenu(); return; }
  const snap = snapshotHeroes();
  ui.openMenu('Switch hero', 'each hero keeps their own place, money, body and clothes', HEROES.map((h, i) => {
    const pos = i === heroIdx ? P.pos : snap[i].pos || h.home();
    return { label: `${i === heroIdx ? '● ' : ''}${h.name}`, sub: `${h.bio} · ${city.districtAt(pos.x, pos.z)}`, right: fmtMoney(snap[i].money), disabled: i === heroIdx,
      onClick: (close) => { close(); switchHero(i); } };
  }));
}
let switching = false;
async function switchHero(i) {
  if (switching || i === heroIdx) return;
  if (races.active || P.busyT > 0 || salvage.busy) { toast('Finish what you are doing first'); return; }
  switching = true;
  const fade = $('fade'); fade.style.opacity = 1;
  // store the current hero where they stand (a hero in a car leaves it parked there)
  if (playerCar) toggleCar();
  const cur = heroState[heroIdx];
  cur.pos = { x: P.pos.x, z: P.pos.z, yaw: P.yaw }; cur.money = state.money; cur.bodyObj = body;
  await new Promise(r => setTimeout(r, 380));
  try {
    const H = HEROES[i], st = heroState[i];
    if (!heroHumans[i]) heroHumans[i] = await Human.create({ ...H.look, ...(st.look || {}) });
    scene.remove(player.root);
    player = heroHumans[i]; scene.add(player.root); player.root.visible = true;
    weapons.player = player; weapons.attachTo(player); for (const o of [salvage, races, workshop]) if (o?.ctx) o.ctx.player = player;
    body = st.bodyObj || (st.bodyObj = new Body(st.body || H.body)); body.dirty = true; body.apply(player);
    heroIdx = i;
    const pos = st.pos || H.home();
    P.pos.set(pos.x, city.groundY(pos.x, pos.z) + 0.15, pos.z); P.yaw = pos.yaw ?? 0; P.vy = 0; P.speed = 0;
    state.money = st.money ?? H.money; state.camYaw = P.yaw; state.wanted = 0;
    player.root.position.copy(P.pos); world.focus.copy(P.pos);
    for (const c of traffic.cars) if (!c.keep && c.pos.distanceTo(P.pos) > 260) { /* traffic re-populates around the new hero on its own */ }
    updateHud(); saveGame(false);
    ui.big(H.name.split(' ')[0].toUpperCase(), 1300, H.color);
  } catch (e) { console.error(e); toast('Could not switch hero'); }
  setTimeout(() => { fade.style.opacity = 0; switching = false; }, 120);
}
function busy(secs, anim, label, done) { P.busyT = secs; P.busyAnim = anim; ui.progress(label, secs, done); }
function foodMenu(poi) {
  const items = MENUS[poi.type].map(([name, price, kcal]) => ({ label: name, sub: `${kcal} kcal`, right: fmtMoney(price), disabled: state.money < price,
    onClick: (close) => { close(); state.money -= price; busy(3, 'eat', 'Eating…', () => { toast(body.eat(kcal)); saveGame(false); }); } }));
  ui.openMenu(poi.name, `Hunger ${Math.round(body.hunger * 100)}% · ${body.label()}`, items);
}
function barberMenu(poi) {
  const opt = [['Trim hair', 'trim', 30], ['Buzz cut', 'buzz', 25], ['Clean shave', 'shave', 20], ['Beard trim', 'beardtrim', 15]];
  ui.openMenu(poi.name, `Hair length ${body.hair.toFixed(1)} · stubble ${Math.round(body.beard * 100)}% (both keep growing day by day)`,
    opt.map(([l, k, price]) => ({ label: l, right: fmtMoney(price), disabled: state.money < price, onClick: (close) => { close(); state.money -= price; busy(2.5, 'sit', 'At the barber…', () => { body.haircut(k); toast('Fresh look'); saveGame(false); }); } })));
}
function clothesMenu(poi) {
  ui.openMenu(poi.name, `Outfits · ${OUTFITS.length} pieces`, OUTFITS.map(([l, price, o]) => ({ label: l, sub: [o.print || o.bprint ? 'printed' : '', o.shorts ? 'shorts' : '', o.glasses ? 'sunglasses' : '', o.chain ? 'chain' : '', o.cap ? 'cap' : ''].filter(Boolean).join(' · '), right: fmtMoney(price), disabled: state.money < price,
    onClick: (close) => { close(); state.money -= price; wearOutfit(o); state.outfit = { ...(o.addon ? state.outfit || {} : {}), ...o }; saveGame(false); toast('New outfit'); } })));
}
function wearOutfit(o) {
  if (!o.addon) for (const k of ['print', 'accent', 'bprint', 'baccent', 'shorts', 'cap', 'glasses', 'chain']) player.look[k] = null;   // a full outfit replaces the old prints
  for (const k of OUTFIT_KEYS) if (o[k] !== undefined) player.look[k] = o[k];
  player.applyLook(player.look); body.dirty = true;
  for (const m of [player.topMat, player.bottomMat]) delete m.userData.base;
}
function gymMenu() {
  ui.openMenu('Muscle Beach outdoor gym', `${body.label()} · stamina ${Math.round(body.stamina * 100)}% · breath ${Math.round(body.wind * 100)}%`, [
    { label: 'Bench press', sub: 'builds muscle, tiring', right: '4s', onClick: (close) => { close(); busy(4, 'crouch', 'Bench press…', () => toast(body.workout('weights'))); } },
    { label: 'Pull-ups', sub: 'builds muscle', right: '4s', onClick: (close) => { close(); busy(4, 'handsUp', 'Pull-ups…', () => toast(body.workout('weights'))); } },
    { label: 'Skipping rope', sub: 'stamina, burns fat', right: '4s', onClick: (close) => { close(); busy(4, 'jump', 'Skipping…', () => toast(body.workout('cardio'))); } },
    { label: 'Tip', sub: 'running, swimming and cycling burn fat too; big meals add weight', head: true },
  ]);
}
function updatePrompt() {
  if (ui.menuOpen || P.busyT > 0 || salvage.busy) { ui.setPrompt(null); return; }
  const x = P.pos.x, z = P.pos.z;
  if (playerCar) {
    const ws = Math.abs(playerCar.speed) < 3 && workshop.near(x, z);
    if (ws) return ui.setPrompt(`Workshop: ${ws.name}`, () => workshop.open(ws));
    const r = Math.abs(playerCar.speed) < 6 && races.nearMarker(x, z);
    if (r) return ui.setPrompt(`Join race: ${r.name}`, () => races.openMenu(r));
    return ui.setPrompt(null);
  }
  const sv = salvage.near(x, z);
  if (sv) return sv.kind === 'wreck' ? ui.setPrompt('Inspect vehicle', () => salvage.inspect(sv.v)) : ui.setPrompt('Scrapyard counter', () => salvage.counter());
  const cr = crime?.prompt(x, z, !(weapons.current in { fists: 1 }));
  if (cr) return ui.setPrompt(cr[1] ? cr[0] : null, cr[1]);
  if (Math.hypot(GYM.x + 1.5 - x, GYM.z - z) < 4.5) return ui.setPrompt('Work out', gymMenu);
  if (races.nearMarker(x, z)) return ui.setPrompt('Races need a vehicle', () => toast('Drive into the marker to race'));
  for (const p of city.pois) {
    if (Math.hypot(p.x - x, p.z - z) > 4.5) continue;
    if (MENUS[p.type]) return ui.setPrompt(`Eat: ${p.name}`, () => foodMenu(p));
    if (p.type === 'barber') return ui.setPrompt(`Barber: ${p.name}`, () => barberMenu(p));
    if (p.type === 'clothing') return ui.setPrompt(`Clothes: ${p.name}`, () => clothesMenu(p));
  }
  ui.setPrompt(null);
}
function weatherLabel() { return { clear: 'Clear', cloudy: 'Cloudy', rain: 'Rain', storm: 'Storm', fog: 'Fog' }[weather.kind] + (world.wetK > 0.3 ? ' · wet roads' : ''); }
function openSettings() {
  if (ui.menuOpen) { ui.closeMenu(); return; }
  const ch = (label, sub, key, options, after) => ({ label, sub, type: 'choice', options, get: () => SET[key], set: (v) => { SET[key] = v; saveSettings(); after && after(v); } });
  const tg = (label, sub, key, after) => ({ label, sub, type: 'toggle', get: () => SET[key], set: (v) => { SET[key] = v; saveSettings(); after && after(v); } });
  const sl = (label, sub, key, min, max, step, fmt, after) => ({ label, sub, type: 'slider', min, max, step, fmt, get: () => SET[key], set: (v) => { SET[key] = v; saveSettings(); after && after(v); } });
  const reQ = () => applyQuality(state.quality), reHud = () => applyHud(), reBtn = () => layoutButtons();
  const pct = (v) => Math.round(v * 100) + '%', deg = (v) => Math.round(v) + '°', x = (v) => v.toFixed(2) + '×';
  const tabs = [
    { name: '🎮 Graphics', items: [
      { head: 'Preset' },
      { label: 'Quality preset', sub: 'sets everything below that is on Auto', type: 'choice', options: [['low', 'Low'], ['medium', 'Medium'], ['high', 'High'], ['ultra', 'Ultra']], get: () => state.quality, set: (v) => { applyQuality(v); saveGame(false); } },
      ch('Frame rate limit', '120 needs a ProMotion screen and the app allowing it; the HUD counter shows what your display gives', 'fps', [[30, '30'], [60, '60'], [120, '120']]),
      { label: 'Upscaler', sub: 'renders smaller, then sharpens to full screen (FSR-style)', type: 'choice', options: ['native', 'quality', 'balanced', 'performance'].map(m => [m, m[0].toUpperCase() + m.slice(1)]), get: () => state.upscale || QUALITY[state.quality].up, set: (v) => { state.upscale = v; reQ(); saveGame(false); } },
      ch('Max resolution', 'pixel density cap (adaptive resolution works below it)', 'resCap', [['auto', 'Auto'], [1, '1×'], [1.5, '1.5×'], [2, '2×'], [3, '3×']], reQ),
      { head: 'Lighting & effects' },
      ch('Shadows', 'shadow map resolution', 'shadows', [['auto', 'Auto'], [0, 'Off'], [1024, 'Low'], [2048, 'High'], [4096, 'Ultra']], reQ),
      ch('Ambient occlusion (SSAO)', 'contact shadows in corners and under cars', 'ao', [['auto', 'Auto'], [false, 'Off'], [true, 'On']], reQ),
      ch('Bloom', 'glow around lights and neon', 'bloom', [['auto', 'Auto'], [false, 'Off'], [true, 'On']], reQ),
      ch('Anti-aliasing (MSAA)', 'smooth edges', 'msaa', [['auto', 'Auto'], [0, 'Off'], [4, '4×']], reQ),
      ch('3D grass', 'grass blades on lawns (wind, parts around you)', 'grass', [['auto', 'Auto'], [0, 'Off'], [6000, 'Low'], [12000, 'High'], [20000, 'Ultra']], reQ),
      tg('Real-time car reflections', 'cars reflect the actual street (reflection probe)', 'reflections', reQ),
      sl('Draw distance', 'how far the city is visible', 'drawDist', 0.6, 1.6, 0.05, pct, reQ),
      tg('Vignette', 'darker corners, cinematic', 'vignette', reQ),
      tg('Film grain', 'subtle noise', 'grain', reQ),
    ] },
    { name: '🖥 Display', items: [
      { head: 'Camera' },
      sl('Field of view', 'on foot and chase camera', 'fov', 50, 100, 1, deg),
      sl('Cockpit field of view', 'first-person driving', 'fovCockpit', 55, 105, 1, deg),
      ch('Default car view', 'view used when you get in', 'carView', [['chase', 'Chase'], ['cockpit', 'Cockpit']]),
      tg('Hands on the wheel', 'show the driver\'s arms in cockpit view', 'hands', (v) => { world.handsOn = v; }),
      tg('Camera auto-centre', 'camera swings back behind the car', 'autoCam'),
      tg('Camera shake', 'on crashes', 'shake'),
      { head: 'HUD' },
      sl('HUD size', '', 'hudScale', 0.7, 1.4, 0.05, pct, reHud),
      tg('Minimap', '', 'minimap', reHud),
      tg('FPS counter', 'frame rate, display refresh rate and resolution', 'showFps', reHud),
      ch('Speed units', '', 'units', [['kmh', 'km/h'], ['mph', 'mph']], reHud),
    ] },
    { name: '🕹 Controls', items: [
      { head: 'Touch buttons' },
      ch('Button layout', 'Spread keeps thumbs apart; Classic is the old corner cluster', 'layout', [['spread', 'Spread'], ['classic', 'Classic']], reBtn),
      tg('Pedal buttons in cars', 'GAS and BRAKE pedals on the right, steer with the stick', 'pedals', reBtn),
      sl('Button size', '', 'btnSize', 0.75, 1.4, 0.05, pct, reBtn),
      sl('Button opacity', '', 'btnOpacity', 0.3, 1, 0.05, pct, reBtn),
      tg('Vibration', 'short tap on button press (where supported)', 'haptics'),
      { head: 'Sensitivity' },
      sl('Steering sensitivity', '', 'steerSens', 0.5, 1.6, 0.05, x),
      sl('Camera sensitivity', '', 'camSens', 0.4, 2, 0.05, x),
      tg('Invert camera Y', '', 'invertY'),
    ] },
    { name: '🔊 Audio', items: [
      sl('Master volume', '', 'master', 0, 1, 0.05, pct),
      sl('Effects (weapons, horn)', '', 'sfx', 0, 1, 0.05, pct),
      sl('Ambience (rain, thunder)', '', 'ambient', 0, 1, 0.05, pct),
    ] },
    { name: '🌴 Game', items: [
      { head: 'World' },
      { label: 'Weather', type: 'choice', options: ['auto', 'clear', 'cloudy', 'rain', 'storm', 'fog'].map(k => [k, k[0].toUpperCase() + k.slice(1)]), get: () => weather.forced || 'auto', set: (k) => { weather.set(k); saveGame(false); } },
      ch('Clock speed', 'how fast the day passes', 'timeSpeed', [[0, 'Frozen'], [20, 'Slow'], [60, 'Normal'], [180, 'Fast']], (v) => { state.timeScale = v; }),
      { head: 'Save' },
      { label: 'Save game', sub: 'autosaves every 30 s', type: 'action', right: '💾', onClick: (close) => { saveGame(true); close(); } },
      { label: 'Reset all settings', sub: 'back to defaults', type: 'action', right: '↺', onClick: (close, render) => { Object.assign(SET, SET_DEF); saveSettings(); applyQuality(state.quality); applyHud(); layoutButtons(); render(); } },
      { label: 'Delete save and restart', sub: 'money, car, body: everything', type: 'action', right: '⚠', onClick: () => { try { localStorage.removeItem(SAVE_KEY); } catch (e) {} location.reload(); } },
    ] },
  ];
  ui.openPanel('Settings', `${weatherLabel()} · ${body.label()}`, tabs, ui.panelTab || 0);
}
// anisotropic filtering: sharp road and pavement textures at grazing angles (from the realism pack's quality profile)
function applyAniso(n) {
  const a = Math.min(n || 4, renderer.capabilities.getMaxAnisotropy()); state.aniso = a;
  scene.traverse(o => { if (!o.isMesh) return; for (const m of Array.isArray(o.material) ? o.material : [o.material]) for (const k of ['map', 'normalMap', 'roughnessMap']) { const t = m && m[k]; if (t && t.anisotropy !== a) { t.anisotropy = a; t.needsUpdate = true; } } });
}
function applyHud() {
  $('hud').style.transform = SET.hudScale !== 1 ? `scale(${SET.hudScale})` : '';
  $('hud').style.width = SET.hudScale !== 1 ? (100 / SET.hudScale) + '%' : ''; $('hud').style.height = SET.hudScale !== 1 ? (100 / SET.hudScale) + '%' : '';
  document.body.classList.toggle('nomini', !SET.minimap);
  $('fps').style.display = SET.showFps ? 'block' : 'none';
  document.querySelector('#speedo small').textContent = SET.units === 'mph' ? 'MPH' : 'KM/H';
  world.handsOn = SET.hands;
}

// ---------------------------------------------------------------- loop
let last = performance.now(), frameAvg = 16, adaptT = 0, saveT = 0, rafMin = 16.7, rafPrev = 0, fpsN = 0, fpsT = 0;
function frame(now) {
  // frame-rate limit (30 / 60 / 120): skip display refreshes that come sooner than the chosen interval
  const iv = now - rafPrev; rafPrev = now; if (iv > 2 && iv < 40) rafMin = Math.min(rafMin * 1.002, Math.max(4, iv));
  if (now - last < 1000 / SET.fps - 1.5) { requestAnimationFrame(frame); return; }
  const dt = Math.max(0, Math.min(0.05, (now - last) / 1000)); last = now;   // rAF time can precede performance.now()
  fpsN++; fpsT += dt; if (fpsT > 0.5) { if (SET.showFps) $('fps').textContent = `${Math.round(fpsN / fpsT)} FPS · ${Math.round(1000 / rafMin)} Hz display · ${pixelRatio.toFixed(2)}x`; fpsN = 0; fpsT = 0; }
  step(dt);
  if (carfx) carfx.updateProbe(playerCar ? playerCar.pos : P.pos, traffic.cars, [playerCar?.root, player?.root]);
  post.render(scene, camera, { exposure: renderer.toneMappingExposure, night: world.nightK, rain: world.rainK || 0 });
  // adaptive resolution: keep ~45-60 fps on phones
  frameAvg = frameAvg * 0.95 + (dt * 1000) * 0.05; adaptT += dt;
  if (adaptT > 2 && !Q.get('pr')) {
    adaptT = 0;
    const target = Math.max(1000 / SET.fps, rafMin);   // what the display and the limit allow
    if (frameAvg > target * 1.45 && pixelRatio > 0.7) { pixelRatio -= 0.15; renderer.setPixelRatio(pixelRatio); }
    else if (frameAvg < target * 1.08 && pixelRatio < Math.min(devicePixelRatio, (QUALITY[state.quality] || QUALITY.high).pr)) { pixelRatio += 0.1; renderer.setPixelRatio(pixelRatio); }
  }
  requestAnimationFrame(frame);
}
function step(dt) {
  if (state.slowmo) dt *= 0.25;   // weapon wheel open: bullet-time
  world.time += dt;
  readKeys();
  if (playerCar) updateDriving(dt); else updateOnFoot(dt);
  const obstacles = [{ x: P.pos.x, z: P.pos.z, r: 0.5 }];
  for (const p of peds) if (city.onRoad(p.h.root.position.x, p.h.root.position.z)) obstacles.push({ x: p.h.root.position.x, z: p.h.root.position.z, r: 0.4 });
  traffic.update(dt, obstacles);
  races.update(dt, playerCar);
  crime?.update(dt, playerCar ? playerCar.pos : P.pos, playerCar, P.speed);
  updateHeadSpots();
  weather.update(dt, camera, traffic.cars);
  // car surfaces: rain wets and slowly washes the bodies; driving off-road coats the player's car in dust and mud
  SURF.wet.value = world.wetK || 0; SURF.time.value = world.time;
  if (playerCar?.fx) {
    const d = playerCar.fx.uDirt, sp = Math.abs(playerCar.speed), loose = /sand|mud|grass/.test(playerCar.surf || '');
    d.value = clamp(d.value + (loose ? dt * sp * 0.0016 : 0) - (world.rainK || 0) * dt * 0.004, 0, 0.95);
  }
  carfx?.update(dt, traffic.cars, camera);
  city.ocean?.update(world.time, camera.position);
  // swimming: splashes and a wake behind the swimmer
  if (!playerCar && P.swim && P.speed > 0.4 && carfx && Math.random() < dt * 25) carfx.emit(P.pos.x + (Math.random() - 0.5) * 0.6, WATER_Y + 0.2 + (P.pos.x > BEACH_X0 ? waveHeight(P.pos.x, P.pos.z, world.time, city.ocean.shoreX) : 0), P.pos.z + (Math.random() - 0.5) * 0.6, (Math.random() - 0.5) * 1.2, 1.2 + Math.random(), (Math.random() - 0.5) * 1.2, 0.08, 0.1, 0.6, 0.8, [1.5, 1.6, 1.7], 0.6);
  grass?.update(dt, camera.position, [{ x: P.pos.x, y: 0, z: P.pos.z, r: 0.7 }, playerCar ? { x: playerCar.pos.x, y: 0, z: playerCar.pos.z, r: playerCar.length * 0.55 } : { x: 0, y: -99, z: 0, r: 0 }]);
  // body: hours of game time pass with the clock; activity from what the player is doing right now
  body.update(dt, dt * state.timeScale / 3600, { speed: playerCar ? 0 : P.speed, sprint: !playerCar && P.sprinting, swim: !playerCar && P.swim && P.speed > 0.5, cycle: playerCar?.isBike && playerCar.spec.power < 2, driving: !!playerCar });
  body.apply(player);
  weapons.strength = body.strength;
  P.busyT = Math.max(0, (P.busyT || 0) - dt);
  // wet clothes in the rain (not under cover in a car)
  const wetP = playerCar && !playerCar.isBike ? 0 : Math.max(world.rainK || 0, P.swim ? 1 : 0);
  player.wetK = damp(player.wetK || 0, wetP, wetP > (player.wetK || 0) ? 0.3 : 0.02, dt);
  for (const m of [player.topMat, player.bottomMat]) { if (!m.userData.base) m.userData.base = { c: m.color.clone(), r: m.roughness }; m.color.copy(m.userData.base.c).multiplyScalar(1 - player.wetK * 0.35); m.roughness = m.userData.base.r - player.wetK * 0.4; }
  updatePrompt();
  if (!playerCar) weapons.update(dt * (state.slowmo ? 0.3 : 1), input.fire && !state.slowmo, P.speed > 0.5);
  player.update(dt, camera);
  updatePeds(dt);
  updateSky(dt);
  updateCamera(dt);
  if ((world.frame = (world.frame || 0) + 1) % 3 === 0) { if (SET.minimap) drawMinimap(); updateHud(); syncButtons(); }
  if ((saveT += dt) > 30) { saveT = 0; if (!races.active) saveGame(false); }
}

// ---------------------------------------------------------------- boot
async function boot() {
  setLoad(0.05, 'Lighting…');
  await Promise.all(['day', 'sunset', 'night', 'golden'].map(loadEnv));
  scene.environment = envMaps.day;
  setLoad(0.15, 'Building the city…');
  city = new City(scene);
  world.city = city;
  carfx = new CarFX(renderer, scene, world, state.quality); world.fx = carfx;
  lawnVariation(city.mats.grassMat);
  grass = new GrassField(scene, city.grassRects, 20000);
  weather = new Weather(scene, world, [city.mats.roadMat, city.mats.walkMat, city.mats.tarmacMat], Q.get('weather') || (saved.weather && saved.weather !== 'auto' ? saved.weather : 'clear'));
  if (Q.get('weather') || (saved.weather && saved.weather !== 'auto')) weather.set(Q.get('weather') || saved.weather);
  applyQuality(state.quality);
  if (Q.get('hero')) heroIdx = +Q.get('hero');
  setLoad(0.3, HEROES[heroIdx].name + '…');
  player = await Human.create({ ...HEROES[heroIdx].look, ...(heroState[heroIdx].look || {}) }); heroHumans[heroIdx] = player;
  scene.add(player.root);
  body = new Body(heroState[heroIdx].body || (heroIdx === 0 && saved.body) || { ...HEROES[heroIdx].body, ...(Q.get('fat') ? { fat: +Q.get('fat') } : {}), ...(Q.get('muscle') ? { muscle: +Q.get('muscle') } : {}) });
  heroState[heroIdx].bodyObj = body;
  if (heroState[heroIdx].money != null) state.money = heroState[heroIdx].money; else if (heroIdx !== 0) state.money = HEROES[heroIdx].money;
  if (Q.get('fat')) body.fat = +Q.get('fat'); if (Q.get('muscle')) body.muscle = +Q.get('muscle'); if (Q.get('hair')) body.hair = +Q.get('hair');
  if (state.outfit && heroIdx === 0 && !heroState[0].look) wearOutfit(state.outfit);
  body.apply(player);
  buildGym();
  const sx = Q.get('x') ? +Q.get('x') : 4 * PITCH + 38, sz = Q.get('z') ? +Q.get('z') : 4 * PITCH + ROAD / 2 + 2.2;
  const sp0 = !Q.get('x') && (heroState[heroIdx].pos || (heroIdx === 0 ? saved.pos : HEROES[heroIdx].home()));
  P.pos.set(sp0 ? sp0.x : sx, 0.15, sp0 ? sp0.z : sz); P.yaw = Q.get('yaw') ? +Q.get('yaw') : (sp0 ? sp0.yaw : Math.PI / 2);
  state.camYaw = P.yaw;
  world.focus.copy(P.pos);
  setLoad(0.45, 'Traffic…');
  traffic = new TrafficSystem(world, Q.get('cars') ? +Q.get('cars') : QUALITY[state.quality].cars);
  await traffic.init();
  setLoad(0.8, 'People…');
  const np = Q.get('peds') ? +Q.get('peds') : QUALITY[state.quality].peds;
  await Promise.all(Array.from({ length: np }, () => spawnPed(P.pos)));
  // parked cars near the start so there is always something to drive
  for (const [id, dx, yaw] of [['landcruiser_white', 8, Math.PI / 2], ['kaprees_90', 15, Math.PI / 2], ['lux_sedan', 22, Math.PI / 2], ['landcruiser_gold', 29, Math.PI / 2], ['kaprees', 36, Math.PI / 2], ['lux_suv', 43, Math.PI / 2]]) {
    const v = new Vehicle(id, await loadVehicle(id), world); v.place(sx + dx, sz - 4.6, yaw); v.keep = true; scene.add(v.root); traffic.cars.push(v);
  }
  weapons = new Weapons({ scene, camera, player, peds, traffic, state, toast, city, vehicle: () => playerCar });
  weapons.give('smg', 60); weapons.give('shotgun', 12); weapons.give('rifle', 60); weapons.give('knife');
  setLoad(0.9, 'Scrapyard…');
  const ctx = { scene, camera, world, traffic, state, toast, player, getCar: () => playerCar, lastCar: () => lastCar, save: () => saveGame(false) };
  races = new Races({ ...ctx, saved: saved.race });
  crime = new Crime({ ...ctx, city, weapons, saved: saved.crime, onBusted: (pd) => {
    if (playerCar) toggleCar();
    if (pd) { P.pos.set(pd.x + pd.facing[0] * 4, city.groundY(pd.x, pd.z) + 0.15, pd.z + pd.facing[1] * 4); P.vy = 0; P.speed = 0; player.root.position.copy(P.pos); }
    updateHud(); saveGame(false);
  } });
  workshop = new Workshop({ ...ctx, city, saved: saved.myCar });
  // your own (modified) car waits at the kerb next to the start point
  if (saved.myCar?.id) {
    try {
      const m = saved.myCar, v = new Vehicle(m.id, await loadVehicle(m.id), world);
      if (m.paint) v.setPaint(m.paint);
      applyUpgrades(v, m.up); v.health = m.health ?? 1000; v.owned = true; v.keep = true;
      v.place(sx + 50, sz - 4.6, Math.PI / 2); scene.add(v.root); traffic.cars.push(v);
    } catch (e) { console.warn('own car', e); }
  }
  salvage = new Salvage({ ...ctx, saved: saved.salvage });
  await salvage.init();
  makeButtons(); applyHud(); state.timeScale = SET.timeSpeed; applyAniso(QUALITY[state.quality].aniso);
  const use = $('use');
  use.addEventListener('touchstart', e => { e.preventDefault(); e.stopPropagation(); ui.use(); }, { passive: false });
  use.addEventListener('click', () => ui.use());
  const gear = document.createElement('div'); gear.className = 'top glass'; gear.id = 'qbtn'; gear.textContent = '⚙ MENU';
  gear.addEventListener('touchstart', e => { e.preventDefault(); e.stopPropagation(); openSettings(); }, { passive: false }); gear.addEventListener('click', openSettings);
  $('hud').appendChild(gear);
  const hb = document.createElement('div'); hb.className = 'top glass'; hb.id = 'hbtn'; hb.textContent = '👥 HERO';
  hb.addEventListener('touchstart', e => { e.preventDefault(); e.stopPropagation(); heroMenu(); }, { passive: false }); hb.addEventListener('click', heroMenu);
  $('hud').appendChild(hb);
  const view = document.createElement('div'); view.className = 'top glass'; view.id = 'vbtn'; view.textContent = '👁 VIEW';
  view.style.left = 'calc(130px + env(safe-area-inset-left))';
  view.addEventListener('touchstart', e => { e.preventDefault(); e.stopPropagation(); toggleView(); }, { passive: false }); view.addEventListener('click', toggleView);
  $('hud').appendChild(view);
  setLoad(1, 'Ready');
  $('loading').style.display = 'none';
  window.__game = { get crime() { return crime; }, switchHero, heroMenu, get hero() { return heroIdx; }, get player() { return player; }, get body() { return body; }, post, races, salvage, weather, ui, saveGame, openSettings, weapons, input, state, P, traffic, city, peds, camera, renderer, toggleCar, toggleView, world, step, get car() { return playerCar; } };
  last = performance.now();
  requestAnimationFrame(frame);
  toast('Welcome to Port Solano');
}
boot().catch(e => { $('ltext').textContent = 'Error: ' + e.message; console.error(e); });
