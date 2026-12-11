// Number plates, front and rear: plain real-world style, no logos. Placed once per model by
// casting rays at the bumpers from outside, so each plate sits flat on that car's real bumper shape.
import * as THREE from 'three';

const texs = [];
function plateTex(i) {
  if (texs[i]) return texs[i];
  // a plain, real-world style plate: reflective white, thin black border, embossed characters, two bolts, no logos
  const c = document.createElement('canvas'); c.width = 512; c.height = 112; const g = c.getContext('2d');
  const gr = g.createLinearGradient(0, 0, 0, 112); gr.addColorStop(0, '#fbfbf8'); gr.addColorStop(0.5, '#efefea'); gr.addColorStop(1, '#d9d9d2'); g.fillStyle = gr; g.fillRect(0, 0, 512, 112);
  g.strokeStyle = '#202020'; g.lineWidth = 4; g.beginPath(); g.roundRect(5, 5, 502, 102, 10); g.stroke();
  const L = 'ABCDEFGHJKLMNPRSTUVWXYZ', r = (k) => (i * 7919 + k * 104729) % 1000;
  const txt = `${(r(1) % 9) + 1}${L[r(2) % 23]}${L[r(3) % 23]}${L[r(4) % 23]} ${String(r(5)).padStart(3, '0')}`;
  g.font = 'bold 74px "DejaVu Sans Mono", "Courier New", monospace'; g.textAlign = 'center'; g.textBaseline = 'middle';
  g.fillStyle = 'rgba(255,255,255,0.9)'; g.fillText(txt, 258, 60);     // embossed highlight
  g.fillStyle = 'rgba(0,0,0,0.35)'; g.fillText(txt, 254, 64);          // and shadow
  g.fillStyle = '#16181c'; g.fillText(txt, 256, 62);
  for (const bx of [60, 452]) { g.fillStyle = '#9a9a96'; g.beginPath(); g.arc(bx, 14, 5, 0, 7); g.fill(); g.fillStyle = '#666'; g.fillRect(bx - 3, 13, 6, 2); }
  for (let k = 0; k < 500; k++) { g.fillStyle = `rgba(0,0,0,${Math.random() * 0.05})`; g.fillRect(Math.random() * 512, Math.random() * 112, 2, 2); }   // road grime
  const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 8;
  return texs[i] = t;
}
const ray = new THREE.Raycaster(), o = new THREE.Vector3(), d = new THREE.Vector3();
export function addPlates(scene, size, id) {
  const [W, H, L] = size;
  const body = []; scene.traverse(m => { if (m.isMesh && !m.userData.glass && !m.userData.cabin && !m.userData.wheel) body.push(m); });
  scene.updateMatrixWorld(true);
  let k = 0; for (const ch of id) k += ch.charCodeAt(0);
  const mat = new THREE.MeshStandardMaterial({ map: plateTex(k), roughness: 0.32, metalness: 0.1, polygonOffset: true, polygonOffsetFactor: -2 });
  const geo = new THREE.PlaneGeometry(0.52, 0.114);
  for (const s of [1, -1]) {   // +z front, -z rear
    let best = null;
    // sweep a few heights; take the one where the bumper is most upright and centred
    for (const hy of [0.32, 0.38, 0.45, 0.52, 0.6, 0.7].map(f => f * Math.max(1, H * 0.6))) {
      o.set(0, hy, s * (L / 2 + 2)); d.set(0, 0, -s);
      ray.set(o, d); ray.far = 4;
      const hit = ray.intersectObjects(body, false)[0]; if (!hit || !hit.face) continue;
      const n = hit.face.normal.clone().transformDirection(hit.object.matrixWorld);
      if (n.z * s < 0.75) continue;
      // both plate edges must touch the body too (no plate hanging in the air past the bumper's curve)
      let ok = true;
      for (const ex of [-0.26, 0.26]) { o.set(ex, hy, s * (L / 2 + 2)); ray.set(o, d); const h2 = ray.intersectObjects(body, false)[0]; if (!h2 || Math.abs(h2.point.z - hit.point.z) > 0.06) ok = false; }
      if (!ok) continue;
      if (!best || n.z * s > best.q) best = { p: hit.point.clone(), n, q: n.z * s };
    }
    if (!best) continue;
    const pl = new THREE.Mesh(geo, mat); pl.name = 'plate';
    pl.position.copy(best.p).addScaledVector(best.n, 0.012);
    pl.lookAt(best.p.clone().add(best.n));
    pl.castShadow = false; pl.receiveShadow = true;
    scene.add(pl);
  }
}
