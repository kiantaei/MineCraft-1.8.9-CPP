#version 450

layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec4 inColor;

layout(push_constant) uniform Push {
    mat4 ortho; // pixel-space to NDC
} pc;

layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vColor;

void main() {
    gl_Position = pc.ortho * vec4(inPos, 0.0, 1.0);
    vUV = inUV;
    vColor = inColor;
}
