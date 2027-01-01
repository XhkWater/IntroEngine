// Default meshes/UVs, triangulation, edges, and mesh-renderer ownership helpers.
std::vector<Vec2> SceneMeshDefaultFaceUVs(const std::vector<Vec3>& vertices,
                                          const std::vector<uint32_t>& polygon) {
    std::vector<Vec2> uvs(polygon.size(), Vec2{0.0f, 0.0f});
    if (polygon.size() < 3) {
        return uvs;
    }
    Vec3 rawNormal{};
    bool valid = true;
    for (size_t i = 0; i < polygon.size(); ++i) {
        if (polygon[i] >= vertices.size()) {
            valid = false;
            break;
        }
        const Vec3& a = vertices[polygon[i]];
        const Vec3& b = vertices[polygon[(i + 1) % polygon.size()]];
        rawNormal.x += (a.y - b.y) * (a.z + b.z);
        rawNormal.y += (a.z - b.z) * (a.x + b.x);
        rawNormal.z += (a.x - b.x) * (a.y + b.y);
    }
    if (!valid) {
        return uvs;
    }
    const float length = std::sqrt(rawNormal.x * rawNormal.x + rawNormal.y * rawNormal.y +
                                   rawNormal.z * rawNormal.z);
    if (!(length > 1.0e-9f)) {
        return uvs;
    }
    const Vec3 normal{rawNormal.x / length, rawNormal.y / length, rawNormal.z / length};
    // Upright per-face box projection: choose a stable up reference, derive a
    // right-handed tangent frame, then normalise this face's bounds to 0..1.
    const Vec3 helper = std::fabs(normal.z) > 0.95f ? Vec3{0.0f, 1.0f, 0.0f}
                                                    : Vec3{0.0f, 0.0f, 1.0f};
    Vec3 right{helper.y * normal.z - helper.z * normal.y,
               helper.z * normal.x - helper.x * normal.z,
               helper.x * normal.y - helper.y * normal.x};
    const float rightLength =
        std::sqrt(right.x * right.x + right.y * right.y + right.z * right.z);
    if (!(rightLength > 1.0e-9f)) {
        return uvs;
    }
    right = {right.x / rightLength, right.y / rightLength, right.z / rightLength};
    const Vec3 up{normal.y * right.z - normal.z * right.y,
                  normal.z * right.x - normal.x * right.z,
                  normal.x * right.y - normal.y * right.x};
    std::vector<float> us(polygon.size(), 0.0f);
    std::vector<float> vs(polygon.size(), 0.0f);
    float minU = std::numeric_limits<float>::infinity();
    float maxU = -std::numeric_limits<float>::infinity();
    float minV = std::numeric_limits<float>::infinity();
    float maxV = -std::numeric_limits<float>::infinity();
    for (size_t i = 0; i < polygon.size(); ++i) {
        const Vec3& p = vertices[polygon[i]];
        us[i] = p.x * right.x + p.y * right.y + p.z * right.z;
        vs[i] = p.x * up.x + p.y * up.y + p.z * up.z;
        minU = std::min(minU, us[i]);
        maxU = std::max(maxU, us[i]);
        minV = std::min(minV, vs[i]);
        maxV = std::max(maxV, vs[i]);
    }
    const float spanU = maxU - minU;
    const float spanV = maxV - minV;
    for (size_t i = 0; i < polygon.size(); ++i) {
        uvs[i] = {spanU > 1.0e-9f ? (us[i] - minU) / spanU : 0.0f,
                  spanV > 1.0e-9f ? (vs[i] - minV) / spanV : 0.0f};
    }
    return uvs;
}

std::vector<std::vector<Vec2>> SceneMeshDefaultUVs(const SceneMesh& mesh) {
    std::vector<std::vector<Vec2>> layer;
    layer.reserve(mesh.polygons.size());
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        layer.push_back(SceneMeshDefaultFaceUVs(mesh.vertices, polygon));
    }
    // Blender's default cube unwrap is a cross-shaped net of six non-
    // overlapping islands, so Material Mode's UV editor opens on a readable
    // layout instead of six identical stacked squares. The net is 4 cells
    // wide and 3 cells tall (cell = 1/4 of the texture, centred vertically).
    static const uint32_t kCubeTopology[6][4] = {
        {0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
        {3, 7, 6, 2}, {0, 4, 7, 3}, {1, 2, 6, 5},
    };
    bool isCubeTopology = mesh.vertices.size() == 8 && mesh.polygons.size() == 6;
    for (size_t p = 0; p < 6 && isCubeTopology; ++p) {
        const std::vector<uint32_t>& polygon = mesh.polygons[p];
        isCubeTopology = polygon.size() == 4;
        for (size_t c = 0; c < 4 && isCubeTopology; ++c) {
            isCubeTopology = polygon[c] == kCubeTopology[p][c];
        }
    }
    if (isCubeTopology) {
        static const int kNetColumn[6] = {1, 1, 0, 2, 3, 1};
        static const int kNetRow[6] = {0, 2, 1, 1, 1, 1};
        constexpr float kCell = 0.25f;
        constexpr float kOriginY = 0.125f;
        for (size_t p = 0; p < 6; ++p) {
            for (Vec2& uv : layer[p]) {
                uv = {static_cast<float>(kNetColumn[p]) * kCell + uv.x * kCell,
                      kOriginY + static_cast<float>(kNetRow[p]) * kCell + uv.y * kCell};
            }
        }
    }
    return layer;
}

bool SceneMeshHasValidUVs(const SceneMesh& mesh) {
    if (mesh.polygonUVs.size() != mesh.polygons.size()) {
        return false;
    }
    for (size_t p = 0; p < mesh.polygons.size(); ++p) {
        if (mesh.polygonUVs[p].size() != mesh.polygons[p].size()) {
            return false;
        }
        for (const Vec2& uv : mesh.polygonUVs[p]) {
            if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
                return false;
            }
        }
    }
    return true;
}

void SceneMeshResetUVs(SceneMesh& mesh) { mesh.polygonUVs = SceneMeshDefaultUVs(mesh); }

void SceneMeshEnsureUVs(SceneMesh& mesh) {
    if (SceneMeshHasValidUVs(mesh)) {
        return;
    }
    const std::vector<std::vector<Vec2>> defaults = SceneMeshDefaultUVs(mesh);
    mesh.polygonUVs.resize(mesh.polygons.size());
    for (size_t p = 0; p < mesh.polygons.size(); ++p) {
        std::vector<Vec2>& uvs = mesh.polygonUVs[p];
        bool valid = uvs.size() == mesh.polygons[p].size();
        if (valid) {
            for (const Vec2& uv : uvs) {
                if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
                    valid = false;
                    break;
                }
            }
        }
        if (!valid) {
            uvs = p < defaults.size() ? defaults[p]
                                      : SceneMeshDefaultFaceUVs(mesh.vertices, mesh.polygons[p]);
        }
    }
}

SceneMesh MakeCubeSceneMesh() {
    SceneMesh mesh;
    // 0..3: bottom ring (Z = -0.5), 4..7: top ring (Z = +0.5), CCW from above.
    mesh.vertices = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f},
        {0.5f, 0.5f, -0.5f},   {-0.5f, 0.5f, -0.5f},
        {-0.5f, -0.5f, 0.5f},  {0.5f, -0.5f, 0.5f},
        {0.5f, 0.5f, 0.5f},    {-0.5f, 0.5f, 0.5f},
    };
    // Blender-style polygon faces: six quads, each a closed CCW corner loop.
    mesh.polygons = {
        {0, 3, 2, 1}, // -Z bottom
        {4, 5, 6, 7}, // +Z top
        {0, 1, 5, 4}, // -Y front
        {3, 7, 6, 2}, // +Y back
        {0, 4, 7, 3}, // -X left
        {1, 2, 6, 5}, // +X right
    };
    SceneMeshResetUVs(mesh);
    return mesh;
}

SceneMesh MakeSphereSceneMesh(int segments, int stacks) {
    segments = std::clamp(segments, 3, 512);
    stacks = std::clamp(stacks, 2, 512);
    SceneMesh mesh;
    constexpr float kRadius = 0.5f;
    const size_t ringCount = static_cast<size_t>(stacks - 1);
    mesh.vertices.reserve(2 + ringCount * static_cast<size_t>(segments));
    // 0: +Z pole, 1: -Z pole, then latitude rings from top to bottom.
    mesh.vertices.push_back({0.0f, 0.0f, kRadius});
    mesh.vertices.push_back({0.0f, 0.0f, -kRadius});
    for (int row = 1; row < stacks; ++row) {
        const float phi = kPi * static_cast<float>(row) / static_cast<float>(stacks);
        const float ringRadius = kRadius * std::sin(phi);
        const float z = kRadius * std::cos(phi);
        for (int column = 0; column < segments; ++column) {
            const float theta = 2.0f * kPi * static_cast<float>(column) /
                                static_cast<float>(segments);
            mesh.vertices.push_back({ringRadius * std::cos(theta),
                                     ringRadius * std::sin(theta), z});
        }
    }
    const size_t triangleCount =
        2 * static_cast<size_t>(segments) * static_cast<size_t>(stacks - 1);
    mesh.polygons.reserve(triangleCount);
    mesh.polygonUVs.reserve(triangleCount);
    const auto ringVertex = [segments](int row, int column) -> uint32_t {
        return static_cast<uint32_t>(2 + row * segments + column);
    };
    const float invSegments = 1.0f / static_cast<float>(segments);
    const float invStacks = 1.0f / static_cast<float>(stacks);
    const auto u = [invSegments](int column) {
        return static_cast<float>(column) * invSegments;
    };
    const auto v = [invStacks](int row) {
        return 1.0f - static_cast<float>(row) * invStacks;
    };
    // Top fan: +Z pole to the first ring, CCW seen from above.
    const float firstRingV = v(1);
    for (int i = 0; i < segments; ++i) {
        const int next = (i + 1) % segments;
        mesh.polygons.push_back({0u, ringVertex(0, i), ringVertex(0, next)});
        mesh.polygonUVs.push_back({{(static_cast<float>(i) + 0.5f) * invSegments, 1.0f},
                                   {u(i), firstRingV}, {u(i + 1), firstRingV}});
    }
    // Latitude bands between neighbouring rings: two CCW triangles per
    // segment. The shared diagonal makes every edge belong to two triangles.
    for (int row = 0; row + 1 < stacks - 1; ++row) {
        const float upperV = v(row + 1);
        const float lowerV = v(row + 2);
        for (int i = 0; i < segments; ++i) {
            const int next = (i + 1) % segments;
            const uint32_t upper = ringVertex(row, i);
            const uint32_t upperNext = ringVertex(row, next);
            const uint32_t lower = ringVertex(row + 1, i);
            const uint32_t lowerNext = ringVertex(row + 1, next);
            mesh.polygons.push_back({upper, lower, lowerNext});
            mesh.polygonUVs.push_back({{u(i), upperV}, {u(i), lowerV}, {u(i + 1), lowerV}});
            mesh.polygons.push_back({upper, lowerNext, upperNext});
            mesh.polygonUVs.push_back({{u(i), upperV}, {u(i + 1), lowerV}, {u(i + 1), upperV}});
        }
    }
    // Bottom fan: -Z pole to the last ring, CCW seen from below.
    const int lastRow = stacks - 2;
    const float lastRingV = v(stacks - 1);
    for (int i = 0; i < segments; ++i) {
        const int next = (i + 1) % segments;
        mesh.polygons.push_back(
            {1u, ringVertex(lastRow, next), ringVertex(lastRow, i)});
        mesh.polygonUVs.push_back({{(static_cast<float>(i) + 0.5f) * invSegments, 0.0f},
                                   {u(i + 1), lastRingV}, {u(i), lastRingV}});
    }
    return mesh;
}

SceneMesh MakePlaneSceneMesh() {
    SceneMesh mesh;
    mesh.vertices = {
        {-0.5f, -0.5f, 0.0f},
        {0.5f, -0.5f, 0.0f},
        {0.5f, 0.5f, 0.0f},
        {-0.5f, 0.5f, 0.0f},
    };
    mesh.polygons = {{0, 1, 2, 3}};
    SceneMeshResetUVs(mesh);
    return mesh;
}

SceneMesh MakeCircleSceneMesh(int vertices) {
    vertices = std::clamp(vertices, kSceneCircleMinVertices, kSceneCircleMaxVertices);
    SceneMesh mesh;
    mesh.vertices.reserve(static_cast<size_t>(vertices));
    std::vector<uint32_t> polygon;
    polygon.reserve(static_cast<size_t>(vertices));
    for (int i = 0; i < vertices; ++i) {
        // Start at 45 degrees so a four-vertex circle is an axis-aligned square.
        const float angle = kPi * 0.25f + 2.0f * kPi * static_cast<float>(i) /
                            static_cast<float>(vertices);
        mesh.vertices.push_back({0.5f * std::cos(angle), 0.5f * std::sin(angle), 0.0f});
        polygon.push_back(static_cast<uint32_t>(i));
    }
    mesh.polygons.push_back(std::move(polygon));
    SceneMeshResetUVs(mesh);
    return mesh;
}

SceneMesh MakeRingSceneMesh(int vertices) {
    vertices = std::clamp(vertices, kSceneCircleMinVertices, kSceneCircleMaxVertices);
    SceneMesh mesh;
    mesh.vertices.reserve(static_cast<size_t>(vertices));
    for (int i = 0; i < vertices; ++i) {
        // Same angular layout as Circle, so a four-vertex ring is an
        // axis-aligned square outline around the matching square circle.
        const float angle = kPi * 0.25f + 2.0f * kPi * static_cast<float>(i) /
                            static_cast<float>(vertices);
        mesh.vertices.push_back({0.5f * std::cos(angle), 0.5f * std::sin(angle), 0.0f});
    }
    // A real ring is only points and lines: one closed loop of wire edges and
    // no polygon faces.
    mesh.wireEdges.reserve(static_cast<size_t>(vertices));
    for (int i = 0; i < vertices; ++i) {
        const uint32_t a = static_cast<uint32_t>(i);
        const uint32_t b = static_cast<uint32_t>((i + 1) % vertices);
        mesh.wireEdges.push_back({std::min(a, b), std::max(a, b)});
    }
    return mesh;
}

SceneMesh MakeCylinderSceneMesh(int vertices) {
    vertices = std::clamp(vertices, kSceneCircleMinVertices, kSceneCircleMaxVertices);
    SceneMesh mesh;
    mesh.vertices.reserve(static_cast<size_t>(vertices) * 2);
    // 0..n-1: bottom ring (Z = -0.5), n..2n-1: top ring (Z = +0.5).
    for (int i = 0; i < vertices; ++i) {
        const float angle = kPi * 0.25f + 2.0f * kPi * static_cast<float>(i) /
                            static_cast<float>(vertices);
        const float x = 0.5f * std::cos(angle);
        const float y = 0.5f * std::sin(angle);
        mesh.vertices.push_back({x, y, -0.5f});
    }
    for (int i = 0; i < vertices; ++i) {
        const float angle = kPi * 0.25f + 2.0f * kPi * static_cast<float>(i) /
                            static_cast<float>(vertices);
        const float x = 0.5f * std::cos(angle);
        const float y = 0.5f * std::sin(angle);
        mesh.vertices.push_back({x, y, 0.5f});
    }
    std::vector<uint32_t> bottom;
    std::vector<uint32_t> top;
    bottom.reserve(static_cast<size_t>(vertices));
    top.reserve(static_cast<size_t>(vertices));
    for (int i = 0; i < vertices; ++i) {
        bottom.push_back(static_cast<uint32_t>(vertices - 1 - i));
        top.push_back(static_cast<uint32_t>(vertices + i));
    }
    mesh.polygons.reserve(static_cast<size_t>(vertices) + 2);
    mesh.polygons.push_back(std::move(bottom));
    mesh.polygons.push_back(std::move(top));
    for (int i = 0; i < vertices; ++i) {
        const uint32_t next = static_cast<uint32_t>((i + 1) % vertices);
        const uint32_t b0 = static_cast<uint32_t>(i);
        const uint32_t b1 = next;
        const uint32_t t0 = static_cast<uint32_t>(vertices + i);
        const uint32_t t1 = static_cast<uint32_t>(vertices + next);
        mesh.polygons.push_back({b0, b1, t1, t0});
    }
    SceneMeshResetUVs(mesh);
    return mesh;
}

SceneMesh MakeConeSceneMesh(int vertices) {
    vertices = std::clamp(vertices, kSceneCircleMinVertices, kSceneCircleMaxVertices);
    SceneMesh mesh;
    mesh.vertices.reserve(static_cast<size_t>(vertices) + 1);
    for (int i = 0; i < vertices; ++i) {
        const float angle = kPi * 0.25f + 2.0f * kPi * static_cast<float>(i) /
                            static_cast<float>(vertices);
        mesh.vertices.push_back(
            {0.5f * std::cos(angle), 0.5f * std::sin(angle), -0.5f});
    }
    const uint32_t apex = static_cast<uint32_t>(vertices);
    mesh.vertices.push_back({0.0f, 0.0f, 0.5f});
    std::vector<uint32_t> bottom;
    bottom.reserve(static_cast<size_t>(vertices));
    for (int i = 0; i < vertices; ++i) {
        bottom.push_back(static_cast<uint32_t>(vertices - 1 - i));
    }
    mesh.polygons.reserve(static_cast<size_t>(vertices) + 1);
    mesh.polygons.push_back(std::move(bottom));
    for (int i = 0; i < vertices; ++i) {
        const uint32_t next = static_cast<uint32_t>((i + 1) % vertices);
        mesh.polygons.push_back({static_cast<uint32_t>(i), next, apex});
    }
    SceneMeshResetUVs(mesh);
    return mesh;
}

const char* SceneShapeTypeName(SceneShapeKind kind) {
    switch (kind) {
    case SceneShapeKind::Cube:
        return "Cube";
    case SceneShapeKind::Sphere:
        return "Sphere";
    case SceneShapeKind::Plane:
        return "Plane";
    case SceneShapeKind::Circle:
        return "Circle";
    case SceneShapeKind::Ring:
        return "Ring";
    case SceneShapeKind::Cylinder:
        return "Cylinder";
    case SceneShapeKind::Cone:
        return "Cone";
    }
    return "Cube";
}

SceneMeshRenderer MakeDefaultSceneMeshRenderer() {
    return SceneMeshRenderer{};
}

std::string SceneObjectUniqueMeshRendererId(const SceneObject& object,
                                            const std::string& preferred) {
    const auto truncateCodepoints = [](const std::string& text, size_t maxCount) {
        size_t index = 0;
        size_t count = 0;
        while (index < text.size() && count < maxCount) {
            index = Utf8NextIndex(text, index);
            ++count;
        }
        return text.substr(0, index);
    };
    const auto taken = [&](const std::string& candidate) {
        for (const SceneMeshRenderer& renderer : object.meshRenderers) {
            if (renderer.id == candidate) {
                return true;
            }
        }
        return false;
    };
    const std::string base = truncateCodepoints(
        preferred.empty() ? std::string(Tr("默认")) : preferred, kMaxMeshRendererIdCodepoints);
    if (!taken(base)) {
        return base;
    }
    for (int suffix = 2;; ++suffix) {
        const std::string tail = " " + std::to_string(suffix);
        size_t tailCount = 0;
        for (size_t index = 0; index < tail.size(); ++tailCount) {
            index = Utf8NextIndex(tail, index);
        }
        const size_t budget = tailCount < kMaxMeshRendererIdCodepoints
                                  ? kMaxMeshRendererIdCodepoints - tailCount
                                  : 1;
        const std::string candidate = truncateCodepoints(base, budget) + tail;
        if (!taken(candidate)) {
            return candidate;
        }
    }
}

int SceneMeshRendererIndexForFace(const SceneObject& object, size_t polygonIndex) {
    if (object.meshRenderers.empty()) {
        return -1;
    }
    for (size_t r = 0; r < object.meshRenderers.size(); ++r) {
        const std::vector<uint32_t>& faces = object.meshRenderers[r].faces;
        if (std::find(faces.begin(), faces.end(), static_cast<uint32_t>(polygonIndex)) !=
            faces.end()) {
            return static_cast<int>(r);
        }
    }
    // Default: every face that is not listed in any renderer uses the first.
    return 0;
}

bool SceneObjectHasEnabledMeshRenderer(const SceneObject& object) {
    // Enabled was removed together with the other old Mesh Renderer fields;
    // every renderer listed on the object participates in drawing.
    return !object.meshRenderers.empty();
}

void RemapMeshRendererFaces(SceneObject& object, const std::vector<int>& oldToNewPolygon) {
    for (SceneMeshRenderer& renderer : object.meshRenderers) {
        std::vector<uint32_t> remapped;
        remapped.reserve(renderer.faces.size());
        for (uint32_t face : renderer.faces) {
            if (face >= oldToNewPolygon.size()) {
                continue;
            }
            const int next = oldToNewPolygon[face];
            if (next >= 0) {
                remapped.push_back(static_cast<uint32_t>(next));
            }
        }
        std::sort(remapped.begin(), remapped.end());
        remapped.erase(std::unique(remapped.begin(), remapped.end()), remapped.end());
        renderer.faces = std::move(remapped);
    }
}

namespace {

bool IsValidMeshPolygon(const std::vector<Vec3>& vertices,
                        const std::vector<uint32_t>& polygon) {
    const size_t count = polygon.size();
    if (count < 3) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        const uint32_t index = polygon[i];
        if (index >= vertices.size()) {
            return false;
        }
        // A single polygon loop never visits the same corner twice, and the
        // closing edge may not collapse onto itself.
        for (size_t j = i + 1; j < count; ++j) {
            if (polygon[j] == index) {
                return false;
            }
        }
    }
    return true;
}

struct MeshPlanarPoint {
    float x = 0.0f;
    float y = 0.0f;
};

float MeshPlanarCross(const MeshPlanarPoint& a, const MeshPlanarPoint& b,
                      const MeshPlanarPoint& c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool MeshPlanarInsideTriangle(const MeshPlanarPoint& p, const MeshPlanarPoint& a,
                              const MeshPlanarPoint& b, const MeshPlanarPoint& c,
                              float orientation) {
    const float eps = 1.0e-7f;
    return MeshPlanarCross(a, b, p) * orientation >= -eps &&
           MeshPlanarCross(b, c, p) * orientation >= -eps &&
           MeshPlanarCross(c, a, p) * orientation >= -eps;
}

std::vector<SceneMeshEdge> CollectMeshEdges(const SceneMesh& mesh, bool boundaryOnly) {
    struct EdgeUse {
        SceneMeshEdge edge;
        int count = 0;
    };
    std::unordered_map<uint64_t, size_t> lookup;
    std::vector<EdgeUse> edges;
    auto addEdge = [&](uint32_t a, uint32_t b) {
        if (a == b) {
            return;
        }
        uint32_t low = std::min(a, b);
        uint32_t high = std::max(a, b);
        const uint64_t key = (static_cast<uint64_t>(low) << 32) | high;
        const auto found = lookup.find(key);
        if (found == lookup.end()) {
            lookup.emplace(key, edges.size());
            edges.push_back({{low, high}, 0});
            ++edges.back().count;
        } else {
            ++edges[found->second].count;
        }
    };
    // Edges are polygon borders only: a quad contributes four sides, never a
    // diagonal. Shared sides are counted once and used by two faces.
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (!IsValidMeshPolygon(mesh.vertices, polygon)) {
            continue;
        }
        for (size_t i = 0; i < polygon.size(); ++i) {
            addEdge(polygon[i], polygon[(i + 1) % polygon.size()]);
        }
    }
    // Wire-only edges created by extruding vertices (or left behind by other
    // topology edits) are real mesh edges too. They never duplicate a polygon
    // border; an unexpected duplicate is ignored.
    for (const SceneMeshEdge& wire : mesh.wireEdges) {
        if (wire.a == wire.b || wire.a >= mesh.vertices.size() ||
            wire.b >= mesh.vertices.size()) {
            continue;
        }
        const uint32_t low = std::min(wire.a, wire.b);
        const uint32_t high = std::max(wire.a, wire.b);
        const uint64_t key = (static_cast<uint64_t>(low) << 32) | high;
        if (lookup.find(key) != lookup.end()) {
            continue;
        }
        lookup.emplace(key, edges.size());
        edges.push_back({{low, high}, 1});
    }
    std::vector<SceneMeshEdge> result;
    result.reserve(edges.size());
    for (const EdgeUse& use : edges) {
        if (!boundaryOnly || use.count == 1) {
            result.push_back(use.edge);
        }
    }
    return result;
}

} // namespace

size_t SceneMeshValidPolygonCount(const SceneMesh& mesh) {
    size_t valid = 0;
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (IsValidMeshPolygon(mesh.vertices, polygon)) {
            ++valid;
        }
    }
    return valid;
}

std::vector<uint32_t> SceneMeshTriangulatePolygon(const std::vector<Vec3>& vertices,
                                                  const std::vector<uint32_t>& polygon) {
    std::vector<uint32_t> result;
    if (!IsValidMeshPolygon(vertices, polygon)) {
        return result;
    }
    const size_t count = polygon.size();
    // Newell's method gives a stable normal even for slightly non-planar
    // quads (for example after dragging one corner in Edit Mode).
    Vec3 normal{};
    for (size_t i = 0; i < count; ++i) {
        const Vec3& current = vertices[polygon[i]];
        const Vec3& next = vertices[polygon[(i + 1) % count]];
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    const float ax = std::fabs(normal.x);
    const float ay = std::fabs(normal.y);
    const float az = std::fabs(normal.z);
    if (ax * ax + ay * ay + az * az < 1.0e-20f) {
        return result;
    }
    // Project onto the dominant plane and ear-clip there. This handles convex
    // quads as well as concave n-gons.
    std::vector<MeshPlanarPoint> points(count);
    for (size_t i = 0; i < count; ++i) {
        const Vec3& p = vertices[polygon[i]];
        if (az >= ax && az >= ay) {
            points[i] = {p.x, p.y};
        } else if (ay >= ax) {
            points[i] = {p.x, p.z};
        } else {
            points[i] = {p.y, p.z};
        }
    }
    float signedArea = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const MeshPlanarPoint& a = points[i];
        const MeshPlanarPoint& b = points[(i + 1) % count];
        signedArea += a.x * b.y - b.x * a.y;
    }
    if (std::fabs(signedArea) < 1.0e-12f) {
        return result;
    }
    if (count == 3) {
        result.push_back(polygon[0]);
        result.push_back(polygon[1]);
        result.push_back(polygon[2]);
        return result;
    }
    const float orientation = signedArea > 0.0f ? 1.0f : -1.0f;
    std::vector<size_t> remaining(count);
    for (size_t i = 0; i < count; ++i) {
        remaining[i] = i;
    }
    auto emit = [&](size_t a, size_t b, size_t c) {
        result.push_back(polygon[a]);
        result.push_back(polygon[b]);
        result.push_back(polygon[c]);
    };
    while (remaining.size() > 3) {
        bool clipped = false;
        const size_t m = remaining.size();
        for (size_t i = 0; i < m; ++i) {
            const size_t ia = remaining[(i + m - 1) % m];
            const size_t ib = remaining[i];
            const size_t ic = remaining[(i + 1) % m];
            // Convex corner in the polygon's own winding.
            if (MeshPlanarCross(points[ia], points[ib], points[ic]) * orientation <=
                1.0e-9f) {
                continue;
            }
            bool blocked = false;
            for (size_t j = 0; j < m; ++j) {
                const size_t other = remaining[j];
                if (other == ia || other == ib || other == ic) {
                    continue;
                }
                if (MeshPlanarInsideTriangle(points[other], points[ia], points[ib],
                                             points[ic], orientation)) {
                    blocked = true;
                    break;
                }
            }
            if (blocked) {
                continue;
            }
            emit(ia, ib, ic);
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped) {
            break;
        }
    }
    if (remaining.size() == 3) {
        emit(remaining[0], remaining[1], remaining[2]);
    } else if (!remaining.empty()) {
        // Numerical fallback for a nearly degenerate loop: a fan still covers
        // the polygon's corners so the face never disappears completely.
        for (size_t i = 1; i + 1 < remaining.size(); ++i) {
            emit(remaining[0], remaining[i], remaining[i + 1]);
        }
    }
    return result;
}

std::vector<std::vector<Vec3>> SceneMeshShadingNormals(const SceneMesh& mesh,
                                                       const Mat4& world) {
    if (!mesh.smoothShading || mesh.polygons.empty() || mesh.vertices.empty()) {
        return {};
    }
    std::vector<std::vector<Vec3>> result(mesh.polygons.size());
    const auto transformPoint = [&world](const Vec3& p) {
        return Vec3{
            world.m[0][0] * p.x + world.m[0][1] * p.y + world.m[0][2] * p.z + world.m[0][3],
            world.m[1][0] * p.x + world.m[1][1] * p.y + world.m[1][2] * p.z + world.m[1][3],
            world.m[2][0] * p.x + world.m[2][1] * p.y + world.m[2][2] * p.z + world.m[2][3]};
    };
    const float determinant =
        world.m[0][0] * (world.m[1][1] * world.m[2][2] - world.m[1][2] * world.m[2][1]) -
        world.m[0][1] * (world.m[1][0] * world.m[2][2] - world.m[1][2] * world.m[2][0]) +
        world.m[0][2] * (world.m[1][0] * world.m[2][1] - world.m[1][1] * world.m[2][0]);
    const float orientation = determinant < 0.0f ? -1.0f : 1.0f;
    const size_t polygonCount = mesh.polygons.size();
    const size_t vertexCount = mesh.vertices.size();
    std::vector<Vec3> weighted(polygonCount);
    std::vector<Vec3> unit(polygonCount);
    std::vector<uint8_t> valid(polygonCount, 0);
    for (size_t p = 0; p < polygonCount; ++p) {
        const std::vector<uint32_t>& polygon = mesh.polygons[p];
        result[p].assign(polygon.size(), Vec3{});
        if (polygon.size() < 3) {
            continue;
        }
        bool indicesValid = true;
        for (uint32_t corner : polygon) {
            if (corner >= vertexCount) {
                indicesValid = false;
                break;
            }
        }
        if (!indicesValid) {
            continue;
        }
        Vec3 normal{};
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            const Vec3 a = transformPoint(mesh.vertices[polygon[corner]]);
            const Vec3 b = transformPoint(
                mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
            normal.x += (a.y - b.y) * (a.z + b.z);
            normal.y += (a.z - b.z) * (a.x + b.x);
            normal.z += (a.x - b.x) * (a.y + b.y);
        }
        normal.x *= orientation;
        normal.y *= orientation;
        normal.z *= orientation;
        const float lengthSquared =
            normal.x * normal.x + normal.y * normal.y + normal.z * normal.z;
        if (lengthSquared <= 1.0e-16f) {
            continue;
        }
        const float length = std::sqrt(lengthSquared);
        weighted[p] = normal;
        unit[p] = {normal.x / length, normal.y / length, normal.z / length};
        valid[p] = 1;
    }

    const float angle =
        std::isfinite(mesh.autoSmoothAngle) ? mesh.autoSmoothAngle : 0.0f;
    if (angle <= 0.0f) {
        std::vector<Vec3> sums(vertexCount);
        for (size_t p = 0; p < polygonCount; ++p) {
            if (!valid[p]) {
                continue;
            }
            for (uint32_t corner : mesh.polygons[p]) {
                sums[corner].x += weighted[p].x;
                sums[corner].y += weighted[p].y;
                sums[corner].z += weighted[p].z;
            }
        }
        for (Vec3& sum : sums) {
            const float lengthSquared =
                sum.x * sum.x + sum.y * sum.y + sum.z * sum.z;
            if (lengthSquared > 1.0e-20f) {
                const float inverseLength = 1.0f / std::sqrt(lengthSquared);
                sum = {sum.x * inverseLength, sum.y * inverseLength,
                       sum.z * inverseLength};
            } else {
                sum = {};
            }
        }
        for (size_t p = 0; p < polygonCount; ++p) {
            if (!valid[p]) {
                continue;
            }
            for (size_t corner = 0; corner < mesh.polygons[p].size(); ++corner) {
                const Vec3& sum = sums[mesh.polygons[p][corner]];
                result[p][corner] =
                    (sum.x * sum.x + sum.y * sum.y + sum.z * sum.z) > 0.5f
                        ? sum
                        : unit[p];
            }
        }
        return result;
    }

    const float thresholdDegrees = std::clamp(angle, 0.0f, 180.0f);
    const float cosineThreshold = std::cos(thresholdDegrees * kPi / 180.0f);
    const auto edgeKey = [](uint32_t a, uint32_t b) {
        const uint32_t low = std::min(a, b);
        const uint32_t high = std::max(a, b);
        return (static_cast<uint64_t>(low) << 32) | high;
    };
    std::unordered_map<uint64_t, std::vector<int>> edgeFaces;
    std::vector<std::vector<int>> incident(vertexCount);
    for (size_t p = 0; p < polygonCount; ++p) {
        if (!valid[p]) {
            continue;
        }
        const std::vector<uint32_t>& polygon = mesh.polygons[p];
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            incident[polygon[corner]].push_back(static_cast<int>(p));
            const uint32_t a = polygon[corner];
            const uint32_t b = polygon[(corner + 1) % polygon.size()];
            if (a == b) {
                continue;
            }
            std::vector<int>& faces = edgeFaces[edgeKey(a, b)];
            if (faces.empty() || faces.back() != static_cast<int>(p)) {
                faces.push_back(static_cast<int>(p));
            }
        }
    }
    std::vector<std::vector<uint64_t>> vertexEdges(vertexCount);
    for (const auto& entry : edgeFaces) {
        const uint32_t a = static_cast<uint32_t>(entry.first >> 32);
        const uint32_t b = static_cast<uint32_t>(entry.first & 0xFFFFFFFFull);
        vertexEdges[a].push_back(entry.first);
        vertexEdges[b].push_back(entry.first);
    }
    for (size_t v = 0; v < vertexCount; ++v) {
        std::vector<int>& faces = incident[v];
        std::sort(faces.begin(), faces.end());
        faces.erase(std::unique(faces.begin(), faces.end()), faces.end());
        if (faces.empty()) {
            continue;
        }
        const int faceCount = static_cast<int>(faces.size());
        std::vector<int> parent(static_cast<size_t>(faceCount));
        for (int i = 0; i < faceCount; ++i) {
            parent[static_cast<size_t>(i)] = i;
        }
        const auto findRoot = [&parent](int index) {
            while (parent[static_cast<size_t>(index)] != index) {
                parent[static_cast<size_t>(index)] =
                    parent[static_cast<size_t>(parent[static_cast<size_t>(index)])];
                index = parent[static_cast<size_t>(index)];
            }
            return index;
        };
        const auto localIndex = [&faces](int face) {
            for (size_t i = 0; i < faces.size(); ++i) {
                if (faces[i] == face) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        for (uint64_t key : vertexEdges[v]) {
            const auto found = edgeFaces.find(key);
            if (found == edgeFaces.end()) {
                continue;
            }
            const std::vector<int>& around = found->second;
            for (size_t i = 0; i < around.size(); ++i) {
                if (!valid[static_cast<size_t>(around[i])]) {
                    continue;
                }
                for (size_t j = i + 1; j < around.size(); ++j) {
                    if (!valid[static_cast<size_t>(around[j])]) {
                        continue;
                    }
                    const Vec3& normalA = unit[static_cast<size_t>(around[i])];
                    const Vec3& normalB = unit[static_cast<size_t>(around[j])];
                    const float dot = normalA.x * normalB.x + normalA.y * normalB.y +
                                      normalA.z * normalB.z;
                    if (dot + 1.0e-6f < cosineThreshold) {
                        continue;
                    }
                    const int a = localIndex(around[i]);
                    const int b = localIndex(around[j]);
                    if (a < 0 || b < 0) {
                        continue;
                    }
                    const int rootA = findRoot(a);
                    const int rootB = findRoot(b);
                    if (rootA != rootB) {
                        parent[static_cast<size_t>(rootB)] = rootA;
                    }
                }
            }
        }
        std::vector<Vec3> sums(static_cast<size_t>(faceCount));
        for (int i = 0; i < faceCount; ++i) {
            const int root = findRoot(i);
            const Vec3& normal = weighted[static_cast<size_t>(faces[static_cast<size_t>(i)])];
            sums[static_cast<size_t>(root)].x += normal.x;
            sums[static_cast<size_t>(root)].y += normal.y;
            sums[static_cast<size_t>(root)].z += normal.z;
        }
        for (int i = 0; i < faceCount; ++i) {
            const int root = findRoot(i);
            const Vec3& sum = sums[static_cast<size_t>(root)];
            const float lengthSquared =
                sum.x * sum.x + sum.y * sum.y + sum.z * sum.z;
            if (lengthSquared <= 1.0e-20f) {
                continue;
            }
            const float inverseLength = 1.0f / std::sqrt(lengthSquared);
            const Vec3 normal{sum.x * inverseLength, sum.y * inverseLength,
                              sum.z * inverseLength};
            const int face = faces[static_cast<size_t>(i)];
            const std::vector<uint32_t>& polygon = mesh.polygons[static_cast<size_t>(face)];
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                if (polygon[corner] == v) {
                    result[static_cast<size_t>(face)][corner] = normal;
                }
            }
        }
    }
    for (size_t p = 0; p < polygonCount; ++p) {
        if (!valid[p]) {
            continue;
        }
        for (size_t corner = 0; corner < result[p].size(); ++corner) {
            Vec3& normal = result[p][corner];
            if (normal.x * normal.x + normal.y * normal.y + normal.z * normal.z <=
                1.0e-20f) {
                normal = unit[p];
            }
        }
    }
    return result;
}

std::vector<uint32_t> SceneMeshTriangles(const SceneMesh& mesh) {
    std::vector<uint32_t> triangles;
    size_t corners = 0;
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (polygon.size() >= 3) {
            corners += polygon.size();
        }
    }
    triangles.reserve(corners * 3);
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        const std::vector<uint32_t> fan = SceneMeshTriangulatePolygon(mesh.vertices, polygon);
        triangles.insert(triangles.end(), fan.begin(), fan.end());
    }
    return triangles;
}

size_t SceneMeshValidTriangleCount(const SceneMesh& mesh) {
    return SceneMeshTriangles(mesh).size() / 3;
}

std::vector<SceneMeshEdge> SceneMeshEdges(const SceneMesh& mesh) {
    return CollectMeshEdges(mesh, false);
}

size_t SceneMeshBoundaryEdgeCount(const SceneMesh& mesh) {
    return CollectMeshEdges(mesh, true).size();
}
