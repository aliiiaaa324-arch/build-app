// Post-processing for a cinematic, sun-drenched look, plus a resolution upscaler (the role DLSS plays on PCs;
// DLSS itself needs an NVIDIA RTX GPU and cannot run on iPhone/WebGL).
//  1. the scene renders in HDR (half float, MSAA when the preset allows) at a chosen render scale;
//  2. bloom: soft-knee bright pass at 1/4 resolution, blurred at 1/4 and 1/8 for a wide glow around the sun,
//     headlights, neon and lit windows;
//  3. ambient occlusion (SSAO) from the depth buffer at half resolution: contact shading under cars, in corners,
//     where walls meet the ground and around people;
//  4. final pass: contrast-adaptive sharpening while upscaling to the screen (recovers detail lost by rendering
//     at a lower scale), exposure, AgX filmic tone curve, colour grade (warm highlights, cool shadows, vibrance,
//     gentle S-curve; bluer and moodier at night, greyer in rain), vignette, fine film grain, sRGB output.
import * as THREE from 'three';

export const UPSCALE = { native: 1.0, quality: 0.77, balanced: 0.67, performance: 0.5 };

const quadVS = 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }';

export class Post {
  constructor(renderer) {
    this.r = renderer;
    this.scale = 1; this.bloomOn = true; this.msaa = 4; this.aoOn = true;
    this.cam = new THREE.OrthographicCamera(-1, 1, 1, -1, 0, 1);
    this.quad = new THREE.Mesh(new THREE.PlaneGeometry(2, 2));
    this.quad.frustumCulled = false;
    this.scene = new THREE.Scene(); this.scene.add(this.quad);
    const hf = { type: THREE.HalfFloatType, depthBuffer: false };
    this.rtA = new THREE.WebGLRenderTarget(4, 4, hf); this.rtB = new THREE.WebGLRenderTarget(4, 4, hf);
    this.rtC = new THREE.WebGLRenderTarget(4, 4, hf); this.rtD = new THREE.WebGLRenderTarget(4, 4, hf);
    this.bright = new THREE.ShaderMaterial({
      uniforms: { src: { value: null }, texel: { value: new THREE.Vector2() }, thr: { value: 1.0 } }, vertexShader: quadVS, depthTest: false,
      fragmentShader: `uniform sampler2D src; uniform vec2 texel; uniform float thr; varying vec2 vUv;
        void main(){ vec3 c = (texture2D(src, vUv + texel * vec2(-1., -1.)).rgb + texture2D(src, vUv + texel * vec2(1., -1.)).rgb
          + texture2D(src, vUv + texel * vec2(-1., 1.)).rgb + texture2D(src, vUv + texel * vec2(1., 1.)).rgb) * 0.25;
          float l = max(c.r, max(c.g, c.b)); float knee = thr * 0.5;
          float s = clamp(l - thr + knee, 0.0, 2.0 * knee); s = s * s / (4.0 * knee + 1e-4);
          float w = max(s, l - thr) / max(l, 1e-4);
          gl_FragColor = vec4(min(c * w, vec3(30.0)), 1.0); }`,
    });
    this.blur = new THREE.ShaderMaterial({
      uniforms: { src: { value: null }, dir: { value: new THREE.Vector2() } }, vertexShader: quadVS, depthTest: false,
      fragmentShader: `uniform sampler2D src; uniform vec2 dir; varying vec2 vUv;
        void main(){ vec3 c = texture2D(src, vUv).rgb * 0.227;
          c += (texture2D(src, vUv + dir * 1.385).rgb + texture2D(src, vUv - dir * 1.385).rgb) * 0.316;
          c += (texture2D(src, vUv + dir * 3.231).rgb + texture2D(src, vUv - dir * 3.231).rgb) * 0.070;
          gl_FragColor = vec4(c, 1.0); }`,
    });
    // screen-space ambient occlusion (Alchemy-style, normal reconstructed from depth), half resolution
    this.aoMat = new THREE.ShaderMaterial({
      uniforms: { tDepth: { value: null }, texel: { value: new THREE.Vector2() }, invProj: { value: new THREE.Matrix4() }, projScale: { value: 500 }, radius: { value: 0.7 }, frame: { value: 0 } },
      vertexShader: quadVS, depthTest: false,
      fragmentShader: `uniform sampler2D tDepth; uniform vec2 texel; uniform mat4 invProj; uniform float projScale, radius, frame; varying vec2 vUv;
        vec3 vpos(vec2 uv){ float d = texture2D(tDepth, uv).x; vec4 p = invProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0); return p.xyz / p.w; }
        void main(){
          float d0 = texture2D(tDepth, vUv).x; if (d0 >= 0.99999) { gl_FragColor = vec4(1.0); return; }
          vec3 P = vpos(vUv);
          vec3 px = vpos(vUv + vec2(texel.x, 0.0)) - P, nx = P - vpos(vUv - vec2(texel.x, 0.0));
          vec3 py = vpos(vUv + vec2(0.0, texel.y)) - P, ny = P - vpos(vUv - vec2(0.0, texel.y));
          vec3 N = normalize(cross(abs(px.z) < abs(nx.z) ? px : nx, abs(py.z) < abs(ny.z) ? py : ny));
          float rs = clamp(radius * projScale / -P.z, 3.0, 60.0);          // screen radius in pixels
          float ang = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831 + frame;
          float ao = 0.0;
          for (int i = 0; i < 12; i++) {
            float t = (float(i) + 0.5) / 12.0; float a = ang + t * 6.2831 * 3.0;
            vec2 off = vec2(cos(a), sin(a)) * rs * t * texel;
            vec3 v = vpos(vUv + off) - P;
            float vv = dot(v, v);
            ao += max(0.0, dot(v, N) + P.z * 0.002) / (vv + 0.01) * step(vv, radius * radius * 4.0);
          }
          ao = max(0.0, 1.0 - ao * 2.0 * 0.12 * radius / 12.0 * 6.0);
          gl_FragColor = vec4(vec3(pow(ao, 1.6)), 1.0); }`,
    });
    this.final = new THREE.ShaderMaterial({
      uniforms: {
        src: { value: null }, bloomA: { value: null }, bloomB: { value: null }, tAO: { value: null }, aoK: { value: 0 }, texel: { value: new THREE.Vector2() },
        exposure: { value: 1 }, bloom: { value: 0.6 }, sharpen: { value: 0.5 }, night: { value: 0 }, rain: { value: 0 }, time: { value: 0 }, aspect: { value: 2 }, vig: { value: 1 }, grain: { value: 1 },
      }, vertexShader: quadVS, depthTest: false,
      fragmentShader: `uniform sampler2D src, bloomA, bloomB, tAO; uniform float aoK; uniform vec2 texel; uniform float exposure, bloom, sharpen, night, rain, time, aspect, vig, grain; varying vec2 vUv;
        vec3 aces(vec3 x){ // fitted ACES (Hill): input/output matrices around the RRT+ODT fit
          const mat3 I = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
          const mat3 O = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
          x = I * x; vec3 a = x * (x + 0.0245786) - 0.000090537; vec3 b = x * (0.983729 * x + 0.4329510) + 0.238081; return clamp(O * (a / b), 0.0, 1.0); }
        // AgX (Troy Sobotka; polynomial fit by B. Wrensch), the filmic transform used by Blender 4: better hue
        // preservation in bright, saturated light (sunsets, neon, tail lights) than ACES
        vec3 agxCurve(vec3 x){ vec3 x2 = x * x, x4 = x2 * x2;
          return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232; }
        vec3 agx(vec3 c){
          const mat3 inM = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051, 0.0784335999999992, 0.878468636469772, 0.0784336,
                                0.0792237451477643, 0.0791661274605434, 0.879142973793104);
          const mat3 outM = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438, -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
                                 -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
          c = inM * max(c, 1e-10);
          c = clamp((log2(c) + 12.47393) / 16.5, 0.0, 1.0);
          c = agxCurve(c);
          // 'punchy' look: a little more saturation and contrast
          float l = dot(c, vec3(0.2126, 0.7152, 0.0722)); c = l + 1.18 * (c - l); c = pow(max(c, 0.0), vec3(1.08));
          c = outM * c;
          return clamp(pow(max(c, 0.0), vec3(2.2)), 0.0, 1.0); }   // back to linear for the grade
        float luma(vec3 c){ return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
        float hash(vec2 p){ return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
        void main(){
          // contrast-adaptive sharpening on the upscaled image
          vec3 c = texture2D(src, vUv).rgb;
          vec3 n = texture2D(src, vUv + vec2(0.0, texel.y)).rgb, s = texture2D(src, vUv - vec2(0.0, texel.y)).rgb;
          vec3 e = texture2D(src, vUv + vec2(texel.x, 0.0)).rgb, w = texture2D(src, vUv - vec2(texel.x, 0.0)).rgb;
          vec3 mn = min(c, min(min(n, s), min(e, w))), mx = max(c, max(max(n, s), max(e, w)));
          vec3 amp = sqrt(clamp(min(mn, 2.0 - mx) / max(mx, 1e-4), 0.0, 1.0));
          vec3 wgt = -amp * mix(0.125, 0.2, sharpen) * sharpen;
          c = max((c + (n + s + e + w) * wgt) / (1.0 + 4.0 * wgt), 0.0);
          c *= mix(1.0, texture2D(tAO, vUv).r, aoK);   // ambient occlusion (before bloom: lights are not occluded)
          // bloom
          c += (texture2D(bloomA, vUv).rgb * 0.6 + texture2D(bloomB, vUv).rgb * 0.8) * bloom;
          c *= exposure;
          // pre-tonemap white balance: warm sun by day, cooler moonlight at night
          c *= mix(vec3(1.05, 1.0, 0.93), vec3(0.88, 0.95, 1.12), night);
          vec3 t = agx(c * 1.25);
          // grade in display space: split-tone shadows/highlights, vibrance, S-curve
          float L = luma(t);
          vec3 shadowTint = mix(vec3(0.97, 1.0, 1.04), vec3(0.9, 0.97, 1.12), night);
          vec3 highTint = mix(vec3(1.04, 1.0, 0.94), vec3(1.0, 0.98, 1.0), night);
          t *= mix(shadowTint, highTint, smoothstep(0.15, 0.75, L));
          float sat = max(t.r, max(t.g, t.b)) - min(t.r, min(t.g, t.b));
          float vib = mix(0.28, 0.12, night) * (1.0 - rain * 0.7);
          t = mix(vec3(L), t, 1.0 + vib * (1.0 - sat));
          t = mix(vec3(luma(t)), t, 1.0 - rain * 0.25);
          t = mix(t, t * t * (3.0 - 2.0 * t), 0.22);           // gentle S-curve
          // vignette and grain
          vec2 d = (vUv - 0.5) * vec2(aspect, 1.0) * 0.62;
          t *= 1.0 - dot(d, d) * 0.55 * vig;
          t += (hash(vUv * 1024.0 + time) - 0.5) * 0.012 * grain;
          // sRGB encode
          t = clamp(t, 0.0, 1.0);
          t = mix(t * 12.92, 1.055 * pow(t, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, t));
          gl_FragColor = vec4(t, 1.0); }`,
    });
    this.size = new THREE.Vector2();
    this.setSize();
  }
  configure({ scale, bloom, msaa, ao }) {
    if (scale !== undefined) this.scale = scale;
    if (bloom !== undefined) this.bloomOn = bloom;
    if (msaa !== undefined && msaa !== this.msaa) { this.msaa = msaa; this.rtScene?.dispose(); this.rtScene = null; }
    if (ao !== undefined) this.aoOn = ao;
    this.setSize();
  }
  setSize() {
    this.r.getDrawingBufferSize(this.size);
    const w = Math.max(64, Math.round(this.size.x * this.scale)), h = Math.max(64, Math.round(this.size.y * this.scale));
    if (!this.rtScene) {
      this.rtScene = new THREE.WebGLRenderTarget(w, h, { type: THREE.HalfFloatType, samples: this.msaa });
      this.rtScene.depthTexture = new THREE.DepthTexture(w, h); this.rtScene.depthTexture.type = THREE.UnsignedIntType;
    }
    this.rtScene.setSize(w, h);
    const hw = Math.max(32, w >> 1), hh = Math.max(32, h >> 1);
    if (!this.rtAO) { const o = { type: THREE.UnsignedByteType, depthBuffer: false }; this.rtAO = new THREE.WebGLRenderTarget(hw, hh, o); this.rtAO2 = new THREE.WebGLRenderTarget(hw, hh, o); }
    this.rtAO.setSize(hw, hh); this.rtAO2.setSize(hw, hh);
    const qw = Math.max(16, w >> 2), qh = Math.max(16, h >> 2);
    this.rtA.setSize(qw, qh); this.rtB.setSize(qw, qh); this.rtC.setSize(qw >> 1, qh >> 1); this.rtD.setSize(qw >> 1, qh >> 1);
    this.final.uniforms.texel.value.set(1 / w, 1 / h);
    this.final.uniforms.aspect.value = w / h;
  }
  pass(mat, target) { this.quad.material = mat; this.r.setRenderTarget(target); this.r.render(this.scene, this.cam); }
  render(scene, camera, params) {
    const r = this.r;
    r.getDrawingBufferSize(this.tmp || (this.tmp = new THREE.Vector2()));
    if (this.tmp.x !== this.size.x || this.tmp.y !== this.size.y) this.setSize();
    r.setRenderTarget(this.rtScene); r.render(scene, camera);
    const F = this.final.uniforms;
    if (this.aoOn) {
      const A = this.aoMat.uniforms;
      A.tDepth.value = this.rtScene.depthTexture; A.texel.value.set(1 / this.rtScene.width, 1 / this.rtScene.height);
      A.invProj.value.copy(camera.projectionMatrixInverse); A.projScale.value = this.rtScene.height * 0.5 * camera.projectionMatrix.elements[5];
      A.frame.value = 0;
      this.pass(this.aoMat, this.rtAO);
      const B = this.blur.uniforms;      // soften the noise
      B.src.value = this.rtAO.texture; B.dir.value.set(1 / this.rtAO.width, 0); this.pass(this.blur, this.rtAO2);
      B.src.value = this.rtAO2.texture; B.dir.value.set(0, 1 / this.rtAO.height); this.pass(this.blur, this.rtAO);
      F.tAO.value = this.rtAO.texture; F.aoK.value = 0.85 * (1 - params.night * 0.5);
    } else { F.tAO.value = this.whiteTex || (this.whiteTex = Object.assign(new THREE.DataTexture(new Uint8Array([255, 255, 255, 255]), 1, 1), { needsUpdate: true })); F.aoK.value = 0; }
    if (this.bloomOn) {
      this.bright.uniforms.src.value = this.rtScene.texture; this.bright.uniforms.texel.value.set(1 / this.rtScene.width, 1 / this.rtScene.height);
      this.bright.uniforms.thr.value = params.night > 0.5 ? 0.75 : 1.1;
      this.pass(this.bright, this.rtA);
      const B = this.blur.uniforms;
      B.src.value = this.rtA.texture; B.dir.value.set(1 / this.rtA.width, 0); this.pass(this.blur, this.rtB);
      B.src.value = this.rtB.texture; B.dir.value.set(0, 1 / this.rtA.height); this.pass(this.blur, this.rtA);
      B.src.value = this.rtA.texture; B.dir.value.set(1 / this.rtC.width, 0); this.pass(this.blur, this.rtC);
      B.src.value = this.rtC.texture; B.dir.value.set(0, 1 / this.rtC.height); this.pass(this.blur, this.rtD);
      F.bloomA.value = this.rtA.texture; F.bloomB.value = this.rtD.texture; F.bloom.value = params.night > 0.5 ? 0.9 : 0.55;
    } else { F.bloomA.value = F.bloomB.value = this.blackTex || (this.blackTex = new THREE.DataTexture(new Uint8Array([0, 0, 0, 255]), 1, 1)); this.blackTex.needsUpdate = true; F.bloom.value = 0; }
    F.src.value = this.rtScene.texture;
    F.exposure.value = params.exposure; F.night.value = params.night; F.rain.value = params.rain; F.time.value = (F.time.value + 0.37) % 100;
    F.sharpen.value = this.scale < 0.99 ? 0.85 : 0.45;
    this.pass(this.final, null);
  }
}
