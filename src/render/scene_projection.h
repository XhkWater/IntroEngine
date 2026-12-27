#pragma once

#include "core/common.h"

#include <cmath>

namespace intro {

// Near distance shared by the software viewport renderer, its edit-mode depth
// map and viewport picking. Geometry in front of this plane is projected; a
// triangle crossing the plane is clipped instead of being discarded.
constexpr float kSceneNearPlane = 0.05f;

struct SceneClippedVertex {
    Vec3 camera{};
    Vec3 world{};
    Vec2 uv{};
    // Optional per-vertex attribute (Shade Smooth vertex normals). Interpolated
    // with the same edge parameter as world / uv when the near plane cuts the
    // triangle, so pixels shaded from a clipped triangle still see the right
    // smooth normal at the clipped corners.
    Vec3 normal{};
};

// Clips a world-space triangle against the perspective near plane.
// `camera` exposes eye / right / up / forward / perspective (the viewport's
// cpu camera types). The result is a convex polygon in winding order: three
// vertices when the triangle is fully in front (or orthographic), four when
// the near plane cuts off one corner. Nothing is returned for a triangle
// entirely behind the plane. World positions are interpolated with the same
// edge parameter as the camera-space positions, so perspective-correct depth,
// shading and shadow rays all see the original surface.
template <typename Camera>
int SceneClipTriangleNear(const Camera& camera, const Vec3& wa, const Vec3& wb, const Vec3& wc,
                          SceneClippedVertex (&out)[4], const Vec2* uva = nullptr,
                          const Vec2* uvb = nullptr, const Vec2* uvc = nullptr,
                          const Vec3* normalA = nullptr, const Vec3* normalB = nullptr,
                          const Vec3* normalC = nullptr) {
    const auto dot = [](const Vec3& a, const Vec3& b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    };
    const auto sub = [](const Vec3& a, const Vec3& b) {
        return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
    };
    const auto lerp = [](const Vec3& a, const Vec3& b, float t) {
        return Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                    a.z + (b.z - a.z) * t};
    };
    const Vec3 world[3] = {wa, wb, wc};
    SceneClippedVertex input[3];
    for (int i = 0; i < 3; ++i) {
        const Vec3 rel = sub(world[i], camera.eye);
        input[i].camera = {dot(rel, camera.right), dot(rel, camera.up),
                           dot(rel, camera.forward)};
        input[i].world = world[i];
        const Vec2* uv = i == 0 ? uva : (i == 1 ? uvb : uvc);
        input[i].uv = uv ? *uv : Vec2{};
        const Vec3* normal = i == 0 ? normalA : (i == 1 ? normalB : normalC);
        input[i].normal = normal ? *normal : Vec3{};
    }
    if (!camera.perspective) {
        out[0] = input[0];
        out[1] = input[1];
        out[2] = input[2];
        return 3;
    }
    int count = 0;
    for (int i = 0; i < 3; ++i) {
        const SceneClippedVertex& current = input[i];
        const SceneClippedVertex& next = input[(i + 1) % 3];
        // Editor cameras use the shared near plane; a Camera component preview
        // carries its own nearClipPlane in `nearPlane`.
        const float nearPlane = camera.nearPlane;
        const bool currentInside = current.camera.z >= nearPlane;
        const bool nextInside = next.camera.z >= nearPlane;
        if (currentInside) {
            if (count < 4) {
                out[count] = current;
            }
            ++count;
        }
        if (currentInside != nextInside) {
            const float delta = next.camera.z - current.camera.z;
            // The inside / outside mismatch guarantees a non-zero delta.
            const float t = (nearPlane - current.camera.z) / delta;
            SceneClippedVertex crossing;
            crossing.camera = {current.camera.x + (next.camera.x - current.camera.x) * t,
                               current.camera.y + (next.camera.y - current.camera.y) * t,
                               nearPlane};
            crossing.world = lerp(current.world, next.world, t);
            crossing.uv = {current.uv.x + (next.uv.x - current.uv.x) * t,
                           current.uv.y + (next.uv.y - current.uv.y) * t};
            crossing.normal = lerp(current.normal, next.normal, t);
            if (count < 4) {
                out[count] = crossing;
            }
            ++count;
        }
    }
    // A triangle can only gain at most one vertex against a single plane.
    return count <= 4 ? count : 0;
}

} // namespace intro
