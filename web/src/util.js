// Small shared helpers: seeded RNG, math, spatial hash for static colliders, canvas textures.
import * as THREE from 'three';

export class Rng {
  constructor(seed = 1) { this.s = seed >>> 0 || 1; }
  next() { let x = this.s; x ^= x << 13; x ^= x >>> 17; x ^= x << 5; this.s = x >>> 0; return this.s / 4294967296; }
  range(a, b) { return a + (b - a) * this.next(); }
  int(a, b) { return Math.floor(this.range(a, b + 1)); }
  pick(arr) { return arr[Math.floor(this.next() * arr.length)]; }
  chance(p) { return this.next() < p; }
}
export const rng = new Rng(20261206);

export const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
export const lerp = (a, b, t) => a + (b - a) * t;
export const damp = (a, b, k, dt) => a + (b - a) * (1 - Math.exp(-k * dt));
export function angDiff(a, b) { let d = (b - a) % (Math.PI * 2); if (d > Math.PI) d -= Math.PI * 2; if (d < -Math.PI) d += Math.PI * 2; return d; }
export const fwd = (yaw) => new THREE.Vector3(Math.sin(yaw), 0, Math.cos(yaw));
export const dist2 = (ax, az, bx, bz) => { const dx = ax - bx, dz = az - bz; return dx * dx + dz * dz; };

/** static axis-aligned boxes (buildings, walls) in a uniform grid for fast queries */
export class StaticGrid {
  constructor(cell = 32) { this.cell = cell; this.map = new Map(); this.boxes = []; }
  key(i, j) { return i * 73856093 ^ j * 19349663; }
  add(b) {
    this.boxes.push(b);
    const c = this.cell;
    for (let i = Math.floor(b.x0 / c); i <= Math.floor(b.x1 / c); i++)
      for (let j = Math.floor(b.z0 / c); j <= Math.floor(b.z1 / c); j++) {
        const k = this.key(i, j);
        if (!this.map.has(k)) this.map.set(k, []);
        this.map.get(k).push(b);
      }
  }
  query(x, z, r, out = []) {
    out.length = 0;
    const c = this.cell, seen = new Set();
    for (let i = Math.floor((x - r) / c); i <= Math.floor((x + r) / c); i++)
      for (let j = Math.floor((z - r) / c); j <= Math.floor((z + r) / c); j++) {
        const l = this.map.get(this.key(i, j));
        if (l) for (const b of l) if (!seen.has(b)) { seen.add(b); out.push(b); }
      }
    return out;
  }
  /** push a circle (x,z,r) out of boxes lower than `top`; returns {x,z,hit,nx,nz} */
  resolveCircle(x, z, r, y = 0, out = { x: 0, z: 0, hit: false, nx: 0, nz: 0 }) {
    out.hit = false; out.nx = out.nz = 0;
    const list = this.query(x, z, r + 1, this._q || (this._q = []));
    for (const b of list) {
      if (y > b.h || y + 1.6 < (b.y0 || 0)) continue;
      const cx = clamp(x, b.x0, b.x1), cz = clamp(z, b.z0, b.z1);
      let dx = x - cx, dz = z - cz, d2 = dx * dx + dz * dz;
      if (d2 >= r * r) continue;
      if (d2 < 1e-8) {   // centre inside: push out along the shortest axis
        const l = x - b.x0, rr = b.x1 - x, t = z - b.z0, bo = b.z1 - z, m = Math.min(l, rr, t, bo);
        if (m === l) { dx = -1; dz = 0; x = b.x0 - r; } else if (m === rr) { dx = 1; dz = 0; x = b.x1 + r; }
        else if (m === t) { dx = 0; dz = -1; z = b.z0 - r; } else { dx = 0; dz = 1; z = b.z1 + r; }
        out.nx = dx; out.nz = dz;
      } else {
        const d = Math.sqrt(d2), p = r - d;
        dx /= d; dz /= d; x += dx * p; z += dz * p; out.nx = dx; out.nz = dz;
      }
      out.hit = true;
    }
    out.x = x; out.z = z;
    return out;
  }
  /** line of sight between two points at eye height (true if clear) */
  clear(ax, az, bx, bz) {
    const steps = Math.ceil(Math.hypot(bx - ax, bz - az) / 4);
    for (let s = 1; s < steps; s++) {
      const t = s / steps, x = ax + (bx - ax) * t, z = az + (bz - az) * t;
      for (const b of this.query(x, z, 0.5, this._q2 || (this._q2 = [])))
        if (b.h > 2 && x > b.x0 && x < b.x1 && z > b.z0 && z < b.z1) return false;
    }
    return true;
  }
}

/** text on a canvas texture (shop signs, street names) */
export function textTexture(text, { w = 512, h = 128, bg = '#111', fg = '#fff', font = 'bold 64px sans-serif', glow = null } = {}) {
  const c = document.createElement('canvas'); c.width = w; c.height = h;
  const g = c.getContext('2d');
  g.fillStyle = bg; g.fillRect(0, 0, w, h);
  g.font = font; g.textAlign = 'center'; g.textBaseline = 'middle';
  if (glow) { g.shadowColor = glow; g.shadowBlur = 18; }
  g.fillStyle = fg; g.fillText(text, w / 2, h / 2 + 4, w - 20);
  const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 4;
  return t;
}

export function fmtMoney(v) { return '$' + Math.round(v).toLocaleString('en-US'); }
