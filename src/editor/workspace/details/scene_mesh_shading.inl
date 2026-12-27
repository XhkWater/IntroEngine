// Mesh shading, smooth lighting, and CPU soft-shadow visibility calculations.
struct MeshShadeLight {
    SceneLight light;
    Vec3 position{};
    Vec3 forward{0.0f, 0.0f, -1.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
};

Vec3 MeshUnitOr(const Vec3& value, const Vec3& fallback) {
    const Vec3 unit = MeshNormalize(value);
    return MeshDot(unit, unit) > 0.5f ? unit : fallback;
}

std::vector<MeshShadeLight> CollectMeshShadeLights(const SceneDocument& doc) {
    std::vector<MeshShadeLight> lights;
    for (const SceneObject& object : doc.Objects()) {
        if (!object.light.has_value()) {
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        MeshShadeLight item;
        item.light = *object.light;
        item.position = {world.m[0][3], world.m[1][3], world.m[2][3]};
        item.right = MeshUnitOr({world.m[0][0], world.m[1][0], world.m[2][0]},
                                {1.0f, 0.0f, 0.0f});
        item.up = MeshUnitOr({world.m[0][1], world.m[1][1], world.m[2][1]},
                             {0.0f, 1.0f, 0.0f});
        // Like Unity lights, emission runs along the Transform's local -Z.
        item.forward = MeshUnitOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]},
                                  {0.0f, 0.0f, -1.0f});
        lights.push_back(item);
    }
    return lights;
}

bool MeshIsClosedManifold(const SceneMesh& mesh) {
    std::map<std::pair<uint32_t, uint32_t>, int> edgeUse;
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (polygon.size() < 3) {
            return false;
        }
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            const uint32_t a = polygon[corner];
            const uint32_t b = polygon[(corner + 1) % polygon.size()];
            if (a == b || a >= mesh.vertices.size() || b >= mesh.vertices.size()) {
                return false;
            }
            ++edgeUse[{std::min(a, b), std::max(a, b)}];
        }
    }
    if (edgeUse.empty()) {
        return false;
    }
    for (const auto& entry : edgeUse) {
        if (entry.second != 2) {
            return false;
        }
    }
    return true;
}

// A closed convex solid never shows its back-facing polygons from outside.
// Detecting that case lets the software rasterizer skip hidden back faces,
// which matters for large cube receivers. Open, concave or non-manifold
// meshes keep the full two-sided rasterisation path.
bool MeshIsConvexClosed(const SceneMesh& mesh) {
    if (mesh.vertices.size() < 4 || mesh.vertices.size() > 256 || mesh.polygons.size() < 4 ||
        !MeshIsClosedManifold(mesh)) {
        return false;
    }
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        Vec3 rawNormal{};
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            const Vec3& a = mesh.vertices[polygon[corner]];
            const Vec3& b = mesh.vertices[polygon[(corner + 1) % polygon.size()]];
            rawNormal.x += (a.y - b.y) * (a.z + b.z);
            rawNormal.y += (a.z - b.z) * (a.x + b.x);
            rawNormal.z += (a.x - b.x) * (a.y + b.y);
        }
        const Vec3 normal = MeshNormalize(rawNormal);
        if (MeshDot(normal, normal) < 0.5f) {
            return false;
        }
        const Vec3& origin = mesh.vertices[polygon.front()];
        bool negative = false;
        for (const Vec3& vertex : mesh.vertices) {
            const float side = MeshDot(normal, MeshSub(vertex, origin));
            if (side > 1.0e-4f) {
                // Allow only outward-wound faces; an inside-out mesh keeps
                // the safe two-sided path instead of being culled incorrectly.
                return false;
            } else if (side < -1.0e-4f) {
                negative = true;
            }
        }
        if (!negative) {
            return false;
        }
    }
    return true;
}

// Unity-style finite range falloff: inverse-square-like near the light with a
// smooth window that reaches zero exactly at Range.
float MeshRangeAttenuation(float distanceSq, float range) {
    if (!(range > 0.0f) || !(distanceSq >= 0.0f)) {
        return 0.0f;
    }
    const float ratio = distanceSq / (range * range);
    if (ratio >= 1.0f) {
        return 0.0f;
    }
    const float window = 1.0f - ratio * ratio;
    return (window * window) / (1.0f + 25.0f * ratio);
}

struct MeshLightAccum {
    Vec3 diffuse{};
    Vec3 specular{};
};

void MeshAccumulateLight(const SceneLight& light, const Vec3& toLight, float attenuation,
                         const Vec3& normal, const Vec3& viewDirection, float shininess,
                         MeshLightAccum& accum) {
    if (attenuation <= 0.0f || !(light.intensity > 0.0f)) {
        return;
    }
    const float nDotL = MeshDot(normal, toLight);
    if (nDotL <= 0.0f) {
        return;
    }
    const Vec3 diffuse = MeshScale(light.color, light.intensity * attenuation * nDotL);
    accum.diffuse = MeshAdd(accum.diffuse, diffuse);
    const Vec3 halfVector = MeshNormalize(MeshAdd(toLight, viewDirection));
    const float nDotH = std::max(0.0f, MeshDot(normal, halfVector));
    if (nDotH > 0.0f) {
        const float specular = light.intensity * attenuation * std::pow(nDotH, shininess);
        accum.specular = MeshAdd(accum.specular, MeshScale(light.color, specular));
    }
}

void MeshAccumulateShadeLight(const MeshShadeLight& item, const Vec3& worldPosition,
                              const Vec3& normal, const Vec3& viewDirection, float shininess,
                              MeshLightAccum& accum) {
    const SceneLight& light = item.light;
    if (!(light.intensity > 0.0f)) {
        return;
    }
    switch (light.type) {
    case SceneLightType::Directional: {
        // The rays travel along local -Z, so the direction towards the light
        // is the reverse of the emission axis.
        const Vec3 toLight = MeshScale(item.forward, -1.0f);
        MeshAccumulateLight(light, toLight, 1.0f, normal, viewDirection, shininess, accum);
        break;
    }
    case SceneLightType::Point:
    case SceneLightType::Spot: {
        const Vec3 offset = MeshSub(item.position, worldPosition);
        const float distanceSq = MeshDot(offset, offset);
        float attenuation = MeshRangeAttenuation(distanceSq, light.range);
        if (attenuation <= 0.0f) {
            break;
        }
        const Vec3 toLight = MeshNormalize(offset);
        if (MeshDot(toLight, toLight) < 0.5f) {
            break;
        }
        if (light.type == SceneLightType::Spot) {
            // Angle between the spot's emission axis and the ray from the
            // light to the surface. Full brightness inside the inner cone,
            // smoothly fading to zero at the outer cone.
            const float cosTheta = std::clamp(
                MeshDot(MeshScale(toLight, -1.0f), item.forward), -1.0f, 1.0f);
            const float outerHalf =
                std::clamp(light.spotAngle, 1.0f, 179.0f) * 0.5f * kPi / 180.0f;
            const float innerHalf =
                std::clamp(light.innerSpotAngle, 0.0f, light.spotAngle) * 0.5f * kPi / 180.0f;
            const float cosOuter = std::cos(outerHalf);
            const float cosInner = std::cos(innerHalf);
            float cone = 0.0f;
            if (cosInner > cosOuter + 1.0e-6f) {
                const float t = std::clamp((cosTheta - cosOuter) / (cosInner - cosOuter),
                                           0.0f, 1.0f);
                cone = t * t * (3.0f - 2.0f * t);
            } else {
                cone = cosTheta >= cosOuter ? 1.0f : 0.0f;
            }
            attenuation *= cone;
        }
        MeshAccumulateLight(light, toLight, attenuation, normal, viewDirection, shininess, accum);
        break;
    }
    case SceneLightType::Area: {
        // Approximate the finite emitter with quadrature points on its
        // rectangle or disc. The surface only receives light from the local
        // -Z side of the area light, just like the drawn emitter outline.
        struct AreaSample {
            Vec3 offset{};
            float weight = 0.0f;
        };
        std::array<AreaSample, 9> samples{};
        int sampleCount = 0;
        float totalWeight = 0.0f;
        const float halfWidth = std::max(0.0f, light.areaWidth) * 0.5f;
        const float halfHeight = std::max(0.0f, light.areaHeight) * 0.5f;
        if (light.areaShape == SceneAreaLightShape::Rectangle) {
            static constexpr float kNodes[3] = {-0.7745966692f, 0.0f, 0.7745966692f};
            static constexpr float kWeights[3] = {0.5555555556f, 0.8888888889f,
                                                   0.5555555556f};
            for (int iy = 0; iy < 3; ++iy) {
                for (int ix = 0; ix < 3; ++ix) {
                    const Vec3 offset = MeshAdd(MeshScale(item.right, halfWidth * kNodes[ix]),
                                                MeshScale(item.up, halfHeight * kNodes[iy]));
                    const float weight = kWeights[ix] * kWeights[iy];
                    samples[sampleCount++] = {offset, weight};
                    totalWeight += weight;
                }
            }
        } else {
            const float radius = std::max(0.0f, light.areaRadius);
            samples[sampleCount++] = {{}, 0.225f};
            constexpr float kRadii[2] = {0.4597008434f, 0.8185567014f};
            constexpr float kWeights[2] = {0.1259391805f, 0.1323941528f};
            for (int ring = 0; ring < 2; ++ring) {
                for (int i = 0; i < 3; ++i) {
                    const float angle = 2.0f * kPi * static_cast<float>(i) / 3.0f;
                    const Vec3 offset =
                        MeshAdd(MeshScale(item.right, radius * kRadii[ring] * std::cos(angle)),
                                MeshScale(item.up, radius * kRadii[ring] * std::sin(angle)));
                    samples[sampleCount++] = {offset, kWeights[ring]};
                }
            }
            for (int i = 0; i < sampleCount; ++i) {
                totalWeight += samples[static_cast<size_t>(i)].weight;
            }
        }
        if (!(totalWeight > 0.0f)) {
            break;
        }
        for (int i = 0; i < sampleCount; ++i) {
            const AreaSample& sample = samples[static_cast<size_t>(i)];
            const Vec3 samplePosition =
                MeshAdd(item.position,
                        MeshAdd(MeshScale(item.right, sample.offset.x),
                                MeshScale(item.up, sample.offset.y)));
            const Vec3 offset = MeshSub(samplePosition, worldPosition);
            const float distanceSq = MeshDot(offset, offset);
            // Area lights have no Range field in the Light Inspector: their
            // falloff comes from the emitting surface, not a hidden cutoff.
            const float attenuation =
                (1.0f / (1.0f + distanceSq)) * sample.weight / totalWeight;
            if (attenuation <= 0.0f) {
                continue;
            }
            const Vec3 toLight = MeshNormalize(offset);
            if (MeshDot(toLight, toLight) < 0.5f) {
                continue;
            }
            // One-sided emitter: the surface must be in front of the area.
            if (MeshDot(item.forward, MeshScale(toLight, -1.0f)) <= 0.0f) {
                continue;
            }
            MeshAccumulateLight(light, toLight, attenuation, normal, viewDirection, shininess,
                                accum);
        }
        break;
    }
    }
}

Color MeshShadeFallback(const Vec3& normal, const Vec3& viewDirection, const Vec3& base,
                        float metallicValue, float smoothnessValue) {
    // Without any scene lights the viewport keeps its neutral studio key light
    // so existing shape-only scenes stay readable.
    const Vec3 lightDirection = MeshNormalize({-0.35f, -0.55f, 0.78f});
    const float diffuse = std::max(0.0f, MeshDot(normal, lightDirection));
    const float metallic = std::clamp(metallicValue, 0.0f, 1.0f);
    const float smoothness = std::clamp(smoothnessValue, 0.0f, 1.0f);
    const float ambient = 0.36f + 0.05f * std::max(0.0f, normal.z);
    const float diffuseAmount = 0.66f * diffuse * (1.0f - 0.24f * metallic);
    const Vec3 halfVector = MeshNormalize(MeshAdd(lightDirection, viewDirection));
    const float ndh = std::max(0.0f, MeshDot(normal, halfVector));
    const float shininess = 4.0f + smoothness * smoothness * 150.0f;
    const float specular = std::pow(ndh, shininess) * (0.10f + 0.62f * smoothness) *
                           (0.40f + 0.60f * metallic);
    const float rim = std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                      (0.045f + 0.075f * smoothness);
    Color out;
    out.r = MeshChannel(base.x * (ambient + diffuseAmount + rim) +
                        specular * (base.x * metallic + (1.0f - metallic)));
    out.g = MeshChannel(base.y * (ambient + diffuseAmount + rim) +
                        specular * (base.y * metallic + (1.0f - metallic)));
    out.b = MeshChannel(base.z * (ambient + diffuseAmount + rim) +
                        specular * (base.z * metallic + (1.0f - metallic)));
    out.a = 255;
    return out;
}

// ---------------------------------------------------------------------------
// Projected shadows (software ray casting)
//
// Every visible surface sample traces one ray (hard shadows) or a small cone
// of rays (soft shadows) towards each light. Any enabled Mesh Renderer whose
// 投射阴影 flag is on contributes world-space triangles as occluders. The
// receiver's 接收阴影 flag, per-light Shadow Type / Strength / Bias /
// Normal Bias / Near Plane are all honoured.
// ---------------------------------------------------------------------------

constexpr int kSoftShadowRayCount = 16;
constexpr float kSoftShadowAngularRadius = 0.06f;
// Soft shadows are traced on a 2x2 pixel coarse grid; the coarse field is
// filtered before being reconstructed at full resolution. A fine visibility
// quantisation keeps the shaded result run-length friendly for the flat-colour
// draw list instead of turning every penumbra pixel into a quad.
constexpr float kShadowVisibilityLevels = 64.0f;

struct MeshShadowDiscSample {
    float x = 0.0f;
    float y = 0.0f;
};

// The emitter pattern is rotated per pixel. A shared pattern turns the
// discrete blocked-ray counts into concentric iso-contours (visible rings in
// wide penumbras); rotating it converts that structured banding into
// low-amplitude noise that the spatial filter below can average away.
// A small table of pre-rotated patterns keeps sin/cos out of the inner pixel
// loop, where the rotation is only needed to decorrelate neighbours.
constexpr int kShadowRotationCount = 128;
using MeshShadowSampleSet = std::array<MeshShadowDiscSample, kSoftShadowRayCount>;

const std::array<MeshShadowSampleSet, kShadowRotationCount>& MeshSoftShadowSampleSets() {
    static const std::array<MeshShadowSampleSet, kShadowRotationCount> sets = [] {
        MeshShadowSampleSet base{};
        for (int i = 0; i < kSoftShadowRayCount; ++i) {
            const float radius = std::sqrt((static_cast<float>(i) + 0.5f) /
                                           static_cast<float>(kSoftShadowRayCount));
            const float angle = static_cast<float>(i) * 2.39996323f;
            base[static_cast<size_t>(i)] = {std::cos(angle) * radius,
                                            std::sin(angle) * radius};
        }
        std::array<MeshShadowSampleSet, kShadowRotationCount> result{};
        for (int rotation = 0; rotation < kShadowRotationCount; ++rotation) {
            const float angle = static_cast<float>(rotation) *
                                (6.28318530718f / static_cast<float>(kShadowRotationCount));
            const float cosRotation = std::cos(angle);
            const float sinRotation = std::sin(angle);
            for (int i = 0; i < kSoftShadowRayCount; ++i) {
                const MeshShadowDiscSample& sample = base[static_cast<size_t>(i)];
                result[static_cast<size_t>(rotation)][static_cast<size_t>(i)] = {
                    sample.x * cosRotation - sample.y * sinRotation,
                    sample.x * sinRotation + sample.y * cosRotation};
            }
        }
        return result;
    }();
    return sets;
}

uint32_t MeshShadowSampleRotation(int x, int y, size_t lightIndex) {
    uint32_t hash = static_cast<uint32_t>(x) * 0x9E3779B1u ^
                    static_cast<uint32_t>(y) * 0x85EBCA77u ^
                    (static_cast<uint32_t>(lightIndex) + 1u) * 0xC2B2AE3Du;
    hash ^= hash >> 15;
    hash *= 0x2C1B3C6Du;
    hash ^= hash >> 12;
    hash *= 0x297A2D39u;
    hash ^= hash >> 15;
    return hash >> 25;
}

struct MeshShadowTriangle {
    Vec3 a{};
    Vec3 b{};
    Vec3 c{};
    // Cached edge vectors (b - a, c - a) for the ray/triangle test.
    Vec3 edge1{};
    Vec3 edge2{};
    Vec3 boundsMin{};
    Vec3 boundsMax{};
    int polygonIndex = -1;
};

struct MeshShadowPolygon {
    int firstVertex = 0;
    int vertexCount = 0;
    int firstTriangle = 0;
    int triangleCount = 0;
};

struct MeshShadowBvhNode {
    Vec3 boundsMin{};
    Vec3 boundsMax{};
    int left = -1;
    int right = -1;
    int first = 0;
    int count = 0;
};

// One shadow-casting mesh object with its world-space AABB. Rays reject whole
// objects with a cheap slab test before touching any triangle; this keeps the
// per-pixel shadow pass fast now that large receivers can cover most of the
// viewport.
struct MeshShadowObject {
    Vec3 boundsMin{std::numeric_limits<float>::infinity(),
                   std::numeric_limits<float>::infinity(),
                   std::numeric_limits<float>::infinity()};
    Vec3 boundsMax{-std::numeric_limits<float>::infinity(),
                   -std::numeric_limits<float>::infinity(),
                   -std::numeric_limits<float>::infinity()};
    std::vector<MeshShadowTriangle> triangles;
    // A closed cuboid whose world-space corners are its axis-aligned bounds
    // can be tested with the slab intersection alone; hitting the box is
    // hitting the mesh, so the triangle loop is skipped for every shadow ray.
    bool solidBounds = false;
    // BVH over the caster's triangles. Large extruded meshes can contain a
    // hundred or more triangles, and a shadow ray only needs the first hit.
    std::vector<MeshShadowBvhNode> bvhNodes;
    // Triangle indices in BVH leaf order. Keeping the triangle array itself
    // in source-polygon order lets a blocker reuse its whole convex polygon
    // (a quad is split into two triangles for the ray test).
    std::vector<int> bvhOrder;
    std::vector<MeshShadowPolygon> polygons;
    std::vector<Vec3> polygonVertices;
};

void MeshShadowObjectAddPoint(MeshShadowObject& object, const Vec3& point) {
    object.boundsMin.x = std::min(object.boundsMin.x, point.x);
    object.boundsMin.y = std::min(object.boundsMin.y, point.y);
    object.boundsMin.z = std::min(object.boundsMin.z, point.z);
    object.boundsMax.x = std::max(object.boundsMax.x, point.x);
    object.boundsMax.y = std::max(object.boundsMax.y, point.y);
    object.boundsMax.z = std::max(object.boundsMax.z, point.z);
}

int BuildMeshShadowBvh(MeshShadowObject& object, int first, int count) {
    const int nodeIndex = static_cast<int>(object.bvhNodes.size());
    object.bvhNodes.emplace_back();
    MeshShadowBvhNode& node = object.bvhNodes.back();
    node.boundsMin = {std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::infinity()};
    node.boundsMax = {-std::numeric_limits<float>::infinity(),
                      -std::numeric_limits<float>::infinity(),
                      -std::numeric_limits<float>::infinity()};
    Vec3 centroidMin = node.boundsMin;
    Vec3 centroidMax = node.boundsMax;
    for (int i = first; i < first + count; ++i) {
        const MeshShadowTriangle& triangle =
            object.triangles[static_cast<size_t>(object.bvhOrder[static_cast<size_t>(i)])];
        const Vec3 points[3] = {triangle.a, triangle.b, triangle.c};
        for (const Vec3& point : points) {
            node.boundsMin.x = std::min(node.boundsMin.x, point.x);
            node.boundsMin.y = std::min(node.boundsMin.y, point.y);
            node.boundsMin.z = std::min(node.boundsMin.z, point.z);
            node.boundsMax.x = std::max(node.boundsMax.x, point.x);
            node.boundsMax.y = std::max(node.boundsMax.y, point.y);
            node.boundsMax.z = std::max(node.boundsMax.z, point.z);
        }
        const Vec3 centroid{
            (triangle.a.x + triangle.b.x + triangle.c.x) * (1.0f / 3.0f),
            (triangle.a.y + triangle.b.y + triangle.c.y) * (1.0f / 3.0f),
            (triangle.a.z + triangle.b.z + triangle.c.z) * (1.0f / 3.0f)};
        centroidMin.x = std::min(centroidMin.x, centroid.x);
        centroidMin.y = std::min(centroidMin.y, centroid.y);
        centroidMin.z = std::min(centroidMin.z, centroid.z);
        centroidMax.x = std::max(centroidMax.x, centroid.x);
        centroidMax.y = std::max(centroidMax.y, centroid.y);
        centroidMax.z = std::max(centroidMax.z, centroid.z);
    }
    constexpr int kLeafTriangleCount = 4;
    if (count <= kLeafTriangleCount) {
        node.first = first;
        node.count = count;
        return nodeIndex;
    }
    const Vec3 centroidExtent = MeshSub(centroidMax, centroidMin);
    int axis = 0;
    if (centroidExtent.y > centroidExtent.x) {
        axis = 1;
    }
    if ((axis == 0 ? centroidExtent.x : centroidExtent.y) < centroidExtent.z) {
        axis = 2;
    }
    const int middle = first + count / 2;
    const auto centroidCoordinate = [axis, &object](int triangleIndex) {
        const MeshShadowTriangle& triangle =
            object.triangles[static_cast<size_t>(triangleIndex)];
        return axis == 0 ? triangle.a.x + triangle.b.x + triangle.c.x
                         : (axis == 1 ? triangle.a.y + triangle.b.y + triangle.c.y
                                      : triangle.a.z + triangle.b.z + triangle.c.z);
    };
    std::nth_element(
        object.bvhOrder.begin() + first, object.bvhOrder.begin() + middle,
        object.bvhOrder.begin() + first + count,
        [&centroidCoordinate](int a, int b) {
            return centroidCoordinate(a) < centroidCoordinate(b);
        });
    const int left = BuildMeshShadowBvh(object, first, middle - first);
    const int right = BuildMeshShadowBvh(object, middle, first + count - middle);
    // Recursive calls may reallocate bvhNodes, so index it again here.
    object.bvhNodes[static_cast<size_t>(nodeIndex)].left = left;
    object.bvhNodes[static_cast<size_t>(nodeIndex)].right = right;
    return nodeIndex;
}

bool MeshRayIntersectsBounds(const Vec3& origin, const Vec3& direction, const Vec3& boundsMin,
                             const Vec3& boundsMax, float maxDistance, float tMin,
                             float* firstHitDistance = nullptr) {
    float nearDistance = 0.0f;
    float farDistance = maxDistance;
    const float originValues[3] = {origin.x, origin.y, origin.z};
    const float directionValues[3] = {direction.x, direction.y, direction.z};
    const float minValues[3] = {boundsMin.x, boundsMin.y, boundsMin.z};
    const float maxValues[3] = {boundsMax.x, boundsMax.y, boundsMax.z};
    for (int axis = 0; axis < 3; ++axis) {
        const float dir = directionValues[axis];
        const float start = originValues[axis];
        if (std::fabs(dir) < 1.0e-9f) {
            if (start < minValues[axis] || start > maxValues[axis]) {
                return false;
            }
            continue;
        }
        const float inverse = 1.0f / dir;
        float first = (minValues[axis] - start) * inverse;
        float second = (maxValues[axis] - start) * inverse;
        if (first > second) {
            std::swap(first, second);
        }
        nearDistance = std::max(nearDistance, first);
        farDistance = std::min(farDistance, second);
        if (nearDistance > farDistance) {
            return false;
        }
    }
    if (farDistance < tMin || nearDistance >= maxDistance) {
        return false;
    }
    if (firstHitDistance != nullptr) {
        // When the origin is inside the box the near plane clamps to zero, so
        // the first surface the ray can actually meet is the exit plane.
        *firstHitDistance = nearDistance > 0.0f ? nearDistance : farDistance;
    }
    return true;
}

bool MeshRayIntersectsTriangle(const Vec3& origin, const Vec3& direction,
                               const MeshShadowTriangle& triangle, float maxDistance,
                               float& hitDistance) {
    // Two-sided Moller-Trumbore test: open meshes and the back side of a
    // surface still block light.
    const Vec3& edge1 = triangle.edge1;
    const Vec3& edge2 = triangle.edge2;
    const Vec3 pvec = MeshCross(direction, edge2);
    const float determinant = MeshDot(edge1, pvec);
    if (std::fabs(determinant) < 1.0e-8f) {
        return false;
    }
    const float inverseDeterminant = 1.0f / determinant;
    const Vec3 tvec = MeshSub(origin, triangle.a);
    const float u = MeshDot(tvec, pvec) * inverseDeterminant;
    if (u < -1.0e-5f || u > 1.0f + 1.0e-5f) {
        return false;
    }
    const Vec3 qvec = MeshCross(tvec, edge1);
    const float v = MeshDot(direction, qvec) * inverseDeterminant;
    if (v < -1.0e-5f || u + v > 1.0f + 1.0e-5f) {
        return false;
    }
    const float t = MeshDot(edge2, qvec) * inverseDeterminant;
    if (!(t > 0.0f) || t >= maxDistance) {
        return false;
    }
    hitDistance = t;
    return true;
}

// If the centre ray lands well inside a blocking polygon, every ray in the
// small soft-shadow cone hits the same polygon. The bound below is the
// maximum in-plane displacement between the centre hit point and the hit
// point of any ray within atan(tanHalfAngle) of it. A blocker whose hit point
// is farther than that from all polygon edges certifies a fully shadowed
// sample without testing the other fifteen rays. Testing the whole polygon
// instead of one triangulated half avoids treating the internal quad diagonal
// as a shadow edge.
bool MeshSoftBlockerCoversPattern(const MeshShadowObject& caster,
                                  const MeshShadowTriangle& triangle, const Vec3& origin,
                                  const Vec3& centerRay, float hitDistance,
                                  float tanHalfAngle, float tMin) {
    if (!(hitDistance > tMin)) {
        return false;
    }
    const Vec3 trianglePoints[3] = {triangle.a, triangle.b, triangle.c};
    const Vec3* points = trianglePoints;
    int pointCount = 3;
    Vec3 normal{};
    const bool hasPolygon =
        triangle.polygonIndex >= 0 &&
        static_cast<size_t>(triangle.polygonIndex) < caster.polygons.size();
    if (hasPolygon) {
        const MeshShadowPolygon& polygon =
            caster.polygons[static_cast<size_t>(triangle.polygonIndex)];
        const bool validRange = polygon.vertexCount >= 3 &&
                                polygon.firstVertex >= 0 &&
                                static_cast<size_t>(polygon.firstVertex) +
                                        static_cast<size_t>(polygon.vertexCount) <=
                                    caster.polygonVertices.size();
        if (validRange) {
            const Vec3* polygonPoints =
                caster.polygonVertices.data() + polygon.firstVertex;
            Vec3 rawNormal{};
            for (int i = 0; i < polygon.vertexCount; ++i) {
                const Vec3& a = polygonPoints[i];
                const Vec3& b = polygonPoints[(i + 1) % polygon.vertexCount];
                rawNormal.x += (a.y - b.y) * (a.z + b.z);
                rawNormal.y += (a.z - b.z) * (a.x + b.x);
                rawNormal.z += (a.x - b.x) * (a.y + b.y);
            }
            const float area = std::sqrt(MeshDot(rawNormal, rawNormal));
            if (area > 1.0e-12f) {
                const Vec3 polygonNormal = MeshScale(rawNormal, 1.0f / area);
                float maxExtent = 0.0f;
                bool convexPlanar = true;
                for (int i = 0; i < polygon.vertexCount; ++i) {
                    const Vec3& a = polygonPoints[i];
                    const Vec3& b = polygonPoints[(i + 1) % polygon.vertexCount];
                    const Vec3& c = polygonPoints[(i + 2) % polygon.vertexCount];
                    const Vec3 edgeA = MeshSub(b, a);
                    const Vec3 edgeB = MeshSub(c, b);
                    const float turn = MeshDot(polygonNormal, MeshCross(edgeA, edgeB));
                    if (turn < -1.0e-5f) {
                        convexPlanar = false;
                        break;
                    }
                    maxExtent = std::max(maxExtent, std::sqrt(MeshDot(edgeA, edgeA)));
                }
                const float planarTolerance = 1.0e-4f * std::max(1.0f, maxExtent);
                for (int i = 0; i < polygon.vertexCount && convexPlanar; ++i) {
                    if (std::fabs(MeshDot(polygonNormal,
                                          MeshSub(polygonPoints[i], polygonPoints[0]))) >
                        planarTolerance) {
                        convexPlanar = false;
                    }
                }
                if (convexPlanar) {
                    points = polygonPoints;
                    pointCount = polygon.vertexCount;
                    normal = polygonNormal;
                }
            }
        }
    }
    if (normal.x == 0.0f && normal.y == 0.0f && normal.z == 0.0f) {
        const Vec3 rawNormal = MeshCross(triangle.edge1, triangle.edge2);
        const float area = std::sqrt(MeshDot(rawNormal, rawNormal));
        if (!(area > 1.0e-12f)) {
            return false;
        }
        normal = MeshScale(rawNormal, 1.0f / area);
    }
    const float cosIncidence = MeshDot(normal, centerRay);
    const float absCos = std::fabs(cosIncidence);
    const float coneAngle = std::atan(tanHalfAngle);
    const float chord = 2.0f * std::sin(coneAngle * 0.5f);
    if (absCos <= chord + 1.0e-4f) {
        return false;
    }
    if (!(hitDistance * absCos / (absCos + chord) > tMin)) {
        return false;
    }
    const float margin =
        hitDistance * chord * (absCos + 1.0f) / (absCos - chord) + 1.0e-4f;
    const Vec3 hitPoint = MeshAdd(origin, MeshScale(centerRay, hitDistance));
    for (int i = 0; i < pointCount; ++i) {
        const Vec3& a = points[i];
        const Vec3& b = points[(i + 1) % pointCount];
        const Vec3 edge = MeshSub(b, a);
        const float edgeLength = std::sqrt(MeshDot(edge, edge));
        if (!(edgeLength > 1.0e-12f)) {
            return false;
        }
        const float signedDistance =
            MeshDot(normal, MeshCross(edge, MeshSub(hitPoint, a))) / edgeLength;
        if (signedDistance <= margin) {
            return false;
        }
    }
    return true;
}

bool MeshRayOccludedBvh(const MeshShadowObject& object, const Vec3& origin,
                        const Vec3& direction, float maxDistance, float tMin, float nearPlane,
                        bool clipNearPlane,
                        const MeshShadowTriangle** blockerTriangle = nullptr,
                        float* blockerDistance = nullptr) {
    if (object.bvhNodes.empty()) {
        return false;
    }
    int stack[64];
    int stackSize = 0;
    stack[stackSize++] = 0;
    while (stackSize > 0) {
        const MeshShadowBvhNode& node = object.bvhNodes[static_cast<size_t>(stack[--stackSize])];
        if (node.count > 0) {
            for (int i = node.first; i < node.first + node.count; ++i) {
                const MeshShadowTriangle& triangle =
                    object.triangles[static_cast<size_t>(
                        object.bvhOrder[static_cast<size_t>(i)])];
                float hitDistance = 0.0f;
                if (!MeshRayIntersectsTriangle(origin, direction, triangle, maxDistance,
                                               hitDistance)) {
                    continue;
                }
                if (hitDistance <= tMin) {
                    continue;
                }
                if (clipNearPlane && maxDistance - hitDistance < nearPlane) {
                    continue;
                }
                if (blockerTriangle != nullptr) {
                    *blockerTriangle = &triangle;
                }
                if (blockerDistance != nullptr) {
                    *blockerDistance = hitDistance;
                }
                return true;
            }
            continue;
        }
        float leftHit = 0.0f;
        float rightHit = 0.0f;
        const MeshShadowBvhNode& leftNode =
            object.bvhNodes[static_cast<size_t>(node.left)];
        const MeshShadowBvhNode& rightNode =
            object.bvhNodes[static_cast<size_t>(node.right)];
        const bool hitLeft = MeshRayIntersectsBounds(origin, direction, leftNode.boundsMin,
                                                     leftNode.boundsMax, maxDistance, tMin,
                                                     &leftHit);
        const bool hitRight = MeshRayIntersectsBounds(origin, direction, rightNode.boundsMin,
                                                      rightNode.boundsMax, maxDistance, tMin,
                                                      &rightHit);
        if (hitLeft && hitRight) {
            if (leftHit <= rightHit) {
                stack[stackSize++] = node.right;
                stack[stackSize++] = node.left;
            } else {
                stack[stackSize++] = node.left;
                stack[stackSize++] = node.right;
            }
        } else if (hitLeft) {
            stack[stackSize++] = node.left;
        } else if (hitRight) {
            stack[stackSize++] = node.right;
        }
    }
    return false;
}

bool MeshRayFindBlocker(const std::vector<MeshShadowObject>& casters, const Vec3& origin,
                        const Vec3& direction, float maxDistance, float tMin, float nearPlane,
                        bool clipNearPlane, int skipCaster,
                        const MeshShadowTriangle*& blockerTriangle, float& blockerDistance,
                        int& blockerCasterIndex) {
    blockerTriangle = nullptr;
    blockerDistance = 0.0f;
    blockerCasterIndex = -1;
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
            // A solid box is occluding, but there is no single triangle to
            // reuse for the rest of the soft-shadow pattern.
            blockerCasterIndex = static_cast<int>(casterIndex);
            return true;
        }
        if (!object.bvhNodes.empty()) {
            if (MeshRayOccludedBvh(object, origin, direction, maxDistance, paddedTMin, nearPlane,
                                   clipNearPlane, &blockerTriangle, &blockerDistance)) {
                blockerCasterIndex = static_cast<int>(casterIndex);
                return true;
            }
            continue;
        }
        for (const MeshShadowTriangle& triangle : object.triangles) {
            float hitDistance = 0.0f;
            if (!MeshRayIntersectsTriangle(origin, direction, triangle, maxDistance,
                                           hitDistance) ||
                hitDistance <= tMin ||
                (clipNearPlane && maxDistance - hitDistance < nearPlane)) {
                continue;
            }
            blockerTriangle = &triangle;
            blockerDistance = hitDistance;
            blockerCasterIndex = static_cast<int>(casterIndex);
            return true;
        }
    }
    return false;
}

// Conservative cone/bounds overlap for the soft-shadow sample rays. All rays
// start at the same point and stay within tanHalfAngle of the centre ray. Any
// point inside the cone is within tanHalfAngle * maxReach of the centre ray,
// so if the box grown by that radius misses the centre ray, no sample ray can
// reach the geometry inside the box. A false result therefore certifies a
// fully lit sample without tracing the sixteen rays.
bool MeshConeMayIntersectBounds(const Vec3& origin, const Vec3& centerRay, float tanHalfAngle,
                                const Vec3& boundsMin, const Vec3& boundsMax) {
    const float dx = std::max(std::fabs(boundsMin.x - origin.x),
                              std::fabs(boundsMax.x - origin.x));
    const float dy = std::max(std::fabs(boundsMin.y - origin.y),
                              std::fabs(boundsMax.y - origin.y));
    const float dz = std::max(std::fabs(boundsMin.z - origin.z),
                              std::fabs(boundsMax.z - origin.z));
    const float maxReach = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float radius = maxReach * tanHalfAngle + 1.0e-5f;
    const Vec3 expand{radius, radius, radius};
    return MeshRayIntersectsBounds(origin, centerRay, MeshSub(boundsMin, expand),
                                   MeshAdd(boundsMax, expand), 1.0e30f, 0.0f);
}

bool MeshConeMayIntersectObject(const MeshShadowObject& object, const Vec3& origin,
                                const Vec3& centerRay, float tanHalfAngle) {
    if (!MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, object.boundsMin,
                                    object.boundsMax)) {
        return false;
    }
    if (object.solidBounds || object.bvhNodes.empty()) {
        for (const MeshShadowTriangle& triangle : object.triangles) {
            if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, triangle.boundsMin,
                                           triangle.boundsMax)) {
                return true;
            }
        }
        return false;
    }
    int stack[64];
    int stackSize = 0;
    stack[stackSize++] = 0;
    while (stackSize > 0) {
        const MeshShadowBvhNode& node =
            object.bvhNodes[static_cast<size_t>(stack[--stackSize])];
        if (node.count > 0) {
            for (int i = node.first; i < node.first + node.count; ++i) {
                const MeshShadowTriangle& triangle =
                    object.triangles[static_cast<size_t>(
                        object.bvhOrder[static_cast<size_t>(i)])];
                if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle,
                                               triangle.boundsMin, triangle.boundsMax)) {
                    return true;
                }
            }
            continue;
        }
        const MeshShadowBvhNode& leftNode =
            object.bvhNodes[static_cast<size_t>(node.left)];
        const MeshShadowBvhNode& rightNode =
            object.bvhNodes[static_cast<size_t>(node.right)];
        if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, leftNode.boundsMin,
                                       leftNode.boundsMax)) {
            stack[stackSize++] = node.left;
        }
        if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, rightNode.boundsMin,
                                       rightNode.boundsMax)) {
            stack[stackSize++] = node.right;
        }
    }
    return false;
}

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
