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

// Compact floating capsule at the top-left of the 3D view. It always lists the
// three viewport modes (物体模式 / 编辑模式 / 材质设置); in Edit Mode the three
// icon-only vertex / edge / face segments follow after a hairline divider.
struct ModeCapsuleGeometry {
    Rect bar{};
    Rect segments[3]{};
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
    static const char* const kLabels[3] = {"物体模式", "编辑模式", "UV 材质"};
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
    for (int i = 0; i < 3; ++i) {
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
