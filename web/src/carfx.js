// Vehicle effects that run for all cars each frame:
//  - real-time reflection probe: a cube map of the city captured around the player (one face per frame, then
//    prefiltered with PMREM for rough/glossy lookups) used by paint, glass and wheels, so cars reflect the actual
//    street, buildings, neon and other cars instead of a generic sky image (WebGL2 has no ray tracing; this is the
//    technique AAA games used before it, and still use as the fallback);
//  - skid marks on asphalt when tyres slide, lock up or spin, fading as they age (ring buffer of quads);
//  - tyre smoke when sliding, exhaust (rate follows throttle, cold-start puffs), damage smoke and fire smoke;
//  - headlight light shafts at night (additive volumetric cones, stronger in fog and rain);
//  - level of detail: interiors, drivers, light shafts and shadow casting switch off with distance.
import * as THREE from 'three';
import { glassMaterial } from './glass.js';

const MAXP = 700, MAXQ = 1400;

export class CarFX {
  constructor(renderer, scene, world, quality = 'high') {
    this.r = renderer; this.scene = scene; this.world = world;
    this.setQuality(quality);
    // ---- reflection probe
    this.cubeRT = new THREE.WebGLCubeRenderTarget(128, { type: THREE.HalfFloatType });
    this.cubeCam = new THREE.CubeCamera(0.4, 420, this.cubeRT);
    this.pmrem = new THREE.PMREMGenerator(renderer);
    this.envRT = this.pmrem.fromCubemap(this.cubeRT.texture);
    this.face = 0; this.probeReady = false;
    // ---- particles (smoke, exhaust)
    const g = new THREE.BufferGeometry();
    this.pPos = new Float32Array(MAXP * 3); this.pSize = new Float32Array(MAXP); this.pAlpha = new Float32Array(MAXP); this.pCol = new Float32Array(MAXP * 3);
    g.setAttribute('position', new THREE.BufferAttribute(this.pPos, 3).setUsage(THREE.DynamicDrawUsage));
    g.setAttribute('size', new THREE.BufferAttribute(this.pSize, 1).setUsage(THREE.DynamicDrawUsage));
    g.setAttribute('alpha', new THREE.BufferAttribute(this.pAlpha, 1).setUsage(THREE.DynamicDrawUsage));
    g.setAttribute('color', new THREE.BufferAttribute(this.pCol, 3).setUsage(THREE.DynamicDrawUsage));
    this.parts = []; this.pg = g;
    this.points = new THREE.Points(g, new THREE.ShaderMaterial({
      uniforms: { scale: { value: 400 }, light: { value: 1 } }, transparent: true, depthWrite: false,
      vertexShader: `attribute float size; attribute float alpha; attribute vec3 color; uniform float scale; varying float vA; varying vec3 vC;
        void main(){ vec4 mv = modelViewMatrix * vec4(position, 1.0); gl_Position = projectionMatrix * mv; gl_PointSize = size * scale / max(0.5, -mv.z); vA = alpha; vC = color; }`,
      fragmentShader: `uniform float light; varying float vA; varying vec3 vC;
        void main(){ vec2 d = gl_PointCoord - 0.5; float r = dot(d, d) * 4.0; if (r > 1.0) discard;
          float a = (1.0 - r) * (1.0 - r) * vA; gl_FragColor = vec4(vC * light, a); }`,
    }));
    this.points.frustumCulled = false; scene.add(this.points);
    // ---- skid marks
    const sg = new THREE.BufferGeometry();
    this.sPos = new Float32Array(MAXQ * 6 * 3); this.sA = new Float32Array(MAXQ * 6);
    sg.setAttribute('position', new THREE.BufferAttribute(this.sPos, 3).setUsage(THREE.DynamicDrawUsage));
    sg.setAttribute('a', new THREE.BufferAttribute(this.sA, 1).setUsage(THREE.DynamicDrawUsage));
    this.skid = new THREE.Mesh(sg, new THREE.ShaderMaterial({
      transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -2,
      vertexShader: 'attribute float a; varying float vA; void main(){ vA = a; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }',
      fragmentShader: 'varying float vA; void main(){ gl_FragColor = vec4(0.015, 0.015, 0.015, vA); }',
    }));
    this.skid.frustumCulled = false; this.skid.renderOrder = -1; scene.add(this.skid);
    this.q = 0; this.sDirty = false;
    // ---- headlight shafts: shared geometry and material, one mesh per car
    const cone = new THREE.CylinderGeometry(0.09, 2.1, 14, 20, 1, true); cone.translate(0, -7, 0); cone.rotateX(-Math.PI / 2 - 0.06);
    this.coneGeo = cone;
    this.beamU = { uI: { value: 0 } };
    this.beamMat = new THREE.ShaderMaterial({
      uniforms: this.beamU, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide,
      vertexShader: `varying float vT; varying vec3 vN; varying vec3 vV;
        void main(){ vT = clamp(position.z / 14.0, 0.0, 1.0); vec4 mv = modelViewMatrix * vec4(position, 1.0);
          vN = normalize(normalMatrix * normal); vV = normalize(-mv.xyz); gl_Position = projectionMatrix * mv; }`,
      fragmentShader: `uniform float uI; varying float vT; varying vec3 vN; varying vec3 vV;
        void main(){ float edge = pow(abs(dot(vN, vV)), 1.6); float fall = (1.0 - vT) * (1.0 - vT) * smoothstep(0.0, 0.06, vT);
          gl_FragColor = vec4(vec3(1.0, 0.95, 0.85) * uI * edge * fall * 0.16, 1.0); }`,
    });
    this.tmp = new THREE.Vector3(); this.tmp2 = new THREE.Vector3();
  }
  setQuality(q) { this.q2 = q; this.probeOn = q === 'high' || q === 'ultra'; this.lodNear = q === 'ultra' ? 75 : q === 'high' ? 55 : 35; }

  // ------------------------------------------------------------ reflections
  updateProbe(center, cars, hide) {
    if (!this.probeOn) return;
    const r = this.r, cams = this.cubeCam.children;
    this.cubeCam.position.set(center.x, center.y + 1.3, center.z);
    this.cubeCam.updateMatrixWorld(true);
    const prevT = r.getRenderTarget(), sAuto = r.shadowMap.autoUpdate, sNeed = r.shadowMap.needsUpdate;
    r.shadowMap.autoUpdate = false; r.shadowMap.needsUpdate = false;
    const vis = []; for (const h of hide) if (h && h.visible) { h.visible = false; vis.push(h); }
    this.points.visible = false;
    r.setRenderTarget(this.cubeRT, this.face); r.render(this.scene, cams[this.face]);
    for (const h of vis) h.visible = true; this.points.visible = true;
    r.setRenderTarget(prevT); r.shadowMap.autoUpdate = sAuto; r.shadowMap.needsUpdate = sNeed;
    this.face = (this.face + 1) % 6;
    if (this.face === 0) { this.pmrem.fromCubemap(this.cubeRT.texture, this.envRT); this.probeReady = true; }
  }
  /** give a car's materials the probe (once per car; glass and wheel materials are shared) */
  attach(v) {
    const tex = this.probeOn && this.probeReady ? this.envRT.texture : null;
    if (v._env === tex) return; v._env = tex;
    v.model.traverse(o => {
      if (!o.isMesh || o.userData.cabin) return;
      for (const m of Array.isArray(o.material) ? o.material : [o.material]) if (m.envMap !== tex) { m.envMap = tex; m.needsUpdate = true; }
    });
    const g = glassMaterial(); if (g.envMap !== tex) { g.envMap = tex; g.needsUpdate = true; }
  }

  // ------------------------------------------------------------ particles
  emit(x, y, z, vx, vy, vz, size, grow, life, alpha, col, grav = 0) {
    if (this.parts.length >= MAXP) this.parts.shift();
    this.parts.push({ x, y, z, vx, vy, vz, s: size, g: grow, t: 0, life, a: alpha, c: col, gr: grav });
  }
  smoke(v, dt) {   // damage smoke from the engine bay (world.fx.smoke is called by vehicles.js)
    const f = v.forward(this.tmp), k = v.health < 120 ? 1 : 0.5;
    if (Math.random() < dt * 30 * k) this.emit(v.pos.x + f.x * v.length * 0.35, v.pos.y + v.height * 0.8, v.pos.z + f.z * v.length * 0.35,
      (Math.random() - 0.5) * 0.4, 1.2 + Math.random(), (Math.random() - 0.5) * 0.4, 0.6, 2.2, 2.5, 0.45 * k, v.health < 120 ? [0.08, 0.08, 0.08] : [0.35, 0.35, 0.36]);
  }

  // ------------------------------------------------------------ skid marks
  mark(track, x, z, y, wdt, alpha) {
    if (!track.last) { track.last = [x, z]; return; }
    const [lx, lz] = track.last, dx = x - lx, dz = z - lz, d = Math.hypot(dx, dz);
    if (d < 0.25) return;
    if (d > 2.5) { track.last = [x, z]; return; }
    const nx = -dz / d * wdt / 2, nz = dx / d * wdt / 2, i = (this.q % MAXQ) * 18, P = this.sPos;
    const v = [lx - nx, y, lz - nz, lx + nx, y, lz + nz, x + nx, y, z + nz, lx - nx, y, lz - nz, x + nx, y, z + nz, x - nx, y, z - nz];
    P.set(v, i); this.sA.fill(alpha, (this.q % MAXQ) * 6, (this.q % MAXQ) * 6 + 6);
    this.q++; this.sDirty = true; track.last = [x, z];
  }

  // ------------------------------------------------------------ per frame
  update(dt, cars, camera, opts = {}) {
    const W = this.world, night = W.nightK || 0, fog = (W.fogK || 0) + (W.rainK || 0) * 0.6;
    this.beamU.uI.value = night * (0.6 + fog * 1.4);
    const cp = camera.position;
    for (const v of cars) {
      if (!v.model) continue;
      this.attach(v);
      const d = Math.hypot(v.pos.x - cp.x, v.pos.z - cp.z);
      // level of detail
      const near = d < this.lodNear || v.cockpit;
      if (v.lodNear !== near) {
        v.lodNear = near;
        if (v.cabin) v.cabin.visible = near;
        if (v.driverFig && !near) v.driverFig.visible = false;
      }
      const shadow = d < 90;
      if (v.lodShadow !== shadow) { v.lodShadow = shadow; v.model.traverse(o => { if (o.isMesh && !o.userData.cabin && !o.userData.glass) o.castShadow = shadow; }); }
      if (v.isBoat || v.isBike && v.kind !== 'bike4') continue;
      const engine = !!v.driver && !v.dead && !v.noEngine;
      // headlight shafts
      const lit = night > 0.3 && v.lamp && v.lamp.I[0] > 0 && d < 110 && !v.cockpit;
      if (lit && !v.beams) {
        const f = v.lamp.front, gx = Math.max(0.35, (f.x || v.size[0] * 0.32));
        v.beams = new THREE.Group();
        for (const s of [-1, 1]) { const m = new THREE.Mesh(this.coneGeo, this.beamMat); m.position.set(s * gx, f.y || 0.7, (f.z || v.length / 2) + 0.05); m.frustumCulled = false; v.beams.add(m); }
        v.root.add(v.beams);
      }
      if (v.beams) v.beams.visible = lit;
      if (d > 70) continue;
      const f = v.forward(this.tmp), lx = f.z, lz = -f.x;   // left vector
      const sp = Math.abs(v.speed);
      // tyre slip: sideways slide, handbrake, locked wheels without ABS, wheelspin on launch
      const locked = !v.abs && v.brake > 0.7 && sp > 5;
      const slip = (v.slip || 0) > 2.6 && sp > 4 || v.handbrake && sp > 3 || locked || v.throttle > 0.9 && sp < 7 && (v.spec?.power || 7) > 9;
      const surf = v.surf || 'asphalt', hard = surf === 'asphalt' || surf === 'wet asphalt' || surf === 'pavement';
      v.tracks = v.tracks || [{}, {}, {}, {}];
      const half = v.width / 2 - 0.12, ax = v.wheelbase / 2;
      const wheels = [[half, -ax, 2], [-half, -ax, 3], [half, ax, 0], [-half, ax, 1]];
      for (const [wx, wz, ti] of wheels) {
        const tr = v.tracks[ti];
        const front = ti < 2 ? false : true;
        const on = slip && hard && !W.isWater?.(v.pos.x, v.pos.z) && (!front || locked || (v.slip || 0) > 4);
        if (!on) { tr.last = null; continue; }
        const x = v.pos.x + lx * wx + f.x * wz, z = v.pos.z + lz * wx + f.z * wz;
        this.mark(tr, x, z, v.pos.y + 0.025, 0.24, Math.min(0.6, 0.25 + (v.slip || 0) * 0.04) * (surf === 'wet asphalt' ? 0.35 : 1));
        if (Math.random() < dt * (surf === 'wet asphalt' ? 6 : 26)) this.emit(x, v.pos.y + 0.25, z, (Math.random() - 0.5) * 0.8 - v.vel.x * 0.15, 0.4 + Math.random() * 0.5, (Math.random() - 0.5) * 0.8 - v.vel.z * 0.15,
          0.5, 2.6, 2.2, surf === 'wet asphalt' ? 0.25 : 0.42, [0.82, 0.82, 0.84]);
      }
      // exhaust: idle trickle, thick on throttle, a puff on start
      if (engine && d < 40) {
        if (!v._started) { v._started = true; v._puff = 0.6; }
        v._puff = Math.max(0, (v._puff || 0) - dt);
        const rate = 3 + Math.max(0, v.throttle) * 26 + v._puff * 40;
        if (Math.random() < dt * rate) {
          const ex = -v.size[0] * 0.28, ez = -v.length / 2 - 0.05;
          const x = v.pos.x + lx * ex + f.x * ez, z = v.pos.z + lz * ex + f.z * ez;
          const cold = 0.12 + (W.nightK || 0) * 0.04 + v._puff * 0.3;
          this.emit(x, v.pos.y + 0.32, z, -f.x * 1.4 + v.vel.x * 0.6, 0.25, -f.z * 1.4 + v.vel.z * 0.6, 0.14, 1.1, 1.3, cold, [0.6, 0.62, 0.66]);
        }
      } else if (!engine) v._started = false;
    }
    // particles
    const P = this.parts, rise = 1 - dt * 0.6;
    let n = 0;
    for (let i = P.length - 1; i >= 0; i--) {
      const p = P[i]; p.t += dt; if (p.t > p.life) { P.splice(i, 1); continue; }
      if (p.gr) { p.vy -= 9.8 * p.gr * dt; } else { p.vx *= rise; p.vz *= rise; p.vy = p.vy * rise + dt * 0.35; }
      p.x += p.vx * dt; p.y += p.vy * dt; p.z += p.vz * dt;
    }
    for (const p of P) {
      const k = p.t / p.life;
      this.pPos[n * 3] = p.x; this.pPos[n * 3 + 1] = p.y; this.pPos[n * 3 + 2] = p.z;
      this.pSize[n] = p.s + p.g * k; this.pAlpha[n] = p.a * (1 - k) * Math.min(1, p.t * 8);
      this.pCol[n * 3] = p.c[0]; this.pCol[n * 3 + 1] = p.c[1]; this.pCol[n * 3 + 2] = p.c[2]; n++;
    }
    this.pg.setDrawRange(0, n);
    for (const a of ['position', 'size', 'alpha', 'color']) this.pg.attributes[a].needsUpdate = true;
    this.points.material.uniforms.light.value = 0.35 + 0.65 * (1 - night);
    this.points.material.uniforms.scale.value = this.r.domElement.height * 0.6;
    if (this.sDirty) { this.skid.geometry.attributes.position.needsUpdate = true; this.skid.geometry.attributes.a.needsUpdate = true; this.sDirty = false; }
    this.skid.geometry.setDrawRange(0, Math.min(this.q, MAXQ) * 6);
  }
}
