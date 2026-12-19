#version 450

layout(binding = 0) uniform sampler2D uAtlas;

layout(location = 0) in vec2 vUV;
layout(location = 1) in float vLight;
layout(location = 2) in float vDist;

layout(push_constant) uniform Push {
    vec4 fog;    // x = near, y = far, z = alpha, w = alphaDiscard (0=off, else 0..1);
                 // negative = entity mode (tint with sky.rgb, no fog)
    vec4 sky;    // rgb = sky color for fog blend (or entity tint), a = unused
} pc;

layout(location = 0) out vec4 outColor;

void main() {
    vec4 tex = texture(uAtlas, vUV);
    if (pc.fog.w > 0.0 && tex.a < pc.fog.w) discard;
    if (pc.fog.w < 0.0) {
        // entity mode: sky.rgb carries the body tint
        outColor = vec4(pc.sky.rgb * vLight, tex.a);
        return;
    }
    float t = clamp((vDist - pc.fog.x) / max(pc.fog.y - pc.fog.x, 0.001), 0.0, 1.0);
    vec3 col = mix(tex.rgb * vLight, pc.sky.rgb, t);
    outColor = vec4(col, tex.a * pc.fog.z);
}
