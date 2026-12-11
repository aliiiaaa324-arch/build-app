// Car-to-car collisions as oriented boxes (separating-axis test) with a real contact point, so an off-centre hit
// spins both cars: impulse with mass and yaw inertia, restitution and tyre-scrub friction, positional correction
// split by mass. Effects: sparks and glass, a crash sound scaled by impact, and camera shake.
const e = 0.22, mu = 0.35;
function corners(v) {
  const f = [Math.sin(v.yaw), Math.cos(v.yaw)], r = [Math.cos(v.yaw), -Math.sin(v.yaw)], hl = v.length * 0.48, hw = v.width * 0.5;
  return { f, r, hl, hw, c: [[1, 1], [1, -1], [-1, 1], [-1, -1]].map(([a, b]) => [v.pos.x + f[0] * hl * a + r[0] * hw * b, v.pos.z + f[1] * hl * a + r[1] * hw * b]) };
}
const proj = (B, ax) => B.hl * Math.abs(B.f[0] * ax[0] + B.f[1] * ax[1]) + B.hw * Math.abs(B.r[0] * ax[0] + B.r[1] * ax[1]);
/** returns impact speed (m/s) or 0 */
export function collideCars(a, b, fx) {
  const dx = a.pos.x - b.pos.x, dz = a.pos.z - b.pos.z;
  const reach = (a.length + b.length) * 0.5;
  if (dx * dx + dz * dz > reach * reach) return 0;
  const A = corners(a), B = corners(b);
  let best = Infinity, n = null, ref = null;
  for (const [ax, owner] of [[A.f, 'a'], [A.r, 'a'], [B.f, 'b'], [B.r, 'b']]) {
    const d = dx * ax[0] + dz * ax[1], o = proj(A, ax) + proj(B, ax) - Math.abs(d);
    if (o <= 0) return 0;
    if (o < best) { best = o; n = d >= 0 ? ax : [-ax[0], -ax[1]]; ref = owner; }
  }
  // contact: the corner pushed deepest into the other car (n points from b to a)
  let p;
  if (ref === 'b') p = A.c.reduce((m, c) => ((c[0] - b.pos.x) * n[0] + (c[1] - b.pos.z) * n[1] < (m[0] - b.pos.x) * n[0] + (m[1] - b.pos.z) * n[1] ? c : m));
  else p = B.c.reduce((m, c) => ((c[0] - a.pos.x) * n[0] + (c[1] - a.pos.z) * n[1] > (m[0] - a.pos.x) * n[0] + (m[1] - a.pos.z) * n[1] ? c : m));
  const ma = a.mass, mb = b.mass, Ia = ma * (a.length ** 2 + a.width ** 2) / 12, Ib = mb * (b.length ** 2 + b.width ** 2) / 12;
  const ra = [p[0] - a.pos.x, p[1] - a.pos.z], rb = [p[0] - b.pos.x, p[1] - b.pos.z];
  // positional correction by mass
  const wa = mb / (ma + mb), wb = 1 - wa;
  a.pos.x += n[0] * best * wa; a.pos.z += n[1] * best * wa; b.pos.x -= n[0] * best * wb; b.pos.z -= n[1] * best * wb;
  // point velocities (rotation about +y: v = w x r = (w*rz, -w*rx))
  const wA = a.yawRate || 0, wB = b.yawRate || 0;
  const va = [a.vel.x + wA * ra[1], a.vel.z - wA * ra[0]], vb = [b.vel.x + wB * rb[1], b.vel.z - wB * rb[0]];
  const vr = [va[0] - vb[0], va[1] - vb[1]], vn = vr[0] * n[0] + vr[1] * n[1];
  if (vn >= 0) return 0;
  const cra = ra[1] * n[0] - ra[0] * n[1], crb = rb[1] * n[0] - rb[0] * n[1];   // (r x n).y
  const j = -(1 + e) * vn / (1 / ma + 1 / mb + cra * cra / Ia + crb * crb / Ib);
  // tangential friction impulse (scraping along the side)
  const t = [vr[0] - vn * n[0], vr[1] - vn * n[1]], tl = Math.hypot(t[0], t[1]);
  let jt = 0, tn = [0, 0];
  if (tl > 0.01) { tn = [t[0] / tl, t[1] / tl]; const cta = ra[1] * tn[0] - ra[0] * tn[1], ctb = rb[1] * tn[0] - rb[0] * tn[1]; jt = Math.min(mu * j, tl / (1 / ma + 1 / mb + cta * cta / Ia + ctb * ctb / Ib)); }
  const J = [n[0] * j - tn[0] * jt, n[1] * j - tn[1] * jt];
  a.vel.x += J[0] / ma; a.vel.z += J[1] / ma; b.vel.x -= J[0] / mb; b.vel.z -= J[1] / mb;
  const spinA = (ra[1] * J[0] - ra[0] * J[1]) / Ia, spinB = -(rb[1] * J[0] - rb[0] * J[1]) / Ib;
  a.yawRate = wA + spinA; b.yawRate = wB + spinB;
  a.spinKick = (a.spinKick || 0) + spinA; b.spinKick = (b.spinKick || 0) + spinB;   // decays in physics: the car keeps rotating briefly
  const impact = -vn;
  // effects
  if (fx && impact > 2.5) {
    const y = Math.min(a.pos.y, b.pos.y) + 0.55, k = Math.min(1, impact / 18);
    for (let i = 0; i < 6 + k * 30; i++) fx.emit(p[0], y, p[1], (Math.random() - 0.5) * 6 + t[0] * 0.2, 1 + Math.random() * 3, (Math.random() - 0.5) * 6 + t[1] * 0.2, 0.05, -0.04, 0.35 + Math.random() * 0.4, 1, [3.2, 1.6, 0.45], 1.2);
    if (impact > 9) for (let i = 0; i < 18; i++) fx.emit(p[0], y + 0.4, p[1], (Math.random() - 0.5) * 4, 1 + Math.random() * 2, (Math.random() - 0.5) * 4, 0.04, 0, 0.9, 0.9, [1.4, 1.6, 1.7], 1);
    fx.emit(p[0], y - 0.3, p[1], 0, 0.5, 0, 0.4, 2.2, 1.3, 0.3 * k, [0.5, 0.48, 0.45]);   // dust puff
  }
  return impact;
}

// crash sound: filtered noise burst + low thump, louder with impact
let ac = null;
export function crashSound(impact, vol = 1) {
  try {
    ac = ac || new (window.AudioContext || window.webkitAudioContext)();
    const k = Math.min(1, impact / 20), len = 0.5, buf = ac.createBuffer(1, ac.sampleRate * len, ac.sampleRate), d = buf.getChannelData(0);
    for (let i = 0; i < d.length; i++) d[i] = (Math.random() * 2 - 1) * Math.pow(1 - i / d.length, 3);
    const s = ac.createBufferSource(); s.buffer = buf;
    const f = ac.createBiquadFilter(); f.type = 'lowpass'; f.frequency.value = 900 + k * 2500;
    const g = ac.createGain(); g.gain.value = (0.15 + 0.6 * k) * vol;
    s.connect(f).connect(g).connect(ac.destination); s.start();
    const o = ac.createOscillator(), og = ac.createGain(); o.frequency.setValueAtTime(90, ac.currentTime); o.frequency.exponentialRampToValueAtTime(35, ac.currentTime + 0.25);
    og.gain.setValueAtTime(0.5 * k * vol + 0.0001, ac.currentTime); og.gain.exponentialRampToValueAtTime(0.0001, ac.currentTime + 0.3); o.connect(og).connect(ac.destination); o.start(); o.stop(ac.currentTime + 0.32);
  } catch (err) {}
}
