// 3D grass: clumps of curved, tapered blades instanced over every lawn near the camera. Positions sit on a stable
// world grid with hashed jitter (they never swim as you move), the field is refilled when the camera has moved a
// few metres, blades sway in gusting wind, part around the player and cars, and shrink away at the edge of the
// field so there is no hard border. Lawns themselves get large-scale colour variation (dry patches, lush areas).
import * as THREE from 'three';

const CELL = 0.7;
function bladeClump() {
  const P = [], H = [];
  let seed = 3; const r = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
  for (let b = 0; b < 7; b++) {
    const a = r() * Math.PI * 2, ox = (r() - 0.5) * 0.35, oz = (r() - 0.5) * 0.35, h = 0.28 + r() * 0.3, w = 0.035 + r() * 0.02, lean = 0.12 + r() * 0.2;
    const ca = Math.cos(a), sa = Math.sin(a), seg = 4;
    const pt = (t, side) => { const ww = w * (1 - t) * side; const bend = lean * t * t; return [ox + ca * ww + sa * bend, h * t, oz - sa * ww + ca * bend]; };
    for (let i = 0; i < seg; i++) {
      const t0 = i / seg, t1 = (i + 1) / seg;
      const p0 = pt(t0, -1), p1 = pt(t0, 1), p2 = pt(t1, -1), p3 = pt(t1, 1);
      if (i < seg - 1) { P.push(...p0, ...p1, ...p3, ...p0, ...p3, ...p2); H.push(t0, t0, t1, t0, t1, t1); }
      else { const tip = pt(1, 0); P.push(...p0, ...p1, ...tip); H.push(t0, t0, 1); }
    }
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(P, 3)); g.setAttribute('h', new THREE.Float32BufferAttribute(H, 1));
  const N = new Float32Array(P.length); for (let i = 1; i < N.length; i += 3) N[i] = 1; g.setAttribute('normal', new THREE.BufferAttribute(N, 3));   // up-facing normals: soft, even lighting like real lawns
  return g;
}
const hash = (x, z) => { const s = Math.sin(x * 127.1 + z * 311.7) * 43758.5453; return s - Math.floor(s); };

export class GrassField {
  constructor(scene, rects, count) {
    this.rects = rects; this.max = count; this.center = new THREE.Vector2(1e9, 1e9);
    // bucket the lawn rectangles on a 50 m grid for fast lookups
    this.buckets = new Map();
    for (const R of rects) for (let bx = Math.floor(R[0] / 50); bx <= Math.floor(R[1] / 50); bx++) for (let bz = Math.floor(R[2] / 50); bz <= Math.floor(R[3] / 50); bz++) {
      const k = bx + ',' + bz; if (!this.buckets.has(k)) this.buckets.set(k, []); this.buckets.get(k).push(R);
    }
    this.u = { uTime: { value: 0 }, uPush: { value: [new THREE.Vector4(0, -99, 0, 0), new THREE.Vector4(0, -99, 0, 0)] }, uWind: { value: 0.6 } };
    const m = new THREE.MeshStandardMaterial({ color: 0xffffff, roughness: 0.85, side: THREE.DoubleSide });
    m.onBeforeCompile = (sh) => {
      Object.assign(sh.uniforms, this.u);
      sh.vertexShader = sh.vertexShader.replace('#include <common>', `#include <common>
        attribute float h; attribute vec3 aTint; uniform float uTime, uWind; uniform vec4 uPush[2]; varying float vH; varying vec3 vTint;`)
        .replace('#include <begin_vertex>', `#include <begin_vertex>
        vH = h; vTint = aTint;
        vec4 wp = instanceMatrix * vec4(transformed, 1.0);
        float gust = sin(wp.x * 0.11 + uTime * 1.3) * 0.5 + sin(wp.z * 0.07 - uTime * 0.9) * 0.5;
        float sway = (sin(uTime * 2.3 + wp.x * 0.9 + wp.z * 0.7) * 0.35 + gust) * uWind * 0.12 * h * h;
        transformed.x += sway; transformed.z += sway * 0.6;
        for (int i = 0; i < 2; i++) {   // flattened around the player and cars
          vec2 d = wp.xz - uPush[i].xz; float r = length(d);
          float k = (1.0 - smoothstep(0.0, uPush[i].w, r)) * h;
          transformed.xz += normalize(d + 1e-4) * k * 0.3; transformed.y -= k * 0.18;
        }`);
      sh.fragmentShader = sh.fragmentShader.replace('#include <common>', '#include <common>\nvarying float vH; varying vec3 vTint;')
        .replace('#include <map_fragment>', `#include <map_fragment>
        diffuseColor.rgb = mix(vec3(0.035, 0.06, 0.018), vTint, smoothstep(0.0, 0.9, vH)) * (0.75 + 0.35 * vH);`);
    };
    m.customProgramCacheKey = () => 'grass3d';
    this.mesh = new THREE.InstancedMesh(bladeClump(), m, count);
    this.tint = new THREE.InstancedBufferAttribute(new Float32Array(count * 3), 3); this.mesh.geometry.setAttribute('aTint', this.tint);
    this.mesh.frustumCulled = false; this.mesh.receiveShadow = true; this.mesh.castShadow = false; this.mesh.count = 0;
    scene.add(this.mesh);
    this.tmp = new THREE.Object3D();
    this.radius = Math.sqrt(count * CELL * CELL / Math.PI) * 0.95;
  }
  lawnAt(x, z) {
    const L = this.buckets.get(Math.floor(x / 50) + ',' + Math.floor(z / 50)); if (!L) return null;
    for (const R of L) if (x > R[0] + 0.3 && x < R[1] - 0.3 && z > R[2] + 0.3 && z < R[3] - 0.3) return R;
    return null;
  }
  refill(cx, cz) {
    this.center.set(cx, cz);
    const R = this.radius, t = this.tmp; let n = 0;
    const x0 = Math.floor((cx - R) / CELL), x1 = Math.ceil((cx + R) / CELL), z0 = Math.floor((cz - R) / CELL), z1 = Math.ceil((cz + R) / CELL);
    for (let gx = x0; gx <= x1 && n < this.max; gx++) for (let gz = z0; gz <= z1 && n < this.max; gz++) {
      const h1 = hash(gx, gz), h2 = hash(gz + 17.3, gx - 4.1);
      const x = (gx + h1) * CELL, z = (gz + h2) * CELL, d = Math.hypot(x - cx, z - cz);
      if (d > R) continue;
      const L = this.lawnAt(x, z); if (!L) continue;
      const edge = 1 - Math.max(0, (d - R * 0.7) / (R * 0.3));   // shrink toward the edge of the field
      const patch = 0.5 + 0.5 * Math.sin(x * 0.05) * Math.cos(z * 0.043);  // clumpy density and height
      if (h1 * 0.8 > patch + 0.35) continue;
      const s = (0.55 + h2 * 0.7) * (0.6 + patch * 0.6) * edge;
      t.position.set(x, L[4], z); t.rotation.set(0, h1 * 6.283, 0); t.scale.set(1, s, 1); t.updateMatrix();
      this.mesh.setMatrixAt(n, t.matrix);
      const dry = Math.max(0, Math.sin(x * 0.021 + 1.3) * Math.sin(z * 0.017) - 0.2);
      this.tint.setXYZ(n, 0.2 + dry * 0.35 + h2 * 0.06, 0.36 + h1 * 0.08 + dry * 0.1, 0.09 + dry * 0.05);
      n++;
    }
    this.mesh.count = n; this.mesh.instanceMatrix.needsUpdate = true; this.tint.needsUpdate = true;
  }
  update(dt, cam, pushers) {
    this.u.uTime.value += dt;
    if (Math.hypot(cam.x - this.center.x, cam.z - this.center.y) > this.radius * 0.25) this.refill(cam.x, cam.z);
    pushers.forEach((p, i) => { if (i < 2) this.u.uPush.value[i].set(p.x, p.y, p.z, p.r); });
  }
  setCount(n) { this.max = Math.min(n, this.mesh.instanceMatrix.count); this.radius = Math.sqrt(Math.max(1, this.max) * CELL * CELL / Math.PI) * 0.95; this.center.set(1e9, 1e9); this.mesh.visible = n > 0; }
}

/** lawns: large-scale colour variation on the flat grass texture */
export function lawnVariation(mat) {
  mat.onBeforeCompile = (sh) => {
    sh.vertexShader = sh.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vWp;').replace('#include <worldpos_vertex>', '#include <worldpos_vertex>\nvWp = (modelMatrix * vec4(transformed, 1.0)).xyz;');
    sh.fragmentShader = sh.fragmentShader.replace('#include <common>', '#include <common>\nvarying vec3 vWp;').replace('#include <map_fragment>', `#include <map_fragment>
      float pv = sin(vWp.x * 0.05) * cos(vWp.z * 0.043) * 0.5 + sin(vWp.x * 0.013 + vWp.z * 0.011) * 0.5;
      float dryP = smoothstep(0.2, 0.9, sin(vWp.x * 0.021 + 1.3) * sin(vWp.z * 0.017));
      diffuseColor.rgb *= 0.85 + 0.25 * pv;
      diffuseColor.rgb = mix(diffuseColor.rgb, diffuseColor.rgb * vec3(1.35, 1.15, 0.6), dryP * 0.5);`);
  };
  mat.customProgramCacheKey = () => 'lawn';
}
