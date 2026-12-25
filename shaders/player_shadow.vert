#version 450

layout(location = 0) in vec3 aPosition;

layout(push_constant) uniform PlayerShadowPush {
    mat4 uLightViewProjection;
} pc;

void main() {
    gl_Position = pc.uLightViewProjection * vec4(aPosition, 1.0);
}
