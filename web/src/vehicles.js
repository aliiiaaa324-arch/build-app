// Vehicles (CC0 models from mint.gg, see assets/vehicles/LICENSE.txt):
//  - Vehicle: arcade rigid-body car / bike / boat physics (engine force with a gear-like torque curve, brakes, reverse,
//    handbrake drift, tyre grip, drag), collisions with buildings and other cars, damage (smoke, engine failure),
//    headlights, brake / reverse lights, police light bars, wheel spin and steering, fuel.
//  - TrafficSystem: AI drivers on the lane graph who obey (most) signals, keep gaps, turn at junctions. Drivers are
//    deliberately inexperienced: they wander in the lane, brake late, hesitate at green lights, sometimes stall,
//    run ambers, take turns wide, and get into fender-benders.
import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { PITCH, ROAD, LANES, N, SIZE, WATER_Y, BEACH_X0, OCEAN_X, AIRPORT } from './city.js';
import { Rng, clamp, angDiff, damp } from './util.js';
import { analyzeAtlas, paintMaterial, pickPaint, surfaceUniforms } from './paint.js';
import { buildCarLights, measureRig, CH } from './lights.js';
import { splitGlass, driverFigure } from './glass.js';
import { addPlates } from './plates.js';
import { updateInterior } from './interior.js';

export const CATALOG = {
  sedan_silver: { name: 'Meridian S', cls: 'sedan', price: 28000, power: 7.5, top: 52 }, sedan_black: { name: 'Regent', cls: 'sedan', price: 34000, power: 7.8, top: 54 },
  sedan_blue: { name: 'Regent Blue', cls: 'sedan', price: 33000, power: 7.8, top: 54 }, sedan_red: { name: 'Regent Red', cls: 'sedan', price: 33000, power: 7.8, top: 54 },
  sedan_90s: { name: 'Family 90', cls: 'sedan', price: 9000, power: 5.8, top: 44 }, sedan_navy: { name: 'Corvo', cls: 'sedan', price: 30000, power: 7.4, top: 52 },
  sedan_gold: { name: 'Prestige', cls: 'sedan', price: 52000, power: 8.2, top: 56 }, fastback: { name: 'Fastback GT', cls: 'sedan', price: 78000, power: 9.4, top: 63 },
  rally_sedan: { name: 'Rally R4', cls: 'sports', price: 61000, power: 10.5, top: 60, grip: 1.25 }, drift_sedan: { name: 'Drift King', cls: 'sports', price: 47000, power: 10, top: 58, grip: 0.8 },
  taxi: { name: 'City Taxi', cls: 'taxi', price: 18000, power: 7, top: 50 }, taxi_white: { name: 'Classic Taxi', cls: 'taxi', price: 12000, power: 6.4, top: 47 },
  police: { name: 'Police Cruiser', cls: 'police', price: 0, power: 10.5, top: 62 }, police_suv: { name: 'Police Interceptor', cls: 'police', price: 0, power: 10.2, top: 60 },
  police_bike: { name: 'Police Bike', cls: 'police', price: 0, power: 12, top: 62, bike: true },
  sports_red: { name: 'Vortex', cls: 'sports', price: 145000, power: 13.5, top: 78 }, sports_white: { name: 'Stella', cls: 'sports', price: 132000, power: 13, top: 76 },
  sports_blue: { name: 'Azure RS', cls: 'sports', price: 158000, power: 14, top: 80 }, sports_yellow: { name: 'Solaris', cls: 'sports', price: 149000, power: 13.6, top: 79 },
  sports_orange: { name: 'Inferno', cls: 'sports', price: 170000, power: 14.5, top: 81 }, sports_gray: { name: 'Phantom', cls: 'sports', price: 139000, power: 13.2, top: 77 },
  sports_green: { name: 'Viper GT', cls: 'sports', price: 136000, power: 13.2, top: 77 }, supercar: { name: 'Widebody X', cls: 'sports', price: 260000, power: 15.5, top: 86 },
  hypercar: { name: 'Volt Hyper', cls: 'sports', price: 480000, power: 17, top: 92 }, muscle: { name: 'Thunder V8', cls: 'sports', price: 72000, power: 12.5, top: 70, grip: 0.9 },
  gt_coupe: { name: 'Gran Tourer', cls: 'sports', price: 210000, power: 12.8, top: 75 }, lux_coupe: { name: 'Sovereign', cls: 'sedan', price: 190000, power: 11, top: 70 },
  suv_black: { name: 'Landmaster', cls: 'suv', price: 64000, power: 8.8, top: 52 }, suv_white: { name: 'Summit', cls: 'suv', price: 58000, power: 8.5, top: 52 },
  crossover: { name: 'Urban X', cls: 'suv', price: 36000, power: 7.6, top: 50 }, hatchback: { name: 'Zip', cls: 'sedan', price: 15000, power: 6.8, top: 47 },
  minivan: { name: 'Voyager', cls: 'van', price: 31000, power: 6.8, top: 47 }, van: { name: 'Cargo Van', cls: 'van', price: 39000, power: 6.2, top: 44 },
  pickup: { name: 'Ranchero', cls: 'suv', price: 41000, power: 8.2, top: 50 },
  offroad_lifted: { name: 'Trailblazer 4x4', cls: 'offroad', price: 69000, power: 9, top: 52, offroad: true }, offroad_baja: { name: 'Baja Raptor', cls: 'offroad', price: 98000, power: 11, top: 60, offroad: true },
  offroad_rally: { name: 'Dune Raider', cls: 'offroad', price: 88000, power: 10.5, top: 58, offroad: true }, offroad_pickup: { name: 'Monster Lift', cls: 'offroad', price: 76000, power: 9.5, top: 50, offroad: true },
  atv: { name: 'Quad', cls: 'offroad', price: 11000, power: 9, top: 40, offroad: true }, dirtbike: { name: 'Motocross 450', cls: 'bike', price: 9500, power: 11, top: 48, bike: true, offroad: true },
  sportbike: { name: 'Stinger 1000', cls: 'bike', price: 21000, power: 14, top: 78, bike: true }, cruiser: { name: 'Road King', cls: 'bike', price: 19000, power: 9.5, top: 58, bike: true },
  boxtruck: { name: 'Box Truck', cls: 'truck', price: 52000, power: 5, top: 36 }, semi: { name: 'Hauler', cls: 'truck', price: 120000, power: 5.5, top: 38 },
  bus: { name: 'City Bus', cls: 'bus', price: 0, power: 4.5, top: 32 }, ambulance: { name: 'Ambulance', cls: 'service', price: 0, power: 7, top: 48 },
  firetruck: { name: 'Fire Engine', cls: 'service', price: 0, power: 6, top: 42 },
  speedboat: { name: 'Speedboat', cls: 'boat', price: 45000, power: 9, top: 34, boat: true }, jetski: { name: 'Jet Ski', cls: 'boat', price: 14000, power: 11, top: 30, boat: true },
  boat_fishing: { name: 'Fishing Boat', cls: 'boat', price: 52000, power: 6, top: 24, boat: true }, yacht: { name: 'Luxury Yacht', cls: 'boat', price: 1200000, power: 3.2, top: 18, boat: true },
  police_boat: { name: 'Police Boat', cls: 'boat', price: 0, power: 8, top: 30, boat: true }, pontoon: { name: 'Pontoon', cls: 'boat', price: 38000, power: 4, top: 16, boat: true },
  powerboat: { name: 'Offshore Racer', cls: 'boat', price: 230000, power: 13, top: 45, boat: true }, rib: { name: 'Rescue RIB', cls: 'boat', price: 26000, power: 9, top: 30, boat: true },
  water_taxi: { name: 'Water Taxi', cls: 'boat', price: 61000, power: 5, top: 22, boat: true },
  kaprees: { name: 'Kaprees Classic', cls: 'sedan', price: 24000, power: 8.6, top: 56 }, kaprees_90: { name: 'Kaprees SS', cls: 'sedan', price: 31000, power: 9.2, top: 58 },
  landcruiser_white: { name: 'Land Cruiser-class GXR', cls: 'suv', price: 92000, power: 9.6, top: 58, offroad: true }, landcruiser_gold: { name: 'Land Cruiser-class VXR', cls: 'suv', price: 105000, power: 10, top: 60, offroad: true },
  lux_suv: { name: 'Lux LX-class', cls: 'suv', price: 118000, power: 9.8, top: 60, offroad: true }, lux_sedan: { name: 'Lux LS-class', cls: 'sedan', price: 96000, power: 10, top: 66 },
  lux_sedan_navy: { name: 'Lux ES-class', cls: 'sedan', price: 64000, power: 8.8, top: 60 }, lux_sedan_brown: { name: 'Lux GS-class', cls: 'sedan', price: 72000, power: 9.4, top: 62 },
  police_heli: { name: 'Police Helicopter', cls: 'heli', price: 0, heli: true }, airliner: { name: 'Airliner', cls: 'plane', price: 0, plane: true },
};
export const TRAFFIC_MIX = ['sedan_silver', 'sedan_black', 'sedan_blue', 'sedan_red', 'sedan_90s', 'sedan_navy', 'sedan_gold', 'fastback', 'taxi', 'taxi', 'taxi_white',
  'crossover', 'hatchback', 'hatchback', 'minivan', 'suv_black', 'suv_white', 'pickup', 'van', 'sports_red', 'sports_white', 'sports_gray', 'muscle',
  'offroad_lifted', 'offroad_pickup', 'boxtruck', 'bus', 'semi', 'sportbike', 'cruiser', 'lux_coupe', 'gt_coupe', 'rally_sedan', 'police', 'ambulance',
  'kaprees', 'kaprees', 'kaprees_90', 'kaprees_90', 'landcruiser_white', 'landcruiser_white', 'landcruiser_gold', 'landcruiser_gold', 'suv_black', 'lux_suv', 'lux_suv',
  'lux_sedan', 'lux_sedan', 'lux_sedan_navy', 'lux_sedan_brown'];

// road surfaces: friction coefficient, rolling drag, loose ground (kit: dry/wet asphalt, gravel, sand, mud, grass)
const SURF = {
  asphalt: { name: 'asphalt', mu: 1.0, drag: 0.25 }, wet: { name: 'wet asphalt', mu: 0.68, drag: 0.27 },
  curb: { name: 'pavement', mu: 0.85, drag: 0.4 }, grass: { name: 'grass', mu: 0.55, drag: 0.8, loose: true },
  sand: { name: 'sand', mu: 0.5, drag: 1.1, loose: true }, mud: { name: 'mud', mu: 0.4, drag: 1.3, loose: true },
  water: { name: 'water', mu: 1, drag: 0.25 },
};
function lerpSurf(a, b, k) { return { name: k > 0.5 ? b.name : a.name, mu: a.mu + (b.mu - a.mu) * k, drag: a.drag + (b.drag - a.drag) * k }; }

const gl = new GLTFLoader();
const cache = new Map();
export function loadVehicle(id) {
  if (!cache.has(id)) cache.set(id, new Promise((res, rej) => gl.load(`assets/vehicles/${id}.glb`, g => {
    const mats = new Map();
    g.scene.traverse(o => {
      if (!o.isMesh) return;
      o.castShadow = true; o.receiveShadow = true;
      const src = o.material;
      if (!mats.has(src)) {
        // automotive paint: clear coat over the base layer, crisper reflections of the sky
        const m = new THREE.MeshPhysicalMaterial({ map: src.map, normalMap: src.normalMap, roughnessMap: src.roughnessMap, metalnessMap: src.metalnessMap,
          metalness: 1, roughness: 0.85, clearcoat: 1.0, clearcoatRoughness: 0.06, envMapIntensity: 1.6 });
        if (src.normalMap) m.normalScale.set(0.6, 0.6);
        mats.set(src, m);
      }
      o.material = mats.get(src);
    });
    // wheels: own material, black rubber tyres and bright machined/painted alloys (never repainted with the body)
    g.scene.traverse(o => {
      if (!o.isMesh) return;
      let w = o; while (w && !/^wheel_/.test(w.name || '')) w = w.parent;
      if (w) { o.userData.wheel = true; o.material = wheelMaterial(o.material); }
    });
    // find the body paint in the atlas once per model (null if the model has no clear paint colour)
    const first = mats.values().next().value;
    try { g.userData.paint = analyzeAtlas(first?.map); } catch (e) { g.userData.paint = null; }
    // see-through windows and a cabin behind them (cars, SUVs, vans and trucks only)
    try {
      const vn = g.scene.getObjectByName('vehicle'), info = (vn && vn.userData) || g.scene.children[0]?.userData || {};
      const kind = info.kind || 'car';
      if (info.size && (kind === 'car' || kind === 'truck' || kind === 'bus')) g.userData.cabin = splitGlass(g.scene, info.size, id);
      if (info.size && (kind === 'car' || kind === 'truck')) addPlates(g.scene, info.size, id);
    } catch (e) { console.warn('glass', id, e); }
    res(g);
  }, undefined, rej)));
  return cache.get(id);
}

function crackedGlass(base) {
  const m = base.clone(); const u = { value: 0 }; m.userData.crack = u;
  m.onBeforeCompile = (sh) => {
    sh.uniforms.uCrack = u;
    sh.vertexShader = sh.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vGP;').replace('#include <begin_vertex>', '#include <begin_vertex>\nvGP = transformed;');
    sh.fragmentShader = sh.fragmentShader.replace('#include <common>', `#include <common>
      uniform float uCrack; varying vec3 vGP;
      vec2 hh(vec2 p){ p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3))); return fract(sin(p) * 43758.5453); }
      float vor(vec2 x){ vec2 n = floor(x), f = fract(x); float m1 = 8.0, m2 = 8.0;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { vec2 g = vec2(i, j), o = hh(n + g); float d = length(g + o - f); if (d < m1) { m2 = m1; m1 = d; } else if (d < m2) m2 = d; }
        return m2 - m1; }`)
      .replace('#include <opaque_fragment>', `
        vec2 cp = vGP.xy * 6.0 + vGP.zz * 3.0;
        float web = (1.0 - smoothstep(0.0, 0.05, vor(cp))) + (1.0 - smoothstep(0.0, 0.04, vor(cp * 2.7))) * 0.6;
        float crack = clamp(web, 0.0, 1.0) * step(0.15, uCrack) * smoothstep(0.0, 1.0, uCrack * 1.4 - n_ (vGP));
        diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.85), crack * 0.8);
        diffuseColor.a = max(diffuseColor.a, crack * 0.9 + uCrack * 0.25);
        #include <opaque_fragment>`.replace('n_ (vGP)', 'fract(sin(dot(floor(vGP * 2.0), vec3(12.9898, 78.233, 37.719))) * 43758.5453) * 0.6'));
    base.onBeforeCompile?.call(m, sh);
  };
  m.customProgramCacheKey = () => 'carglass_cracked';
  return m;
}

const wheelMats = new Map();
function wheelMaterial(base) {
  if (wheelMats.has(base)) return wheelMats.get(base);
  const m = base.clone(); m.clearcoat = 0.3; m.clearcoatRoughness = 0.3;
  m.onBeforeCompile = (sh) => {
    sh.fragmentShader = sh.fragmentShader
      .replace('#include <map_fragment>', `#include <map_fragment>
        float wl = dot(diffuseColor.rgb, vec3(0.299, 0.587, 0.114));
        float wc = max(diffuseColor.r, max(diffuseColor.g, diffuseColor.b)) - min(diffuseColor.r, min(diffuseColor.g, diffuseColor.b));
        // rubber: everything that is not a bright alloy face goes to deep, slightly warm black
        float rub = (1.0 - smoothstep(0.30, 0.48, wl)) * (1.0 - smoothstep(0.08, 0.2, wc));
        vec3 alloy = smoothstep(vec3(0.03), vec3(0.55), diffuseColor.rgb) * vec3(0.95, 0.96, 0.98);   // machined faces bright, pockets dark
        diffuseColor.rgb = mix(alloy, vec3(0.018, 0.018, 0.019) + diffuseColor.rgb * 0.06, rub);`)
      .replace('#include <metalnessmap_fragment>', `#include <metalnessmap_fragment>
        metalnessFactor = mix(0.85, 0.0, rub);`)
      .replace('#include <roughnessmap_fragment>', `#include <roughnessmap_fragment>
        roughnessFactor = mix(0.28, 0.88, rub);`)
      .replace('#include <lights_physical_fragment>', `#include <lights_physical_fragment>
        material.clearcoat *= 1.0 - rub;`);
  };
  m.customProgramCacheKey = () => 'carwheel';
  wheelMats.set(base, m); return m;
}

const lightGeo = new THREE.PlaneGeometry(1, 1);
let _contact = null;
function contactMat() {
  if (_contact) return _contact;
  const c = document.createElement('canvas'); c.width = c.height = 128;
  const g = c.getContext('2d'), gr = g.createRadialGradient(64, 64, 8, 64, 64, 64);
  gr.addColorStop(0, 'rgba(0,0,0,0.9)'); gr.addColorStop(0.55, 'rgba(0,0,0,0.6)'); gr.addColorStop(1, 'rgba(0,0,0,0)');
  g.fillStyle = gr; g.fillRect(0, 0, 128, 128);
  _contact = new THREE.MeshBasicMaterial({ map: new THREE.CanvasTexture(c), transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -4 });
  return _contact;
}
const tmpV = new THREE.Vector3();

export class Vehicle {
  constructor(id, gltf, world) {
    this.id = id; this.spec = CATALOG[id] || { name: id, power: 7, top: 50 };
    this.world = world;
    this.root = new THREE.Group();
    this.model = gltf.scene.clone(true);
    this.root.add(this.model);
    this.paintInfo = gltf.userData.paint;
    // per-car surface state: paint age, dirt, scratches and dents (see paint.js)
    this.fx = surfaceUniforms();
    const old = /^kaprees|sedan_90s|pickup|van|boxtruck|minivan/.test(id), rough = this.spec?.cls === 'offroad';
    this.fx.uAge.value = old ? 0.25 + Math.random() * 0.55 : Math.random() * Math.random() * 0.3;
    this.fx.uDirt.value = (rough ? 0.35 : 0.04) + Math.random() * Math.random() * (rough ? 0.5 : 0.35);
    this.dents = [];
    const paint = this.paintInfo && pickPaint(id, CATALOG[id]);
    this.setPaint(paint || null);
    const ex = gltf.scene.children[0]?.userData || gltf.scene.userData;
    const vnode = gltf.scene.getObjectByName('vehicle');
    const info = (vnode && vnode.userData) || ex || {};
    this.size = info.size || [2, 1.5, 4.6];
    this.kind = info.kind || 'car';
    this.wheels = [];
    this.model.traverse(o => { if (o.name && o.name.startsWith('wheel_')) this.wheels.push(o); });
    for (const w of this.wheels) w.userData.base = w.quaternion.clone();
    this.isBike = !!this.spec.bike || this.kind === 'bike';
    this.isBoat = !!this.spec.boat;
    this.width = this.size[0] * (this.isBike ? 0.6 : 0.88); this.length = this.size[2]; this.height = this.size[1];
    this.wheelbase = this.length * 0.6;
    this.radius = this.width / 2;
    // mass from body volume and class: drives collision response, weight transfer and steering response
    const vol = this.size[0] * this.size[1] * this.size[2];
    const cls = this.spec.cls;
    this.mass = this.isBike ? 230 : this.isBoat ? 900 * vol / 12 : clamp(vol * (cls === 'truck' || cls === 'bus' ? 260 : cls === 'sports' ? 125 : 150), 700, 16000);
    this.agility = clamp(1.6 - this.mass / 3000, 0.45, 1.25);
    this.abs = cls !== 'truck' && cls !== 'bus' && !(this.spec.price < 12000);
    // dynamic state
    this.pos = new THREE.Vector3(); this.yaw = 0; this.vel = new THREE.Vector3(); this.yawRate = 0;
    this.steer = 0; this.throttle = 0; this.brake = 0; this.handbrake = false;
    this.speed = 0; this.rpm = 900; this.gear = 1; this.health = 1000; this.fuel = 60; this.dead = false;
    this.lean = 0; this.pitch = 0; this.roll = 0; this.bob = 0; this.wheelSpin = 0; this.lightsOn = false; this.siren = false;
    this.driver = null;       // 'player' | 'ai' | 'police' | null
    this.ai = null;
    if (!gltf.userData.rig) { try { gltf.userData.rig = measureRig(gltf.scene, this.size); } catch (e) { gltf.userData.rig = {}; } }
    this.makeLights(gltf.userData.rig);
    if (this.spec.cls === 'police') this.makeLightBar();
    // soft contact shadow under the body (grounds the car even outside the shadow-map range)
    if (!this.isBoat) {
      const sh = new THREE.Mesh(new THREE.PlaneGeometry(this.size[0] * 1.15, this.length * 1.08), contactMat());
      sh.rotation.x = -Math.PI / 2; sh.position.y = 0.03; sh.renderOrder = -1; this.root.add(sh);
    }
    this.smoke = null;
    // seated driver behind the see-through glass, shown only while someone drives
    const cab = this.model.getObjectByName('cabin');
    if (cab && cab.userData.seat) {
      this.driverFig = driverFigure(); const st = cab.userData.seat;
      this.driverFig.position.set(st.x, st.y, st.z - 0.1); this.driverFig.visible = false; this.model.add(this.driverFig);
    }
  }

  /** repaint the body (keeps baked shading); paint = [name, hex, finish] */
  setPaint(paint) {
    if (!this.paintInfo) paint = null;
    if (paint) { this.paintName = paint[0]; this.paintArr = paint; }
    const made = new Map();
    this.model.traverse(o => {
      if (!o.isMesh || o.userData.glass || o.userData.cabin || o.userData.wheel || o.name === 'plate') return;
      const base = o.userData.baseMat || o.material; o.userData.baseMat = base;
      if (!made.has(base)) made.set(base, paintMaterial(base, this.paintInfo, paint, this.fx));
      o.material = made.get(base);
    });
    this._inner = undefined;
  }

  makeLights(rig) {
    const L = buildCarLights(this, rig);
    this.root.add(L.housing, L.emissive);
    this.lamp = L; this.blinkT = Math.random();
  }
  /** headlight anchor in world space (for the real spotlights) */
  headAnchor(out) { const f = this.lamp.front; return out.set(0, f.y, f.z).applyMatrix4(this.root.matrixWorld); }
  makeLightBar() {
    this.barR = new THREE.MeshBasicMaterial({ color: 0xff1020, transparent: true, opacity: 0, blending: THREE.AdditiveBlending, depthWrite: false });
    this.barB = new THREE.MeshBasicMaterial({ color: 0x1040ff, transparent: true, opacity: 0, blending: THREE.AdditiveBlending, depthWrite: false });
    const g = new THREE.SphereGeometry(0.16, 8, 6);
    const y = this.height + 0.05;
    for (const [m, x] of [[this.barR, 0.35], [this.barB, -0.35]]) { const s = new THREE.Mesh(g, m); s.position.set(x, this.isBike ? this.height * 0.75 : y, this.isBike ? -0.4 : -0.1); this.root.add(s); }
  }

  place(x, z, yaw) {
    this.pos.set(x, this.world.city.groundY(x, z), z); this.yaw = yaw; this.vel.set(0, 0, 0); this.yawRate = 0;
    if (this.isBoat) this.pos.y = WATER_Y - 0.25;
    this.sync(0);
  }
  forward(out = new THREE.Vector3()) { return out.set(Math.sin(this.yaw), 0, Math.cos(this.yaw)); }

  /** player / police input */
  control(throttle, steer, handbrake) { this.throttle = throttle; this.steerIn = steer; this.handbrake = handbrake; }

  /** road surface under a point: friction (mu) and rolling drag. Rain lowers asphalt grip gradually (world.wetK). */
  surface(x, z) {
    const city = this.world.city, wet = this.world.wetK || 0;
    if (x > BEACH_X0 && x < OCEAN_X) return SURF.sand;
    if (city.onRoad(x, z) || (z > AIRPORT.z0 && z < AIRPORT.z1 && x > AIRPORT.x0 && x < AIRPORT.x1)) return wet > 0.02 ? lerpSurf(SURF.asphalt, SURF.wet, wet) : SURF.asphalt;
    const gy = city.groundY(x, z);
    if (gy > 0.1) return wet > 0.3 ? SURF.mud : SURF.curb;       // pavement / park blocks
    return wet > 0.3 ? SURF.mud : SURF.grass;
  }

  physics(dt) {
    const sp = this.spec, city = this.world.city;
    const f = this.forward(tmpV), lx = Math.cos(this.yaw), lz = -Math.sin(this.yaw);   // left vector
    let vf = this.vel.x * f.x + this.vel.z * f.z, vl = this.vel.x * lx + this.vel.z * lz;
    const inWater = city.isWater(this.pos.x, this.pos.z);
    if (this.isBoat && !inWater) { vf *= 1 - Math.min(1, dt * 4); vl *= 1 - Math.min(1, dt * 4); }
    if (!this.isBoat && inWater) { this.health -= dt * 200; vf *= 0.95; vl *= 0.95; this.pos.y = Math.max(WATER_Y - 1.6, this.pos.y - dt * 0.6); }
    const missing = this.missingWheels || 0;
    const alive = !this.dead && this.fuel > 0 && !(inWater && !this.isBoat) && !this.noEngine;
    // surface: friction and rolling resistance; off-road vehicles keep more grip on loose ground
    const S = this.isBoat ? SURF.water : this.surface(this.pos.x, this.pos.z);
    const loose = S.loose && !this.isBoat;
    const mu = (loose && sp.offroad ? Math.min(1, S.mu * 1.45) : S.mu) * (missing ? 0.35 : 1);
    this.surf = S.name;
    // damage reduces engine output gradually; a smashed front pulls the steering
    const healthK = clamp(this.health / 1000, 0, 1);
    const top = (sp.top || 50) * (0.7 + 0.3 * healthK) * (this.boost || 1), power = (sp.power || 7) * (0.55 + 0.45 * healthK) * (this.boost || 1);
    let acc = 0;
    const t = alive ? this.throttle : 0;
    const G = 9.81;
    if (t > 0.02) {
      if (vf < -0.5) acc = Math.min(14, mu * G * 1.05) * t;                    // braking while reversing
      else acc = power * t * Math.max(0, 1 - Math.max(0, vf) / top) * (1.2 - 0.4 * Math.max(0, vf) / top);
    } else if (t < -0.02) {
      if (vf > 0.5) acc = Math.min(14 * (this.brakeK || 1), mu * G * (this.abs ? 1.05 : 0.95) * (this.brakeK || 1)) * t; else acc = power * 0.45 * t * Math.max(0, 1 + vf / 12);
    } else if (!alive && Math.abs(vf) > 0.1) acc = -Math.sign(vf) * 1.5;
    // traction limit (traction control): drive force can't exceed what the tyres hold
    const tracLimit = mu * G * (this.isBike ? 0.9 : 1.0);
    const wheelspin = acc > tracLimit;
    if (!this.isBoat) acc = clamp(acc, -tracLimit * 1.1, tracLimit);
    this.brakeLight = t < -0.05 && vf > 0.3;
    this.reversing = vf < -0.3;
    const rolling = (loose && !sp.offroad ? S.drag * 1.6 : S.drag) + (missing ? 3 : 0);
    const drag = 0.0016 * vf * Math.abs(vf) / (this.boost > 1 ? 1.35 : 1) + rolling * Math.sign(vf) * Math.min(1, Math.abs(vf));
    vf += (acc - drag * (this.isBoat ? 6 : 1)) * dt;
    if (this.handbrake && !this.isBoat) vf -= Math.sign(vf) * Math.min(Math.abs(vf), 8 * mu * dt);
    if (Math.abs(vf) < 0.05 && Math.abs(t) < 0.02) vf = 0;
    // weight transfer: braking loads the front tyres (sharper turn-in), hard throttle unloads them (understeer)
    this.longAcc = damp(this.longAcc || 0, acc, 6, dt);
    const frontLoad = clamp(1 - this.longAcc * 0.035 * (this.mass > 3000 ? 1.4 : 1), 0.7, 1.35);
    // steering: smooth input, less lock at speed, heavy vehicles slower to respond
    const lock = (this.isBike ? 0.5 : 0.62) / (1 + Math.abs(vf) * (this.isBoat ? 0.03 : 0.045));
    const pull = (this.crumple || 0) > 0.3 ? (this.crumple - 0.3) * 0.12 : 0;
    this.steer = damp(this.steer, (this.steerIn || 0) * lock + pull, 6 * this.agility, dt);
    // lateral grip: tyre friction limited; sliding when the turn needs more than mu*g
    const gripBase = this.isBoat ? 1.6 : (this.handbrake ? 1.2 : 7.5);
    const grip = (sp.grip || 1) * gripBase * (0.35 + 0.65 * mu) * (wheelspin ? 0.75 : 1);
    vl -= vl * Math.min(1, grip * dt);
    let targetYawRate = vf * Math.tan(this.steer) / this.wheelbase * (this.handbrake ? 1.35 : 1) * frontLoad;
    const maxYaw = (mu * G * 1.15) / Math.max(4, Math.abs(vf));           // lateral accel limit -> understeer on low grip
    if (!this.isBoat && !this.handbrake) targetYawRate = clamp(targetYawRate, -maxYaw, maxYaw);
    if (this.spinKick) { targetYawRate += this.spinKick; this.spinKick *= Math.exp(-dt * 2.2); if (Math.abs(this.spinKick) < 0.01) this.spinKick = 0; }   // collision spin
    this.yawRate = damp(this.yawRate, targetYawRate, (this.isBoat ? 2 : (this.handbrake ? 5 : 10)) * this.agility, dt);
    this.yaw += this.yawRate * dt;
    const nf = this.forward(tmpV), nlx = Math.cos(this.yaw), nlz = -Math.sin(this.yaw);
    this.vel.set(nf.x * vf + nlx * vl, 0, nf.z * vf + nlz * vl);
    this.pos.x += this.vel.x * dt; this.pos.z += this.vel.z * dt;
    this.speed = vf; this.slip = Math.abs(vl) + (wheelspin ? 2 : 0);
    // gears & rpm (for sound)
    const ratio = Math.abs(vf) / top;
    this.gear = Math.min(5, 1 + Math.floor(ratio * 5.5));
    const inGear = (ratio * 5.5) % 1;
    this.rpm = damp(this.rpm, 900 + (Math.abs(this.throttle) > 0.05 ? 1500 : 0) + inGear * 5200, 8, dt);
    if (Math.abs(t) > 0.05) this.fuel = Math.max(0, this.fuel - dt * 0.012 * Math.abs(t) * power / 7);
    this.collide(dt);
  }

  collide(dt) {
    const city = this.world.city;
    const f = this.forward(tmpV);
    const half = Math.max(0, this.length / 2 - this.radius);
    const pts = this.isBike ? [0] : [-half, 0, half];
    for (const o of pts) {
      const cx = this.pos.x + f.x * o, cz = this.pos.z + f.z * o;
      const r = city.grid.resolveCircle(cx, cz, this.radius, this.pos.y);
      if (r.hit) {
        this.pos.x += r.x - cx; this.pos.z += r.z - cz;
        const vn = this.vel.x * r.nx + this.vel.z * r.nz;
        if (vn < 0) {
          this.vel.x -= (1.35) * vn * r.nx; this.vel.z -= (1.35) * vn * r.nz;
          const impact = -vn;
          if (impact > 3) this.damage(impact * impact * 2.2, r.nx, r.nz);
          this.world.events?.crash?.(this, impact);
        }
      }
    }
  }

  damage(amount, nx = 0, nz = 0) {
    if (this.dead) return;
    this.health -= amount;
    // visible damage: the body tilts and sags as it gets wrecked
    this.crumple = Math.min(1, (this.crumple || 0) + amount / 1500);
    this.dent(amount, nx, nz);
    if (this.health <= 0) { this.health = 0; this.dead = true; this.world.events?.wrecked?.(this); }
  }

  /** deform the body where it was hit: n points from the obstacle towards the car (0,0 = no direction: scratches only) */
  dent(amount, nx, nz) {
    if (!this.fx || this.isBoat) return;
    this.fx.uScratch.value = Math.min(1, this.fx.uScratch.value + amount / 900);
    if (!nx && !nz) return;
    const body = this.bodyMesh || (this.bodyMesh = (() => { let b = null, n = 0; this.model.traverse(o => { if (o.isMesh && !o.userData.wheel && !o.userData.glass && !o.userData.cabin && o.geometry.attributes.position.count > n) { n = o.geometry.attributes.position.count; b = o; } }); return b; })());
    if (!body) return;
    body.geometry.boundingBox || body.geometry.computeBoundingBox();
    const bb = body.geometry.boundingBox, c = bb.getCenter(new THREE.Vector3()), hs = bb.getSize(new THREE.Vector3()).multiplyScalar(0.5);
    this.root.updateMatrixWorld(true);
    // contact point on the side facing the obstacle, in the body's own space
    const w = new THREE.Vector3(this.pos.x - nx * 3, 0, this.pos.z - nz * 3), o0 = new THREE.Vector3(this.pos.x, 0, this.pos.z);
    body.worldToLocal(w); body.worldToLocal(o0);
    const d = w.sub(o0); d.y = 0;
    const k = 1 / Math.max(Math.abs(d.x) / hs.x, Math.abs(d.z) / hs.z, 1e-3);
    const p = new THREE.Vector3(c.x + d.x * k * 0.95, bb.min.y + hs.y * 2 * (0.32 + Math.random() * 0.3), c.z + d.z * k * 0.95);
    const r = Math.min(1.1, 0.45 + amount / 900), depth = Math.min(0.16, amount / 4000);
    let near = this.dents.find(q => q.p.distanceTo(p) < q.r * 0.6);
    if (near) { near.d = Math.min(0.18, near.d + depth * 0.7); near.r = Math.min(1.2, near.r + 0.1); }
    else { near = { p, r, d: depth }; this.dents.push(near); if (this.dents.length > 6) this.dents.sort((a, b) => b.d - a.d).length = 6; }
    this.dents.forEach((q, i) => { this.fx.uDent.value[i].set(q.p.x, q.p.y, q.p.z, q.r); this.fx.uDentD.value[i] = q.d; });
    // glass cracks once the hit is hard enough
    if (amount > 160) this.crackGlass(Math.min(1, (this.glassCrack || 0) + amount / 900));
  }
  crackGlass(k) {
    this.glassCrack = k;
    this.model.traverse(o => { if (o.userData.glass) { if (!o.userData.own) { o.material = crackedGlass(o.material); o.userData.own = true; } o.material.userData.crack.value = k; } });
  }

  sync(dt) {
    if (this.driverFig) this.driverFig.visible = !!this.driver && !this.dead && !this.cockpit;
    // interior: steering wheel, needles, lit cluster and screen (skipped far away)
    if (this.cabin === undefined) { this.cabin = this.model.getObjectByName('cabin') || null; if (this.cabin?.userData.trim != null) this.fx.uInner.value.setHex(this.cabin.userData.trim); }
    // cockpit: draw the body from inside too, so the real pillars, roof frame and door frames surround the glass
    if (this._inner !== !!this.cockpit) {
      this._inner = !!this.cockpit;
      this.model.traverse(o => { if (o.isMesh && !o.userData.glass && !o.userData.cabin && !o.userData.wheel && o.material.userData.paint) { o.material.side = this._inner ? THREE.DoubleSide : THREE.FrontSide; o.material.needsUpdate = true; } });
    }
    if (this.cabin && (this.cockpit || this.lodNear !== false)) updateInterior(this.cabin, this, !!this.driver && !this.dead && !this.noEngine, dt || 0.016);
    const city = this.world.city;
    let gy = this.isBoat ? WATER_Y - 0.25 : city.groundY(this.pos.x, this.pos.z);
    if (!this.isBoat && city.isWater(this.pos.x, this.pos.z)) gy = Math.min(this.pos.y, WATER_Y - 0.4);
    this.pos.y = damp(this.pos.y, gy, 12, dt || 1);
    const accel = dt ? (this.speed - (this.prevSpeed ?? this.speed)) / dt : 0; this.prevSpeed = this.speed;
    // body on springs: pitch under braking/acceleration, roll in corners, with overshoot (damped spring)
    if (dt) {
      const k = 90 * this.agility, c = 9;
      const pT = clamp(-accel * 0.0045, -0.05, 0.05), rT = clamp(this.yawRate * this.speed * 0.007, -0.07, 0.07);
      this.pv = (this.pv || 0) + ((pT - this.pitch) * k - (this.pv || 0) * c) * dt; this.pitch += this.pv * dt;
      if (!this.isBike && !this.isBoat) { this.rv = (this.rv || 0) + ((rT - this.roll) * k - (this.rv || 0) * c) * dt; this.roll += this.rv * dt; }
    }
    if (this.isBike) this.lean = damp(this.lean, clamp(-this.yawRate * Math.abs(this.speed) * 0.06, -0.7, 0.7), 6, dt || 1);
    if (this.isBoat) { this.bob += dt; this.roll = Math.sin(this.bob * 1.3) * 0.03 + clamp(this.yawRate * this.speed * 0.01, -0.12, 0.12); this.pitch = Math.sin(this.bob * 0.9) * 0.02 - Math.min(0.1, Math.abs(this.speed) * 0.004); }
    this.root.position.copy(this.pos);
    if (this.isBoat) this.root.position.y += Math.sin(this.bob * 1.7) * 0.06;
    this.root.rotation.set(0, 0, 0);
    this.root.rotateY(this.yaw);
    this.root.rotateX(this.pitch + (this.crumple || 0) * 0.04);
    this.root.rotateZ(this.roll + this.lean + (this.crumple || 0) * 0.03);
    // wheels
    this.wheelSpin += this.speed * (dt || 0) / 0.34;
    for (const w of this.wheels) {
      const front = w.name.includes('_F');
      w.quaternion.copy(w.userData.base);
      if (front) w.rotateY(this.steer);
      w.rotateX(this.wheelSpin);
    }
    // lights
    const night = this.world.nightK || 0;
    const engine = !!this.driver && !this.dead && !this.noEngine;
    const on = !this.dead && (this.lightsOn || (engine && night > 0.25) || (engine && (this.world.rainK || 0) > 0.4));
    // turn signals from the steering (left = +steer), hazards when broken down or wrecked-but-powered
    this.blinkT += dt || 0;
    const blink = (this.blinkT * 1.6) % 1 < 0.5 ? 1 : 0;
    const hazard = !this.dead && !engine && this.health < 300 && !this.wreck ? 1 : (this.hazard ? 1 : 0);
    let sig = 0;
    if (engine && Math.abs(this.speed) < 14) { const st = this.ai ? (this.ai.turnSig || 0) : 0; sig = st || (Math.abs(this.steer) > 0.2 ? Math.sign(this.steer) : 0); }
    const I = this.lamp.I, k = night;
    I[CH.head] = on ? 1.25 : 0;
    I[CH.drl] = engine ? (on ? 0.5 : 0.9) : 0;
    I[CH.tail] = on ? 0.75 : (engine ? 0.22 : 0);
    I[CH.brake] = engine && this.brakeLight ? 1.2 + k * 0.4 : 0;
    I[CH.rev] = engine && this.reversing ? 1.0 : 0;
    I[CH.indL] = (sig > 0 || hazard) && blink ? 1.4 : 0;
    I[CH.indR] = (sig < 0 || hazard) && blink ? 1.4 : 0;
    I[CH.pool] = on ? 0.08 + 0.2 * k : 0;
    if (this.barR) {
      const s = this.siren ? (Math.sin(performance.now() * 0.02) > 0 ? 1 : 0) : 0;
      this.barR.opacity = this.siren ? s : 0; this.barB.opacity = this.siren ? 1 - s : 0;
    }
    // smoke when badly damaged
    if (this.health < 350 && this.world.fx) this.world.fx.smoke(this, dt);
  }
}

// ======================================================================= traffic
const SIG_CYCLE = 24;   // s: NS green 9, amber 2.5, all red 0.5, EW green 9, amber 2.5, all red 0.5
export function signalPhase(t) {
  const c = ((t % SIG_CYCLE) + SIG_CYCLE) % SIG_CYCLE;
  // returns state per axis: 0 green 1 amber 2 red
  if (c < 9) return { ns: 0, ew: 2, c };
  if (c < 11.5) return { ns: 1, ew: 2, c };
  if (c < 12) return { ns: 2, ew: 2, c };
  if (c < 21) return { ns: 2, ew: 0, c };
  if (c < 23.5) return { ns: 2, ew: 1, c };
  return { ns: 2, ew: 2, c };
}

export class TrafficSystem {
  constructor(world, count = 34) {
    this.world = world; this.city = world.city; this.count = count;
    this.cars = []; this.rng = new Rng(4242); this.time = 0;
    this.sig = signalPhase(0);
  }

  async init() {
    const ids = [...new Set(TRAFFIC_MIX)];
    await Promise.all(ids.map(id => loadVehicle(id)));
    for (let k = 0; k < this.count; k++) await this.spawn(true);
  }

  /** a new AI car on a random lane near the focus (out of sight when not initial) */
  async spawn(initial = false, focus = this.world.focus) {
    const R = this.rng, city = this.city;
    for (let tries = 0; tries < 30; tries++) {
      const a = R.int(0, city.nodes.length - 1), na = city.nodes[a];
      if (na.spur) continue;
      const b = R.pick(na.edges), nb = city.nodes[b];
      if (nb.spur) continue;
      const len = Math.hypot(nb.x - na.x, nb.z - na.z), s = R.range(12, len - 20);
      const mx = na.x + (nb.x - na.x) * s / len, mz = na.z + (nb.z - na.z) * s / len;
      const d = Math.hypot(mx - focus.x, mz - focus.z);
      if (initial ? d > 260 : (d < 120 || d > 260)) continue;
      if (this.cars.some(c => c.ai && c.ai.a === a && c.ai.b === b && Math.abs(c.ai.s - s) < 12)) continue;
      const id = R.pick(TRAFFIC_MIX);
      const g = await loadVehicle(id);
      const v = new Vehicle(id, g, this.world);
      const skill = R.range(0.25, 0.85);      // most drivers here are not very experienced
      v.driver = 'ai';
      v.ai = { a, b, s, lane: R.chance(0.6) ? 0 : 1, speed: R.range(4, 9), skill,
        desired: (id === 'bus' || id === 'semi' || id === 'boxtruck' ? 10 : 13.5) * (0.75 + 0.45 * R.next()) * (0.85 + 0.3 * (1 - skill)),
        wob: R.range(0, 100), hesitate: 0, stall: 0, bump: 0, turning: null, nextB: -1, honk: 0, mistakes: 0 };
      if (v.spec.cls === 'police') v.ai.desired *= 1.1;
      this.cars.push(v);
      this.world.scene.add(v.root);
      this.placeAI(v, 0);
      return v;
    }
    return null;
  }

  laneFrame(a, b) {
    const na = this.city.nodes[a], nb = this.city.nodes[b];
    const dx = nb.x - na.x, dz = nb.z - na.z, len = Math.hypot(dx, dz);
    const fx = dx / len, fz = dz / len;
    return { na, nb, fx, fz, rx: -fz, rz: fx, len };     // right = (-fz, fx) for right-hand traffic when +z is south
  }

  lanePos(ai, s, out) {
    const F = this.laneFrame(ai.a, ai.b);
    const off = LANES[ai.lane] + Math.sin(ai.wob) * (1 - ai.skill) * 0.75;   // inexperienced drivers wander in the lane
    out.x = F.na.x + F.fx * s + F.rx * off; out.z = F.na.z + F.fz * s + F.rz * off;
    out.yaw = Math.atan2(F.fx, F.fz) + Math.cos(ai.wob) * (1 - ai.skill) * 0.04;
    return out;
  }

  pickNext(a, b) {
    const nb = this.city.nodes[b];
    const opts = nb.edges.filter(e => e !== a && !this.city.nodes[e].spur);
    if (!opts.length) return a;
    const F = this.laneFrame(a, b);
    // prefer straight on
    const straight = opts.find(e => { const G = this.laneFrame(b, e); return G.fx * F.fx + G.fz * F.fz > 0.9; });
    if (straight !== undefined && this.rng.chance(0.55)) return straight;
    return this.rng.pick(opts);
  }

  placeAI(v, dt) {
    const ai = v.ai, p = {};
    if (!ai) return;
    if (ai.turning) {
      const T = ai.turning, t = T.t, u = 1 - t;
      p.x = u * u * T.p0.x + 2 * u * t * T.p1.x + t * t * T.p2.x;
      p.z = u * u * T.p0.z + 2 * u * t * T.p1.z + t * t * T.p2.z;
      const dx = 2 * u * (T.p1.x - T.p0.x) + 2 * t * (T.p2.x - T.p1.x), dz = 2 * u * (T.p1.z - T.p0.z) + 2 * t * (T.p2.z - T.p1.z);
      p.yaw = Math.atan2(dx, dz);
    } else this.lanePos(ai, ai.s, p);
    const prev = v.pos.clone();
    v.pos.set(p.x, this.city.groundY(p.x, p.z), p.z);
    const dyaw = angDiff(v.yaw, p.yaw);
    v.yaw = p.yaw;
    if (dt > 0) { v.vel.set((v.pos.x - prev.x) / dt, 0, (v.pos.z - prev.z) / dt); v.yawRate = dyaw / dt; }
    v.speed = ai.speed;
    v.steer = damp(v.steer, clamp(v.yawRate * 0.35, -0.5, 0.5), 6, dt || 1);
    v.sync(dt);
  }

  /** distance to the nearest obstacle ahead in this car's path (cars, player, pedestrians) */
  gapAhead(v, obstacles) {
    const f = v.forward(new THREE.Vector3());
    let best = 60, other = null;
    const test = (x, z, w, o) => {
      const dx = x - v.pos.x, dz = z - v.pos.z, along = dx * f.x + dz * f.z;
      if (along <= 0 || along > 60) return;
      const lat = Math.abs(dx * f.z - dz * f.x);
      if (lat < 1.2 + w) { const g = along - v.length / 2 - (o ? o.length / 2 : 0.4); if (g < best) { best = g; other = o; } }
    };
    for (const c of this.cars) if (c !== v) test(c.pos.x, c.pos.z, c.width * 0.4, c);
    for (const o of obstacles) test(o.x, o.z, o.r || 0.4, o.vehicle || null);
    return { gap: best, other };
  }

  update(dt, obstacles) {
    this.time += dt;
    this.sig = signalPhase(this.time);
    this.city.setSignals(this.sig.ns, this.sig.ew);
    const focus = this.world.focus;
    for (let i = this.cars.length - 1; i >= 0; i--) {
      const v = this.cars[i], ai = v.ai;
      const d = Math.hypot(v.pos.x - focus.x, v.pos.z - focus.z);
      if (d > 300 || (!ai && v.driver !== 'player' && d > 160)) {
        if (v.driver === 'player' || v.keep) { continue; }
        this.world.scene.remove(v.root); this.cars.splice(i, 1);
        this.spawn(false);
        continue;
      }
      v.root.visible = d < 240;
      if (!ai) { if (v.driver === 'racer' || v.driver === 'police') continue; if (v.driver !== 'player') { v.control(0, 0, true); v.physics(dt); v.sync(dt); } continue; }   // wrecked / abandoned
      this.drive(v, dt, obstacles, d);
    }
  }

  drive(v, dt, obstacles, dist) {
    const ai = v.ai, R = this.rng;
    if (!ai) return;
    ai.wob += dt * (0.4 + (1 - ai.skill) * 0.7);
    const { gap, other } = this.gapAhead(v, obstacles);
    let target = ai.desired;
    // inexperienced drivers misjudge gaps: they react as if the obstacle were further away
    const misjudge = (1 - ai.skill) * 7;
    const g = gap - misjudge;
    const safe = 3 + ai.speed * (1.1 + ai.skill * 0.6);
    if (g < safe) target = Math.max(0, ai.speed * (g / safe) - 1.5);
    // signals: stop line before the junction
    if (!ai.turning) {
      const F = this.laneFrame(ai.a, ai.b);
      const toStop = F.len - ROAD / 2 - 2.5 - ai.s;
      const axis = Math.abs(F.fx) < 0.5 ? 'ns' : 'ew';
      const st = this.sig[axis];
      if (toStop > 0 && toStop < 40) {
        let stop = st === 2;
        if (st === 1) stop = toStop > ai.speed * (0.8 + ai.skill) ;   // some run the amber
        if (st === 0 && ai.hesitate > 0) stop = true;
        if (stop) target = Math.min(target, Math.max(0, (toStop - 0.5) * (0.35 + ai.skill * 0.3)));
      }
      if (st === 2 && toStop > -1 && toStop < 1 && ai.speed < 0.5 && R.chance(dt * 0.3)) ai.hesitate = R.range(0.3, 2.5) * (1.2 - ai.skill);   // slow to go at green
    }
    if (ai.hesitate > 0 && this.sig) ai.hesitate -= dt;
    // the occasional stall
    if (ai.stall > 0) { ai.stall -= dt; target = 0; }
    else if (R.chance(dt * 0.004 * (1 - ai.skill))) ai.stall = R.range(1.5, 3.5);
    if (ai.bump > 0) { ai.bump -= dt; target = 0; }
    // acceleration: late, harsh braking for low skill
    const accel = target > ai.speed ? 2.2 + ai.skill : -(3 + (1 - ai.skill) * 5);
    ai.speed = Math.max(0, ai.speed + clamp(target - ai.speed, -Math.abs(accel) * dt * 3, Math.abs(accel) * dt) );
    if (target < ai.speed) ai.speed = Math.max(target, ai.speed + accel * dt);
    v.brakeLight = target < ai.speed - 0.5 || ai.speed < 0.3;
    // fender-bender: they closed the gap too much
    if (gap < 0.4 && ai.speed > 2.5 && ai.bump <= 0) {
      ai.bump = R.range(2, 4); ai.mistakes++;
      if (other) { other.damage?.(ai.speed * 30); if (other.ai) other.ai.bump = R.range(2, 4); }
      v.damage(ai.speed * 30);
      this.world.events?.fenderBender?.(v, other);
      ai.speed = 0;
    }
    if (gap < 6 && ai.speed < 0.5 && (ai.honk -= dt) < 0) { ai.honk = R.range(3, 7); this.world.events?.honk?.(v); }
    // advance along the lane / turn
    const step = ai.speed * dt;
    if (ai.turning) {
      ai.turning.t += step / ai.turning.len;
      if (ai.turning.t >= 1) { ai.a = ai.turning.from; ai.b = ai.turning.to; ai.s = ai.turning.s0; ai.turning = null; ai.turnSig = 0; }
    } else {
      ai.s += step;
      const F = this.laneFrame(ai.a, ai.b);
      const endS = F.len - ROAD / 2 - 1;
      // decide the next road ~35 m early and indicate (most drivers do; beginners sometimes forget)
      if (ai.s >= endS - 35 && ai.plan === undefined) {
        ai.plan = this.pickNext(ai.a, ai.b);
        const G0 = this.laneFrame(ai.b, ai.plan), cr = F.fx * G0.fx + F.fz * G0.fz;
        ai.turnSig = cr < 0.5 && R.chance(0.85) ? Math.sign(G0.fx * F.fz - G0.fz * F.fx) : 0;
      }
      if (ai.s >= endS) {
        const next = ai.plan !== undefined ? ai.plan : this.pickNext(ai.a, ai.b); ai.plan = undefined;
        const p0 = {}; this.lanePos(ai, endS, p0);
        const G = this.laneFrame(ai.b, next);
        const s0 = ROAD / 2 + 1;
        const lane = ai.lane;
        const off = LANES[lane];
        const p2 = { x: G.na.x + G.fx * s0 + G.rx * off, z: G.na.z + G.fz * s0 + G.rz * off };
        // control point: intersection of the two lane lines (wide turns for beginners)
        const wide = (1 - ai.skill) * 2.5;
        const p1 = { x: (p0.x + F.fx * (ROAD / 2)) + G.fx * 0 , z: (p0.z + F.fz * (ROAD / 2)) };
        const cross = F.fx * G.fx + F.fz * G.fz;
        if (cross < 0.5) { p1.x = p0.x + F.fx * (Math.abs(p2.x - p0.x) * Math.abs(F.fx) + Math.abs(p2.z - p0.z) * Math.abs(F.fz)) ; p1.z = p0.z + F.fz * (Math.abs(p2.x - p0.x) * Math.abs(F.fx) + Math.abs(p2.z - p0.z) * Math.abs(F.fz)); p1.x += F.fx * wide; p1.z += F.fz * wide; }
        else { p1.x = (p0.x + p2.x) / 2; p1.z = (p0.z + p2.z) / 2; }
        const len = Math.hypot(p1.x - p0.x, p1.z - p0.z) + Math.hypot(p2.x - p1.x, p2.z - p1.z);
        ai.turning = { p0, p1, p2, t: 0, len: Math.max(1, len), from: ai.b, to: next, s0 };
      }
    }
    this.placeAI(v, dt);
  }

  /** player crashed into / carjacks this car: it stops being an AI car */
  release(v) {
    if (!v.ai) return;
    v.ai = null; v.driver = null;
  }
  nearest(x, z, r) {
    let best = null, bd = r * r;
    for (const c of this.cars) { const d = (c.pos.x - x) ** 2 + (c.pos.z - z) ** 2; if (d < bd && c.driver !== 'player' && c.driver !== 'racer') { bd = d; best = c; } }
    return best;
  }
}
