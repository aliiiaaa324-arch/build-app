shader_type spatial;
// Alpha-cut foliage cards: wind sway grows with height above `sway_from`, light shines through the leaves.
render_mode cull_disabled, depth_draw_opaque;

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform float sway = 0.06;
uniform float sway_from = 5.0;
uniform vec3 translucency = vec3(0.32, 0.42, 0.12);

void vertex() {
	vec3 wp = (MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	float h = max(VERTEX.y - sway_from, 0.0);
	float gust = sin(TIME * 0.7 + wp.x * 0.05) * 0.5 + 0.5;
	float w = (sin(TIME * 1.4 + wp.x * 0.3 + wp.z * 0.2) * (0.6 + 0.6 * gust) + sin(TIME * 3.7 + VERTEX.x * 2.0) * 0.25) * sway * h;
	VERTEX.x += w;
	VERTEX.z += w * 0.55;
	VERTEX.y -= abs(w) * 0.25;
}

void fragment() {
	vec4 c = texture(albedo_tex, UV);
	if (c.a < 0.5) {
		discard;
	}
	ALBEDO = c.rgb * COLOR.rgb;
	ROUGHNESS = 0.72;
	SPECULAR = 0.35;
	BACKLIGHT = translucency * COLOR.rgb;
}
