#version 450

layout(set = 0, binding = 0) uniform sampler2D uAlbedo;

// One scene light. The layout mirrors GpuSceneRenderer::PreparedLight.
struct PlayerLight {
    vec4 colorIntensity;
    vec4 positionType;
    vec4 forwardShadow;
    vec4 lightParams;
    vec4 areaParams;
    vec4 shadowParams;
    vec4 areaRight; // xyz = right, w = first shadow layer (-1 = no shadow map)
    vec4 areaUp;    // xyz = up, w = shadow layer count
    mat4 shadowMatrices[6];
    vec4 shadowDepth; // x = far plane, y = directional depth bias, zw unused
};

layout(std430, set = 1, binding = 0) readonly buffer PlayerLights {
    PlayerLight uLights[];
};
layout(set = 1, binding = 1) uniform sampler2DArrayShadow uShadowMaps;

layout(location = 0) in vec3 vTint;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUv;
layout(location = 3) in vec3 vWorldPosition;

layout(push_constant) uniform PlayerScenePush {
    mat4 uViewProjection;
    vec4 uCamera;
    vec4 uLightInfo;
    vec4 uMaterial;
    vec4 uMaterial2;
} pc;

layout(location = 0) out vec4 oColor;

const float kPi = 3.14159265358979323846;

// Rotated 16-ray disc used by the editor's soft shadows. Keeping the same
// Vogel-disc pattern makes the player's penumbra direction match the viewport.
const vec2 kShadowDisc[16] = vec2[16](
    vec2(0.176777, 0.000000), vec2(-0.225772, 0.206826),
    vec2(0.034558, -0.393771), vec2(0.284571, 0.371173),
    vec2(-0.522223, -0.092374), vec2(0.494695, -0.314685),
    vec2(-0.165466, 0.615525), vec2(-0.315561, -0.607594),
    vec2(0.684642, 0.250030), vec2(-0.712256, 0.294009),
    vec2(0.343355, -0.733729), vec2(0.253730, 0.808932),
    vec2(-0.764746, -0.443186), vec2(0.897134, -0.197232),
    vec2(-0.547507, 0.778772), vec2(-0.126487, -0.976090));

vec3 safeNormalize(vec3 value) {
    float lengthSquared = dot(value, value);
    return lengthSquared > 1.0e-12 ? value * inversesqrt(lengthSquared) : vec3(0.0, 0.0, 1.0);
}

vec3 normalizeOrZero(vec3 value) {
    float lengthSquared = dot(value, value);
    return lengthSquared > 1.0e-12 ? value * inversesqrt(lengthSquared) : vec3(0.0);
}

float rangeAttenuation(float distanceSq, float range) {
    if (!(range > 0.0) || !(distanceSq >= 0.0)) {
        return 0.0;
    }
    float ratio = distanceSq / (range * range);
    if (ratio >= 1.0) {
        return 0.0;
    }
    float window = 1.0 - ratio * ratio;
    return (window * window) / (1.0 + 25.0 * ratio);
}

void accumulateLight(in PlayerLight light, vec3 toLight, float attenuation, float visibility,
                     vec3 normal, vec3 viewDirection, float shininess,
                     inout vec3 diffuseSum, inout vec3 specularSum) {
    if (!(attenuation > 0.0) || !(visibility > 0.0) ||
        !(light.colorIntensity.w > 0.0)) {
        return;
    }
    float nDotL = dot(normal, toLight);
    if (nDotL <= 0.0) {
        return;
    }
    float power = light.colorIntensity.w * attenuation * visibility;
    diffuseSum += light.colorIntensity.rgb * (power * nDotL);
    vec3 halfVector = normalizeOrZero(toLight + viewDirection);
    float nDotH = max(dot(normal, halfVector), 0.0);
    if (nDotH > 0.0) {
        specularSum += light.colorIntensity.rgb * (power * pow(nDotH, shininess));
    }
}

uint shadowRotation(uint x, uint y, uint lightIndex) {
    uint hash = x * 0x9E3779B1u ^ y * 0x85EBCA77u ^ (lightIndex + 1u) * 0xC2B2AE3Du;
    hash ^= hash >> 15;
    hash *= 0x2C1B3C6Du;
    hash ^= hash >> 12;
    hash *= 0x297A2D39u;
    hash ^= hash >> 15;
    return hash & 63u;
}

float sampleShadowMap(vec2 uv, float layer, float reference) {
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
        // Outside the light frustum. A directional map covers every scene
        // vertex, and the point-face selection below always picks a valid
        // face, so treating the edge as fully lit avoids dark borders.
        return 1.0;
    }
    return texture(uShadowMaps, vec4(uv, layer, reference)).r;
}

float shadowVisibility(in PlayerLight light, int lightIndex, vec3 worldPosition,
                       vec3 normal) {
    float strength = clamp(light.shadowParams.x, 0.0, 1.0);
    int shadowType = int(light.forwardShadow.w + 0.5);
    int layerBase = int(light.areaRight.w + 0.5);
    int type = int(light.positionType.w + 0.5);
    if (shadowType < 1 || layerBase < 0 || type == 3 || !(strength > 0.0)) {
        return 1.0;
    }

    float normalOffset = max(0.0, light.shadowParams.z) * 0.01;
    float tMin = max(0.0005, max(0.0, light.shadowParams.y) * 0.01);
    vec3 origin = worldPosition + normal * normalOffset;
    float nearPlane = light.shadowParams.w;
    float farPlane = light.shadowDepth.x;

    bool directional = type == 0;
    int face = 0;
    if (!directional) {
        if (type == 1) {
            // Cube faces are ordered +X, -X, +Y, -Y, +Z, -Z. Keep this in
            // sync with the matrix table filled by PrepareFrame.
            vec3 relative = origin - light.positionType.xyz;
            vec3 magnitude = abs(relative);
            if (magnitude.x >= magnitude.y && magnitude.x >= magnitude.z) {
                face = relative.x >= 0.0 ? 0 : 1;
            } else if (magnitude.y >= magnitude.z) {
                face = relative.y >= 0.0 ? 2 : 3;
            } else {
                face = relative.z >= 0.0 ? 4 : 5;
            }
        }
    }

    vec4 clip = light.shadowMatrices[face] * vec4(origin, 1.0);
    if (!(clip.w > 0.0)) {
        return 1.0;
    }
    vec3 ndc = clip.xyz / clip.w;
    if (ndc.z <= 0.0 || ndc.z >= 1.0) {
        return 1.0;
    }
    // XY is remapped to texture space; Z is already the 0..1 depth stored by
    // the shadow pass and must not be remapped a second time.
    vec2 shadowUv = ndc.xy * 0.5 + vec2(0.5);

    float bias;
    if (directional) {
        bias = light.shadowDepth.y;
    } else {
        float perspectiveNear = max(0.0001, nearPlane);
        bias = tMin * farPlane * perspectiveNear /
               ((farPlane - perspectiveNear) * clip.w * clip.w);
    }
    float layer = float(layerBase + face);
    float visibility;
    if (shadowType < 2) {
        float reference = ndc.z - bias;
        visibility = sampleShadowMap(shadowUv, layer, reference);
    } else {
        vec2 filterRadius;
        if (directional) {
            float viewDepth = nearPlane + ndc.z * (farPlane - nearPlane);
            // 0.06 rad angular radius at the receiver, in shadow-map UV units.
            mat4 lightMatrix = light.shadowMatrices[0];
            vec2 projectionScale =
                vec2(length(vec3(lightMatrix[0][0], lightMatrix[1][0],
                                 lightMatrix[2][0])),
                     length(vec3(lightMatrix[0][1], lightMatrix[1][1],
                                 lightMatrix[2][1])));
            filterRadius = 0.03 * projectionScale * max(viewDepth, 0.0);
        } else {
            // The emitter is a 0.06-rad disc as seen from the surface, which
            // is a constant UV radius under a perspective light projection.
            mat4 lightMatrix = light.shadowMatrices[face];
            float projectionScale =
                length(vec3(lightMatrix[0][1], lightMatrix[1][1],
                            lightMatrix[2][1]));
            filterRadius = vec2(0.03 * projectionScale);
        }
        // The 16 taps cover a receiver-sized footprint. A sloped receiver
        // has a different depth at every neighbouring tap, so remove that
        // gradient before comparing; otherwise soft shadows dissolve into
        // per-pixel shadow acne on angled ground.
        vec2 uvDx = dFdx(shadowUv);
        vec2 uvDy = dFdy(shadowUv);
        float uvDet = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
        float slopeBias = 0.0;
        if (abs(uvDet) > 1.0e-14) {
            float depthDx = dFdx(ndc.z);
            float depthDy = dFdy(ndc.z);
            vec2 depthGradient =
                vec2(depthDx * uvDy.y - depthDy * uvDy.x,
                     depthDy * uvDx.x - depthDx * uvDx.y) / uvDet;
            slopeBias = (abs(depthGradient.x) * filterRadius.x +
                         abs(depthGradient.y) * filterRadius.y) * 1.05;
        }
        float reference = ndc.z - bias - slopeBias;
        uint rotation = shadowRotation(uint(gl_FragCoord.x), uint(gl_FragCoord.y),
                                       uint(lightIndex));
        float angle = float(rotation) * (2.0 * kPi / 64.0);
        float cosRotation = cos(angle);
        float sinRotation = sin(angle);
        float sum = 0.0;
        for (int sampleIndex = 0; sampleIndex < 16; ++sampleIndex) {
            vec2 disc = kShadowDisc[sampleIndex];
            vec2 rotated = vec2(disc.x * cosRotation - disc.y * sinRotation,
                                disc.x * sinRotation + disc.y * cosRotation);
            sum += sampleShadowMap(shadowUv + rotated * filterRadius, layer, reference);
        }
        visibility = sum / 16.0;
    }
    return 1.0 - (1.0 - visibility) * strength;
}

void accumulateAreaLight(in PlayerLight light, vec3 worldPosition, vec3 normal,
                         vec3 viewDirection, float shininess, inout vec3 diffuseSum,
                         inout vec3 specularSum) {
    vec3 right = light.areaRight.xyz;
    vec3 up = light.areaUp.xyz;
    vec3 forward = safeNormalize(light.forwardShadow.xyz);
    int shape = int(light.areaParams.w + 0.5);
    if (shape == 0) {
        const float nodes[3] = float[3](-0.7745966692, 0.0, 0.7745966692);
        const float weights[3] = float[3](0.5555555556, 0.8888888889, 0.5555555556);
        float halfWidth = max(0.0, light.areaParams.x) * 0.5;
        float halfHeight = max(0.0, light.areaParams.y) * 0.5;
        for (int iy = 0; iy < 3; ++iy) {
            for (int ix = 0; ix < 3; ++ix) {
                float weight = weights[ix] * weights[iy];
                vec2 offset = vec2(halfWidth * nodes[ix], halfHeight * nodes[iy]);
                vec3 samplePosition = light.positionType.xyz +
                                      right * offset.x + up * offset.y;
                vec3 toward = samplePosition - worldPosition;
                float distanceSq = dot(toward, toward);
                float attenuation = (1.0 / (1.0 + distanceSq)) * weight / 4.0;
                vec3 toLight = normalizeOrZero(toward);
                if (dot(toLight, toLight) < 0.5 ||
                    dot(forward, -toLight) <= 0.0) {
                    continue;
                }
                accumulateLight(light, toLight, attenuation, 1.0, normal, viewDirection,
                                shininess, diffuseSum, specularSum);
            }
        }
    } else {
        const float radii[2] = float[2](0.4597008434, 0.8185567014);
        const float weights[2] = float[2](0.1259391805, 0.1323941528);
        float radius = max(0.0, light.areaParams.z);
        const vec3 center = light.positionType.xyz;
        for (int sampleIndex = 0; sampleIndex < 7; ++sampleIndex) {
            vec2 offset;
            float weight;
            if (sampleIndex == 0) {
                offset = vec2(0.0);
                weight = 0.225;
            } else {
                int ring = (sampleIndex - 1) / 3;
                int spoke = (sampleIndex - 1) % 3;
                float angle = 2.0 * kPi * float(spoke) / 3.0;
                offset = vec2(cos(angle), sin(angle)) * (radius * radii[ring]);
                weight = weights[ring];
            }
            vec3 samplePosition = center + right * offset.x + up * offset.y;
            vec3 toward = samplePosition - worldPosition;
            float distanceSq = dot(toward, toward);
            float attenuation = (1.0 / (1.0 + distanceSq)) * weight;
            vec3 toLight = normalizeOrZero(toward);
            if (dot(toLight, toLight) < 0.5 ||
                dot(forward, -toLight) <= 0.0) {
                continue;
            }
            accumulateLight(light, toLight, attenuation, 1.0, normal, viewDirection,
                            shininess, diffuseSum, specularSum);
        }
    }
}

void main() {
    // Texture rows are stored top-to-bottom while scene UVs use the editor's
    // bottom-left origin, so V is flipped at the sampling point.
    vec3 base = texture(uAlbedo, vec2(vUv.x, 1.0 - vUv.y)).rgb * vTint;
    vec3 normal = safeNormalize(vNormal);
    vec3 view = pc.uCamera.w > 0.5
                    ? safeNormalize(pc.uCamera.xyz - vWorldPosition)
                    : safeNormalize(pc.uCamera.xyz);
    float metallic = clamp(pc.uMaterial.x, 0.0, 1.0);
    float smoothness = clamp(pc.uMaterial.y, 0.0, 1.0);
    vec3 emission = vec3(pc.uMaterial.z, pc.uMaterial.w, pc.uMaterial2.x);
    int lightCount = int(pc.uLightInfo.x + 0.5);
    vec3 lit;

    if (lightCount <= 0) {
        // Without scene lights the editor viewport uses this fixed neutral
        // studio key; keeping it identical makes shape-only scenes readable.
        vec3 light = safeNormalize(vec3(-0.35, -0.55, 0.78));
        float diffuse = 0.66 * max(dot(normal, light), 0.0) * (1.0 - 0.24 * metallic);
        float ambient = 0.36 + 0.05 * max(normal.z, 0.0);
        vec3 halfVector = safeNormalize(light + view);
        float shininess = 4.0 + smoothness * smoothness * 150.0;
        float specular = pow(max(dot(normal, halfVector), 0.0), shininess) *
                         (0.10 + 0.62 * smoothness) * (0.40 + 0.60 * metallic);
        float rim = pow(1.0 - max(dot(normal, view), 0.0), 3.0) *
                    (0.045 + 0.075 * smoothness);
        lit = base * (ambient + diffuse + rim + specular * metallic) +
              vec3(specular * (1.0 - metallic)) + emission;
    } else {
        float shininess = 4.0 + smoothness * smoothness * 150.0;
        float diffuseScale = 0.66 * (1.0 - 0.24 * metallic);
        float specularScale =
            (0.10 + 0.62 * smoothness) * (0.40 + 0.60 * metallic);
        float rim = pow(1.0 - max(dot(normal, view), 0.0), 3.0) *
                    (0.045 + 0.075 * smoothness);
        float ambient = 0.12 + 0.035 * max(normal.z, 0.0);
        vec3 diffuseSum = vec3(0.0);
        vec3 specularSum = vec3(0.0);
        vec3 indirectFill = vec3(0.0);

        for (int lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
            PlayerLight light = uLights[lightIndex];
            if (light.lightParams.w > 0.0) {
                indirectFill += light.colorIntensity.rgb *
                                (light.colorIntensity.w * light.lightParams.w * 0.025);
            }
            if (!(light.colorIntensity.w > 0.0)) {
                continue;
            }
            int type = int(light.positionType.w + 0.5);
            if (type == 0) {
                vec3 toLight = -safeNormalize(light.forwardShadow.xyz);
                if (dot(normal, toLight) <= 0.0) {
                    continue;
                }
                float visibility = shadowVisibility(light, lightIndex, vWorldPosition,
                                                    normal);
                accumulateLight(light, toLight, 1.0, visibility, normal, view,
                                shininess, diffuseSum, specularSum);
            } else if (type == 1 || type == 2) {
                vec3 offset = light.positionType.xyz - vWorldPosition;
                float distanceSq = dot(offset, offset);
                float attenuation = rangeAttenuation(distanceSq, light.lightParams.x);
                if (attenuation <= 0.0) {
                    continue;
                }
                vec3 toLight = normalizeOrZero(offset);
                if (dot(toLight, toLight) < 0.5) {
                    continue;
                }
                if (type == 2) {
                    float cosTheta = clamp(dot(-toLight, safeNormalize(light.forwardShadow.xyz)),
                                           -1.0, 1.0);
                    float outerHalf =
                        clamp(light.lightParams.y, 1.0, 179.0) * 0.5 * kPi / 180.0;
                    float innerHalf =
                        clamp(light.lightParams.z, 0.0, light.lightParams.y) * 0.5 *
                        kPi / 180.0;
                    float cosOuter = cos(outerHalf);
                    float cosInner = cos(innerHalf);
                    float cone;
                    if (cosInner > cosOuter + 1.0e-6) {
                        float t = clamp((cosTheta - cosOuter) / (cosInner - cosOuter),
                                        0.0, 1.0);
                        cone = t * t * (3.0 - 2.0 * t);
                    } else {
                        cone = cosTheta >= cosOuter ? 1.0 : 0.0;
                    }
                    attenuation *= cone;
                }
                if (attenuation <= 0.0 || dot(normal, toLight) <= 0.0) {
                    continue;
                }
                float visibility = shadowVisibility(light, lightIndex, vWorldPosition,
                                                    normal);
                accumulateLight(light, toLight, attenuation, visibility, normal, view,
                                shininess, diffuseSum, specularSum);
            } else if (type == 3) {
                accumulateAreaLight(light, vWorldPosition, normal, view, shininess,
                                    diffuseSum, specularSum);
            }
        }

        vec3 channel =
            base * (ambient + rim + indirectFill + diffuseSum * diffuseScale) +
            specularSum * specularScale * (base * metallic + vec3(1.0 - metallic));
        // Emission is added after the lit colour is quantised/clamped, just
        // like the editor's MeshChannel path.
        lit = clamp(channel, 0.0, 1.0) + emission;
    }

    oColor = vec4(clamp(lit, 0.0, 1.0), 1.0);
}
