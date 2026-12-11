import SceneKit

/// Metal shader modifiers (the iPhone counterpart of HLSL surface shaders).
enum Shaders {
    /// Wet asphalt: darkening, glossy film and mirror-flat puddles in the dips, driven by `wetness` (0..1).
    static let wetRoad = """
    #pragma arguments
    float wetness;
    #pragma body
    float3 wp = (scn_frame.inverseViewTransform * float4(_surface.position, 1.0)).xyz;
    float2 q = wp.xz * 0.18;
    float n = sin(q.x * 1.7 + sin(q.y * 1.3) * 1.8) * sin(q.y * 2.1 + cos(q.x * 0.8) * 1.6);
    n = n * 0.5 + 0.5;
    float fine = sin(wp.x * 2.3 + wp.z * 1.1) * sin(wp.z * 2.9 - wp.x * 0.7) * 0.08;
    float w = clamp(wetness, 0.0, 1.0);
    float puddle = smoothstep(0.6, 0.74, n + fine) * clamp(w * 1.5 - 0.25, 0.0, 1.0);
    float film = w * 0.65;
    _surface.roughness = mix(_surface.roughness, 0.03, max(puddle, film * 0.55));
    _surface.diffuse.rgb *= (1.0 - 0.22 * film - 0.3 * puddle);
    float3 up = normalize((scn_frame.viewTransform * float4(0.0, 1.0, 0.0, 0.0)).xyz);
    _surface.normal = normalize(mix(_surface.normal, up, puddle * 0.9));
    """

    /// Ocean / river: three travelling wave trains perturb the normal (sun glints and moving reflections).
    static let water = """
    #pragma body
    float3 wp = (scn_frame.inverseViewTransform * float4(_surface.position, 1.0)).xyz;
    float t = scn_frame.time;
    float2 p = wp.xz;
    float dx = -sin(p.x * 0.21 + t * 1.1) * 0.105
               - sin(p.x * 0.63 + p.y * 0.4 + t * 1.9) * 0.113
               - sin(p.x * 1.7 - p.y * 0.3 - t * 2.6) * 0.085
               - sin(p.x * 3.9 + p.y * 2.1 + t * 4.0) * 0.04;
    float dz =  sin(p.y * 0.17 - t * 0.9) * 0.085
               - sin(p.x * 0.63 + p.y * 0.4 + t * 1.9) * 0.072
               - sin(p.y * 1.9 + p.x * 0.5 + t * 2.2) * 0.095
               - sin(p.y * 4.3 - p.x * 1.3 + t * 3.6) * 0.04;
    float3 nW = normalize(float3(-dx * 0.55, 1.0, -dz * 0.55));
    _surface.normal = normalize((scn_frame.viewTransform * float4(nW, 0.0)).xyz);
    """

    /// Breaks up texture tiling on lawns: large dry/lush patches plus mid-scale mottling, in world space.
    static let grassVariation = """
    #pragma body
    float3 wp = (scn_frame.inverseViewTransform * float4(_surface.position, 1.0)).xyz;
    float2 q = wp.xz;
    float n1 = sin(q.x * 0.11 + sin(q.y * 0.07) * 2.0) * sin(q.y * 0.13 + cos(q.x * 0.06) * 1.7);
    float n2 = sin(q.x * 0.37 + q.y * 0.23) * sin(q.y * 0.41 - q.x * 0.17);
    float n3 = sin(q.x * 0.61 - q.y * 0.37) * sin(q.y * 0.53 + q.x * 0.29);
    float v = n1 * 0.5 + 0.5;
    float3 dry = float3(1.0, 0.9, 0.58);
    float3 lush = float3(0.6, 0.76, 0.62);
    _surface.diffuse.rgb *= mix(lush, dry, smoothstep(0.3, 0.9, v)) * (0.9 + 0.07 * n2 + 0.04 * n3);
    _surface.roughness = clamp(_surface.roughness + 0.05 * n2, 0.0, 1.0);
    """
}
