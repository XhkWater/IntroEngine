#version 450

// Fullscreen triangle for compositing a GPU-rendered scene image behind the
// UI. No vertex buffer is needed; the top-left of the image is uv (0, 0).

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

void main() {
    vec2 uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
    vUV = uv;
    vColor = vec4(1.0);
}
