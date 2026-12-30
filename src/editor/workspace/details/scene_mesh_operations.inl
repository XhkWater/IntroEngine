// Mesh element queries, extrude/subdivide builders, and tool glyph geometry.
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
    next.autoSmoothAngle = old.autoSmoothAngle;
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

    // Clean fallback for a full face that cannot use its planned grid: one
    // polygon per real corner chain around the area centroid. Convex faces
    // never overlap; concave faces use ear clipping below instead.
    const auto appendCornerFan = [&](size_t p, const std::vector<ChainStation>& ring) {
        if (ring.size() < 3) {
            return;
        }
        const Centre centre = ringCentre(ring);
        if (!centre.ok) {
            return;
        }
        const uint32_t centreVertex = addInteriorVertex(centre.position, centre.uv);
        std::vector<size_t> cornerIndices = plans[p].corners;
        if (cornerIndices.size() < 3) {
            cornerIndices.clear();
            for (size_t i = 0; i < old.polygons[p].size(); ++i) {
                cornerIndices.push_back(i);
            }
        }
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        for (size_t k = 0; k < cornerIndices.size(); ++k) {
            const size_t start = cornerIndices[k];
            const size_t end = cornerIndices[(k + 1) % cornerIndices.size()];
            std::vector<uint32_t> sector;
            std::vector<Vec2> uvs;
            size_t index = start;
            sector.push_back(polygon[index]);
            uvs.push_back(faceUV(p, index));
            do {
                const size_t nextIndex = (index + 1) % n;
                const uint32_t a = polygon[index];
                const uint32_t b = polygon[nextIndex];
                const Vec2 ua = faceUV(p, index);
                const Vec2 ub = faceUV(p, nextIndex);
                if (a != b) {
                    const auto found = stationsByEdge.find(MeshEdgeKey(a, b));
                    if (found != stationsByEdge.end()) {
                        if (a < b) {
                            for (const EdgeStation& station : found->second) {
                                if (station.t <= 1.0e-7f || station.t >= 1.0f - 1.0e-7f) {
                                    continue;
                                }
                                sector.push_back(station.vertex);
                                uvs.push_back(lerpUV(ua, ub, station.t));
                            }
                        } else {
                            for (auto it = found->second.rbegin();
                                 it != found->second.rend(); ++it) {
                                const float local = 1.0f - it->t;
                                if (local <= 1.0e-7f || local >= 1.0f - 1.0e-7f) {
                                    continue;
                                }
                                sector.push_back(it->vertex);
                                uvs.push_back(lerpUV(ua, ub, local));
                            }
                        }
                    }
                }
                sector.push_back(b);
                uvs.push_back(ub);
                index = nextIndex;
            } while (index != end);
            sector.push_back(centreVertex);
            uvs.push_back(centre.uv);
            if (sector.size() >= 3) {
                appendFace(std::move(sector), std::move(uvs), p);
            }
        }
    };

    // Ear clipping on the best-fit plane: a topologically clean triangulation
    // of any simple (including concave) boundary, using every boundary vertex
    // and adding no new boundary points. Degenerate collinear ears are skipped.
    const auto appendEarClipped = [&](size_t p, const std::vector<ChainStation>& ring) {
        const size_t count = ring.size();
        if (count < 3) {
            return;
        }
        Vec3 newell{};
        for (size_t i = 0; i < count; ++i) {
            const Vec3& a = next.vertices[ring[i].vertex];
            const Vec3& b = next.vertices[ring[(i + 1) % count].vertex];
            newell.x += (a.y - b.y) * (a.z + b.z);
            newell.y += (a.z - b.z) * (a.x + b.x);
            newell.z += (a.x - b.x) * (a.y + b.y);
        }
        const float normalLength = vectorLength(newell);
        if (normalLength <= 1.0e-16f) {
            return;
        }
        const Vec3 normal = MeshScale(newell, 1.0f / normalLength);
        Vec3 uAxis{};
        for (size_t i = 0; i < count; ++i) {
            const Vec3 edge = MeshSub(next.vertices[ring[(i + 1) % count].vertex],
                                      next.vertices[ring[i].vertex]);
            const float length = vectorLength(edge);
            if (length > 1.0e-9f) {
                uAxis = MeshScale(edge, 1.0f / length);
                break;
            }
        }
        if (MeshDot(uAxis, uAxis) <= 0.5f) {
            return;
        }
        const Vec3 vAxis = MeshCross(normal, uAxis);
        const Vec3 origin = next.vertices[ring[0].vertex];
        std::vector<Vec2> points(count);
        float minX = 1.0e30f;
        float maxX = -1.0e30f;
        float minY = 1.0e30f;
        float maxY = -1.0e30f;
        for (size_t i = 0; i < count; ++i) {
            const Vec3 rel = MeshSub(next.vertices[ring[i].vertex], origin);
            points[i] = {MeshDot(rel, uAxis), MeshDot(rel, vAxis)};
            minX = std::min(minX, points[i].x);
            maxX = std::max(maxX, points[i].x);
            minY = std::min(minY, points[i].y);
            maxY = std::max(maxY, points[i].y);
        }
        const float span = std::max(maxX - minX, maxY - minY);
        const float epsilon = std::max(1.0e-7f, span * 1.0e-6f);
        const float areaEpsilon = epsilon * epsilon;
        const auto cross2 = [](const Vec2& a, const Vec2& b, const Vec2& c) {
            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        };
        const auto insideTriangle = [&](const Vec2& q, const Vec2& a, const Vec2& b,
                                        const Vec2& c) {
            return cross2(a, b, q) >= -epsilon && cross2(b, c, q) >= -epsilon &&
                   cross2(c, a, q) >= -epsilon;
        };
        std::vector<size_t> alive(count);
        for (size_t i = 0; i < count; ++i) {
            alive[i] = i;
        }
        // Newell's normal agrees with the ring's winding, so the projected
        // polygon is counter-clockwise; reverse only if rounding says otherwise.
        double signedArea = 0.0;
        for (size_t i = 0; i < count; ++i) {
            const Vec2& a = points[i];
            const Vec2& b = points[(i + 1) % count];
            signedArea += static_cast<double>(a.x) * b.y - static_cast<double>(a.y) * b.x;
        }
        if (signedArea < 0.0) {
            std::reverse(alive.begin(), alive.end());
        }
        const auto emitTriangle = [&](size_t ia, size_t ib, size_t ic) {
            if (cross2(points[ia], points[ib], points[ic]) <= areaEpsilon) {
                return;
            }
            appendFace({ring[ia].vertex, ring[ib].vertex, ring[ic].vertex},
                       {ring[ia].uv, ring[ib].uv, ring[ic].uv}, p);
        };
        while (alive.size() > 3) {
            bool clipped = false;
            for (size_t k = 0; k < alive.size(); ++k) {
                const size_t ia = alive[(k + alive.size() - 1) % alive.size()];
                const size_t ib = alive[k];
                const size_t ic = alive[(k + 1) % alive.size()];
                if (cross2(points[ia], points[ib], points[ic]) <= areaEpsilon) {
                    continue;
                }
                bool contains = false;
                for (size_t other : alive) {
                    if (other == ia || other == ib || other == ic) {
                        continue;
                    }
                    if (insideTriangle(points[other], points[ia], points[ib], points[ic])) {
                        contains = true;
                        break;
                    }
                }
                if (contains) {
                    continue;
                }
                emitTriangle(ia, ib, ic);
                alive.erase(alive.begin() + static_cast<std::ptrdiff_t>(k));
                clipped = true;
                break;
            }
            if (!clipped) {
                break;
            }
        }
        if (alive.size() == 3) {
            emitTriangle(alive[0], alive[1], alive[2]);
        } else {
            // Last-resort fan for a numerically stubborn residue. Only
            // non-degenerate triangles are emitted.
            for (size_t i = 1; i + 1 < alive.size(); ++i) {
                emitTriangle(alive[0], alive[i], alive[i + 1]);
            }
        }
    };

    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        if (!faceValid[p]) {
            std::vector<Vec2> uvs;
            uvs.reserve(polygon.size());
            for (size_t i = 0; i < polygon.size(); ++i) {
                uvs.push_back(faceUV(p, i));
            }
            appendFace(polygon, std::move(uvs), p);
            continue;
        }
        if (!faceFull[p]) {
            // Unselected faces keep their polygon but absorb every cut / extra
            // station on a selected border edge, in edge order.
            const std::vector<ChainStation> ring = ringForFace(p);
            std::vector<uint32_t> loop;
            std::vector<Vec2> loopUVs;
            loop.reserve(ring.size());
            loopUVs.reserve(ring.size());
            for (const ChainStation& station : ring) {
                loop.push_back(station.vertex);
                loopUVs.push_back(station.uv);
            }
            appendFace(std::move(loop), std::move(loopUVs), p);
            continue;
        }

        const GridPlan& plan = plans[p];
        if (plan.kind == 4) {
            Chain chains[4];
            for (size_t k = 0; k < 4; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 4]);
            }
            const int nu = plan.nu;
            const int nv = plan.nv;
            const bool conforming =
                static_cast<int>(chains[0].stations.size()) == nu + 1 &&
                static_cast<int>(chains[2].stations.size()) == nu + 1 &&
                static_cast<int>(chains[1].stations.size()) == nv + 1 &&
                static_cast<int>(chains[3].stations.size()) == nv + 1 && nu > 0 &&
                nv > 0;
            if (conforming) {
                const size_t columns = static_cast<size_t>(nu + 1);
                const size_t rows = static_cast<size_t>(nv + 1);
                std::vector<uint32_t> grid(columns * rows, 0);
                std::vector<Vec2> gridUV(columns * rows);
                const auto slot = [columns](int u, int v) {
                    return static_cast<size_t>(v) * columns + static_cast<size_t>(u);
                };
                const auto setSlot = [&](int u, int v, const ChainStation& station) {
                    grid[slot(u, v)] = station.vertex;
                    gridUV[slot(u, v)] = station.uv;
                };
                for (int u = 0; u <= nu; ++u) {
                    setSlot(u, 0, chains[0].stations[static_cast<size_t>(u)]);
                    setSlot(u, nv, chains[2].stations[static_cast<size_t>(nu - u)]);
                }
                for (int v = 0; v <= nv; ++v) {
                    setSlot(nu, v, chains[1].stations[static_cast<size_t>(v)]);
                    setSlot(0, v, chains[3].stations[static_cast<size_t>(nv - v)]);
                }
                const Vec3 corners[4] = {
                    old.vertices[polygon[plan.corners[0]]],
                    old.vertices[polygon[plan.corners[1]]],
                    old.vertices[polygon[plan.corners[2]]],
                    old.vertices[polygon[plan.corners[3]]],
                };
                const Vec2 cornerUVs[4] = {
                    faceUV(p, plan.corners[0]), faceUV(p, plan.corners[1]),
                    faceUV(p, plan.corners[2]), faceUV(p, plan.corners[3]),
                };
                // Interior grid lines use the average normalized position of
                // the two opposite boundary stations, so every row / column
                // connects matching stations even when an edge was grown by
                // midpoint bisection and its spacing is not uniform.
                std::vector<float> uParam(static_cast<size_t>(nu) + 1);
                std::vector<float> vParam(static_cast<size_t>(nv) + 1);
                for (int u = 0; u <= nu; ++u) {
                    const float top = chains[0].stations[static_cast<size_t>(u)].t;
                    const float bottom =
                        1.0f - chains[2].stations[static_cast<size_t>(nu - u)].t;
                    uParam[static_cast<size_t>(u)] = 0.5f * (top + bottom);
                }
                for (int v = 0; v <= nv; ++v) {
                    const float right = chains[1].stations[static_cast<size_t>(v)].t;
                    const float left =
                        1.0f - chains[3].stations[static_cast<size_t>(nv - v)].t;
                    vParam[static_cast<size_t>(v)] = 0.5f * (right + left);
                }
                for (int v = 1; v < nv; ++v) {
                    const float fv = vParam[static_cast<size_t>(v)];
                    for (int u = 1; u < nu; ++u) {
                        const float fu = uParam[static_cast<size_t>(u)];
                        const float w0 = (1.0f - fu) * (1.0f - fv);
                        const float w1 = fu * (1.0f - fv);
                        const float w2 = fu * fv;
                        const float w3 = (1.0f - fu) * fv;
                        const Vec3 position = MeshAdd(
                            MeshAdd(MeshScale(corners[0], w0), MeshScale(corners[1], w1)),
                            MeshAdd(MeshScale(corners[2], w2), MeshScale(corners[3], w3)));
                        const Vec2 uv{
                            cornerUVs[0].x * w0 + cornerUVs[1].x * w1 +
                                cornerUVs[2].x * w2 + cornerUVs[3].x * w3,
                            cornerUVs[0].y * w0 + cornerUVs[1].y * w1 +
                                cornerUVs[2].y * w2 + cornerUVs[3].y * w3,
                        };
                        grid[slot(u, v)] = addInteriorVertex(position, uv);
                        gridUV[slot(u, v)] = uv;
                    }
                }
                for (int v = 0; v < nv; ++v) {
                    for (int u = 0; u < nu; ++u) {
                        const size_t a = slot(u, v);
                        const size_t b = slot(u + 1, v);
                        const size_t c = slot(u + 1, v + 1);
                        const size_t d = slot(u, v + 1);
                        appendFace({grid[a], grid[b], grid[c], grid[d]},
                                   {gridUV[a], gridUV[b], gridUV[c], gridUV[d]}, p);
                    }
                }
                continue;
            }
        } else if (plan.kind == 3) {
            Chain chains[3];
            for (size_t k = 0; k < 3; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 3]);
            }
            const int n = plan.nu;
            const bool conforming =
                n > 0 && static_cast<int>(chains[0].stations.size()) == n + 1 &&
                static_cast<int>(chains[1].stations.size()) == n + 1 &&
                static_cast<int>(chains[2].stations.size()) == n + 1;
            if (conforming) {
                const size_t stride = static_cast<size_t>(n + 1);
                std::vector<uint32_t> triangleGrid(stride * stride, 0);
                std::vector<Vec2> triangleUV(stride * stride);
                const auto atSlot = [stride](int i, int j) {
                    return static_cast<size_t>(j) * stride + static_cast<size_t>(i);
                };
                for (int i = 0; i <= n; ++i) {
                    const ChainStation& station = chains[0].stations[static_cast<size_t>(i)];
                    triangleGrid[atSlot(i, 0)] = station.vertex;
                    triangleUV[atSlot(i, 0)] = station.uv;
                }
                for (int j = 0; j <= n; ++j) {
                    const ChainStation& station = chains[1].stations[static_cast<size_t>(j)];
                    triangleGrid[atSlot(n - j, j)] = station.vertex;
                    triangleUV[atSlot(n - j, j)] = station.uv;
                }
                for (int k = 0; k <= n; ++k) {
                    const ChainStation& station = chains[2].stations[static_cast<size_t>(k)];
                    triangleGrid[atSlot(0, n - k)] = station.vertex;
                    triangleUV[atSlot(0, n - k)] = station.uv;
                }
                const Vec3 corners[3] = {
                    old.vertices[polygon[plan.corners[0]]],
                    old.vertices[polygon[plan.corners[1]]],
                    old.vertices[polygon[plan.corners[2]]],
                };
                const Vec2 cornerUVs[3] = {
                    faceUV(p, plan.corners[0]), faceUV(p, plan.corners[1]),
                    faceUV(p, plan.corners[2]),
                };
                for (int j = 1; j < n; ++j) {
                    for (int i = 1; i + j < n; ++i) {
                        const float w1 = static_cast<float>(i) / static_cast<float>(n);
                        const float w2 = static_cast<float>(j) / static_cast<float>(n);
                        const float w0 = 1.0f - w1 - w2;
                        const Vec3 position = MeshAdd(
                            MeshAdd(MeshScale(corners[0], w0), MeshScale(corners[1], w1)),
                            MeshScale(corners[2], w2));
                        const Vec2 uv{cornerUVs[0].x * w0 + cornerUVs[1].x * w1 +
                                          cornerUVs[2].x * w2,
                                      cornerUVs[0].y * w0 + cornerUVs[1].y * w1 +
                                          cornerUVs[2].y * w2};
                        const size_t slotIndex = atSlot(i, j);
                        triangleGrid[slotIndex] = addInteriorVertex(position, uv);
                        triangleUV[slotIndex] = uv;
                    }
                }
                const auto at = [&](int i, int j) {
                    return triangleGrid[atSlot(i, j)];
                };
                const auto uvAt = [&](int i, int j) {
                    return triangleUV[atSlot(i, j)];
                };
                for (int j = 0; j < n; ++j) {
                    for (int i = 0; i + j < n; ++i) {
                        appendFace({at(i, j), at(i + 1, j), at(i, j + 1)},
                                   {uvAt(i, j), uvAt(i + 1, j), uvAt(i, j + 1)}, p);
                    }
                }
                for (int j = 1; j < n; ++j) {
                    for (int i = 1; i + j <= n; ++i) {
                        appendFace({at(i, j), at(i - 1, j), at(i, j - 1)},
                                   {uvAt(i, j), uvAt(i - 1, j), uvAt(i, j - 1)}, p);
                    }
                }
                continue;
            }
        }

        // General full-face fill (n-gons, or a planned grid that another
        // face's propagated stations made non-conforming): convex faces fan
        // from their area centroid per real corner chain; concave faces are
        // ear-clipped, so the result stays non-overlapping and watertight.
        const std::vector<ChainStation> ring = cleanRing(ringForFace(p));
        if (ring.size() < 3) {
            continue;
        }
        if (ringIsConvex(ring)) {
            appendCornerFan(p, ring);
        } else {
            appendEarClipped(p, ring);
        }
    }

    // Split wire-only edges too; all other wire edges survive untouched.
    for (const SceneMeshEdge& wire : old.wireEdges) {
        if (wire.a >= old.vertices.size() || wire.b >= old.vertices.size() ||
            wire.a == wire.b) {
            continue;
        }
        const uint64_t key = MeshEdgeKey(wire.a, wire.b);
        if (selectedEdges.count(key) == 0) {
            next.wireEdges.push_back({std::min(wire.a, wire.b), std::max(wire.a, wire.b)});
            continue;
        }
        std::vector<uint32_t> chain{wire.a};
        const auto found = stationsByEdge.find(key);
        if (found != stationsByEdge.end()) {
            if (wire.a < wire.b) {
                for (const EdgeStation& station : found->second) {
                    chain.push_back(station.vertex);
                }
            } else {
                for (auto it = found->second.rbegin(); it != found->second.rend(); ++it) {
                    chain.push_back(it->vertex);
                }
            }
        }
        chain.push_back(wire.b);
        for (size_t i = 0; i + 1 < chain.size(); ++i) {
            next.wireEdges.push_back(
                {std::min(chain[i], chain[i + 1]), std::max(chain[i], chain[i + 1])});
        }
    }

    result.renderers = object.meshRenderers;
    if (!result.renderers.empty()) {
        std::vector<std::vector<uint32_t>> owned(result.renderers.size());
        for (size_t face = 0; face < newFaceOwners.size(); ++face) {
            const int owner = std::clamp(newFaceOwners[face], 0,
                                         static_cast<int>(result.renderers.size()) - 1);
            owned[static_cast<size_t>(owner)].push_back(static_cast<uint32_t>(face));
        }
        for (size_t r = 0; r < result.renderers.size(); ++r) {
            result.renderers[r].faces = std::move(owned[r]);
        }
    }

    if (mode == SceneMeshSelectMode::Face) {
        for (size_t face : selectedFaces) {
            for (uint32_t created : oldToNewFaces[face]) {
                result.selection.insert(static_cast<int>(created));
            }
        }
    } else if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> grown = SceneMeshEdges(next);
        std::map<uint64_t, int> edgeIndex;
        for (size_t i = 0; i < grown.size(); ++i) {
            edgeIndex.emplace(MeshEdgeKey(grown[i].a, grown[i].b), static_cast<int>(i));
        }
        for (uint64_t key : selectedEdges) {
            const uint32_t low = static_cast<uint32_t>(key >> 32);
            const uint32_t high = static_cast<uint32_t>(key & 0xFFFFFFFFu);
            std::vector<uint32_t> chain{low};
            const auto found = stationsByEdge.find(key);
            if (found != stationsByEdge.end()) {
                for (const EdgeStation& station : found->second) {
                    chain.push_back(station.vertex);
                }
            }
            chain.push_back(high);
            for (size_t i = 0; i + 1 < chain.size(); ++i) {
                const auto edge = edgeIndex.find(MeshEdgeKey(chain[i], chain[i + 1]));
                if (edge != edgeIndex.end()) {
                    result.selection.insert(edge->second);
                }
            }
        }
    } else {
        for (uint32_t vertex : selectedVertices) {
            result.selection.insert(static_cast<int>(vertex));
        }
        for (const auto& entry : stationsByEdge) {
            for (const EdgeStation& station : entry.second) {
                result.selection.insert(static_cast<int>(station.vertex));
            }
        }
    }

    result.ok = true;
    result.cuts = cuts;
    result.splitEdgeCount = static_cast<int>(selectedEdges.size());
    result.mesh = std::move(next);
    return result;
}
bool HasSubdivisibleMeshSelection(const SceneMesh& mesh, SceneMeshSelectMode mode,
                                  const std::set<int>& selected) {
    if (selected.empty()) {
        return false;
    }
    if (mode == SceneMeshSelectMode::Edge) {
        return true;
    }
    if (mode == SceneMeshSelectMode::Face) {
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.polygons.size() &&
                mesh.polygons[static_cast<size_t>(index)].size() >= 3) {
                return true;
            }
        }
        return false;
    }
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
    for (const SceneMeshEdge& edge : edges) {
        if (selected.count(static_cast<int>(edge.a)) > 0 &&
            selected.count(static_cast<int>(edge.b)) > 0) {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Blender-style Knife topology tool (K), Connect Vertex Path (J) and
// Dissolve Edges / Faces (Delete menu).
//
// The knife cuts in the view plane: every clicked point is snapped to a
// visible vertex, lies on a visible edge, or is a free viewport point. Each
// cut segment is intersected with the projected polygons; the faces it crosses
// are split along the chord, new vertices are inserted into every face that
// shares a crossed edge (no T-junctions) and positions / UVs are interpolated
// linearly. Hidden faces are only cut with X-ray enabled.
// ---------------------------------------------------------------------------

struct MeshKnifeStation {
    float t = 0.0f; // canonical parameter from the lower to the higher vertex id
    uint32_t vertex = 0;
};

struct MeshKnifeEvent {
    float t = 0.0f;      // along the cut segment
    int kind = 0;        // 0 vertex, 1 edge, 2 interior point
    uint32_t vertex = 0; // vertex events
    size_t edge = 0;     // edge events: polygon corner index
    float edgeS = 0.0f;  // edge events: parameter from the corner to the next
    Vec3 local{};
    Vec2 screen{};
};

struct MeshKnifeCutView {
    const MeshEditDepthMap* depthMap = nullptr;
    uint64_t objectKey = 0;
    bool occlude = true;
};

struct MeshKnifeBuild {
    bool ok = false;
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
    std::set<int> selection;
    int cutCount = 0;
    int newVertexCount = 0;
};

bool MeshPointInPolygon2D(const Vec2& p, const std::vector<Vec2>& loop) {
    bool inside = false;
    const size_t count = loop.size();
    for (size_t i = 0, j = count - 1; i < count; j = i++) {
        const Vec2& a = loop[i];
        const Vec2& b = loop[j];
        if (((a.y > p.y) != (b.y > p.y)) &&
            (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)) {
            inside = !inside;
        }
    }
    return inside;
}

// Splits polygon p along the chord between two of its existing corners (the
// Connect Vertex Path case where both vertices share a face). Returns the
// index of the appended polygon, or SIZE_MAX when the corners are already
// adjacent and nothing was split.
size_t SplitMeshPolygonAlongChord(SceneMesh& mesh, size_t p, uint32_t a, uint32_t b) {
    if (p >= mesh.polygons.size() || p >= mesh.polygonUVs.size()) {
        return std::numeric_limits<size_t>::max();
    }
    std::vector<uint32_t>& loop = mesh.polygons[p];
    std::vector<Vec2>& uv = mesh.polygonUVs[p];
    const size_t n = loop.size();
    if (n < 3 || uv.size() != n || a == b) {
        return std::numeric_limits<size_t>::max();
    }
    int ia = -1;
    int ib = -1;
    for (size_t i = 0; i < n; ++i) {
        if (loop[i] == a) {
            ia = static_cast<int>(i);
        }
        if (loop[i] == b) {
            ib = static_cast<int>(i);
        }
    }
    if (ia < 0 || ib < 0 || ia == ib) {
        return std::numeric_limits<size_t>::max();
    }
    const size_t i = static_cast<size_t>(std::min(ia, ib));
    const size_t j = static_cast<size_t>(std::max(ia, ib));
    if (j == i + 1 || (i == 0 && j == n - 1)) {
        return std::numeric_limits<size_t>::max();
    }
    std::vector<uint32_t> pieceA(loop.begin() + static_cast<std::ptrdiff_t>(i),
                                 loop.begin() + static_cast<std::ptrdiff_t>(j + 1));
    std::vector<Vec2> uvA(uv.begin() + static_cast<std::ptrdiff_t>(i),
                          uv.begin() + static_cast<std::ptrdiff_t>(j + 1));
    std::vector<uint32_t> pieceB;
    std::vector<Vec2> uvB;
    for (size_t k = j; k < n; ++k) {
        pieceB.push_back(loop[k]);
        uvB.push_back(uv[k]);
    }
    for (size_t k = 0; k <= i; ++k) {
        pieceB.push_back(loop[k]);
        uvB.push_back(uv[k]);
    }
    if (pieceA.size() < 3 || pieceB.size() < 3) {
        return std::numeric_limits<size_t>::max();
    }
    loop = std::move(pieceA);
    uv = std::move(uvA);
    const size_t newIndex = mesh.polygons.size();
    mesh.polygons.push_back(std::move(pieceB));
    mesh.polygonUVs.push_back(std::move(uvB));
    return newIndex;
}

// One Knife session on a working copy of the mesh. Vertex indices of the
// original mesh never move, so cut points captured by the modal (vertex ids /
// original edge keys) stay valid for the whole build.
struct MeshKnifeBuilder {
    SceneMesh mesh;
    std::vector<int> faceOrigin; // original polygon index of every working face
    std::vector<int> faceOwner;  // renderer index of every working face
    std::map<uint64_t, std::vector<MeshKnifeStation>> stations; // original edge -> stations
    std::unordered_map<uint32_t, uint64_t> stationEdge;
    std::unordered_map<uint32_t, float> stationT;
    std::set<uint64_t> chordEdges;
    std::set<uint32_t> chordVertices;
    std::set<size_t> cutFaces;
    std::set<uint32_t> newVertices;
    std::vector<Vec2> screen;
    std::vector<float> depth;
    std::vector<bool> projected;
    MeshEditCamera camera{};
    Mat4 world = IdentityMat4();
    Mat4 worldInverse = IdentityMat4();
    bool haveWorldInverse = false;
    MeshKnifeCutView view{};
    int cutCount = 0;

    void EnsureScreen() {
        const size_t count = mesh.vertices.size();
        if (screen.size() >= count) {
            return;
        }
        const size_t old = screen.size();
        screen.resize(count);
        depth.resize(count, 0.0f);
        projected.resize(count, false);
        for (size_t i = old; i < count; ++i) {
            const Vec3 worldPoint = MeshTransformPoint(world, mesh.vertices[i]);
            projected[i] = MeshProjectWorld(camera, worldPoint, screen[i], &depth[i]);
        }
    }

    uint32_t CreateStation(uint64_t key, float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        const uint32_t low = static_cast<uint32_t>(key >> 32);
        const uint32_t high = static_cast<uint32_t>(key & 0xFFFFFFFFull);
        if (low == high || low >= mesh.vertices.size() || high >= mesh.vertices.size()) {
            return 0;
        }
        std::vector<MeshKnifeStation>& list = stations[key];
        for (const MeshKnifeStation& station : list) {
            if (std::fabs(station.t - t) <= 1.0e-4f) {
                return station.vertex;
            }
        }
        const Vec3 position = MeshAdd(MeshScale(mesh.vertices[low], 1.0f - t),
                                      MeshScale(mesh.vertices[high], t));
        const uint32_t vertex = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(position);
        newVertices.insert(vertex);
        list.push_back({t, vertex});
        std::sort(list.begin(), list.end(), [](const MeshKnifeStation& a,
                                               const MeshKnifeStation& b) {
            return a.t < b.t;
        });
        stationEdge[vertex] = key;
        stationT[vertex] = t;
        EnsureScreen();
        return vertex;
    }

    // Resolves the original edge a polygon sub-edge (a, b) belongs to and the
    // canonical parameters of both endpoints on it. Returns false for chords
    // (edges created by the knife itself) and non-original connections.
    bool EdgeOriginalInfo(uint32_t a, uint32_t b, uint64_t& key, float& ta,
                          float& tb) const {
        if (a == b) {
            return false;
        }
        const uint64_t direct = MeshEdgeKey(a, b);
        if (chordEdges.count(direct) > 0) {
            return false;
        }
        const auto ita = stationEdge.find(a);
        const auto itb = stationEdge.find(b);
        if (ita != stationEdge.end()) {
            key = ita->second;
            ta = stationT.at(a);
            if (itb != stationEdge.end()) {
                if (itb->second != key) {
                    return false;
                }
                tb = stationT.at(b);
            } else {
                const uint32_t low = static_cast<uint32_t>(key >> 32);
                const uint32_t high = static_cast<uint32_t>(key & 0xFFFFFFFFull);
                if (b == low) {
                    tb = 0.0f;
                } else if (b == high) {
                    tb = 1.0f;
                } else {
                    return false;
                }
            }
        } else if (itb != stationEdge.end()) {
            key = itb->second;
            tb = stationT.at(b);
            const uint32_t low = static_cast<uint32_t>(key >> 32);
            const uint32_t high = static_cast<uint32_t>(key & 0xFFFFFFFFull);
            if (a == low) {
                ta = 0.0f;
            } else if (a == high) {
                ta = 1.0f;
            } else {
                return false;
            }
        } else {
            key = direct;
            const uint32_t low = std::min(a, b);
            ta = a == low ? 0.0f : 1.0f;
            tb = b == low ? 0.0f : 1.0f;
        }
        return chordEdges.count(key) == 0;
    }

    void InsertStations(std::vector<uint32_t>& poly, std::vector<Vec2>& uv) const {
        const size_t n = poly.size();
        if (n < 3 || uv.size() != n) {
            return;
        }
        bool any = false;
        for (size_t i = 0; i < n && !any; ++i) {
            uint64_t key;
            float ta = 0.0f;
            float tb = 0.0f;
            if (EdgeOriginalInfo(poly[i], poly[(i + 1) % n], key, ta, tb) &&
                stations.find(key) != stations.end()) {
                any = true;
            }
        }
        if (!any) {
            return;
        }
        std::vector<uint32_t> nextPoly;
        std::vector<Vec2> nextUV;
        nextPoly.reserve(n + 4);
        nextUV.reserve(n + 4);
        for (size_t i = 0; i < n; ++i) {
            const uint32_t a = poly[i];
            const uint32_t b = poly[(i + 1) % n];
            const Vec2 ua = uv[i];
            const Vec2 ub = uv[(i + 1) % n];
            nextPoly.push_back(a);
            nextUV.push_back(ua);
            uint64_t key;
            float ta = 0.0f;
            float tb = 0.0f;
            if (!EdgeOriginalInfo(a, b, key, ta, tb) || std::fabs(tb - ta) < 1.0e-8f) {
                continue;
            }
            const auto found = stations.find(key);
            if (found == stations.end()) {
                continue;
            }
            const std::vector<MeshKnifeStation>& list = found->second;
            if (tb > ta) {
                for (const MeshKnifeStation& station : list) {
                    if (station.t <= ta + 1.0e-5f || station.t >= tb - 1.0e-5f) {
                        continue;
                    }
                    const float localT = (station.t - ta) / (tb - ta);
                    nextPoly.push_back(station.vertex);
                    nextUV.push_back({ua.x + (ub.x - ua.x) * localT,
                                      ua.y + (ub.y - ua.y) * localT});
                }
            } else {
                for (auto it = list.rbegin(); it != list.rend(); ++it) {
                    if (it->t >= ta - 1.0e-5f || it->t <= tb + 1.0e-5f) {
                        continue;
                    }
                    const float localT = (it->t - ta) / (tb - ta);
                    nextPoly.push_back(it->vertex);
                    nextUV.push_back({ua.x + (ub.x - ua.x) * localT,
                                      ua.y + (ub.y - ua.y) * localT});
                }
            }
        }
        poly = std::move(nextPoly);
        uv = std::move(nextUV);
    }

    void InsertStationsAt(size_t p) {
        if (p >= mesh.polygons.size() || p >= mesh.polygonUVs.size()) {
            return;
        }
        InsertStations(mesh.polygons[p], mesh.polygonUVs[p]);
    }

    int CornerIndex(size_t p, uint32_t vertex) const {
        const std::vector<uint32_t>& poly = mesh.polygons[p];
        for (size_t i = 0; i < poly.size(); ++i) {
            if (poly[i] == vertex) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // Converts a screen-space parameter along a projected edge into the linear
    // parameter along the 3D edge. Perspective projection does not preserve
    // ratios along a line, so the screen crossing parameter (for example
    // 0.5117) differs from the real 3D midpoint (0.5). Positions, edge
    // stations and UVs all use the perspective-correct value.
    float EdgeLocalParameter(uint32_t a, uint32_t b, float s) const {
        if (!camera.perspective || a >= depth.size() || b >= depth.size()) {
            return s;
        }
        const float da = depth[a];
        const float db = depth[b];
        if (da <= 1.0e-6f || db <= 1.0e-6f) {
            return s;
        }
        const float w = (1.0f - s) / da + s / db;
        if (w <= 1.0e-12f) {
            return s;
        }
        return (s / db) / w;
    }

    // Intersects the view ray through `s` with the plane of polygon `p`.
    bool InteriorLocal(size_t p, const Vec2& s, Vec3& local) const {
        if (p >= mesh.polygons.size()) {
            return false;
        }
        const std::vector<uint32_t>& poly = mesh.polygons[p];
        if (poly.size() < 3) {
            return false;
        }
        const Vec3 normalLocal = MeshPolygonNormalLocal(mesh.vertices, poly);
        Vec3 normalWorld = MeshTransformDirection(world, normalLocal);
        const float normalLength = std::sqrt(MeshDot(normalWorld, normalWorld));
        if (normalLength < 1.0e-12f) {
            return false;
        }
        normalWorld = MeshScale(normalWorld, 1.0f / normalLength);
        const Vec3 planePoint = MeshTransformPoint(world, mesh.vertices[poly[0]]);
        Vec3 origin;
        Vec3 direction;
        if (camera.perspective) {
            origin = camera.eye;
            direction = MeshNormalize(MeshAdd(
                MeshAdd(MeshScale(camera.forward, camera.focal),
                        MeshScale(camera.right, s.x - camera.center.x)),
                MeshScale(camera.up, -(s.y - camera.center.y))));
        } else {
            origin = MeshAdd(
                MeshAdd(camera.eye, MeshScale(camera.right,
                                              (s.x - camera.center.x) / camera.orthoScale)),
                MeshScale(camera.up, -(s.y - camera.center.y) / camera.orthoScale));
            direction = camera.forward;
        }
        const float denom = MeshDot(direction, normalWorld);
        if (std::fabs(denom) < 1.0e-7f) {
            return false;
        }
        const float tRay = MeshDot(MeshSub(planePoint, origin), normalWorld) / denom;
        if (camera.perspective && tRay <= 0.0f) {
            return false;
        }
        const Vec3 hitWorld = MeshAdd(origin, MeshScale(direction, tRay));
        local = haveWorldInverse ? MeshTransformPoint(worldInverse, hitWorld) : hitWorld;
        return true;
    }

    // Creates an interior cut vertex and interpolates its UV from the corner
    // triangle of the polygon that contains the screen point.
    bool CreateInteriorVertex(size_t p, const Vec2& s, uint32_t& outVertex, Vec2& outUV) {
        Vec3 local{};
        if (!InteriorLocal(p, s, local)) {
            return false;
        }
        const std::vector<uint32_t>& poly = mesh.polygons[p];
        const std::vector<Vec2>& uv = mesh.polygonUVs[p];
        if (uv.size() != poly.size()) {
            return false;
        }
        const std::vector<uint32_t> triangles =
            SceneMeshTriangulatePolygon(mesh.vertices, poly);
        bool haveUV = false;
        for (size_t t = 0; t + 2 < triangles.size() && !haveUV; t += 3) {
            const int ia = CornerIndex(p, triangles[t]);
            const int ib = CornerIndex(p, triangles[t + 1]);
            const int ic = CornerIndex(p, triangles[t + 2]);
            if (ia < 0 || ib < 0 || ic < 0) {
                continue;
            }
            const Vec2 pa = screen[triangles[t]];
            const Vec2 pb = screen[triangles[t + 1]];
            const Vec2 pc = screen[triangles[t + 2]];
            const float area = MeshEditScreenEdge(pa, pb, pc);
            if (std::fabs(area) < 1.0e-6f) {
                continue;
            }
            const float w0 = MeshEditScreenEdge(pb, pc, s) / area;
            const float w1 = MeshEditScreenEdge(pc, pa, s) / area;
            const float w2 = MeshEditScreenEdge(pa, pb, s) / area;
            if (w0 < -1.0e-4f || w1 < -1.0e-4f || w2 < -1.0e-4f) {
                continue;
            }
            float wa = w0;
            float wb = w1;
            float wc = w2;
            if (camera.perspective) {
                const float za = depth[triangles[t]];
                const float zb = depth[triangles[t + 1]];
                const float zc = depth[triangles[t + 2]];
                if (za > 1.0e-6f && zb > 1.0e-6f && zc > 1.0e-6f) {
                    wa /= za;
                    wb /= zb;
                    wc /= zc;
                    const float sum = wa + wb + wc;
                    if (sum > 1.0e-12f) {
                        wa /= sum;
                        wb /= sum;
                        wc /= sum;
                    }
                }
            }
            const Vec2& ua = uv[static_cast<size_t>(ia)];
            const Vec2& ub = uv[static_cast<size_t>(ib)];
            const Vec2& uc = uv[static_cast<size_t>(ic)];
            outUV = {ua.x * wa + ub.x * wb + uc.x * wc,
                     ua.y * wa + ub.y * wb + uc.y * wc};
            haveUV = true;
        }
        if (!haveUV) {
            Vec2 sum{0.0f, 0.0f};
            for (const Vec2& corner : uv) {
                sum.x += corner.x;
                sum.y += corner.y;
            }
            const float count = static_cast<float>(std::max<size_t>(1, uv.size()));
            outUV = {sum.x / count, sum.y / count};
        }
        outVertex = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(local);
        newVertices.insert(outVertex);
        EnsureScreen();
        return true;
    }

    void ComputeEvents(size_t p, const Vec2& A, const Vec2& B,
                       std::vector<MeshKnifeEvent>& events) const {
        events.clear();
        const std::vector<uint32_t>& poly = mesh.polygons[p];
        const size_t n = poly.size();
        if (n < 3) {
            return;
        }
        std::vector<Vec2> loop(n);
        for (size_t i = 0; i < n; ++i) {
            const uint32_t v = poly[i];
            if (v >= projected.size() || !projected[v]) {
                return;
            }
            loop[i] = screen[v];
        }
        const Vec2 r{B.x - A.x, B.y - A.y};
        const float lengthSq = r.x * r.x + r.y * r.y;
        if (lengthSq < 1.0e-8f) {
            return;
        }
        const float length = std::sqrt(lengthSq);
        const float eps = 0.08f;
        const auto param = [&](const Vec2& P) {
            return ((P.x - A.x) * r.x + (P.y - A.y) * r.y) / lengthSq;
        };
        const auto perpendicular = [&](const Vec2& P) {
            return std::fabs((P.x - A.x) * r.y - (P.y - A.y) * r.x) / length;
        };
        for (size_t i = 0; i < n; ++i) {
            const float t = param(loop[i]);
            if (t < -1.0e-4f || t > 1.0f + 1.0e-4f || perpendicular(loop[i]) > eps) {
                continue;
            }
            MeshKnifeEvent event;
            event.t = std::clamp(t, 0.0f, 1.0f);
            event.kind = 0;
            event.vertex = poly[i];
            event.edge = i;
            event.local = mesh.vertices[poly[i]];
            event.screen = loop[i];
            events.push_back(event);
        }
        for (size_t i = 0; i < n; ++i) {
            const uint32_t a = poly[i];
            const uint32_t b = poly[(i + 1) % n];
            if (chordEdges.count(MeshEdgeKey(a, b)) > 0) {
                continue;
            }
            const Vec2 pa = loop[i];
            const Vec2 pb = loop[(i + 1) % n];
            const Vec2 sv{pb.x - pa.x, pb.y - pa.y};
            const float denom = r.x * sv.y - r.y * sv.x;
            if (std::fabs(denom) < 1.0e-9f) {
                continue;
            }
            const Vec2 qp{pa.x - A.x, pa.y - A.y};
            const float t = (qp.x * sv.y - qp.y * sv.x) / denom;
            const float s = (qp.x * r.y - qp.y * r.x) / denom;
            if (t <= 1.0e-4f || t >= 1.0f - 1.0e-4f || s <= 1.0e-4f ||
                s >= 1.0f - 1.0e-4f) {
                continue;
            }
            bool nearVertex = false;
            for (const MeshKnifeEvent& event : events) {
                if (event.kind == 0 && std::fabs(event.t - t) <= 1.0e-3f) {
                    nearVertex = true;
                    break;
                }
            }
            if (nearVertex) {
                continue;
            }
            MeshKnifeEvent event;
            event.t = t;
            event.kind = 1;
            event.edge = i;
            const float s3d = EdgeLocalParameter(a, b, s);
            event.edgeS = s3d;
            event.local = MeshAdd(MeshScale(mesh.vertices[a], 1.0f - s3d),
                                  MeshScale(mesh.vertices[b], s3d));
            event.screen = {pa.x + sv.x * s, pa.y + sv.y * s};
            events.push_back(event);
        }
        // Free endpoints that fall inside this polygon start / end a cut there.
        const auto addInterior = [&](const Vec2& P, float t) {
            if (!MeshPointInPolygon2D(P, loop)) {
                return;
            }
            Vec3 local{};
            if (!InteriorLocal(p, P, local)) {
                return;
            }
            MeshKnifeEvent event;
            event.t = t;
            event.kind = 2;
            event.local = local;
            event.screen = P;
            events.push_back(event);
        };
        addInterior(A, 0.0f);
        addInterior(B, 1.0f);
        std::sort(events.begin(), events.end(), [](const MeshKnifeEvent& x,
                                                   const MeshKnifeEvent& y) {
            if (x.t != y.t) {
                return x.t < y.t;
            }
            return x.kind < y.kind;
        });
        std::vector<MeshKnifeEvent> unique;
        unique.reserve(events.size());
        for (const MeshKnifeEvent& event : events) {
            if (!unique.empty() && std::fabs(unique.back().t - event.t) <= 1.0e-4f) {
                continue;
            }
            unique.push_back(event);
        }
        events = std::move(unique);
    }

    bool SplitPolygonAt(size_t p, const MeshKnifeEvent& e1, const MeshKnifeEvent& e2,
                        size_t& outNewIndex) {
        if (e1.kind == 2 && e2.kind == 2) {
            return false;
        }
        const std::vector<uint32_t> polyBefore = mesh.polygons[p];
        uint32_t v1 = e1.vertex;
        uint32_t v2 = e2.vertex;
        uint32_t interior1 = 0;
        uint32_t interior2 = 0;
        Vec2 interiorUV1{};
        Vec2 interiorUV2{};
        if (e1.kind == 2 && !CreateInteriorVertex(p, e1.screen, interior1, interiorUV1)) {
            return false;
        }
        if (e2.kind == 2 && !CreateInteriorVertex(p, e2.screen, interior2, interiorUV2)) {
            return false;
        }
        const auto makeEdgeStation = [&](const MeshKnifeEvent& event) -> uint32_t {
            if (event.edge >= polyBefore.size()) {
                return 0;
            }
            const uint32_t a = polyBefore[event.edge];
            const uint32_t b = polyBefore[(event.edge + 1) % polyBefore.size()];
            uint64_t key = 0;
            float ta = 0.0f;
            float tb = 0.0f;
            if (!EdgeOriginalInfo(a, b, key, ta, tb)) {
                return 0;
            }
            return CreateStation(key, ta + (tb - ta) * event.edgeS);
        };
        if (e1.kind == 1) {
            v1 = makeEdgeStation(e1);
            if (v1 == 0) {
                return false;
            }
        }
        if (e2.kind == 1) {
            v2 = makeEdgeStation(e2);
            if (v2 == 0) {
                return false;
            }
        }
        InsertStationsAt(p);
        const size_t n = mesh.polygons[p].size();
        const std::vector<uint32_t>& L = mesh.polygons[p];
        const std::vector<Vec2>& U = mesh.polygonUVs[p];
        if (U.size() != n) {
            return false;
        }
        const int pos1 = e1.kind == 2 ? -1 : CornerIndex(p, v1);
        const int pos2 = e2.kind == 2 ? -1 : CornerIndex(p, v2);
        if ((e1.kind != 2 && pos1 < 0) || (e2.kind != 2 && pos2 < 0)) {
            return false;
        }
        std::vector<uint32_t> A;
        std::vector<uint32_t> B;
        std::vector<Vec2> UA;
        std::vector<Vec2> UB;
        if (e1.kind != 2 && e2.kind != 2) {
            if (pos1 == pos2) {
                return false;
            }
            const size_t i = static_cast<size_t>(std::min(pos1, pos2));
            const size_t j = static_cast<size_t>(std::max(pos1, pos2));
            for (size_t k = i; k <= j; ++k) {
                A.push_back(L[k]);
                UA.push_back(U[k]);
            }
            for (size_t k = j; k < n; ++k) {
                B.push_back(L[k]);
                UB.push_back(U[k]);
            }
            for (size_t k = 0; k <= i; ++k) {
                B.push_back(L[k]);
                UB.push_back(U[k]);
            }
            if (A.size() < 3 || B.size() < 3) {
                return false;
            }
        } else if (e1.kind == 2) {
            const size_t py = static_cast<size_t>(pos2);
            A.push_back(interior1);
            UA.push_back(interiorUV1);
            for (size_t k = py; k < n; ++k) {
                A.push_back(L[k]);
                UA.push_back(U[k]);
            }
            for (size_t k = 0; k <= py; ++k) {
                A.push_back(L[k]);
                UA.push_back(U[k]);
            }
            const size_t before = (py + n - 1) % n;
            B = {interior1, L[before], v2};
            UB = {interiorUV1, U[before], U[py]};
        } else {
            const size_t px = static_cast<size_t>(pos1);
            A.push_back(L[px]);
            UA.push_back(U[px]);
            for (size_t k = px + 1; k < n; ++k) {
                A.push_back(L[k]);
                UA.push_back(U[k]);
            }
            for (size_t k = 0; k <= px; ++k) {
                A.push_back(L[k]);
                UA.push_back(U[k]);
            }
            A.push_back(interior2);
            UA.push_back(interiorUV2);
            const size_t before = (px + n - 1) % n;
            B = {v1, interior2, L[before]};
            UB = {U[px], interiorUV2, U[before]};
        }
        const uint32_t chordA = e1.kind == 2 ? interior1 : v1;
        const uint32_t chordB = e2.kind == 2 ? interior2 : v2;
        mesh.polygons[p] = std::move(A);
        mesh.polygonUVs[p] = std::move(UA);
        outNewIndex = mesh.polygons.size();
        mesh.polygons.push_back(std::move(B));
        mesh.polygonUVs.push_back(std::move(UB));
        faceOrigin.push_back(faceOrigin[p]);
        faceOwner.push_back(faceOwner[p]);
        chordEdges.insert(MeshEdgeKey(chordA, chordB));
        chordVertices.insert(chordA);
        chordVertices.insert(chordB);
        cutFaces.insert(p);
        cutFaces.insert(outNewIndex);
        ++cutCount;
        return true;
    }

    void ProcessPolygon(size_t p, const Vec2& A, const Vec2& B, int level) {
        if (level > 16 || p >= mesh.polygons.size()) {
            return;
        }
        InsertStationsAt(p);
        if (mesh.polygons[p].size() < 3) {
            return;
        }
        std::vector<MeshKnifeEvent> events;
        ComputeEvents(p, A, B, events);
        if (events.size() < 2) {
            return;
        }
        std::vector<Vec2> loop;
        loop.reserve(mesh.polygons[p].size());
        for (uint32_t vertex : mesh.polygons[p]) {
            loop.push_back(screen[vertex]);
        }
        for (size_t k = 0; k + 1 < events.size(); ++k) {
            const MeshKnifeEvent& e1 = events[k];
            const MeshKnifeEvent& e2 = events[k + 1];
            if (e1.kind == 0 && e2.kind == 0) {
                const int i1 = CornerIndex(p, e1.vertex);
                const int i2 = CornerIndex(p, e2.vertex);
                if (i1 >= 0 && i2 >= 0) {
                    const int n = static_cast<int>(loop.size());
                    const int diff = std::abs(i1 - i2);
                    if (diff == 1 || diff == n - 1) {
                        continue; // the chord already is a polygon edge
                    }
                }
            }
            const float tm = (e1.t + e2.t) * 0.5f;
            if (tm <= 1.0e-5f || tm >= 1.0f - 1.0e-5f) {
                continue;
            }
            const Vec2 mid{A.x + (B.x - A.x) * tm, A.y + (B.y - A.y) * tm};
            if (!MeshPointInPolygon2D(mid, loop)) {
                continue;
            }
            if (view.occlude && view.depthMap != nullptr && view.depthMap->width > 0) {
                const Vec3 midLocal = MeshAdd(MeshScale(e1.local, 0.5f),
                                              MeshScale(e2.local, 0.5f));
                Vec2 midScreen{};
                float midDepth = 0.0f;
                if (MeshProjectWorld(camera, MeshTransformPoint(world, midLocal), midScreen,
                                     &midDepth)) {
                    const std::vector<int> own{faceOrigin[p]};
                    if (view.depthMap->Occluded(midScreen.x, midScreen.y, midDepth, 0.0f,
                                                view.objectKey, &own)) {
                        continue;
                    }
                }
            }
            size_t newIndex = 0;
            if (SplitPolygonAt(p, e1, e2, newIndex)) {
                ProcessPolygon(p, A, B, level + 1);
                ProcessPolygon(newIndex, A, B, level + 1);
                return;
            }
        }
    }

    void ProcessSegment(const Vec2& A, const Vec2& B) {
        const size_t count = mesh.polygons.size();
        for (size_t p = 0; p < count; ++p) {
            ProcessPolygon(p, A, B, 0);
        }
    }
};

MeshKnifeBuild BuildMeshKnife(const SceneObject& object,
                              const std::vector<SceneKnifePoint>& points, bool closed,
                              SceneMeshSelectMode mode, const MeshEditCamera& camera,
                              const Mat4& world, const MeshKnifeCutView& view) {
    MeshKnifeBuild result;
    if (!object.mesh.has_value() || points.size() < 2) {
        return result;
    }
    MeshKnifeBuilder builder;
    builder.mesh = *object.mesh;
    SceneMeshEnsureUVs(builder.mesh);
    builder.camera = camera;
    builder.world = world;
    builder.view = view;
    builder.haveWorldInverse = InvertMat4(world, builder.worldInverse);
    builder.faceOrigin.resize(builder.mesh.polygons.size());
    for (size_t i = 0; i < builder.faceOrigin.size(); ++i) {
        builder.faceOrigin[i] = static_cast<int>(i);
    }
    builder.faceOwner = BuildFaceRendererOwners(object);
    builder.faceOwner.resize(builder.mesh.polygons.size(), 0);
    builder.EnsureScreen();

    std::vector<uint32_t> pointVertices(points.size(), 0);
    for (size_t i = 0; i < points.size(); ++i) {
        const SceneKnifePoint& point = points[i];
        if (point.onEdge) {
            pointVertices[i] = builder.CreateStation(point.edgeKey, point.edgeT);
        } else if (point.onVertex) {
            pointVertices[i] = point.vertex;
        }
    }
    std::vector<Vec2> pointScreen(points.size());
    for (size_t i = 0; i < points.size(); ++i) {
        const SceneKnifePoint& point = points[i];
        if (point.onVertex || point.onEdge) {
            const uint32_t vertex = pointVertices[i];
            if (vertex >= builder.projected.size() || !builder.projected[vertex]) {
                return result;
            }
            pointScreen[i] = builder.screen[vertex];
        } else {
            pointScreen[i] = point.screen;
        }
    }
    const size_t segmentCount = closed ? points.size() : points.size() - 1;
    for (size_t i = 0; i < segmentCount; ++i) {
        const Vec2& A = pointScreen[i];
        const Vec2& B = pointScreen[(i + 1) % points.size()];
        if (std::fabs(A.x - B.x) + std::fabs(A.y - B.y) < 1.0e-4f) {
            continue;
        }
        builder.ProcessSegment(A, B);
    }
    if (builder.cutCount <= 0) {
        return result;
    }
    // Neighbouring faces that were not themselves crossed still share the
    // split edges; insert every station into them so the mesh stays watertight.
    for (size_t p = 0; p < builder.mesh.polygons.size(); ++p) {
        builder.InsertStationsAt(p);
    }
    result.ok = true;
    result.cutCount = builder.cutCount;
    result.newVertexCount = static_cast<int>(builder.newVertices.size());
    result.mesh = std::move(builder.mesh);
    result.renderers = object.meshRenderers;
    if (!result.renderers.empty()) {
        std::vector<std::vector<uint32_t>> owned(result.renderers.size());
        const size_t faceCount =
            std::min(builder.faceOwner.size(), result.mesh.polygons.size());
        for (size_t face = 0; face < faceCount; ++face) {
            const int owner = std::clamp(builder.faceOwner[face], 0,
                                         static_cast<int>(result.renderers.size()) - 1);
            owned[static_cast<size_t>(owner)].push_back(static_cast<uint32_t>(face));
        }
        for (size_t r = 0; r < result.renderers.size(); ++r) {
            result.renderers[r].faces = std::move(owned[r]);
        }
    }
    if (mode == SceneMeshSelectMode::Vertex) {
        for (uint32_t vertex : builder.chordVertices) {
            result.selection.insert(static_cast<int>(vertex));
        }
        for (uint32_t vertex : builder.newVertices) {
            result.selection.insert(static_cast<int>(vertex));
        }
    } else if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(result.mesh);
        for (size_t i = 0; i < edges.size(); ++i) {
            if (builder.chordEdges.count(MeshEdgeKey(edges[i].a, edges[i].b)) > 0) {
                result.selection.insert(static_cast<int>(i));
            }
        }
    } else {
        for (size_t face : builder.cutFaces) {
            if (face < result.mesh.polygons.size()) {
                result.selection.insert(static_cast<int>(face));
            }
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Knife Project-style projection cut.
//
// Every triangle of every selected cutter object is projected along the
// editor camera rays onto the plane of each visible target triangle. A target
// triangle is partitioned into regions by those projected cutter triangles and
// loop outlines (inside the cutter silhouette / outside it). Self-occluded
// target triangles are left unchanged, matching Blender's default Knife
// Project with Cut Through disabled. Positions and UVs are preserved by
// barycentric interpolation.
// ---------------------------------------------------------------------------

struct ProjectionCutTriangle {
    Vec3 w[3]{};
};

struct ProjectionCutSegment {
    Vec3 w[2]{};
};

struct ProjectionCutLoop {
    // Ordered world-space points of a closed wire loop. A convex loop is
    // clipped as one region (rather than decomposed into fan triangles, which
    // can multiply degenerate boundary cells on every triangle pass).
    std::vector<Vec3> points;
};

struct MeshProjectionCutBuild {
    bool ok = false;
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
    std::set<int> selection;
    int cutCount = 0;
};

namespace {

float ProjectionCutSignedArea(const std::vector<Vec2>& polygon) {
    float twiceArea = 0.0f;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % polygon.size()];
        twiceArea += a.x * b.y - b.x * a.y;
    }
    return twiceArea * 0.5f;
}

void ProjectionCutBounds(const std::vector<Vec2>& polygon, float& minX, float& minY,
                         float& maxX, float& maxY) {
    minX = minY = std::numeric_limits<float>::max();
    maxX = maxY = -std::numeric_limits<float>::max();
    for (const Vec2& point : polygon) {
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }
}

bool ProjectionCutBoundsOverlap(const std::vector<Vec2>& a, const std::vector<Vec2>& b) {
    float aminX = 0.0f;
    float aminY = 0.0f;
    float amaxX = 0.0f;
    float amaxY = 0.0f;
    float bminX = 0.0f;
    float bminY = 0.0f;
    float bmaxX = 0.0f;
    float bmaxY = 0.0f;
    ProjectionCutBounds(a, aminX, aminY, amaxX, amaxY);
    ProjectionCutBounds(b, bminX, bminY, bmaxX, bmaxY);
    constexpr float kMargin = 1.0e-6f;
    return amaxX >= bminX - kMargin && amaxY >= bminY - kMargin &&
           bmaxX >= aminX - kMargin && bmaxY >= aminY - kMargin;
}

// Sutherland-Hodgman against one directed half-plane.  With keepLeft the
// result is the part of `polygon` inside the edge a->b; otherwise it is the
// part on the other side.  The corner list is kept duplicate-free at the
// crossing points so convex cells stay clean even at high DPI.
void ProjectionCutClipHalfPlane(const std::vector<Vec2>& polygon, const Vec2& a,
                                const Vec2& b, bool keepLeft,
                                std::vector<Vec2>& out) {
    out.clear();
    if (polygon.size() < 3) {
        return;
    }
    const float edgeX = b.x - a.x;
    const float edgeY = b.y - a.y;
    const auto side = [&](const Vec2& p) {
        const float value = edgeX * (p.y - a.y) - edgeY * (p.x - a.x);
        return keepLeft ? value : -value;
    };
    constexpr float kEpsilon = 1.0e-7f;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const Vec2& s = polygon[i];
        const Vec2& e = polygon[(i + 1) % polygon.size()];
        const float ds = side(s);
        const float de = side(e);
        const bool insideS = ds >= -kEpsilon;
        const bool insideE = de >= -kEpsilon;
        if (insideS != insideE) {
            const float denom = ds - de;
            const float t = std::fabs(denom) > 1.0e-12f
                                ? std::clamp(ds / denom, 0.0f, 1.0f)
                                : 0.0f;
            out.push_back({s.x + (e.x - s.x) * t, s.y + (e.y - s.y) * t});
        }
        if (insideE) {
            out.push_back(e);
        }
    }
    // Remove consecutive duplicates (including the closing couple).
    std::vector<Vec2> unique;
    unique.reserve(out.size());
    for (const Vec2& point : out) {
        if (unique.empty() ||
            std::fabs(unique.back().x - point.x) + std::fabs(unique.back().y - point.y) >
                1.0e-7f) {
            unique.push_back(point);
        }
    }
    if (unique.size() > 1 &&
        std::fabs(unique.front().x - unique.back().x) +
                std::fabs(unique.front().y - unique.back().y) <=
            1.0e-7f) {
        unique.pop_back();
    }
    out = std::move(unique);
}

void ProjectionCutClipConvex(const std::vector<Vec2>& polygon,
                             const std::vector<Vec2>& convex,
                             std::vector<Vec2>& out) {
    out = polygon;
    for (size_t i = 0; i < convex.size() && out.size() >= 3; ++i) {
        std::vector<Vec2> next;
        ProjectionCutClipHalfPlane(out, convex[i], convex[(i + 1) % convex.size()],
                                   true, next);
        out = std::move(next);
    }
    if (std::fabs(ProjectionCutSignedArea(out)) <= 1.0e-8f) {
        out.clear();
    }
}

// Partition convex `polygon` into `inside` (the part covered by convex `clip`)
// and disjoint `outside` pieces.  The outside pieces are produced by clipping
// against the previous clip half-planes but the current opposite half-plane,
// so their union is exactly polygon \ clip and no cell is duplicated.
void ProjectionCutSplitByConvex(const std::vector<Vec2>& polygon,
                                const std::vector<Vec2>& clip,
                                std::vector<std::vector<Vec2>>& inside,
                                std::vector<std::vector<Vec2>>& outside) {
    std::vector<Vec2> in;
    ProjectionCutClipConvex(polygon, clip, in);
    if (!in.empty()) {
        inside.push_back(std::move(in));
    }
    std::vector<Vec2> remaining = polygon;
    for (size_t i = 0; i < clip.size() && remaining.size() >= 3; ++i) {
        std::vector<Vec2> piece;
        ProjectionCutClipHalfPlane(remaining, clip[i], clip[(i + 1) % clip.size()],
                                   false, piece);
        if (piece.size() >= 3 && std::fabs(ProjectionCutSignedArea(piece)) > 1.0e-8f) {
            outside.push_back(std::move(piece));
        }
        std::vector<Vec2> next;
        ProjectionCutClipHalfPlane(remaining, clip[i], clip[(i + 1) % clip.size()],
                                   true, next);
        remaining = std::move(next);
    }
}

float ProjectionCutCross(const Vec2& a, const Vec2& b, const Vec2& c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool ProjectionCutPointInConvex(const std::vector<Vec2>& polygon, const Vec2& point,
                                float tolerance = 1.0e-6f) {
    if (polygon.size() < 3) {
        return false;
    }
    const float orientation = ProjectionCutSignedArea(polygon) >= 0.0f ? 1.0f : -1.0f;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % polygon.size()];
        const float edgeX = b.x - a.x;
        const float edgeY = b.y - a.y;
        const float length = std::sqrt(edgeX * edgeX + edgeY * edgeY);
        if (length <= 1.0e-9f) {
            continue;
        }
        const float side = edgeX * (point.y - a.y) - edgeY * (point.x - a.x);
        if (side * orientation < -tolerance * length) {
            return false;
        }
    }
    return true;
}

Vec2 ProjectionCutLerp(const Vec2& a, const Vec2& b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

bool ProjectionCutPointNear(const Vec2& a, const Vec2& b, float tolerance = 1.0e-5f) {
    return std::fabs(a.x - b.x) + std::fabs(a.y - b.y) <= tolerance;
}

// Adds a bridge endpoint to a convex ring, reusing an existing corner when it
// is the same point. Returns the corner index in the possibly expanded ring.
size_t ProjectionCutInsertRingPoint(std::vector<Vec2>& ring, const Vec2& point) {
    for (size_t i = 0; i < ring.size(); ++i) {
        if (ProjectionCutPointNear(ring[i], point)) {
            return i;
        }
    }
    for (size_t i = 0; i < ring.size(); ++i) {
        const Vec2& a = ring[i];
        const Vec2& b = ring[(i + 1) % ring.size()];
        const float edgeX = b.x - a.x;
        const float edgeY = b.y - a.y;
        const float length = std::sqrt(edgeX * edgeX + edgeY * edgeY);
        if (length <= 1.0e-9f) {
            continue;
        }
        if (std::fabs(ProjectionCutCross(a, b, point)) > 1.0e-5f * length) {
            continue;
        }
        const float along = (point.x - a.x) * edgeX + (point.y - a.y) * edgeY;
        if (along < -1.0e-5f || along > length * length + 1.0e-5f) {
            continue;
        }
        ring.insert(ring.begin() + static_cast<std::ptrdiff_t>(i + 1), point);
        return i + 1;
    }
    return static_cast<size_t>(-1);
}

void ProjectionCutAppendRingPath(std::vector<Vec2>& out, const std::vector<Vec2>& ring,
                                 size_t from, size_t to, bool forward) {
    const size_t count = ring.size();
    size_t index = from;
    out.push_back(ring[index]);
    while (index != to) {
        index = forward ? (index + 1) % count : (index + count - 1) % count;
        out.push_back(ring[index]);
    }
}

bool ProjectionCutAppendOutsidePolygon(const std::vector<Vec2>& polygon,
                                       std::vector<std::vector<Vec2>>& outside) {
    if (polygon.size() < 3 || std::fabs(ProjectionCutSignedArea(polygon)) <= 1.0e-8f) {
        return false;
    }
    std::set<std::pair<long long, long long>> distinct;
    for (const Vec2& point : polygon) {
        distinct.insert({static_cast<long long>(std::llround(point.x * 100000.0f)),
                         static_cast<long long>(std::llround(point.y * 100000.0f))});
    }
    if (distinct.size() != polygon.size()) {
        return false;
    }
    std::vector<Vec2> oriented = polygon;
    if (ProjectionCutSignedArea(oriented) < 0.0f) {
        std::reverse(oriented.begin(), oriented.end());
    }
    outside.push_back(std::move(oriented));
    return true;
}

// Polygon minus an interior convex loop. The annulus has a hole, but a mesh
// polygon cannot repeat a corner or carry a hole loop. Cut the annulus with
// two bridges up to its outer boundary. Prefer a diagonal between existing
// outer corners (the face triangulation diagonal for a quad) so the result
// matches Blender's knife-project topology; fall back to left/right rays when
// the outer polygon is itself a triangle.
bool ProjectionCutAnnulusPolygons(const std::vector<Vec2>& polygon,
                                  const std::vector<Vec2>& hole,
                                  std::vector<std::vector<Vec2>>& outside) {
    const size_t outerCount = polygon.size();
    const size_t holeCount = hole.size();
    if (outerCount < 3 || holeCount < 3) {
        return false;
    }
    const auto ringIndex = [](const std::vector<Vec2>& ring,
                              const Vec2& point) -> size_t {
        for (size_t i = 0; i < ring.size(); ++i) {
            if (ProjectionCutPointNear(ring[i], point)) {
                return i;
            }
        }
        return static_cast<size_t>(-1);
    };

    // Try every non-adjacent outer corner pair as a chord. A chord that
    // crosses the convex hole splits the annulus into exactly two simple
    // polygons with one short bridge on each side of the hole.
    for (size_t i = 0; i < outerCount; ++i) {
        for (size_t j = i + 1; j < outerCount; ++j) {
            if (j == i + 1 || (i == 0 && j + 1 == outerCount)) {
                continue;
            }
            const Vec2& a = polygon[i];
            const Vec2& b = polygon[j];
            const float dx = b.x - a.x;
            const float dy = b.y - a.y;
            std::vector<float> crossings;
            for (size_t k = 0; k < holeCount; ++k) {
                const Vec2& c = hole[k];
                const Vec2& d = hole[(k + 1) % holeCount];
                const float ex = d.x - c.x;
                const float ey = d.y - c.y;
                const float denominator = dx * ey - dy * ex;
                if (std::fabs(denominator) <= 1.0e-10f) {
                    continue;
                }
                const float t = ((c.x - a.x) * ey - (c.y - a.y) * ex) / denominator;
                const float u = ((c.x - a.x) * dy - (c.y - a.y) * dx) / denominator;
                if (t < -1.0e-6f || t > 1.0f + 1.0e-6f || u < -1.0e-6f ||
                    u > 1.0f + 1.0e-6f) {
                    continue;
                }
                crossings.push_back(std::clamp(t, 0.0f, 1.0f));
            }
            std::sort(crossings.begin(), crossings.end());
            crossings.erase(
                std::unique(crossings.begin(), crossings.end(),
                            [](float x, float y) { return std::fabs(x - y) <= 1.0e-6f; }),
                crossings.end());
            if (crossings.size() < 2) {
                continue;
            }
            const float t0 = crossings.front();
            const float t1 = crossings.back();
            const Vec2 h0 = ProjectionCutLerp(a, b, t0);
            const Vec2 h1 = ProjectionCutLerp(a, b, t1);
            if (!ProjectionCutPointInConvex(
                    hole, ProjectionCutLerp(h0, h1, 0.5f))) {
                continue;
            }

            std::vector<Vec2> holeRing = hole;
            if (ProjectionCutInsertRingPoint(holeRing, h0) ==
                    static_cast<size_t>(-1) ||
                ProjectionCutInsertRingPoint(holeRing, h1) ==
                    static_cast<size_t>(-1)) {
                continue;
            }
            // Inserting h1 may have shifted h0's index, so locate both
            // bridge endpoints again in the final expanded ring.
            const size_t hole0 = ringIndex(holeRing, h0);
            const size_t hole1 = ringIndex(holeRing, h1);
            if (hole0 == static_cast<size_t>(-1) ||
                hole1 == static_cast<size_t>(-1) || hole0 == hole1) {
                continue;
            }

            std::vector<std::vector<Vec2>> candidate;
            std::vector<Vec2> first;
            ProjectionCutAppendRingPath(first, polygon, j, i, true);
            ProjectionCutAppendRingPath(first, holeRing, hole0, hole1, false);
            std::vector<Vec2> second;
            ProjectionCutAppendRingPath(second, polygon, i, j, true);
            ProjectionCutAppendRingPath(second, holeRing, hole1, hole0, false);
            // The hole paths include both endpoints, so the closing edge is
            // already the bridge back to the first outer corner.
            if (ProjectionCutAppendOutsidePolygon(first, candidate) &&
                ProjectionCutAppendOutsidePolygon(second, candidate)) {
                outside.insert(outside.end(), std::make_move_iterator(candidate.begin()),
                               std::make_move_iterator(candidate.end()));
                return true;
            }
        }
    }

    // Outer polygon is a triangle (or no corner chord crossed the hole):
    // send a horizontal bridge from each side of the hole to the outer ring.
    size_t rightIndex = 0;
    size_t leftIndex = 0;
    for (size_t k = 1; k < holeCount; ++k) {
        if (hole[k].x > hole[rightIndex].x) {
            rightIndex = k;
        }
        if (hole[k].x < hole[leftIndex].x) {
            leftIndex = k;
        }
    }
    if (rightIndex == leftIndex) {
        return false;
    }
    const auto horizontalHit = [&](float y, float originX, bool toRight,
                                   Vec2& hit) -> bool {
        bool found = false;
        float bestX = toRight ? std::numeric_limits<float>::max()
                              : -std::numeric_limits<float>::max();
        for (size_t k = 0; k < outerCount; ++k) {
            const Vec2& a = polygon[k];
            const Vec2& b = polygon[(k + 1) % outerCount];
            const float dy = b.y - a.y;
            if (std::fabs(dy) <= 1.0e-9f) {
                continue;
            }
            const float t = (y - a.y) / dy;
            if (t < -1.0e-6f || t > 1.0f + 1.0e-6f) {
                continue;
            }
            const float x = a.x + (b.x - a.x) * t;
            if (toRight ? x <= originX + 1.0e-6f : x >= originX - 1.0e-6f) {
                continue;
            }
            if (toRight ? x < bestX : x > bestX) {
                bestX = x;
                hit = {x, y};
                found = true;
            }
        }
        return found;
    };
    Vec2 outerRight{};
    Vec2 outerLeft{};
    if (!horizontalHit(hole[rightIndex].y, hole[rightIndex].x, true, outerRight) ||
        !horizontalHit(hole[leftIndex].y, hole[leftIndex].x, false, outerLeft)) {
        return false;
    }

    std::vector<Vec2> outerRing = polygon;
    if (ProjectionCutInsertRingPoint(outerRing, outerRight) ==
            static_cast<size_t>(-1) ||
        ProjectionCutInsertRingPoint(outerRing, outerLeft) ==
            static_cast<size_t>(-1)) {
        return false;
    }
    const size_t outerRightIndex = ringIndex(outerRing, outerRight);
    const size_t outerLeftIndex = ringIndex(outerRing, outerLeft);
    if (outerRightIndex == static_cast<size_t>(-1) ||
        outerLeftIndex == static_cast<size_t>(-1) ||
        outerRightIndex == outerLeftIndex) {
        return false;
    }

    std::vector<std::vector<Vec2>> candidate;
    std::vector<Vec2> first;
    ProjectionCutAppendRingPath(first, outerRing, outerLeftIndex, outerRightIndex, true);
    ProjectionCutAppendRingPath(first, hole, rightIndex, leftIndex, false);
    std::vector<Vec2> second;
    ProjectionCutAppendRingPath(second, outerRing, outerRightIndex, outerLeftIndex, true);
    ProjectionCutAppendRingPath(second, hole, leftIndex, rightIndex, false);
    if (!ProjectionCutAppendOutsidePolygon(first, candidate) ||
        !ProjectionCutAppendOutsidePolygon(second, candidate)) {
        return false;
    }
    outside.insert(outside.end(), std::make_move_iterator(candidate.begin()),
                   std::make_move_iterator(candidate.end()));
    return true;
}

// Computes polygon \ clip as simple, counter-clockwise polygons for a convex
// clip loop. The old partitioning routine also produced a correct area, but
// emitted every half-plane cell separately. On a triangle that leaves a fan of
// radial edges from every loop vertex; this boundary walk keeps only the real
// region borders and the two bridge edges needed to describe a hole.
bool ProjectionCutSubtractConvex(const std::vector<Vec2>& polygon,
                                 const std::vector<Vec2>& clip,
                                 std::vector<std::vector<Vec2>>& outside) {
    outside.clear();
    if (polygon.size() < 3 || clip.size() < 3) {
        return false;
    }
    std::vector<Vec2> poly = polygon;
    std::vector<Vec2> hole = clip;
    if (ProjectionCutSignedArea(poly) < 0.0f) {
        std::reverse(poly.begin(), poly.end());
    }
    if (ProjectionCutSignedArea(hole) < 0.0f) {
        std::reverse(hole.begin(), hole.end());
    }
    if (std::fabs(ProjectionCutSignedArea(poly)) <= 1.0e-8f ||
        std::fabs(ProjectionCutSignedArea(hole)) <= 1.0e-8f) {
        return false;
    }
    const size_t polyCount = poly.size();
    const size_t holeCount = hole.size();
    std::vector<std::vector<float>> polyParams(polyCount);
    std::vector<std::vector<float>> holeParams(holeCount);
    for (std::vector<float>& params : polyParams) {
        params = {0.0f, 1.0f};
    }
    for (std::vector<float>& params : holeParams) {
        params = {0.0f, 1.0f};
    }

    for (size_t i = 0; i < polyCount; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % polyCount];
        const float rx = b.x - a.x;
        const float ry = b.y - a.y;
        for (size_t j = 0; j < holeCount; ++j) {
            const Vec2& c = hole[j];
            const Vec2& d = hole[(j + 1) % holeCount];
            const float sx = d.x - c.x;
            const float sy = d.y - c.y;
            const float denominator = rx * sy - ry * sx;
            const float qx = c.x - a.x;
            const float qy = c.y - a.y;
            if (std::fabs(denominator) <= 1.0e-10f) {
                // Collinear overlap touches a whole boundary segment at
                // once; the simple two-pointer walk cannot classify it.
                const float qLength = std::sqrt(rx * rx + ry * ry);
                if (qLength > 1.0e-9f &&
                    std::fabs(qx * ry - qy * rx) <= 1.0e-5f * qLength) {
                    const float cAlong = (c.x - a.x) * rx + (c.y - a.y) * ry;
                    const float dAlong = (d.x - a.x) * rx + (d.y - a.y) * ry;
                    const float lengthSquared = rx * rx + ry * ry;
                    if (std::max(cAlong, dAlong) > 1.0e-5f &&
                        std::min(cAlong, dAlong) < lengthSquared - 1.0e-5f) {
                        return false;
                    }
                }
                continue;
            }
            const float t = (qx * sy - qy * sx) / denominator;
            const float u = (qx * ry - qy * rx) / denominator;
            constexpr float kParameterTolerance = 1.0e-6f;
            if (t < -kParameterTolerance || t > 1.0f + kParameterTolerance ||
                u < -kParameterTolerance || u > 1.0f + kParameterTolerance) {
                continue;
            }
            // A clip corner lying exactly on a target edge reports the
            // crossing a few ULPs before/after that corner. Snap those near
            // endpoints or they create an extra zero-length boundary segment
            // and make the outgoing-edge walk look ambiguous.
            const float snappedT =
                t <= 1.0e-5f ? 0.0f : (t >= 1.0f - 1.0e-5f ? 1.0f : t);
            const float snappedU =
                u <= 1.0e-5f ? 0.0f : (u >= 1.0f - 1.0e-5f ? 1.0f : u);
            polyParams[i].push_back(snappedT);
            holeParams[j].push_back(snappedU);
        }
    }

    bool hasSplit = false;
    const auto sortParameters = [&](std::vector<float>& params) {
        std::sort(params.begin(), params.end());
        params.erase(
            std::unique(params.begin(), params.end(),
                        [](float x, float y) { return std::fabs(x - y) <= 1.0e-6f; }),
            params.end());
    };
    for (std::vector<float>& params : polyParams) {
        sortParameters(params);
        for (float value : params) {
            if (value > 1.0e-5f && value < 1.0f - 1.0e-5f) {
                hasSplit = true;
            }
        }
    }
    for (std::vector<float>& params : holeParams) {
        sortParameters(params);
        for (float value : params) {
            if (value > 1.0e-5f && value < 1.0f - 1.0e-5f) {
                hasSplit = true;
            }
        }
    }

    bool clipInsidePoly = true;
    for (const Vec2& point : hole) {
        if (!ProjectionCutPointInConvex(poly, point)) {
            clipInsidePoly = false;
            break;
        }
    }
    bool polyInsideClip = true;
    for (const Vec2& point : poly) {
        if (!ProjectionCutPointInConvex(hole, point)) {
            polyInsideClip = false;
            break;
        }
    }
    if (!hasSplit) {
        if (clipInsidePoly && !polyInsideClip) {
            return ProjectionCutAnnulusPolygons(poly, hole, outside);
        }
        if (polyInsideClip) {
            return true;
        }
        if (!clipInsidePoly) {
            // With no boundary crossing and no containment, the two convex
            // polygons are disjoint and the target triangle is unchanged.
            outside.push_back(poly);
            return true;
        }
        return false;
    }

    struct BoundarySegment {
        Vec2 a;
        Vec2 b;
    };
    std::vector<BoundarySegment> segments;
    for (size_t i = 0; i < polyCount; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % polyCount];
        const std::vector<float>& params = polyParams[i];
        for (size_t k = 0; k + 1 < params.size(); ++k) {
            if (params[k + 1] - params[k] <= 1.0e-7f) {
                continue;
            }
            const Vec2 start = ProjectionCutLerp(a, b, params[k]);
            const Vec2 end = ProjectionCutLerp(a, b, params[k + 1]);
            if (!ProjectionCutPointInConvex(
                    hole, ProjectionCutLerp(start, end, 0.5f))) {
                segments.push_back({start, end});
            }
        }
    }
    for (size_t j = 0; j < holeCount; ++j) {
        const Vec2& a = hole[j];
        const Vec2& b = hole[(j + 1) % holeCount];
        const std::vector<float>& params = holeParams[j];
        for (size_t k = 0; k + 1 < params.size(); ++k) {
            if (params[k + 1] - params[k] <= 1.0e-7f) {
                continue;
            }
            const Vec2 start = ProjectionCutLerp(a, b, params[k]);
            const Vec2 end = ProjectionCutLerp(a, b, params[k + 1]);
            if (ProjectionCutPointInConvex(
                    poly, ProjectionCutLerp(start, end, 0.5f))) {
                // Traverse the hole boundary clockwise so the kept region
                // stays on the left, exactly like the outer boundary walk.
                segments.push_back({end, start});
            }
        }
    }
    if (segments.empty()) {
        return polyInsideClip;
    }
    using PointKey = std::pair<long long, long long>;
    const auto pointKey = [](const Vec2& point) -> PointKey {
        constexpr float kQuantize = 100000.0f;
        return {static_cast<long long>(std::llround(point.x * kQuantize)),
                static_cast<long long>(std::llround(point.y * kQuantize))};
    };
    std::map<PointKey, std::vector<size_t>> outgoing;
    for (size_t i = 0; i < segments.size(); ++i) {
        outgoing[pointKey(segments[i].a)].push_back(i);
    }
    std::vector<bool> used(segments.size(), false);
    std::vector<std::vector<Vec2>> candidates;
    for (size_t startEdge = 0; startEdge < segments.size(); ++startEdge) {
        if (used[startEdge]) {
            continue;
        }
        const PointKey startKey = pointKey(segments[startEdge].a);
        std::vector<Vec2> loop;
        loop.push_back(segments[startEdge].a);
        size_t currentEdge = startEdge;
        size_t guard = 0;
        bool closed = false;
        while (guard++ <= segments.size()) {
            if (used[currentEdge]) {
                return false;
            }
            used[currentEdge] = true;
            const Vec2 end = segments[currentEdge].b;
            const PointKey endKey = pointKey(end);
            if (endKey == startKey) {
                closed = true;
                break;
            }
            loop.push_back(end);
            size_t nextEdge = segments.size();
            for (size_t candidate : outgoing[endKey]) {
                if (used[candidate]) {
                    continue;
                }
                if (nextEdge != segments.size()) {
                    // A tangential touch gives the boundary walk two
                    // possible continuations; use the general cell fallback
                    // rather than risk a crossing loop.
                    return false;
                }
                nextEdge = candidate;
            }
            if (nextEdge == segments.size()) {
                return false;
            }
            currentEdge = nextEdge;
        }
        if (!closed) {
            return false;
        }
        std::vector<Vec2> cleaned;
        cleaned.reserve(loop.size());
        for (const Vec2& point : loop) {
            if (cleaned.empty() || !ProjectionCutPointNear(cleaned.back(), point, 1.0e-6f)) {
                cleaned.push_back(point);
            }
        }
        if (cleaned.size() > 1 &&
            ProjectionCutPointNear(cleaned.front(), cleaned.back(), 1.0e-6f)) {
            cleaned.pop_back();
        }
        if (cleaned.size() < 3) {
            continue;
        }
        std::vector<std::vector<Vec2>> candidate;
        if (!ProjectionCutAppendOutsidePolygon(cleaned, candidate)) {
            return false;
        }
        candidates.insert(candidates.end(), std::make_move_iterator(candidate.begin()),
                          std::make_move_iterator(candidate.end()));
    }
    outside = std::move(candidates);
    return true;
}

struct ProjectionCutOutputPolygon {
    std::vector<uint32_t> polygon;
    std::vector<Vec2> uvs;
};

// The clean loop boolean runs on each triangle of a target face. Adjacent
// triangles both produce an "inside the loop" piece; cancel their shared
// diagonal so a ring in the middle of a quad becomes one n-gon interior
// instead of two half-disks with a visible triangulation seam.
std::vector<ProjectionCutOutputPolygon> ProjectionCutMergeOutputPolygons(
    const std::vector<ProjectionCutOutputPolygon>& pieces) {
    if (pieces.size() <= 1) {
        return pieces;
    }
    const auto directedKey = [](uint32_t a, uint32_t b) {
        return (static_cast<uint64_t>(a) << 32) | b;
    };
    std::map<uint64_t, int> directedCounts;
    for (const ProjectionCutOutputPolygon& piece : pieces) {
        for (size_t i = 0; i < piece.polygon.size(); ++i) {
            ++directedCounts[directedKey(piece.polygon[i],
                                         piece.polygon[(i + 1) % piece.polygon.size()])];
        }
    }
    std::map<uint64_t, int> removals;
    for (const auto& [key, count] : directedCounts) {
        const uint32_t a = static_cast<uint32_t>(key >> 32);
        const uint32_t b = static_cast<uint32_t>(key);
        if (a >= b) {
            continue;
        }
        const auto reverse = directedCounts.find(directedKey(b, a));
        if (reverse == directedCounts.end()) {
            continue;
        }
        const int common = std::min(count, reverse->second);
        if (common > 0) {
            removals[key] = common;
            removals[directedKey(b, a)] = common;
        }
    }
    if (removals.empty()) {
        return pieces;
    }

    std::map<uint32_t, uint32_t> nextVertex;
    std::unordered_map<uint32_t, Vec2> uvByVertex;
    for (const ProjectionCutOutputPolygon& piece : pieces) {
        for (size_t i = 0; i < piece.polygon.size(); ++i) {
            const uint32_t a = piece.polygon[i];
            const uint32_t b = piece.polygon[(i + 1) % piece.polygon.size()];
            uvByVertex.emplace(a, i < piece.uvs.size() ? piece.uvs[i] : Vec2{});
            const uint64_t key = directedKey(a, b);
            const auto removal = removals.find(key);
            if (removal != removals.end() && removal->second > 0) {
                --removal->second;
                continue;
            }
            if (nextVertex.count(a) > 0) {
                // Two boundary loops touching at one corner cannot be
                // represented as one simple polygon; keep the unmerged cells.
                return pieces;
            }
            nextVertex.emplace(a, b);
        }
    }
    if (nextVertex.empty()) {
        return pieces;
    }

    std::vector<ProjectionCutOutputPolygon> merged;
    while (!nextVertex.empty()) {
        const uint32_t start = nextVertex.begin()->first;
        ProjectionCutOutputPolygon polygon;
        uint32_t current = start;
        bool closed = false;
        const size_t remainingEdges = nextVertex.size();
        for (size_t guard = 0; guard <= remainingEdges; ++guard) {
            polygon.polygon.push_back(current);
            const auto uv = uvByVertex.find(current);
            if (uv == uvByVertex.end()) {
                return pieces;
            }
            polygon.uvs.push_back(uv->second);
            const auto next = nextVertex.find(current);
            if (next == nextVertex.end()) {
                return pieces;
            }
            current = next->second;
            nextVertex.erase(next);
            if (current == start) {
                closed = true;
                break;
            }
        }
        if (!closed || polygon.polygon.size() < 3) {
            return pieces;
        }
        std::set<uint32_t> distinct(polygon.polygon.begin(), polygon.polygon.end());
        if (distinct.size() != polygon.polygon.size()) {
            return pieces;
        }
        merged.push_back(std::move(polygon));
    }
    return merged;
}

// Returns the chord cut out of a convex polygon by a wire-edge segment. A
// segment that starts or ends strictly inside the polygon is a partial slit;
// only boundary-to-boundary chords are accepted here. Closed wire loops are
// handled as filled regions before this runs, so their interior is already
// partitioned along the loop.
bool ProjectionCutChordForSegment(const std::vector<Vec2>& polygon, const Vec2& p0,
                                  const Vec2& p1, Vec2& q0, Vec2& q1) {
    if (polygon.size() < 3) {
        return false;
    }
    const Vec2 direction{p1.x - p0.x, p1.y - p0.y};
    if (direction.x * direction.x + direction.y * direction.y <= 1.0e-16f) {
        return false;
    }
    const float orientation = ProjectionCutSignedArea(polygon) >= 0.0f ? 1.0f : -1.0f;
    const auto edgeSide = [&](const Vec2& a, const Vec2& b, const Vec2& p) {
        return orientation * ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x));
    };
    float tMin = 0.0f;
    float tMax = 1.0f;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % polygon.size()];
        const float side0 = edgeSide(a, b, p0);
        const float side1 = edgeSide(a, b, p1);
        const float delta = side1 - side0;
        if (std::fabs(delta) <= 1.0e-12f) {
            if (side0 < -1.0e-7f) {
                return false;
            }
            continue;
        }
        const float t = -side0 / delta;
        if (delta > 0.0f) {
            tMin = std::max(tMin, t);
        } else {
            tMax = std::min(tMax, t);
        }
        if (tMin > tMax) {
            return false;
        }
    }
    if (tMax - tMin <= 1.0e-6f) {
        return false;
    }
    const auto strictlyInside = [&](const Vec2& point) {
        for (size_t i = 0; i < polygon.size(); ++i) {
            const Vec2& a = polygon[i];
            const Vec2& b = polygon[(i + 1) % polygon.size()];
            const float length = std::sqrt((b.x - a.x) * (b.x - a.x) +
                                           (b.y - a.y) * (b.y - a.y));
            if (length <= 1.0e-9f) {
                continue;
            }
            if (edgeSide(a, b, point) / length <= 1.0e-5f) {
                return false;
            }
        }
        return true;
    };
    if ((tMin <= 1.0e-6f && strictlyInside(p0)) ||
        (tMax >= 1.0f - 1.0e-6f && strictlyInside(p1))) {
        return false;
    }
    q0 = {p0.x + direction.x * tMin, p0.y + direction.y * tMin};
    q1 = {p0.x + direction.x * tMax, p0.y + direction.y * tMax};
    return true;
}

void ProjectionCutSplitBySegment(const std::vector<std::vector<Vec2>>& pieces,
                                 const Vec2& p0, const Vec2& p1,
                                 std::vector<std::vector<Vec2>>& out, bool& didSplit) {
    out.clear();
    for (const std::vector<Vec2>& piece : pieces) {
        Vec2 q0{};
        Vec2 q1{};
        if (!ProjectionCutChordForSegment(piece, p0, p1, q0, q1)) {
            out.push_back(piece);
            continue;
        }
        std::vector<Vec2> left;
        std::vector<Vec2> right;
        ProjectionCutClipHalfPlane(piece, q0, q1, true, left);
        ProjectionCutClipHalfPlane(piece, q0, q1, false, right);
        if (left.size() >= 3 && right.size() >= 3 &&
            std::fabs(ProjectionCutSignedArea(left)) > 1.0e-8f &&
            std::fabs(ProjectionCutSignedArea(right)) > 1.0e-8f) {
            out.push_back(std::move(left));
            out.push_back(std::move(right));
            didSplit = true;
        } else {
            out.push_back(piece);
        }
    }
}

// Collects cutter wire geometry. A closed wire loop is a filled cutter outline
// (the 圆环 primitive), so its interior becomes a projection region just like
// a cutter polygon. Open wire chains stay line segments and cut chords across
// the target faces they cross. A convex loop is kept as one clip region (fan
// triangulating a 24+ vertex loop created many numerically duplicate boundary
// cells); non-convex loops fall back to SceneMeshTriangulatePolygon, matching
// the existing n-gon cutter behaviour.
void AppendProjectionCutWireGeometry(const SceneMesh& mesh, const Mat4& world,
                                     std::vector<ProjectionCutTriangle>& triangles,
                                     std::vector<ProjectionCutLoop>& loops,
                                     std::vector<ProjectionCutSegment>& segments,
                                     size_t maxTriangles) {
    const size_t vertexCount = mesh.vertices.size();
    if (vertexCount == 0 || mesh.wireEdges.empty()) {
        return;
    }
    const auto edgeKey = [](uint32_t a, uint32_t b) {
        const uint32_t low = std::min(a, b);
        const uint32_t high = std::max(a, b);
        return (static_cast<uint64_t>(low) << 32) | high;
    };
    struct WireEdge {
        uint32_t a = 0;
        uint32_t b = 0;
    };
    std::vector<WireEdge> edges;
    std::vector<std::vector<uint32_t>> adjacency(vertexCount);
    std::set<uint64_t> seen;
    for (const SceneMeshEdge& wire : mesh.wireEdges) {
        if (wire.a == wire.b || wire.a >= vertexCount || wire.b >= vertexCount) {
            continue;
        }
        const uint64_t key = edgeKey(wire.a, wire.b);
        if (!seen.insert(key).second) {
            continue;
        }
        edges.push_back({wire.a, wire.b});
        adjacency[wire.a].push_back(wire.b);
        adjacency[wire.b].push_back(wire.a);
    }
    std::set<uint64_t> processed;
    std::set<uint64_t> loopEdges;
    for (const WireEdge& edge : edges) {
        const uint64_t startKey = edgeKey(edge.a, edge.b);
        if (processed.count(startKey) > 0) {
            continue;
        }
        std::vector<uint32_t> loop;
        std::vector<uint64_t> walk;
        loop.push_back(edge.a);
        uint32_t previous = edge.a;
        uint32_t current = edge.b;
        processed.insert(startKey);
        walk.push_back(startKey);
        bool closed = false;
        for (size_t guard = 0; guard <= edges.size(); ++guard) {
            if (current == edge.a) {
                closed = loop.size() >= 3;
                break;
            }
            if (adjacency[current].size() != 2) {
                break;
            }
            loop.push_back(current);
            const uint32_t next = adjacency[current][0] == previous
                                      ? adjacency[current][1]
                                      : adjacency[current][0];
            const uint64_t key = edgeKey(current, next);
            if (processed.count(key) > 0) {
                break;
            }
            processed.insert(key);
            walk.push_back(key);
            previous = current;
            current = next;
        }
        if (!closed) {
            continue;
        }
        loopEdges.insert(walk.begin(), walk.end());
        Vec3 newell{};
        for (size_t i = 0; i < loop.size(); ++i) {
            const Vec3& current = mesh.vertices[loop[i]];
            const Vec3& next = mesh.vertices[loop[(i + 1) % loop.size()]];
            newell.x += (current.y - next.y) * (current.z + next.z);
            newell.y += (current.z - next.z) * (current.x + next.x);
            newell.z += (current.x - next.x) * (current.y + next.y);
        }
        const float ax = std::fabs(newell.x);
        const float ay = std::fabs(newell.y);
        const float az = std::fabs(newell.z);
        std::vector<Vec2> planar;
        planar.reserve(loop.size());
        for (uint32_t index : loop) {
            const Vec3& p = mesh.vertices[index];
            if (az >= ax && az >= ay) {
                planar.push_back({p.x, p.y});
            } else if (ay >= ax) {
                planar.push_back({p.x, p.z});
            } else {
                planar.push_back({p.y, p.z});
            }
        }
        const float signedArea = ProjectionCutSignedArea(planar);
        bool convex = std::fabs(signedArea) > 1.0e-12f;
        if (convex) {
            const float orientation = signedArea > 0.0f ? 1.0f : -1.0f;
            for (size_t i = 0; i < planar.size() && convex; ++i) {
                const Vec2& a = planar[(i + planar.size() - 1) % planar.size()];
                const Vec2& b = planar[i];
                const Vec2& c = planar[(i + 1) % planar.size()];
                const float cross =
                    (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
                if (cross * orientation < -1.0e-7f) {
                    convex = false;
                }
            }
        }
        if (convex) {
            ProjectionCutLoop cutLoop;
            cutLoop.points.reserve(loop.size());
            for (uint32_t index : loop) {
                cutLoop.points.push_back(MeshTransformPoint(world, mesh.vertices[index]));
            }
            loops.push_back(std::move(cutLoop));
            continue;
        }
        const std::vector<uint32_t> loopTriangles =
            SceneMeshTriangulatePolygon(mesh.vertices, loop);
        for (size_t i = 0; i + 2 < loopTriangles.size() &&
                           triangles.size() < maxTriangles;
             i += 3) {
            ProjectionCutTriangle triangle;
            bool valid = true;
            for (int k = 0; k < 3; ++k) {
                const uint32_t index = loopTriangles[i + static_cast<size_t>(k)];
                if (index >= vertexCount) {
                    valid = false;
                    break;
                }
                triangle.w[k] = MeshTransformPoint(world, mesh.vertices[index]);
            }
            if (valid) {
                triangles.push_back(triangle);
            }
        }
    }
    for (const WireEdge& edge : edges) {
        if (loopEdges.count(edgeKey(edge.a, edge.b)) > 0) {
            continue;
        }
        ProjectionCutSegment segment;
        segment.w[0] = MeshTransformPoint(world, mesh.vertices[edge.a]);
        segment.w[1] = MeshTransformPoint(world, mesh.vertices[edge.b]);
        segments.push_back(segment);
    }
}

bool ProjectionCutRayHitsTriangle(const Vec3& origin, const Vec3& direction,
                                  const ProjectionCutTriangle& triangle, float& distance) {
    const Vec3& a = triangle.w[0];
    const Vec3& b = triangle.w[1];
    const Vec3& c = triangle.w[2];
    const Vec3 edge1 = MeshSub(b, a);
    const Vec3 edge2 = MeshSub(c, a);
    const Vec3 p = MeshCross(direction, edge2);
    const float determinant = MeshDot(edge1, p);
    if (std::fabs(determinant) <= 1.0e-10f) {
        return false;
    }
    const float inverse = 1.0f / determinant;
    const Vec3 offset = MeshSub(origin, a);
    const float u = MeshDot(offset, p) * inverse;
    if (u < -1.0e-5f || u > 1.0f + 1.0e-5f) {
        return false;
    }
    const Vec3 q = MeshCross(offset, edge1);
    const float v = MeshDot(direction, q) * inverse;
    if (v < -1.0e-5f || u + v > 1.0f + 1.0e-5f) {
        return false;
    }
    distance = MeshDot(edge2, q) * inverse;
    return true;
}

// Ray visibility for one sample inside a target triangle. Orthographic rays
// start on the camera plane at a point aligned with the sample; perspective
// rays start at the eye. Any target triangle strictly before the sample is an
// occluder. The sample triangle itself is hit at exactly its own depth and is
// therefore not an occluder.
bool ProjectionCutSampleVisible(
    const MeshEditCamera& camera, const Vec3& sample,
    const std::vector<ProjectionCutTriangle>& occluders) {
    Vec3 origin{};
    Vec3 direction{};
    float sampleDistance = 0.0f;
    if (camera.perspective) {
        const Vec3 toSample = MeshSub(sample, camera.eye);
        sampleDistance = std::sqrt(MeshDot(toSample, toSample));
        if (sampleDistance <= camera.nearPlane ||
            sampleDistance <= 1.0e-6f) {
            return false;
        }
        origin = camera.eye;
        direction = MeshScale(toSample, 1.0f / sampleDistance);
    } else {
        sampleDistance = MeshDot(MeshSub(sample, camera.eye), camera.forward);
        if (sampleDistance <= camera.nearPlane) {
            return false;
        }
        direction = camera.forward;
        origin = MeshSub(sample, MeshScale(direction, sampleDistance));
    }
    const float depthEpsilon = std::max(1.0e-4f, sampleDistance * 1.0e-4f);
    for (const ProjectionCutTriangle& triangle : occluders) {
        float distance = 0.0f;
        if (ProjectionCutRayHitsTriangle(origin, direction, triangle, distance) &&
            distance > 1.0e-4f && distance < sampleDistance - depthEpsilon) {
            return false;
        }
    }
    return true;
}

// Knife Project's default (non-"Cut Through") behaviour: only target geometry
// that is not hidden by an earlier target surface receives the projected cut.
// Visibility is purely depth-based (a visible back-face still counts, as in
// Blender), and a face with any visible interior sample is processed. Test the
// centroid and three interior points so partly occluded faces still count.
bool ProjectionCutTriangleVisible(
    const MeshEditCamera& camera, const Vec3& a, const Vec3& b, const Vec3& c,
    const std::vector<ProjectionCutTriangle>& occluders) {
    const Vec3 centre = MeshScale(MeshAdd(MeshAdd(a, b), c), 1.0f / 3.0f);
    const Vec3 samples[4] = {
        centre,
        MeshAdd(MeshScale(centre, 0.65f), MeshScale(a, 0.35f)),
        MeshAdd(MeshScale(centre, 0.65f), MeshScale(b, 0.35f)),
        MeshAdd(MeshScale(centre, 0.65f), MeshScale(c, 0.35f)),
    };
    for (const Vec3& sample : samples) {
        if (ProjectionCutSampleVisible(camera, sample, occluders)) {
            return true;
        }
    }
    return false;
}

} // namespace

MeshProjectionCutBuild BuildMeshProjectionCut(
    const SceneObject& target, const SceneDocument& document,
    const std::vector<const SceneObject*>& cutters, SceneMeshSelectMode mode,
    const MeshEditCamera& camera, const Mat4& targetWorld) {
    MeshProjectionCutBuild result;
    if (!target.mesh.has_value() || target.mesh->vertices.empty() ||
        target.mesh->polygons.empty() || cutters.empty()) {
        return result;
    }
    SceneMesh old = *target.mesh;
    SceneMeshEnsureUVs(old);
    const std::vector<int> owners = BuildFaceRendererOwners(target);
    std::vector<ProjectionCutTriangle> cutterTriangles;
    std::vector<ProjectionCutLoop> cutterLoops;
    std::vector<ProjectionCutSegment> cutterSegments;
    constexpr size_t kMaxCutterTriangles = 60000;
    for (const SceneObject* cutter : cutters) {
        if (!cutter || !cutter->mesh.has_value() || cutter->id == target.id) {
            continue;
        }
        const SceneMesh& cutterMesh = *cutter->mesh;
        const Mat4 cutterWorld = document.WorldMatrix(cutter->id);
        for (const std::vector<uint32_t>& polygon : cutterMesh.polygons) {
            if (polygon.size() < 3 || cutterTriangles.size() >= kMaxCutterTriangles) {
                continue;
            }
            const std::vector<uint32_t> triangles =
                SceneMeshTriangulatePolygon(cutterMesh.vertices, polygon);
            for (size_t t = 0; t + 2 < triangles.size() &&
                               cutterTriangles.size() < kMaxCutterTriangles;
                 t += 3) {
                ProjectionCutTriangle triangle;
                bool valid = true;
                for (int k = 0; k < 3; ++k) {
                    const uint32_t index = triangles[t + static_cast<size_t>(k)];
                    if (index >= cutterMesh.vertices.size()) {
                        valid = false;
                        break;
                    }
                    triangle.w[k] =
                        MeshTransformPoint(cutterWorld, cutterMesh.vertices[index]);
                }
                if (valid) {
                    cutterTriangles.push_back(triangle);
                }
            }
        }
        AppendProjectionCutWireGeometry(cutterMesh, cutterWorld, cutterTriangles,
                                        cutterLoops, cutterSegments, kMaxCutterTriangles);
    }
    if (cutterTriangles.empty() && cutterLoops.empty() && cutterSegments.empty()) {
        return result;
    }

    // Every original target triangle doubles as an occluder for the visibility
    // test below. It is also the depth reference for an unmodified fallback
    // triangle, so hidden surfaces stay untouched.
    std::vector<ProjectionCutTriangle> targetTriangles;
    targetTriangles.reserve(old.polygons.size() * 2);
    for (const std::vector<uint32_t>& polygon : old.polygons) {
        const std::vector<uint32_t> triangleIndices =
            SceneMeshTriangulatePolygon(old.vertices, polygon);
        for (size_t t = 0; t + 2 < triangleIndices.size(); t += 3) {
            ProjectionCutTriangle triangle;
            bool valid = true;
            for (int k = 0; k < 3; ++k) {
                const uint32_t index = triangleIndices[t + static_cast<size_t>(k)];
                if (index >= old.vertices.size()) {
                    valid = false;
                    break;
                }
                triangle.w[k] = MeshTransformPoint(targetWorld, old.vertices[index]);
            }
            if (valid) {
                targetTriangles.push_back(triangle);
            }
        }
    }

    // Screen-space bounds of every cutter feature. A target triangle whose
    // projected bounds miss the cutter entirely cannot be changed, so it can
    // skip both the splitter and the visibility ray tests.
    bool cutterScreenComplete = true;
    bool cutterScreenAny = false;
    float cutterMinX = std::numeric_limits<float>::max();
    float cutterMinY = std::numeric_limits<float>::max();
    float cutterMaxX = -std::numeric_limits<float>::max();
    float cutterMaxY = -std::numeric_limits<float>::max();
    const auto includeCutterScreenPoint = [&](const Vec3& point) {
        Vec2 screen{};
        if (!MeshProjectWorld(camera, point, screen)) {
            cutterScreenComplete = false;
            return;
        }
        cutterScreenAny = true;
        cutterMinX = std::min(cutterMinX, screen.x);
        cutterMinY = std::min(cutterMinY, screen.y);
        cutterMaxX = std::max(cutterMaxX, screen.x);
        cutterMaxY = std::max(cutterMaxY, screen.y);
    };
    for (const ProjectionCutTriangle& triangle : cutterTriangles) {
        includeCutterScreenPoint(triangle.w[0]);
        includeCutterScreenPoint(triangle.w[1]);
        includeCutterScreenPoint(triangle.w[2]);
    }
    for (const ProjectionCutLoop& loop : cutterLoops) {
        for (const Vec3& point : loop.points) {
            includeCutterScreenPoint(point);
        }
    }
    for (const ProjectionCutSegment& segment : cutterSegments) {
        includeCutterScreenPoint(segment.w[0]);
        includeCutterScreenPoint(segment.w[1]);
    }
    const bool useCutterScreenBounds = cutterScreenComplete && cutterScreenAny;

    SceneMesh next;
    next.smoothShading = old.smoothShading;
    next.autoSmoothAngle = old.autoSmoothAngle;
    std::vector<int> outOwner;
    std::map<std::tuple<long long, long long, long long>, uint32_t> vertexMap;
    std::vector<std::tuple<long long, long long, long long>> faceVertexKeys;
    const auto vertexIndex = [&](const Vec3& local) -> uint32_t {
        constexpr float kQuantize = 100000.0f;
        const auto key = std::make_tuple(
            static_cast<long long>(std::llround(local.x * kQuantize)),
            static_cast<long long>(std::llround(local.y * kQuantize)),
            static_cast<long long>(std::llround(local.z * kQuantize)));
        const auto found = vertexMap.find(key);
        if (found != vertexMap.end()) {
            return found->second;
        }
        const uint32_t index = static_cast<uint32_t>(next.vertices.size());
        next.vertices.push_back(local);
        vertexMap.emplace(key, index);
        faceVertexKeys.push_back(key);
        return index;
    };

    bool didSplit = false;
    const size_t oldPolygonCount = old.polygons.size();
    std::vector<Vec2> targetScreen(3);
    const bool cleanSingleLoop =
        cutterTriangles.empty() && cutterSegments.empty() &&
        cutterLoops.size() == 1 && cutterLoops.front().points.size() >= 3;
    for (size_t face = 0; face < old.polygons.size(); ++face) {
        const std::vector<uint32_t>& polygon = old.polygons[face];
        if (polygon.size() < 3) {
            continue;
        }
        const size_t faceVertexStart = next.vertices.size();
        const size_t facePolygonStart = next.polygons.size();
        const size_t faceUVStart = next.polygonUVs.size();
        const size_t faceOwnerStart = outOwner.size();
        faceVertexKeys.clear();
        bool faceSplit = false;
        const std::vector<uint32_t> triangles =
            SceneMeshTriangulatePolygon(old.vertices, polygon);
        const std::vector<Vec2>& faceUVs =
            face < old.polygonUVs.size() ? old.polygonUVs[face] : std::vector<Vec2>{};
        std::vector<ProjectionCutOutputPolygon> pendingLoopInterior;
        for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
            int corners[3] = {-1, -1, -1};
            Vec3 local[3];
            Vec3 world[3];
            Vec2 uv[3];
            bool valid = true;
            for (int k = 0; k < 3; ++k) {
                const uint32_t vertex = triangles[t + static_cast<size_t>(k)];
                if (vertex >= old.vertices.size()) {
                    valid = false;
                    break;
                }
                for (size_t c = 0; c < polygon.size(); ++c) {
                    if (polygon[c] == vertex) {
                        corners[k] = static_cast<int>(c);
                        break;
                    }
                }
                if (corners[k] < 0 || static_cast<size_t>(corners[k]) >= faceUVs.size()) {
                    valid = false;
                    break;
                }
                local[k] = old.vertices[vertex];
                world[k] = MeshTransformPoint(targetWorld, local[k]);
                uv[k] = faceUVs[static_cast<size_t>(corners[k])];
            }
            if (!valid) {
                continue;
            }
            const auto appendFallbackTriangle = [&]() {
                std::vector<uint32_t> triangle;
                triangle.reserve(3);
                for (int k = 0; k < 3; ++k) {
                    triangle.push_back(vertexIndex(local[k]));
                }
                if (triangle[0] == triangle[1] || triangle[1] == triangle[2] ||
                    triangle[0] == triangle[2]) {
                    return;
                }
                next.polygons.push_back(std::move(triangle));
                next.polygonUVs.push_back({uv[0], uv[1], uv[2]});
                outOwner.push_back(face < owners.size() ? owners[face] : 0);
            };
            // An edge-on (or otherwise non-projectable) face has no usable
            // projected area, but it must still survive the cut unchanged.
            if (!MeshProjectWorld(camera, world[0], targetScreen[0]) ||
                !MeshProjectWorld(camera, world[1], targetScreen[1]) ||
                !MeshProjectWorld(camera, world[2], targetScreen[2])) {
                appendFallbackTriangle();
                continue;
            }
            const float screenArea =
                (targetScreen[1].x - targetScreen[0].x) *
                    (targetScreen[2].y - targetScreen[0].y) -
                (targetScreen[1].y - targetScreen[0].y) *
                    (targetScreen[2].x - targetScreen[0].x);
            if (std::fabs(screenArea) < 1.0e-3f) {
                appendFallbackTriangle();
                continue;
            }
            if (useCutterScreenBounds) {
                const float targetMinX =
                    std::min(targetScreen[0].x,
                             std::min(targetScreen[1].x, targetScreen[2].x));
                const float targetMinY =
                    std::min(targetScreen[0].y,
                             std::min(targetScreen[1].y, targetScreen[2].y));
                const float targetMaxX =
                    std::max(targetScreen[0].x,
                             std::max(targetScreen[1].x, targetScreen[2].x));
                const float targetMaxY =
                    std::max(targetScreen[0].y,
                             std::max(targetScreen[1].y, targetScreen[2].y));
                constexpr float kScreenMargin = 1.0f;
                if (targetMaxX < cutterMinX - kScreenMargin ||
                    targetMaxY < cutterMinY - kScreenMargin ||
                    targetMinX > cutterMaxX + kScreenMargin ||
                    targetMinY > cutterMaxY + kScreenMargin) {
                    appendFallbackTriangle();
                    continue;
                }
            }
            const Vec3 edge01 = MeshSub(world[1], world[0]);
            const Vec3 edge02 = MeshSub(world[2], world[0]);
            const Vec3 rawNormal = MeshCross(edge01, edge02);
            const float normalLength = std::sqrt(MeshDot(rawNormal, rawNormal));
            if (normalLength < 1.0e-10f) {
                appendFallbackTriangle();
                continue;
            }
            const Vec3 planeNormal = MeshScale(rawNormal, 1.0f / normalLength);
            const float edge01Length = std::sqrt(MeshDot(edge01, edge01));
            if (edge01Length < 1.0e-10f) {
                appendFallbackTriangle();
                continue;
            }
            const Vec3 planeU = MeshScale(edge01, 1.0f / edge01Length);
            const Vec3 planeV = MeshCross(planeNormal, planeU);
            const auto toPlane = [&](const Vec3& point) {
                const Vec3 offset = MeshSub(point, world[0]);
                return Vec2{MeshDot(offset, planeU), MeshDot(offset, planeV)};
            };
            const auto projectToPlane = [&](const Vec3& point, Vec2& out) {
                Vec3 rayOrigin;
                Vec3 rayDirection;
                if (camera.perspective) {
                    const Vec3 relative = MeshSub(point, camera.eye);
                    const float ahead = MeshDot(relative, camera.forward);
                    const float length = std::sqrt(MeshDot(relative, relative));
                    if (ahead <= 1.0e-5f || length <= 1.0e-7f) {
                        return false;
                    }
                    rayOrigin = camera.eye;
                    rayDirection = MeshScale(relative, 1.0f / length);
                } else {
                    rayOrigin = point;
                    rayDirection = camera.forward;
                }
                const float denom = MeshDot(rayDirection, planeNormal);
                if (std::fabs(denom) < 1.0e-7f) {
                    return false;
                }
                const float distance =
                    MeshDot(MeshSub(world[0], rayOrigin), planeNormal) / denom;
                if (camera.perspective && distance <= 1.0e-5f) {
                    return false;
                }
                const Vec3 hit = MeshAdd(rayOrigin, MeshScale(rayDirection, distance));
                out = toPlane(hit);
                return std::isfinite(out.x) && std::isfinite(out.y);
            };

            std::vector<Vec2> original = {Vec2{0.0f, 0.0f},
                                          Vec2{edge01Length, 0.0f},
                                          toPlane(world[2])};
            const float denom = 2.0f * ProjectionCutSignedArea(original);
            const auto pieceToPolygon =
                [&](const std::vector<Vec2>& piece, std::vector<uint32_t>& outPolygon,
                    std::vector<Vec2>& outUVs) -> bool {
                outPolygon.clear();
                outUVs.clear();
                if (piece.size() < 3 || std::fabs(denom) <= 1.0e-10f) {
                    return false;
                }
                outPolygon.reserve(piece.size());
                outUVs.reserve(piece.size());
                bool validPiece = true;
                for (const Vec2& point : piece) {
                    const float w1 =
                        ((point.x - original[0].x) * (original[2].y - original[0].y) -
                         (point.y - original[0].y) *
                             (original[2].x - original[0].x)) /
                        denom;
                    const float w2 =
                        ((original[1].x - original[0].x) * (point.y - original[0].y) -
                         (original[1].y - original[0].y) *
                             (point.x - original[0].x)) /
                        denom;
                    const float w0 = 1.0f - w1 - w2;
                    if (!std::isfinite(w0) || !std::isfinite(w1) ||
                        !std::isfinite(w2)) {
                        validPiece = false;
                        break;
                    }
                    // Clamp only tiny numerical excursions; a real outside
                    // vertex would indicate a bad arrangement and is skipped.
                    const float minW = std::min(w0, std::min(w1, w2));
                    if (minW < -1.0e-3f) {
                        validPiece = false;
                        break;
                    }
                    const float c0 = std::max(0.0f, w0);
                    const float c1 = std::max(0.0f, w1);
                    const float c2 = std::max(0.0f, w2);
                    const float sum = c0 + c1 + c2;
                    if (sum <= 1.0e-8f) {
                        validPiece = false;
                        break;
                    }
                    const Vec3 localPoint = MeshScale(
                        MeshAdd(MeshAdd(MeshScale(local[0], c0), MeshScale(local[1], c1)),
                                MeshScale(local[2], c2)),
                        1.0f / sum);
                    const Vec2 uvPoint{
                        (uv[0].x * c0 + uv[1].x * c1 + uv[2].x * c2) / sum,
                        (uv[0].y * c0 + uv[1].y * c1 + uv[2].y * c2) / sum};
                    if (!std::isfinite(localPoint.x) || !std::isfinite(localPoint.y) ||
                        !std::isfinite(localPoint.z) || !std::isfinite(uvPoint.x) ||
                        !std::isfinite(uvPoint.y)) {
                        validPiece = false;
                        break;
                    }
                    const uint32_t outIndex = vertexIndex(localPoint);
                    // The quantised interning grid can collapse two corners
                    // that the 2D clipper kept (for example where a projected
                    // wire loop crosses a target edge). Drop the duplicate
                    // corner instead of discarding the whole face.
                    if (!outPolygon.empty() && outPolygon.back() == outIndex) {
                        continue;
                    }
                    outPolygon.push_back(outIndex);
                    outUVs.push_back(uvPoint);
                }
                if (outPolygon.size() > 1 && outPolygon.front() == outPolygon.back()) {
                    outPolygon.pop_back();
                    if (!outUVs.empty()) {
                        outUVs.pop_back();
                    }
                }
                if (!validPiece || outPolygon.size() < 3) {
                    return false;
                }
                // A fan-tessellated boundary can retain a tiny corner that
                // rounds to the same interning index; never emit a degenerate
                // polygon with repeated vertices.
                std::set<uint32_t> distinct(outPolygon.begin(), outPolygon.end());
                return distinct.size() == outPolygon.size();
            };
            // Match Blender's default Knife Project (Cut Through off):
            // occluded target triangles are left exactly as they were.
            if (!ProjectionCutTriangleVisible(camera, world[0], world[1], world[2],
                                             targetTriangles)) {
                appendFallbackTriangle();
                continue;
            }
            std::vector<std::vector<Vec2>> pieces;
            pieces.push_back(original);
            for (const ProjectionCutTriangle& cutter : cutterTriangles) {
                std::vector<Vec2> clip(3);
                if (!projectToPlane(cutter.w[0], clip[0]) ||
                    !projectToPlane(cutter.w[1], clip[1]) ||
                    !projectToPlane(cutter.w[2], clip[2])) {
                    continue;
                }
                float area = ProjectionCutSignedArea(clip);
                if (std::fabs(area) <= 1.0e-8f) {
                    continue;
                }
                if (area < 0.0f) {
                    std::swap(clip[1], clip[2]);
                }
                bool overlapsAny = false;
                for (const std::vector<Vec2>& piece : pieces) {
                    if (ProjectionCutBoundsOverlap(piece, clip)) {
                        overlapsAny = true;
                        break;
                    }
                }
                if (!overlapsAny) {
                    continue;
                }
                std::vector<std::vector<Vec2>> nextPieces;
                for (const std::vector<Vec2>& piece : pieces) {
                    if (!ProjectionCutBoundsOverlap(piece, clip)) {
                        nextPieces.push_back(piece);
                        continue;
                    }
                    std::vector<std::vector<Vec2>> inside;
                    std::vector<std::vector<Vec2>> outside;
                    ProjectionCutSplitByConvex(piece, clip, inside, outside);
                    if (!inside.empty() && !outside.empty()) {
                        didSplit = true;
                        faceSplit = true;
                    }
                    for (std::vector<Vec2>& cell : inside) {
                        nextPieces.push_back(std::move(cell));
                    }
                    for (std::vector<Vec2>& cell : outside) {
                        nextPieces.push_back(std::move(cell));
                    }
                }
                pieces.swap(nextPieces);
                if (pieces.empty()) {
                    break;
                }
            }
            for (const ProjectionCutLoop& loop : cutterLoops) {
                if (pieces.empty()) {
                    break;
                }
                if (loop.points.size() < 3) {
                    continue;
                }
                std::vector<Vec2> clip;
                clip.reserve(loop.points.size());
                bool loopValid = true;
                for (const Vec3& point : loop.points) {
                    Vec2 projected{};
                    if (!projectToPlane(point, projected)) {
                        loopValid = false;
                        break;
                    }
                    clip.push_back(projected);
                }
                if (!loopValid) {
                    continue;
                }
                std::vector<Vec2> cleaned;
                cleaned.reserve(clip.size());
                for (const Vec2& point : clip) {
                    if (cleaned.empty() ||
                        std::fabs(cleaned.back().x - point.x) +
                                std::fabs(cleaned.back().y - point.y) >
                            1.0e-7f) {
                        cleaned.push_back(point);
                    }
                }
                if (cleaned.size() > 1 &&
                    std::fabs(cleaned.front().x - cleaned.back().x) +
                            std::fabs(cleaned.front().y - cleaned.back().y) <=
                        1.0e-7f) {
                    cleaned.pop_back();
                }
                const float clipArea = ProjectionCutSignedArea(cleaned);
                if (cleaned.size() < 3 || std::fabs(clipArea) <= 1.0e-8f) {
                    continue;
                }
                if (clipArea < 0.0f) {
                    std::reverse(cleaned.begin(), cleaned.end());
                }
                std::vector<std::vector<Vec2>> nextPieces;
                for (const std::vector<Vec2>& piece : pieces) {
                    if (cleanSingleLoop) {
                        std::vector<std::vector<Vec2>> outside;
                        if (ProjectionCutSubtractConvex(piece, cleaned, outside)) {
                            std::vector<std::vector<Vec2>> inside;
                            std::vector<Vec2> clipped;
                            ProjectionCutClipConvex(piece, cleaned, clipped);
                            if (!clipped.empty()) {
                                inside.push_back(std::move(clipped));
                            }
                            if (!inside.empty() && !outside.empty()) {
                                didSplit = true;
                                faceSplit = true;
                            }
                            for (const std::vector<Vec2>& cell : inside) {
                                ProjectionCutOutputPolygon output;
                                if (pieceToPolygon(cell, output.polygon, output.uvs)) {
                                    pendingLoopInterior.push_back(std::move(output));
                                }
                            }
                            for (std::vector<Vec2>& cell : outside) {
                                nextPieces.push_back(std::move(cell));
                            }
                            continue;
                        }
                    }
                    std::vector<std::vector<Vec2>> inside;
                    std::vector<std::vector<Vec2>> outside;
                    ProjectionCutSplitByConvex(piece, cleaned, inside, outside);
                    if (!inside.empty() && !outside.empty()) {
                        didSplit = true;
                        faceSplit = true;
                    }
                    for (std::vector<Vec2>& cell : inside) {
                        nextPieces.push_back(std::move(cell));
                    }
                    for (std::vector<Vec2>& cell : outside) {
                        nextPieces.push_back(std::move(cell));
                    }
                }
                pieces.swap(nextPieces);
            }
            for (const ProjectionCutSegment& segment : cutterSegments) {
                if (pieces.empty()) {
                    break;
                }
                Vec2 start{};
                Vec2 end{};
                if (!projectToPlane(segment.w[0], start) ||
                    !projectToPlane(segment.w[1], end)) {
                    continue;
                }
                std::vector<std::vector<Vec2>> nextPieces;
                bool segmentSplit = false;
                ProjectionCutSplitBySegment(pieces, start, end, nextPieces, segmentSplit);
                if (segmentSplit) {
                    didSplit = true;
                    faceSplit = true;
                }
                pieces.swap(nextPieces);
            }
            for (const std::vector<Vec2>& piece : pieces) {
                std::vector<uint32_t> outPolygon;
                std::vector<Vec2> outUVs;
                if (!pieceToPolygon(piece, outPolygon, outUVs)) {
                    continue;
                }
                next.polygons.push_back(std::move(outPolygon));
                next.polygonUVs.push_back(std::move(outUVs));
                outOwner.push_back(face < owners.size() ? owners[face] : 0);
            }
        }
        if (!pendingLoopInterior.empty()) {
            std::vector<ProjectionCutOutputPolygon> merged =
                ProjectionCutMergeOutputPolygons(pendingLoopInterior);
            for (ProjectionCutOutputPolygon& output : merged) {
                next.polygons.push_back(std::move(output.polygon));
                next.polygonUVs.push_back(std::move(output.uvs));
                outOwner.push_back(face < owners.size() ? owners[face] : 0);
            }
        }
        if (!faceSplit) {
            // The per-triangle projector tessellates every face it visits so a
            // cut can be applied. If this face was hidden, missed every cutter
            // or was covered without an actual split, discard those temporary
            // triangles and restore the original polygon and its UVs intact.
            next.vertices.resize(faceVertexStart);
            next.polygons.resize(facePolygonStart);
            next.polygonUVs.resize(faceUVStart);
            outOwner.resize(faceOwnerStart);
            for (const std::tuple<long long, long long, long long>& key : faceVertexKeys) {
                vertexMap.erase(key);
            }
            faceVertexKeys.clear();
            std::vector<uint32_t> originalPolygon;
            originalPolygon.reserve(polygon.size());
            for (uint32_t vertex : polygon) {
                originalPolygon.push_back(vertexIndex(old.vertices[vertex]));
            }
            next.polygons.push_back(std::move(originalPolygon));
            next.polygonUVs.push_back(faceUVs);
            outOwner.push_back(face < owners.size() ? owners[face] : 0);
        }
    }
    if (!didSplit || next.polygons.empty()) {
        return result;
    }

    // Wire-only edges keep their geometry; their endpoints are interned with
    // the same map so they follow the new topology.
    for (const SceneMeshEdge& wire : old.wireEdges) {
        if (wire.a >= old.vertices.size() || wire.b >= old.vertices.size() ||
            wire.a == wire.b) {
            continue;
        }
        const uint32_t a = vertexIndex(old.vertices[wire.a]);
        const uint32_t b = vertexIndex(old.vertices[wire.b]);
        if (a != b) {
            next.wireEdges.push_back({a, b});
        }
    }

    result.ok = true;
    result.mesh = std::move(next);
    result.renderers = target.meshRenderers;
    if (!result.renderers.empty()) {
        std::vector<std::vector<uint32_t>> owned(result.renderers.size());
        for (size_t face = 0; face < outOwner.size() &&
                              face < result.mesh.polygons.size();
             ++face) {
            const int owner =
                std::clamp(outOwner[face], 0,
                           static_cast<int>(result.renderers.size()) - 1);
            owned[static_cast<size_t>(owner)].push_back(static_cast<uint32_t>(face));
        }
        for (size_t r = 0; r < result.renderers.size(); ++r) {
            result.renderers[r].faces = std::move(owned[r]);
        }
    }
    if (mode == SceneMeshSelectMode::Vertex) {
        for (size_t i = 0; i < result.mesh.vertices.size(); ++i) {
            result.selection.insert(static_cast<int>(i));
        }
    } else if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(result.mesh);
        for (size_t i = 0; i < edges.size(); ++i) {
            result.selection.insert(static_cast<int>(i));
        }
    } else {
        for (size_t i = 0; i < result.mesh.polygons.size(); ++i) {
            result.selection.insert(static_cast<int>(i));
        }
    }
    result.cutCount = std::max(
        1, static_cast<int>(result.mesh.polygons.size()) -
               static_cast<int>(oldPolygonCount));
    return result;
}

// ---------------------------------------------------------------------------
// Dissolve Edges / Dissolve Faces (Blender's Delete menu alternatives).
// ---------------------------------------------------------------------------

struct MeshDissolveFace {
    std::vector<uint32_t> poly;
    std::vector<Vec2> uv;
    int owner = 0;
};

struct MeshDissolveBuild {
    bool ok = false;
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
    // New polygons created by merging faces (empty for a boundary-edge-only
    // dissolve). The caller maps these to the active selection mode.
    std::set<int> mergedFaces;
    int mergedCount = 0;
};

struct MeshDisjointSet {
    std::vector<int> parent;
    explicit MeshDisjointSet(size_t count) : parent(count) {
        for (size_t i = 0; i < count; ++i) {
            parent[i] = static_cast<int>(i);
        }
    }
    int Find(int x) {
        while (parent[static_cast<size_t>(x)] != x) {
            parent[static_cast<size_t>(x)] = parent[static_cast<size_t>(parent[static_cast<size_t>(x)])];
            x = parent[static_cast<size_t>(x)];
        }
        return x;
    }
    void Unite(int a, int b) {
        a = Find(a);
        b = Find(b);
        if (a != b) {
            parent[static_cast<size_t>(b)] = a;
        }
    }
};

// Dissolving two neighbouring polygons is only geometrically valid while they
// describe one flat region.  In particular, merging two cube sides would make
// a bent n-gon, so keep those faces separate and reject the operation instead.
bool MeshDissolveFacesAreCoplanar(const std::vector<Vec3>& vertices,
                                  const std::vector<size_t>& members,
                                  const std::vector<MeshDissolveFace>& faces) {
    if (members.empty()) {
        return false;
    }
    const std::vector<uint32_t>& first = faces[members.front()].poly;
    const Vec3 normal = MeshPolygonNormalLocal(vertices, first);
    const float normalLength = std::sqrt(MeshDot(normal, normal));
    if (!std::isfinite(normalLength) || normalLength <= 1.0e-8f) {
        return false;
    }
    const Vec3 unitNormal = MeshScale(normal, 1.0f / normalLength);
    const Vec3 origin = vertices[first.front()];
    float extent = 1.0f;
    for (size_t member : members) {
        const std::vector<uint32_t>& polygon = faces[member].poly;
        if (polygon.size() < 3) {
            return false;
        }
        const Vec3 memberNormal = MeshPolygonNormalLocal(vertices, polygon);
        const float memberLength = std::sqrt(MeshDot(memberNormal, memberNormal));
        if (!std::isfinite(memberLength) || memberLength <= 1.0e-8f) {
            return false;
        }
        const float alignment =
            std::fabs(MeshDot(unitNormal, MeshScale(memberNormal, 1.0f / memberLength)));
        if (alignment < 0.9995f) {
            return false;
        }
        for (uint32_t corner : polygon) {
            if (corner >= vertices.size()) {
                return false;
            }
            const Vec3 offset{
                vertices[corner].x - origin.x,
                vertices[corner].y - origin.y,
                vertices[corner].z - origin.z,
            };
            extent = std::max(extent, std::fabs(offset.x));
            extent = std::max(extent, std::fabs(offset.y));
            extent = std::max(extent, std::fabs(offset.z));
            if (std::fabs(MeshDot(unitNormal, offset)) > 1.0e-4f * extent) {
                return false;
            }
        }
    }
    return true;
}

// Cancels interior directed edges of a face region and chains the remaining
// boundary arcs into polygon loops (one per boundary loop).
bool MeshDissolveBuildLoops(const std::vector<MeshDissolveFace>& faces,
                            const std::vector<size_t>& members,
                            std::vector<std::vector<uint32_t>>& loops,
                            std::vector<std::vector<Vec2>>& loopUVs) {
    struct Arc {
        uint32_t a = 0;
        uint32_t b = 0;
        Vec2 uv{};
    };
    std::map<uint64_t, std::vector<Arc>> arcs;
    for (size_t f : members) {
        const std::vector<uint32_t>& poly = faces[f].poly;
        const std::vector<Vec2>& uv = faces[f].uv;
        if (poly.size() < 3 || uv.size() != poly.size()) {
            return false;
        }
        for (size_t i = 0; i < poly.size(); ++i) {
            const Arc arc{poly[i], poly[(i + 1) % poly.size()], uv[i]};
            if (arc.a == arc.b) {
                continue;
            }
            arcs[MeshEdgeKey(arc.a, arc.b)].push_back(arc);
        }
    }
    std::vector<Arc> boundary;
    for (auto& entry : arcs) {
        std::vector<Arc>& list = entry.second;
        std::vector<bool> dead(list.size(), false);
        for (size_t i = 0; i < list.size(); ++i) {
            for (size_t j = i + 1; j < list.size(); ++j) {
                if (!dead[i] && !dead[j] && list[i].a == list[j].b &&
                    list[i].b == list[j].a) {
                    dead[i] = true;
                    dead[j] = true;
                    break;
                }
            }
        }
        for (size_t i = 0; i < list.size(); ++i) {
            if (!dead[i]) {
                boundary.push_back(list[i]);
            }
        }
    }
    if (boundary.empty()) {
        return false; // closed region (no boundary): cannot dissolve
    }
    std::unordered_map<uint32_t, std::vector<size_t>> byStart;
    for (size_t i = 0; i < boundary.size(); ++i) {
        byStart[boundary[i].a].push_back(i);
    }
    std::vector<bool> used(boundary.size(), false);
    for (size_t i = 0; i < boundary.size(); ++i) {
        if (used[i]) {
            continue;
        }
        std::vector<uint32_t> loop;
        std::vector<Vec2> loopUV;
        const uint32_t start = boundary[i].a;
        size_t current = i;
        bool closed = false;
        for (size_t guard = 0; guard <= boundary.size(); ++guard) {
            if (used[current]) {
                return false;
            }
            used[current] = true;
            loop.push_back(boundary[current].a);
            loopUV.push_back(boundary[current].uv);
            const uint32_t next = boundary[current].b;
            if (next == start) {
                closed = true;
                break;
            }
            size_t pick = std::numeric_limits<size_t>::max();
            const auto found = byStart.find(next);
            if (found != byStart.end()) {
                for (size_t candidate : found->second) {
                    if (!used[candidate]) {
                        pick = candidate;
                        break;
                    }
                }
            }
            if (pick == std::numeric_limits<size_t>::max()) {
                break;
            }
            current = pick;
        }
        if (!closed || loop.size() < 3) {
            return false;
        }
        loops.push_back(std::move(loop));
        loopUVs.push_back(std::move(loopUV));
    }
    return !loops.empty();
}

void MeshDissolveAssignRenderers(const SceneObject& object,
                                 const std::vector<int>& faceOwners,
                                 MeshDissolveBuild& result) {
    result.renderers = object.meshRenderers;
    if (result.renderers.empty()) {
        return;
    }
    std::vector<std::vector<uint32_t>> owned(result.renderers.size());
    for (size_t face = 0; face < faceOwners.size() && face < result.mesh.polygons.size();
         ++face) {
        const int owner = std::clamp(faceOwners[face], 0,
                                     static_cast<int>(result.renderers.size()) - 1);
        owned[static_cast<size_t>(owner)].push_back(static_cast<uint32_t>(face));
    }
    for (size_t r = 0; r < result.renderers.size(); ++r) {
        result.renderers[r].faces = std::move(owned[r]);
    }
}

MeshDissolveBuild BuildMeshDissolveEdges(const SceneObject& object,
                                         const std::set<int>& selected) {
    MeshDissolveBuild result;
    if (!object.mesh.has_value()) {
        return result;
    }
    SceneMesh old = *object.mesh;
    SceneMeshEnsureUVs(old);
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(old);
    std::set<uint64_t> selectedKeys;
    for (int index : selected) {
        if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
            selectedKeys.insert(MeshEdgeKey(edges[index].a, edges[index].b));
        }
    }
    if (selectedKeys.empty()) {
        return result;
    }
    std::map<uint64_t, std::vector<size_t>> edgeFaces;
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& poly = old.polygons[p];
        if (poly.size() < 3) {
            continue;
        }
        bool valid = true;
        for (uint32_t corner : poly) {
            if (corner >= old.vertices.size()) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            continue;
        }
        for (size_t i = 0; i < poly.size(); ++i) {
            const uint32_t a = poly[i];
            const uint32_t b = poly[(i + 1) % poly.size()];
            if (a != b) {
                edgeFaces[MeshEdgeKey(a, b)].push_back(p);
            }
        }
    }
    bool boundaryCollapsed = false;
    bool wireRemoved = false;
    MeshDisjointSet dsu(old.vertices.size());
    for (uint64_t key : selectedKeys) {
        const auto found = edgeFaces.find(key);
        const size_t incidence = found == edgeFaces.end() ? 0 : found->second.size();
        if (incidence == 1) {
            dsu.Unite(static_cast<int>(key >> 32),
                      static_cast<int>(key & 0xFFFFFFFFull));
            boundaryCollapsed = true;
        } else if (incidence == 0) {
            wireRemoved = true;
        }
    }
    // Merge the vertices of every selected boundary edge (Blender collapses a
    // boundary edge to one vertex and drops the face corner).
    std::vector<Vec3> sums(old.vertices.size(), Vec3{});
    std::vector<int> counts(old.vertices.size(), 0);
    for (size_t i = 0; i < old.vertices.size(); ++i) {
        const int root = dsu.Find(static_cast<int>(i));
        sums[static_cast<size_t>(root)] =
            MeshAdd(sums[static_cast<size_t>(root)], old.vertices[i]);
        ++counts[static_cast<size_t>(root)];
    }
    std::vector<int> groupIndex(old.vertices.size(), -1);
    std::vector<int> remap(old.vertices.size(), -1);
    SceneMesh collapsed;
    collapsed.smoothShading = old.smoothShading;
    collapsed.autoSmoothAngle = old.autoSmoothAngle;
    for (size_t i = 0; i < old.vertices.size(); ++i) {
        const int root = dsu.Find(static_cast<int>(i));
        if (groupIndex[static_cast<size_t>(root)] < 0) {
            groupIndex[static_cast<size_t>(root)] =
                static_cast<int>(collapsed.vertices.size());
            collapsed.vertices.push_back(MeshScale(
                sums[static_cast<size_t>(root)],
                1.0f / static_cast<float>(std::max(1, counts[static_cast<size_t>(root)]))));
        }
        remap[i] = groupIndex[static_cast<size_t>(root)];
    }
    std::vector<MeshDissolveFace> faces;
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& poly = old.polygons[p];
        if (poly.size() < 3) {
            continue;
        }
        bool valid = true;
        for (uint32_t corner : poly) {
            if (corner >= remap.size()) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            continue;
        }
        MeshDissolveFace face;
        face.owner = p < owners.size() ? owners[p] : 0;
        for (size_t i = 0; i < poly.size(); ++i) {
            const int mapped = remap[poly[i]];
            if (!face.poly.empty() && face.poly.back() == static_cast<uint32_t>(mapped)) {
                continue;
            }
            face.poly.push_back(static_cast<uint32_t>(mapped));
            face.uv.push_back(p < old.polygonUVs.size() && i < old.polygonUVs[p].size()
                                  ? old.polygonUVs[p][i]
                                  : Vec2{});
        }
        while (face.poly.size() > 1 && face.poly.front() == face.poly.back()) {
            face.poly.pop_back();
            face.uv.pop_back();
        }
        if (face.poly.size() < 3) {
            continue;
        }
        faces.push_back(std::move(face));
    }
    std::map<uint64_t, std::vector<size_t>> collapsedEdgeFaces;
    for (size_t f = 0; f < faces.size(); ++f) {
        const std::vector<uint32_t>& poly = faces[f].poly;
        for (size_t i = 0; i < poly.size(); ++i) {
            const uint32_t a = poly[i];
            const uint32_t b = poly[(i + 1) % poly.size()];
            if (a != b) {
                collapsedEdgeFaces[MeshEdgeKey(a, b)].push_back(f);
            }
        }
    }
    // Merge the faces around every selected interior edge. Only edges that
    // had two or more faces before the collapse take part.
    std::set<uint64_t> mergeKeys;
    for (uint64_t key : selectedKeys) {
        const auto found = edgeFaces.find(key);
        if (found == edgeFaces.end() || found->second.size() < 2) {
            continue;
        }
        const uint32_t a = static_cast<uint32_t>(key >> 32);
        const uint32_t b = static_cast<uint32_t>(key & 0xFFFFFFFFull);
        if (a >= remap.size() || b >= remap.size()) {
            continue;
        }
        const uint32_t na = static_cast<uint32_t>(remap[a]);
        const uint32_t nb = static_cast<uint32_t>(remap[b]);
        if (na != nb) {
            mergeKeys.insert(MeshEdgeKey(na, nb));
        }
    }
    MeshDisjointSet faceDsu(faces.size());
    for (uint64_t key : mergeKeys) {
        const auto found = collapsedEdgeFaces.find(key);
        if (found == collapsedEdgeFaces.end()) {
            continue;
        }
        const std::vector<size_t>& list = found->second;
        for (size_t i = 1; i < list.size(); ++i) {
            faceDsu.Unite(static_cast<int>(list[0]), static_cast<int>(list[i]));
        }
    }
    std::map<int, std::vector<size_t>> components;
    for (size_t f = 0; f < faces.size(); ++f) {
        components[faceDsu.Find(static_cast<int>(f))].push_back(f);
    }
    SceneMesh next;
    next.smoothShading = old.smoothShading;
    next.autoSmoothAngle = old.autoSmoothAngle;
    next.vertices = std::move(collapsed.vertices);
    std::vector<int> outOwner;
    for (const auto& entry : components) {
        const std::vector<size_t>& members = entry.second;
        bool merged = members.size() > 1;
        std::vector<std::vector<uint32_t>> loops;
        std::vector<std::vector<Vec2>> loopUVs;
        if (merged && !MeshDissolveBuildLoops(faces, members, loops, loopUVs)) {
            merged = false;
            loops.clear();
            loopUVs.clear();
        }
        if (merged) {
            const int owner = faces[members.front()].owner;
            for (size_t k = 0; k < loops.size(); ++k) {
                result.mergedFaces.insert(static_cast<int>(next.polygons.size()));
                next.polygons.push_back(std::move(loops[k]));
                next.polygonUVs.push_back(std::move(loopUVs[k]));
                outOwner.push_back(owner);
                ++result.mergedCount;
            }
        } else {
            for (size_t f : members) {
                next.polygons.push_back(faces[f].poly);
                next.polygonUVs.push_back(faces[f].uv);
                outOwner.push_back(faces[f].owner);
            }
        }
    }
    // Wire-only edges: dissolved when selected, remapped otherwise.
    std::set<uint64_t> polygonEdges;
    for (const std::vector<uint32_t>& poly : next.polygons) {
        for (size_t i = 0; i < poly.size(); ++i) {
            polygonEdges.insert(MeshEdgeKey(poly[i], poly[(i + 1) % poly.size()]));
        }
    }
    std::set<uint64_t> wireKeys;
    for (const SceneMeshEdge& wire : old.wireEdges) {
        if (wire.a >= remap.size() || wire.b >= remap.size() || wire.a == wire.b) {
            continue;
        }
        if (selectedKeys.count(MeshEdgeKey(wire.a, wire.b)) > 0) {
            continue;
        }
        const uint32_t a = static_cast<uint32_t>(remap[wire.a]);
        const uint32_t b = static_cast<uint32_t>(remap[wire.b]);
        if (a == b) {
            continue;
        }
        const uint64_t key = MeshEdgeKey(a, b);
        if (polygonEdges.count(key) == 0) {
            wireKeys.insert(key);
        }
    }
    for (uint64_t key : wireKeys) {
        next.wireEdges.push_back({static_cast<uint32_t>(key >> 32),
                                  static_cast<uint32_t>(key & 0xFFFFFFFFull)});
    }
    if (result.mergedCount == 0 && !boundaryCollapsed && !wireRemoved) {
        return result;
    }
    result.ok = true;
    result.mesh = std::move(next);
    MeshDissolveAssignRenderers(object, outOwner, result);
    return result;
}

MeshDissolveBuild BuildMeshDissolveFaces(const SceneObject& object,
                                         const std::set<int>& selected) {
    MeshDissolveBuild result;
    if (!object.mesh.has_value()) {
        return result;
    }
    SceneMesh old = *object.mesh;
    SceneMeshEnsureUVs(old);
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    std::set<size_t> chosen;
    for (int index : selected) {
        if (index >= 0 && static_cast<size_t>(index) < old.polygons.size() &&
            old.polygons[static_cast<size_t>(index)].size() >= 3) {
            chosen.insert(static_cast<size_t>(index));
        }
    }
    if (chosen.size() < 2) {
        return result;
    }
    std::vector<MeshDissolveFace> faces(old.polygons.size());
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        faces[p].poly = old.polygons[p];
        faces[p].uv = p < old.polygonUVs.size() ? old.polygonUVs[p] : std::vector<Vec2>{};
        faces[p].owner = p < owners.size() ? owners[p] : 0;
        if (faces[p].uv.size() != faces[p].poly.size()) {
            faces[p].uv.assign(faces[p].poly.size(), Vec2{});
        }
    }
    std::map<uint64_t, std::vector<size_t>> edgeChosen;
    for (size_t p : chosen) {
        const std::vector<uint32_t>& poly = faces[p].poly;
        for (size_t i = 0; i < poly.size(); ++i) {
            const uint32_t a = poly[i];
            const uint32_t b = poly[(i + 1) % poly.size()];
            if (a != b) {
                edgeChosen[MeshEdgeKey(a, b)].push_back(p);
            }
        }
    }
    MeshDisjointSet faceDsu(faces.size());
    for (const auto& entry : edgeChosen) {
        const std::vector<size_t>& list = entry.second;
        for (size_t i = 1; i < list.size(); ++i) {
            faceDsu.Unite(static_cast<int>(list[0]), static_cast<int>(list[i]));
        }
    }
    std::map<int, std::vector<size_t>> components;
    for (size_t p : chosen) {
        components[faceDsu.Find(static_cast<int>(p))].push_back(p);
    }
    std::map<int, std::vector<std::vector<uint32_t>>> componentLoops;
    std::map<int, std::vector<std::vector<Vec2>>> componentLoopUVs;
    for (const auto& entry : components) {
        if (entry.second.size() < 2) {
            continue;
        }
        // A non-planar group must reject the entire dissolve rather than
        // silently merging some faces and leaving a bent n-gon behind.
        if (!MeshDissolveFacesAreCoplanar(old.vertices, entry.second, faces)) {
            return result;
        }
        std::vector<std::vector<uint32_t>> loops;
        std::vector<std::vector<Vec2>> loopUVs;
        if (MeshDissolveBuildLoops(faces, entry.second, loops, loopUVs)) {
            componentLoops[entry.first] = std::move(loops);
            componentLoopUVs[entry.first] = std::move(loopUVs);
        }
    }
    if (componentLoops.empty()) {
        return result;
    }
    SceneMesh next;
    next.smoothShading = old.smoothShading;
    next.autoSmoothAngle = old.autoSmoothAngle;
    next.vertices = old.vertices;
    std::vector<int> outOwner;
    std::set<int> emitted;
    for (size_t p = 0; p < faces.size(); ++p) {
        const bool isChosen = chosen.count(p) > 0;
        if (isChosen) {
            const int root = faceDsu.Find(static_cast<int>(p));
            const auto found = componentLoops.find(root);
            if (found != componentLoops.end()) {
                if (emitted.insert(root).second) {
                    const std::vector<size_t>& members = components[root];
                    const int owner = faces[members.front()].owner;
                    const std::vector<std::vector<uint32_t>>& loops = found->second;
                    const std::vector<std::vector<Vec2>>& loopUVs = componentLoopUVs[root];
                    for (size_t k = 0; k < loops.size() && k < loopUVs.size(); ++k) {
                        result.mergedFaces.insert(static_cast<int>(next.polygons.size()));
                        next.polygons.push_back(loops[k]);
                        next.polygonUVs.push_back(loopUVs[k]);
                        outOwner.push_back(owner);
                    }
                }
                continue;
            }
        }
        next.polygons.push_back(faces[p].poly);
        next.polygonUVs.push_back(faces[p].uv);
        outOwner.push_back(faces[p].owner);
    }
    result.ok = true;
    result.mesh = std::move(next);
    result.mergedCount = static_cast<int>(result.mergedFaces.size());
    MeshDissolveAssignRenderers(object, outOwner, result);
    return result;
}

// Compact geometric glyphs for the vertex / edge / face segments. Drawing
// them from primitives keeps the toolbar sharp at every DPI without labels.
void DrawMeshSelectGlyph(DrawList& drawList, const Rect& box, SceneMeshSelectMode mode,
                         Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float dot = std::max(1.5f, size * 0.105f);
    if (mode == SceneMeshSelectMode::Vertex) {
        const Vec2 points[3] = {
            {center.x, center.y - size * 0.23f},
            {center.x - size * 0.24f, center.y + size * 0.19f},
            {center.x + size * 0.24f, center.y + size * 0.19f},
        };
        for (const Vec2& point : points) {
            drawList.AddCircle(point, dot, color, 20);
        }
    } else if (mode == SceneMeshSelectMode::Edge) {
        const Vec2 a{center.x - size * 0.23f, center.y + size * 0.21f};
        const Vec2 b{center.x + size * 0.23f, center.y - size * 0.21f};
        drawList.AddLine(a, b, std::max(1.6f, size * 0.105f), color);
        drawList.AddCircle(a, dot, color, 20);
        drawList.AddCircle(b, dot, color, 20);
    } else {
        // A solid rounded face, echoing the translucent polygon highlight.
        const float half = size * 0.28f;
        const Rect face{center.x - half, center.y - half, half * 2.0f, half * 2.0f};
        drawList.AddRoundedRect(face, std::max(1.5f, size * 0.12f), color);
    }
}

// Edit tool glyph: two offset outlines joined corner to corner, the familiar
// "push a face out" picture used by Extrude Region tools.
void DrawExtrudeGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float thickness = std::max(1.3f, size * 0.075f);
    const float side = size * 0.50f;
    const Rect lower{center.x - size * 0.46f, center.y - size * 0.02f, side, side};
    const Rect upper{center.x - size * 0.06f, center.y - size * 0.42f, side, side};
    auto corner = [](const Rect& rect, int index) {
        switch (index) {
        case 0: return Vec2{rect.x, rect.y};
        case 1: return Vec2{rect.right(), rect.y};
        case 2: return Vec2{rect.right(), rect.bottom()};
        default: return Vec2{rect.x, rect.bottom()};
        }
    };
    for (int i = 0; i < 4; ++i) {
        drawList.AddLine(corner(lower, i), corner(upper, i), thickness, color);
    }
    const float radius = std::max(1.2f, size * 0.06f);
    drawList.AddRoundedRectOutline(lower, radius, thickness, WithAlpha(color, 230));
    drawList.AddRoundedRectOutline(upper, radius, thickness, color);
}

// Edit tool glyph: a quad split into four cells, the compact picture for
// Subdivide's cut grid.
void DrawSubdivideGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float side = size * 0.68f;
    const float half = side * 0.5f;
    const float thickness = std::max(1.25f, size * 0.07f);
    const Rect frame{center.x - half, center.y - half, side, side};
    const float radius = std::max(1.2f, size * 0.08f);
    drawList.AddRoundedRectOutline(frame, radius, thickness, color);
    drawList.AddLine({center.x, frame.y + thickness * 0.5f},
                     {center.x, frame.bottom() - thickness * 0.5f}, thickness, color);
    drawList.AddLine({frame.x + thickness * 0.5f, center.y},
                     {frame.right() - thickness * 0.5f, center.y}, thickness, color);
    drawList.AddCircle(center, std::max(1.1f, size * 0.065f), color, 16);
}

// Geometry of the Edit Mode tool column on the left edge of the viewport.
// The column starts below the mode capsule so both stay easy to reach.
Rect ComputeEditExtrudeButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const float x = body.x + scaled(10.0f);
    const float y = body.y + scaled(36.0f) + scaled(30.0f) + scaled(10.0f);
    // Compact tool button: the mode capsule already carries the primary
    // actions, so the extrude shortcut stays a small secondary tool.
    return {x, y, scaled(56.0f), scaled(50.0f)};
}

Rect ComputeEditSubdivideButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const Rect extrude = ComputeEditExtrudeButton(body, scale);
    return {extrude.x, extrude.bottom() + scaled(8.0f), extrude.w, extrude.h};
}

// Knife glyph: a scalpel-like diagonal blade with a small cut handle.
void DrawKnifeGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float thickness = std::max(1.3f, size * 0.085f);
    const Vec2 tip{center.x - size * 0.40f, center.y + size * 0.36f};
    const Vec2 heel{center.x + size * 0.30f, center.y - size * 0.34f};
    drawList.AddLine(tip, heel, thickness, color);
    const float dx = heel.x - tip.x;
    const float dy = heel.y - tip.y;
    const float length = std::max(1.0e-4f, std::sqrt(dx * dx + dy * dy));
    const Vec2 dir{dx / length, dy / length};
    const Vec2 normal{-dir.y, dir.x};
    const Vec2 bladeBase{tip.x + dir.x * size * 0.62f, tip.y + dir.y * size * 0.62f};
    const Vec2 bladeTip{bladeBase.x + normal.x * size * 0.20f,
                        bladeBase.y + normal.y * size * 0.20f};
    drawList.AddLine(tip, bladeTip, thickness * 0.8f, color);
    drawList.AddLine(bladeTip, bladeBase, thickness * 0.8f, color);
    drawList.AddCircle(heel, std::max(1.6f, size * 0.10f), color, 16);
}

// Connect glyph: two vertex dots joined by a fresh diagonal edge.
void DrawConnectGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float thickness = std::max(1.3f, size * 0.085f);
    const Vec2 a{center.x - size * 0.26f, center.y + size * 0.24f};
    const Vec2 b{center.x + size * 0.26f, center.y - size * 0.24f};
    drawList.AddLine(a, b, thickness, color);
    drawList.AddCircle(a, std::max(2.0f, size * 0.12f), color, 16);
    drawList.AddCircle(b, std::max(2.0f, size * 0.12f), color, 16);
    drawList.AddCircle(center, std::max(1.2f, size * 0.065f), WithAlpha(color, 210), 12);
}

// Knife Project glyph: a projected outline above an already-cut mesh edge, with
// two short rays showing the view direction of the cut.
void DrawProjectionCutGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float thickness = std::max(1.2f, size * 0.075f);
    const Vec2 a{center.x - size * 0.34f, center.y - size * 0.18f};
    const Vec2 b{center.x + size * 0.34f, center.y - size * 0.18f};
    const Vec2 c{center.x + size * 0.18f, center.y + size * 0.34f};
    const Vec2 d{center.x - size * 0.18f, center.y + size * 0.34f};
    drawList.AddLine(a, b, thickness, color);
    drawList.AddLine(b, c, thickness, color);
    drawList.AddLine(c, d, thickness, color);
    drawList.AddLine(d, a, thickness, color);
    const Vec2 lowA{center.x - size * 0.36f, center.y + size * 0.06f};
    const Vec2 lowB{center.x + size * 0.36f, center.y + size * 0.06f};
    const Vec2 cutA{center.x - size * 0.10f, center.y + size * 0.06f};
    const Vec2 cutB{center.x + size * 0.24f, center.y + size * 0.24f};
    drawList.AddLine(lowA, lowB, thickness * 0.85f, WithAlpha(color, 215));
    drawList.AddLine(cutA, cutB, thickness, color);
    drawList.AddCircle(lowA, std::max(1.3f, size * 0.075f), color, 12);
    drawList.AddCircle(lowB, std::max(1.3f, size * 0.075f), color, 12);
}

Rect ComputeEditKnifeButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const Rect subdivide = ComputeEditSubdivideButton(body, scale);
    return {subdivide.x, subdivide.bottom() + scaled(8.0f), subdivide.w, subdivide.h};
}

Rect ComputeEditConnectButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const Rect knife = ComputeEditKnifeButton(body, scale);
    return {knife.x, knife.bottom() + scaled(8.0f), knife.w, knife.h};
}

Rect ComputeEditProjectionCutButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const Rect connect = ComputeEditConnectButton(body, scale);
    return {connect.x, connect.bottom() + scaled(8.0f), connect.w, connect.h};
}

Rect ComputeEditSeparateButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const Rect projection = ComputeEditProjectionCutButton(body, scale);
    return {projection.x, projection.bottom() + scaled(8.0f), projection.w, projection.h};
}

// Separate glyph: one filled square splitting off into a second outlined part.
void DrawSeparateGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float thickness = std::max(1.2f, size * 0.085f);
    const float cell = size * 0.32f;
    const Rect left{center.x - size * 0.40f, center.y - size * 0.30f, cell, cell};
    const Rect right{center.x + size * 0.08f, center.y + size * 0.02f, cell, cell};
    drawList.AddRoundedRect(left, std::max(1.0f, size * 0.06f), color);
    drawList.AddRoundedRectOutline(right, std::max(1.0f, size * 0.06f), thickness, color);
    drawList.AddLine({left.right() + size * 0.02f, left.center().y},
                     {right.x - size * 0.04f, right.y + size * 0.06f}, thickness * 0.8f,
                     WithAlpha(color, 210));
}

// Compact floating capsule at the top-left of the 3D view. It always lists the
// four viewport modes (物体模式 / 编辑模式 / UV 材质 / 姿态模式); in Edit Mode the three
// icon-only vertex / edge / face segments follow after a hairline divider.
struct ModeCapsuleGeometry {
    Rect bar{};
    Rect segments[kSceneViewportModeCount]{};
    Rect tabs[3]{};
    float dividerX = 0.0f;
};

ModeCapsuleGeometry ComputeModeCapsule(const FontAtlas& fonts, float scale, const Rect& body,
                                       bool editing) {
    ModeCapsuleGeometry geometry;
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return geometry;
    }
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const int px = std::max(1, static_cast<int>(std::lround(12.0f * scale)));
    static const char* const kLabels[kSceneViewportModeCount] = {
        "物体模式", "编辑模式", "UV 材质", "姿态模式"};
    const float height = scaled(30.0f);
    const float pad = scaled(3.0f);
    const float insetX = scaled(10.0f);
    const float icon = scaled(14.0f);
    const float iconGap = scaled(6.0f);
    const float sidePad = scaled(10.0f);
    float x = body.x + insetX;
    const float barX = x;
    const float y = body.y + scaled(36.0f);
    x += pad;
    for (int i = 0; i < kSceneViewportModeCount; ++i) {
        const float textWidth = fonts.Measure(kLabels[i], kMeshFaceBold, px);
        const float width = sidePad * 2.0f + icon + iconGap + textWidth;
        geometry.segments[i] = {x, y + pad, width, height - pad * 2.0f};
        x += width;
    }
    if (editing) {
        geometry.dividerX = x + scaled(4.0f);
        x = geometry.dividerX + scaled(7.0f);
        const float tabWidth = scaled(32.0f);
        const float stride = scaled(34.0f);
        for (int i = 0; i < 3; ++i) {
            geometry.tabs[i] = {x + static_cast<float>(i) * stride, y + pad, tabWidth,
                                height - pad * 2.0f};
        }
        x += stride * 3.0f - scaled(2.0f);
    }
    geometry.bar = {barX, y, x + pad - barX, height};
    return geometry;
}

} // namespace

// ---------------------------------------------------------------------------
// Per-panel Edit Mode overlay cache
//
// Hover picking and the overlay used to rasterise the same depth map and
// re-project every wire strand twice per frame, even while nothing changed.
// The cache keeps the depth-tested geometry of the edited object and rebuilds
// it only when the camera, the viewport or the rendered geometry changes.
// Colours, hover highlights, selection fills and shortcuts stay immediate
// per-frame data and are never baked into the cache.
// ---------------------------------------------------------------------------
