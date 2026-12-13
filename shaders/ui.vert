#version 450

// Intro Engine custom UI renderer: pixel-space vertices, top-left origin.
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
layout(location = 2) in vec2 aUV;

layout(push_constant) uniform PushConstants {
    vec2 uScreen;
} pc;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

void main() {
    vec2 ndc = aPos / pc.uScreen * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vColor = aColor;
    vUV = aUV;
}
