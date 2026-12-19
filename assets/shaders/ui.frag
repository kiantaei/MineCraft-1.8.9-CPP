#version 450

layout(binding = 0) uniform sampler2D uAtlas;

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;

layout(location = 0) out vec4 outColor;

void main() {
    vec4 tex = texture(uAtlas, vUV);
    outColor = tex * vColor;
}
