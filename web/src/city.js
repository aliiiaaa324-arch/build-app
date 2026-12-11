// Procedural original city "Port Solano": a 10 x 10 block grid with districts (downtown towers, shopping streets,
// residential houses, luxury villas, industrial warehouses, parks), a river with bridges, a beach and ocean, a
// perimeter highway, an airport; roads with lane markings and crosswalks, sidewalks, traffic signals, street lamps,
// street name signs, palms and trees, enterable businesses (POIs), ATMs, gas stations, a parking garage.
// Geometry is merged per material and per chunk to keep draw calls low on mobile.
import * as THREE from 'three';
import { Ocean, waveHeight } from './ocean.js';
import { Rng, StaticGrid, textTexture } from './util.js';
import { tex } from './human.js';

export const N = 10, BLOCK = 90, ROAD = 16, PITCH = BLOCK + ROAD, SIZE = N * PITCH;
export const LANES = [2.0, 5.6];            // lane centre offsets from the road axis (right-hand traffic)
export const WATER_Y = -0.9;
export const BEACH_X0 = SIZE + ROAD / 2, OCEAN_X = SIZE + 90;
export const RIVER_J = 7, RIVER_Z0 = RIVER_J * PITCH + ROAD / 2, RIVER_Z1 = (RIVER_J + 1) * PITCH - ROAD / 2;
export const AIRPORT = { x0: 150, x1: 950, z0: SIZE + 30, z1: SIZE + 330 };

const STREETS_NS = ['Harbor Ave', '1st Ave', 'Palm Ave', 'Mercer St', 'Grand Ave', 'Central Ave', 'Bay St', 'Coral Ave', 'Vista Blvd', 'Marina Ave', 'Ocean Drive'];
const STREETS_EW = ['North Hwy', 'Sunset Blvd', 'Elm St', 'Lincoln Rd', 'King St', 'Market St', 'Union St', 'River Rd', 'Canal St', 'Dock St', 'South Hwy'];

export function district(i, j) {
  if (j === RIVER_J) return 'river';
  if ((i === 2 && j === 2) || (i === 5 && j === 6) || (i === 8 && j === 5) || (i === 1 && j === 5)) return 'park';
  if (i >= 4 && i <= 6 && j >= 3 && j <= 5) return 'downtown';
  if (i >= 7 && j <= 3) return 'luxury';
  if (i <= 3 && j <= 6) return 'residential';
  if (i <= 4 && j >= 8) return 'industrial';
  return 'commercial';
}

// enterable / interactive places: [type, name, block i, block j, side (0 S,1 N,2 W,3 E), lot]
export const POI_DEFS = [
  ['clothing', 'Threadline', 4, 2, 0, 1], ['clothing', 'Vela Boutique', 8, 4, 0, 1],
  ['supermarket', 'FreshCo Market', 3, 6, 0, 1], ['electronics', 'Circuit Hub', 6, 2, 0, 0],
  ['guns', 'Ironside Arms', 2, 8, 1, 1], ['jewelry', 'Aurum Jewels', 7, 4, 1, 1],
  ['dealer', 'Solano Motors', 6, 8, 1, 1], ['convenience', '24/7 Quickstop', 3, 2, 3, 1],
  ['convenience', 'Corner Mart', 7, 9, 0, 0], ['barber', 'Fade Factory', 6, 6, 0, 2],
  ['fastfood', 'Burger Bay', 4, 6, 0, 0], ['pizza', 'Nonna Pizza', 7, 6, 0, 1], ['cafe', 'Bean & Leaf', 5, 2, 1, 2],
  ['restaurant', 'Maison Azur', 8, 3, 1, 1], ['hotel', 'Solano Grand Hotel', 5, 4, 0, 0],
  ['police', 'Police Department', 3, 4, 3, 1], ['hospital', 'St. Mary Hospital', 6, 1, 0, 1],
  ['club', 'Club Neon', 9, 6, 2, 1], ['garage', 'Parking Garage', 4, 9, 1, 0],
  ['bank', 'First Solano Bank', 4, 4, 0, 1], ['apartment', 'Bayview Apartment', 8, 0, 0, 1],
  ['apartment', 'Elm St Condo', 1, 2, 0, 1], ['business', 'Sparkle Car Wash', 2, 9, 1, 0],
  ['business', 'Downtown Laundromat', 7, 8, 0, 2], ['streetfood', 'Taco Truck', 9, 8, 2, 0],
  ['streetfood', 'Hot Dog Stand', 10, 4, 2, 0],
];
const POI_COLORS = { clothing: '#e84393', supermarket: '#2ecc71', electronics: '#3498db', guns: '#c0392b', jewelry: '#f1c40f', dealer: '#e67e22',
  convenience: '#16a085', barber: '#9b59b6', fastfood: '#e74c3c', pizza: '#d35400', cafe: '#a0522d', restaurant: '#8e44ad', hotel: '#d4af37',
  police: '#2c3e9e', hospital: '#e0e0e0', club: '#ff00cc', garage: '#7f8c8d', bank: '#27ae60', apartment: '#1abc9c', business: '#f39c12', streetfood: '#ff9f43' };
export { POI_COLORS };

class Batch {   // merged geometry for one material
  constructor() { this.p = []; this.n = []; this.uv = []; this.idx = []; }
  quad(a, b, c, d, n, uvs) {
    const o = this.p.length / 3;
    for (const v of [a, b, c, d]) this.p.push(v[0], v[1], v[2]);
    for (let k = 0; k < 4; k++) this.n.push(n[0], n[1], n[2]);
    this.uv.push(...uvs);
    this.idx.push(o, o + 1, o + 2, o, o + 2, o + 3);
  }
  /** box with walls (u by length / tw, v by height / th) and optional top into `top` batch */
  box(x0, x1, z0, z1, y0, y1, tw = 12, th = 12, top = null, u0 = 0) {
    const h = (y1 - y0) / th;
    const lx = (x1 - x0) / tw, lz = (z1 - z0) / tw;
    this.quad([x0, y0, z1], [x1, y0, z1], [x1, y1, z1], [x0, y1, z1], [0, 0, 1], [u0, 0, u0 + lx, 0, u0 + lx, h, u0, h]);
    this.quad([x1, y0, z0], [x0, y0, z0], [x0, y1, z0], [x1, y1, z0], [0, 0, -1], [u0, 0, u0 + lx, 0, u0 + lx, h, u0, h]);
    this.quad([x1, y0, z1], [x1, y0, z0], [x1, y1, z0], [x1, y1, z1], [1, 0, 0], [u0, 0, u0 + lz, 0, u0 + lz, h, u0, h]);
    this.quad([x0, y0, z0], [x0, y0, z1], [x0, y1, z1], [x0, y1, z0], [-1, 0, 0], [u0, 0, u0 + lz, 0, u0 + lz, h, u0, h]);
    if (top) top.quad([x0, y1, z1], [x1, y1, z1], [x1, y1, z0], [x0, y1, z0], [0, 1, 0], [x0 / 8, z1 / 8, x1 / 8, z1 / 8, x1 / 8, z0 / 8, x0 / 8, z0 / 8]);
  }
  flat(x0, x1, z0, z1, y, scale = 8) {
    this.quad([x0, y, z1], [x1, y, z1], [x1, y, z0], [x0, y, z0], [0, 1, 0], [x0 / scale, z1 / scale, x1 / scale, z1 / scale, x1 / scale, z0 / scale, x0 / scale, z0 / scale]);
  }
  mesh(mat) {
    if (!this.idx.length) return null;
    const g = new THREE.BufferGeometry();
    g.setAttribute('position', new THREE.Float32BufferAttribute(this.p, 3));
    g.setAttribute('normal', new THREE.Float32BufferAttribute(this.n, 3));
    g.setAttribute('uv', new THREE.Float32BufferAttribute(this.uv, 2));
    g.setIndex(this.p.length / 3 > 65535 ? new THREE.Uint32BufferAttribute(this.idx, 1) : new THREE.Uint16BufferAttribute(this.idx, 1));
    g.computeBoundingSphere();
    const m = new THREE.Mesh(g, mat); m.receiveShadow = true; m.castShadow = true;
    return m;
  }
}

export class City {
  constructor(scene) {
    this.scene = scene;
    this.group = new THREE.Group(); scene.add(this.group);
    this.grid = new StaticGrid(32);
    this.pois = []; this.atms = []; this.pumps = []; this.benches = []; this.parking = []; this.boatSpawns = [];
    this.lampMats = []; this.windowMats = []; this.signMats = [];
    this.rng = new Rng(77);
    this.build();
  }

  roadName(axis, k) { return axis === 'ns' ? STREETS_NS[k] : STREETS_EW[k]; }
  /** nearest street name (for the HUD) */
  streetAt(x, z) {
    const kx = Math.round(x / PITCH), kz = Math.round(z / PITCH);
    const dx = Math.abs(x - kx * PITCH), dz = Math.abs(z - kz * PITCH);
    if (dx < dz) return STREETS_NS[Math.max(0, Math.min(N, kx))];
    return STREETS_EW[Math.max(0, Math.min(N, kz))];
  }
  districtAt(x, z) {
    if (x > BEACH_X0) return x > OCEAN_X ? 'Ocean' : 'Solano Beach';
    if (z > SIZE + 20) return 'Airport';
    const i = Math.floor(x / PITCH), j = Math.floor(z / PITCH);
    if (i < 0 || j < 0 || i >= N || j >= N) return 'Outskirts';
    return { river: 'Solano River', park: 'City Park', downtown: 'Downtown', luxury: 'Coral Heights', residential: 'Westside', industrial: 'Industrial Docks', commercial: 'Midtown' }[district(i, j)];
  }
  isWater(x, z) {
    if (x > OCEAN_X || x < -60 || z < -60) return true;
    if (z > RIVER_Z0 && z < RIVER_Z1 && x > -60) {
      const k = Math.round(x / PITCH);
      if (Math.abs(x - k * PITCH) < ROAD / 2 && k >= 0 && k <= N) return false;   // bridge
      return true;
    }
    return false;
  }
  groundY(x, z) {
    if (this.isWater(x, z)) return WATER_Y - 1.2;
    if (x > OCEAN_X - 20 && x <= OCEAN_X) return WATER_Y * (x - (OCEAN_X - 20)) / 20;
    const i = Math.floor(x / PITCH), j = Math.floor(z / PITCH);
    if (i >= 0 && j >= 0 && i < N && j < N) {
      const lx = x - i * PITCH, lz = z - j * PITCH;
      if (lx > ROAD / 2 && lx < PITCH - ROAD / 2 && lz > ROAD / 2 && lz < PITCH - ROAD / 2) return 0.15;
    }
    return 0;
  }
  onRoad(x, z) {
    const dx = Math.abs(x - Math.round(x / PITCH) * PITCH), dz = Math.abs(z - Math.round(z / PITCH) * PITCH);
    return (dx < ROAD / 2 && z > -ROAD && z < SIZE + ROAD) || (dz < ROAD / 2 && x > -ROAD && x < SIZE + ROAD);
  }

  addCollider(x0, x1, z0, z1, h, extra = {}) { const b = { x0, x1, z0, z1, h, ...extra }; this.grid.add(b); return b; }

  build() {
    const R = this.rng;
    // ---------------- materials
    const roadMat = new THREE.MeshStandardMaterial({ map: tex('ph_road_diff.jpg', true, [1, 1]), normalMap: tex('ph_road_nrm.jpg', false, [1, 1]), roughness: 0.9 });
    const walkMat = new THREE.MeshStandardMaterial({ map: tex('ph_walk_mia_diff.jpg', true, [1, 1]), normalMap: tex('ph_walk_mia_nrm.jpg', false, [1, 1]), roughness: 0.85 });
    const grassMat = new THREE.MeshStandardMaterial({ map: tex('ph_grass_diff.jpg', true, [1, 1]), normalMap: tex('ph_grass_nrm.jpg', false, [1, 1]), roughness: 1 });
    const sandMat = new THREE.MeshStandardMaterial({ map: tex('ph_sand_diff.jpg', true, [1, 1]), normalMap: tex('ph_sand_nrm.jpg', false, [1, 1]), roughness: 1 });
    const plazaMat = new THREE.MeshStandardMaterial({ map: tex('ph_plaza_diff.jpg', true, [1, 1]), normalMap: tex('ph_plaza_nrm.jpg', false, [1, 1]), roughness: 0.8 });
    const tarmacMat = new THREE.MeshStandardMaterial({ color: 0x55585c, roughness: 0.92, map: tex('ph_road_diff.jpg', true, [1, 1]) });
    const markMat = new THREE.MeshStandardMaterial({ color: 0xeeeeee, roughness: 0.6, polygonOffset: true, polygonOffsetFactor: -2 });
    const yellowMat = new THREE.MeshStandardMaterial({ color: 0xe8b520, roughness: 0.6, polygonOffset: true, polygonOffsetFactor: -2 });
    const roofMat = new THREE.MeshStandardMaterial({ color: 0x55575a, roughness: 0.95 });
    const facades = [0, 1, 2, 3, 4].map(k => {
      const m = new THREE.MeshStandardMaterial({ map: tex(`fc_${k}_d.jpg`, true, [1, 1]), normalMap: tex(`fc_${k}_n.jpg`, false, [1, 1]), emissiveMap: tex(`fc_${k}_e.jpg`, true, [1, 1]),
        emissive: new THREE.Color(0xffd9a0), emissiveIntensity: 0, roughness: 0.75, metalness: 0.05 });
      this.windowMats.push(m); return m;
    });
    const tints = [0xffffff, 0xf2e6d8, 0xe8f0f5, 0xf7e9e0, 0xe6e9ee, 0xfff3e0, 0xf5dccf, 0xdfe9df];
    const houseMats = [0xf3e3c3, 0xe7c9b0, 0xd9e4e8, 0xf6f1e7, 0xe8d6e0, 0xcfe0cf].map(c => new THREE.MeshStandardMaterial({ color: c, roughness: 0.85, map: tex('fc_1_d.jpg', true, [1, 1]) }));
    const tileRoof = new THREE.MeshStandardMaterial({ color: 0x9a4b32, roughness: 0.8 });
    this.mats = { roadMat, walkMat, grassMat, sandMat, facades, markMat, tarmacMat };

    const B = { road: new Batch(), walk: new Batch(), grass: new Batch(), sand: new Batch(), plaza: new Batch(), mark: new Batch(), yellow: new Batch(),
      roof: new Batch(), tarmac: new Batch(), tile: new Batch(), house: houseMats.map(() => new Batch()), fac: facades.map(() => new Batch()) };
    // record every lawn rectangle (for the 3D grass field)
    this.grassRects = [];
    { const gf = B.grass.flat.bind(B.grass); B.grass.flat = (x0, x1, z0, z1, y, sc) => { this.grassRects.push([Math.min(x0, x1), Math.max(x0, x1), Math.min(z0, z1), Math.max(z0, z1), y]); return gf(x0, x1, z0, z1, y, sc); }; }

    // ---------------- roads: N-S and E-W strips, intersections
    const ext = ROAD / 2;
    for (let k = 0; k <= N; k++) {
      const c = k * PITCH;
      B.road.flat(c - ext, c + ext, -ext, SIZE + ext, 0.0, 10);
      B.road.flat(-ext, SIZE + ext, c - ext, c + ext, 0.001, 10);
    }
    // lane markings: centre double yellow, white dashed lane dividers, crosswalks and stop lines
    for (let k = 0; k <= N; k++) {
      const c = k * PITCH;
      for (let m = 0; m < N; m++) {
        const a = m * PITCH + ext + 3, b = (m + 1) * PITCH - ext - 3;
        // N-S road at x=c
        B.yellow.flat(c - 0.25, c - 0.1, a, b, 0.012); B.yellow.flat(c + 0.1, c + 0.25, a, b, 0.012);
        for (let z = a; z < b - 3; z += 9) { B.mark.flat(c - 3.85, c - 3.7, z, z + 3, 0.012); B.mark.flat(c + 3.7, c + 3.85, z, z + 3, 0.012); }
        // E-W road at z=c
        B.yellow.flat(a, b, c - 0.25, c - 0.1, 0.013); B.yellow.flat(a, b, c + 0.1, c + 0.25, 0.013);
        for (let x = a; x < b - 3; x += 9) { B.mark.flat(x, x + 3, c - 3.85, c - 3.7, 0.013); B.mark.flat(x, x + 3, c + 3.7, c + 3.85, 0.013); }
      }
      for (let m = 0; m <= N; m++) {
        const x = k * PITCH, z = m * PITCH;
        // zebra crossings on the four arms of each intersection
        for (let s = -ext + 0.6; s < ext - 0.6; s += 1.4) {
          B.mark.flat(x + s, x + s + 0.7, z - ext - 3, z - ext - 0.4, 0.014); B.mark.flat(x + s, x + s + 0.7, z + ext + 0.4, z + ext + 3, 0.014);
          B.mark.flat(x - ext - 3, x - ext - 0.4, z + s, z + s + 0.7, 0.014); B.mark.flat(x + ext + 0.4, x + ext + 3, z + s, z + s + 0.7, 0.014);
        }
      }
    }
    // ---------------- ground outside the grid: beach, ocean, airport, outskirts grass
    // beach: dry sand, then a shelf that slopes under the waves (waterline at OCEAN_X) and a deeper sea floor
    B.sand.flat(BEACH_X0, OCEAN_X - 20, -200, SIZE + 400, 0.0, 12);
    const slope = (xa, ya, xb, yb) => { const n = new THREE.Vector3(ya - yb, xb - xa, 0).normalize();
      B.sand.quad([xa, ya, SIZE + 400], [xb, yb, SIZE + 400], [xb, yb, -200], [xa, ya, -200], [n.x, n.y, 0], [xa / 12, (SIZE + 400) / 12, xb / 12, (SIZE + 400) / 12, xb / 12, -200 / 12, xa / 12, -200 / 12]); };
    slope(OCEAN_X - 20, 0, OCEAN_X, WATER_Y); slope(OCEAN_X, WATER_Y, OCEAN_X + 60, -3.6); slope(OCEAN_X + 60, -3.6, OCEAN_X + 400, -12);
    B.grass.flat(-400, -ext, -400, SIZE + 400, -0.01, 12);
    B.grass.flat(-ext, BEACH_X0, -400, -ext, -0.01, 12);
    B.grass.flat(-ext, BEACH_X0, SIZE + ext, SIZE + 400, -0.01, 12);
    B.tarmac.flat(AIRPORT.x0, AIRPORT.x1, AIRPORT.z0, AIRPORT.z1, 0.005, 14);
    // runway markings
    for (let x = AIRPORT.x0 + 40; x < AIRPORT.x1 - 40; x += 30) B.mark.flat(x, x + 16, AIRPORT.z0 + 199, AIRPORT.z0 + 201, 0.012);
    B.mark.flat(AIRPORT.x0 + 20, AIRPORT.x1 - 20, AIRPORT.z0 + 178, AIRPORT.z0 + 179, 0.012);
    B.mark.flat(AIRPORT.x0 + 20, AIRPORT.x1 - 20, AIRPORT.z0 + 221, AIRPORT.z0 + 222, 0.012);
    // airport access road
    B.road.flat(5 * PITCH - ext, 5 * PITCH + ext, SIZE + ext, AIRPORT.z0, 0.0, 10);
    // terminal
    B.fac[4].box(AIRPORT.x0 + 60, AIRPORT.x0 + 360, AIRPORT.z0 + 10, AIRPORT.z0 + 70, 0, 18, 14, 9, B.roof);
    this.addCollider(AIRPORT.x0 + 60, AIRPORT.x0 + 360, AIRPORT.z0 + 10, AIRPORT.z0 + 70, 18);
    // control tower
    B.fac[2].box(AIRPORT.x0 + 420, AIRPORT.x0 + 432, AIRPORT.z0 + 20, AIRPORT.z0 + 32, 0, 42, 6, 6, B.roof);
    this.addCollider(AIRPORT.x0 + 420, AIRPORT.x0 + 432, AIRPORT.z0 + 20, AIRPORT.z0 + 32, 42);
    this.airliners = [[AIRPORT.x0 + 120, AIRPORT.z0 + 115, Math.PI], [AIRPORT.x0 + 260, AIRPORT.z0 + 115, Math.PI], [AIRPORT.x0 + 600, AIRPORT.z0 + 200, Math.PI / 2]];
    // water: ocean and river
    this.makeWater();

    // ---------------- blocks
    this.lotDoors = [];
    const poiAt = new Map(POI_DEFS.map(d => [`${d[2]},${d[3]},${d[4]},${d[5]}`, d]));
    this.trees = []; this.palms = []; this.lamps = []; this.signals = [];
    for (let i = 0; i < N; i++) for (let j = 0; j < N; j++) {
      const d = district(i, j);
      const x0 = i * PITCH + ext, x1 = (i + 1) * PITCH - ext, z0 = j * PITCH + ext, z1 = (j + 1) * PITCH - ext;
      if (d === 'river') continue;
      // sidewalk ring (raised plate) + kerb
      B.walk.box(x0, x1, z0, z1, 0, 0.15, 4, 1, null);
      const inner = 4.5;
      if (d === 'park') {
        B.walk.flat(x0, x1, z0, z1, 0.15, 6);
        B.grass.flat(x0 + inner, x1 - inner, z0 + inner, z1 - inner, 0.16, 10);
        B.plaza.flat((x0 + x1) / 2 - 2.5, (x0 + x1) / 2 + 2.5, z0 + inner, z1 - inner, 0.17, 4);
        B.plaza.flat(x0 + inner, x1 - inner, (z0 + z1) / 2 - 2.5, (z0 + z1) / 2 + 2.5, 0.171, 4);
        for (let k = 0; k < 18; k++) {
          const tx = R.range(x0 + 8, x1 - 8), tz = R.range(z0 + 8, z1 - 8);
          if (Math.abs(tx - (x0 + x1) / 2) < 5 || Math.abs(tz - (z0 + z1) / 2) < 5) continue;
          this.trees.push([tx, tz, R.range(0.8, 1.3)]);
        }
        for (const [bx, bz, yaw] of [[(x0 + x1) / 2 + 4, (z0 + z1) / 2 + 12, -Math.PI / 2], [(x0 + x1) / 2 - 4, (z0 + z1) / 2 - 12, Math.PI / 2], [(x0 + x1) / 2 + 12, (z0 + z1) / 2 + 4, Math.PI]])
          this.benches.push({ x: bx, z: bz, yaw });
        continue;
      }
      B.walk.flat(x0, x1, z0, z1, 0.15, 6);
      const lots = [];
      if (d === 'downtown') {
        const m = (x0 + x1) / 2, n = (z0 + z1) / 2;
        for (const [a, b, c, e, side, lot] of [[x0 + inner, m - 1, n + 1, z1 - inner, 0, 0], [m + 1, x1 - inner, n + 1, z1 - inner, 0, 1], [x0 + inner, m - 1, z0 + inner, n - 1, 1, 0], [m + 1, x1 - inner, z0 + inner, n - 1, 1, 1]])
          lots.push({ x0: a, x1: b, z0: c, z1: e, side, lot, h: R.range(55, 165), kind: 'tower' });
      } else if (d === 'industrial') {
        lots.push({ x0: x0 + inner, x1: x1 - inner, z0: (z0 + z1) / 2 + 3, z1: z1 - inner, side: 0, lot: 0, h: R.range(10, 14), kind: 'warehouse' });
        lots.push({ x0: x0 + inner, x1: x1 - inner, z0: z0 + inner, z1: (z0 + z1) / 2 - 3, side: 1, lot: 0, h: R.range(9, 13), kind: 'warehouse' });
      } else if (d === 'residential' || d === 'luxury') {
        const n = d === 'luxury' ? 2 : 3, w = (x1 - x0 - 2 * inner) / n;
        for (let a = 0; a < n; a++) for (let b = 0; b < n; b++) {
          if (n === 3 && a === 1 && b === 1) continue;
          const lx0 = x0 + inner + a * w, lz0 = z0 + inner + b * w;
          const side = b === n - 1 ? 0 : (b === 0 ? 1 : (a === 0 ? 2 : 3));
          lots.push({ x0: lx0, x1: lx0 + w, z0: lz0, z1: lz0 + w, side, lot: a, h: 0, kind: d === 'luxury' ? 'villa' : 'house' });
        }
      } else {   // commercial: 3 lots per side around a courtyard
        const w = (x1 - x0 - 2 * inner) / 3, dep = 26;
        for (let k = 0; k < 3; k++) {
          lots.push({ x0: x0 + inner + k * w, x1: x0 + inner + (k + 1) * w - 1, z0: z1 - inner - dep, z1: z1 - inner, side: 0, lot: k, h: R.range(12, 40), kind: 'shop' });
          lots.push({ x0: x0 + inner + k * w, x1: x0 + inner + (k + 1) * w - 1, z0: z0 + inner, z1: z0 + inner + dep, side: 1, lot: k, h: R.range(12, 40), kind: 'shop' });
        }
        const zm0 = z0 + inner + dep + 1, zm1 = z1 - inner - dep - 1, wz = (zm1 - zm0) / 2;
        for (let k = 0; k < 2; k++) {
          lots.push({ x0: x0 + inner, x1: x0 + inner + dep, z0: zm0 + k * wz, z1: zm0 + (k + 1) * wz - 1, side: 2, lot: k, h: R.range(12, 30), kind: 'shop' });
          lots.push({ x0: x1 - inner - dep, x1: x1 - inner, z0: zm0 + k * wz, z1: zm0 + (k + 1) * wz - 1, side: 3, lot: k, h: R.range(12, 30), kind: 'shop' });
        }
      }
      for (const L of lots) {
        const key = `${i},${j},${L.side},${L.lot}`;
        const poi = poiAt.get(key);
        this.buildLot(B, L, d, poi, i, j, tints);
      }
      // street trees / palms on sidewalks
      for (let s = x0 + 10; s < x1 - 6; s += 18) {
        const list = (d === 'luxury' || i >= 8) ? this.palms : this.trees;
        list.push([s, z1 - 1.6, R.range(0.85, 1.15)]); list.push([s + 6, z0 + 1.6, R.range(0.85, 1.15)]);
      }
    }
    // beach palms, umbrellas
    for (let z = -150; z < SIZE + 300; z += 22) {
      if (z > RIVER_Z0 - 10 && z < RIVER_Z1 + 10) continue;
      this.palms.push([BEACH_X0 + 12 + this.rng.range(-3, 3), z + this.rng.range(-4, 4), this.rng.range(0.9, 1.25)]);
    }
    // walls along the river (embankment) and bridge rails
    const rail = new Batch();
    for (let k = 0; k <= N; k++) {
      const c = k * PITCH;
      rail.box(c - ext - 0.3, c - ext, RIVER_Z0 - 0.5, RIVER_Z1 + 0.5, 0, 1.1, 2, 1);
      rail.box(c + ext, c + ext + 0.3, RIVER_Z0 - 0.5, RIVER_Z1 + 0.5, 0, 1.1, 2, 1);
      this.addCollider(c - ext - 0.3, c - ext, RIVER_Z0, RIVER_Z1, 1.1, { rail: true });
      this.addCollider(c + ext, c + ext + 0.3, RIVER_Z0, RIVER_Z1, 1.1, { rail: true });
      if (k < N) {   // embankment walls
        const a = c + ext, b = c + PITCH - ext;
        rail.box(a, b, RIVER_Z0 - 0.4, RIVER_Z0, -2.2, 0.9, 2, 1); rail.box(a, b, RIVER_Z1, RIVER_Z1 + 0.4, -2.2, 0.9, 2, 1);
        this.addCollider(a, b, RIVER_Z0 - 0.4, RIVER_Z0, 0.9, { rail: true }); this.addCollider(a, b, RIVER_Z1, RIVER_Z1 + 0.4, 0.9, { rail: true });
      }
    }
    const railMesh = rail.mesh(new THREE.MeshStandardMaterial({ color: 0xb8b2a6, roughness: 0.8, map: tex('ph_plaza_diff.jpg', true, [1, 1]) }));
    this.group.add(railMesh);

    // ---------------- assemble meshes
    const add = (b, m) => { const mesh = b.mesh(m); if (mesh) { this.group.add(mesh); mesh.castShadow = false; } return mesh; };
    add(B.road, roadMat); add(B.walk, walkMat); add(B.grass, grassMat); add(B.sand, sandMat); add(B.plaza, plazaMat); add(B.tarmac, tarmacMat);
    add(B.mark, markMat); add(B.yellow, yellowMat);
    const casters = [];
    B.fac.forEach((b, k) => casters.push(add(b, facades[k])));
    B.house.forEach((b, k) => casters.push(add(b, houseMats[k])));
    casters.push(add(B.roof, roofMat)); casters.push(add(B.tile, tileRoof));
    for (const m of casters) if (m) m.castShadow = true;

    this.buildVegetation();
    this.buildStreetFurniture();
    this.buildRoadGraph();
    this.buildSidewalkGraph();
  }

  buildLot(B, L, d, poi, i, j, tints) {
    const R = this.rng;
    const facing = [[0, 1], [0, -1], [-1, 0], [1, 0]][L.side];
    const fx = (L.x0 + L.x1) / 2 + facing[0] * ((L.x1 - L.x0) / 2), fz = (L.z0 + L.z1) / 2 + facing[1] * ((L.z1 - L.z0) / 2);
    if (L.kind === 'house' || L.kind === 'villa') {
      const lux = L.kind === 'villa';
      B.grass.flat(L.x0 + 0.5, L.x1 - 0.5, L.z0 + 0.5, L.z1 - 0.5, 0.16, 8);
      const s = lux ? 0.62 : 0.6, cx = (L.x0 + L.x1) / 2, cz = (L.z0 + L.z1) / 2, hw = (L.x1 - L.x0) * s / 2, hd = (L.z1 - L.z0) * s / 2;
      const hb = R.int(0, B.house.length - 1), h = lux ? 7.5 : R.pick([3.4, 6.4]);
      B.house[hb].box(cx - hw, cx + hw, cz - hd, cz + hd, 0.15, h, 10, 7, lux ? B.roof : null);
      this.addCollider(cx - hw, cx + hw, cz - hd, cz + hd, h);
      if (!lux) {   // pitched tile roof
        const t = B.tile, y = h, top = h + 2.2;
        t.quad([cx - hw - 0.4, y, cz + hd + 0.4], [cx + hw + 0.4, y, cz + hd + 0.4], [cx + hw + 0.4, top, cz], [cx - hw - 0.4, top, cz], [0, 0.7, 0.7], [0, 0, 4, 0, 4, 2, 0, 2]);
        t.quad([cx + hw + 0.4, y, cz - hd - 0.4], [cx - hw - 0.4, y, cz - hd - 0.4], [cx - hw - 0.4, top, cz], [cx + hw + 0.4, top, cz], [0, 0.7, -0.7], [0, 0, 4, 0, 4, 2, 0, 2]);
        t.quad([cx - hw - 0.4, y, cz - hd - 0.4], [cx - hw - 0.4, y, cz + hd + 0.4], [cx - hw - 0.4, top, cz], [cx - hw - 0.4, top, cz], [-1, 0, 0], [0, 0, 1, 0, 0.5, 1, 0.5, 1]);
        t.quad([cx + hw + 0.4, y, cz + hd + 0.4], [cx + hw + 0.4, y, cz - hd - 0.4], [cx + hw + 0.4, top, cz], [cx + hw + 0.4, top, cz], [1, 0, 0], [0, 0, 1, 0, 0.5, 1, 0.5, 1]);
      } else {      // pool and palms
        this.pools = this.pools || [];
        const px = cx + facing[0] * (hw + 3) , pz = cz + facing[1] * (hd + 3);
        this.pools.push([px, pz, facing[0] ? 3 : 8, facing[0] ? 8 : 3]);
        this.palms.push([L.x0 + 2, L.z0 + 2, 1.1], [L.x1 - 2, L.z1 - 2, 1.0]);
      }
      this.parking.push({ x: fx + facing[0] * 6.5 + (facing[1] ? 5 : 0), z: fz + facing[1] * 6.5 + (facing[0] ? 5 : 0), yaw: Math.atan2(-facing[1], facing[0]) * 0 + (facing[0] ? Math.PI / 2 * 0 : Math.PI / 2), road: true });
    } else {
      const h = poi ? Math.max(12, L.h * 0.6) : L.h;
      const fac = L.kind === 'tower' ? R.pick([0, 2, 4]) : (L.kind === 'warehouse' ? 1 : R.int(0, 4));
      const tw = L.kind === 'tower' ? 10 : 12, th = L.kind === 'tower' ? 10 : 12;
      if (L.kind === 'tower' && h > 80) {   // setback tiers
        const sx = (L.x1 - L.x0) * 0.12, sz = (L.z1 - L.z0) * 0.12;
        B.fac[fac].box(L.x0, L.x1, L.z0, L.z1, 0.15, h * 0.6, tw, th, B.roof);
        B.fac[fac].box(L.x0 + sx, L.x1 - sx, L.z0 + sz, L.z1 - sz, h * 0.6, h, tw, th, B.roof);
      } else {
        B.fac[fac].box(L.x0, L.x1, L.z0, L.z1, 0.15, h, tw, th, B.roof);
      }
      this.addCollider(L.x0, L.x1, L.z0, L.z1, h);
      // street-level parking spots in front of commercial lots
      if (L.kind === 'shop' && !poi && R.chance(0.35)) {
        const ax = Math.abs(facing[0]) > 0;
        this.parking.push({ x: fx + facing[0] * 8.6, z: fz + facing[1] * 8.6, yaw: ax ? 0 : Math.PI / 2 });
      }
    }
    if (poi) {
      const [type, name] = poi;
      const door = { x: fx + facing[0] * 1.2, z: fz + facing[1] * 1.2 };
      const yaw = Math.atan2(facing[0], facing[1]);
      const p = { type, name, x: door.x, z: door.z, yaw, color: POI_COLORS[type] || '#fff', i, j, facing };
      this.pois.push(p);
      if (type !== 'streetfood') this.makeSign(p, fx, fz, facing);
      if (type === 'garage') {
        p.levels = 3;
      }
    }
    // ATMs beside some commercial / downtown buildings
    if ((d === 'commercial' || d === 'downtown') && R.chance(0.12) && L.kind !== 'house') {
      const off = (L.side < 2 ? [5, 0] : [0, 5]);
      this.atms.push({ x: fx + facing[0] * 0.6 + off[0], z: fz + facing[1] * 0.6 + off[1], yaw: Math.atan2(facing[0], facing[1]) });
    }
  }

  makeSign(p, fx, fz, facing) {
    const t = textTexture(p.name.toUpperCase(), { bg: '#101014', fg: p.color, font: 'bold 70px Arial', glow: p.color });
    const m = new THREE.MeshStandardMaterial({ map: t, emissiveMap: t, emissive: 0xffffff, emissiveIntensity: 0.6, roughness: 0.5 });
    this.signMats.push(m);
    const s = new THREE.Mesh(new THREE.PlaneGeometry(8, 2), m);
    s.position.set(fx + facing[0] * 0.08, 4.6, fz + facing[1] * 0.08);
    s.rotation.y = Math.atan2(facing[0], facing[1]);
    this.group.add(s);
    // door
    const door = new THREE.Mesh(new THREE.PlaneGeometry(2.4, 2.8), new THREE.MeshStandardMaterial({ color: 0x223040, metalness: 0.6, roughness: 0.15, emissive: 0x332211, emissiveIntensity: 0.5 }));
    door.position.set(fx + facing[0] * 0.06, 1.55, fz + facing[1] * 0.06); door.rotation.y = s.rotation.y;
    this.group.add(door);
    // awning
    const aw = new THREE.Mesh(new THREE.BoxGeometry(9, 0.15, 2.2), new THREE.MeshStandardMaterial({ color: new THREE.Color(p.color).multiplyScalar(0.7), roughness: 0.8 }));
    aw.position.set(fx + facing[0] * 1.1, 3.4, fz + facing[1] * 1.1); aw.rotation.y = s.rotation.y; aw.castShadow = true;
    this.group.add(aw);
  }

  makeWater() {
    // procedural ripple normal map
    const c = document.createElement('canvas'); c.width = c.height = 256;
    const g = c.getContext('2d'), img = g.createImageData(256, 256);
    for (let y = 0; y < 256; y++) for (let x = 0; x < 256; x++) {
      let hx = 0, hy = 0;
      for (let k = 1; k <= 4; k++) {
        const f = k * 2 * Math.PI / 256 * (k + 1);
        hx += Math.cos(x * f + Math.sin(y * f * 0.7 + k) * 2) * 0.5 / k;
        hy += Math.cos(y * f + Math.sin(x * f * 0.6 + k * 2) * 2) * 0.5 / k;
      }
      const o = (y * 256 + x) * 4;
      img.data[o] = 128 + hx * 60; img.data[o + 1] = 128 + hy * 60; img.data[o + 2] = 255; img.data[o + 3] = 255;
    }
    g.putImageData(img, 0, 0);
    const n = new THREE.CanvasTexture(c); n.wrapS = n.wrapT = THREE.RepeatWrapping; n.repeat.set(60, 60);
    this.waterNormal = n;
    const mat = new THREE.MeshStandardMaterial({ color: 0x0d4c5e, roughness: 0.06, metalness: 0.2, normalMap: n, transparent: true, opacity: 0.92 });
    mat.normalScale.set(0.35, 0.35);
    this.waterMat = mat;
    // the sea: Gerstner-wave ocean (ocean.js); the river keeps the calm ripple material
    this.ocean = new Ocean(this.group, n, OCEAN_X, WATER_Y);
    const river = new THREE.Mesh(new THREE.PlaneGeometry(SIZE + 400, RIVER_Z1 - RIVER_Z0), mat);
    river.rotation.x = -Math.PI / 2; river.position.set((SIZE + 400) / 2 - 60, WATER_Y, (RIVER_Z0 + RIVER_Z1) / 2);
    this.group.add(river);
    // river bed
    const bed = new THREE.Mesh(new THREE.PlaneGeometry(SIZE + 400, RIVER_Z1 - RIVER_Z0), new THREE.MeshStandardMaterial({ color: 0x2b3a33 }));
    bed.rotation.x = -Math.PI / 2; bed.position.set((SIZE + 400) / 2 - 60, -2.2, (RIVER_Z0 + RIVER_Z1) / 2);
    this.group.add(bed);
    // the beach strip is cut by the river mouth: water there too
    for (let z = -400; z < SIZE + 400; z += 50) this.boatSpawns;
    this.boatSpawns.push({ x: OCEAN_X + 30, z: 300, yaw: 0 }, { x: OCEAN_X + 40, z: 520, yaw: Math.PI }, { x: 3 * PITCH + 50, z: (RIVER_Z0 + RIVER_Z1) / 2 + 20, yaw: Math.PI / 2 },
      { x: OCEAN_X + 25, z: RIVER_Z0 + 30, yaw: -Math.PI / 2 }, { x: 7 * PITCH + 50, z: (RIVER_Z0 + RIVER_Z1) / 2 - 20, yaw: -Math.PI / 2 });
    // marina dock at the river mouth
  }

  buildVegetation() {
    // palms: instanced trunks + frond crowns
    const trunkGeo = new THREE.CylinderGeometry(0.16, 0.24, 1, 7, 6, true); trunkGeo.translate(0, 0.5, 0);
    // gentle curve
    const pp = trunkGeo.attributes.position;
    for (let k = 0; k < pp.count; k++) { const y = pp.getY(k); pp.setX(k, pp.getX(k) + y * y * 0.6); }
    trunkGeo.computeVertexNormals();
    const trunkMat = new THREE.MeshStandardMaterial({ map: tex('palm_bark.png', true, [1, 4]), roughness: 0.9 });
    const frondTex = tex('palm_frond.png');
    const frondMat = new THREE.MeshStandardMaterial({ map: frondTex, alphaTest: 0.45, side: THREE.DoubleSide, roughness: 0.8 });
    const frondGeo = new THREE.BufferGeometry();
    { // 9 drooping fronds as bent quads strips
      const P = [], U = [], I = [];
      for (let f = 0; f < 9; f++) {
        const a = f / 9 * Math.PI * 2, ca = Math.cos(a), sa = Math.sin(a);
        const o = P.length / 3;
        for (let s = 0; s <= 4; s++) {
          const t = s / 4, r = t * 3.6, y = 0.4 * t - 1.6 * t * t;
          for (const side of [-1, 1]) {
            const w = 0.7 * Math.sin(Math.PI * Math.min(1, t * 1.15 + 0.05));
            P.push(ca * r - sa * side * w, y, sa * r + ca * side * w);
            U.push(side < 0 ? 0 : 1, t);
          }
        }
        for (let s = 0; s < 4; s++) { const b = o + s * 2; I.push(b, b + 1, b + 3, b, b + 3, b + 2); }
      }
      frondGeo.setAttribute('position', new THREE.Float32BufferAttribute(P, 3));
      frondGeo.setAttribute('uv', new THREE.Float32BufferAttribute(U, 2));
      frondGeo.setIndex(I); frondGeo.computeVertexNormals();
    }
    const n = this.palms.length;
    const trunks = new THREE.InstancedMesh(trunkGeo, trunkMat, n), crowns = new THREE.InstancedMesh(frondGeo, frondMat, n);
    const m = new THREE.Matrix4(), q = new THREE.Quaternion(), s = new THREE.Vector3(), p = new THREE.Vector3();
    this.palms.forEach(([x, z, sc], k) => {
      const h = 7.5 * sc, yaw = this.rng.range(0, Math.PI * 2), y0 = this.groundY(x, z);
      q.setFromAxisAngle(new THREE.Vector3(0, 1, 0), yaw);
      m.compose(p.set(x, y0, z), q, s.set(sc, h, sc)); trunks.setMatrixAt(k, m);
      const off = new THREE.Vector3(0.6 * sc, 0, 0).applyQuaternion(q);
      m.compose(p.set(x + off.x, y0 + h, z + off.z), q, s.set(sc, sc, sc)); crowns.setMatrixAt(k, m);
      this.addCollider(x - 0.25, x + 0.25, z - 0.25, z + 0.25, h, { tree: true });
    });
    trunks.castShadow = crowns.castShadow = true;
    this.group.add(trunks, crowns);
    // broadleaf trees: trunk + clustered leaf billboards (instanced icosahedrons with the leaf texture)
    const tTrunk = new THREE.CylinderGeometry(0.15, 0.25, 3.2, 6); tTrunk.translate(0, 1.6, 0);
    const leafGeo = new THREE.IcosahedronGeometry(1.9, 1);
    const leafMat = new THREE.MeshStandardMaterial({ map: tex('leaf_cluster.png', true, [2, 2]), alphaTest: 0.35, side: THREE.DoubleSide, color: 0x9fc27f, roughness: 0.9 });
    const nt = this.trees.length;
    const tr = new THREE.InstancedMesh(tTrunk, new THREE.MeshStandardMaterial({ color: 0x5a4636, roughness: 1 }), nt);
    const lv = new THREE.InstancedMesh(leafGeo, leafMat, nt * 3);
    this.trees.forEach(([x, z, sc], k) => {
      const y0 = this.groundY(x, z);
      m.compose(p.set(x, y0, z), q.identity(), s.set(sc, sc, sc)); tr.setMatrixAt(k, m);
      for (let c = 0; c < 3; c++) {
        const a = c * 2.1 + k;
        m.compose(p.set(x + Math.cos(a) * 0.9 * sc, y0 + (3.6 + c * 0.6) * sc, z + Math.sin(a) * 0.9 * sc), q.setFromEuler(new THREE.Euler(a, a * 0.7, 0)), s.set(sc * 1.05, sc * 0.9, sc * 1.05));
        lv.setMatrixAt(k * 3 + c, m);
      }
      this.addCollider(x - 0.3, x + 0.3, z - 0.3, z + 0.3, 4, { tree: true });
    });
    tr.castShadow = lv.castShadow = true;
    this.group.add(tr, lv);
    // pools
    if (this.pools) for (const [x, z, w, d] of this.pools) {
      const pool = new THREE.Mesh(new THREE.PlaneGeometry(w, d), new THREE.MeshStandardMaterial({ color: 0x3fb7d6, roughness: 0.05, metalness: 0.1, normalMap: this.waterNormal }));
      pool.rotation.x = -Math.PI / 2; pool.position.set(x, 0.18, z); this.group.add(pool);
    }
  }

  buildStreetFurniture() {
    const poleMat = new THREE.MeshStandardMaterial({ color: 0x2d3033, metalness: 0.7, roughness: 0.45 });
    // street lamps along every road (instanced), with emissive heads that light up at night
    const lampPos = [];
    for (let k = 0; k <= N; k++) for (let m = 0; m < N; m++) for (const t of [0.3, 0.7]) {
      const c = k * PITCH, a = (m + t) * PITCH;
      lampPos.push([c - ROAD / 2 - 0.8, a, Math.PI / 2], [a, c + ROAD / 2 + 0.8, Math.PI]);
    }
    const poleGeo = new THREE.CylinderGeometry(0.08, 0.12, 7, 6); poleGeo.translate(0, 3.5, 0);
    const armGeo = new THREE.BoxGeometry(0.1, 0.1, 2.0); armGeo.translate(0, 7, 1.0);
    const headGeo = new THREE.BoxGeometry(0.35, 0.12, 0.7); headGeo.translate(0, 6.92, 1.9);
    const headMat = new THREE.MeshStandardMaterial({ color: 0xffffff, emissive: 0xffd28a, emissiveIntensity: 0 });
    this.lampMats.push(headMat);
    const poles = new THREE.InstancedMesh(poleGeo, poleMat, lampPos.length), arms = new THREE.InstancedMesh(armGeo, poleMat, lampPos.length), heads = new THREE.InstancedMesh(headGeo, headMat, lampPos.length);
    const M = new THREE.Matrix4(), Q = new THREE.Quaternion(), S = new THREE.Vector3(1, 1, 1), P = new THREE.Vector3();
    lampPos.forEach(([x, z, yaw], k) => {
      M.compose(P.set(x, 0.15, z), Q.setFromAxisAngle(new THREE.Vector3(0, 1, 0), yaw), S); poles.setMatrixAt(k, M); arms.setMatrixAt(k, M); heads.setMatrixAt(k, M);
      this.addCollider(x - 0.15, x + 0.15, z - 0.15, z + 0.15, 7, { lamp: true });
    });
    poles.castShadow = true;
    this.group.add(poles, arms, heads);
    this.lampPositions = lampPos;
    // traffic signals at every intersection: 4 poles, heads for each approach (shared materials, global phase)
    const mk = (c) => new THREE.MeshStandardMaterial({ color: 0x111111, emissive: c, emissiveIntensity: 0 });
    this.sigMats = { ns: [mk(0xff2010), mk(0xffaa00), mk(0x20ff60)], ew: [mk(0xff2010), mk(0xffaa00), mk(0x20ff60)] };
    const housing = new THREE.MeshStandardMaterial({ color: 0x1a1c1e, roughness: 0.6 });
    const hgeo = new THREE.BoxGeometry(0.35, 1.0, 0.3), lgeo = new THREE.CircleGeometry(0.11, 10), sp = new THREE.CylinderGeometry(0.07, 0.07, 4.2, 6);
    sp.translate(0, 2.1, 0);
    const sigGroup = new THREE.Group();
    const lists = { pole: [], house: [], ns: [[], [], []], ew: [[], [], []] };
    for (let k = 0; k <= N; k++) for (let m = 0; m <= N; m++) {
      const x = k * PITCH, z = m * PITCH, e = ROAD / 2 + 0.6;
      // corner poles; each holds a head facing the approaching traffic of one axis
      for (const [cx, cz, axis, yaw] of [[x + e, z + e, 'ns', Math.PI], [x - e, z - e, 'ns', 0], [x - e, z + e, 'ew', -Math.PI / 2], [x + e, z - e, 'ew', Math.PI / 2]]) {
        lists.pole.push([cx, cz, 0]);
        // approaching NS traffic: from the north (moving +z) sees heads facing -z ... yaw selects
        const hx = cx, hz = cz;
        lists.house.push([hx, hz, yaw]);
        for (let l = 0; l < 3; l++) lists[axis][l].push([hx, hz, yaw, l]);
        this.addCollider(cx - 0.1, cx + 0.1, cz - 0.1, cz + 0.1, 4, { lamp: true });
      }
    }
    const inst = (geo, mat, arr, fn) => { const im = new THREE.InstancedMesh(geo, mat, arr.length); arr.forEach((a, k) => { fn(a); im.setMatrixAt(k, M); }); sigGroup.add(im); return im; };
    inst(sp, poleMat, lists.pole, ([x, z]) => M.compose(P.set(x, 0.15, z), Q.identity(), S));
    inst(hgeo, housing, lists.house, ([x, z, yaw]) => M.compose(P.set(x, 4.1, z), Q.setFromAxisAngle(new THREE.Vector3(0, 1, 0), yaw), S));
    for (const axis of ['ns', 'ew']) for (let l = 0; l < 3; l++)
      inst(lgeo, this.sigMats[axis][l], lists[axis][l], ([x, z, yaw]) => {
        Q.setFromAxisAngle(new THREE.Vector3(0, 1, 0), yaw);
        const off = new THREE.Vector3(0, 0, 0.16).applyQuaternion(Q);
        M.compose(P.set(x + off.x, 4.42 - l * 0.31, z + off.z), Q, S);
      });
    this.group.add(sigGroup);
    // street name signs at some corners
    for (let k = 0; k <= N; k += 1) for (let m = 0; m <= N; m += 2) {
      const x = k * PITCH, z = m * PITCH, e = ROAD / 2 + 1.0;
      for (const [txt, yaw, ox, oz] of [[STREETS_NS[k], Math.PI / 2, -e, -e], [STREETS_EW[m], 0, -e, -e]]) {
        const t = textTexture(txt, { w: 256, h: 48, bg: '#1d6b3a', fg: '#fff', font: 'bold 30px Arial' });
        const s = new THREE.Mesh(new THREE.PlaneGeometry(1.8, 0.34), new THREE.MeshStandardMaterial({ map: t, side: THREE.DoubleSide }));
        s.position.set(x + ox, 3.0 + (yaw ? 0.36 : 0), z + oz); s.rotation.y = yaw; this.group.add(s);
      }
    }
    // ATMs
    const atmGeo = new THREE.BoxGeometry(0.8, 1.7, 0.6), atmMat = new THREE.MeshStandardMaterial({ color: 0x2b6e4f, metalness: 0.4, roughness: 0.4, emissive: 0x0a3020 });
    for (const a of this.atms) {
      const m = new THREE.Mesh(atmGeo, atmMat); m.position.set(a.x, 1.0, a.z); m.rotation.y = a.yaw; m.castShadow = true; this.group.add(m);
      this.addCollider(a.x - 0.4, a.x + 0.4, a.z - 0.4, a.z + 0.4, 1.7);
    }
    // benches
    const benchGeo = new THREE.BoxGeometry(1.8, 0.1, 0.5), benchMat = new THREE.MeshStandardMaterial({ color: 0x7a5232, roughness: 0.8 });
    for (const b of this.benches) {
      const m = new THREE.Mesh(benchGeo, benchMat); m.position.set(b.x, 0.62, b.z); m.rotation.y = b.yaw + Math.PI / 2; m.castShadow = true; this.group.add(m);
      const back = new THREE.Mesh(new THREE.BoxGeometry(1.8, 0.45, 0.08), benchMat); back.position.set(0, 0.3, -0.25); m.add(back);
    }
    // gas stations: canopy + pumps (two locations)
    for (const [gx, gz] of [[2 * PITCH + 53, 9 * PITCH + 30], [8 * PITCH + 53, 2 * PITCH + 75]]) {
      const canopy = new THREE.Mesh(new THREE.BoxGeometry(18, 0.6, 10), new THREE.MeshStandardMaterial({ color: 0xf5f5f5, emissive: 0x404040 }));
      canopy.position.set(gx, 5.2, gz); canopy.castShadow = true; this.group.add(canopy);
      const lt = textTexture('SOLANO GAS', { w: 512, h: 64, bg: '#c0392b', fg: '#fff', font: 'bold 46px Arial' });
      const band = new THREE.Mesh(new THREE.PlaneGeometry(18, 0.6), new THREE.MeshStandardMaterial({ map: lt, emissiveMap: lt, emissive: 0xffffff, emissiveIntensity: 0.4 }));
      band.position.set(gx, 5.2, gz + 5.02); this.group.add(band);
      for (const dx of [-5, 0, 5]) {
        const p = new THREE.Mesh(new THREE.BoxGeometry(0.8, 1.6, 0.5), new THREE.MeshStandardMaterial({ color: 0xc0392b, roughness: 0.5 }));
        p.position.set(gx + dx, 0.95, gz); p.castShadow = true; this.group.add(p);
        this.addCollider(gx + dx - 0.4, gx + dx + 0.4, gz - 0.25, gz + 0.25, 1.6);
        this.pumps.push({ x: gx + dx, z: gz + 2.2 });
      }
      for (const dx of [-8.5, 8.5]) for (const dz of [-4.5, 4.5]) {
        const c = new THREE.Mesh(new THREE.CylinderGeometry(0.15, 0.15, 5, 6), poleMat); c.position.set(gx + dx, 2.6, gz + dz); this.group.add(c);
      }
    }
    // shipping containers in the industrial docks
    const contCols = [0x9c3b2f, 0x2f5f9c, 0x2f8c4f, 0xc9a227, 0x777777];
    const cr = this.rng;
    for (let k = 0; k < 40; k++) {
      const i = cr.int(0, 4), j = cr.int(8, 9), x0 = i * PITCH + 14, z0 = j * PITCH + 46;
      const x = x0 + cr.int(0, 6) * 12, z = z0 + cr.int(-1, 0) * 3, y = cr.chance(0.3) ? 2.6 : 0;
      if (Math.abs(z - (j * PITCH + PITCH / 2)) > 4) continue;
      const c = new THREE.Mesh(new THREE.BoxGeometry(12, 2.6, 2.4), new THREE.MeshStandardMaterial({ color: cr.pick(contCols), roughness: 0.7, metalness: 0.3, normalMap: tex('ph_denim_nrm.jpg', false, [6, 1]) }));
      c.position.set(x, 0.15 + 1.3 + y, z); c.castShadow = true; this.group.add(c);
    }
  }

  /** set traffic-signal lamp states (phase: 0 NS green, 1 NS amber, 2 EW green, 3 EW amber; all red between) */
  setSignals(ns, ew) {
    for (let l = 0; l < 3; l++) {
      this.sigMats.ns[l].emissiveIntensity = (ns === 2 - l) ? 3 : 0;
      this.sigMats.ew[l].emissiveIntensity = (ew === 2 - l) ? 3 : 0;
    }
  }

  setNight(k) {
    for (const m of this.lampMats) m.emissiveIntensity = 4 * k;
    for (const m of this.windowMats) m.emissiveIntensity = 1.4 * k;
    for (const m of this.signMats) m.emissiveIntensity = 0.5 + 2.0 * k;
  }

  // ---------------- road graph for traffic and GPS: nodes at intersections, edges along roads
  buildRoadGraph() {
    this.nodes = [];
    for (let k = 0; k <= N; k++) for (let m = 0; m <= N; m++) this.nodes.push({ x: k * PITCH, z: m * PITCH, k, m, edges: [] });
    const id = (k, m) => k * (N + 1) + m;
    this.nodeId = id;
    for (let k = 0; k <= N; k++) for (let m = 0; m <= N; m++) {
      const a = this.nodes[id(k, m)];
      if (k < N) { a.edges.push(id(k + 1, m)); this.nodes[id(k + 1, m)].edges.push(id(k, m)); }
      if (m < N) { a.edges.push(id(k, m + 1)); this.nodes[id(k, m + 1)].edges.push(id(k, m)); }
    }
    // airport access spur
    this.nodes.push({ x: 5 * PITCH, z: AIRPORT.z0 + 4, k: 5, m: N + 1, edges: [id(5, N)], spur: true });
    this.nodes[id(5, N)].edges.push(this.nodes.length - 1);
  }
  nearestNode(x, z) {
    let best = 0, bd = 1e18;
    this.nodes.forEach((n, i) => { const d = (n.x - x) ** 2 + (n.z - z) ** 2; if (d < bd) { bd = d; best = i; } });
    return best;
  }
  /** A* route over the road graph (list of node indices) */
  route(fromX, fromZ, toX, toZ) {
    const s = this.nearestNode(fromX, fromZ), t = this.nearestNode(toX, toZ);
    const g = new Map([[s, 0]]), came = new Map(), open = new Set([s]);
    const h = (i) => Math.abs(this.nodes[i].x - this.nodes[t].x) + Math.abs(this.nodes[i].z - this.nodes[t].z);
    while (open.size) {
      let cur = -1, bf = 1e18;
      for (const o of open) { const f = g.get(o) + h(o); if (f < bf) { bf = f; cur = o; } }
      if (cur === t) break;
      open.delete(cur);
      for (const e of this.nodes[cur].edges) {
        const d = g.get(cur) + Math.hypot(this.nodes[e].x - this.nodes[cur].x, this.nodes[e].z - this.nodes[cur].z);
        if (d < (g.get(e) ?? 1e18)) { g.set(e, d); came.set(e, cur); open.add(e); }
      }
    }
    const path = [t];
    while (path[0] !== s && came.has(path[0])) path.unshift(came.get(path[0]));
    return path;
  }

  // sidewalk graph: corner points of each block's sidewalk ring; pedestrians walk around blocks and cross at zebras
  buildSidewalkGraph() {
    this.walkNodes = [];
    const e = ROAD / 2 + 1.8;
    for (let k = 0; k <= N; k++) for (let m = 0; m <= N; m++) {
      const x = k * PITCH, z = m * PITCH;
      for (const [dx, dz] of [[-1, -1], [1, -1], [1, 1], [-1, 1]]) {
        const px = x + dx * e, pz = z + dz * e;
        if (px < 0 || pz < 0 || px > SIZE || pz > SIZE) continue;
        const i = Math.floor(px / PITCH), j = Math.floor(pz / PITCH);
        if (district(Math.min(i, N - 1), Math.min(j, N - 1)) === 'river') continue;
        this.walkNodes.push({ x: px, z: pz, k, m, dx, dz, links: [] });
      }
    }
    const find = (k, m, dx, dz) => this.walkNodes.findIndex(n => n.k === k && n.m === m && n.dx === dx && n.dz === dz);
    this.walkNodes.forEach((n, idx) => {
      // along the block edge to the next intersection's corner on the same block
      const nb = [];
      if (n.dx > 0) nb.push([n.k + 1, n.m, -1, n.dz, false]); else nb.push([n.k - 1, n.m, 1, n.dz, false]);
      if (n.dz > 0) nb.push([n.k, n.m + 1, n.dx, -1, false]); else nb.push([n.k, n.m - 1, n.dx, 1, false]);
      // across the road at this intersection (crosswalk)
      nb.push([n.k, n.m, -n.dx, n.dz, 'ns'], [n.k, n.m, n.dx, -n.dz, 'ew']);
      for (const [k, m, dx, dz, cross] of nb) {
        const j = find(k, m, dx, dz);
        if (j >= 0) n.links.push({ to: j, cross });
      }
    });
  }
}
