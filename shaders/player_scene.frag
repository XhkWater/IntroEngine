#version 450

layout(set = 0, binding = 0) uniform sampler2D uAlbedo;

layout(location = 0) in vec3 vTint;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUv;
layout(location = 3) in vec3 vWorldPosition;

layout(push_constant) uniform PlayerScenePush {
    mat4 uViewProjection;
    vec4 uCamera;
    vec4 uLightDirection;
    vec4 uMaterial;
    vec4 uMaterial2;
} pc;

layout(location = 0) out vec4 oColor;

vec3 safeNormalize(vec3 value) {
    float lengthSquared = dot(value, value);
    return lengthSquared > 1.0e-12 ? value * inversesqrt(lengthSquared) : vec3(0.0, 0.0, 1.0);
}

void main() {
    // Texture rows are stored top-to-bottom while scene UVs use the editor's
    // bottom-left origin, so V is flipped at the sampling point.
    vec3 base = texture(uAlbedo, vec2(vUv.x, 1.0 - vUv.y)).rgb * vTint;
    vec3 normal = safeNormalize(vNormal);
    vec3 light = safeNormalize(pc.uLightDirection.xyz);
    vec3 view = pc.uCamera.w > 0.5
                    ? safeNormalize(pc.uCamera.xyz - vWorldPosition)
                    : safeNormalize(pc.uCamera.xyz);
    float metallic = clamp(pc.uMaterial.x, 0.0, 1.0);
    float smoothness = clamp(pc.uMaterial.y, 0.0, 1.0);

    // Same neutral studio response as the editor's object viewport when a
    // scene has no lights: warm diffuse fill, mild rim and a Blinn highlight.
    float diffuse = 0.66 * max(dot(normal, light), 0.0) * (1.0 - 0.24 * metallic);
    float ambient = 0.36 + 0.05 * max(normal.z, 0.0);
    vec3 halfVector = safeNormalize(light + view);
    float shininess = 4.0 + smoothness * smoothness * 150.0;
    float specular = pow(max(dot(normal, halfVector), 0.0), shininess) *
                     (0.10 + 0.62 * smoothness) * (0.40 + 0.60 * metallic);
    float rim = pow(1.0 - max(dot(normal, view), 0.0), 3.0) *
                (0.045 + 0.075 * smoothness);

    vec3 emission = vec3(pc.uMaterial.z, pc.uMaterial.w, pc.uMaterial2.x);
    vec3 lit = base * (ambient + diffuse + rim + specular * metallic) +
               vec3(specular * (1.0 - metallic)) + emission;
    oColor = vec4(clamp(lit, 0.0, 1.0), 1.0);
}
