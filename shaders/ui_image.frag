#version 450

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUV;

layout(binding = 0) uniform sampler2D uImage;

layout(location = 0) out vec4 oColor;

// Software-rendered RGBA8 viewport bitmap. Bytes are already sRGB-encoded
// scene colours, so they are sampled as-is, like the solid-colour pipeline.
void main() {
    oColor = texture(uImage, vUV);
}
