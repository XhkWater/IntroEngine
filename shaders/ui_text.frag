#version 450

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUV;

layout(binding = 0) uniform sampler2D uAtlas;

layout(location = 0) out vec4 oColor;

void main() {
    float coverage = texture(uAtlas, vUV).r;
    oColor = vec4(vColor.rgb, vColor.a * coverage);
}
