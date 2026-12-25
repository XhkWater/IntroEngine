#version 450

layout(location = 0) in vec3 vColor;
layout(location = 1) in vec3 vNormal;

layout(push_constant) uniform PlayerScenePush {
    mat4 uViewProjection;
    vec4 uLightDirection;
} pc;

layout(location = 0) out vec4 oColor;

void main() {
    // Flat two-sided Lambert shading, matching the editor's solid viewport.
    // The CPU already flipped each triangle normal toward the camera.
    vec3 n = normalize(vNormal);
    vec3 l = normalize(pc.uLightDirection.xyz);
    float shade = 0.36 + 0.64 * max(dot(n, l), 0.0);
    oColor = vec4(vColor * shade, 1.0);
}
