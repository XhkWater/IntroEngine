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

struct MeshEditCachedEdge {
    Vec2 a{};
    Vec2 b{};
    float depthA = 0.0f;
    float depthB = 0.0f;
    bool projected = false;
    std::vector<std::pair<float, float>> spans;
};

struct EditorWorkspace::SceneMeshEditOverlayCache {
    bool valid = false;
    int editObjectId = -1;
    Rect body{};
    float cell = 0.0f;
    float markerScale = 0.0f;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float distance = 0.0f;
    Vec3 target{};
    bool perspective = true;
    uint64_t geometryFingerprint = 0;
    MeshEditCamera camera{};
    Mat4 world{};
    uint64_t objectKey = 0;
    MeshEditDepthMap depthMap;
    MeshEditIncidence incidence;
    MeshEditVertexView vertexView;
    std::vector<SceneMeshEdge> edges;
    std::vector<MeshEditCachedEdge> edgeViews;
};

namespace {

void MeshEditFingerprintBytes(uint64_t& hash, const void* data, size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) {
        hash ^= static_cast<uint64_t>(bytes[i]);
        hash *= 1099511628211ull;
    }
}

template <typename T>
void MeshEditFingerprintValue(uint64_t& hash, const T& value) {
    MeshEditFingerprintBytes(hash, &value, sizeof(T));
}

// Content fingerprint of everything the depth map and wire overlay read from
// the document: world matrices, vertices, polygon loops and wire edges. Any
// edit, undo / redo, transform drag or material-mode geometry change alters
// it, so the cache never serves stale pixels after a mutation.
uint64_t MeshEditGeometryFingerprint(const SceneDocument& doc, int editObjectId) {
    uint64_t hash = 1469598103934665603ull;
    const std::vector<SceneObject>& objects = doc.Objects();
    const size_t objectCount = objects.size();
    MeshEditFingerprintValue(hash, objectCount);
    for (const SceneObject& object : objects) {
        const bool hasMesh = object.mesh.has_value();
        const bool editing = hasMesh && editObjectId >= 0 && object.id == editObjectId;
        const bool rendered = hasMesh && SceneObjectHasEnabledMeshRenderer(object);
        MeshEditFingerprintValue(hash, object.id);
        const unsigned flags = (hasMesh ? 1u : 0u) | (editing ? 2u : 0u) |
                               (rendered ? 4u : 0u);
        MeshEditFingerprintValue(hash, flags);
        if (!hasMesh) {
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        MeshEditFingerprintValue(hash, world);
        const SceneMesh& mesh = *object.mesh;
        const size_t vertexCount = mesh.vertices.size();
        MeshEditFingerprintValue(hash, vertexCount);
        for (const Vec3& vertex : mesh.vertices) {
            MeshEditFingerprintValue(hash, vertex.x);
            MeshEditFingerprintValue(hash, vertex.y);
            MeshEditFingerprintValue(hash, vertex.z);
        }
        const size_t polygonCount = mesh.polygons.size();
        MeshEditFingerprintValue(hash, polygonCount);
        for (const std::vector<uint32_t>& polygon : mesh.polygons) {
            const size_t cornerCount = polygon.size();
            MeshEditFingerprintValue(hash, cornerCount);
            for (uint32_t corner : polygon) {
                MeshEditFingerprintValue(hash, corner);
            }
        }
        const size_t wireCount = mesh.wireEdges.size();
        MeshEditFingerprintValue(hash, wireCount);
        for (const SceneMeshEdge& wire : mesh.wireEdges) {
            MeshEditFingerprintValue(hash, wire.a);
            MeshEditFingerprintValue(hash, wire.b);
        }
    }
    return hash;
}

bool SameRectExact(const Rect& a, const Rect& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

} // namespace

const EditorWorkspace::SceneMeshEditOverlayCache&
EditorWorkspace::EnsureSceneMeshEditOverlayCache(const Panel& panel) const {
    if (!meshEditCache_) {
        meshEditCache_ = std::make_shared<SceneMeshEditOverlayCache>();
    }
    SceneMeshEditOverlayCache& cache = *meshEditCache_;
    const SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        cache.valid = false;
        return cache;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const float cell = std::max(1.0f, scale_);
    const uint64_t fingerprint = MeshEditGeometryFingerprint(state.doc, state.editObjectId);
    if (cache.valid && cache.editObjectId == state.editObjectId &&
        cache.cell == cell && cache.markerScale == scale_ &&
        SameRectExact(cache.body, body) && cache.yaw == panel.view.yaw &&
        cache.pitch == panel.view.pitch && cache.distance == panel.view.distance &&
        cache.target.x == panel.view.target.x && cache.target.y == panel.view.target.y &&
        cache.target.z == panel.view.target.z &&
        cache.perspective == panel.view.perspective &&
        cache.geometryFingerprint == fingerprint) {
        return cache;
    }
    cache.valid = false;
    cache.editObjectId = state.editObjectId;
    cache.body = body;
    cache.cell = cell;
    cache.markerScale = scale_;
    cache.yaw = panel.view.yaw;
    cache.pitch = panel.view.pitch;
    cache.distance = panel.view.distance;
    cache.target = panel.view.target;
    cache.perspective = panel.view.perspective;
    cache.geometryFingerprint = fingerprint;
    const SceneMesh& mesh = *object->mesh;
    cache.camera = BuildMeshEditCamera(panel.view, body);
    cache.world = state.doc.WorldMatrix(object->id);
    cache.objectKey = MeshEditObjectKey(object->id);
    BuildMeshEditDepthMapInto(cache.depthMap, state.doc, state.editObjectId, panel.view, body,
                              cell);
    cache.incidence = BuildMeshEditIncidence(mesh);
    cache.vertexView =
        BuildMeshEditVertexView(mesh, cache.world, cache.camera, cache.depthMap, S(6.0f),
                                cache.incidence, cache.objectKey);
    cache.edges = SceneMeshEdges(mesh);
    cache.edgeViews.resize(cache.edges.size());
    for (size_t i = 0; i < cache.edges.size(); ++i) {
        MeshEditCachedEdge& view = cache.edgeViews[i];
        view.projected = false;
        view.spans.clear();
        const SceneMeshEdge& edge = cache.edges[i];
        if (edge.a >= mesh.vertices.size() || edge.b >= mesh.vertices.size()) {
            continue;
        }
        const Vec3 worldA = MeshTransformPoint(cache.world, mesh.vertices[edge.a]);
        const Vec3 worldB = MeshTransformPoint(cache.world, mesh.vertices[edge.b]);
        view.projected = MeshEditProjectSegment(cache.camera, worldA, worldB, view.a, view.b,
                                               view.depthA, view.depthB);
        if (view.projected) {
            view.spans = MeshEditVisibleSpans(cache.depthMap, cache.camera, view.a, view.b,
                                              view.depthA, view.depthB, cache.objectKey,
                                              cache.incidence.polygonsByEdge[i],
                                              cache.incidence.polygonsTouchingEdgeEnds[i]);
        }
    }
    cache.valid = true;
    return cache;
}

// ---------------------------------------------------------------------------
// Edit Mode lifecycle and selection conversion
// ---------------------------------------------------------------------------

bool EditorWorkspace::EnterSceneMeshEditMode(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->mesh.has_value() || object->mesh->vertices.empty() ||
        object->mesh->polygons.empty()) {
        return false;
    }
    if (state.materialMode) {
        ExitSceneMaterialMode(panel);
        // Material Mode only works on faces; entering geometry Edit Mode from
        // there starts with the regular vertex select.
        state.editSelectMode = SceneMeshSelectMode::Vertex;
    }
    panel.view.cameraPreview = SceneCameraPreviewState{};
    state.editMode = true;
    state.materialMode = false;
    state.editObjectId = state.activeObject;
    state.editSelected.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    return true;
}

void EditorWorkspace::ExitSceneMeshEditMode(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode && state.editObjectId < 0 && state.editSelected.empty()) {
        state.editHover = -1;
        return;
    }
    if (transformModal_.active && transformModal_.panelId == panel.id &&
        transformModal_.target == SceneTransformTarget::MeshVertices) {
        CancelSceneTransformModal();
    }
    state.editMode = false;
    if (!state.materialMode) {
        state.editObjectId = -1;
        state.editSelected.clear();
        state.editHover = -1;
        hoverSceneObjectId_ = -1;
        if (sceneMarquee_.meshEdit && sceneMarquee_.panelId == panel.id) {
            sceneMarquee_ = SceneMarqueeState{};
        }
    }
}

bool EditorWorkspace::ToggleSceneMeshEditMode(Panel& panel) {
    if (panel.scene.editMode) {
        ExitSceneMeshEditMode(panel);
        return false;
    }
    if (panel.scene.materialMode) {
        ExitSceneMaterialMode(panel);
    }
    return EnterSceneMeshEditMode(panel);
}

bool EditorWorkspace::SceneMeshInteractionActive(const Panel& panel) const {
    return panel.scene.editMode || panel.scene.materialMode;
}

bool EditorWorkspace::EnterSceneMaterialMode(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->mesh.has_value() || object->mesh->polygons.empty() ||
        object->meshRenderers.empty()) {
        return false;
    }
    if (state.editMode) {
        ExitSceneMeshEditMode(panel);
    }
    if (state.materialMode && state.editObjectId != state.activeObject) {
        ExitSceneMaterialMode(panel);
    }
    panel.view.cameraPreview = SceneCameraPreviewState{};
    state.editMode = false;
    state.materialMode = true;
    state.editObjectId = state.activeObject;
    // Each visit to UV materials starts on the original unit tile centred in
    // an infinite, uniform tiling of the active texture.
    panel.uvView = UvEditorView{};
    // The 3D side of 材质设置 selects faces for material assignment. The UV
    // editor keeps its own selection mode (vertices / edges / faces) and
    // starts in Face mode so it matches the 3D face selection.
    state.editSelectMode = SceneMeshSelectMode::Face;
    state.uvSelectMode = SceneMeshSelectMode::Face;
    state.uvSelected.clear();
    state.uvHover = -1;
    state.editSelected.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    return true;
}

void EditorWorkspace::ExitSceneMaterialMode(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    if (sceneUvBox_.active && sceneUvBox_.panelId == panel.id) {
        CancelSceneUvBox(panel, true);
    }
    if (transformModal_.active && transformModal_.panelId == panel.id &&
        transformModal_.target == SceneTransformTarget::UvElements) {
        CancelSceneTransformModal();
    }
    if (activeSceneUvSplitter_.panelId == panel.id) {
        activeSceneUvSplitter_ = SceneSplitterState{};
    }
    if (hoverSceneUvSplitterPanelId_ == panel.id) {
        hoverSceneUvSplitterPanelId_ = -1;
    }
    state.materialMode = false;
    state.editObjectId = -1;
    panel.uvView = UvEditorView{};
    state.editSelected.clear();
    state.editHover = -1;
    state.uvSelected.clear();
    state.uvHover = -1;
    state.uvSelectMode = SceneMeshSelectMode::Face;
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.meshEdit && sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
}

bool EditorWorkspace::SetSceneViewportMode(Panel& panel, SceneViewportMode mode) {
    SceneUiState& state = panel.scene;
    switch (mode) {
    case SceneViewportMode::Object:
        if (state.editMode) {
            ExitSceneMeshEditMode(panel);
        }
        if (state.materialMode) {
            ExitSceneMaterialMode(panel);
        }
        return !state.editMode && !state.materialMode;
    case SceneViewportMode::Edit:
        if (state.editMode) {
            return true;
        }
        if (state.materialMode) {
            ExitSceneMaterialMode(panel);
        }
        return EnterSceneMeshEditMode(panel);
    case SceneViewportMode::Material:
        if (state.materialMode) {
            return true;
        }
        return EnterSceneMaterialMode(panel);
    }
    return false;
}

void EditorWorkspace::NormalizeSceneMeshEditState(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (state.materialMode) {
        SceneObject* object = state.doc.FindObject(state.editObjectId);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty() ||
            object->meshRenderers.empty() || state.activeObject != state.editObjectId ||
            state.doc.FindObject(state.activeObject) == nullptr) {
            ExitSceneMaterialMode(panel);
            return;
        }
        state.editSelectMode = SceneMeshSelectMode::Face;
        const size_t count = object->mesh->polygons.size();
        for (auto it = state.editSelected.begin(); it != state.editSelected.end();) {
            if (*it < 0 || static_cast<size_t>(*it) >= count) {
                it = state.editSelected.erase(it);
            } else {
                ++it;
            }
        }
        if (state.editHover < 0 || static_cast<size_t>(state.editHover) >= count) {
            state.editHover = -1;
        }
        if (state.uvSelectMode == SceneMeshSelectMode::Face) {
            for (auto it = state.uvSelected.begin(); it != state.uvSelected.end();) {
                if (*it < 0 || static_cast<size_t>(*it) >= count) {
                    it = state.uvSelected.erase(it);
                } else {
                    ++it;
                }
            }
        }
        return;
    }
    if (!state.editMode) {
        state.editHover = -1;
        return;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || state.activeObject != state.editObjectId ||
        state.doc.FindObject(state.activeObject) == nullptr) {
        ExitSceneMeshEditMode(panel);
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const size_t count = EditElementCount(mesh, state.editSelectMode);
    for (auto it = state.editSelected.begin(); it != state.editSelected.end();) {
        if (*it < 0 || static_cast<size_t>(*it) >= count) {
            it = state.editSelected.erase(it);
        } else {
            ++it;
        }
    }
    if (state.editHover < 0 || static_cast<size_t>(state.editHover) >= count) {
        state.editHover = -1;
    }
}

void EditorWorkspace::ConvertSceneMeshEditSelection(Panel& panel, SceneMeshSelectMode from,
                                                    SceneMeshSelectMode to) {
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        state.editSelected.clear();
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const std::set<int> old = state.editSelected;
    std::set<int> converted;
    if (from == to) {
        converted = old;
    } else if (from == SceneMeshSelectMode::Vertex) {
        std::set<uint32_t> vertices;
        for (int index : old) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.vertices.size()) {
                vertices.insert(static_cast<uint32_t>(index));
            }
        }
        if (to == SceneMeshSelectMode::Edge) {
            const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
            for (size_t i = 0; i < edges.size(); ++i) {
                if (vertices.count(edges[i].a) > 0 && vertices.count(edges[i].b) > 0) {
                    converted.insert(static_cast<int>(i));
                }
            }
        } else {
            // A polygon is selected only when every one of its corners is.
            for (size_t i = 0; i < mesh.polygons.size(); ++i) {
                const std::vector<uint32_t>& polygon = mesh.polygons[i];
                if (polygon.size() < 3) {
                    continue;
                }
                bool all = true;
                for (uint32_t corner : polygon) {
                    if (vertices.count(corner) == 0) {
                        all = false;
                        break;
                    }
                }
                if (all) {
                    converted.insert(static_cast<int>(i));
                }
            }
        }
    } else if (from == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        std::set<uint32_t> vertices;
        for (int index : old) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                vertices.insert(edges[static_cast<size_t>(index)].a);
                vertices.insert(edges[static_cast<size_t>(index)].b);
            }
        }
        if (to == SceneMeshSelectMode::Vertex) {
            for (uint32_t vertex : vertices) {
                converted.insert(static_cast<int>(vertex));
            }
        } else {
            // A face is selected when all of its border edges are.
            for (size_t i = 0; i < mesh.polygons.size(); ++i) {
                const std::vector<uint32_t>& polygon = mesh.polygons[i];
                if (polygon.size() < 3) {
                    continue;
                }
                bool all = true;
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    const uint32_t a = std::min(polygon[corner], polygon[(corner + 1) % polygon.size()]);
                    const uint32_t b = std::max(polygon[corner], polygon[(corner + 1) % polygon.size()]);
                    int edge = -1;
                    for (size_t e = 0; e < edges.size(); ++e) {
                        if (edges[e].a == a && edges[e].b == b) {
                            edge = static_cast<int>(e);
                            break;
                        }
                    }
                    if (edge < 0 || old.count(edge) == 0) {
                        all = false;
                        break;
                    }
                }
                if (all) {
                    converted.insert(static_cast<int>(i));
                }
            }
        }
    } else {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        std::set<uint32_t> vertices;
        std::set<std::pair<uint32_t, uint32_t>> edgePairs;
        for (size_t i = 0; i < mesh.polygons.size(); ++i) {
            if (old.count(static_cast<int>(i)) == 0) {
                continue;
            }
            const std::vector<uint32_t>& polygon = mesh.polygons[i];
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                const uint32_t a = polygon[corner];
                const uint32_t b = polygon[(corner + 1) % polygon.size()];
                vertices.insert(a);
                edgePairs.insert({std::min(a, b), std::max(a, b)});
            }
        }
        if (to == SceneMeshSelectMode::Vertex) {
            for (uint32_t vertex : vertices) {
                converted.insert(static_cast<int>(vertex));
            }
        } else {
            for (size_t i = 0; i < edges.size(); ++i) {
                if (edgePairs.count({edges[i].a, edges[i].b}) > 0) {
                    converted.insert(static_cast<int>(i));
                }
            }
        }
    }
    state.editSelected = std::move(converted);
    state.editHover = -1;
}

void EditorWorkspace::SetSceneMeshEditSelectionMode(Panel& panel, SceneMeshSelectMode mode) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.editSelectMode == mode) {
        return;
    }
    ConvertSceneMeshEditSelection(panel, state.editSelectMode, mode);
    state.editSelectMode = mode;
    state.editHover = -1;
}

std::vector<int> EditorWorkspace::SceneMeshEditAffectedVertices(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    std::set<int> vertices;
    if (!state.editMode && !state.materialMode) {
        return {};
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return {};
    }
    const SceneMesh& mesh = *object->mesh;
    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.vertices.size()) {
                vertices.insert(index);
            }
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                vertices.insert(static_cast<int>(edges[static_cast<size_t>(index)].a));
                vertices.insert(static_cast<int>(edges[static_cast<size_t>(index)].b));
            }
        }
    } else {
        // Moving a selected polygon moves every corner of that face.
        for (int index : state.editSelected) {
            if (index < 0 || static_cast<size_t>(index) >= mesh.polygons.size()) {
                continue;
            }
            for (uint32_t corner : mesh.polygons[static_cast<size_t>(index)]) {
                if (corner < mesh.vertices.size()) {
                    vertices.insert(static_cast<int>(corner));
                }
            }
        }
    }
    return std::vector<int>(vertices.begin(), vertices.end());
}

bool EditorWorkspace::SceneMeshEditElementSelected(const Panel& panel, SceneMeshSelectMode mode,
                                                   int index) const {
    const SceneUiState& state = panel.scene;
    return (state.editMode || state.materialMode) && state.editSelectMode == mode &&
           state.editSelected.count(index) > 0;
}

bool EditorWorkspace::SceneEditModeActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.loaded &&
           panel->scene.editMode;
}

int EditorWorkspace::SceneEditObjectId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.editMode) {
        return -1;
    }
    return panel->scene.editObjectId;
}

bool EditorWorkspace::SceneMaterialModeActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.loaded &&
           panel->scene.materialMode;
}

int EditorWorkspace::SceneMaterialModeObjectId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return -1;
    }
    return panel->scene.editObjectId;
}

SceneMeshSelectMode EditorWorkspace::SceneMeshEditSelectionMode(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return SceneMeshSelectMode::Vertex;
    }
    if (panel->scene.materialMode) {
        // The docked UV editor has its own vertex / edge / face select mode;
        // the 3D side of Material Mode still picks whole faces.
        return panel->scene.uvSelectMode;
    }
    if (!panel->scene.editMode) {
        return SceneMeshSelectMode::Vertex;
    }
    return panel->scene.editSelectMode;
}
