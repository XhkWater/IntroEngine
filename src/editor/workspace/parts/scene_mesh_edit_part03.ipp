void MeshEditClearSolidRows(std::vector<float>& depths, std::vector<Color>& colors,
                            std::vector<uint32_t>& surfaceIds, std::vector<uint8_t>& frontFaces,
                            int width, int yBegin, int yEnd, bool trackShadows) {
    const size_t rowBegin = static_cast<size_t>(yBegin) * static_cast<size_t>(width);
    const size_t rowEnd = static_cast<size_t>(yEnd) * static_cast<size_t>(width);
    std::fill(depths.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              depths.begin() + static_cast<std::ptrdiff_t>(rowEnd),
              std::numeric_limits<float>::infinity());
    std::fill(colors.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              colors.begin() + static_cast<std::ptrdiff_t>(rowEnd), Color{0, 0, 0, 0});
    std::fill(frontFaces.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              frontFaces.begin() + static_cast<std::ptrdiff_t>(rowEnd),
              static_cast<uint8_t>(0));
    std::fill(surfaceIds.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              surfaceIds.begin() + static_cast<std::ptrdiff_t>(rowEnd), 0xFFFFFFFFu);
}

void MeshEditRasterizeSolidTriangles(std::vector<float>& depths, std::vector<Color>& colors,
                                     std::vector<uint32_t>& surfaceIds,
                                     std::vector<uint8_t>& frontFaces,
                                     std::vector<Vec3>& worldPositions,
                                     std::vector<Color>& albedos, Vec3* normals, int width,
                                     int height,
                                     const std::vector<MeshEditSolidTriangle>& triangles,
                                     bool trackShadows, bool parallel,
                                     const MeshSmoothRasterContext* smoothContext) {
    if (width <= 0 || height <= 0) {
        return;
    }
    const size_t cells = static_cast<size_t>(width) * static_cast<size_t>(height);
    depths.resize(cells);
    colors.resize(cells);
    frontFaces.resize(cells);
    surfaceIds.resize(cells);
    albedos.resize(cells);
    if (trackShadows) {
        worldPositions.resize(cells);
    }
    const auto rasterRows = [&](int yBegin, int yEnd) {
        for (int iy = yBegin; iy < yEnd; ++iy) {
            for (const MeshEditSolidTriangle& tri : triangles) {
                if (iy < tri.minY || iy > tri.maxY) {
                    continue;
                }
                if (trackShadows) {
                    MeshEditRasterizeSolidRow<true>(
                        tri, iy, width, depths.data(), colors.data(), surfaceIds.data(),
                        frontFaces.data(), worldPositions.data(), albedos.data(), normals,
                        smoothContext);
                } else {
                    MeshEditRasterizeSolidRow<false>(
                        tri, iy, width, depths.data(), colors.data(), surfaceIds.data(),
                        frontFaces.data(), nullptr, albedos.data(), normals, smoothContext);
                }
            }
        }
    };
    if (!parallel) {
        MeshEditClearSolidRows(depths, colors, surfaceIds, frontFaces, width, 0, height,
                               trackShadows);
        rasterRows(0, height);
        return;
    }
    // Dynamic row chunks keep every worker busy even when one part of the
    // viewport is covered by far more overlapping faces than another.
    constexpr int kRowsPerChunk = 8;
    std::atomic<int> nextRow{0};
    const auto worker = [&]() {
        for (;;) {
            const int yBegin = nextRow.fetch_add(kRowsPerChunk, std::memory_order_relaxed);
            if (yBegin >= height) {
                return;
            }
            const int yEnd = std::min(height, yBegin + kRowsPerChunk);
            MeshEditClearSolidRows(depths, colors, surfaceIds, frontFaces, width, yBegin, yEnd,
                                   trackShadows);
            rasterRows(yBegin, yEnd);
        }
    };
    GlobalSceneWorkerPool().Run(worker);
}

// Which polygons touch each edge / vertex of the edited mesh. The depth map
// uses it to ignore an element's own incident faces while still testing
// against every other surface.
struct MeshEditIncidence {
    std::vector<std::vector<int>> polygonsByEdge;
    std::vector<std::vector<int>> polygonsByVertex;
    // Every polygon containing either endpoint of an edge. These are ignored
    // only for coincident-depth ownership at silhouette slivers, never for a
    // face that is genuinely in front of the edge.
    std::vector<std::vector<int>> polygonsTouchingEdgeEnds;
};

MeshEditIncidence BuildMeshEditIncidence(const SceneMesh& mesh) {
    MeshEditIncidence incidence;
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
    incidence.polygonsByEdge.resize(edges.size());
    incidence.polygonsByVertex.resize(mesh.vertices.size());
    incidence.polygonsTouchingEdgeEnds.resize(edges.size());
    std::unordered_map<uint64_t, int> edgeLookup;
    edgeLookup.reserve(edges.size() * 2);
    for (size_t i = 0; i < edges.size(); ++i) {
        const uint64_t key = (static_cast<uint64_t>(edges[i].a) << 32) | edges[i].b;
        edgeLookup.emplace(key, static_cast<int>(i));
    }
    for (size_t p = 0; p < mesh.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = mesh.polygons[p];
        if (polygon.size() < 3) {
            continue;
        }
        bool valid = true;
        for (uint32_t corner : polygon) {
            if (corner >= mesh.vertices.size()) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            continue;
        }
        for (size_t i = 0; i < polygon.size(); ++i) {
            const uint32_t a = polygon[i];
            const uint32_t b = polygon[(i + 1) % polygon.size()];
            incidence.polygonsByVertex[a].push_back(static_cast<int>(p));
            const uint32_t low = std::min(a, b);
            const uint32_t high = std::max(a, b);
            const auto found =
                edgeLookup.find((static_cast<uint64_t>(low) << 32) | high);
            if (low != high && found != edgeLookup.end()) {
                incidence.polygonsByEdge[static_cast<size_t>(found->second)].push_back(
                    static_cast<int>(p));
            }
        }
    }
    for (size_t i = 0; i < edges.size(); ++i) {
        std::vector<int>& touching = incidence.polygonsTouchingEdgeEnds[i];
        if (edges[i].a < incidence.polygonsByVertex.size()) {
            touching.insert(touching.end(), incidence.polygonsByVertex[edges[i].a].begin(),
                            incidence.polygonsByVertex[edges[i].a].end());
        }
        if (edges[i].b < incidence.polygonsByVertex.size()) {
            touching.insert(touching.end(), incidence.polygonsByVertex[edges[i].b].begin(),
                            incidence.polygonsByVertex[edges[i].b].end());
        }
        std::sort(touching.begin(), touching.end());
        touching.erase(std::unique(touching.begin(), touching.end()), touching.end());
    }
    return incidence;
}

uint64_t MeshEditObjectKey(int objectId) {
    return static_cast<uint64_t>(static_cast<uint32_t>(objectId)) << 32;
}

// Owner renderer of every polygon, derived once per object from the face lists
// stored inside the renderers. Unlisted polygons fall back to the first.
std::vector<int> BuildFaceRendererOwners(const SceneObject& object) {
    if (!object.mesh.has_value() || object.meshRenderers.empty()) {
        return {};
    }
    const size_t polygonCount = object.mesh->polygons.size();
    std::vector<int> owners(polygonCount, 0);
    std::vector<bool> claimed(polygonCount, false);
    for (size_t r = 0; r < object.meshRenderers.size(); ++r) {
        for (uint32_t face : object.meshRenderers[r].faces) {
            if (face < polygonCount && !claimed[face]) {
                claimed[face] = true;
                owners[face] = static_cast<int>(r);
            }
        }
    }
    return owners;
}

void BuildMeshEditDepthMapInto(MeshEditDepthMap& map, const SceneDocument& doc,
                               int editObjectId, const SceneViewState& view, const Rect& body,
                               float cell) {
    map.Reset(body, cell);
    if (map.width <= 0 || map.height <= 0) {
        return;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(view, body);
    for (const SceneObject& object : doc.Objects()) {
        if (!object.mesh.has_value()) {
            continue;
        }
        const bool editing = editObjectId >= 0 && editObjectId == object.id;
        const bool rendered = SceneObjectHasEnabledMeshRenderer(object);
        if (!editing && !rendered) {
            continue;
        }
        const SceneMesh& mesh = *object.mesh;
        const Mat4 world = doc.WorldMatrix(object.id);
        const float determinantSign = MeshDet3(world) < 0.0f ? -1.0f : 1.0f;
        for (size_t p = 0; p < mesh.polygons.size(); ++p) {
            // Each polygon is rasterised separately so its pixels carry the
            // owning face id for the incidence-aware occlusion test and for
            // visible-only Edit Mode face fills.
            const std::vector<uint32_t>& polygon = mesh.polygons[p];
            if (polygon.size() < 3) {
                continue;
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= mesh.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }
            // Surfaces are two-sided, exactly like the shaded renderer: an
            // open mesh still draws the inside of its remaining faces. Every
            // face therefore contributes to the depth map (nearest surface
            // wins), and the map owns exactly the pixels each face draws.
            const std::vector<uint32_t> triangles =
                SceneMeshTriangulatePolygon(mesh.vertices, polygon);
            if (triangles.empty()) {
                continue;
            }
            // Geometric facing of the whole polygon, matching the shaded
            // surface. At an equal depth the exterior side owns the pixel, so
            // the hidden reverse side of a dent or folded face cannot steal it.
            Vec3 rawNormal{};
            Vec3 centroid{};
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                const Vec3 a = MeshTransformPoint(world, mesh.vertices[polygon[corner]]);
                const Vec3 b =
                    MeshTransformPoint(world, mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
                rawNormal.x += (a.y - b.y) * (a.z + b.z);
                rawNormal.y += (a.z - b.z) * (a.x + b.x);
                rawNormal.z += (a.x - b.x) * (a.y + b.y);
                centroid = MeshAdd(centroid, a);
            }
            const Vec3 outwardNormal = MeshNormalize(MeshScale(rawNormal, determinantSign));
            centroid = MeshScale(centroid, 1.0f / static_cast<float>(polygon.size()));
            const Vec3 viewDirection =
                camera.perspective ? MeshNormalize(MeshSub(camera.eye, centroid))
                                   : MeshScale(camera.forward, -1.0f);
            const bool frontFacing = MeshDot(outwardNormal, viewDirection) > 0.0001f;
            const uint64_t ownerKey = MeshEditObjectKey(object.id) | static_cast<uint32_t>(p);
            for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                const Vec3 wa = MeshTransformPoint(world, mesh.vertices[triangles[t]]);
                const Vec3 wb = MeshTransformPoint(world, mesh.vertices[triangles[t + 1]]);
                const Vec3 wc = MeshTransformPoint(world, mesh.vertices[triangles[t + 2]]);
                SceneClippedVertex clipped[4];
                const int count = SceneClipTriangleNear(camera, wa, wb, wc, clipped);
                for (int k = 1; k + 1 < count; ++k) {
                    const SceneClippedVertex& a = clipped[0];
                    const SceneClippedVertex& b = clipped[k];
                    const SceneClippedVertex& c = clipped[k + 1];
                    MeshEditRasterizeDepth(map, MeshProjectCamera(camera, a.camera),
                                           MeshProjectCamera(camera, b.camera),
                                           MeshProjectCamera(camera, c.camera), a.camera.z,
                                           b.camera.z, c.camera.z, camera.perspective, ownerKey,
                                           frontFacing);
                }
            }
        }
    }
}

bool MeshEditProjectSegment(const MeshEditCamera& camera, const Vec3& a, const Vec3& b,
                            Vec2& outA, Vec2& outB, float& depthA, float& depthB) {
    Vec3 ca = MeshToCamera(camera, a);
    Vec3 cb = MeshToCamera(camera, b);
    if (camera.perspective) {
        if (ca.z < kSceneNearPlane && cb.z < kSceneNearPlane) {
            return false;
        }
        if (ca.z < kSceneNearPlane) {
            const float t = (kSceneNearPlane - ca.z) / (cb.z - ca.z);
            ca = MeshAdd(ca, MeshScale(MeshSub(cb, ca), t));
        }
        if (cb.z < kSceneNearPlane) {
            const float t = (kSceneNearPlane - cb.z) / (ca.z - cb.z);
            cb = MeshAdd(cb, MeshScale(MeshSub(ca, cb), t));
        }
    }
    outA = MeshProjectCamera(camera, ca);
    outB = MeshProjectCamera(camera, cb);
    depthA = ca.z;
    depthB = cb.z;
    return true;
}

float MeshEditDepthAlong(float depthA, float depthB, float t, bool perspective) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (perspective) {
        const float inverse = (1.0f - t) / depthA + t / depthB;
        return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
    }
    return depthA + (depthB - depthA) * t;
}

// Returns the screen-space parameter ranges [t0, t1] along a -> b where the
// segment is in front of every rendered surface.
std::vector<std::pair<float, float>> MeshEditVisibleSpans(
    const MeshEditDepthMap& map, const MeshEditCamera& camera, const Vec2& a, const Vec2& b,
    float depthA, float depthB, uint64_t ignoredObjectKey,
    const std::vector<int>& ignoredPolygons,
    const std::vector<int>& coincidentIgnoredPolygons) {
    std::vector<std::pair<float, float>> spans;
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    const float step = std::max(0.75f, map.cell * 0.5f);
    const int samples = std::max(1, static_cast<int>(std::ceil(length / step)));
    const float radius = map.cell;
    bool inSpan = false;
    int spanStart = 0;
    for (int i = 0; i <= samples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(samples);
        const Vec2 p{a.x + dx * t, a.y + dy * t};
        const float z = MeshEditDepthAlong(depthA, depthB, t, camera.perspective);
        const bool visible = !map.Occluded(p.x, p.y, z, radius, ignoredObjectKey,
                                           &ignoredPolygons, &coincidentIgnoredPolygons);
        if (visible && !inSpan) {
            inSpan = true;
            spanStart = i;
        } else if (!visible && inSpan) {
            inSpan = false;
            const float t0 = static_cast<float>(spanStart) / static_cast<float>(samples);
            const float t1 = static_cast<float>(i - 1) / static_cast<float>(samples);
            spans.emplace_back(t0, t1);
        }
    }
    if (inSpan) {
        const float t0 = static_cast<float>(spanStart) / static_cast<float>(samples);
        spans.emplace_back(t0, 1.0f);
    }
    return spans;
}

struct MeshEditVertexView {
    std::vector<Vec2> screen;
    std::vector<float> depth;
    std::vector<bool> projected;
    // Surface visibility plus occlusion by a nearer vertex marker.
    std::vector<bool> visible;
};

MeshEditVertexView BuildMeshEditVertexView(const SceneMesh& mesh, const Mat4& world,
                                           const MeshEditCamera& camera,
                                           const MeshEditDepthMap& map,
                                           float closerVertexRadius,
                                           const MeshEditIncidence& incidence,
                                           uint64_t objectKey) {
    MeshEditVertexView view;
    const size_t count = mesh.vertices.size();
    view.screen.resize(count);
    view.depth.assign(count, 0.0f);
    view.projected.assign(count, false);
    view.visible.assign(count, false);
    for (size_t i = 0; i < count; ++i) {
        const Vec3 position = MeshTransformPoint(world, mesh.vertices[i]);
        float depth = 0.0f;
        if (!MeshProjectWorld(camera, position, view.screen[i], &depth)) {
            continue;
        }
        view.projected[i] = true;
        view.depth[i] = depth;
        // A vertex sitting on a visible surface shares that surface's depth;
        // one behind the surface is rejected by the depth comparison.
        view.visible[i] =
            !map.Occluded(view.screen[i].x, view.screen[i].y, depth, map.cell, objectKey,
                          &incidence.polygonsByVertex[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        if (!view.visible[i]) {
            continue;
        }
        for (size_t j = 0; j < count; ++j) {
            if (j == i || !view.visible[j]) {
                continue;
            }
            if (view.depth[j] >= view.depth[i] - MeshEditDepthBias(view.depth[i])) {
                continue;
            }
            const float dx = view.screen[i].x - view.screen[j].x;
            const float dy = view.screen[i].y - view.screen[j].y;
            if (dx * dx + dy * dy <= closerVertexRadius * closerVertexRadius) {
                view.visible[i] = false;
                break;
            }
        }
    }
    return view;
}

float MeshEditTriangleDepthAt(const Vec2& a, const Vec2& b, const Vec2& c, float za,
                              float zb, float zc, const Vec2& p, bool perspective) {
    const float area = MeshEditScreenEdge(a, b, c);
    if (std::fabs(area) < 1.0e-6f) {
        return std::numeric_limits<float>::max();
    }
    float w0 = MeshEditScreenEdge(b, c, p) / area;
    float w1 = MeshEditScreenEdge(c, a, p) / area;
    float w2 = MeshEditScreenEdge(a, b, p) / area;
    w0 = std::max(w0, 0.0f);
    w1 = std::max(w1, 0.0f);
    w2 = std::max(w2, 0.0f);
    if (perspective) {
        const float inverse = w0 / za + w1 / zb + w2 / zc;
        return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
    }
    return w0 * za + w1 * zb + w2 * zc;
}

size_t EditElementCount(const SceneMesh& mesh, SceneMeshSelectMode mode) {
    switch (mode) {
    case SceneMeshSelectMode::Vertex:
        return mesh.vertices.size();
    case SceneMeshSelectMode::Edge:
        return SceneMeshEdges(mesh).size();
    case SceneMeshSelectMode::Face:
        return mesh.polygons.size();
    }
    return 0;
}

const char* SelectModeName(SceneMeshSelectMode mode) {
    switch (mode) {
    case SceneMeshSelectMode::Vertex:
        return "顶点";
    case SceneMeshSelectMode::Edge:
        return "边";
    case SceneMeshSelectMode::Face:
        return "面";
    }
    return "顶点";
}

// ---------------------------------------------------------------------------
// Blender-style Extrude Region
//
// Face selection duplicates the selected polygon region along its averaged
// normal and builds side walls on the region boundary. Edges extrude into
// quads and single vertices extrude into wire edges. The original geometry
// stays in place and the newly created elements become the selection; the
// caller then runs the usual modal move (mouse, numeric input, X/Y/Z axes).
// ---------------------------------------------------------------------------

enum class MeshExtrudeKind {
    Face,
    Edge,
    Vertex,
};

struct MeshExtrudeBuild {
    bool ok = false;
    MeshExtrudeKind kind = MeshExtrudeKind::Vertex;
    int count = 0;
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
    std::set<int> selection;
    std::vector<int> movedVertices;
    Vec3 worldNormal{};
};

uint64_t MeshEdgeKey(uint32_t a, uint32_t b) {
    const uint32_t low = std::min(a, b);
    const uint32_t high = std::max(a, b);
    return (static_cast<uint64_t>(low) << 32) | high;
}

Vec3 MeshPolygonNormalLocal(const std::vector<Vec3>& vertices,
                            const std::vector<uint32_t>& polygon) {
    Vec3 normal{};
    const size_t count = polygon.size();
    for (size_t i = 0; i < count; ++i) {
        const Vec3& current = vertices[polygon[i]];
        const Vec3& next = vertices[polygon[(i + 1) % count]];
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    return normal;
}

Vec3 MeshTransformDirection(const Mat4& matrix, const Vec3& v) {
    return {matrix.m[0][0] * v.x + matrix.m[0][1] * v.y + matrix.m[0][2] * v.z,
            matrix.m[1][0] * v.x + matrix.m[1][1] * v.y + matrix.m[1][2] * v.z,
            matrix.m[2][0] * v.x + matrix.m[2][1] * v.y + matrix.m[2][2] * v.z};
}

Vec3 MeshExtrudeFallbackNormal(const Mat4& world) {
    Vec3 up = MeshNormalize(MeshTransformDirection(world, Vec3{0.0f, 0.0f, 1.0f}));
    if (MeshDot(up, up) < 0.5f) {
        up = Vec3{0.0f, 0.0f, 1.0f};
    }
    return up;
}

void MeshAssignNewPolygonToRenderer(std::vector<SceneMeshRenderer>& renderers, int rendererIndex,
                                    uint32_t polygonIndex) {
    if (renderers.empty()) {
        return;
    }
    const int index =
        std::clamp(rendererIndex, 0, static_cast<int>(renderers.size()) - 1);
    std::vector<uint32_t>& faces = renderers[static_cast<size_t>(index)].faces;
    if (std::find(faces.begin(), faces.end(), polygonIndex) == faces.end()) {
        faces.push_back(polygonIndex);
        std::sort(faces.begin(), faces.end());
    }
}

MeshExtrudeBuild BuildMeshExtrude(const SceneObject& object, SceneMeshSelectMode mode,
                                  const std::set<int>& selected, const Mat4& world) {
    MeshExtrudeBuild result;
    if (!object.mesh.has_value()) {
        return result;
    }
    const SceneMesh& old = *object.mesh;
    result.mesh = old;
    SceneMeshEnsureUVs(result.mesh);
    result.renderers = object.meshRenderers;
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    const auto ownerOf = [&owners](size_t polygon) {
        return polygon < owners.size() ? owners[polygon] : 0;
    };
    const auto finishNormal = [&](const Vec3& accumulated) {
        Vec3 normal = MeshNormalize(accumulated);
        result.worldNormal =
            MeshDot(normal, normal) < 0.5f ? MeshExtrudeFallbackNormal(world) : normal;
    };

    if (mode == SceneMeshSelectMode::Face) {
        std::vector<size_t> faces;
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < old.polygons.size() &&
                old.polygons[static_cast<size_t>(index)].size() >= 3) {
                faces.push_back(static_cast<size_t>(index));
            }
        }
        if (faces.empty()) {
            return result;
        }
        std::unordered_map<uint32_t, uint32_t> duplicate;
        std::vector<uint32_t> newVertices;
        Vec3 normal{};
        for (size_t p : faces) {
            const std::vector<uint32_t>& polygon = old.polygons[p];
            normal = MeshAdd(
                normal, MeshTransformDirection(world, MeshPolygonNormalLocal(old.vertices,
                                                                            polygon)));
            for (uint32_t corner : polygon) {
                if (corner >= old.vertices.size() || duplicate.count(corner) > 0) {
                    continue;
                }
                const uint32_t created = static_cast<uint32_t>(result.mesh.vertices.size());
                duplicate.emplace(corner, created);
                result.mesh.vertices.push_back(old.vertices[corner]);
                newVertices.push_back(created);
            }
        }
        finishNormal(normal);
        // Count how many selected polygons use each border edge. An edge used
        // once is on the region boundary (or the open border of the mesh) and
        // receives a side wall; an edge shared by two selected polygons is an
        // interior hinge and stays welded.
        std::unordered_map<uint64_t, int> edgeUse;
        for (size_t p : faces) {
            const std::vector<uint32_t>& polygon = old.polygons[p];
            for (size_t i = 0; i < polygon.size(); ++i) {
                ++edgeUse[MeshEdgeKey(polygon[i], polygon[(i + 1) % polygon.size()])];
            }
        }
        size_t boundaryEdges = 0;
        for (const auto& entry : edgeUse) {
            if (entry.second == 1) {
                ++boundaryEdges;
            }
        }
        std::vector<size_t> newFaceIndices;
        if (boundaryEdges == 0) {
            // A closed shell (the whole cube, for example) has no border to
            // grow walls from: the original faces stay as the base shell and
            // the duplicated faces form the new extruded shell.
            for (size_t p : faces) {
                std::vector<uint32_t> polygon;
                polygon.reserve(old.polygons[p].size());
                for (uint32_t corner : old.polygons[p]) {
                    polygon.push_back(duplicate[corner]);
                }
                const size_t appended = result.mesh.polygons.size();
                result.mesh.polygons.push_back(std::move(polygon));
                result.mesh.polygonUVs.push_back(result.mesh.polygonUVs[p]);
                MeshAssignNewPolygonToRenderer(result.renderers, ownerOf(p),
                                               static_cast<uint32_t>(appended));
                newFaceIndices.push_back(appended);
            }
        } else {
            // The extruded copy takes over the selected face slots so face
            // materials / renderer assignments follow the moving region.
            for (size_t p : faces) {
                std::vector<uint32_t>& polygon = result.mesh.polygons[p];
                for (uint32_t& corner : polygon) {
                    corner = duplicate[corner];
                }
                newFaceIndices.push_back(p);
            }
            for (size_t p : faces) {
                const std::vector<uint32_t>& polygon = old.polygons[p];
                const int owner = ownerOf(p);
                for (size_t i = 0; i < polygon.size(); ++i) {
                    const uint32_t a = polygon[i];
                    const uint32_t b = polygon[(i + 1) % polygon.size()];
                    if (a >= old.vertices.size() || b >= old.vertices.size() ||
                        edgeUse[MeshEdgeKey(a, b)] != 1) {
                        continue;
                    }
                    // Winding matches the source polygon, so the wall faces
                    // outward exactly like Blender's extruded side quads.
                    std::vector<uint32_t> wall{a, b, duplicate[b], duplicate[a]};
                    const uint32_t appended =
                        static_cast<uint32_t>(result.mesh.polygons.size());
                    const std::vector<uint32_t> wallCopy = wall;
                    result.mesh.polygons.push_back(std::move(wall));
                    result.mesh.polygonUVs.push_back(
                        SceneMeshDefaultFaceUVs(result.mesh.vertices, wallCopy));
                    MeshAssignNewPolygonToRenderer(result.renderers, owner, appended);
                }
            }
        }
        result.movedVertices.assign(newVertices.begin(), newVertices.end());
        if (mode == SceneMeshSelectMode::Vertex) {
            for (uint32_t vertex : newVertices) {
                result.selection.insert(static_cast<int>(vertex));
            }
        } else {
            for (size_t index : newFaceIndices) {
                result.selection.insert(static_cast<int>(index));
            }
        }
        result.kind = MeshExtrudeKind::Face;
        result.count = static_cast<int>(faces.size());
        result.ok = true;
        return result;
    }

    if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(old);
        std::vector<size_t> chosen;
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                chosen.push_back(static_cast<size_t>(index));
            }
        }
        if (chosen.empty()) {
            return result;
        }
        std::unordered_map<uint32_t, uint32_t> duplicate;
        auto duplicateVertex = [&](uint32_t vertex) {
            const auto found = duplicate.find(vertex);
            if (found != duplicate.end()) {
                return found->second;
            }
            const uint32_t created = static_cast<uint32_t>(result.mesh.vertices.size());
            duplicate.emplace(vertex, created);
            result.mesh.vertices.push_back(old.vertices[vertex]);
            return created;
        };
        Vec3 normal{};
        std::vector<std::pair<uint32_t, uint32_t>> topEdges;
        for (size_t edgeIndex : chosen) {
            const SceneMeshEdge& edge = edges[edgeIndex];
            if (edge.a >= old.vertices.size() || edge.b >= old.vertices.size()) {
                continue;
            }
            // Recover the direction the adjacent polygon walks along this
            // edge so the new quad inherits its outward winding.
            uint32_t a = edge.a;
            uint32_t b = edge.b;
            int owner = 0;
            int orientedPolygon = -1;
            for (size_t p = 0; p < old.polygons.size() && orientedPolygon < 0; ++p) {
                const std::vector<uint32_t>& polygon = old.polygons[p];
                if (polygon.size() < 3) {
                    continue;
                }
                for (size_t i = 0; i < polygon.size(); ++i) {
                    const uint32_t x = polygon[i];
                    const uint32_t y = polygon[(i + 1) % polygon.size()];
                    if ((x == edge.a && y == edge.b) || (x == edge.b && y == edge.a)) {
                        a = x;
                        b = y;
                        owner = ownerOf(p);
                        orientedPolygon = static_cast<int>(p);
                        break;
                    }
                }
            }
            if (orientedPolygon >= 0) {
                normal = MeshAdd(
                    normal, MeshTransformDirection(
                                world, MeshPolygonNormalLocal(
                                           old.vertices,
                                           old.polygons[static_cast<size_t>(orientedPolygon)])));
            }
            const uint32_t newA = duplicateVertex(a);
            const uint32_t newB = duplicateVertex(b);
            std::vector<uint32_t> quad{a, b, newB, newA};
            const uint32_t appended = static_cast<uint32_t>(result.mesh.polygons.size());
            const std::vector<uint32_t> quadCopy = quad;
            result.mesh.polygons.push_back(std::move(quad));
            result.mesh.polygonUVs.push_back(
                SceneMeshDefaultFaceUVs(result.mesh.vertices, quadCopy));
            MeshAssignNewPolygonToRenderer(result.renderers, owner, appended);
            topEdges.emplace_back(newA, newB);
        }
        if (topEdges.empty()) {
            return result;
        }
        finishNormal(normal);
        const std::vector<SceneMeshEdge> grown = SceneMeshEdges(result.mesh);
        for (const auto& top : topEdges) {
            const uint64_t key = MeshEdgeKey(top.first, top.second);
            for (size_t i = 0; i < grown.size(); ++i) {
                if (MeshEdgeKey(grown[i].a, grown[i].b) == key) {
                    result.selection.insert(static_cast<int>(i));
                    break;
                }
            }
        }
        for (const auto& entry : duplicate) {
            result.movedVertices.push_back(static_cast<int>(entry.second));
        }
        std::sort(result.movedVertices.begin(), result.movedVertices.end());
        result.kind = MeshExtrudeKind::Edge;
        result.count = static_cast<int>(topEdges.size());
        result.ok = !result.movedVertices.empty();
        return result;
    }

    // Vertex select: a complete face whose every corner is selected extrudes
    // as a solid face region (Blender flushes such a selection to the region).
    std::vector<size_t> completeFaces;
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        if (polygon.size() < 3) {
            continue;
        }
        bool all = true;
        for (uint32_t corner : polygon) {
            if (corner >= old.vertices.size() || selected.count(static_cast<int>(corner)) == 0) {
                all = false;
                break;
            }
        }
        if (all) {
            completeFaces.push_back(p);
        }
    }
    if (!completeFaces.empty()) {
        std::set<int> faceSelection;
        for (size_t p : completeFaces) {
            faceSelection.insert(static_cast<int>(p));
        }
        MeshExtrudeBuild faceResult =
            BuildMeshExtrude(object, SceneMeshSelectMode::Face, faceSelection, world);
        if (faceResult.ok) {
            // Back in Vertex select the freshly extruded corners stay selected.
            faceResult.selection.clear();
            for (int vertex : faceResult.movedVertices) {
                faceResult.selection.insert(vertex);
            }
        }
        return faceResult;
    }

    // Partial selections extrude as wire geometry: each selected vertex is
    // duplicated and joined to its original, and edges between two selected
    // vertices are duplicated as well.
    std::vector<uint32_t> selectedVertices;
    for (int index : selected) {
        if (index >= 0 && static_cast<size_t>(index) < old.vertices.size()) {
            selectedVertices.push_back(static_cast<uint32_t>(index));
        }
    }
    if (selectedVertices.empty()) {
        return result;
    }
    std::unordered_map<uint32_t, uint32_t> duplicate;
    Vec3 normal{};
    for (uint32_t vertex : selectedVertices) {
        const uint32_t created = static_cast<uint32_t>(result.mesh.vertices.size());
        duplicate.emplace(vertex, created);
        result.mesh.vertices.push_back(old.vertices[vertex]);
        result.movedVertices.push_back(static_cast<int>(created));
    }
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        if (polygon.size() < 3) {
            continue;
        }
        bool touches = false;
        for (uint32_t corner : polygon) {
            if (duplicate.count(corner) > 0) {
                touches = true;
                break;
            }
        }
        if (touches) {
            normal = MeshAdd(
                normal, MeshTransformDirection(world, MeshPolygonNormalLocal(old.vertices,
                                                                            polygon)));
        }
    }
    finishNormal(normal);
    for (uint32_t vertex : selectedVertices) {
        const uint32_t created = duplicate[vertex];
        result.mesh.wireEdges.push_back({std::min(vertex, created), std::max(vertex, created)});
    }
    for (const SceneMeshEdge& edge : SceneMeshEdges(old)) {
        const auto a = duplicate.find(edge.a);
        const auto b = duplicate.find(edge.b);
        if (a == duplicate.end() || b == duplicate.end() || a->second == b->second) {
            continue;
        }
        result.mesh.wireEdges.push_back(
            {std::min(a->second, b->second), std::max(a->second, b->second)});
    }
    for (uint32_t vertex : selectedVertices) {
        result.selection.insert(static_cast<int>(duplicate[vertex]));
    }
    result.kind = MeshExtrudeKind::Vertex;
    result.count = static_cast<int>(selectedVertices.size());
    result.ok = true;
    return result;
}

// ---------------------------------------------------------------------------
// Blender-style Subdivide
//
// The chosen edges are split into cuts + 1 segments. Unselected faces that
// share a split edge receive the new boundary vertices as n-gons, so the mesh
// stays watertight; fully split quads become a grid, triangles a barycentric
// grid, and larger n-gons a fan around their centre. Positions and UVs are
// interpolated linearly, renderer ownership is inherited from the source face,
// and the caller chooses which resulting elements stay selected.
// ---------------------------------------------------------------------------

struct MeshSubdivideBuild {
    bool ok = false;
    int cuts = 0;
    int splitEdgeCount = 0;
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
    std::set<int> selection;
};

MeshSubdivideBuild BuildMeshSubdivide(const SceneObject& object, SceneMeshSelectMode mode,
                                      const std::set<int>& selected, int requestedCuts) {
    MeshSubdivideBuild result;
    if (!object.mesh.has_value()) {
        return result;
    }
    const int cuts = std::max(requestedCuts, kSceneMeshSubdivideMinCuts);
    const int segments = cuts + 1;
    SceneMesh old = *object.mesh;
    SceneMeshEnsureUVs(old);
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    const auto ownerOf = [&owners](size_t polygon) {
        return polygon < owners.size() ? owners[polygon] : 0;
    };
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(old);

    std::set<uint64_t> selectedEdges;
    std::set<uint32_t> selectedVertices;
    std::set<size_t> selectedFaces;
    const auto addEdge = [&selectedEdges](uint32_t a, uint32_t b, size_t vertexCount) {
        if (a != b && a < vertexCount && b < vertexCount) {
            selectedEdges.insert(MeshEdgeKey(a, b));
        }
    };
    if (mode == SceneMeshSelectMode::Edge) {
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                const SceneMeshEdge& edge = edges[static_cast<size_t>(index)];
                addEdge(edge.a, edge.b, old.vertices.size());
            }
        }
    } else if (mode == SceneMeshSelectMode::Face) {
        for (int index : selected) {
            if (index < 0 || static_cast<size_t>(index) >= old.polygons.size()) {
                continue;
            }
            const std::vector<uint32_t>& polygon = old.polygons[static_cast<size_t>(index)];
            if (polygon.size() < 3) {
                continue;
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= old.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }
            for (size_t i = 0; i < polygon.size(); ++i) {
                addEdge(polygon[i], polygon[(i + 1) % polygon.size()], old.vertices.size());
            }
            selectedFaces.insert(static_cast<size_t>(index));
        }
    } else {
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < old.vertices.size()) {
                selectedVertices.insert(static_cast<uint32_t>(index));
            }
        }
        // Vertex select flushes to an edge only when both endpoints are
        // selected, matching selection conversion and Blender's edit mesh.
        for (const SceneMeshEdge& edge : edges) {
            if (selectedVertices.count(edge.a) > 0 && selectedVertices.count(edge.b) > 0) {
                addEdge(edge.a, edge.b, old.vertices.size());
            }
        }
    }
    if (selectedEdges.empty()) {
        return result;
    }

    SceneMesh next;
    next.smoothShading = old.smoothShading;
    next.vertices = old.vertices;

    // Every selected edge starts with the requested CUTS interior stations.
    // Later a full face with uneven boundary chains may add extra stations on
    // its sparser chains so its quad / triangle grid conforms; those stations
    // live in the same per-edge list, so neighbouring faces pick them up too.
    struct EdgeStation {
        float t = 0.0f; // along the edge from its lower vertex index to the higher one
        uint32_t vertex = 0;
    };
    std::map<uint64_t, std::vector<EdgeStation>> stationsByEdge;
    for (uint64_t key : selectedEdges) {
        const uint32_t low = static_cast<uint32_t>(key >> 32);
        const uint32_t high = static_cast<uint32_t>(key & 0xFFFFFFFFu);
        std::vector<EdgeStation> stations;
        stations.reserve(static_cast<size_t>(cuts));
        for (int k = 1; k <= cuts; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(segments);
            const Vec3 position =
                MeshAdd(MeshScale(old.vertices[low], 1.0f - t),
                        MeshScale(old.vertices[high], t));
            const uint32_t vertex = static_cast<uint32_t>(next.vertices.size());
            next.vertices.push_back(position);
            stations.push_back({t, vertex});
        }
        stationsByEdge.emplace(key, std::move(stations));
    }
    const auto vectorLength = [](const Vec3& v) { return std::sqrt(MeshDot(v, v)); };
    const auto lerpUV = [](const Vec2& a, const Vec2& b, float t) {
        return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
    };
    const auto faceUV = [&old](size_t p, size_t corner) {
        if (p < old.polygonUVs.size() && corner < old.polygonUVs[p].size()) {
            return old.polygonUVs[p][corner];
        }
        return Vec2{};
    };
    const auto addInteriorVertex = [&next](const Vec3& position, const Vec2&) {
        const uint32_t index = static_cast<uint32_t>(next.vertices.size());
        next.vertices.push_back(position);
        return index;
    };

    std::vector<std::vector<uint32_t>> oldToNewFaces(old.polygons.size());
    std::vector<int> newFaceOwners;
    const auto appendFace = [&](std::vector<uint32_t> polygon, std::vector<Vec2> uvs,
                                size_t source) {
        const uint32_t index = static_cast<uint32_t>(next.polygons.size());
        next.polygons.push_back(std::move(polygon));
        next.polygonUVs.push_back(std::move(uvs));
        newFaceOwners.push_back(ownerOf(source));
        oldToNewFaces[source].push_back(index);
    };

    // A chain station is one vertex along a face's boundary between two real
    // geometric corners: an old polygon vertex or a (cut / extra) station that
    // lies inside one original polygon edge.
    struct ChainStation {
        float t = 0.0f; // cumulative chord-length fraction from the chain's start corner
        uint32_t vertex = 0;
        Vec2 uv{};
    };
    struct ChainInterval {
        size_t segment = 0; // index of the old polygon edge (segment -> segment + 1)
        float local0 = 0.0f;
        float local1 = 1.0f;
    };
    struct Chain {
        std::vector<ChainStation> stations;
        std::vector<ChainInterval> intervals; // stations.size() - 1 entries
        float length = 1.0f;
    };
    struct Centre {
        Vec3 position{};
        Vec2 uv{};
        bool ok = false;
    };

    const auto buildChain = [&](size_t p, size_t startIdx, size_t endIdx) {
        Chain chain;
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        float total = 0.0f;
        {
            size_t index = startIdx;
            do {
                const size_t nextIndex = (index + 1) % n;
                total += vectorLength(
                    MeshSub(old.vertices[polygon[nextIndex]], old.vertices[polygon[index]]));
                index = nextIndex;
            } while (index != endIdx);
        }
        chain.length = total > 1.0e-12f ? total : 1.0e-12f;
        float cumulative = 0.0f;
        size_t index = startIdx;
        chain.stations.push_back({0.0f, polygon[startIdx], faceUV(p, startIdx)});
        while (index != endIdx) {
            const size_t nextIndex = (index + 1) % n;
            const uint32_t a = polygon[index];
            const uint32_t b = polygon[nextIndex];
            const float segmentLength =
                vectorLength(MeshSub(old.vertices[b], old.vertices[a]));
            const Vec2 ua = faceUV(p, index);
            const Vec2 ub = faceUV(p, nextIndex);
            float previousLocal = 0.0f;
            const auto addInterior = [&](float local, uint32_t vertex) {
                if (local <= previousLocal + 1.0e-6f || local >= 1.0f - 1.0e-6f) {
                    return;
                }
                chain.intervals.push_back({index, previousLocal, local});
                chain.stations.push_back(
                    {(cumulative + local * segmentLength) / chain.length, vertex,
                     lerpUV(ua, ub, local)});
                previousLocal = local;
            };
            if (a != b) {
                const auto found = stationsByEdge.find(MeshEdgeKey(a, b));
                if (found != stationsByEdge.end()) {
                    if (a < b) {
                        for (const EdgeStation& station : found->second) {
                            addInterior(station.t, station.vertex);
                        }
                    } else {
                        for (auto it = found->second.rbegin();
                             it != found->second.rend(); ++it) {
                            addInterior(1.0f - it->t, it->vertex);
                        }
                    }
                }
            }
            chain.intervals.push_back({index, previousLocal, 1.0f});
            cumulative += segmentLength;
            chain.stations.push_back(
                {cumulative / chain.length, b, ub});
            index = nextIndex;
        }
        return chain;
    };

    // A vertex whose adjacent edges continue in the same direction is not a
    // real corner. A quad that had one side subdivided into many points is
    // still a quad; treating those extra points as corners is what used to
    // fan the face into thin sliver polygons.
    const auto isCollinearCorner = [&](const std::vector<uint32_t>& polygon, size_t i) {
        const size_t n = polygon.size();
        const Vec3& point = old.vertices[polygon[i]];
        const Vec3& before = old.vertices[polygon[(i + n - 1) % n]];
        const Vec3& after = old.vertices[polygon[(i + 1) % n]];
        const Vec3 incoming = MeshSub(point, before);
        const Vec3 outgoing = MeshSub(after, point);
        const float inLength = vectorLength(incoming);
        const float outLength = vectorLength(outgoing);
        if (inLength <= 1.0e-7f || outLength <= 1.0e-7f) {
            return true;
        }
        const float crossLength = vectorLength(MeshCross(incoming, outgoing));
        return crossLength <= 1.0e-5f * inLength * outLength &&
               MeshDot(incoming, outgoing) > 0.0f;
    };

    const auto splitLongestInterval = [&](Chain& chain, size_t p) {
        size_t best = chain.intervals.size();
        float bestWidth = 0.0f;
        for (size_t i = 0; i < chain.intervals.size() && i + 1 < chain.stations.size(); ++i) {
            const ChainInterval& interval = chain.intervals[i];
            if (interval.local1 - interval.local0 <= 1.0e-6f) {
                continue;
            }
            const size_t n = old.polygons[p].size();
            if (old.polygons[p][interval.segment] ==
                old.polygons[p][(interval.segment + 1) % n]) {
                continue;
            }
            const float width = chain.stations[i + 1].t - chain.stations[i].t;
            if (width > bestWidth + 1.0e-12f) {
                bestWidth = width;
                best = i;
            }
        }
        if (best >= chain.intervals.size()) {
            return false;
        }
        const ChainInterval interval = chain.intervals[best];
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        const uint32_t a = polygon[interval.segment];
        const uint32_t b = polygon[(interval.segment + 1) % n];
        const float localMid = 0.5f * (interval.local0 + interval.local1);
        const float tMid = 0.5f * (chain.stations[best].t + chain.stations[best + 1].t);
        const Vec3 position = MeshAdd(MeshScale(old.vertices[a], 1.0f - localMid),
                                      MeshScale(old.vertices[b], localMid));
        const Vec2 uv = lerpUV(faceUV(p, interval.segment),
                               faceUV(p, (interval.segment + 1) % n), localMid);
        const uint32_t vertex = static_cast<uint32_t>(next.vertices.size());
        next.vertices.push_back(position);

        // Publish the new station on the old polygon edge so every adjacent
        // face receives the same boundary vertex and the mesh stays watertight.
        std::vector<EdgeStation>& list = stationsByEdge[MeshEdgeKey(a, b)];
        const float edgeT = a < b ? localMid : 1.0f - localMid;
        const auto insertAt = std::lower_bound(
            list.begin(), list.end(), edgeT,
            [](const EdgeStation& station, float value) { return station.t < value; });
        list.insert(insertAt, EdgeStation{edgeT, vertex});

        chain.stations.insert(chain.stations.begin() + static_cast<std::ptrdiff_t>(best + 1),
                              ChainStation{tMid, vertex, uv});
        chain.intervals[best].local1 = localMid;
        chain.intervals.insert(
            chain.intervals.begin() + static_cast<std::ptrdiff_t>(best + 1),
            ChainInterval{interval.segment, localMid, interval.local1});
        return true;
    };
    const auto growChain = [&](Chain& chain, size_t p, int targetSegments) {
        while (static_cast<int>(chain.stations.size()) - 1 < targetSegments) {
            if (!splitLongestInterval(chain, p)) {
                break;
            }
        }
    };

    // Pass A: detect geometric corners and grow uneven boundary chains. A
    // topological quad with m / k stations on its horizontal chains and
    // r / l on the vertical ones becomes max(m,k) x max(r,l) quads; triangles
    // equalize all three chains the same way. Extra stations on an edge are
    // visible to every later face (and to the loop builder for unselected
    // neighbours), so no T-junctions are introduced.
    struct GridPlan {
        int kind = 0; // 0 = general fill, 4 = quad grid, 3 = triangle grid
        int nu = 0;
        int nv = 0;
        std::vector<size_t> corners;
    };
    std::vector<bool> faceValid(old.polygons.size(), false);
    std::vector<bool> faceFull(old.polygons.size(), false);
    std::vector<GridPlan> plans(old.polygons.size());

    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        bool valid = polygon.size() >= 3;
        if (valid) {
            for (uint32_t corner : polygon) {
                if (corner >= old.vertices.size()) {
                    valid = false;
                    break;
                }
            }
        }
        faceValid[p] = valid;
        if (!valid) {
            continue;
        }
        bool full = true;
        for (size_t i = 0; i < polygon.size(); ++i) {
            const uint32_t a = polygon[i];
            const uint32_t b = polygon[(i + 1) % polygon.size()];
            if (a == b || selectedEdges.count(MeshEdgeKey(a, b)) == 0) {
                full = false;
                break;
            }
        }
        faceFull[p] = full;
        if (!full) {
            continue;
        }
        GridPlan plan;
        for (size_t i = 0; i < polygon.size(); ++i) {
            if (!isCollinearCorner(polygon, i)) {
                plan.corners.push_back(i);
            }
        }
        if (plan.corners.size() == 4) {
            plan.kind = 4;
            Chain chains[4];
            for (size_t k = 0; k < 4; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 4]);
            }
            plan.nu = std::max(static_cast<int>(chains[0].stations.size()) - 1,
                               static_cast<int>(chains[2].stations.size()) - 1);
            plan.nv = std::max(static_cast<int>(chains[1].stations.size()) - 1,
                               static_cast<int>(chains[3].stations.size()) - 1);
            growChain(chains[0], p, plan.nu);
            growChain(chains[2], p, plan.nu);
            growChain(chains[1], p, plan.nv);
            growChain(chains[3], p, plan.nv);
        } else if (plan.corners.size() == 3) {
            plan.kind = 3;
            Chain chains[3];
            for (size_t k = 0; k < 3; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 3]);
            }
            plan.nu = 0;
            for (int k = 0; k < 3; ++k) {
                plan.nu = std::max(plan.nu,
                                   static_cast<int>(chains[k].stations.size()) - 1);
            }
            for (int k = 0; k < 3; ++k) {
                growChain(chains[k], p, plan.nu);
            }
        }
        plans[p] = std::move(plan);
    }

    const auto ringForFace = [&](size_t p) {
        std::vector<ChainStation> ring;
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        for (size_t i = 0; i < n; ++i) {
            const uint32_t a = polygon[i];
            const uint32_t b = polygon[(i + 1) % n];
            const Vec2 ua = faceUV(p, i);
            const Vec2 ub = faceUV(p, (i + 1) % n);
            ring.push_back({0.0f, a, ua});
            if (a == b) {
                continue;
            }
            const auto found = stationsByEdge.find(MeshEdgeKey(a, b));
            if (found == stationsByEdge.end()) {
                continue;
            }
            if (a < b) {
                for (const EdgeStation& station : found->second) {
                    if (station.t <= 1.0e-7f || station.t >= 1.0f - 1.0e-7f) {
                        continue;
                    }
                    ring.push_back({0.0f, station.vertex, lerpUV(ua, ub, station.t)});
                }
            } else {
                for (auto it = found->second.rbegin(); it != found->second.rend(); ++it) {
                    const float local = 1.0f - it->t;
                    if (local <= 1.0e-7f || local >= 1.0f - 1.0e-7f) {
                        continue;
                    }
                    ring.push_back({0.0f, it->vertex, lerpUV(ua, ub, local)});
                }
            }
        }
        return ring;
    };
    const auto cleanRing = [](std::vector<ChainStation> ring) {
        std::vector<ChainStation> cleaned;
        cleaned.reserve(ring.size());
        for (const ChainStation& station : ring) {
            if (cleaned.empty() || cleaned.back().vertex != station.vertex) {
                cleaned.push_back(station);
            }
        }
        if (cleaned.size() > 1 && cleaned.front().vertex == cleaned.back().vertex) {
            cleaned.pop_back();
        }
        return cleaned;
    };
    const auto ringNormal = [&](const std::vector<ChainStation>& ring) {
        Vec3 normal{};
        for (size_t i = 1; i + 1 < ring.size(); ++i) {
            normal = MeshAdd(
                normal, MeshCross(MeshSub(next.vertices[ring[i].vertex],
                                          next.vertices[ring[0].vertex]),
                                  MeshSub(next.vertices[ring[i + 1].vertex],
                                          next.vertices[ring[0].vertex])));
        }
        return normal;
    };
    const auto ringIsConvex = [&](const std::vector<ChainStation>& ring) {
        if (ring.size() < 3) {
            return false;
        }
        const Vec3 normal = ringNormal(ring);
        const float normalLength = vectorLength(normal);
        if (normalLength <= 1.0e-14f) {
            return false;
        }
        const size_t n = ring.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec3& prev = next.vertices[ring[(i + n - 1) % n].vertex];
            const Vec3& cur = next.vertices[ring[i].vertex];
            const Vec3& nextPoint = next.vertices[ring[(i + 1) % n].vertex];
            const Vec3 incoming = MeshSub(cur, prev);
            const Vec3 outgoing = MeshSub(nextPoint, cur);
            const float inLength = vectorLength(incoming);
            const float outLength = vectorLength(outgoing);
            if (inLength <= 1.0e-9f || outLength <= 1.0e-9f) {
                continue;
            }
            const float turn = MeshDot(MeshCross(incoming, outgoing), normal);
            if (turn < -1.0e-6f * inLength * outLength * normalLength) {
                return false;
            }
        }
        return true;
    };
    const auto ringCentre = [&](const std::vector<ChainStation>& ring) {
        Centre centre;
        if (ring.size() < 3) {
            return centre;
        }
        const Vec3 origin = next.vertices[ring[0].vertex];
        const Vec3 normal = ringNormal(ring);
        if (vectorLength(normal) <= 1.0e-16f) {
            return centre;
        }
        double totalWeight = 0.0;
        Vec3 positionSum{};
        double uvX = 0.0;
        double uvY = 0.0;
        for (size_t i = 1; i + 1 < ring.size(); ++i) {
            const Vec3& a = next.vertices[ring[i].vertex];
            const Vec3& b = next.vertices[ring[i + 1].vertex];
            const double weight =
                static_cast<double>(MeshDot(MeshCross(MeshSub(a, origin), MeshSub(b, origin)),
                                            normal));
            positionSum = MeshAdd(
                positionSum,
                MeshScale(MeshAdd(MeshAdd(origin, a), b), static_cast<float>(weight / 3.0)));
            uvX += weight * (ring[0].uv.x + ring[i].uv.x + ring[i + 1].uv.x) / 3.0;
            uvY += weight * (ring[0].uv.y + ring[i].uv.y + ring[i + 1].uv.y) / 3.0;
            totalWeight += weight;
        }
        if (std::fabs(totalWeight) <= 1.0e-24) {
            return centre;
        }
        centre.position = MeshScale(positionSum, static_cast<float>(1.0 / totalWeight));
        centre.uv = {static_cast<float>(uvX / totalWeight),
                     static_cast<float>(uvY / totalWeight)};
        centre.ok = true;
        return centre;
    };
