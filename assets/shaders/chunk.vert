#version 450

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec2 inUV;
layout(location = 2) in float inLight;

layout(push_constant) uniform Push {
    mat4 mvp;      // view-projection
    vec4 offset;   // xyz: chunk world origin, w: unused
    vec4 camPos;   // xyz: camera world position, w: unused
} pc;

layout(location = 0) out vec2 vUV;
layout(location = 1) out float vLight;
layout(location = 2) out float vDist;

void main() {
    vec3 world = inPos + pc.offset.xyz;
    gl_Position = pc.mvp * vec4(world, 1.0);
    vUV = inUV;
    vLight = inLight;
    vDist = length(world - pc.camPos.xyz);
}
