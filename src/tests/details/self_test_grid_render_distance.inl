// Self-test helper: fixed perspective-grid render distance.
template <typename Check>
void RunFixedGridRenderDistanceSelfTest(EditorWorkspace& viewWs, int viewPanel, Check& check) {
    // The perspective grid's faded render distance is a world-space constant:
    // zooming the orbit camera must not change the emitted grid colours
    // (which encode depth fade and extent).
    const float savedYaw = viewWs.SceneViewYaw(viewPanel);
    const float savedPitch = viewWs.SceneViewPitch(viewPanel);
    const float savedDistance = viewWs.SceneViewDistance(viewPanel);
    const Vec3 savedTarget = viewWs.SceneViewTarget(viewPanel);
    const bool savedPerspective = viewWs.SceneViewPerspective(viewPanel);
    // Keep the eye and orientation identical and only move the orbit pivot
    // along the view ray, so any colour change can only come from the grid
    // depending on view.distance.
    const float gridYaw = 0.65f;
    const float gridPitch = 0.42f;
    const Vec3 gridDir{std::cos(gridPitch) * std::sin(gridYaw),
                       -std::cos(gridPitch) * std::cos(gridYaw), std::sin(gridPitch)};
    const Vec3 gridEye{gridDir.x * 15.0f, gridDir.y * 15.0f, gridDir.z * 15.0f};
    auto axisXColors = [&](float distance) {
        const Vec3 pivot{gridEye.x - gridDir.x * distance, gridEye.y - gridDir.y * distance,
                         gridEye.z - gridDir.z * distance};
        viewWs.SetSceneViewForPreview(viewPanel, gridYaw, gridPitch, distance, pivot, true);
        DrawList gridDraw;
        viewWs.Draw(gridDraw);
        std::vector<uint32_t> colors;
        for (const UiVertex& vertex : gridDraw.Vertices()) {
            const uint8_t r = static_cast<uint8_t>(vertex.color & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((vertex.color >> 8) & 0xFFu);
            const uint8_t b = static_cast<uint8_t>((vertex.color >> 16) & 0xFFu);
            if (r == 0xE5 && g == 0x48 && b == 0x4D) {
                colors.push_back(vertex.color);
            }
        }
        std::sort(colors.begin(), colors.end());
        return colors;
    };
    const std::vector<uint32_t> zoomedOutAxisColors = axisXColors(30.0f);
    const std::vector<uint32_t> zoomedInAxisColors = axisXColors(2.0f);
    {
        viewWs.SetSceneViewForPreview(viewPanel, 0.55f, 0.3f, kSceneViewMinDistance,
                                      {0.0f, 0.0f, 0.0f}, true);
        DrawList closeDraw;
        viewWs.Draw(closeDraw);
        size_t grayGrid = 0;
        size_t finiteGrayGrid = 0;
        float maxAbs = 0.0f;
        for (const UiVertex& vertex : closeDraw.Vertices()) {
            const uint32_t r = vertex.color & 0xFFu;
            const uint32_t g = (vertex.color >> 8) & 0xFFu;
            const uint32_t b = (vertex.color >> 16) & 0xFFu;
            const uint32_t a = (vertex.color >> 24) & 0xFFu;
            if (r == g && g == b && (r == 0xC8u || r == 0xD2u) && a > 0 && a < 255) {
                ++grayGrid;
                if (std::isfinite(vertex.x) && std::isfinite(vertex.y)) {
                    ++finiteGrayGrid;
                    maxAbs = std::max(maxAbs, std::max(std::fabs(vertex.x), std::fabs(vertex.y)));
                }
            }
        }
        // Drawing every fine level out to the fixed world render distance
        // emitted over 100k grid vertices here and piled their
        // translucent lines into a white band near the horizon. The
        // density-limited LOD keeps the close-zoom grid far smaller and finite.
        // At the lowered 0.01 minimum the eye is closer to the ground, so the
        // fixed 0.5-unit cells cover fewer projected lines than at 0.02, but
        // the geometry stays finite, bounded and substantial.
        check(grayGrid > 500 && grayGrid < 80000 && finiteGrayGrid == grayGrid &&
                  std::isfinite(maxAbs),
              "at the closest zoom the perspective grid stays finite and bounded instead of piling sub-pixel lines into a bright horizon");
        viewWs.SetSceneViewForPreview(viewPanel, 2.394f, 0.082f, kSceneViewMinDistance,
                                      {0.98f, 1.06f, 0.57f}, true);
        DrawList grazingDraw;
        viewWs.Draw(grazingDraw);
        size_t grazingGray = 0;
        size_t grazingFinite = 0;
        for (const UiVertex& vertex : grazingDraw.Vertices()) {
            const uint32_t r = vertex.color & 0xFFu;
            const uint32_t g = (vertex.color >> 8) & 0xFFu;
            const uint32_t b = (vertex.color >> 16) & 0xFFu;
            const uint32_t a = (vertex.color >> 24) & 0xFFu;
            if (r == g && g == b && (r == 0xC8u || r == 0xD2u) && a > 0 && a < 255) {
                ++grazingGray;
                if (std::isfinite(vertex.x) && std::isfinite(vertex.y)) {
                    ++grazingFinite;
                }
            }
        }
        // Looking almost horizontally across the ground from a low, closely
        // zoomed eye is the worst case for the grid: the fine LOD levels crowd
        // together right below the horizon. With the old 1.25 px spacing limit
        // those rows beat against the pixel raster into wavy moire bands; this
        // view emitted 279k grid vertices then. The 4 px decimal ladder keeps
        // every emitted level cleanly separated, and each level crossfades
        // from faint minor lines to a bold major grid as the finer level fades
        // out, so no dense rows ripple and no hard LOD patches appear. The
        // fixed 0.5-unit minimum cell also stops the closest zoom from
        // spawning ever finer sub-grids, so the emitted geometry stays small.
        check(grazingGray > 4000 && grazingGray < 40000 &&
                  grazingFinite == grazingGray,
              "a low grazing close-zoom view keeps the perspective grid to cleanly separated LOD levels (no dense sub-pixel rows that ripple into moire)");
    }
    viewWs.SetSceneViewForPreview(viewPanel, savedYaw, savedPitch, savedDistance, savedTarget,
                                  savedPerspective);
    check(!zoomedOutAxisColors.empty() && zoomedOutAxisColors == zoomedInAxisColors,
          "the perspective 3D view grid keeps a fixed world-space render distance and depth fade when the wheel changes zoom instead of growing or shrinking with the camera distance");
}
