// Weather: clear / cloudy / rain / storm / fog with smooth transitions. Rain streaks around the camera, wind slant,
// lightning flashes in storms, fog density, cloud cover dimming the sun. Surfaces get wet gradually (and dry
// gradually): darker asphalt, glossy reflections and puddles in a world-space noise mask; the wetness lowers tyre
// grip through world.wetK. Cars throw spray on wet roads and dust on sand. Quality presets scale the particle counts.
import * as THREE from 'three';
import { clamp, lerp, Rng } from './util.js';

export const KINDS = {
  clear: { rain: 0, cloud: 0.08, fog: 0, wind: 0.2 }, cloudy: { rain: 0, cloud: 0.7, fog: 0.12, wind: 0.4 },
  rain: { rain: 0.65, cloud: 0.9, fog: 0.3, wind: 0.5 }, storm: { rain: 1, cloud: 1, fog: 0.4, wind: 1 }, fog: { rain: 0, cloud: 0.55, fog: 1, wind: 0.05 },
};
const NEXT = { clear: ['clear', 'cloudy', 'cloudy', 'fog'], cloudy: ['clear', 'rain', 'rain', 'cloudy'], rain: ['cloudy', 'storm', 'rain'], storm: ['rain'], fog: ['clear', 'cloudy'] };
const MAX_DROPS = 7000, MAX_SPRAY = 700;

function puddleTexture() {
  const c = document.createElement('canvas'); c.width = c.height = 256; const g = c.getContext('2d');
  g.fillStyle = '#000'; g.fillRect(0, 0, 256, 256);
  const R = new Rng(5);
  g.filter = 'blur(10px)';
  for (let i = 0; i < 26; i++) {
    const x = R.range(0, 256), y = R.range(0, 256), rx = R.range(10, 38), ry = R.range(6, 22);
    for (const [ox, oy] of [[0, 0], [256, 0], [-256, 0], [0, 256], [0, -256]]) { g.fillStyle = `rgba(255,255,255,${R.range(0.6, 1)})`; g.beginPath(); g.ellipse(x + ox, y + oy, rx, ry, R.range(0, 3), 0, 7); g.fill(); }
  }
  const t = new THREE.CanvasTexture(c); t.wrapS = t.wrapT = THREE.RepeatWrapping; return t;
}

export class Weather {
  constructor(scene, world, mats, kind = 'clear') {
    this.scene = scene; this.world = world;
    this.kind = kind; this.forced = null;
    const k = KINDS[kind];
    this.rain = k.rain; this.cloud = k.cloud; this.fog = k.fog; this.wind = k.wind;
    this.wet = k.rain > 0 ? 0.8 : 0; this.next = 240 + Math.random() * 240;
    this.flash = 0; this.boltT = 8;
    this.drops = 3000;
    // rain streaks: line segments recycled in a box around the camera
    const pos = new Float32Array(MAX_DROPS * 6);
    const geo = new THREE.BufferGeometry(); geo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
    this.rainMat = new THREE.LineBasicMaterial({ color: 0xb8c6d6, transparent: true, opacity: 0, depthWrite: false, fog: false });
    this.rainLines = new THREE.LineSegments(geo, this.rainMat); this.rainLines.frustumCulled = false; scene.add(this.rainLines);
    this.dropP = new Float32Array(MAX_DROPS * 3);
    for (let i = 0; i < MAX_DROPS; i++) { this.dropP[i * 3] = (Math.random() - 0.5) * 60; this.dropP[i * 3 + 1] = Math.random() * 30; this.dropP[i * 3 + 2] = (Math.random() - 0.5) * 60; }
    // spray / dust particles
    const sp = new Float32Array(MAX_SPRAY * 3), sc = new Float32Array(MAX_SPRAY * 3);
    const sg = new THREE.BufferGeometry(); sg.setAttribute('position', new THREE.BufferAttribute(sp, 3)); sg.setAttribute('color', new THREE.BufferAttribute(sc, 3));
    this.sprayMat = new THREE.PointsMaterial({ size: 0.55, vertexColors: true, transparent: true, opacity: 0.45, depthWrite: false, sizeAttenuation: true });
    this.spray = new THREE.Points(sg, this.sprayMat); this.spray.frustumCulled = false; scene.add(this.spray);
    this.sp = Array.from({ length: MAX_SPRAY }, () => ({ life: 0, x: 0, y: -99, z: 0, vx: 0, vy: 0, vz: 0, c: [1, 1, 1] }));
    this.spI = 0;
    // wet surfaces: patch the road / pavement materials (roughness + darkening + puddles)
    this.uWet = { value: this.wet };
    const pud = puddleTexture();
    for (const m of mats) {
      if (!m) continue;
      m.onBeforeCompile = (sh) => {
        sh.uniforms.uWet = this.uWet; sh.uniforms.uPud = { value: pud };
        sh.fragmentShader = sh.fragmentShader
          .replace('#include <common>', '#include <common>\nuniform float uWet; uniform sampler2D uPud;')
          .replace('#include <roughnessmap_fragment>', `#include <roughnessmap_fragment>
            #ifdef USE_MAP
              float pud = smoothstep(0.45, 0.75, texture2D(uPud, vMapUv * 0.37).r) * smoothstep(0.35, 0.9, uWet);
            #else
              float pud = 0.0;
            #endif
            roughnessFactor = mix(roughnessFactor, mix(0.28, 0.03, pud), uWet);
            diffuseColor.rgb *= mix(1.0, mix(0.6, 0.38, pud), uWet);`);
      };
      m.customProgramCacheKey = () => 'wet' + m.uuid;
      m.needsUpdate = true;
    }
  }

  set(kind) { this.forced = kind === 'auto' ? null : kind; if (this.forced) { this.kind = this.forced; } }
  setQuality(drops) { this.drops = Math.min(MAX_DROPS, drops); }

  update(dt, camera, cars) {
    // pick the next weather after a while (auto mode)
    this.next -= dt;
    if (!this.forced && this.next <= 0) { const o = NEXT[this.kind]; this.kind = o[Math.floor(Math.random() * o.length)]; this.next = 200 + Math.random() * 300; }
    const T = KINDS[this.kind], r = 1 - Math.exp(-dt / 25);
    this.rain = lerp(this.rain, T.rain, r); this.cloud = lerp(this.cloud, T.cloud, r); this.fog = lerp(this.fog, T.fog, r); this.wind = lerp(this.wind, T.wind, r);
    // surfaces soak up in ~1 min of rain and take a few minutes to dry
    if (this.rain > 0.1) this.wet = clamp(this.wet + dt * this.rain / 60, 0, 1); else this.wet = clamp(this.wet - dt / 200, 0, 1);
    this.uWet.value = this.wet;
    this.world.wetK = this.wet; this.world.wet = this.wet > 0.3; this.world.rainK = this.rain;
    // lightning in storms
    this.flash = Math.max(0, this.flash - dt * 6);
    if (this.kind === 'storm' && this.rain > 0.7) { this.boltT -= dt; if (this.boltT <= 0) { this.flash = 1; this.boltT = 5 + Math.random() * 14; this.thunder(); } }
    // rain streaks
    const n = Math.floor(this.drops * clamp(this.rain * 1.2, 0, 1));
    this.rainMat.opacity = 0.32 * clamp(this.rain * 2, 0, 1);
    this.rainLines.visible = n > 0;
    if (n > 0) {
      const P = this.dropP, A = this.rainLines.geometry.attributes.position.array, cx = camera.position.x, cy = camera.position.y, cz = camera.position.z;
      const fall = 17 * dt, wx = this.wind * 5, len = 0.55 + this.rain * 0.3;
      for (let i = 0; i < n; i++) {
        let y = P[i * 3 + 1] - fall; let x = P[i * 3] + wx * dt;
        if (y < -4) { y += 30; x = (Math.random() - 0.5) * 60; P[i * 3 + 2] = (Math.random() - 0.5) * 60; }
        if (x > 30) x -= 60;
        P[i * 3] = x; P[i * 3 + 1] = y;
        const X = cx + x, Y = cy - 6 + y, Z = cz + P[i * 3 + 2];
        A[i * 6] = X; A[i * 6 + 1] = Y; A[i * 6 + 2] = Z;
        A[i * 6 + 3] = X - wx * 0.05; A[i * 6 + 4] = Y + len; A[i * 6 + 5] = Z;
      }
      this.rainLines.geometry.setDrawRange(0, n * 2);
      this.rainLines.geometry.attributes.position.needsUpdate = true;
    }
    // spray from tyres on wet roads, dust on sand
    for (const c of cars) {
      if (!c.root.visible || c.isBoat || Math.abs(c.speed) < 7) continue;
      if (c.pos.distanceToSquared(camera.position) > 3600) continue;
      const wetRoad = this.wet > 0.25 && (c.surf === 'wet asphalt' || c.surf === 'asphalt');
      const dust = c.surf === 'sand' || (c.surf === 'grass' && this.wet < 0.3);
      if (!wetRoad && !dust) continue;
      const k = (Math.abs(c.speed) / 30) * (wetRoad ? this.wet : 1);
      const f = c.forward(), lx = Math.cos(c.yaw), lz = -Math.sin(c.yaw);
      const emit = Math.min(4, Math.floor(k * 4 + Math.random()));
      for (let e = 0; e < emit; e++) {
        const p = this.sp[this.spI = (this.spI + 1) % MAX_SPRAY];
        const side = Math.random() < 0.5 ? -1 : 1;
        p.x = c.pos.x - f.x * c.length * 0.42 + lx * side * c.width * 0.4; p.z = c.pos.z - f.z * c.length * 0.42 + lz * side * c.width * 0.4; p.y = 0.25;
        p.vx = -f.x * c.speed * 0.25 + (Math.random() - 0.5) * 2; p.vz = -f.z * c.speed * 0.25 + (Math.random() - 0.5) * 2; p.vy = 1 + Math.random() * 1.5;
        p.life = wetRoad ? 0.6 : 1.2; p.c = wetRoad ? [0.75, 0.8, 0.85] : [0.72, 0.62, 0.45];
      }
    }
    const SA = this.spray.geometry.attributes.position.array, SC = this.spray.geometry.attributes.color.array;
    for (let i = 0; i < MAX_SPRAY; i++) {
      const p = this.sp[i];
      if (p.life > 0) { p.life -= dt; p.vy -= 3 * dt; p.x += p.vx * dt; p.y = Math.max(0.05, p.y + p.vy * dt); p.z += p.vz * dt; p.vx *= 0.97; p.vz *= 0.97; }
      SA[i * 3] = p.x; SA[i * 3 + 1] = p.life > 0 ? p.y : -99; SA[i * 3 + 2] = p.z;
      SC[i * 3] = p.c[0]; SC[i * 3 + 1] = p.c[1]; SC[i * 3 + 2] = p.c[2];
    }
    this.spray.geometry.attributes.position.needsUpdate = true; this.spray.geometry.attributes.color.needsUpdate = true;
  }
  thunder() {
    try {
      const ac = this.ac || (this.ac = new (window.AudioContext || window.webkitAudioContext)());
      const len = 2.5, buf = ac.createBuffer(1, ac.sampleRate * len, ac.sampleRate), d = buf.getChannelData(0);
      let last = 0; for (let i = 0; i < d.length; i++) { const w = Math.random() * 2 - 1; last = (last + 0.02 * w) / 1.02; d[i] = last * 3.5 * Math.pow(1 - i / d.length, 2); }
      const s = ac.createBufferSource(); s.buffer = buf; const gn = ac.createGain(); gn.gain.value = 0.9 * (window.NL_VOL?.ambient ?? 1);
      s.connect(gn).connect(ac.destination); s.start(ac.currentTime + 0.4 + Math.random() * 1.5);
    } catch (e) { /* audio unavailable */ }
  }
}
