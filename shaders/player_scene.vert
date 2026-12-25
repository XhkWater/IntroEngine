#version 450

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;

layout(push_constant) uniform PlayerScenePush {
    mat4 uViewProjection;
    vec4 uLightDirection;
} pc;

layout(location = 0) out vec3 vColor;
layout(location = 1) out vec3 vNormal;

void main() {
    gl_Position = pc.uViewProjection * vec4(aPosition, 1.0);
    vColor = aColor;
    vNormal = aNormal;
}
