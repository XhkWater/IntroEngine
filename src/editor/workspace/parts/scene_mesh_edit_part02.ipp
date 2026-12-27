bool MeshConeMayIntersectCasters(const std::vector<MeshShadowObject>& casters,
                                 const Vec3& origin, const Vec3& centerRay, float tanHalfAngle,
                                 int skipCaster) {
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        if (static_cast<int>(casterIndex) == skipCaster) {
            continue;
        }
        if (MeshConeMayIntersectObject(casters[casterIndex], origin, centerRay, tanHalfAngle)) {
            return true;
        }
    }
    return false;
}

struct MeshProjectedShadowTriangle {
    float u[3]{};
    float v[3]{};
    float s[3]{};
    float minU = 0.0f;
    float maxU = 0.0f;
    float minV = 0.0f;
    float maxV = 0.0f;
    float minS = 0.0f;
    float maxS = 0.0f;
    int casterIndex = -1;
};

// Per-frame directional light-space data for the exact cone/triangle test.
// Vertices are projected onto the tangent plane around the centre light ray
// once, so each shadow sample only subtracts its own origin coordinates.
struct MeshDirectionalSoftTester {
    bool valid = false;
    Vec3 centerRay{};
    Vec3 tangentU{};
    Vec3 tangentV{};
    float tanHalfAngle = 0.0f;
    std::vector<MeshProjectedShadowTriangle> triangles;
};

MeshDirectionalSoftTester BuildMeshDirectionalSoftTester(
    const MeshShadeLight& item, const std::vector<MeshShadowObject>& casters) {
    MeshDirectionalSoftTester tester;
    if (item.light.type != SceneLightType::Directional ||
        item.light.shadowType != SceneShadowType::SoftShadows ||
        !(item.light.intensity > 0.0f) || !(item.light.shadowStrength > 0.0f)) {
        return tester;
    }
    tester.centerRay = MeshUnitOr(MeshScale(item.forward, -1.0f), {0.0f, 0.0f, 1.0f});
    tester.tanHalfAngle =
        kSoftShadowAngularRadius /
        std::sqrt(1.0f - kSoftShadowAngularRadius * kSoftShadowAngularRadius);
    const Vec3 helper = std::fabs(tester.centerRay.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f}
                                                              : Vec3{0.0f, 1.0f, 0.0f};
    tester.tangentU = MeshNormalize(MeshCross(helper, tester.centerRay));
    tester.tangentV = MeshNormalize(MeshCross(tester.centerRay, tester.tangentU));
    size_t triangleCount = 0;
    for (const MeshShadowObject& caster : casters) {
        triangleCount += caster.triangles.size();
    }
    tester.triangles.reserve(triangleCount);
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        for (const MeshShadowTriangle& triangle : casters[casterIndex].triangles) {
            MeshProjectedShadowTriangle projected;
            projected.casterIndex = static_cast<int>(casterIndex);
            const Vec3 points[3] = {triangle.a, triangle.b, triangle.c};
            for (int i = 0; i < 3; ++i) {
                projected.u[i] = MeshDot(points[i], tester.tangentU);
                projected.v[i] = MeshDot(points[i], tester.tangentV);
                projected.s[i] = MeshDot(points[i], tester.centerRay);
            }
            projected.minU = std::min({projected.u[0], projected.u[1], projected.u[2]});
            projected.maxU = std::max({projected.u[0], projected.u[1], projected.u[2]});
            projected.minV = std::min({projected.v[0], projected.v[1], projected.v[2]});
            projected.maxV = std::max({projected.v[0], projected.v[1], projected.v[2]});
            projected.minS = std::min({projected.s[0], projected.s[1], projected.s[2]});
            projected.maxS = std::max({projected.s[0], projected.s[1], projected.s[2]});
            tester.triangles.push_back(projected);
        }
    }
    tester.valid = !tester.triangles.empty();
    return tester;
}

// Exact (up to float rounding) test of whether the finite shadow-ray cone can
// reach a triangle. In gnomonic coordinates a ray is (a, b) = (u/s, v/s), the
// sample cone is the disc a^2 + b^2 <= tanHalfAngle^2, and a triangle becomes a
// convex polygon. The cone misses the triangle when the polygon lies entirely
// outside the disc. Returns true only when the cone may touch the triangle.
bool MeshConeMayIntersectTriangle(const MeshProjectedShadowTriangle& triangle, float originU,
                                  float originV, float originS, float tanHalfAngleSq) {
    constexpr float kPlaneEps = 1.0e-5f;
    Vec2 polygon[4]{};
    int count = 0;
    float u[3];
    float v[3];
    float s[3];
    for (int i = 0; i < 3; ++i) {
        u[i] = triangle.u[i] - originU;
        v[i] = triangle.v[i] - originV;
        s[i] = triangle.s[i] - originS;
    }
    for (int i = 0; i < 3; ++i) {
        const int next = (i + 1) % 3;
        const bool inside = s[i] > kPlaneEps;
        const bool nextInside = s[next] > kPlaneEps;
        if (inside) {
            polygon[count++] = {u[i] / s[i], v[i] / s[i]};
        }
        if (inside != nextInside) {
            const float t = (kPlaneEps - s[i]) / (s[next] - s[i]);
            const float clipU = u[i] + (u[next] - u[i]) * t;
            const float clipV = v[i] + (v[next] - v[i]) * t;
            polygon[count++] = {clipU / kPlaneEps, clipV / kPlaneEps};
        }
    }
    if (count < 3) {
        return false;
    }
    bool hasPositive = false;
    bool hasNegative = false;
    for (int i = 0; i < count; ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % count];
        const float cross = a.x * b.y - a.y * b.x;
        hasPositive = hasPositive || cross > 0.0f;
        hasNegative = hasNegative || cross < 0.0f;
    }
    if (!(hasPositive && hasNegative)) {
        return true; // The apex projects inside the triangle's shadow cone.
    }
    float minimumDistanceSq = std::numeric_limits<float>::infinity();
    for (int i = 0; i < count; ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % count];
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float lengthSq = dx * dx + dy * dy;
        float t = 0.0f;
        if (lengthSq > 1.0e-20f) {
            t = std::clamp(-(a.x * dx + a.y * dy) / lengthSq, 0.0f, 1.0f);
        }
        const float px = a.x + dx * t;
        const float py = a.y + dy * t;
        minimumDistanceSq = std::min(minimumDistanceSq, px * px + py * py);
    }
    return minimumDistanceSq <= tanHalfAngleSq;
}

bool MeshConeMayIntersectTester(const MeshDirectionalSoftTester& tester, const Vec3& origin,
                                int skipCaster) {
    const float originU = MeshDot(origin, tester.tangentU);
    const float originV = MeshDot(origin, tester.tangentV);
    const float originS = MeshDot(origin, tester.centerRay);
    const float tanHalfAngleSq = tester.tanHalfAngle * tester.tanHalfAngle;
    for (const MeshProjectedShadowTriangle& triangle : tester.triangles) {
        if (triangle.casterIndex == skipCaster) {
            continue;
        }
        if (triangle.maxS <= originS + 1.0e-5f) {
            continue;
        }
        // A cone point at depth s lies within tanHalfAngle * |s - originS|
        // laterally from the sample origin. Reject triangles whose light-space
        // bounding box cannot reach that footprint before doing the divisions
        // of the exact projected-polygon test.
        // Lower bound on the lateral distance from the sample origin to the
        // triangle's light-space (u, v) bounding rectangle. Using the farthest
        // corner here would over-estimate clearance and wrongly skip long
        // triangles that pass close to the cone.
        const float minAbsU = triangle.minU > originU
                                  ? triangle.minU - originU
                                  : (triangle.maxU < originU ? originU - triangle.maxU : 0.0f);
        const float minAbsV = triangle.minV > originV
                                  ? triangle.minV - originV
                                  : (triangle.maxV < originV ? originV - triangle.maxV : 0.0f);
        const float ds = std::max(std::fabs(triangle.minS - originS),
                                  std::fabs(triangle.maxS - originS));
        if (minAbsU * minAbsU + minAbsV * minAbsV > tanHalfAngleSq * ds * ds) {
            continue;
        }
        if (MeshConeMayIntersectTriangle(triangle, originU, originV, originS,
                                         tanHalfAngleSq)) {
            return true;
        }
    }
    return false;
}

bool MeshRayOccluded(const std::vector<MeshShadowObject>& casters, const Vec3& origin,
                     const Vec3& direction, float maxDistance, float tMin,
                     float nearPlane, bool clipNearPlane, int skipCaster) {
    const float paddedTMin = std::max(0.0f, tMin);
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        if (static_cast<int>(casterIndex) == skipCaster) {
            continue;
        }
        const MeshShadowObject& object = casters[casterIndex];
        float firstHit = 0.0f;
        if (!MeshRayIntersectsBounds(origin, direction, object.boundsMin, object.boundsMax,
                                     maxDistance, paddedTMin, &firstHit)) {
            continue;
        }
        if (object.solidBounds) {
            if (clipNearPlane && maxDistance - firstHit < nearPlane) {
                continue;
            }
            return true;
        }
        if (!object.bvhNodes.empty()) {
            if (MeshRayOccludedBvh(object, origin, direction, maxDistance, paddedTMin, nearPlane,
                                   clipNearPlane)) {
                return true;
            }
            continue;
        }
        for (const MeshShadowTriangle& triangle : object.triangles) {
            float hitDistance = 0.0f;
            if (!MeshRayIntersectsTriangle(origin, direction, triangle, maxDistance,
                                           hitDistance)) {
                continue;
            }
            if (hitDistance <= tMin) {
                continue;
            }
            if (clipNearPlane && maxDistance - hitDistance < nearPlane) {
                // Geometry closer to a local light than its Near Plane is
                // clipped from the light's point of view and cannot cast.
                continue;
            }
            return true;
        }
    }
    return false;
}

float MeshLightVisibility(const MeshShadeLight& item,
                          const std::vector<MeshShadowObject>& casters,
                          const Vec3& worldPosition, const Vec3& surfaceNormal,
                          int skipCaster, uint32_t sampleRotation,
                          const MeshDirectionalSoftTester* directionalTester = nullptr) {
    const SceneLight& light = item.light;
    if (casters.empty() || light.type == SceneLightType::Area ||
        light.shadowType == SceneShadowType::NoShadows || !(light.intensity > 0.0f) ||
        !(light.shadowStrength > 0.0f)) {
        return 1.0f;
    }
    const bool directional = light.type == SceneLightType::Directional;
    // Bias values are small world-space nudges: move the ray origin out along
    // the normal, then ignore intersections closer to it than the depth bias.
    const float normalOffset = std::max(0.0f, light.shadowNormalBias) * 0.01f;
    const float tMin = std::max(0.0005f, std::max(0.0f, light.shadowBias) * 0.01f);
    const Vec3 origin = MeshAdd(worldPosition, MeshScale(surfaceNormal, normalOffset));
    Vec3 centerRay{};
    float centerDistance = 0.0f;
    if (directional) {
        centerRay = MeshUnitOr(MeshScale(item.forward, -1.0f), {0.0f, 0.0f, 1.0f});
        centerDistance = 1.0e30f;
    } else {
        const Vec3 offset = MeshSub(item.position, origin);
        const float distanceSq = MeshDot(offset, offset);
        if (!(distanceSq > 1.0e-12f)) {
            return 1.0f;
        }
        centerDistance = std::sqrt(distanceSq);
        if (centerDistance <= tMin) {
            return 1.0f;
        }
        centerRay = MeshScale(offset, 1.0f / centerDistance);
    }
    const float nearPlane = directional ? 0.0f : std::max(0.0f, light.shadowNearPlane);
    if (light.shadowType == SceneShadowType::HardShadows) {
        return MeshRayOccluded(casters, origin, centerRay, centerDistance, tMin, nearPlane,
                               !directional, skipCaster)
                   ? 0.0f
                   : 1.0f;
    }
    // Soft shadows: spread sample rays over a small virtual emitter disc
    // around the light. A blocker near the shadow edge covers only part of
    // the samples, producing a fractional penumbra instead of a hard step.
    // Every sample ray stays inside a cone around the centre ray, so casters
    // whose bounds (grown by the cone radius at their distance) miss that
    // centre ray cannot affect any sample. Fully lit pixels reject here after
    // one slab test per caster instead of tracing the whole sample pattern.
    const float emitterRadius = directional
                                    ? 0.0f
                                    : std::max(centerDistance * kSoftShadowAngularRadius,
                                               0.0005f);
    const float tanHalfAngle =
        directional ? kSoftShadowAngularRadius /
                          std::sqrt(1.0f - kSoftShadowAngularRadius * kSoftShadowAngularRadius)
                    : std::max(kSoftShadowAngularRadius, 0.0005f / centerDistance);
    // Most shadow samples are either completely lit or completely blocked.
    // Certify those cases cheaply and only trace the full sixteen-ray pattern
    // where the penumbra can actually change the result:
    //  - If the centre ray is blocked well inside a convex source polygon, the
    //    cone displacement bound proves every sample ray hits that polygon.
    //    Otherwise each sample ray is first tested against that same polygon
    //    (both triangles of a quad) and only full-scene BVH lookups are paid
    //    for rays that escape it.
    //  - If the centre ray misses and the finite sample cone misses every
    //    triangle, the sample is fully lit.
    // Both certificates return exactly the visibility the full pattern gives.
    if (directional && light.shadowType == SceneShadowType::SoftShadows) {
        const MeshShadowTriangle* blockerTriangle = nullptr;
        float blockerDistance = 0.0f;
        int blockerCasterIndex = -1;
        const bool centerBlocked =
            MeshRayFindBlocker(casters, origin, centerRay, centerDistance, tMin, nearPlane,
                               false, skipCaster, blockerTriangle, blockerDistance,
                               blockerCasterIndex);
        if (!centerBlocked) {
            const bool coneMayIntersect =
                directionalTester != nullptr && directionalTester->valid
                    ? MeshConeMayIntersectTester(*directionalTester, origin, skipCaster)
                    : MeshConeMayIntersectCasters(casters, origin, centerRay, tanHalfAngle,
                                                  skipCaster);
            if (!coneMayIntersect) {
                return 1.0f;
            }
        } else if (blockerTriangle != nullptr) {
            const MeshShadowObject& blockerCaster =
                casters[static_cast<size_t>(blockerCasterIndex)];
            if (MeshSoftBlockerCoversPattern(blockerCaster, *blockerTriangle, origin, centerRay,
                                             blockerDistance, tanHalfAngle, tMin)) {
                return 0.0f;
            }
            const Vec3 helper = std::fabs(centerRay.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f}
                                                               : Vec3{0.0f, 1.0f, 0.0f};
            const Vec3 tangentU = MeshNormalize(MeshCross(helper, centerRay));
            const Vec3 tangentV = MeshNormalize(MeshCross(centerRay, tangentU));
            const MeshShadowSampleSet& samples =
                MeshSoftShadowSampleSets()[sampleRotation];
            const MeshShadowPolygon* blockerPolygon = nullptr;
            if (blockerTriangle->polygonIndex >= 0 &&
                static_cast<size_t>(blockerTriangle->polygonIndex) <
                    blockerCaster.polygons.size()) {
                const MeshShadowPolygon& candidate =
                    blockerCaster.polygons[static_cast<size_t>(blockerTriangle->polygonIndex)];
                if (candidate.triangleCount > 0 && candidate.firstTriangle >= 0 &&
                    static_cast<size_t>(candidate.firstTriangle) +
                            static_cast<size_t>(candidate.triangleCount) <=
                        blockerCaster.triangles.size()) {
                    blockerPolygon = &candidate;
                }
            }
            int blocked = 0;
            for (int i = 0; i < kSoftShadowRayCount; ++i) {
                const MeshShadowDiscSample& sample = samples[static_cast<size_t>(i)];
                const Vec3 ray = MeshNormalize(MeshAdd(
                    centerRay,
                    MeshAdd(MeshScale(tangentU, sample.x * kSoftShadowAngularRadius),
                            MeshScale(tangentV, sample.y * kSoftShadowAngularRadius))));
                float hitDistance = 0.0f;
                bool hitsBlocker = false;
                if (blockerPolygon != nullptr) {
                    for (int t = blockerPolygon->firstTriangle;
                         t < blockerPolygon->firstTriangle + blockerPolygon->triangleCount; ++t) {
                        if (MeshRayIntersectsTriangle(
                                origin, ray,
                                blockerCaster.triangles[static_cast<size_t>(t)], centerDistance,
                                hitDistance) &&
                            hitDistance > tMin) {
                            hitsBlocker = true;
                            break;
                        }
                    }
                } else if (MeshRayIntersectsTriangle(origin, ray, *blockerTriangle,
                                                     centerDistance, hitDistance) &&
                           hitDistance > tMin) {
                    hitsBlocker = true;
                }
                if (hitsBlocker) {
                    ++blocked;
                } else if (MeshRayOccluded(casters, origin, ray, centerDistance, tMin,
                                           nearPlane, false, skipCaster)) {
                    ++blocked;
                }
            }
            return 1.0f - static_cast<float>(blocked) /
                              static_cast<float>(kSoftShadowRayCount);
        }
    }
    bool anyCasterInCone = false;
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        if (static_cast<int>(casterIndex) == skipCaster) {
            continue;
        }
        const MeshShadowObject& object = casters[casterIndex];
        float maxReach = 0.0f;
        if (directional) {
            const float dx = std::max(std::fabs(object.boundsMin.x - origin.x),
                                      std::fabs(object.boundsMax.x - origin.x));
            const float dy = std::max(std::fabs(object.boundsMin.y - origin.y),
                                      std::fabs(object.boundsMax.y - origin.y));
            const float dz = std::max(std::fabs(object.boundsMin.z - origin.z),
                                      std::fabs(object.boundsMax.z - origin.z));
            maxReach = std::sqrt(dx * dx + dy * dy + dz * dz);
        } else {
            maxReach = centerDistance + emitterRadius;
        }
        const float coneRadius = maxReach * tanHalfAngle;
        const Vec3 expand{coneRadius, coneRadius, coneRadius};
        const float cullMaxDistance =
            directional ? 1.0e30f : centerDistance + emitterRadius + coneRadius;
        if (MeshRayIntersectsBounds(origin, centerRay, MeshSub(object.boundsMin, expand),
                                    MeshAdd(object.boundsMax, expand), cullMaxDistance, 0.0f)) {
            anyCasterInCone = true;
            break;
        }
    }
    if (!anyCasterInCone) {
        return 1.0f;
    }
    const Vec3 helper = std::fabs(centerRay.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f}
                                                       : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 tangentU = MeshNormalize(MeshCross(helper, centerRay));
    const Vec3 tangentV = MeshNormalize(MeshCross(centerRay, tangentU));
    const MeshShadowSampleSet& samples = MeshSoftShadowSampleSets()[sampleRotation];
    int blocked = 0;
    for (int i = 0; i < kSoftShadowRayCount; ++i) {
        const MeshShadowDiscSample& sample = samples[static_cast<size_t>(i)];
        const float ox = sample.x;
        const float oy = sample.y;
        Vec3 ray = centerRay;
        float rayDistance = centerDistance;
        if (directional) {
            ray = MeshNormalize(MeshAdd(
                centerRay, MeshAdd(MeshScale(tangentU, ox * kSoftShadowAngularRadius),
                                   MeshScale(tangentV, oy * kSoftShadowAngularRadius))));
        } else {
            const Vec3 samplePosition =
                MeshAdd(item.position, MeshAdd(MeshScale(tangentU, ox * emitterRadius),
                                               MeshScale(tangentV, oy * emitterRadius)));
            const Vec3 sampleOffset = MeshSub(samplePosition, origin);
            const float sampleDistanceSq = MeshDot(sampleOffset, sampleOffset);
            if (!(sampleDistanceSq > 1.0e-12f)) {
                ++blocked;
                continue;
            }
            rayDistance = std::sqrt(sampleDistanceSq);
            ray = MeshScale(sampleOffset, 1.0f / rayDistance);
        }
        if (MeshRayOccluded(casters, origin, ray, rayDistance, tMin, nearPlane, !directional,
                            skipCaster)) {
            ++blocked;
        }
    }
    return 1.0f - static_cast<float>(blocked) / static_cast<float>(kSoftShadowRayCount);
}

struct MeshFaceShadeLight {
    MeshLightAccum contribution{};
    // This light contributes direct light to the face and has a shadow mode
    // that can darken it.
    bool shadowCapable = false;
};

// Per-face lighting terms. Direct light is kept per scene light so projected
// shadow rays can attenuate each light independently per visible pixel, while
// the face's diffuse/specular response itself stays flat-shaded as before.
struct MeshFaceShade {
    bool fallback = false;
    Color fallbackColor{};
    Vec3 base{};
    Vec3 normal{};
    float metallic = 0.0f;
    float smoothness = 0.5f;
    float diffuseScale = 0.0f;
    float specularScale = 0.0f;
    float ambient = 0.0f;
    float rim = 0.0f;
    Vec3 indirectFill{};
    Vec3 viewDirection{};
    std::vector<MeshFaceShadeLight> lights;

    Color Evaluate(const float* visibility) const {
        return EvaluateBase(base, visibility);
    }

    // Affine lighting response of a textured pixel: the per-pixel work is
    //   colour = round(clamp(albedo * mul + add))
    // where `mul` and `add` depend only on the face, not on the sampled
    // texel. Computing them once per face keeps the textured raster pass free
    // of per-pixel pow() calls for the fallback studio light and of repeated
    // light accumulation when scene lights are present.
    void TexturedAffine(Vec3& mul, Vec3& add) const {
        Vec3 diffuseSum{};
        Vec3 specularSum{};
        float ambientTerm = 0.0f;
        float rimTerm = 0.0f;
        float specularGain = 0.0f;
        Vec3 fill{};
        if (fallback) {
            const float ambient = 0.36f + 0.05f * std::max(0.0f, normal.z);
            const Vec3 lightDirection = MeshNormalize({-0.35f, -0.55f, 0.78f});
            const float diffuse = std::max(0.0f, MeshDot(normal, lightDirection));
            const float diffuseAmount = 0.66f * diffuse * (1.0f - 0.24f * metallic);
            const Vec3 halfVector = MeshNormalize(MeshAdd(lightDirection, viewDirection));
            const float ndh = std::max(0.0f, MeshDot(normal, halfVector));
            const float shininess = 4.0f + smoothness * smoothness * 150.0f;
            const float specular = std::pow(ndh, shininess) * (0.10f + 0.62f * smoothness) *
                                   (0.40f + 0.60f * metallic);
            const float rim =
                std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                (0.045f + 0.075f * smoothness);
            ambientTerm = ambient + diffuseAmount + rim;
            rimTerm = 0.0f;
            fill = {};
            specularSum = {specular, specular, specular};
            // MeshShadeFallback applies the full studio highlight directly;
            // the lit path scales its accumulated specular through this gain.
            specularGain = 1.0f;
        } else {
            ambientTerm = ambient;
            rimTerm = rim;
            fill = indirectFill;
            specularGain = specularScale;
            for (const MeshFaceShadeLight& light : lights) {
                diffuseSum = MeshAdd(diffuseSum, light.contribution.diffuse);
                specularSum = MeshAdd(specularSum, light.contribution.specular);
            }
        }
        const float indirect = 1.0f - metallic;
        const auto channel = [&](float fillLight, float diffuse, float specular) {
            return ambientTerm + rimTerm + fillLight + diffuse * diffuseScale +
                   specular * specularGain * metallic;
        };
        mul = {channel(fill.x, diffuseSum.x, specularSum.x),
               channel(fill.y, diffuseSum.y, specularSum.y),
               channel(fill.z, diffuseSum.z, specularSum.z)};
        add = {specularSum.x * specularGain * indirect,
               specularSum.y * specularGain * indirect,
               specularSum.z * specularGain * indirect};
    }

    // Textured surfaces sample their albedo per pixel; the lighting response
    // stays the flat face response computed at the polygon centroid.
    Color EvaluateBase(const Vec3& albedo, const float* visibility) const {
        if (fallback) {
            return MeshShadeFallback(normal, viewDirection, albedo, metallic, smoothness);
        }
        MeshLightAccum accum;
        for (size_t i = 0; i < lights.size(); ++i) {
            const float factor = visibility != nullptr ? visibility[i] : 1.0f;
            if (factor <= 0.0f) {
                continue;
            }
            accum.diffuse =
                MeshAdd(accum.diffuse, MeshScale(lights[i].contribution.diffuse, factor));
            accum.specular =
                MeshAdd(accum.specular, MeshScale(lights[i].contribution.specular, factor));
        }
        Color out;
        auto channel = [&](float baseChannel, float diffuseLight, float specularLight,
                           float fillLight) {
            return baseChannel *
                       (ambient + rim + fillLight + diffuseLight * diffuseScale) +
                   specularLight * specularScale *
                       (baseChannel * metallic + (1.0f - metallic));
        };
        out.r = MeshChannel(channel(albedo.x, accum.diffuse.x, accum.specular.x, indirectFill.x));
        out.g = MeshChannel(channel(albedo.y, accum.diffuse.y, accum.specular.y, indirectFill.y));
        out.b = MeshChannel(channel(albedo.z, accum.diffuse.z, accum.specular.z, indirectFill.z));
        out.a = 255;
        return out;
    }
};

MeshFaceShade BuildMeshFaceShade(const Vec3& worldPosition, const Vec3& normal,
                                 const Vec3& viewDirection, const Vec3& base,
                                 float metallicValue, float smoothnessValue,
                                 const std::vector<MeshShadeLight>& lights) {
    MeshFaceShade shade;
    shade.base = base;
    shade.normal = normal;
    shade.viewDirection = viewDirection;
    shade.metallic = std::clamp(metallicValue, 0.0f, 1.0f);
    const float smoothness = std::clamp(smoothnessValue, 0.0f, 1.0f);
    shade.smoothness = smoothness;
    if (lights.empty()) {
        shade.fallback = true;
        shade.fallbackColor = MeshShadeFallback(normal, viewDirection, base,
                                                shade.metallic, smoothness);
        return shade;
    }
    const float shininess = 4.0f + smoothness * smoothness * 150.0f;
    shade.ambient = 0.12f + 0.035f * std::max(0.0f, normal.z);
    shade.diffuseScale = 0.66f * (1.0f - 0.24f * shade.metallic);
    shade.specularScale =
        (0.10f + 0.62f * smoothness) * (0.40f + 0.60f * shade.metallic);
    shade.rim = std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                (0.045f + 0.075f * smoothness);
    shade.lights.resize(lights.size());
    for (size_t i = 0; i < lights.size(); ++i) {
        const MeshShadeLight& item = lights[i];
        const SceneLight& light = item.light;
        MeshFaceShadeLight& entry = shade.lights[i];
        MeshAccumulateShadeLight(item, worldPosition, normal, viewDirection, shininess,
                                 entry.contribution);
        const Vec3& diffuse = entry.contribution.diffuse;
        const Vec3& specular = entry.contribution.specular;
        const float directPower = diffuse.x + diffuse.y + diffuse.z + specular.x + specular.y +
                                  specular.z;
        entry.shadowCapable = directPower > 1.0e-8f && light.type != SceneLightType::Area &&
                              light.shadowType != SceneShadowType::NoShadows &&
                              light.shadowStrength > 0.0f;
        if (light.indirectMultiplier > 0.0f) {
            // No baked lightmaps in the viewport: approximate the light's
            // bounced contribution with a soft omnidirectional fill.
            shade.indirectFill = MeshAdd(
                shade.indirectFill,
                MeshScale(light.color, light.intensity * light.indirectMultiplier * 0.025f));
        }
    }
    return shade;
}

// One rasterised surface (always one polygon for the flat path; a polygon of a
// Shade Smooth mesh for the smooth path). Smooth surfaces keep the same
// material / tint / shadow metadata, but their lighting response is evaluated
// per pixel from the interpolated vertex normal instead of being baked at the
// polygon centroid.
struct MeshShadedSurface {
    MeshFaceShade shade;
    bool needsShadows = false;
    int skipCasterIndex = -1;
    Color tintColor{};
    float tintAmount = 0.0f;
    bool textured = false;
    SceneTexturePtr texture;
    Vec3 textureMul{1.0f, 1.0f, 1.0f};
    Vec3 textureAdd{};
    Vec3 emissive{};
    bool smooth = false;
};

// Smooth surfaces cannot pre-accumulate light at a single centroid because
// the normal changes every pixel. Keep the material constants and the lights
// that may cast shadows here; EvaluateMeshSmoothSurfacePixel recomputes the
// direct response from the interpolated normal.
MeshFaceShade BuildMeshSmoothSurfaceShade(const Vec3& base, float metallicValue,
                                          float smoothnessValue,
                                          const std::vector<MeshShadeLight>& lights) {
    MeshFaceShade shade;
    shade.base = base;
    shade.metallic = std::clamp(metallicValue, 0.0f, 1.0f);
    shade.smoothness = std::clamp(smoothnessValue, 0.0f, 1.0f);
    if (lights.empty()) {
        shade.fallback = true;
        return shade;
    }
    shade.lights.resize(lights.size());
    for (size_t i = 0; i < lights.size(); ++i) {
        const SceneLight& light = lights[i].light;
        MeshFaceShadeLight& entry = shade.lights[i];
        // A smooth surface may face the light somewhere inside a polygon even
        // when its centroid is turned away, so eligibility depends only on the
        // light settings rather than on the centroid response.
        entry.shadowCapable = light.intensity > 0.0f && light.type != SceneLightType::Area &&
                              light.shadowType != SceneShadowType::NoShadows &&
                              light.shadowStrength > 0.0f;
        if (light.indirectMultiplier > 0.0f) {
            shade.indirectFill = MeshAdd(
                shade.indirectFill,
                MeshScale(light.color, light.intensity * light.indirectMultiplier * 0.025f));
        }
    }
    return shade;
}

// Per-pixel Blinn-Phong response for a Shade Smooth surface. The constants and
// accumulation mirror MeshFaceShade::EvaluateBase exactly, just evaluated with
// the pixel's interpolated normal, world position and view direction.
Color EvaluateMeshSmoothSurfacePixel(const MeshShadedSurface& surface, const Vec3& worldPosition,
                                     const Vec3& normal, const Vec3& viewDirection,
                                     const Vec3& albedo, const float* visibility,
                                     const std::vector<MeshShadeLight>& lights) {
    const MeshFaceShade& shade = surface.shade;
    const float metallic = shade.metallic;
    const float smoothness = shade.smoothness;
    Color out{};
    if (shade.fallback) {
        out = MeshShadeFallback(normal, viewDirection, albedo, metallic, smoothness);
    } else {
        const float shininess = 4.0f + smoothness * smoothness * 150.0f;
        MeshLightAccum accum;
        for (size_t i = 0; i < lights.size(); ++i) {
            const float factor = visibility != nullptr ? visibility[i] : 1.0f;
            if (factor <= 0.0f) {
                continue;
            }
            MeshLightAccum contribution;
            MeshAccumulateShadeLight(lights[i], worldPosition, normal, viewDirection, shininess,
                                     contribution);
            accum.diffuse = MeshAdd(accum.diffuse, MeshScale(contribution.diffuse, factor));
            accum.specular = MeshAdd(accum.specular, MeshScale(contribution.specular, factor));
        }
        const float ambient = 0.12f + 0.035f * std::max(0.0f, normal.z);
        const float diffuseScale = 0.66f * (1.0f - 0.24f * metallic);
        const float specularScale = (0.10f + 0.62f * smoothness) * (0.40f + 0.60f * metallic);
        const float rim = std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                          (0.045f + 0.075f * smoothness);
        const auto channel = [&](float baseChannel, float diffuseLight, float specularLight,
                                 float fillLight) {
            return baseChannel * (ambient + rim + fillLight + diffuseLight * diffuseScale) +
                   specularLight * specularScale * (baseChannel * metallic + (1.0f - metallic));
        };
        out.r = MeshChannel(channel(albedo.x, accum.diffuse.x, accum.specular.x,
                                    shade.indirectFill.x));
        out.g = MeshChannel(channel(albedo.y, accum.diffuse.y, accum.specular.y,
                                    shade.indirectFill.y));
        out.b = MeshChannel(channel(albedo.z, accum.diffuse.z, accum.specular.z,
                                    shade.indirectFill.z));
        out.a = 255;
    }
    // Self-illumination and the translucent selection / hover tint behave the
    // same as on the flat and textured paths.
    out.r = MeshChannel(static_cast<float>(out.r) / 255.0f + surface.emissive.x);
    out.g = MeshChannel(static_cast<float>(out.g) / 255.0f + surface.emissive.y);
    out.b = MeshChannel(static_cast<float>(out.b) / 255.0f + surface.emissive.z);
    out.a = 255;
    if (surface.tintAmount > 0.0f) {
        out = Mix(out, surface.tintColor, surface.tintAmount);
    }
    return out;
}


bool PointInTriangle2D(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
    const auto edge = [&](const Vec2& u, const Vec2& v) {
        return (p.x - u.x) * (v.y - u.y) - (p.y - u.y) * (v.x - u.x);
    };
    const float e0 = edge(a, b);
    const float e1 = edge(b, c);
    const float e2 = edge(c, a);
    const bool hasNegative = e0 < -1.0e-4f || e1 < -1.0e-4f || e2 < -1.0e-4f;
    const bool hasPositive = e0 > 1.0e-4f || e1 > 1.0e-4f || e2 > 1.0e-4f;
    return !(hasNegative && hasPositive);
}

float DistanceToSegment(const Vec2& p, const Vec2& a, const Vec2& b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lengthSq = dx * dx + dy * dy;
    float t = 0.0f;
    if (lengthSq > 1.0e-8f) {
        t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSq, 0.0f, 1.0f);
    }
    const float cx = a.x + dx * t;
    const float cy = a.y + dy * t;
    return std::sqrt((p.x - cx) * (p.x - cx) + (p.y - cy) * (p.y - cy));
}

// ---------------------------------------------------------------------------
// Depth-correct Edit Mode overlay helpers
//
// The viewport is drawn with 2D primitives, so Edit Mode keeps its own small
// software depth buffer. Every rendered mesh surface is rasterised into it
// once; vertices, polygon edges and face highlights are then depth-tested
// against those surfaces instead of being drawn as an X-ray overlay.
// ---------------------------------------------------------------------------

float MeshEditScreenEdge(const Vec2& a, const Vec2& b, const Vec2& p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

float MeshEditDepthBias(float depth) {
    return std::max(0.0012f, std::fabs(depth) * 0.0018f);
}

// Two surfaces whose camera depths differ by less than this are treated as
// touching the same point. A strict float comparison lets round-off decide
// which one wins along a shared edge, which makes hidden interior faces bleed
// through as dark single-pixel speckles and makes coplanar wires flicker.
float MeshEditDepthTieTolerance(float depth) {
    return std::max(1.0e-4f, std::fabs(depth) * 5.0e-4f);
}

struct MeshEditDepthMap {
    Rect body{};
    float cell = 1.0f;
    int width = 0;
    int height = 0;
    // Every cell written during the current frame carries stamp == epoch.
    // Cells from older epochs are untouched and read as empty. This keeps
    // Reset() O(1) instead of clearing the whole viewport bitmap each time an
    // edit-mode overlay or a hover pick rebuilds the map.
    uint32_t epoch = 0;
    // Camera-space distance of the nearest rendered surface per sample.
    // Meaningful only for cells whose stamp matches the current epoch.
    std::vector<float> depth;
    // Which polygon produced that nearest surface: object id in the high 32
    // bits, polygon index in the low 32 bits. A vertex or edge ignores the
    // faces it belongs to (they touch it by definition); every other face is
    // a real occluder, which keeps silhouettes crisp without letting hidden
    // geometry show through.
    std::vector<uint64_t> owner;
    std::vector<uint32_t> stamp;
    // Whether the owning polygon faces the camera. On equal depths a
    // camera-facing exterior surface wins over the reverse side of a folded
    // or inward-extruded face, matching the shaded surface that is visible.
    std::vector<uint8_t> frontFacing;

    void Reset(const Rect& newBody, float newCell) {
        body = newBody;
        cell = std::max(0.5f, newCell);
        const int newWidth = std::max(0, static_cast<int>(std::ceil(body.w / cell)));
        const int newHeight = std::max(0, static_cast<int>(std::ceil(body.h / cell)));
        if (body.w <= 0.0f || body.h <= 0.0f || newWidth <= 0 || newHeight <= 0 ||
            newWidth > 8192 || newHeight > 8192) {
            width = 0;
            height = 0;
            return;
        }
        width = newWidth;
        height = newHeight;
        const size_t cells = static_cast<size_t>(width) * static_cast<size_t>(height);
        if (depth.size() < cells) {
            depth.resize(cells);
        }
        if (owner.size() < cells) {
            owner.resize(cells);
        }
        if (stamp.size() < cells) {
            stamp.resize(cells, 0);
        }
        if (frontFacing.size() < cells) {
            frontFacing.resize(cells, 0);
        }
        ++epoch;
        if (epoch == 0) {
            std::fill(stamp.begin(), stamp.end(), 0);
            epoch = 1;
        }
    }

    bool HasCell(size_t index) const { return stamp[index] == epoch; }

    bool Occluded(float x, float y, float elementDepth, float radius,
                  uint64_t ignoredObjectKey = 0,
                  const std::vector<int>* ignoredPolygons = nullptr,
                  const std::vector<int>* coincidentIgnoredPolygons = nullptr) const {
        if (width <= 0 || height <= 0 || depth.empty()) {
            return false;
        }
        const float fx = (x - body.x) / cell;
        const float fy = (y - body.y) / cell;
        const int reach = std::max(0, static_cast<int>(std::ceil(radius / cell)));
        const int cx = static_cast<int>(std::floor(fx));
        const int cy = static_cast<int>(std::floor(fy));
        const float bias = MeshEditDepthBias(elementDepth);
        const float nearLimit = elementDepth - bias;
        const float equalLimit = elementDepth + bias;
        for (int iy = cy - reach; iy <= cy + reach; ++iy) {
            if (iy < 0 || iy >= height) {
                continue;
            }
            for (int ix = cx - reach; ix <= cx + reach; ++ix) {
                if (ix < 0 || ix >= width) {
                    continue;
                }
                const size_t index = static_cast<size_t>(iy) * static_cast<size_t>(width) +
                                     static_cast<size_t>(ix);
                if (!HasCell(index)) {
                    continue;
                }
                const float surfaceDepth = depth[index];
                const bool strictlyNearer = surfaceDepth < nearLimit;
                // Surfaces clearly behind the element cannot hide it. Anything
                // in front, or sharing its depth inside the tolerance band, is
                // an occluder unless it is one of the element's own faces.
                if (!strictlyNearer && surfaceDepth > equalLimit) {
                    continue;
                }
                if ((owner[index] >> 32) == (ignoredObjectKey >> 32)) {
                    const int polygon = static_cast<int>(owner[index] & 0xFFFFFFFFull);
                    if (ignoredPolygons != nullptr &&
                        std::find(ignoredPolygons->begin(), ignoredPolygons->end(), polygon) !=
                            ignoredPolygons->end()) {
                        continue;
                    }
                    // A polygon merely touching one endpoint may leave a
                    // single-pixel sliver along a silhouette. Such a sliver is
                    // not a real occluder for the wire that runs past it, but
                    // a face that is genuinely nearer still hides the wire.
                    if (!strictlyNearer && coincidentIgnoredPolygons != nullptr &&
                        std::find(coincidentIgnoredPolygons->begin(),
                                  coincidentIgnoredPolygons->end(), polygon) !=
                            coincidentIgnoredPolygons->end()) {
                        continue;
                    }
                }
                return true;
            }
        }
        return false;
    }
};

void MeshEditRasterizeDepth(MeshEditDepthMap& map, const Vec2& a, const Vec2& b,
                            const Vec2& c, float za, float zb, float zc, bool perspective,
                            uint64_t ownerKey, bool frontFacing) {
    if (map.width <= 0 || map.height <= 0) {
        return;
    }
    const auto local = [&](const Vec2& p) {
        return Vec2{(p.x - map.body.x) / map.cell, (p.y - map.body.y) / map.cell};
    };
    const Vec2 la = local(a);
    const Vec2 lb = local(b);
    const Vec2 lc = local(c);
    const float area = MeshEditScreenEdge(la, lb, lc);
    if (!std::isfinite(area) || std::fabs(area) < 1.0e-6f) {
        return;
    }
    // Clipping against the near plane can leave a vertex far outside the
    // viewport. Clamp in floating point before converting to int: converting
    // an out-of-range float to int is undefined behaviour.
    const float minLx = std::min({la.x, lb.x, lc.x});
    const float maxLx = std::max({la.x, lb.x, lc.x});
    const float minLy = std::min({la.y, lb.y, lc.y});
    const float maxLy = std::max({la.y, lb.y, lc.y});
    if (!std::isfinite(minLx) || !std::isfinite(maxLx) || !std::isfinite(minLy) ||
        !std::isfinite(maxLy)) {
        return;
    }
    const float firstX = std::max(0.0f, std::floor(minLx - 0.5f));
    const float lastX =
        std::min(static_cast<float>(map.width - 1), std::ceil(maxLx - 0.5f));
    const float firstY = std::max(0.0f, std::floor(minLy - 0.5f));
    const float lastY =
        std::min(static_cast<float>(map.height - 1), std::ceil(maxLy - 0.5f));
    if (!(firstX <= lastX) || !(firstY <= lastY)) {
        return;
    }
    const int minX = static_cast<int>(firstX);
    const int maxX = static_cast<int>(lastX);
    const int minY = static_cast<int>(firstY);
    const int maxY = static_cast<int>(lastY);
    if (minX > maxX || minY > maxY) {
        return;
    }
    const float inverseArea = 1.0f / area;
    for (int iy = minY; iy <= maxY; ++iy) {
        const float py = static_cast<float>(iy) + 0.5f;
        for (int ix = minX; ix <= maxX; ++ix) {
            const float px = static_cast<float>(ix) + 0.5f;
            const Vec2 p{px, py};
            float w0 = MeshEditScreenEdge(lb, lc, p) * inverseArea;
            float w1 = MeshEditScreenEdge(lc, la, p) * inverseArea;
            float w2 = MeshEditScreenEdge(la, lb, p) * inverseArea;
            // A tiny tolerance closes seams between triangles that share an
            // edge, so no background pixel leaks through a closed surface.
            if (w0 < -1.0e-4f || w1 < -1.0e-4f || w2 < -1.0e-4f) {
                continue;
            }
            w0 = std::max(w0, 0.0f);
            w1 = std::max(w1, 0.0f);
            w2 = std::max(w2, 0.0f);
            float z = 0.0f;
            if (perspective) {
                const float inverseZ = w0 / za + w1 / zb + w2 / zc;
                if (inverseZ <= 0.0f) {
                    continue;
                }
                z = 1.0f / inverseZ;
            } else {
                z = w0 * za + w1 * zb + w2 * zc;
            }
            const size_t index =
                static_cast<size_t>(iy) * static_cast<size_t>(map.width) +
                static_cast<size_t>(ix);
            if (map.stamp[index] != map.epoch) {
                map.stamp[index] = map.epoch;
                map.depth[index] = z;
                map.owner[index] = ownerKey;
                map.frontFacing[index] = frontFacing ? 1u : 0u;
                continue;
            }
            const float current = map.depth[index];
            const float tie = MeshEditDepthTieTolerance(current);
            const bool strictlyNearer = z < current - tie;
            const bool facingWinsTie = frontFacing && map.frontFacing[index] == 0 &&
                                       z <= current + tie;
            if (strictlyNearer || facingWinsTie) {
                map.depth[index] = z;
                map.owner[index] = ownerKey;
                map.frontFacing[index] = frontFacing ? 1u : 0u;
            }
        }
    }
}

// Software z-buffer for the shaded mesh surface. Faces are drawn into a
// colour buffer with a per-pixel depth test, then emitted as flat opaque runs.
// Painter's sorting of whole triangles cannot resolve faces whose depth ranges
// interleave (for example the inside walls and bottom of an open mesh seen
// through a removed face), so occlusion is decided per pixel here instead.
struct MeshEditSolidTriangle {
    Vec2 la{};
    Vec2 lb{};
    Vec2 lc{};
    Vec3 wa{};
    Vec3 wb{};
    Vec3 wc{};
    float inverseArea = 0.0f;
    float stepX0 = 0.0f;
    float stepX1 = 0.0f;
    float stepX2 = 0.0f;
    float za = 0.0f;
    float zb = 0.0f;
    float zc = 0.0f;
    float inverseZa = 0.0f;
    float inverseZb = 0.0f;
    float inverseZc = 0.0f;
    int minX = 0;
    int maxX = -1;
    int minY = 0;
    int maxY = -1;
    uint32_t surfaceId = 0;
    Color color{};
    Vec2 uva{};
    Vec2 uvb{};
    Vec2 uvc{};
    const SceneTexture* texture = nullptr;
    Vec3 albedoTint{1.0f, 1.0f, 1.0f};
    // Affine lighting of a textured pixel (already includes the selection
    // tint): final = MeshChannel(albedoByte / 255 * lightMul + lightAdd).
    // Folding it into the parallel raster pass avoids a second full-viewport
    // pass over every pixel after rasterisation.
    Vec3 lightMul{1.0f, 1.0f, 1.0f};
    Vec3 lightAdd{};
    bool uvRepeat = true;
    bool perspective = false;
    bool frontFacing = false;
    // Shade Smooth triangles interpolate the averaged outward vertex normals
    // and evaluate lighting per pixel. Flat triangles leave `smooth` false and
    // keep the pre-shaded polygon colour in `color`.
    bool smooth = false;
    Vec3 normalA{0.0f, 0.0f, 1.0f};
    Vec3 normalB{0.0f, 0.0f, 1.0f};
    Vec3 normalC{0.0f, 0.0f, 1.0f};
};

// Projects one clipped triangle into the solid renderer's logical grid and
// precomputes the row-invariant terms. Returns false for degenerate triangles
// or triangles completely outside the viewport.
bool MeshEditPrepareSolidTriangle(MeshEditSolidTriangle& out, int width, int height, float cell,
                                  const Rect& body, const Vec2& a, const Vec2& b, const Vec2& c,
                                  float za, float zb, float zc, bool perspective, Color color,
                                  const Vec3& wa, const Vec3& wb, const Vec3& wc,
                                  uint32_t surfaceId, bool frontFacing, const Vec2& uva,
                                  const Vec2& uvb, const Vec2& uvc,
                                  const SceneTexture* texture, const Vec3& albedoTint,
                                  bool uvRepeat, const Vec3& lightMul,
                                  const Vec3& lightAdd, const Vec3& normalA,
                                  const Vec3& normalB, const Vec3& normalC, bool smooth) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    const auto local = [&](const Vec2& p) {
        return Vec2{(p.x - body.x) / cell, (p.y - body.y) / cell};
    };
    const Vec2 la = local(a);
    const Vec2 lb = local(b);
    const Vec2 lc = local(c);
    const float area = MeshEditScreenEdge(la, lb, lc);
    if (!std::isfinite(area) || std::fabs(area) < 1.0e-6f) {
        return false;
    }
    // A clipped triangle may project far past the viewport. Clamp its
    // bounding box in floating point so the int conversions below stay
    // defined even for vertices almost on the near plane.
    const float minLx = std::min({la.x, lb.x, lc.x});
    const float maxLx = std::max({la.x, lb.x, lc.x});
    const float minLy = std::min({la.y, lb.y, lc.y});
    const float maxLy = std::max({la.y, lb.y, lc.y});
    if (!std::isfinite(minLx) || !std::isfinite(maxLx) || !std::isfinite(minLy) ||
        !std::isfinite(maxLy)) {
        return false;
    }
    const float firstX = std::max(0.0f, std::floor(minLx - 0.5f));
    const float lastX = std::min(static_cast<float>(width - 1), std::ceil(maxLx - 0.5f));
    const float firstY = std::max(0.0f, std::floor(minLy - 0.5f));
    const float lastY = std::min(static_cast<float>(height - 1), std::ceil(maxLy - 0.5f));
    if (!(firstX <= lastX) || !(firstY <= lastY)) {
        return false;
    }
    const int minX = static_cast<int>(firstX);
    const int maxX = static_cast<int>(lastX);
    const int minY = static_cast<int>(firstY);
    const int maxY = static_cast<int>(lastY);
    out.la = la;
    out.lb = lb;
    out.lc = lc;
    out.wa = wa;
    out.wb = wb;
    out.wc = wc;
    out.inverseArea = 1.0f / area;
    out.stepX0 = -(lc.y - lb.y) * out.inverseArea;
    out.stepX1 = -(la.y - lc.y) * out.inverseArea;
    out.stepX2 = -(lb.y - la.y) * out.inverseArea;
    out.za = za;
    out.zb = zb;
    out.zc = zc;
    out.inverseZa = 1.0f / za;
    out.inverseZb = 1.0f / zb;
    out.inverseZc = 1.0f / zc;
    out.minX = minX;
    out.maxX = maxX;
    out.minY = minY;
    out.maxY = maxY;
    out.surfaceId = surfaceId;
    out.color = color;
    out.uva = uva;
    out.uvb = uvb;
    out.uvc = uvc;
    out.texture = texture;
    out.albedoTint = albedoTint;
    out.lightMul = lightMul;
    out.lightAdd = lightAdd;
    out.uvRepeat = uvRepeat;
    out.perspective = perspective;
    out.frontFacing = frontFacing;
    out.smooth = smooth;
    out.normalA = normalA;
    out.normalB = normalB;
    out.normalC = normalC;
    return true;
}

// State the rasteriser needs for Shade Smooth pixels: the surface table built
// for this frame and the scene lights (empty when the neutral studio fallback
// is active). Only read when a triangle has `smooth` set.
struct MeshSmoothRasterContext {
    const std::vector<MeshShadedSurface>* surfaces = nullptr;
    const std::vector<MeshShadeLight>* lights = nullptr;
    Vec3 eye{};
    Vec3 orthoViewDirection{0.0f, 0.0f, -1.0f}; // from surface towards orthographic viewer
    bool perspective = false;
};

// Rasterises one prepared triangle into a single scanline. Rows never share
// pixels, so different rows (and chunks of rows) can run concurrently and
// still produce exactly the same buffer as the original top-to-bottom,
// triangle-ordered loop: every pixel sees the same triangles in the same order
// with the same incremental barycentric arithmetic.
template <bool TrackShadows>
void MeshEditRasterizeSolidRow(const MeshEditSolidTriangle& tri, int iy, int width,
                               float* depths, Color* colors, uint32_t* surfaceIds,
                               uint8_t* frontFaces, Vec3* worldPositions, Color* albedos,
                               Vec3* normals, const MeshSmoothRasterContext* smoothContext) {
    const float py = static_cast<float>(iy) + 0.5f;
    const Vec2 rowStart{static_cast<float>(tri.minX) + 0.5f, py};
    float w0 = MeshEditScreenEdge(tri.lb, tri.lc, rowStart) * tri.inverseArea;
    float w1 = MeshEditScreenEdge(tri.lc, tri.la, rowStart) * tri.inverseArea;
    float w2 = MeshEditScreenEdge(tri.la, tri.lb, rowStart) * tri.inverseArea;
    size_t index = static_cast<size_t>(iy) * static_cast<size_t>(width) +
                   static_cast<size_t>(tri.minX);
    for (int ix = tri.minX; ix <= tri.maxX;
         ++ix, ++index, w0 += tri.stepX0, w1 += tri.stepX1, w2 += tri.stepX2) {
        // Shared edges belong to both triangles; the depth test resolves
        // the overlap so neighbouring faces never leave a background seam.
        if (w0 < -1.0e-4f || w1 < -1.0e-4f || w2 < -1.0e-4f) {
            continue;
        }
        const float c0 = std::max(w0, 0.0f);
        const float c1 = std::max(w1, 0.0f);
        const float c2 = std::max(w2, 0.0f);
        float z = 0.0f;
        float a0 = 0.0f;
        float a1 = 0.0f;
        float a2 = 0.0f;
        if (tri.perspective) {
            a0 = c0 * tri.inverseZa;
            a1 = c1 * tri.inverseZb;
            a2 = c2 * tri.inverseZc;
            const float inverseZ = a0 + a1 + a2;
            if (inverseZ <= 0.0f) {
                continue;
            }
            z = 1.0f / inverseZ;
        } else {
            z = c0 * tri.za + c1 * tri.zb + c2 * tri.zc;
        }
        const float current = depths[index];
        bool replace = !std::isfinite(current);
        if (!replace) {
            // Resolve touching surfaces like a depth buffer with a small
            // slope-independent guard band: a camera-facing exterior face
            // wins an equal-depth tie, otherwise the first face stays.
            // Without this, a hidden inner wall that crosses an outer
            // face at a shallow angle wins stray pixels through float
            // round-off and shows up as dark dots along the intersection.
            const float tie = MeshEditDepthTieTolerance(current);
            replace = z < current - tie ||
                      (tri.frontFacing && frontFaces[index] == 0 && z <= current + tie);
        }
        if (replace) {
            depths[index] = z;
            Color written = tri.color;
            Vec3 pixelWorld{};
            if (tri.smooth || TrackShadows) {
                if (tri.perspective) {
                    // Perspective-correct world position for shading and rays.
                    pixelWorld = {(tri.wa.x * a0 + tri.wb.x * a1 + tri.wc.x * a2) * z,
                                  (tri.wa.y * a0 + tri.wb.y * a1 + tri.wc.y * a2) * z,
                                  (tri.wa.z * a0 + tri.wb.z * a1 + tri.wc.z * a2) * z};
                } else {
                    pixelWorld =
                        MeshAdd(MeshAdd(MeshScale(tri.wa, c0), MeshScale(tri.wb, c1)),
                                MeshScale(tri.wc, c2));
                }
                if constexpr (TrackShadows) {
                    worldPositions[index] = pixelWorld;
                }
            }
            if (tri.smooth && smoothContext != nullptr && smoothContext->surfaces != nullptr &&
                smoothContext->lights != nullptr && tri.surfaceId < smoothContext->surfaces->size()) {
                // Shade Smooth: the vertex normals are averaged across the
                // neighbouring faces and interpolated perspective-correctly,
                // then flipped for the two-sided inside view. Lighting and
                // texture sampling are evaluated for this pixel, so a sphere
                // gets a continuous highlight instead of one flat colour per
                // triangle.
                const MeshShadedSurface& surface =
                    (*smoothContext->surfaces)[static_cast<size_t>(tri.surfaceId)];
                Vec3 normal{};
                if (tri.perspective) {
                    normal = MeshAdd(MeshAdd(MeshScale(tri.normalA, a0), MeshScale(tri.normalB, a1)),
                                     MeshScale(tri.normalC, a2));
                } else {
                    normal = MeshAdd(MeshAdd(MeshScale(tri.normalA, c0), MeshScale(tri.normalB, c1)),
                                     MeshScale(tri.normalC, c2));
                }
                normal = MeshNormalize(normal);
                if (!tri.frontFacing) {
                    normal = MeshScale(normal, -1.0f);
                }
                if (MeshDot(normal, normal) < 0.5f) {
                    normal = MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                    if (!tri.frontFacing) {
                        normal = MeshScale(normal, -1.0f);
                    }
                }
                if (normals != nullptr) {
                    normals[index] = normal;
                }
                Vec3 albedo = surface.shade.base;
                if (tri.texture != nullptr) {
                    float u = 0.0f;
                    float v = 0.0f;
                    if (tri.perspective) {
                        u = (tri.uva.x * a0 + tri.uvb.x * a1 + tri.uvc.x * a2) * z;
                        v = (tri.uva.y * a0 + tri.uvb.y * a1 + tri.uvc.y * a2) * z;
                    } else {
                        u = tri.uva.x * c0 + tri.uvb.x * c1 + tri.uvc.x * c2;
                        v = tri.uva.y * c0 + tri.uvb.y * c1 + tri.uvc.y * c2;
                    }
                    const Vec3 sample = SampleSceneTexture(*tri.texture, u, v, tri.uvRepeat);
                    Color raw{};
                    raw.r = MeshChannel(sample.x * tri.albedoTint.x);
                    raw.g = MeshChannel(sample.y * tri.albedoTint.y);
                    raw.b = MeshChannel(sample.z * tri.albedoTint.z);
                    raw.a = 255;
                    if (albedos != nullptr) {
                        albedos[index] = raw;
                    }
                    albedo = {static_cast<float>(raw.r) / 255.0f,
                              static_cast<float>(raw.g) / 255.0f,
                              static_cast<float>(raw.b) / 255.0f};
                }
                const Vec3 viewDirection =
                    smoothContext->perspective
                        ? MeshNormalize(MeshSub(smoothContext->eye, pixelWorld))
                        : smoothContext->orthoViewDirection;
                written = EvaluateMeshSmoothSurfacePixel(surface, pixelWorld, normal, viewDirection,
                                                         albedo, nullptr, *smoothContext->lights);
            } else if (tri.texture != nullptr) {
                float u = 0.0f;
                float v = 0.0f;
                if (tri.perspective) {
                    u = (tri.uva.x * a0 + tri.uvb.x * a1 + tri.uvc.x * a2) * z;
                    v = (tri.uva.y * a0 + tri.uvb.y * a1 + tri.uvc.y * a2) * z;
                } else {
                    u = tri.uva.x * c0 + tri.uvb.x * c1 + tri.uvc.x * c2;
                    v = tri.uva.y * c0 + tri.uvb.y * c1 + tri.uvc.y * c2;
                }
                const Vec3 sample = SampleSceneTexture(*tri.texture, u, v, tri.uvRepeat);
                written.r = MeshChannel(sample.x * tri.albedoTint.x);
                written.g = MeshChannel(sample.y * tri.albedoTint.y);
                written.b = MeshChannel(sample.z * tri.albedoTint.z);
                written.a = 255;
                if (albedos != nullptr) {
                    albedos[index] = written;
                }
                // Apply this face's precomputed affine lighting while the
                // sampled bytes are still in registers. `written` above is
                // the raw tinted albedo kept for shadowed-pixel recomputation.
                const Color albedoBytes = written;
                written.r = MeshChannel(static_cast<float>(albedoBytes.r) / 255.0f *
                                            tri.lightMul.x + tri.lightAdd.x);
                written.g = MeshChannel(static_cast<float>(albedoBytes.g) / 255.0f *
                                            tri.lightMul.y + tri.lightAdd.y);
                written.b = MeshChannel(static_cast<float>(albedoBytes.b) / 255.0f *
                                            tri.lightMul.z + tri.lightAdd.z);
            }
            colors[index] = written;
            frontFaces[index] = tri.frontFacing ? 1u : 0u;
            surfaceIds[index] = tri.surfaceId;
        }
    }
}
