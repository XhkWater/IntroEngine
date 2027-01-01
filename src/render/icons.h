#pragma once

#include "core/common.h"

namespace intro {

class DrawList;

namespace icons {

// All icons are drawn by Intro Engine's own 2D primitives (no icon fonts/images).
void Star(DrawList& draw, Vec2 center, float radius, bool filled, Color color);
void Folder(DrawList& draw, const Rect& box, Color color);
void Person(DrawList& draw, const Rect& box, Color color);
void Help(DrawList& draw, const Rect& box, Color color);
void Gear(DrawList& draw, const Rect& box, Color color);
void Search(DrawList& draw, const Rect& box, Color color);
void Plus(DrawList& draw, const Rect& box, Color color);
void Chevron(DrawList& draw, const Rect& box, bool up, Color color);
void Close(DrawList& draw, const Rect& box, Color color);
void Refresh(DrawList& draw, const Rect& box, Color color);
void Check(DrawList& draw, const Rect& box, Color color);
void More(DrawList& draw, const Rect& box, Color color);
void MinusCircle(DrawList& draw, const Rect& box, Color color);
void Trash(DrawList& draw, const Rect& box, Color color);
void File(DrawList& draw, const Rect& box, Color color);
void Code(DrawList& draw, const Rect& box, Color color);
void Terminal(DrawList& draw, const Rect& box, Color color);
void Cube(DrawList& draw, const Rect& box, Color color);
// Blender-like "Empty" object icon: a small three-axis triad.
void Empty(DrawList& draw, const Rect& box, Color color);
// Unity-style light object icons: Directional (sun), Point (bulb),
// Spot (cone) and Area (emitting rectangle).
void Sun(DrawList& draw, const Rect& box, Color color);
void LightBulb(DrawList& draw, const Rect& box, Color color);
void SpotLight(DrawList& draw, const Rect& box, Color color);
void AreaLight(DrawList& draw, const Rect& box, Color color);
// Unity-style Camera object icon: a film camera silhouette with two reels,
// a rounded body and a lens barrel pointing right.
void Camera(DrawList& draw, const Rect& box, Color color);

} // namespace icons
} // namespace intro
