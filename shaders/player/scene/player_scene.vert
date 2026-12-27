#version 450

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aTint;

layout(push_constant) uniform PlayerScenePush {
    mat4 uViewProjection;
    vec4 uCamera;        // perspective: eye xyz + 1; orthographic: toward-viewer xyz + 0
    vec4 uLightInfo;     // x = scene light count (0 uses the studio fallback)
    vec4 uMaterial;      // metallic, smoothness, emission.r, emission.g
    vec4 uMaterial2;     // emission.b, reserved
} pc;

layout(location = 0) out vec3 vTint;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec2 vUv;
layout(location = 3) out vec3 vWorldPosition;

void main() {
    gl_Position = pc.uViewProjection * vec4(aPosition, 1.0);
    vTint = aTint;
    vNormal = aNormal;
    vUv = aUv;
    vWorldPosition = aPosition;
}
