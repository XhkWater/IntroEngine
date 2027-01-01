#include "render/draw.h"

#include "core/i18n.h"
#include "render/font.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace intro {
namespace {

UiVertex MakeVertex(float x, float y, Color color, float u = 0.0f, float v = 0.0f) {
    return {x, y, PackColor(color), u, v};
}

} // namespace

void DrawList::Clear() {
    vertices_.clear();
    commands_.clear();
    images_.clear();
    scissor_ = {0.0f, 0.0f, 1.0e9f, 1.0e9f};
    clip_ = false;
    layer_ = DrawLayer::Base;
}

void DrawList::SetScissor(const Rect& rect) {
    scissor_ = rect;
    clip_ = true;
}

void DrawList::ResetScissor() {
    scissor_ = {0.0f, 0.0f, 1.0e9f, 1.0e9f};
    clip_ = false;
}

bool DrawList::SameRect(const Rect& a, const Rect& b) {
    return std::fabs(a.x - b.x) < 0.01f && std::fabs(a.y - b.y) < 0.01f &&
           std::fabs(a.w - b.w) < 0.01f && std::fabs(a.h - b.h) < 0.01f;
}

bool DrawList::SameScissor(const DrawCommand& cmd, bool clip, const Rect& rect) {
    return cmd.clip == clip && SameRect(cmd.scissor, rect);
}

void DrawList::Ensure(PrimitiveKind kind) {
    if (commands_.empty() || commands_.back().kind != kind ||
        commands_.back().layer != layer_ ||
        !SameScissor(commands_.back(), clip_, scissor_)) {
        DrawCommand command;
        command.kind = kind;
        command.layer = layer_;
        command.scissor = scissor_;
        command.clip = clip_;
        command.first = static_cast<uint32_t>(vertices_.size());
        commands_.push_back(command);
    }
}

void DrawList::EnsureImage() {
    DrawCommand command;
    command.kind = PrimitiveKind::Image;
    command.layer = layer_;
    command.scissor = scissor_;
    command.clip = clip_;
    command.first = static_cast<uint32_t>(vertices_.size());
    commands_.push_back(command);
}

void DrawList::AddTriangleRaw(const UiVertex& a, const UiVertex& b, const UiVertex& c) {
    if (commands_.empty()) {
        return;
    }
    vertices_.push_back(a);
    vertices_.push_back(b);
    vertices_.push_back(c);
    commands_.back().count += 3;
}

void DrawList::AddTriangle(Vec2 a, Vec2 b, Vec2 c, Color color) {
    Ensure(PrimitiveKind::Solid);
    AddTriangleRaw(MakeVertex(a.x, a.y, color), MakeVertex(b.x, b.y, color),
                   MakeVertex(c.x, c.y, color));
}

void DrawList::AddQuad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Color color) {
    Ensure(PrimitiveKind::Solid);
    const UiVertex va = MakeVertex(a.x, a.y, color);
    const UiVertex vb = MakeVertex(b.x, b.y, color);
    const UiVertex vc = MakeVertex(c.x, c.y, color);
    const UiVertex vd = MakeVertex(d.x, d.y, color);
    AddTriangleRaw(va, vb, vc);
    AddTriangleRaw(va, vc, vd);
}

void DrawList::AddRect(const Rect& rect, Color color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || color.a == 0) {
        return;
    }
    AddQuad({rect.x, rect.y}, {rect.right(), rect.y}, {rect.right(), rect.bottom()},
            {rect.x, rect.bottom()}, color);
}

void DrawList::AddSolidRects(const SolidRect* rects, size_t count) {
    if (rects == nullptr || count == 0) {
        return;
    }
    size_t valid = 0;
    for (size_t i = 0; i < count; ++i) {
        if (rects[i].rect.w > 0.0f && rects[i].rect.h > 0.0f && rects[i].color.a != 0) {
            ++valid;
        }
    }
    if (valid == 0) {
        return;
    }
    Ensure(PrimitiveKind::Solid);
    const size_t start = vertices_.size();
    vertices_.resize(start + valid * 6);
    UiVertex* out = vertices_.data() + start;
    for (size_t i = 0; i < count; ++i) {
        const SolidRect& item = rects[i];
        const Rect& rect = item.rect;
        if (rect.w <= 0.0f || rect.h <= 0.0f || item.color.a == 0) {
            continue;
        }
        const uint32_t packed = PackColor(item.color);
        const float x0 = rect.x;
        const float y0 = rect.y;
        const float x1 = rect.right();
        const float y1 = rect.bottom();
        const UiVertex a{x0, y0, packed, 0.0f, 0.0f};
        const UiVertex b{x1, y0, packed, 0.0f, 0.0f};
        const UiVertex c{x1, y1, packed, 0.0f, 0.0f};
        const UiVertex d{x0, y1, packed, 0.0f, 0.0f};
        out[0] = a;
        out[1] = b;
        out[2] = c;
        out[3] = a;
        out[4] = c;
        out[5] = d;
        out += 6;
    }
    commands_.back().count += static_cast<uint32_t>(valid * 6);
}

void DrawList::AddImage(const Rect& rect, uint32_t width, uint32_t height,
                        const Color* pixels) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || width == 0 || height == 0 || pixels == nullptr) {
        return;
    }
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (count > (std::numeric_limits<size_t>::max)() / sizeof(Color)) {
        return;
    }
    DrawImage image;
    image.rect = rect;
    image.width = width;
    image.height = height;
    image.pixels.assign(pixels, pixels + count);
    const uint32_t index = static_cast<uint32_t>(images_.size());
    images_.push_back(std::move(image));
    // Every bitmap is its own command: consecutive images can share scissor
    // and kind but still need their own texture binding.
    EnsureImage();
    commands_.back().image = index;
    const uint32_t white = PackColor(Color{255, 255, 255, 255});
    const float x0 = rect.x;
    const float y0 = rect.y;
    const float x1 = rect.right();
    const float y1 = rect.bottom();
    const UiVertex a{x0, y0, white, 0.0f, 0.0f};
    const UiVertex b{x1, y0, white, 1.0f, 0.0f};
    const UiVertex c{x1, y1, white, 1.0f, 1.0f};
    const UiVertex d{x0, y1, white, 0.0f, 1.0f};
    AddTriangleRaw(a, b, c);
    AddTriangleRaw(a, c, d);
}

void DrawList::AddImageQuad(const Vec2 corners[4], uint32_t width, uint32_t height,
                            const Color* pixels) {
    if (corners == nullptr || width == 0 || height == 0 || pixels == nullptr) {
        return;
    }
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (count > (std::numeric_limits<size_t>::max)() / sizeof(Color)) {
        return;
    }
    DrawImage image;
    image.width = width;
    image.height = height;
    image.pixels.assign(pixels, pixels + count);
    float minX = corners[0].x, maxX = corners[0].x;
    float minY = corners[0].y, maxY = corners[0].y;
    for (int i = 1; i < 4; ++i) {
        minX = std::min(minX, corners[i].x);
        maxX = std::max(maxX, corners[i].x);
        minY = std::min(minY, corners[i].y);
        maxY = std::max(maxY, corners[i].y);
    }
    image.rect = {minX, minY, std::max(0.0f, maxX - minX), std::max(0.0f, maxY - minY)};
    const uint32_t index = static_cast<uint32_t>(images_.size());
    images_.push_back(std::move(image));
    EnsureImage();
    commands_.back().image = index;
    const uint32_t white = PackColor(Color{255, 255, 255, 255});
    const UiVertex a{corners[0].x, corners[0].y, white, 0.0f, 0.0f};
    const UiVertex b{corners[1].x, corners[1].y, white, 1.0f, 0.0f};
    const UiVertex c{corners[2].x, corners[2].y, white, 1.0f, 1.0f};
    const UiVertex d{corners[3].x, corners[3].y, white, 0.0f, 1.0f};
    AddTriangleRaw(a, b, c);
    AddTriangleRaw(a, c, d);
}

void DrawList::AddRoundedRect(const Rect& rect, float radius, Color color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || color.a == 0) {
        return;
    }
    float r = std::clamp(radius, 0.0f, std::min(rect.w, rect.h) * 0.5f);
    if (r < 0.5f) {
        AddRect(rect, color);
        return;
    }

    Ensure(PrimitiveKind::Solid);
    AddQuad({rect.x + r, rect.y}, {rect.right() - r, rect.y}, {rect.right() - r, rect.bottom()},
            {rect.x + r, rect.bottom()}, color);
    AddQuad({rect.x, rect.y + r}, {rect.x + r, rect.y + r}, {rect.x + r, rect.bottom() - r},
            {rect.x, rect.bottom() - r}, color);
    AddQuad({rect.right() - r, rect.y + r}, {rect.right(), rect.y + r},
            {rect.right(), rect.bottom() - r}, {rect.right() - r, rect.bottom() - r}, color);

    struct Corner {
        Vec2 center;
        float startAngle;
    };
    const Corner corners[4] = {
        {{rect.x + r, rect.y + r}, kPi},                             // top-left
        {{rect.right() - r, rect.y + r}, kPi * 1.5f},                // top-right
        {{rect.right() - r, rect.bottom() - r}, 0.0f},               // bottom-right
        {{rect.x + r, rect.bottom() - r}, kPi * 0.5f},               // bottom-left
    };
    const int segments = std::max(3, std::min(12, static_cast<int>(std::ceil(r * 0.9f)) + 3));
    for (const Corner& corner : corners) {
        for (int i = 0; i < segments; ++i) {
            const float a0 = corner.startAngle + (kPi * 0.5f) * (static_cast<float>(i) / segments);
            const float a1 =
                corner.startAngle + (kPi * 0.5f) * (static_cast<float>(i + 1) / segments);
            const Vec2 p0{corner.center.x + std::cos(a0) * r,
                          corner.center.y + std::sin(a0) * r};
            const Vec2 p1{corner.center.x + std::cos(a1) * r,
                          corner.center.y + std::sin(a1) * r};
            AddTriangleRaw(MakeVertex(corner.center.x, corner.center.y, color),
                           MakeVertex(p0.x, p0.y, color), MakeVertex(p1.x, p1.y, color));
        }
    }
}

void DrawList::AddRoundedRectOutline(const Rect& rect, float radius, float thickness, Color color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || color.a == 0 || thickness <= 0.0f) {
        return;
    }
    float r = std::clamp(radius, 0.0f, std::min(rect.w, rect.h) * 0.5f);
    const float t = std::min(thickness, std::min(rect.w, rect.h) * 0.49f);
    if (r < 0.5f) {
        AddRect({rect.x, rect.y, rect.w, t}, color);
        AddRect({rect.x, rect.bottom() - t, rect.w, t}, color);
        AddRect({rect.x, rect.y + t, t, rect.h - t * 2.0f}, color);
        AddRect({rect.right() - t, rect.y + t, t, rect.h - t * 2.0f}, color);
        return;
    }

    Ensure(PrimitiveKind::Solid);
    AddRect({rect.x + r, rect.y, rect.w - r * 2.0f, t}, color);
    AddRect({rect.x + r, rect.bottom() - t, rect.w - r * 2.0f, t}, color);
    AddRect({rect.x, rect.y + r, t, rect.h - r * 2.0f}, color);
    AddRect({rect.right() - t, rect.y + r, t, rect.h - r * 2.0f}, color);

    struct Corner {
        Vec2 center;
        float startAngle;
    };
    const Corner corners[4] = {
        {{rect.x + r, rect.y + r}, kPi},
        {{rect.right() - r, rect.y + r}, kPi * 1.5f},
        {{rect.right() - r, rect.bottom() - r}, 0.0f},
        {{rect.x + r, rect.bottom() - r}, kPi * 0.5f},
    };
    const float inner = std::max(0.0f, r - t);
    const int segments = std::max(3, std::min(14, static_cast<int>(std::ceil(r)) + 3));
    for (const Corner& corner : corners) {
        for (int i = 0; i < segments; ++i) {
            const float a0 = corner.startAngle + (kPi * 0.5f) * (static_cast<float>(i) / segments);
            const float a1 =
                corner.startAngle + (kPi * 0.5f) * (static_cast<float>(i + 1) / segments);
            const Vec2 outer0{corner.center.x + std::cos(a0) * r,
                              corner.center.y + std::sin(a0) * r};
            const Vec2 outer1{corner.center.x + std::cos(a1) * r,
                              corner.center.y + std::sin(a1) * r};
            if (inner <= 0.01f) {
                AddTriangleRaw(MakeVertex(corner.center.x, corner.center.y, color),
                               MakeVertex(outer0.x, outer0.y, color),
                               MakeVertex(outer1.x, outer1.y, color));
            } else {
                const Vec2 inner0{corner.center.x + std::cos(a0) * inner,
                                  corner.center.y + std::sin(a0) * inner};
                const Vec2 inner1{corner.center.x + std::cos(a1) * inner,
                                  corner.center.y + std::sin(a1) * inner};
                AddTriangleRaw(MakeVertex(outer0.x, outer0.y, color),
                               MakeVertex(inner0.x, inner0.y, color),
                               MakeVertex(inner1.x, inner1.y, color));
                AddTriangleRaw(MakeVertex(outer0.x, outer0.y, color),
                               MakeVertex(inner1.x, inner1.y, color),
                               MakeVertex(outer1.x, outer1.y, color));
            }
        }
    }
}

void DrawList::AddCircle(Vec2 center, float radius, Color color, int segments) {
    if (radius <= 0.0f || color.a == 0) {
        return;
    }
    Ensure(PrimitiveKind::Solid);
    segments = std::max(6, segments);
    const UiVertex centerVertex = MakeVertex(center.x, center.y, color);
    for (int i = 0; i < segments; ++i) {
        const float a0 = (2.0f * kPi) * (static_cast<float>(i) / segments);
        const float a1 = (2.0f * kPi) * (static_cast<float>(i + 1) / segments);
        const Vec2 p0{center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius};
        const Vec2 p1{center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius};
        AddTriangleRaw(centerVertex, MakeVertex(p0.x, p0.y, color),
                       MakeVertex(p1.x, p1.y, color));
    }
}

void DrawList::AddRing(Vec2 center, float outerRadius, float innerRadius, Color color,
                       int segments) {
    if (outerRadius <= 0.0f || color.a == 0) {
        return;
    }
    innerRadius = std::clamp(innerRadius, 0.0f, outerRadius);
    Ensure(PrimitiveKind::Solid);
    segments = std::max(8, segments);
    for (int i = 0; i < segments; ++i) {
        const float a0 = (2.0f * kPi) * (static_cast<float>(i) / segments);
        const float a1 = (2.0f * kPi) * (static_cast<float>(i + 1) / segments);
        const Vec2 outer0{center.x + std::cos(a0) * outerRadius,
                          center.y + std::sin(a0) * outerRadius};
        const Vec2 outer1{center.x + std::cos(a1) * outerRadius,
                          center.y + std::sin(a1) * outerRadius};
        if (innerRadius <= 0.01f) {
            AddTriangleRaw(MakeVertex(center.x, center.y, color),
                           MakeVertex(outer0.x, outer0.y, color),
                           MakeVertex(outer1.x, outer1.y, color));
        } else {
            const Vec2 inner0{center.x + std::cos(a0) * innerRadius,
                              center.y + std::sin(a0) * innerRadius};
            const Vec2 inner1{center.x + std::cos(a1) * innerRadius,
                              center.y + std::sin(a1) * innerRadius};
            AddTriangleRaw(MakeVertex(outer0.x, outer0.y, color),
                           MakeVertex(inner0.x, inner0.y, color),
                           MakeVertex(inner1.x, inner1.y, color));
            AddTriangleRaw(MakeVertex(outer0.x, outer0.y, color),
                           MakeVertex(inner1.x, inner1.y, color),
                           MakeVertex(outer1.x, outer1.y, color));
        }
    }
}

void DrawList::AddLine(Vec2 a, Vec2 b, float thickness, Color color) {
    if (thickness <= 0.0f || color.a == 0) {
        return;
    }
    const float half = thickness * 0.5f;
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.001f) {
        AddCircle(a, half, color, 16);
        return;
    }
    const float nx = -dy / length * half;
    const float ny = dx / length * half;
    AddQuad({a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny},
            {a.x - nx, a.y - ny}, color);
    AddCircle(a, half, color, 16);
    AddCircle(b, half, color, 16);
}

void DrawList::AddLineGradient(Vec2 a, Vec2 b, float thickness, Color colorA, Color colorB) {
    if (thickness <= 0.0f || (colorA.a == 0 && colorB.a == 0)) {
        return;
    }
    const float half = thickness * 0.5f;
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.001f) {
        return;
    }
    const float nx = -dy / length * half;
    const float ny = dx / length * half;
    Ensure(PrimitiveKind::Solid);
    const UiVertex va1 = MakeVertex(a.x + nx, a.y + ny, colorA);
    const UiVertex vb1 = MakeVertex(b.x + nx, b.y + ny, colorB);
    const UiVertex vb2 = MakeVertex(b.x - nx, b.y - ny, colorB);
    const UiVertex va2 = MakeVertex(a.x - nx, a.y - ny, colorA);
    AddTriangleRaw(va1, vb1, vb2);
    AddTriangleRaw(va1, vb2, va2);
}

void DrawList::AddPolyline(const Vec2* points, int count, float thickness, Color color,
                           bool closed) {
    if (!points || count < 2) {
        return;
    }
    for (int i = 0; i + 1 < count; ++i) {
        AddLine(points[i], points[i + 1], thickness, color);
    }
    if (closed) {
        AddLine(points[count - 1], points[0], thickness, color);
    }
}

void DrawList::AddArc(Vec2 center, float radius, float startRadians, float endRadians,
                      float thickness, Color color, int segments) {
    if (radius <= 0.0f || thickness <= 0.0f) {
        return;
    }
    segments = std::max(2, segments);
    std::vector<Vec2> points;
    points.reserve(static_cast<size_t>(segments) + 1);
    for (int i = 0; i <= segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segments);
        const float angle = startRadians + (endRadians - startRadians) * t;
        points.push_back({center.x + std::cos(angle) * radius,
                          center.y + std::sin(angle) * radius});
    }
    for (size_t i = 0; i + 1 < points.size(); ++i) {
        AddLine(points[i], points[i + 1], thickness, color);
    }
    (void)points;
}

void DrawList::AddPolygonFan(const Vec2* points, int count, Color color) {
    if (!points || count < 3 || color.a == 0) {
        return;
    }
    Vec2 center{0.0f, 0.0f};
    for (int i = 0; i < count; ++i) {
        center.x += points[i].x;
        center.y += points[i].y;
    }
    center.x /= static_cast<float>(count);
    center.y /= static_cast<float>(count);
    Ensure(PrimitiveKind::Solid);
    const UiVertex centerVertex = MakeVertex(center.x, center.y, color);
    for (int i = 0; i < count; ++i) {
        const Vec2& a = points[i];
        const Vec2& b = points[(i + 1) % count];
        AddTriangleRaw(centerVertex, MakeVertex(a.x, a.y, color), MakeVertex(b.x, b.y, color));
    }
}

void DrawList::AddText(FontAtlas& fonts, float x, float baseline, const std::string& text,
                       int face, int pixelSize, Color color) {
    if (text.empty() || color.a == 0) {
        return;
    }
    // UI literals are translated here so every panel, menu and tooltip picks up
    // the active interface language without threading Tr() through each label.
    const std::string* display = &text;
    std::string translated;
    const char* mapped = TranslateUiText(text.c_str());
    if (mapped != text.c_str()) {
        translated = mapped;
        display = &translated;
    }
    const std::string& drawText = *display;
    Ensure(PrimitiveKind::Text);
    const float roundedBaseline = std::floor(baseline + 0.5f);
    float pen = x;
    int previous = 0;
    size_t index = 0;
    while (index < drawText.size()) {
        const uint32_t cp = Utf8Decode(drawText, index);
        if (previous != 0) {
            pen += fonts.Kerning(face, pixelSize, static_cast<uint32_t>(previous), cp);
        }
        const GlyphInfo* glyph = fonts.GetGlyph(face, pixelSize, cp);
        if (glyph) {
            if (glyph->hasBitmap) {
                const float x0 = std::floor(pen + 0.5f) + static_cast<float>(glyph->xoff);
                const float y0 = roundedBaseline + static_cast<float>(glyph->yoff);
                const float x1 = x0 + static_cast<float>(glyph->width);
                const float y1 = y0 + static_cast<float>(glyph->height);
                const uint32_t packed = PackColor(color);
                const UiVertex a{x0, y0, packed, glyph->u0, glyph->v0};
                const UiVertex b{x1, y0, packed, glyph->u1, glyph->v0};
                const UiVertex c{x1, y1, packed, glyph->u1, glyph->v1};
                const UiVertex d{x0, y1, packed, glyph->u0, glyph->v1};
                AddTriangleRaw(a, b, c);
                AddTriangleRaw(a, c, d);
            }
            pen += glyph->advance;
            previous = static_cast<int>(cp);
        }
    }
}

std::string DrawList::Ellipsize(FontAtlas& fonts, const std::string& text, int face,
                                int pixelSize, float maxWidth) const {
    if (text.empty() || maxWidth <= 0.0f) {
        return {};
    }
    const std::string* display = &text;
    std::string translated;
    const char* mapped = TranslateUiText(text.c_str());
    if (mapped != text.c_str()) {
        translated = mapped;
        display = &translated;
    }
    const std::string& source = *display;
    if (fonts.Measure(source, face, pixelSize) <= maxWidth) {
        return source;
    }
    const std::string ellipsis = "…";
    const float ellipsisWidth = fonts.Measure(ellipsis, face, pixelSize);
    if (ellipsisWidth > maxWidth) {
        return {};
    }

    std::vector<size_t> cuts;
    cuts.push_back(0);
    size_t index = 0;
    while (index < source.size()) {
        (void)Utf8Decode(source, index);
        cuts.push_back(index);
    }
    size_t end = cuts.size() - 1;
    while (end > 0) {
        const float width = fonts.MeasurePrefix(source, cuts[end], face, pixelSize);
        if (width + ellipsisWidth <= maxWidth) {
            break;
        }
        --end;
    }
    return source.substr(0, cuts[end]) + ellipsis;
}

void DrawList::AddTextEllipsized(FontAtlas& fonts, float x, float baseline,
                                 const std::string& text, int face, int pixelSize, Color color,
                                 float maxWidth) {
    AddText(fonts, x, baseline, Ellipsize(fonts, text, face, pixelSize, maxWidth), face,
            pixelSize, color);
}

} // namespace intro
