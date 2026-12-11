// See-through car windows.
// The CC0 car models paint their windows into the colour atlas as dark, nearly grey texels on ordinary body
// triangles. Once per model this module:
//  1. finds the window triangles (all three corners and the centre dark and low in chroma, in the upper part of
//     the body, not facing down, not the flat roof) and moves them into their own mesh with a tinted glass
//     material (transparent, reflective, Fresnel: clearer head-on, more mirror-like at grazing angles);
//  2. builds a simple cabin behind the glass, so the car is not hollow: a dark tub below the window line, a
//     headliner under the roof, two front seats, a rear bench, a dashboard and a steering wheel on the left
//     (left-hand drive, as in the Gulf).
// A seated driver figure (head and torso) is added per vehicle and shown only while someone drives.
import * as THREE from 'three';
import { buildInterior } from './interior.js';

let _glassMat = null;
export function glassMaterial() {
  if (_glassMat) return _glassMat;
  const m = new THREE.MeshPhysicalMaterial({ color: 0x0e1216, metalness: 0, roughness: 0.03, transparent: true, opacity: 0.74,
    envMapIntensity: 2.2, clearcoat: 1, clearcoatRoughness: 0.02, side: THREE.DoubleSide, depthWrite: false });
  m.onBeforeCompile = (s) => {
    // Fresnel: glass reflects more and lets less through at grazing angles
    s.fragmentShader = s.fragmentShader.replace('#include <opaque_fragment>', `
      float fres = pow(1.0 - clamp(abs(dot(normalize(vViewPosition), normal)), 0.0, 1.0), 4.0);
      diffuseColor.a = mix(diffuseColor.a, 0.92, fres);
      #include <opaque_fragment>`);
  };
  m.customProgramCacheKey = () => 'carglass';
  _glassMat = m; return m;
}

const tmp = new THREE.Vector3(), tA = new THREE.Vector3(), tB = new THREE.Vector3(), tC = new THREE.Vector3(), nrm = new THREE.Vector3();

/** split the window triangles of a loaded car model into glass meshes and add a cabin; returns the cabin box or null */
export function splitGlass(scene, size, id = '') {
  let img = null, W = 0, H = 0;
  const height = size[1];
  const box = new THREE.Box3(); let found = 0;
  const ys = [], ws = [], side = [];
  scene.updateMatrixWorld(true);
  const meshes = [];
  scene.traverse(o => { if (o.isMesh && !/^wheel_/.test(o.name) && !/^wheel_/.test(o.parent?.name || '')) meshes.push(o); });
  for (const o of meshes) {
    const map = o.material.map; if (!map?.image?.width) continue;
    if (!img) {
      W = H = 512; const c = document.createElement('canvas'); c.width = W; c.height = H;
      const g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(map.image, 0, 0, W, H);
      img = g.getImageData(0, 0, W, H).data;
    }
    const geo = o.geometry, pos = geo.attributes.position, uv = geo.attributes.uv; if (!uv) continue;
    const idx = geo.index ? geo.index.array : null, n = (idx ? idx.length : pos.count) / 3;
    const dark = (u, v) => {
      const x = Math.min(W - 1, Math.max(0, Math.floor(((u % 1) + 1) % 1 * W))), y = Math.min(H - 1, Math.max(0, Math.floor(((v % 1) + 1) % 1 * H)));
      const j = (y * W + x) * 4, r = img[j], g = img[j + 1], b = img[j + 2];
      const l = 0.299 * r + 0.587 * g + 0.114 * b;
      return l < 78 && Math.max(r, g, b) - Math.min(r, g, b) < 34;
    };
    const keepIdx = [], glassIdx = [];
    for (let t = 0; t < n; t++) {
      const i0 = idx ? idx[t * 3] : t * 3, i1 = idx ? idx[t * 3 + 1] : t * 3 + 1, i2 = idx ? idx[t * 3 + 2] : t * 3 + 2;
      let isGlass = false;
      tA.fromBufferAttribute(pos, i0).applyMatrix4(o.matrixWorld); tB.fromBufferAttribute(pos, i1).applyMatrix4(o.matrixWorld); tC.fromBufferAttribute(pos, i2).applyMatrix4(o.matrixWorld);
      const cy = (tA.y + tB.y + tC.y) / 3;
      if (cy > height * 0.5 && cy < height * 0.985) {
        nrm.subVectors(tC, tB).cross(tmp.subVectors(tA, tB)).normalize();
        if (nrm.y > -0.3 && nrm.y < 0.93) {
          const u0 = uv.getX(i0), v0 = uv.getY(i0), u1 = uv.getX(i1), v1 = uv.getY(i1), u2 = uv.getX(i2), v2 = uv.getY(i2);
          isGlass = dark(u0, v0) && dark(u1, v1) && dark(u2, v2) && dark((u0 + u1 + u2) / 3, (v0 + v1 + v2) / 3);
        }
      }
      (isGlass ? glassIdx : keepIdx).push(i0, i1, i2);
      if (isGlass) {
        box.expandByPoint(tA); box.expandByPoint(tB); box.expandByPoint(tC); ys.push(Math.min(tA.y, tB.y, tC.y)); found++;
        // windscreen: faces forward and up, high on the body (headlight lenses and grilles are lower / face straight ahead)
        if (nrm.z > 0.3 && nrm.y > 0.25 && cy > height * 0.55) ws.push((tA.z + tB.z + tC.z) / 3);
        if (Math.abs(nrm.x) > 0.6) side.push(Math.min(tA.y, tB.y, tC.y));
      }
    }
    if (glassIdx.length < 24) continue;
    const body = geo.clone(); body.setIndex(keepIdx); o.geometry = body;
    const gg = new THREE.BufferGeometry();
    gg.setAttribute('position', geo.attributes.position); if (geo.attributes.normal) gg.setAttribute('normal', geo.attributes.normal);
    gg.setIndex(glassIdx);
    const gm = new THREE.Mesh(gg, glassMaterial());
    gm.name = 'glass'; gm.userData.glass = true; gm.renderOrder = 2; gm.castShadow = false; gm.receiveShadow = false;
    o.add(gm);
  }
  if (found < 12) return null;
  ys.sort((a, b) => a - b);
  side.sort((a, b) => a - b);
  const sill = side.length > 6 ? side[Math.floor(side.length * 0.1)] : ys[Math.floor(ys.length * 0.1)];   // side windows set the window line
  ws.sort((a, b) => a - b);
  const cab = { x0: box.min.x, x1: box.max.x, z0: box.min.z, z1: box.max.z, sill, roof: box.max.y, zW: ws.length > 4 ? ws[Math.floor(ws.length * 0.85)] : null };
  scene.add(buildInterior(cab, size, id));
  return cab;
}

function mergeNonIndexed(list) {
  let n = 0; for (const g of list) n += g.attributes.position.count;
  const P = new Float32Array(n * 3), Nn = new Float32Array(n * 3), C = new Float32Array(n * 3); let o = 0;
  for (const g of list) {
    g.computeVertexNormals();
    P.set(g.attributes.position.array, o * 3); Nn.set(g.attributes.normal.array, o * 3); C.set(g.attributes.color.array, o * 3);
    o += g.attributes.position.count;
  }
  const out = new THREE.BufferGeometry();
  out.setAttribute('position', new THREE.BufferAttribute(P, 3)); out.setAttribute('normal', new THREE.BufferAttribute(Nn, 3)); out.setAttribute('color', new THREE.BufferAttribute(C, 3));
  return out;
}

// seated driver: torso, arms forward to the wheel, head; shared geometry, a few shirt colours
const SHIRTS = [0xf2f0ea, 0xf2f0ea, 0xeae6dc, 0x22262c, 0x4a5a6e, 0x7a2a2a, 0x2f4a3a];
const SKINS = [0xc69a7a, 0xa9785a, 0x8a5e44, 0xe0b898, 0x6e4a36];
let _drvGeo = null;
export function driverFigure(rng = Math.random) {
  if (!_drvGeo) {
    const torso = new THREE.CapsuleGeometry(0.17, 0.36, 3, 8); torso.translate(0, 0.42, 0);
    const arms = new THREE.BoxGeometry(0.5, 0.09, 0.42); arms.translate(0, 0.52, 0.2);
    _drvGeo = { body: mergeIdx([torso, arms]), head: new THREE.SphereGeometry(0.105, 12, 10).translate(0, 0.86, 0.02) };
  }
  const g = new THREE.Group(); g.name = 'driver';
  const shirt = new THREE.MeshStandardMaterial({ color: SHIRTS[Math.floor(rng() * SHIRTS.length)], roughness: 0.8 });
  const skin = new THREE.MeshStandardMaterial({ color: SKINS[Math.floor(rng() * SKINS.length)], roughness: 0.6 });
  g.add(new THREE.Mesh(_drvGeo.body, shirt), new THREE.Mesh(_drvGeo.head, skin));
  return g;
}
function mergeIdx(list) { return mergeNonIndexed(list.map(g => { const n = g.toNonIndexed(); n.setAttribute('color', new THREE.BufferAttribute(new Float32Array(n.attributes.position.count * 3).fill(1), 3)); return n; })); }
