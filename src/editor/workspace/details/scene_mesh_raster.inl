// Depth maps, solid/smooth rasterization, and edit-element visibility helpers.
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
