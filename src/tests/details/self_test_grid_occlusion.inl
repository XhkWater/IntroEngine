// Self-test helper: depth-tested perspective-grid occlusion.
template <typename Check>
void RunGridDepthOcclusionSelfTest(FontAtlas& fonts, const std::filesystem::path& workRoot,
                                   Check& check) {
    // The XY ground grid is a depth-tested overlay: geometry above the ground
    // hides grid lines behind it, while grid lines in front of geometry below
    // the ground stay visible and are emitted after the shaded surfaces.
    struct GridProbe {
        size_t grayVertices = 0;
        size_t firstGrayVertex = std::numeric_limits<size_t>::max();
        size_t visibleGrayTriangles = 0;
        size_t totalVertices = 0;
        bool loaded = false;
    };
    const auto writeScene = [&](const wchar_t* name, bool addCube, Vec3 position, Vec3 scale) {
        const std::filesystem::path path = workRoot / name;
        SceneDocument document;
        if (addCube) {
            const int cube = document.AddCubeObject(document.RootCollection());
            if (SceneObject* object = document.FindObject(cube)) {
                object->transform.position = position;
                object->transform.scale = scale;
            }
        }
        (void)document.SaveToFile(path);
        return path;
    };
    const std::filesystem::path emptyPath = writeScene(L"grid-depth-empty.iscene", false, {},
                                                       {});
    // Entirely below the ground: the z=0 grid plane is in front of every
    // pixel of this cube, so no grid line may be removed.
    const std::filesystem::path belowPath = writeScene(
        L"grid-depth-below.iscene", true, {0.0f, 0.0f, -2.0f}, {4.0f, 4.0f, 1.0f});
    // A huge slab floating above the ground covers the whole view: every
    // ground pixel is behind it, so every gray grid line must be hidden.
    const std::filesystem::path abovePath = writeScene(
        L"grid-depth-above.iscene", true, {0.0f, 0.0f, 3.0f}, {24.0f, 24.0f, 1.0f});
    const auto probe = [&](const std::filesystem::path& path) {
        GridProbe result;
        EditorWorkspace workspace(fonts, workRoot);
        workspace.SetViewport(1280.0f, 800.0f, 1.0f);
        workspace.SetTheme(MakeTheme(true));
        const int panel = workspace.OpenSceneEditor(path);
        if (panel < 0) {
            return result;
        }
        UiInput idle;
        idle.time = 10.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)workspace.Update(idle);
        workspace.SetSceneViewForPreview(panel, 0.65f, 1.15f, 12.0f, {0.0f, 0.0f, 0.0f}, true);
        DrawList draw;
        workspace.Draw(draw);
        result.loaded = true;
        const std::vector<UiVertex>& vertices = draw.Vertices();
        result.totalVertices = vertices.size();
        for (size_t i = 0; i < vertices.size(); ++i) {
            const uint32_t color = vertices[i].color;
            const uint32_t r = color & 0xFFu;
            const uint32_t g = (color >> 8) & 0xFFu;
            const uint32_t b = (color >> 16) & 0xFFu;
            const uint32_t a = (color >> 24) & 0xFFu;
            if (r == g && g == b && (r == 0xC8u || r == 0xD2u) && a > 0u && a < 255u) {
                if (result.firstGrayVertex == std::numeric_limits<size_t>::max()) {
                    result.firstGrayVertex = i;
                }
                ++result.grayVertices;
            }
        }
        // Emitted grid geometry extends far beyond the viewport (the GPU
        // scissor clips it). Count only gray line triangles whose bounding box
        // overlaps the viewport so the occlusion check measures what can
        // actually be seen.
        const auto isGridGray = [](uint32_t color) {
            const uint32_t r = color & 0xFFu;
            const uint32_t g = (color >> 8) & 0xFFu;
            const uint32_t b = (color >> 16) & 0xFFu;
            return r == g && g == b && (r == 0xC8u || r == 0xD2u);
        };
        for (const DrawCommand& command : draw.Commands()) {
            if (command.kind != PrimitiveKind::Solid || !command.clip) {
                continue;
            }
            const Rect& scissor = command.scissor;
            const uint32_t end = command.first + command.count;
            for (uint32_t i = command.first; i + 2 < end; i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (!isGridGray(a.color) || !isGridGray(b.color) || !isGridGray(c.color)) {
                    continue;
                }
                if (((a.color | b.color | c.color) >> 24) == 0u) {
                    continue;
                }
                const float minX = std::min({a.x, b.x, c.x});
                const float maxX = std::max({a.x, b.x, c.x});
                const float minY = std::min({a.y, b.y, c.y});
                const float maxY = std::max({a.y, b.y, c.y});
                if (maxX > scissor.x + 0.5f && minX < scissor.right() - 0.5f &&
                    maxY > scissor.y + 0.5f && minY < scissor.bottom() - 0.5f) {
                    ++result.visibleGrayTriangles;
                }
            }
        }
        return result;
    };
    const GridProbe empty = probe(emptyPath);
    const GridProbe below = probe(belowPath);
    const GridProbe above = probe(abovePath);
    check(empty.loaded && below.loaded && above.loaded && empty.visibleGrayTriangles > 100 &&
              below.visibleGrayTriangles == empty.visibleGrayTriangles &&
              below.firstGrayVertex > empty.firstGrayVertex &&
              above.visibleGrayTriangles == 0,
          "the 3D view grid is depth-tested against shaded geometry: a slab above the ground hides every grid line behind it (" +
              std::to_string(above.visibleGrayTriangles) + " visible gray triangles of " +
              std::to_string(above.grayVertices) + " emitted vertices), while the grid in front of a cube below the ground stays complete (" +
              std::to_string(below.visibleGrayTriangles) + " vs " +
              std::to_string(empty.visibleGrayTriangles) +
              ") and is emitted after the mesh surfaces [first empty=" +
                  std::to_string(empty.firstGrayVertex) + " below=" +
                  std::to_string(below.firstGrayVertex) + " above=" +
                  std::to_string(above.firstGrayVertex) + " total=" +
                  std::to_string(empty.totalVertices) + "/" +
                  std::to_string(below.totalVertices) + "/" +
                  std::to_string(above.totalVertices) + "]");

    // Regression for a panned orbit pivot restored at the near limit (the
    // saved 123.iscene state): the camera is already 0.01 from a target several
    // units away from the cube, so shrinking the distance further is
    // impossible and plain pivot zoom can never enlarge the cube. Wheel zoom
    // must anchor to the surface under the cursor and walk the pivot/eye
    // toward it until the cube fills the view again.
    const std::filesystem::path anchorPath =
        writeScene(L"zoom-anchor-recovery.iscene", true, {0.0f, 0.0f, 0.0f},
                   {1.0f, 1.0f, 1.0f});
    EditorWorkspace anchorWs(fonts, workRoot);
    anchorWs.SetViewport(1280.0f, 800.0f, 1.0f);
    anchorWs.SetTheme(MakeTheme(true));
    const int anchorCubeId = anchorWs.OpenSceneEditor(anchorPath);
    int anchorCube = -1;
    for (int i = 0; i < anchorWs.OutlinerRowCount(anchorCubeId); ++i) {
        if (!anchorWs.OutlinerRowIsCollection(anchorCubeId, i) &&
            anchorWs.OutlinerRowName(anchorCubeId, i) == "正方体") {
            anchorCube = i;
            break;
        }
    }
    const int anchorObjectId =
        anchorCube >= 0 ? anchorWs.OutlinerRowId(anchorCubeId, anchorCube) : -1;
    UiInput anchorIdle;
    anchorIdle.time = 20.0;
    anchorIdle.mouseX = 640.0f;
    anchorIdle.mouseY = 400.0f;
    (void)anchorWs.Update(anchorIdle);
    const Vec3 pannedTarget{1.76589f, -2.61798f, 1.90614f};
    anchorWs.SetSceneViewForPreview(anchorCubeId, 13.2311907f, 0.53579569f, 0.01f,
                                    pannedTarget, true);
    Vec2 cubeCentre{};
    int projectedVertices = 0;
    for (int i = 0; i < 8; ++i) {
        Vec2 vertex{};
        if (anchorWs.SceneMeshVertexScreenPosition(anchorCubeId, anchorObjectId, i, vertex)) {
            cubeCentre.x += vertex.x;
            cubeCentre.y += vertex.y;
            ++projectedVertices;
        }
    }
    const float beforeTargetDistance = std::sqrt(
        pannedTarget.x * pannedTarget.x + pannedTarget.y * pannedTarget.y +
        pannedTarget.z * pannedTarget.z);
    const bool projectedAnchor = projectedVertices == 8;
    if (projectedAnchor) {
        cubeCentre.x /= static_cast<float>(projectedVertices);
        cubeCentre.y /= static_cast<float>(projectedVertices);
        for (int i = 0; i < 10; ++i) {
            UiInput wheel;
            wheel.time = anchorIdle.time + 0.1 * static_cast<double>(i + 1);
            wheel.mouseX = cubeCentre.x;
            wheel.mouseY = cubeCentre.y;
            wheel.scrollY = 1.0f;
            (void)anchorWs.Update(wheel);
        }
    }
    const Vec3 recoveredTarget = anchorWs.SceneViewTarget(anchorCubeId);
    const float afterTargetDistance = std::sqrt(
        recoveredTarget.x * recoveredTarget.x + recoveredTarget.y * recoveredTarget.y +
        recoveredTarget.z * recoveredTarget.z);
    check(projectedAnchor && anchorObjectId >= 0 && beforeTargetDistance > 3.0f &&
              afterTargetDistance < 1.0f &&
              std::fabs(anchorWs.SceneViewDistance(anchorCubeId) - kSceneViewMinDistance) <
                  1.0e-5f,
          "wheel zoom on a cube with a panned pivot at the 0.01 near limit walks the orbit target back onto the hovered surface instead of stalling off-axis (pivot distance " +
              std::to_string(beforeTargetDistance) + " -> " +
              std::to_string(afterTargetDistance) + ")");
}
