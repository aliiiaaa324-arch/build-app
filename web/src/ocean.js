// The ocean: Gerstner waves displaced on a dense grid that follows the camera (a flat far plane, shaded with the
// same waves, reaches the horizon), physically based reflections of the sky, depth colour from turquoise shallows
// to deep blue, white foam on steep crests and a breaking line along the beach. waveHeight() gives the same
// surface on the CPU so swimmers and boats ride the waves.
import * as THREE from 'three';

// direction (normalised in code), amplitude m, wavelength m, steepness
const WAVES = [[1, 0.25, 0.24, 34, 0.5], [0.8, -0.6, 0.14, 21, 0.55], [0.6, 0.8, 0.07, 11, 0.6], [1, -0.15, 0.04, 6.5, 0.6]].map(([dx, dz, a, L, q]) => {
  const l = Math.hypot(dx, dz), k = 2 * Math.PI / L; return { dx: dx / l, dz: dz / l, a, k, w: Math.sqrt(9.8 * k), q };
});
export function waveHeight(x, z, t, shoreX) {
  let y = 0; for (const W of WAVES) y += W.a * Math.sin(W.k * (W.dx * x + W.dz * z) - W.w * t);
  return y * (shoreX == null ? 1 : Math.min(1, Math.max(0.15, (x - shoreX) / 30)));
}
const glsl = `
  uniform float uTime, uShore;
  ${WAVES.map((W, i) => `const vec4 W${i} = vec4(${W.dx.toFixed(4)}, ${W.dz.toFixed(4)}, ${W.a.toFixed(4)}, ${W.k.toFixed(5)}); const vec2 Q${i} = vec2(${W.w.toFixed(5)}, ${W.q.toFixed(3)});`).join('\n')}
  vec3 gerstner(vec2 p, out vec3 nrm, out float crest) {
    vec3 o = vec3(0.0); vec3 n = vec3(0.0, 1.0, 0.0); crest = 0.0;
    float amp = clamp((p.x - uShore) / 30.0, 0.15, 1.0);
    ${WAVES.map((_, i) => `{
      float f = W${i}.w * dot(W${i}.xy, p) - Q${i}.x * uTime; float A = W${i}.z * amp; float c = cos(f), s = sin(f);
      o.xz += Q${i}.y * A * W${i}.xy * c; o.y += A * s;
      n.xz -= W${i}.xy * W${i}.w * A * c; n.y -= Q${i}.y * W${i}.w * A * s;
      crest += max(0.0, s) * A * W${i}.w;
    }`).join('\n')}
    nrm = normalize(n); return o;
  }`;

function oceanMaterial(normalTex, shoreX, displace) {
  const m = new THREE.MeshStandardMaterial({ color: 0xffffff, roughness: 0.05, metalness: 0.0, normalMap: normalTex, transparent: true, envMapIntensity: 1.1 });
  m.normalScale.set(0.45, 0.45);
  const u = { uTime: { value: 0 }, uShore: { value: shoreX } };
  m.userData.u = u;
  m.onBeforeCompile = (sh) => {
    Object.assign(sh.uniforms, u);
    sh.vertexShader = sh.vertexShader.replace('#include <common>', '#include <common>\n' + glsl + '\nvarying vec3 vWp; varying float vCrest;')
      .replace('#include <beginnormal_vertex>', `#include <beginnormal_vertex>
        vec4 wp0 = modelMatrix * vec4(position, 1.0); vec3 gn; float cr;
        vec3 disp = gerstner(wp0.xz, gn, cr);
        ${displace ? 'objectNormal = gn;' : ''} vCrest = cr;`)
      .replace('#include <begin_vertex>', `#include <begin_vertex>
        ${displace ? 'transformed += disp;' : ''}`)
      .replace('#include <worldpos_vertex>', '#include <worldpos_vertex>\nvWp = (modelMatrix * vec4(transformed, 1.0)).xyz;');
    sh.fragmentShader = sh.fragmentShader.replace('#include <common>', '#include <common>\n' + glsl + '\nvarying vec3 vWp; varying float vCrest;\nfloat hh(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\nfloat nn(vec2 p){ vec2 i = floor(p), f = fract(p); f = f*f*(3.0-2.0*f); return mix(mix(hh(i), hh(i+vec2(1,0)), f.x), mix(hh(i+vec2(0,1)), hh(i+vec2(1,1)), f.x), f.y); }')
      .replace('#include <clipping_planes_fragment>', `#include <clipping_planes_fragment>
        if (vWp.x < uShore - 0.5) discard;`)
      .replace('#include <map_fragment>', `#include <map_fragment>
        float off = vWp.x - uShore;
        vec3 shallow = vec3(0.10, 0.52, 0.55), mid = vec3(0.03, 0.26, 0.38), deep = vec3(0.01, 0.07, 0.16);
        vec3 wc = mix(shallow, mid, smoothstep(0.0, 60.0, off)); wc = mix(wc, deep, smoothstep(60.0, 420.0, off));
        // foam: steep crests, and the breaking line on the beach that rolls in and out
        float fn = nn(vWp.xz * 0.9 + uTime * 0.3) * 0.6 + nn(vWp.xz * 3.1 - uTime * 0.5) * 0.4;
        float crestFoam = smoothstep(0.42, 0.75, vCrest + fn * 0.25) * 0.8;
        float surf = sin(off * 0.55 - uTime * 1.6) * 0.5 + 0.5;
        float shoreFoam = (1.0 - smoothstep(0.0, 9.0, off)) * smoothstep(0.35, 0.8, fn + surf * 0.5);
        float foam = clamp(max(crestFoam, shoreFoam), 0.0, 1.0);
        diffuseColor.rgb = mix(wc, vec3(0.92, 0.95, 0.96), foam);
        diffuseColor.a = mix(mix(0.62, 0.9, smoothstep(0.0, 40.0, off)), 1.0, foam);`)
      .replace('#include <roughnessmap_fragment>', '#include <roughnessmap_fragment>\nroughnessFactor = mix(roughnessFactor, 0.7, foam);');
  };
  m.customProgramCacheKey = () => 'ocean' + displace;
  return m;
}

export class Ocean {
  constructor(scene, normalTex, shoreX, y, quality = 'high') {
    this.y = y; this.shoreX = shoreX;
    const nt = normalTex.clone(); nt.needsUpdate = true; nt.repeat.set(1 / 6, 1 / 6); nt.wrapS = nt.wrapT = THREE.RepeatWrapping;
    this.near = new THREE.Mesh(this.grid(quality), oceanMaterial(nt, shoreX, true));
    this.near.frustumCulled = false; this.near.renderOrder = 1; scene.add(this.near);
    const fg = new THREE.PlaneGeometry(9000, 9000, 1, 1); fg.rotateX(-Math.PI / 2);
    this.far = new THREE.Mesh(fg, oceanMaterial(nt, shoreX, false)); this.far.position.set(shoreX + 4500, y - 0.25, 0); scene.add(this.far);
    this.mats = [this.near.material, this.far.material];
    this.ntex = nt;
  }
  grid(q) {
    const seg = q === 'ultra' ? 300 : q === 'high' ? 240 : q === 'medium' ? 160 : 100, size = 360;
    const g = new THREE.PlaneGeometry(size, size, seg, seg); g.rotateX(-Math.PI / 2); this.cell = size / seg; return g;
  }
  update(t, cam) {
    for (const m of this.mats) m.userData.u.uTime.value = t;
    this.ntex.offset.set(t * 0.012, t * 0.007);
    // the detailed grid follows the camera in whole cells (no swimming vertices); hidden far inland
    const cx = Math.max(this.shoreX + 170, Math.round(cam.x / this.cell) * this.cell), cz = Math.round(cam.z / this.cell) * this.cell;
    this.near.position.set(cx, this.y, cz);
    this.near.visible = cam.x > this.shoreX - 500;
  }
}
