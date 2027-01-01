#include "render/icons.h"

#include "render/draw.h"

#include <algorithm>
#include <cmath>

namespace intro::icons {
namespace {

float StrokeWidth(const Rect& box, float factor = 0.085f) {
    return std::max(1.4f, std::min(box.w, box.h) * factor);
}

Vec2 PointAt(const Rect& box, float nx, float ny) {
    return {box.x + box.w * nx, box.y + box.h * ny};
}

} // namespace

void Star(DrawList& draw, Vec2 center, float radius, bool filled, Color color) {
    constexpr int kPoints = 10;
    Vec2 points[kPoints];
    const float inner = radius * 0.43f;
    for (int i = 0; i < kPoints; ++i) {
        const float angle = -kPi * 0.5f + (2.0f * kPi) * (static_cast<float>(i) / kPoints);
        const float r = (i % 2 == 0) ? radius : inner;
        points[i] = {center.x + std::cos(angle) * r, center.y + std::sin(angle) * r};
    }
    if (filled) {
        draw.AddPolygonFan(points, kPoints, color);
    } else {
        draw.AddPolyline(points, kPoints, std::max(1.3f, radius * 0.19f), color, true);
    }
}

void Folder(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box);
    const Vec2 points[6] = {
        PointAt(box, 0.10f, 0.80f), PointAt(box, 0.10f, 0.27f),
        PointAt(box, 0.37f, 0.27f), PointAt(box, 0.46f, 0.37f),
        PointAt(box, 0.90f, 0.37f), PointAt(box, 0.90f, 0.80f),
    };
    draw.AddPolyline(points, 6, t, color, true);
}

void Person(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box);
    const Vec2 head{box.x + box.w * 0.5f, box.y + box.h * 0.32f};
    draw.AddRing(head, box.w * 0.16f, box.w * 0.16f - t, color, 32);
    draw.AddArc({box.x + box.w * 0.5f, box.y + box.h * 0.93f}, box.w * 0.34f,
                kPi + 0.35f, 2.0f * kPi - 0.35f, t, color, 28);
}

void Help(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box);
    const Vec2 center = box.center();
    const float radius = std::min(box.w, box.h) * 0.42f;
    draw.AddRing(center, radius, radius - t, color, 48);

    const Vec2 qCenter{box.x + box.w * 0.50f, box.y + box.h * 0.39f};
    const float qRadius = box.w * 0.13f;
    draw.AddArc(qCenter, qRadius, kPi * 1.15f, kPi * 2.15f, t, color, 16);
    const Vec2 start{qCenter.x + std::cos(kPi * 2.15f) * qRadius,
                     qCenter.y + std::sin(kPi * 2.15f) * qRadius};
    const Vec2 mid{box.x + box.w * 0.53f, box.y + box.h * 0.56f};
    const Vec2 stem{box.x + box.w * 0.50f, box.y + box.h * 0.63f};
    draw.AddLine(start, mid, t, color);
    draw.AddLine(mid, stem, t, color);
    draw.AddCircle({box.x + box.w * 0.50f, box.y + box.h * 0.73f},
                   std::max(1.2f, box.w * 0.042f), color, 16);
}

void Gear(DrawList& draw, const Rect& box, Color color) {
    const Vec2 center = box.center();
    const float radius = std::min(box.w, box.h) * 0.5f;
    const float t = std::max(1.5f, radius * 0.18f);
    const float toothThickness = std::max(1.8f, radius * 0.27f);
    for (int i = 0; i < 8; ++i) {
        const float angle = (2.0f * kPi) * static_cast<float>(i) / 8.0f;
        const Vec2 a{center.x + std::cos(angle) * radius * 0.47f,
                     center.y + std::sin(angle) * radius * 0.47f};
        const Vec2 b{center.x + std::cos(angle) * radius * 0.93f,
                     center.y + std::sin(angle) * radius * 0.93f};
        draw.AddLine(a, b, toothThickness, color);
    }
    draw.AddRing(center, radius * 0.63f, radius * 0.63f - t, color, 48);
}

void Search(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.10f);
    const Vec2 center{box.x + box.w * 0.42f, box.y + box.h * 0.42f};
    const float radius = std::min(box.w, box.h) * 0.28f;
    draw.AddRing(center, radius, radius - t, color, 40);
    draw.AddLine({box.x + box.w * 0.63f, box.y + box.h * 0.63f},
                 {box.x + box.w * 0.86f, box.y + box.h * 0.86f}, t, color);
}

void Plus(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.13f);
    const Vec2 a{box.x + box.w * 0.5f, box.y + box.h * 0.22f};
    const Vec2 b{box.x + box.w * 0.5f, box.y + box.h * 0.78f};
    const Vec2 c{box.x + box.w * 0.22f, box.y + box.h * 0.5f};
    const Vec2 d{box.x + box.w * 0.78f, box.y + box.h * 0.5f};
    draw.AddLine(a, b, t, color);
    draw.AddLine(c, d, t, color);
}

void Chevron(DrawList& draw, const Rect& box, bool up, Color color) {
    const float t = StrokeWidth(box, 0.12f);
    const float y0 = up ? 0.62f : 0.38f;
    const float y1 = up ? 0.38f : 0.62f;
    const Vec2 points[3] = {PointAt(box, 0.27f, y0), PointAt(box, 0.5f, y1),
                            PointAt(box, 0.73f, y0)};
    draw.AddPolyline(points, 3, t, color);
}

void Close(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.10f);
    draw.AddLine(PointAt(box, 0.27f, 0.27f), PointAt(box, 0.73f, 0.73f), t, color);
    draw.AddLine(PointAt(box, 0.73f, 0.27f), PointAt(box, 0.27f, 0.73f), t, color);
}

void Refresh(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.10f);
    const Vec2 center = box.center();
    const float radius = std::min(box.w, box.h) * 0.32f;
    const float start = kPi * 0.30f;
    const float end = kPi * 1.85f;
    draw.AddArc(center, radius, start, end, t, color, 32);

    const Vec2 tip{center.x + std::cos(start) * radius, center.y + std::sin(start) * radius};
    const Vec2 arm0{tip.x + std::cos(start - 0.55f) * radius * 0.42f,
                    tip.y + std::sin(start - 0.55f) * radius * 0.42f};
    const Vec2 arm1{tip.x + std::cos(start + 0.55f) * radius * 0.42f,
                    tip.y + std::sin(start + 0.55f) * radius * 0.42f};
    draw.AddLine(tip, arm0, t, color);
    draw.AddLine(tip, arm1, t, color);
}

void Check(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.12f);
    const Vec2 points[3] = {PointAt(box, 0.24f, 0.52f), PointAt(box, 0.43f, 0.71f),
                            PointAt(box, 0.77f, 0.30f)};
    draw.AddPolyline(points, 3, t, color);
}

void More(DrawList& draw, const Rect& box, Color color) {
    const float radius = std::max(1.2f, std::min(box.w, box.h) * 0.070f);
    draw.AddCircle(PointAt(box, 0.25f, 0.5f), radius, color, 20);
    draw.AddCircle(PointAt(box, 0.50f, 0.5f), radius, color, 20);
    draw.AddCircle(PointAt(box, 0.75f, 0.5f), radius, color, 20);
}

void MinusCircle(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.085f);
    const Vec2 center = box.center();
    const float radius = std::min(box.w, box.h) * 0.40f;
    draw.AddRing(center, radius, radius - t, color, 44);
    draw.AddLine(PointAt(box, 0.30f, 0.5f), PointAt(box, 0.70f, 0.5f), t, color);
}

void Trash(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.080f);
    draw.AddLine(PointAt(box, 0.20f, 0.30f), PointAt(box, 0.80f, 0.30f), t, color);
    draw.AddLine(PointAt(box, 0.42f, 0.20f), PointAt(box, 0.58f, 0.20f), t, color);
    draw.AddLine(PointAt(box, 0.42f, 0.20f), PointAt(box, 0.40f, 0.30f), t, color);
    draw.AddLine(PointAt(box, 0.58f, 0.20f), PointAt(box, 0.60f, 0.30f), t, color);
    draw.AddLine(PointAt(box, 0.30f, 0.34f), PointAt(box, 0.34f, 0.82f), t, color);
    draw.AddLine(PointAt(box, 0.70f, 0.34f), PointAt(box, 0.66f, 0.82f), t, color);
    draw.AddLine(PointAt(box, 0.34f, 0.82f), PointAt(box, 0.66f, 0.82f), t, color);
    draw.AddLine(PointAt(box, 0.44f, 0.44f), PointAt(box, 0.45f, 0.70f), t * 0.8f, color);
    draw.AddLine(PointAt(box, 0.56f, 0.44f), PointAt(box, 0.55f, 0.70f), t * 0.8f, color);
}

void File(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.085f);
    const Vec2 points[6] = {
        PointAt(box, 0.25f, 0.10f), PointAt(box, 0.62f, 0.10f),
        PointAt(box, 0.80f, 0.29f), PointAt(box, 0.80f, 0.90f),
        PointAt(box, 0.25f, 0.90f), PointAt(box, 0.25f, 0.10f),
    };
    draw.AddPolyline(points, 6, t, color);
    draw.AddPolyline(points + 1, 3, t, color);
    draw.AddLine(PointAt(box, 0.40f, 0.54f), PointAt(box, 0.66f, 0.54f), t * 0.85f, color);
    draw.AddLine(PointAt(box, 0.40f, 0.70f), PointAt(box, 0.66f, 0.70f), t * 0.85f, color);
}

void Code(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.095f);
    const Vec2 left[3] = {PointAt(box, 0.33f, 0.25f), PointAt(box, 0.11f, 0.50f),
                          PointAt(box, 0.33f, 0.75f)};
    const Vec2 right[3] = {PointAt(box, 0.67f, 0.25f), PointAt(box, 0.89f, 0.50f),
                           PointAt(box, 0.67f, 0.75f)};
    draw.AddPolyline(left, 3, t, color);
    draw.AddPolyline(right, 3, t, color);
    draw.AddLine(PointAt(box, 0.56f, 0.20f), PointAt(box, 0.44f, 0.80f), t, color);
}

void Terminal(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.095f);
    const Vec2 prompt[3] = {PointAt(box, 0.16f, 0.28f), PointAt(box, 0.42f, 0.50f),
                            PointAt(box, 0.16f, 0.72f)};
    draw.AddPolyline(prompt, 3, t, color);
    draw.AddLine(PointAt(box, 0.54f, 0.72f), PointAt(box, 0.86f, 0.72f), t, color);
}

void Cube(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.085f);
    const Vec2 hexagon[6] = {
        PointAt(box, 0.50f, 0.08f), PointAt(box, 0.87f, 0.29f),
        PointAt(box, 0.87f, 0.71f), PointAt(box, 0.50f, 0.92f),
        PointAt(box, 0.13f, 0.71f), PointAt(box, 0.13f, 0.29f),
    };
    draw.AddPolyline(hexagon, 6, t, color, true);
    draw.AddLine(PointAt(box, 0.50f, 0.08f), PointAt(box, 0.50f, 0.50f), t, color);
    draw.AddLine(PointAt(box, 0.13f, 0.29f), PointAt(box, 0.50f, 0.50f), t, color);
    draw.AddLine(PointAt(box, 0.87f, 0.29f), PointAt(box, 0.50f, 0.50f), t, color);
}

void Empty(DrawList& draw, const Rect& box, Color color) {
    const float t = StrokeWidth(box, 0.080f);
    const Vec2 center = PointAt(box, 0.50f, 0.52f);
    draw.AddLine(center, PointAt(box, 0.50f, 0.12f), t, color);
    draw.AddLine(center, PointAt(box, 0.14f, 0.82f), t, color);
    draw.AddLine(center, PointAt(box, 0.86f, 0.82f), t, color);
    draw.AddCircle(center, std::max(1.2f, std::min(box.w, box.h) * 0.075f), color, 12);
}

void Sun(DrawList& draw, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const float t = std::max(1.3f, size * 0.085f);
    const Vec2 center = box.center();
    draw.AddCircle(center, size * 0.18f, color, 20);
    for (int i = 0; i < 8; ++i) {
        const float angle = static_cast<float>(i) * (kPi * 0.25f);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        draw.AddLine({center.x + c * size * 0.32f, center.y + s * size * 0.32f},
                     {center.x + c * size * 0.47f, center.y + s * size * 0.47f}, t, color);
    }
}

void LightBulb(DrawList& draw, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const float t = StrokeWidth(box, 0.082f);
    const Vec2 center = PointAt(box, 0.50f, 0.38f);
    const float radius = size * 0.245f;
    draw.AddRing(center, radius, radius - t, color, 28);
    draw.AddLine(PointAt(box, 0.38f, 0.59f), PointAt(box, 0.415f, 0.79f), t, color);
    draw.AddLine(PointAt(box, 0.62f, 0.59f), PointAt(box, 0.585f, 0.79f), t, color);
    draw.AddLine(PointAt(box, 0.415f, 0.79f), PointAt(box, 0.585f, 0.79f), t, color);
    draw.AddLine(PointAt(box, 0.43f, 0.90f), PointAt(box, 0.57f, 0.90f), t, color);
}

void SpotLight(DrawList& draw, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const float t = std::max(1.3f, size * 0.080f);
    const Vec2 apex = PointAt(box, 0.24f, 0.26f);
    const Vec2 first = PointAt(box, 0.67f, 0.88f);
    const Vec2 second = PointAt(box, 0.92f, 0.56f);
    draw.AddCircle(apex, size * 0.105f, color, 16);
    draw.AddLine(apex, first, t, color);
    draw.AddLine(apex, second, t, color);
    draw.AddLine(first, second, t, color);
}

void AreaLight(DrawList& draw, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const float t = std::max(1.3f, size * 0.080f);
    const Rect panel{box.x + box.w * 0.16f, box.y + box.h * 0.16f, box.w * 0.68f,
                     box.h * 0.38f};
    draw.AddRoundedRectOutline(panel, size * 0.07f, t, color);
    draw.AddLine(PointAt(box, 0.34f, 0.66f), PointAt(box, 0.24f, 0.88f), t, color);
    draw.AddLine(PointAt(box, 0.50f, 0.66f), PointAt(box, 0.50f, 0.92f), t, color);
    draw.AddLine(PointAt(box, 0.66f, 0.66f), PointAt(box, 0.76f, 0.88f), t, color);
}

void Camera(DrawList& draw, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const float t = std::max(1.3f, size * 0.080f);
    // Two film reels sit on top of the camera body.
    draw.AddRing(PointAt(box, 0.29f, 0.255f), size * 0.145f, size * 0.145f - t, color, 24);
    draw.AddRing(PointAt(box, 0.635f, 0.225f), size * 0.120f, size * 0.120f - t, color, 20);
    // Rounded body.
    const Rect body{box.x + box.w * 0.08f, box.y + box.h * 0.37f, box.w * 0.61f,
                    box.h * 0.46f};
    draw.AddRoundedRectOutline(body, size * 0.09f, t, color);
    // Lens barrel flaring out to the right.
    const Vec2 lens[4] = {
        PointAt(box, 0.69f, 0.48f), PointAt(box, 0.93f, 0.39f),
        PointAt(box, 0.93f, 0.81f), PointAt(box, 0.69f, 0.72f),
    };
    draw.AddPolyline(lens, 4, t, color, true);
    // A small recording light on the body.
    draw.AddCircle(PointAt(box, 0.23f, 0.60f), std::max(1.0f, size * 0.045f), color, 12);
}

} // namespace intro::icons
