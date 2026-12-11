shader_type spatial;
// World-space ground: two texture scales blended to hide tiling, low-frequency tint variation (dry / worn patches).
uniform sampler2D diff : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D nrm : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D rough : hint_roughness_gray, filter_linear_mipmap_anisotropic, repeat_enable;
uniform float scale = 0.25;
uniform vec3 tint_a : source_color = vec3(1.0);
uniform vec3 tint_b : source_color = vec3(0.9);
uniform float patchiness = 0.5;
uniform float wet = 0.0;

varying vec3 wp;

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

void vertex() {
	wp = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	vec2 uv = wp.xz * scale;
	vec2 uv2 = wp.xz * scale * 0.27 + vec2(0.37, 0.71);
	vec3 a = texture(diff, uv).rgb;
	vec3 b = texture(diff, uv2).rgb;
	float n = vnoise(wp.xz * 0.04) * 0.55 + vnoise(wp.xz * 0.15) * 0.3 + vnoise(wp.xz * 0.6) * 0.15;
	vec3 c = mix(a, b, 0.35 + 0.3 * n);
	vec3 tint = mix(tint_a, tint_b, smoothstep(0.5 - patchiness * 0.3, 0.5 + patchiness * 0.3, n));
	ALBEDO = c * tint * (1.0 - wet * 0.35);
	NORMAL_MAP = mix(texture(nrm, uv).rgb, texture(nrm, uv2).rgb, 0.3);
	ROUGHNESS = mix(texture(rough, uv).r, 0.08, wet);
	SPECULAR = 0.4;
}
