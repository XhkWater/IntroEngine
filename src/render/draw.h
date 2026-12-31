#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/common.h"

namespace intro {

class FontAtlas;

enum class PrimitiveKind : uint8_t {
    Solid,
    Text,
    Image,
};

// Menu / popup overlays are drawn in their own layer after plugin panels so
// a plugin's native Vulkan content can never cover host menus and dialogs.
enum class DrawLayer : uint8_t {
    Base = 0,
    Overlay = 1,
};

struct UiVertex {
    float x = 0.0f;
    float y = 0.0f;
    uint32_t color = 0;
    float u = 0.0f;
    float v = 0.0f;
};

struct DrawCommand {
    PrimitiveKind kind = PrimitiveKind::Solid;
    DrawLayer layer = DrawLayer::Base;
    Rect scissor{0.0f, 0.0f, 1.0e9f, 1.0e9f};
    bool clip = false;
    uint32_t first = 0;
    uint32_t count = 0;
    // Index into DrawList::Images() for PrimitiveKind::Image commands.
    uint32_t image = 0;
};

// One flat-coloured axis-aligned rectangle for AddSolidRects. Batching many
// rectangles appends their vertices in one go, which keeps per-pixel software
// shading (thousands of tiny colour runs) cheap to submit to the draw list.
struct SolidRect {
    Rect rect{};
    Color color{};
};

// An RGBA8 bitmap drawn (nearest-sampled) into `rect`. Textured software
// rasterised viewports submit their pixel buffer as one bitmap instead of
// thousands of per-pixel SolidRects, which would otherwise flood the UI
// vertex buffer and vertex shader as a textured face fills the viewport.
struct DrawImage {
    Rect rect{};
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<Color> pixels; // width * height, row-major from the top-left
};

class DrawList {
public:
    void Clear();
    void SetScissor(const Rect& rect);
    void ResetScissor();
    void SetLayer(DrawLayer layer) { layer_ = layer; }
    DrawLayer Layer() const { return layer_; }

    void AddRect(const Rect& rect, Color color);
    void AddSolidRects(const SolidRect* rects, size_t count);
    void AddImage(const Rect& rect, uint32_t width, uint32_t height, const Color* pixels);
    // Arbitrary convex quad (top-left, top-right, bottom-right, bottom-left).
    // Used by world-space UI widgets to honour perspective / rotation.
    void AddImageQuad(const Vec2 corners[4], uint32_t width, uint32_t height,
                      const Color* pixels);
    void AddRoundedRect(const Rect& rect, float radius, Color color);
    void AddRoundedRectOutline(const Rect& rect, float radius, float thickness, Color color);
    void AddCircle(Vec2 center, float radius, Color color, int segments = 48);
    void AddRing(Vec2 center, float outerRadius, float innerRadius, Color color, int segments = 64);
    void AddLine(Vec2 a, Vec2 b, float thickness, Color color);
    // Lightweight straight segment with per-endpoint colours and no round end
    // caps; used by the scene grid where thousands of tiny segments are drawn.
    void AddLineGradient(Vec2 a, Vec2 b, float thickness, Color colorA, Color colorB);
    void AddPolyline(const Vec2* points, int count, float thickness, Color color, bool closed = false);
    void AddArc(Vec2 center, float radius, float startRadians, float endRadians, float thickness,
                Color color, int segments = 32);
    void AddPolygonFan(const Vec2* points, int count, Color color);

    void AddText(FontAtlas& fonts, float x, float baseline, const std::string& text, int face,
                 int pixelSize, Color color);
    void AddTextEllipsized(FontAtlas& fonts, float x, float baseline, const std::string& text,
                           int face, int pixelSize, Color color, float maxWidth);
    std::string Ellipsize(FontAtlas& fonts, const std::string& text, int face, int pixelSize,
                          float maxWidth) const;

    const std::vector<UiVertex>& Vertices() const { return vertices_; }
    const std::vector<DrawCommand>& Commands() const { return commands_; }
    const std::vector<DrawImage>& Images() const { return images_; }

private:
    void Ensure(PrimitiveKind kind);
    void EnsureImage();
    void AddTriangle(Vec2 a, Vec2 b, Vec2 c, Color color);
    void AddQuad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Color color);
    void AddTriangleRaw(const UiVertex& a, const UiVertex& b, const UiVertex& c);
    static bool SameRect(const Rect& a, const Rect& b);
    static bool SameScissor(const DrawCommand& cmd, bool clip, const Rect& rect);

    std::vector<UiVertex> vertices_;
    std::vector<DrawCommand> commands_;
    std::vector<DrawImage> images_;
    Rect scissor_{0.0f, 0.0f, 1.0e9f, 1.0e9f};
    bool clip_ = false;
    DrawLayer layer_ = DrawLayer::Base;
};

// RAII helper for drawing a menu / popup into the overlay layer while keeping
// nested overlay calls and the caller's current layer intact.
class DrawLayerScope {
public:
    DrawLayerScope(DrawList& list, DrawLayer layer)
        : list_(list), previous_(list.Layer()) {
        list_.SetLayer(layer);
    }
    ~DrawLayerScope() { list_.SetLayer(previous_); }
    DrawLayerScope(const DrawLayerScope&) = delete;
    DrawLayerScope& operator=(const DrawLayerScope&) = delete;

private:
    DrawList& list_;
    DrawLayer previous_;
};

} // namespace intro
