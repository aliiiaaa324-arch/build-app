// Car paint: every vehicle model uses one baked texture atlas. On load we find the body-paint colour in the
// atlas (the dominant non-dark colour cluster), build a soft paint mask, and repaint those texels in the shader
// with a real factory colour while keeping the baked shading (panel gaps, AO, reflections). Paint gets its own
// finish: solid / metallic flake / pearl, a strong clear coat, and lower roughness; trim, rubber and glass keep
// theirs. Colours come from real-world popularity per vehicle type (and Gulf favourites for the Gulf cars).
import * as THREE from 'three';
import { Rng } from './util.js';

// [name, hex, finish] finish: s solid, m metallic, p pearl
const C = {
  pearl: ['Pearl White', 0xeeeee8, 'p'], white: ['White', 0xf2f2ef, 's'], silver: ['Silver', 0xb9bcc0, 'm'], grey: ['Graphite Grey', 0x55595e, 'm'],
  black: ['Black', 0x0b0c0e, 's'], blackm: ['Black Metallic', 0x15171b, 'm'], navy: ['Navy Blue', 0x15233f, 'm'], blue: ['Blue', 0x1f4fa0, 'm'],
  red: ['Red', 0xa3121a, 's'], maroon: ['Maroon', 0x4a0f16, 'm'], champagne: ['Champagne', 0xc7b08a, 'm'], gold: ['Gold', 0xb08d4f, 'm'],
  brown: ['Bronze', 0x5a4030, 'm'], green: ['Dark Green', 0x1d3a2c, 'm'], beige: ['Beige', 0xcbbd9e, 's'],
  yellow: ['Racing Yellow', 0xe5b10c, 's'], orange: ['Orange', 0xd8540f, 's'], lime: ['Lime', 0x7fb21c, 'm'], purple: ['Purple', 0x3d1f5c, 'm'],
  sky: ['Sky Blue', 0x4f8fc6, 'm'], sand: ['Desert Sand', 0xb59c74, 's'], olive: ['Olive', 0x4e5136, 's'],
};
// weighted palettes [key, weight]
const P = {
  common: [['white', 26], ['pearl', 8], ['black', 12], ['blackm', 6], ['silver', 14], ['grey', 16], ['navy', 5], ['blue', 4], ['red', 5], ['maroon', 2], ['brown', 2], ['beige', 1], ['green', 1]],
  luxury: [['pearl', 25], ['black', 22], ['blackm', 12], ['silver', 10], ['grey', 12], ['champagne', 9], ['navy', 6], ['maroon', 3], ['brown', 1]],
  sports: [['red', 16], ['yellow', 10], ['orange', 8], ['blue', 10], ['sky', 4], ['white', 12], ['black', 14], ['grey', 12], ['silver', 6], ['lime', 3], ['green', 3], ['purple', 2]],
  offroad: [['white', 20], ['sand', 14], ['olive', 8], ['black', 12], ['grey', 14], ['silver', 8], ['orange', 6], ['red', 6], ['blue', 5], ['green', 7]],
  utility: [['white', 60], ['silver', 15], ['grey', 10], ['blue', 8], ['red', 7]],
  // Gulf favourites
  landcruiser: [['pearl', 48], ['white', 14], ['champagne', 12], ['silver', 8], ['black', 10], ['grey', 8]],
  landcruiser_gold: [['champagne', 60], ['gold', 20], ['pearl', 20]],
  lux_suv: [['pearl', 36], ['black', 24], ['silver', 12], ['grey', 14], ['champagne', 10], ['navy', 4]],
  lux_sedan: [['black', 30], ['pearl', 26], ['champagne', 14], ['silver', 12], ['grey', 10], ['navy', 8]],
  kaprees: [['white', 34], ['black', 20], ['maroon', 14], ['navy', 12], ['silver', 10], ['brown', 5], ['green', 5]],
};
// keep the factory livery: taxis, police, emergency, buses, trucks with signage, aircraft, boats, bikes
const KEEP = /^(taxi|police|ambulance|firetruck|bus|airliner|semi|boxtruck|dirtbike|sportbike|cruiser|atv|jetski|speedboat|yacht|pontoon|powerboat|rib|water_taxi|boat_|police_)/;

export function paletteFor(id, spec) {
  if (KEEP.test(id) || spec?.boat || spec?.bike || spec?.heli || spec?.plane) return null;
  if (id === 'landcruiser_gold') return P.landcruiser_gold;
  if (id.startsWith('landcruiser')) return P.landcruiser;
  if (id === 'lux_suv') return P.lux_suv;
  if (id.startsWith('lux_sedan')) return P.lux_sedan;
  if (id.startsWith('kaprees')) return P.kaprees;
  if (id === 'van' || id === 'minivan' || id === 'pickup') return P.utility;
  const cls = spec?.cls;
  if (cls === 'sports') return P.sports;
  if (cls === 'offroad') return P.offroad;
  if (/gold|lux_coupe|gt_coupe|suv_/.test(id)) return P.luxury;
  return P.common;
}
export function pickPaint(id, spec, rng = Math.random) {
  const pal = paletteFor(id, spec); if (!pal) return null;
  const tot = pal.reduce((s, [, w]) => s + w, 0);
  let r = (typeof rng === 'function' ? rng() : rng.next()) * tot;
  for (const [k, w] of pal) { r -= w; if (r <= 0) return C[k]; }
  return C[pal[0][0]];
}

/** find the paint colour in the atlas and build a mask texture (cached per model) */
export function analyzeAtlas(map) {
  const img = map?.image; if (!img || !img.width) return null;
  const N = 256, c = document.createElement('canvas'); c.width = c.height = N;
  const g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(img, 0, 0, N, N);
  const d = g.getImageData(0, 0, N, N).data;
  // histogram over chroma-normalised colour (shading-independent), skipping near-black / near-grey-dark texels
  const bins = new Map();
  for (let i = 0; i < d.length; i += 4) {
    const r = d[i], gg = d[i + 1], b = d[i + 2], l = 0.299 * r + 0.587 * gg + 0.114 * b;
    if (l < 60) continue;                       // tyres, interior shadows, glass
    const s = r + gg + b + 1;
    const key = (Math.round(r / s * 24) << 10) | (Math.round(gg / s * 24) << 5) | Math.round(l / 32);
    bins.set(key, (bins.get(key) || 0) + 1);
  }
  let best = 0, bk = -1; for (const [k, v] of bins) if (v > best) { best = v; bk = k; }
  if (bk < 0 || best < N * N * 0.04) return null;
  // mean colour of the winning cluster
  let sr = 0, sg = 0, sb = 0, n = 0;
  const kr = bk >> 10, kg = (bk >> 5) & 31, kl = bk & 31;
  for (let i = 0; i < d.length; i += 4) {
    const r = d[i], gg = d[i + 1], b = d[i + 2], l = 0.299 * r + 0.587 * gg + 0.114 * b, s = r + gg + b + 1;
    if (Math.round(r / s * 24) === kr && Math.round(gg / s * 24) === kg && Math.abs(l / 32 - kl) <= 1) { sr += r; sg += gg; sb += b; n++; }
  }
  const dom = [sr / n, sg / n, sb / n], dl = 0.299 * dom[0] + 0.587 * dom[1] + 0.114 * dom[2], ds = dom[0] + dom[1] + dom[2] + 1;
  const chroma = Math.max(...dom) - Math.min(...dom);
  // soft mask: chroma close to the paint and brightness in a band around it (baked shading allowed)
  const M = 512, mc = document.createElement('canvas'); mc.width = mc.height = M;
  const mg = mc.getContext('2d', { willReadFrequently: true }); mg.drawImage(img, 0, 0, M, M);
  const md = mg.getImageData(0, 0, M, M), a = md.data;
  const tol = chroma < 25 ? 0.04 : chroma < 60 ? 0.08 : 0.12;   // saturated paints vary more with shading     // greys/whites need a tight chroma match
  for (let i = 0; i < a.length; i += 4) {
    const r = a[i], gg = a[i + 1], b = a[i + 2], l = 0.299 * r + 0.587 * gg + 0.114 * b, s = r + gg + b + 1;
    const dc = Math.hypot(r / s - dom[0] / ds, gg / s - dom[1] / ds, b / s - dom[2] / ds);
    const lr = l / dl;
    let m = 1 - smooth(tol * 0.6, tol, dc);
    m *= smooth(chroma < 25 ? 0.4 : 0.18, chroma < 25 ? 0.62 : 0.4, lr) * (1 - smooth(1.5, 2.0, lr));
    const v = Math.round(m * 255);
    a[i] = a[i + 1] = a[i + 2] = v; a[i + 3] = 255;
  }
  mg.putImageData(md, 0, 0);
  // close tiny gaps / speckles with a light blur
  const bc = document.createElement('canvas'); bc.width = bc.height = M;
  const bg = bc.getContext('2d'); bg.filter = 'blur(1.2px)'; bg.drawImage(mc, 0, 0);
  const mask = new THREE.CanvasTexture(bc); mask.flipY = map.flipY; mask.colorSpace = THREE.NoColorSpace;
  const lin = (v) => Math.pow(v / 255, 2.2);
  return { mask, domLum: 0.299 * lin(dom[0]) + 0.587 * lin(dom[1]) + 0.114 * lin(dom[2]), dom };
}
function smooth(e0, e1, x) { const t = Math.min(1, Math.max(0, (x - e0) / (e1 - e0))); return t * t * (3 - 2 * t); }

// shared, world-driven state for every car surface (wetness from the weather system)
export const SURF = { wet: { value: 0 }, time: { value: 0 } };
const BLACK = new THREE.DataTexture(new Uint8Array([0, 0, 0, 255]), 1, 1); BLACK.needsUpdate = true;

/** per-car surface uniforms: dirt, scratches, paint age, up to 6 dents (model-local centre + radius, depth) */
export function surfaceUniforms() {
  return {
    uDirt: { value: 0 }, uScratch: { value: 0 }, uAge: { value: 0 },
    uDent: { value: Array.from({ length: 6 }, () => new THREE.Vector4(0, -99, 0, 0.01)) },
    uDentD: { value: new Array(6).fill(0) },
    uInner: { value: new THREE.Color(0x1c1c1e) },   // colour of the body seen from inside (pillar and roof trim)
  };
}

/**
 * per-vehicle body material derived from the model's shared material.
 * an/paint: repaint (or null to keep the factory livery). fx: surfaceUniforms() of this car.
 * Adds, on top of PBR + clear coat:
 *  - real deformation: vertices near an impact are pushed inward along the normal (smooth falloff);
 *  - paint age (older cars: duller clear coat, slight fade), orange-peel variation in the clear coat;
 *  - dirt and road dust, heavier low on the body and behind the wheels, matte and brown;
 *  - rain: beaded droplets on the clear coat (darker, glossier spots) and streaks on vertical panels;
 *  - scratches and chips in the paint once the car has been hit.
 */
export function paintMaterial(base, an, paint, fx) {
  const m = base.clone();
  const [, hex, fin] = paint || [null, 0xffffff, 's'];
  const u = {
    uMask: { value: an && paint ? an.mask : BLACK }, uPaint: { value: new THREE.Color(hex) }, uDomLum: { value: Math.max(0.02, an ? an.domLum : 0.5) },
    uRough: { value: { s: 0.32, p: 0.26, m: 0.3, x: 0.72, c: 0.04 }[fin] ?? 0.3 }, uMetal: { value: { s: 0, p: 0.25, m: 0.55, x: 0.1, c: 1.0 }[fin] ?? 0 },
    uCoat: { value: fin === 'x' ? 0.0 : 1.0 }, uFlake: { value: fin === 'm' || fin === 'p' ? 1 : 0 },
    uWet: SURF.wet, uTime: SURF.time, ...(fx || surfaceUniforms()),
  };
  m.userData.paint = u;
  m.onBeforeCompile = (sh) => {
    Object.assign(sh.uniforms, u);
    sh.vertexShader = sh.vertexShader
      .replace('#include <common>', `#include <common>
        uniform vec4 uDent[6]; uniform float uDentD[6];
        varying vec3 vObjPos; varying vec3 vObjN; varying float vDentK;`)
      .replace('#include <begin_vertex>', `#include <begin_vertex>
        // dents: push the panel in around each impact point
        vDentK = 0.0;
        for (int i = 0; i < 6; i++) {
          vDentK = max(vDentK, (1.0 - smoothstep(0.0, 1.35, length(transformed - uDent[i].xyz) / uDent[i].w)) * step(0.001, uDentD[i]));
          float dd = length(transformed - uDent[i].xyz) / uDent[i].w;
          float k = (1.0 - smoothstep(0.0, 1.0, dd));
          transformed -= objectNormal * uDentD[i] * k * k * (0.7 + 0.3 * sin(dd * 9.0 + float(i)));
        }
        vObjPos = transformed; vObjN = objectNormal;`);
    sh.fragmentShader = sh.fragmentShader
      .replace('#include <common>', `#include <common>
        uniform sampler2D uMask; uniform vec3 uPaint; uniform float uDomLum, uRough, uMetal, uCoat, uFlake, uWet, uDirt, uScratch, uAge, uTime; uniform vec3 uInner;
        varying vec3 vObjPos; varying vec3 vObjN; varying float vDentK;
        float h3(vec3 p){ p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
        float n3(vec3 x){ vec3 i = floor(x), f = fract(x); f = f * f * (3.0 - 2.0 * f);
          return mix(mix(mix(h3(i), h3(i + vec3(1,0,0)), f.x), mix(h3(i + vec3(0,1,0)), h3(i + vec3(1,1,0)), f.x), f.y),
                     mix(mix(h3(i + vec3(0,0,1)), h3(i + vec3(1,0,1)), f.x), mix(h3(i + vec3(0,1,1)), h3(i + vec3(1,1,1)), f.x), f.y), f.z); }
        float fbm3(vec3 p){ return n3(p) * 0.55 + n3(p * 2.1) * 0.28 + n3(p * 4.3) * 0.17; }`)
      .replace('#include <map_fragment>', `#include <map_fragment>
        #ifdef USE_MAP
        float pm = texture2D(uMask, vMapUv).r;
        float pl = dot(sampledDiffuseColor.rgb, vec3(0.299, 0.587, 0.114));
        #else
        float pm = 0.0, pl = 0.5;
        #endif
        vec3 painted = uPaint * pow(clamp(pl / uDomLum, 0.3, 1.25), 0.55);   // keep panel gaps and AO, soften blotches
        diffuseColor.rgb = mix(diffuseColor.rgb, painted, pm);
        // paint age: UV fade and loss of saturation on older cars
        float lumA = dot(diffuseColor.rgb, vec3(0.2126, 0.7152, 0.0722));
        diffuseColor.rgb = mix(diffuseColor.rgb, vec3(lumA) * 1.05 + 0.02, uAge * 0.25 * pm);
        // scratches and chips: thin bright lines in the paint
        float sc = 0.0;
        if (uScratch > 0.01) {
          vec3 q = vObjPos * vec3(3.0, 40.0, 3.0);
          float line = abs(fract(n3(q * 0.5) * 6.0) - 0.5);
          // long scuffs and chipped paint gather around the dents; a few light scratches elsewhere
          sc = (1.0 - smoothstep(0.0, 0.035, line)) * step(1.0 - uScratch * mix(0.25, 1.0, vDentK), n3(vObjPos * 2.3)) * pm;
          sc = max(sc, step(0.93, h3(floor(vObjPos * 70.0))) * pm * vDentK * smoothstep(0.2, 0.8, uScratch));
          diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.62, 0.62, 0.6), sc * 0.85);
        }
        // dirt and dust: low on the body, behind the wheels, in the crevices
        float lowK = 1.0 - smoothstep(0.15, 1.05, vObjPos.y);
        float dn = fbm3(vObjPos * 3.1);
        float dirt = clamp(uDirt * (lowK * 1.25 + 0.3 * dn) - (1.0 - dn) * 0.25, 0.0, 1.0);
        dirt *= 1.0 - uWet * 0.35;
        diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.36, 0.30, 0.23) * (0.75 + 0.5 * dn), dirt * 0.85);
        // rain: beaded droplets and streaks
        float vert = 1.0 - abs(vObjN.y);
        vec3 dp = vObjPos * 22.0; dp.y += vert * uTime;
        float drop = smoothstep(0.78, 0.86, n3(dp)) * uWet;
        float streak = smoothstep(0.7, 0.9, n3(vec3(vObjPos.x * 30.0, vObjPos.y * 2.0 + uTime * 0.6, vObjPos.z * 30.0))) * vert * uWet;
        diffuseColor.rgb *= 1.0 - uWet * 0.12 - drop * 0.15;
        // seen from inside the cabin (cockpit view renders both sides): trimmed pillars, roof frame and door shuts
        float inner = gl_FrontFacing ? 0.0 : 1.0;
        if (inner > 0.5) { diffuseColor.rgb = uInner * (0.88 + 0.24 * n3(vObjPos * 60.0)); pm = 0.0; dirt = 0.0; drop = 0.0; streak = 0.0; sc = 0.0; }`)
      .replace('#include <metalnessmap_fragment>', `#include <metalnessmap_fragment>
        metalnessFactor = mix(metalnessFactor, uMetal, pm) * (1.0 - dirt) * (1.0 - sc) * (1.0 - inner);`)
      .replace('#include <roughnessmap_fragment>', `#include <roughnessmap_fragment>
        float peel = (n3(vObjPos * 55.0) - 0.5) * 0.06;                      // orange-peel variation
        roughnessFactor = mix(roughnessFactor, uRough + peel + uAge * 0.18, pm);
        roughnessFactor = mix(roughnessFactor, 0.92, dirt);
        roughnessFactor = mix(roughnessFactor, 0.55, sc);
        roughnessFactor = mix(roughnessFactor, 0.05, max(drop, streak * 0.6));
        roughnessFactor = mix(roughnessFactor, roughnessFactor * 0.6, uWet);
        roughnessFactor = mix(roughnessFactor, 0.88, inner);`)
      .replace('#include <lights_physical_fragment>', `#include <lights_physical_fragment>
        material.clearcoat *= mix(0.25, uCoat, pm) * (1.0 - dirt * 0.9) * (1.0 - uAge * 0.55) * (1.0 - sc) * (1.0 - inner);
        material.clearcoatRoughness = clamp(material.clearcoatRoughness + uAge * 0.12 + abs(peel) * 0.5 - max(drop, streak) * 0.04, 0.02, 1.0);`);
  };
  m.customProgramCacheKey = () => 'carbody3';
  return m;
}
export { C as PAINTS };
