#pragma once

// Header-only rigid body physics used by the standalone player.
//
// * Every scene object with a Rigidbody component is one dynamic body. Its
//   collision shapes are the non-trigger Collider components on the object
//   itself and on all of its descendants (until a descendant owns its own
//   Rigidbody).
// * Colliders without a Rigidbody are static obstacles.
// * Trigger colliders never block motion; they only report overlap events.
// * Shapes: Box (OBB), Capsule, and Auto (box fitted to the Mesh bounds).
//
// The simulation is intentionally small and deterministic: sequential
// impulses with Coulomb friction, restitution, Baumgarte bias and direct
// position correction, run in small substeps.

#include "scene/scene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace intro {
namespace physics {

namespace detail {

using intro::Vec3;

struct M3 {
    float m[3][3]{};
};

inline Vec3 PAdd(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 PSub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 PMul(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float PDot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 PCross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float PLength(const Vec3& a) { return std::sqrt(PDot(a, a)); }
inline Vec3 PNormalize(const Vec3& a) {
    const float length = PLength(a);
    return length > 1.0e-12f ? PMul(a, 1.0f / length) : Vec3{};
}

inline M3 M3Identity() {
    M3 r;
    r.m[0][0] = r.m[1][1] = r.m[2][2] = 1.0f;
    return r;
}

inline M3 M3Mul(const M3& a, const M3& b) {
    M3 r;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j];
        }
    }
    return r;
}

inline Vec3 M3MulVec(const M3& a, const Vec3& v) {
    return {a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z,
            a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z,
            a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z};
}

inline M3 M3Transpose(const M3& a) {
    M3 r;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r.m[i][j] = a.m[j][i];
        }
    }
    return r;
}

inline Vec3 M3Column(const M3& a, int column) {
    return {a.m[0][column], a.m[1][column], a.m[2][column]};
}

inline M3 M3FromColumns(const Vec3& c0, const Vec3& c1, const Vec3& c2) {
    M3 r;
    r.m[0][0] = c0.x; r.m[1][0] = c0.y; r.m[2][0] = c0.z;
    r.m[0][1] = c1.x; r.m[1][1] = c1.y; r.m[2][1] = c1.z;
    r.m[0][2] = c2.x; r.m[1][2] = c2.y; r.m[2][2] = c2.z;
    return r;
}

// R = Rz * Ry * Rx, the same XYZ Euler convention as SceneLocalMatrix.
inline M3 M3FromEuler(const Vec3& degrees) {
    const float x = degrees.x * kPi / 180.0f;
    const float y = degrees.y * kPi / 180.0f;
    const float z = degrees.z * kPi / 180.0f;
    const float cx = std::cos(x), sx = std::sin(x);
    const float cy = std::cos(y), sy = std::sin(y);
    const float cz = std::cos(z), sz = std::sin(z);
    M3 r;
    r.m[0][0] = cz * cy;
    r.m[0][1] = cz * sy * sx - sz * cx;
    r.m[0][2] = cz * sy * cx + sz * sx;
    r.m[1][0] = sz * cy;
    r.m[1][1] = sz * sy * sx + cz * cx;
    r.m[1][2] = sz * sy * cx - cz * sx;
    r.m[2][0] = -sy;
    r.m[2][1] = cy * sx;
    r.m[2][2] = cy * cx;
    return r;
}

inline Vec3 M3ToEuler(const M3& r) {
    const Vec3 col0 = M3Column(r, 0);
    const Vec3 col1 = M3Column(r, 1);
    const Vec3 col2 = M3Column(r, 2);
    const float sinY = std::clamp(-col0.z, -1.0f, 1.0f);
    float ex = 0.0f, ey = 0.0f, ez = 0.0f;
    if (std::fabs(sinY) < 0.999999f) {
        ey = std::asin(sinY);
        ex = std::atan2(col1.z, col2.z);
        ez = std::atan2(col0.y, col0.x);
    } else {
        ey = std::copysign(kPi * 0.5f, sinY);
        ex = std::atan2(-col2.y, col1.y);
        ez = 0.0f;
    }
    const float toDegrees = 180.0f / kPi;
    return {ex * toDegrees, ey * toDegrees, ez * toDegrees};
}

inline M3 M3FromAxisAngle(const Vec3& axis, float angle) {
    const Vec3 a = PNormalize(axis);
    const float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
    M3 r;
    r.m[0][0] = t * a.x * a.x + c;
    r.m[0][1] = t * a.x * a.y - s * a.z;
    r.m[0][2] = t * a.x * a.z + s * a.y;
    r.m[1][0] = t * a.x * a.y + s * a.z;
    r.m[1][1] = t * a.y * a.y + c;
    r.m[1][2] = t * a.y * a.z - s * a.x;
    r.m[2][0] = t * a.x * a.z - s * a.y;
    r.m[2][1] = t * a.y * a.z + s * a.x;
    r.m[2][2] = t * a.z * a.z + c;
    return r;
}

// Re-orthonormalises a rotation matrix; the third column is rebuilt from the
// first two so small numerical drift never accumulates.
inline M3 M3Orthonormalize(const M3& r) {
    const Vec3 c0 = PNormalize(M3Column(r, 0));
    Vec3 c1 = M3Column(r, 1);
    c1 = PNormalize(PSub(c1, PMul(c0, PDot(c0, c1))));
    if (PLength(c1) < 0.5f) {
        c1 = PNormalize(PCross(Vec3{0.0f, 0.0f, 1.0f}, c0));
        if (PLength(c1) < 0.5f) c1 = Vec3{0.0f, 1.0f, 0.0f};
    }
    const Vec3 c2 = PNormalize(PCross(c0, c1));
    return M3FromColumns(c0, c1, c2);
}

struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
};

// Rotation matrix (orthonormal, column-vector convention) to quaternion.
inline Quat QuatFromM3(const M3& r) {
    Quat q;
    const float trace = r.m[0][0] + r.m[1][1] + r.m[2][2];
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (r.m[2][1] - r.m[1][2]) / s;
        q.y = (r.m[0][2] - r.m[2][0]) / s;
        q.z = (r.m[1][0] - r.m[0][1]) / s;
    } else if (r.m[0][0] > r.m[1][1] && r.m[0][0] > r.m[2][2]) {
        const float s = std::sqrt(1.0f + r.m[0][0] - r.m[1][1] - r.m[2][2]) * 2.0f;
        q.w = (r.m[2][1] - r.m[1][2]) / s;
        q.x = 0.25f * s;
        q.y = (r.m[0][1] + r.m[1][0]) / s;
        q.z = (r.m[0][2] + r.m[2][0]) / s;
    } else if (r.m[1][1] > r.m[2][2]) {
        const float s = std::sqrt(1.0f + r.m[1][1] - r.m[0][0] - r.m[2][2]) * 2.0f;
        q.w = (r.m[0][2] - r.m[2][0]) / s;
        q.x = (r.m[0][1] + r.m[1][0]) / s;
        q.y = 0.25f * s;
        q.z = (r.m[1][2] + r.m[2][1]) / s;
    } else {
        const float s = std::sqrt(1.0f + r.m[2][2] - r.m[0][0] - r.m[1][1]) * 2.0f;
        q.w = (r.m[1][0] - r.m[0][1]) / s;
        q.x = (r.m[0][2] + r.m[2][0]) / s;
        q.y = (r.m[1][2] + r.m[2][1]) / s;
        q.z = 0.25f * s;
    }
    return q;
}

// Shortest-arc rotation interpolation: returns the rotation reached after
// turning `t` of the way from `a` to `b` (both orthonormal matrices).
inline M3 M3Interpolate(const M3& a, const M3& b, float t) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    const M3 delta = M3Mul(b, M3Transpose(a));
    Quat q = QuatFromM3(delta);
    if (q.w < 0.0f) {
        q.x = -q.x;
        q.y = -q.y;
        q.z = -q.z;
        q.w = -q.w;
    }
    const Vec3 axis{q.x, q.y, q.z};
    const float length = PLength(axis);
    if (length < 1.0e-7f) {
        return b;
    }
    const float angle = 2.0f * std::atan2(length, q.w);
    return M3Orthonormalize(M3Mul(M3FromAxisAngle(axis, angle * t), a));
}

inline Vec3 Mat4Point(const Mat4& m, const Vec3& p) {
    return {m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
            m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
            m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
}

struct Shape {
    int kind = 0; // 0 = box, 1 = capsule
    Vec3 center{};
    M3 axes = M3Identity();
    Vec3 half{0.5f, 0.5f, 0.5f};
    float radius = 0.5f;
    float halfSegment = 0.0f;
    Vec3 axis{0.0f, 0.0f, 1.0f};
    bool valid = false;
};

struct ContactPoint {
    Vec3 point{};
    Vec3 normal{}; // from shape A to shape B
    float penetration = 0.0f;
};

inline Vec3 SupportPoint(const Shape& shape, const Vec3& dir) {
    Vec3 p = shape.center;
    const float extents[3] = {shape.half.x, shape.half.y, shape.half.z};
    for (int i = 0; i < 3; ++i) {
        const Vec3 axis = M3Column(shape.axes, i);
        p = PAdd(p, PMul(axis, PDot(axis, dir) >= 0.0f ? extents[i] : -extents[i]));
    }
    return p;
}

// ---------------------------------------------------------------- Box / Box

// Closest points between two segments. Used for edge/edge box contacts.
inline void ClosestSegmentSegment(const Vec3& p1, const Vec3& q1, const Vec3& p2,
                                  const Vec3& q2, Vec3& c1, Vec3& c2) {
    const Vec3 d1 = PSub(q1, p1);
    const Vec3 d2 = PSub(q2, p2);
    const Vec3 r = PSub(p1, p2);
    const float a = PDot(d1, d1);
    const float e = PDot(d2, d2);
    const float f = PDot(d2, r);
    float s = 0.0f, t = 0.0f;
    const float eps = 1.0e-8f;
    if (a <= eps && e <= eps) {
        c1 = p1;
        c2 = p2;
        return;
    }
    if (a <= eps) {
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        const float c = PDot(d1, r);
        if (e <= eps) {
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const float b = PDot(d1, d2);
            const float denom = a * e - b * b;
            if (denom > eps) s = std::clamp((b * f - c * e) / denom, 0.0f, 1.0f);
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    c1 = PAdd(p1, PMul(d1, s));
    c2 = PAdd(p2, PMul(d2, t));
}

// Clips a convex polygon to the half-space dot(planeNormal, p) <= offset.
inline int ClipPolygonToPlane(const Vec3* in, int inCount, Vec3* out,
                              const Vec3& planeNormal, float offset) {
    if (inCount <= 0) return 0;
    int outCount = 0;
    Vec3 previous = in[inCount - 1];
    float previousDistance = PDot(planeNormal, previous) - offset;
    for (int i = 0; i < inCount; ++i) {
        const Vec3 current = in[i];
        const float currentDistance = PDot(planeNormal, current) - offset;
        if ((previousDistance <= 0.0f) != (currentDistance <= 0.0f)) {
            const float denominator = previousDistance - currentDistance;
            if (std::fabs(denominator) > 1.0e-12f && outCount < 24) {
                const float t = previousDistance / denominator;
                out[outCount++] = PAdd(previous, PMul(PSub(current, previous), t));
            }
        }
        if (currentDistance <= 0.0f && outCount < 24) {
            out[outCount++] = current;
        }
        previous = current;
        previousDistance = currentDistance;
    }
    return outCount;
}

// Builds the contact manifold for the face whose outward normal is n. The
// incident face on the other box is clipped against the reference face sides,
// then every clipped vertex below the reference plane becomes a contact.
// This is the standard SAT face-clipping manifold: unlike an "all vertices
// inside the other box" test it still sees corners that have passed through a
// thin box (for example a cube that has fallen through most of a thin floor).
inline int CollideBoxFaceManifold(const Shape& ref, int refAxis, const Shape& inc,
                                  const Vec3& n, ContactPoint* out, int maxOut) {
    const Vec3 refAxisVec[3] = {M3Column(ref.axes, 0), M3Column(ref.axes, 1),
                                M3Column(ref.axes, 2)};
    const Vec3 incAxisVec[3] = {M3Column(inc.axes, 0), M3Column(inc.axes, 1),
                                M3Column(inc.axes, 2)};
    const float refHalf[3] = {ref.half.x, ref.half.y, ref.half.z};
    const float incHalf[3] = {inc.half.x, inc.half.y, inc.half.z};

    // Face of the incident box that faces the reference box.
    int incAxis = 0;
    float incDot = PDot(incAxisVec[0], n);
    for (int k = 1; k < 3; ++k) {
        const float d = PDot(incAxisVec[k], n);
        if (std::fabs(d) > std::fabs(incDot)) {
            incDot = d;
            incAxis = k;
        }
    }
    // The incident face normal must point against n, so pick the signed axis
    // (positive or negative) that is most anti-parallel to n.
    const Vec3 incNormal =
        PMul(incAxisVec[incAxis], incDot >= 0.0f ? -1.0f : 1.0f);
    const Vec3 incCenter = PAdd(inc.center, PMul(incNormal, incHalf[incAxis]));
    const int ia = (incAxis + 1) % 3;
    const int ib = (incAxis + 2) % 3;
    const Vec3 incU = PMul(incAxisVec[ia], incHalf[ia]);
    const Vec3 incV = PMul(incAxisVec[ib], incHalf[ib]);
    Vec3 polygon[24];
    polygon[0] = PSub(PSub(incCenter, incU), incV);
    polygon[1] = PSub(PAdd(incCenter, incU), incV);
    polygon[2] = PAdd(PAdd(incCenter, incU), incV);
    polygon[3] = PAdd(PSub(incCenter, incU), incV);
    int count = 4;

    const int refU = (refAxis + 1) % 3;
    const int refV = (refAxis + 2) % 3;
    const Vec3 refFaceCenter = PAdd(ref.center, PMul(n, refHalf[refAxis]));
    const Vec3 u = refAxisVec[refU];
    const Vec3 v = refAxisVec[refV];
    const float uOffset = PDot(u, refFaceCenter);
    const float vOffset = PDot(v, refFaceCenter);
    const float uHalf = refHalf[refU];
    const float vHalf = refHalf[refV];
    Vec3 scratch[24];
    const Vec3 clipNormals[4] = {u, PMul(u, -1.0f), v, PMul(v, -1.0f)};
    const float clipOffsets[4] = {uOffset + uHalf, -uOffset + uHalf, vOffset + vHalf,
                                  -vOffset + vHalf};
    for (int plane = 0; plane < 4 && count > 0; ++plane) {
        const int next = ClipPolygonToPlane(polygon, count, scratch, clipNormals[plane],
                                            clipOffsets[plane]);
        std::copy(scratch, scratch + next, polygon);
        count = next;
    }

    // A small speculative slop keeps a resting face in contact while its
    // vertices are still a fraction of a millimetre above the plane.
    constexpr float kContactSlop = 0.0015f;
    const float planeOffset = PDot(n, refFaceCenter);
    ContactPoint candidates[24];
    int candidateCount = 0;
    for (int i = 0; i < count; ++i) {
        const float depth = planeOffset - PDot(n, polygon[i]);
        if (depth < -kContactSlop) continue;
        candidates[candidateCount++] = {polygon[i], n, std::max(0.0f, depth)};
    }
    std::sort(candidates, candidates + candidateCount,
              [](const ContactPoint& x, const ContactPoint& y) {
                  return x.penetration > y.penetration;
              });
    int resultCount = 0;
    for (int i = 0; i < candidateCount && resultCount < maxOut && resultCount < 4; ++i) {
        bool duplicate = false;
        for (int j = 0; j < resultCount; ++j) {
            const Vec3 d = PSub(candidates[i].point, out[j].point);
            if (PDot(d, d) < 1.0e-8f) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) out[resultCount++] = candidates[i];
    }
    return resultCount;
}

// Edge/edge contact for the separating axis perpendicular to edges ai and bj.
inline int CollideBoxEdge(const Shape& A, const Shape& B, int ai, int bj,
                          const Vec3& n, float penetration, ContactPoint* out) {
    const Vec3 a[3] = {M3Column(A.axes, 0), M3Column(A.axes, 1), M3Column(A.axes, 2)};
    const Vec3 b[3] = {M3Column(B.axes, 0), M3Column(B.axes, 1), M3Column(B.axes, 2)};
    const float ha[3] = {A.half.x, A.half.y, A.half.z};
    const float hb[3] = {B.half.x, B.half.y, B.half.z};
    Vec3 centerA = A.center;
    Vec3 centerB = B.center;
    for (int k = 0; k < 3; ++k) {
        if (k != ai) {
            centerA = PAdd(centerA, PMul(a[k], PDot(a[k], n) >= 0.0f ? ha[k] : -ha[k]));
        }
        if (k != bj) {
            centerB = PAdd(centerB, PMul(b[k], PDot(b[k], n) <= 0.0f ? hb[k] : -hb[k]));
        }
    }
    const Vec3 pA0 = PSub(centerA, PMul(a[ai], ha[ai]));
    const Vec3 pA1 = PAdd(centerA, PMul(a[ai], ha[ai]));
    const Vec3 pB0 = PSub(centerB, PMul(b[bj], hb[bj]));
    const Vec3 pB1 = PAdd(centerB, PMul(b[bj], hb[bj]));
    Vec3 cA, cB;
    ClosestSegmentSegment(pA0, pA1, pB0, pB1, cA, cB);
    out[0] = {PMul(PAdd(cA, cB), 0.5f), n, std::max(0.0f, penetration)};
    return 1;
}

inline int CollideBoxBox(const Shape& A, const Shape& B, ContactPoint* out, int maxOut) {
    const Vec3 a[3] = {M3Column(A.axes, 0), M3Column(A.axes, 1), M3Column(A.axes, 2)};
    const Vec3 b[3] = {M3Column(B.axes, 0), M3Column(B.axes, 1), M3Column(B.axes, 2)};
    const float ha[3] = {A.half.x, A.half.y, A.half.z};
    const float hb[3] = {B.half.x, B.half.y, B.half.z};
    const Vec3 t = PSub(B.center, A.center);
    float R[3][3];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) R[i][j] = PDot(a[i], b[j]);
    }
    const float tA[3] = {PDot(t, a[0]), PDot(t, a[1]), PDot(t, a[2])};

    // Separations are positive outside the other box; the largest separation
    // is the best axis. Face axes are considered separately from edge axes so
    // a nearly-flat face contact is not replaced by an arbitrary edge axis.
    float bestFaceSeparation = -std::numeric_limits<float>::max();
    int bestFaceOwner = -1; // 0 = A, 1 = B
    int bestFaceAxis = -1;
    for (int i = 0; i < 3; ++i) {
        float rb = 0.0f;
        for (int j = 0; j < 3; ++j) rb += hb[j] * std::fabs(R[i][j]);
        const float separation = std::fabs(tA[i]) - ha[i] - rb;
        if (separation > 0.0f) return 0;
        if (separation > bestFaceSeparation) {
            bestFaceSeparation = separation;
            bestFaceOwner = 0;
            bestFaceAxis = i;
        }
    }
    for (int j = 0; j < 3; ++j) {
        float ra = 0.0f;
        for (int i = 0; i < 3; ++i) ra += ha[i] * std::fabs(R[i][j]);
        const float proj = PDot(t, b[j]);
        const float separation = std::fabs(proj) - ra - hb[j];
        if (separation > 0.0f) return 0;
        if (separation > bestFaceSeparation) {
            bestFaceSeparation = separation;
            bestFaceOwner = 1;
            bestFaceAxis = j;
        }
    }
    float bestEdgeSeparation = -std::numeric_limits<float>::max();
    int bestEdgeA = -1;
    int bestEdgeB = -1;
    Vec3 bestEdgeAxis{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            Vec3 axis = PCross(a[i], b[j]);
            const float length = PLength(axis);
            if (length < 1.0e-4f) continue;
            axis = PMul(axis, 1.0f / length);
            float ra = 0.0f, rb = 0.0f;
            for (int k = 0; k < 3; ++k) {
                ra += ha[k] * std::fabs(PDot(a[k], axis));
                rb += hb[k] * std::fabs(PDot(b[k], axis));
            }
            const float proj = PDot(t, axis);
            const float separation = std::fabs(proj) - ra - rb;
            if (separation > 0.0f) return 0;
            if (separation > bestEdgeSeparation) {
                bestEdgeSeparation = separation;
                bestEdgeA = i;
                bestEdgeB = j;
                bestEdgeAxis = proj >= 0.0f ? axis : PMul(axis, -1.0f);
            }
        }
    }

    // Prefer a face manifold; use an edge axis only when it gives a
    // meaningfully better (less negative) separation.
    const bool useEdge = bestEdgeA >= 0 &&
                         bestEdgeSeparation > 0.95f * bestFaceSeparation + 0.004f;
    if (useEdge) {
        return CollideBoxEdge(A, B, bestEdgeA, bestEdgeB, bestEdgeAxis,
                              -bestEdgeSeparation, out);
    }

    Vec3 n;
    if (bestFaceOwner == 0) {
        n = PMul(a[bestFaceAxis], tA[bestFaceAxis] >= 0.0f ? 1.0f : -1.0f);
    } else if (bestFaceOwner == 1) {
        const float proj = PDot(t, b[bestFaceAxis]);
        n = PMul(b[bestFaceAxis], proj >= 0.0f ? 1.0f : -1.0f);
    } else {
        return 0;
    }
    int count = 0;
    if (bestFaceOwner == 0) {
        count = CollideBoxFaceManifold(A, bestFaceAxis, B, n, out, maxOut);
    } else {
        // When B owns the reference face, the manifold builder needs B's
        // outward face normal (pointing from B towards A), which is -n. The
        // returned contact normals are B->A, so flip them back to A->B.
        count = CollideBoxFaceManifold(B, bestFaceAxis, A, PMul(n, -1.0f), out, maxOut);
        for (int i = 0; i < count; ++i) {
            out[i].normal = PMul(out[i].normal, -1.0f);
        }
    }
    if (count > 0) return count;

    // Robust fallback for a degenerate clipped polygon: use the centre of the
    // overlap region rather than far-away support vertices (which would apply
    // a large spurious torque).
    const float centreDepth = std::max(0.0f, -bestFaceSeparation);
    out[0] = {PAdd(A.center, PMul(n, 0.5f * PDot(t, n))), n, centreDepth};
    return 1;
}

// ------------------------------------------------------------ Capsule / *

inline int CollideCapsuleCapsule(const Shape& A, const Shape& B, ContactPoint* out,
                                 int maxOut) {
    (void)maxOut;
    Vec3 c1, c2;
    ClosestSegmentSegment(PAdd(A.center, PMul(A.axis, -A.halfSegment)),
                          PAdd(A.center, PMul(A.axis, A.halfSegment)),
                          PAdd(B.center, PMul(B.axis, -B.halfSegment)),
                          PAdd(B.center, PMul(B.axis, B.halfSegment)), c1, c2);
    const Vec3 d = PSub(c2, c1);
    const float dist = PLength(d);
    const float radius = A.radius + B.radius;
    if (dist > radius) return 0;
    Vec3 n;
    const float penetration = radius - dist;
    if (dist > 1.0e-6f) {
        n = PMul(d, 1.0f / dist);
    } else {
        n = PSub(B.center, A.center);
        n = PLength(n) > 1.0e-6f ? PNormalize(n) : Vec3{0.0f, 0.0f, 1.0f};
    }
    out[0] = {PAdd(c1, PMul(n, A.radius - penetration * 0.5f)), n, penetration};
    return 1;
}

// Box is the second shape; normals are returned from the capsule to the box.
inline int CollideCapsuleBox(const Shape& cap, const Shape& box, ContactPoint* out,
                             int maxOut) {
    const Vec3 axes[3] = {M3Column(box.axes, 0), M3Column(box.axes, 1), M3Column(box.axes, 2)};
    const float half[3] = {box.half.x, box.half.y, box.half.z};
    const float segment = 2.0f * cap.halfSegment;
    const int sampleCount =
        cap.halfSegment > 1.0e-4f
            ? std::clamp(static_cast<int>(
                             std::ceil(segment / std::max(cap.radius * 0.8f, 0.02f))) + 1,
                         2, 12)
            : 1;
    ContactPoint candidates[12];
    int candidateCount = 0;
    for (int s = 0; s < sampleCount; ++s) {
        const float t = sampleCount == 1
                            ? 0.0f
                            : -1.0f + 2.0f * static_cast<float>(s) /
                                           static_cast<float>(sampleCount - 1);
        const Vec3 c = PAdd(cap.center, PMul(cap.axis, t * cap.halfSegment));
        const Vec3 rel = PSub(c, box.center);
        float local[3];
        for (int k = 0; k < 3; ++k) local[k] = std::clamp(PDot(rel, axes[k]), -half[k], half[k]);
        Vec3 q = box.center;
        for (int k = 0; k < 3; ++k) q = PAdd(q, PMul(axes[k], local[k]));
        const Vec3 d = PSub(c, q);
        const float dist = PLength(d);
        if (dist > cap.radius) continue;
        Vec3 pushOut; // from the box towards the capsule
        float penetration = 0.0f;
        if (dist > 1.0e-6f) {
            pushOut = PMul(d, 1.0f / dist);
            penetration = cap.radius - dist;
        } else {
            int axis = 0;
            float bestDepth = half[0] - std::fabs(PDot(rel, axes[0]));
            for (int k = 1; k < 3; ++k) {
                const float depth = half[k] - std::fabs(PDot(rel, axes[k]));
                if (depth < bestDepth) {
                    bestDepth = depth;
                    axis = k;
                }
            }
            pushOut = PMul(axes[axis], PDot(rel, axes[axis]) >= 0.0f ? 1.0f : -1.0f);
            penetration = bestDepth + cap.radius;
        }
        if (penetration > 0.0f && candidateCount < 12) {
            candidates[candidateCount++] = {q, PMul(pushOut, -1.0f), penetration};
        }
    }
    if (candidateCount == 0) return 0;
    std::sort(candidates, candidates + candidateCount,
              [](const ContactPoint& x, const ContactPoint& y) {
                  return x.penetration > y.penetration;
              });
    const float cutoff = candidates[0].penetration * 0.75f;
    int count = 0;
    for (int i = 0; i < candidateCount && count < maxOut && count < 4; ++i) {
        if (candidates[i].penetration < cutoff) break;
        out[count++] = candidates[i];
    }
    return count;
}

// Collides shapes A and B; every contact normal points from A to B.
inline int CollideShapes(const Shape& A, const Shape& B, ContactPoint* out, int maxOut) {
    if (!A.valid || !B.valid || maxOut <= 0) return 0;
    if (A.kind == 0 && B.kind == 0) return CollideBoxBox(A, B, out, maxOut);
    if (A.kind == 1 && B.kind == 1) return CollideCapsuleCapsule(A, B, out, maxOut);
    if (A.kind == 1 && B.kind == 0) return CollideCapsuleBox(A, B, out, maxOut);
    ContactPoint flipped[4];
    const int count = CollideCapsuleBox(B, A, flipped, std::min(maxOut, 4));
    for (int i = 0; i < count; ++i) {
        out[i] = flipped[i];
        out[i].normal = PMul(flipped[i].normal, -1.0f);
    }
    return count;
}

// Builds the world-space collision shape of one collider. `world` is the
// owner's world matrix (already including the owner's own transform).
inline Shape BuildShape(const SceneObject& owner, const SceneCollider& collider,
                        const Mat4& world) {
    Shape shape;
    Vec3 cols[3];
    for (int i = 0; i < 3; ++i) {
        cols[i] = {world.m[0][i], world.m[1][i], world.m[2][i]};
    }
    float scale[3] = {PLength(cols[0]), PLength(cols[1]), PLength(cols[2])};
    const float determinant = PDot(cols[0], PCross(cols[1], cols[2]));
    if (determinant < 0.0f) scale[0] = -scale[0];
    Vec3 u[3];
    for (int i = 0; i < 3; ++i) {
        u[i] = PLength(cols[i]) > 1.0e-9f ? PMul(cols[i], 1.0f / PLength(cols[i])) : Vec3{};
    }
    if (determinant < 0.0f) u[0] = PMul(u[0], -1.0f);
    if (PLength(u[0]) < 0.5f) u[0] = Vec3{1.0f, 0.0f, 0.0f};
    if (PLength(u[1]) < 0.5f) {
        u[1] = PCross(u[2], u[0]);
        if (PLength(u[1]) < 0.5f) u[1] = Vec3{0.0f, 1.0f, 0.0f};
    }
    if (PLength(u[2]) < 0.5f) u[2] = PNormalize(PCross(u[0], u[1]));
    const M3 objRotation = M3FromColumns(u[0], u[1], u[2]);

    if (collider.shape == SceneColliderShape::Capsule) {
        shape.kind = 1;
        shape.center = Mat4Point(world, collider.capsulePosition);
        const int dir = std::clamp(static_cast<int>(collider.capsuleDirection), 0, 2);
        const Vec3 localAxis{dir == 0 ? 1.0f : 0.0f, dir == 1 ? 1.0f : 0.0f,
                             dir == 2 ? 1.0f : 0.0f};
        shape.axis = PNormalize(M3MulVec(objRotation, localAxis));
        if (PLength(shape.axis) < 0.5f) shape.axis = Vec3{0.0f, 0.0f, 1.0f};
        const float alongScale = std::fabs(scale[dir]);
        float acrossScale = 0.0f;
        for (int k = 0; k < 3; ++k) {
            if (k != dir) acrossScale = std::max(acrossScale, std::fabs(scale[k]));
        }
        shape.radius = std::max(0.0005f, collider.capsuleRadius * std::max(acrossScale, 0.0005f));
        const float height = std::max(0.0f, collider.capsuleHeight * alongScale);
        shape.halfSegment = std::max(0.0f, height * 0.5f - shape.radius);
        shape.valid = true;
        return shape;
    }

    shape.kind = 0;
    const bool autoShape = collider.shape == SceneColliderShape::Auto;
    Vec3 bboxMin{-0.5f, -0.5f, -0.5f};
    Vec3 bboxMax{0.5f, 0.5f, 0.5f};
    if (collider.shape == SceneColliderShape::Auto && owner.mesh.has_value()) {
        Vec3 min, max;
        if (SceneMeshLocalBounds(*owner.mesh, min, max)) {
            bboxMin = min;
            bboxMax = max;
        }
    }
    // Auto shapes follow the mesh bounds exactly: their relative position,
    // rotation and scale are never user-editable and any stale serialized
    // values are ignored.
    const M3 boxRotation =
        autoShape ? M3FromEuler(Vec3{}) : M3FromEuler(collider.boxRotation);
    const M3 worldRotation = M3Mul(objRotation, boxRotation);
    const Vec3 bboxSize = PSub(bboxMax, bboxMin);
    const Vec3 bboxCenter = PMul(PAdd(bboxMin, bboxMax), 0.5f);
    const float boxScale[3] = {autoShape ? 1.0f : collider.boxScale.x,
                               autoShape ? 1.0f : collider.boxScale.y,
                               autoShape ? 1.0f : collider.boxScale.z};
    Vec3 axis[3];
    float extent[3];
    Vec3 scaledCenter{};
    for (int i = 0; i < 3; ++i) {
        const Vec3 localColumn = M3Column(boxRotation, i);
        const Vec3 scaledLocal{scale[0] * localColumn.x, scale[1] * localColumn.y,
                               scale[2] * localColumn.z};
        axis[i] = PNormalize(M3Column(worldRotation, i));
        if (PLength(axis[i]) < 0.5f) axis[i] = u[i];
        const float localSize = autoShape ? bboxSize.x * (i == 0 ? 1.0f : 0.0f) +
                                                bboxSize.y * (i == 1 ? 1.0f : 0.0f) +
                                                bboxSize.z * (i == 2 ? 1.0f : 0.0f)
                                          : 1.0f;
        extent[i] = 0.5f * localSize * std::fabs(boxScale[i] * 1.0f) * PLength(scaledLocal);
        if (autoShape) {
            const float centerComponent = i == 0 ? bboxCenter.x : (i == 1 ? bboxCenter.y : bboxCenter.z);
            scaledCenter = PAdd(scaledCenter, PMul(localColumn, boxScale[i] * centerComponent));
        }
        extent[i] = std::max(extent[i], 0.0005f);
    }
    shape.axes = M3FromColumns(axis[0], axis[1], axis[2]);
    shape.half = {extent[0], extent[1], extent[2]};
    shape.center = Mat4Point(world, autoShape ? scaledCenter
                                              : PAdd(collider.boxPosition, scaledCenter));
    shape.valid = true;
    return shape;
}

} // namespace detail

class PhysicsWorld {
public:
    enum EventType {
        CollisionEnter = 0,
        CollisionStay = 1,
        CollisionExit = 2,
        TriggerEnter = 3,
        TriggerStay = 4,
        TriggerExit = 5,
    };

    struct Event {
        int type = CollisionEnter;
        int colliderA = -1; // owner object of the first collider
        int colliderB = -1;
        Vec3 point{};
        Vec3 normal{};
    };

    void Clear() {
        bodies_.clear();
        instances_.clear();
        contacts_.clear();
        collisionPrev_.clear();
        triggerPrev_.clear();
        collisionPrevPairs_.clear();
        triggerPrevPairs_.clear();
        events_.clear();
    }

    void Initialize(SceneDocument& doc) {
        EnsureBodies(doc);
        SyncToDocument(doc);
    }

    bool HasBody(int objectId) const {
        auto it = bodies_.find(objectId);
        return it != bodies_.end() && it->second.dynamic;
    }

    void SetPosition(SceneDocument& doc, int objectId, const Vec3& position) {
        Body* body = Find(objectId);
        if (!body) return;
        body->position = position;
        // A teleport must show up immediately: never blend from the old pose.
        body->prevValid = false;
        SyncToDocument(doc);
    }

    void SetRotation(SceneDocument& doc, int objectId, const Vec3& eulerDegrees) {
        Body* body = Find(objectId);
        if (!body) return;
        body->orientation = detail::M3FromEuler(eulerDegrees);
        body->prevValid = false;
        SyncToDocument(doc);
    }

    void SetVelocity(int objectId, const Vec3& velocity) {
        if (Body* body = Find(objectId)) body->velocity = velocity;
    }

    void SetAngularVelocity(int objectId, const Vec3& velocity) {
        if (Body* body = Find(objectId)) body->angularVelocity = velocity;
    }

    Vec3 GetVelocity(int objectId) const {
        const Body* body = ConstFind(objectId);
        return body ? body->velocity : Vec3{};
    }

    Vec3 GetAngularVelocity(int objectId) const {
        const Body* body = ConstFind(objectId);
        return body ? body->angularVelocity : Vec3{};
    }

    // kind: 0 world force, 1 relative force, 2 world torque, 3 relative torque,
    //       4 force at world position, 5 explosion.
    // mode: 0 Force, 1 Impulse, 2 Acceleration, 3 VelocityChange.
    // Explosion uses `value` as (explosionForce, 0, 0), `position` as the
    // explosion centre, `radius` and `upwardModifier`.
    bool Apply(int objectId, int kind, const Vec3& value, const Vec3& position, float radius,
               float upward, int mode) {
        Body* body = Find(objectId);
        if (!body) return false;
        mode = std::clamp(mode, 0, 3);
        switch (kind) {
        case 0:
            ApplyLinearForce(*body, value, mode);
            return true;
        case 1:
            ApplyLinearForce(*body, detail::M3MulVec(body->orientation, value), mode);
            return true;
        case 2:
            ApplyTorque(*body, value, mode);
            return true;
        case 3:
            ApplyTorque(*body, detail::M3MulVec(body->orientation, value), mode);
            return true;
        case 4: {
            const Vec3 lever = detail::PSub(position, body->position);
            const Vec3 torque = detail::PCross(lever, value);
            if (mode == 0) {
                body->force = detail::PAdd(body->force, value);
                body->torque = detail::PAdd(body->torque, torque);
            } else if (mode == 2) {
                body->force = detail::PAdd(body->force, detail::PMul(value, 1.0f / body->invMass));
                body->torque = detail::PAdd(body->torque, torque);
            } else {
                body->velocity = detail::PAdd(body->velocity, detail::PMul(value, body->invMass));
                body->angularVelocity =
                    detail::PAdd(body->angularVelocity, InvInertiaWorld(*body, torque));
            }
            return true;
        }
        case 5: {
            for (auto& kv : bodies_) {
                Body& target = kv.second;
                if (!target.dynamic) continue;
                const Vec3 delta = detail::PSub(target.position, position);
                const float distance = detail::PLength(delta);
                if (distance >= radius) continue;
                const float falloff = 1.0f - distance / std::max(radius, 1.0e-5f);
                const Vec3 direction = distance > 1.0e-5f ? detail::PMul(delta, 1.0f / distance)
                                                         : Vec3{0.0f, 0.0f, 1.0f};
                const Vec3 force = detail::PAdd(detail::PMul(direction, value.x * falloff),
                                                Vec3{0.0f, 0.0f, upward * falloff});
                const Vec3 torque = detail::PCross(delta, force);
                if (mode == 0) {
                    target.force = detail::PAdd(target.force, force);
                    target.torque = detail::PAdd(target.torque, torque);
                } else if (mode == 2) {
                    target.force = detail::PAdd(target.force, detail::PMul(force, 1.0f / target.invMass));
                    target.torque = detail::PAdd(target.torque, torque);
                } else {
                    target.velocity = detail::PAdd(target.velocity, detail::PMul(force, target.invMass));
                    target.angularVelocity =
                        detail::PAdd(target.angularVelocity, InvInertiaWorld(target, torque));
                }
            }
            return true;
        }
        default:
            return false;
        }
    }

    void Step(SceneDocument& doc, float dt) {
        if (!(dt > 0.0f)) return;
        dt = std::min(dt, 0.5f);
        EnsureBodies(doc);
        SyncToDocument(doc);
        RememberPreviousPoses();
        const int substeps = std::clamp(static_cast<int>(std::ceil(dt / 0.0125f)), 1, 8);
        const float h = dt / static_cast<float>(substeps);
        for (int sub = 0; sub < substeps; ++sub) {
            EnsureBodies(doc);
            Integrate(h);
            SyncToDocument(doc);
            BuildInstances(doc);
            Detect(h);
            Solve(h);
        }
        SyncToDocument(doc);
        EmitEvents();
    }

    void SyncToDocument(SceneDocument& doc) {
        for (auto& kv : bodies_) {
            Body& body = kv.second;
            if (!body.dynamic) continue;
            SceneObject* object = doc.FindObject(body.objectId);
            if (!object) continue;
            object->transform.position = body.position;
            object->transform.rotation = detail::M3ToEuler(body.orientation);
        }
    }

    std::vector<Event> TakeEvents() {
        std::vector<Event> result = std::move(events_);
        events_.clear();
        return result;
    }

    // ---- Automatic interpolation (Rigidbody 自动补帧) ----------------------
    // Step() remembers each interpolating body's pose before the step. A
    // renderer can then sample between the previous and the current fixed-step
    // pose with `alpha` in [0, 1) (elapsed / fixed interval) while the physics
    // and script-visible transform stay at the current simulation pose.

    // Interpolated local pose of one body. Returns false when the object has
    // no dynamic Rigidbody. A body whose 自动补帧 is off (or that was just
    // teleported) reports its current pose instead.
    bool GetInterpolatedPose(int objectId, float alpha, Vec3& position,
                             Vec3& rotationEuler) const {
        const Body* body = ConstFind(objectId);
        if (body == nullptr) return false;
        if (!body->prevValid) {
            position = body->position;
            rotationEuler = detail::M3ToEuler(body->orientation);
            return true;
        }
        const float t = std::clamp(alpha, 0.0f, 1.0f);
        position = detail::PAdd(
            body->prevPosition,
            detail::PMul(detail::PSub(body->position, body->prevPosition), t));
        rotationEuler = detail::M3ToEuler(
            detail::M3Interpolate(body->prevOrientation, body->orientation, t));
        return true;
    }

    // Writes one presentation-only local pose override per Rigidbody whose
    // 自动补帧 is enabled into `doc`. The overrides feed rendering only:
    // WorldMatrix() honours them (so children, including a child Camera, follow
    // the smooth parent), while scripts and physics keep the real transforms.
    // The caller must clear the overrides before the next physics / script
    // evaluation and after rendering.
    void ApplyPresentationOverrides(SceneDocument& doc, float alpha) const {
        for (const auto& entry : bodies_) {
            const Body& body = entry.second;
            if (!body.dynamic || !body.interpolate) continue;
            const SceneObject* object = doc.FindObject(body.objectId);
            if (object == nullptr || !object->rigidbody.has_value() ||
                !object->rigidbody->interpolate) {
                continue;
            }
            SceneTransform pose = object->transform;
            GetInterpolatedPose(body.objectId, alpha, pose.position, pose.rotation);
            doc.SetPresentationOverride(body.objectId, pose);
        }
    }

private:
    struct Body {
        int objectId = -1;
        bool dynamic = false;
        Vec3 position{};
        detail::M3 orientation = detail::M3Identity();
        Vec3 velocity{};
        Vec3 angularVelocity{};
        Vec3 force{};
        Vec3 torque{};
        float invMass = 0.0f;
        Vec3 invInertia{0.0f, 0.0f, 0.0f}; // local-space diagonal, 0 = locked axis
        float drag = 0.0f;
        float angularDrag = 0.0f;
        bool useGravity = true;
        bool interpolate = false;
        // Pose before the most recent Step(), used only for rendering with
        // 自动补帧. prevValid is false when interpolation is off / teleported.
        bool prevValid = false;
        Vec3 prevPosition{};
        detail::M3 prevOrientation = detail::M3Identity();
    };

    struct Instance {
        int ownerId = -1;
        int bodyRoot = -1; // rigid body object id, or -1 for static
        detail::Shape shape;
        bool trigger = false;
        float friction = 0.5f;
        float restitution = 0.0f;
    };

    struct Contact {
        int bodyA = -1;
        int bodyB = -1;
        Vec3 normal{};
        Vec3 rA{};
        Vec3 rB{};
        Vec3 tangentImpulse{};
        float penetration = 0.0f;
        float friction = 0.5f;
        float normalImpulse = 0.0f;
        float target = 0.0f;
    };

    static constexpr float kGravity = 9.81f;

    Body* Find(int objectId) {
        auto it = bodies_.find(objectId);
        return it != bodies_.end() && it->second.dynamic ? &it->second : nullptr;
    }
    const Body* ConstFind(int objectId) const {
        auto it = bodies_.find(objectId);
        return it != bodies_.end() && it->second.dynamic ? &it->second : nullptr;
    }

    detail::Vec3 InvInertiaWorld(const Body& body, const detail::Vec3& v) const {
        const detail::Vec3 local = detail::M3MulVec(detail::M3Transpose(body.orientation), v);
        const detail::Vec3 scaled{local.x * body.invInertia.x, local.y * body.invInertia.y,
                                  local.z * body.invInertia.z};
        return detail::M3MulVec(body.orientation, scaled);
    }

    void ApplyLinearForce(Body& body, const detail::Vec3& force, int mode) {
        if (mode == 0) {
            body.force = detail::PAdd(body.force, force);
        } else if (mode == 2) {
            body.force = detail::PAdd(body.force, detail::PMul(force, 1.0f / body.invMass));
        } else {
            body.velocity = detail::PAdd(body.velocity, detail::PMul(force, body.invMass));
        }
    }

    void ApplyTorque(Body& body, const detail::Vec3& torque, int mode) {
        if (mode == 0 || mode == 2) {
            body.torque = detail::PAdd(body.torque, torque);
        } else {
            body.angularVelocity =
                detail::PAdd(body.angularVelocity, InvInertiaWorld(body, torque));
        }
    }

    int NearestBodyRoot(const SceneDocument& doc, int objectId) const {
        const SceneObject* object = doc.FindObject(objectId);
        size_t guard = 0;
        while (object != nullptr && guard++ < 4096) {
            if (object->rigidbody.has_value()) return object->id;
            if (object->parentObjectId < 0) break;
            object = doc.FindObject(object->parentObjectId);
        }
        return -1;
    }

    // Called once at the beginning of a fixed step: the body state before the
    // step becomes the interpolation source while the integrator advances the
    // current state.
    void RememberPreviousPoses() {
        for (auto& entry : bodies_) {
            Body& body = entry.second;
            if (!body.dynamic || !body.interpolate) {
                body.prevValid = false;
                continue;
            }
            body.prevPosition = body.position;
            body.prevOrientation = body.orientation;
            body.prevValid = true;
        }
    }

    void EnsureBodies(SceneDocument& doc) {
        std::set<int> live;
        for (const SceneObject& object : doc.Objects()) {
            if (object.rigidbody.has_value()) live.insert(object.id);
        }
        for (auto it = bodies_.begin(); it != bodies_.end();) {
            if (live.count(it->first) == 0) it = bodies_.erase(it);
            else ++it;
        }
        for (int id : live) {
            if (bodies_.find(id) != bodies_.end()) continue;
            const SceneObject* object = doc.FindObject(id);
            if (!object) continue;
            Body body;
            body.objectId = id;
            body.position = object->transform.position;
            body.orientation = detail::M3FromEuler(object->transform.rotation);
            bodies_[id] = body;
        }
        for (auto& kv : bodies_) {
            Body& body = kv.second;
            const SceneObject* object = doc.FindObject(body.objectId);
            if (!object || !object->rigidbody.has_value()) {
                body.dynamic = false;
                continue;
            }
            const SceneRigidbody& rb = *object->rigidbody;
            body.dynamic = true;
            const float mass = std::max(0.001f, std::isfinite(rb.mass) ? rb.mass : 1.0f);
            body.invMass = 1.0f / mass;
            body.drag = std::max(0.0f, rb.drag);
            body.angularDrag = std::max(0.0f, rb.angularDrag);
            body.useGravity = rb.useGravity;
            body.interpolate = rb.interpolate;
            if (!body.interpolate) {
                body.prevValid = false;
            } else if (!body.prevValid) {
                // Newly enabled (or freshly created): start with a still
                // history so the first rendered frame never blends from a
                // stale pose.
                body.prevPosition = body.position;
                body.prevOrientation = body.orientation;
                body.prevValid = true;
            }

            // Inertia: sum of the shapes owned by this body, mass split evenly.
            float inertia[3] = {0.0f, 0.0f, 0.0f};
            int shapeCount = 0;
            for (int id : doc.ObjectSubtreeIds(body.objectId)) {
                const SceneObject* part = doc.FindObject(id);
                if (!part || part->ColliderCount() == 0) continue;
                if (id != body.objectId && NearestBodyRoot(doc, id) != body.objectId) continue;
                for (int colliderIndex = 0; colliderIndex < part->ColliderCount();
                     ++colliderIndex) {
                const SceneCollider& collider = *part->ColliderAt(colliderIndex);
                if (collider.shape == SceneColliderShape::Capsule) {
                    const float r = std::max(0.001f, collider.capsuleRadius);
                    const float h = std::max(0.002f, collider.capsuleHeight);
                    const int dir = std::clamp(static_cast<int>(collider.capsuleDirection), 0, 2);
                    Vec3 capsuleInertia{(3.0f * r * r + h * h) / 12.0f,
                                        (3.0f * r * r + h * h) / 12.0f,
                                        (3.0f * r * r + h * h) / 12.0f};
                    if (dir == 0) capsuleInertia.x = 0.5f * r * r;
                    else if (dir == 1) capsuleInertia.y = 0.5f * r * r;
                    else capsuleInertia.z = 0.5f * r * r;
                    inertia[0] += capsuleInertia.x;
                    inertia[1] += capsuleInertia.y;
                    inertia[2] += capsuleInertia.z;
                } else {
                    Vec3 dims{std::fabs(collider.boxScale.x), std::fabs(collider.boxScale.y),
                              std::fabs(collider.boxScale.z)};
                    if (collider.shape == SceneColliderShape::Auto) {
                        // Auto ignores the stale relative scale, exactly like
                        // BuildShape does for the actual collision geometry.
                        dims = {1.0f, 1.0f, 1.0f};
                        if (part->mesh.has_value()) {
                            Vec3 min, max;
                            if (SceneMeshLocalBounds(*part->mesh, min, max)) {
                                dims = {std::fabs(max.x - min.x), std::fabs(max.y - min.y),
                                        std::fabs(max.z - min.z)};
                            }
                        }
                    }
                    inertia[0] += (dims.y * dims.y + dims.z * dims.z) / 12.0f;
                    inertia[1] += (dims.x * dims.x + dims.z * dims.z) / 12.0f;
                    inertia[2] += (dims.x * dims.x + dims.y * dims.y) / 12.0f;
                }
                ++shapeCount;
                }
            }
            if (shapeCount == 0) {
                body.invInertia = {0.0f, 0.0f, 0.0f};
            } else {
                body.invInertia = {0.0f, 0.0f, 0.0f};
                for (int k = 0; k < 3; ++k) {
                    const float value = mass * inertia[k] / static_cast<float>(shapeCount);
                    const float inv = value > 1.0e-7f ? 1.0f / value : 0.0f;
                    if (k == 0) body.invInertia.x = inv;
                    if (k == 1) body.invInertia.y = inv;
                    if (k == 2) body.invInertia.z = inv;
                }
            }
        }
    }

    void BuildInstances(SceneDocument& doc) {
        instances_.clear();
        for (const SceneObject& object : doc.Objects()) {
            for (int colliderIndex = 0; colliderIndex < object.ColliderCount();
                 ++colliderIndex) {
                const SceneCollider& collider = *object.ColliderAt(colliderIndex);
                Instance instance;
                instance.ownerId = object.id;
                instance.bodyRoot = NearestBodyRoot(doc, object.id);
                instance.trigger = collider.isTrigger;
                instance.friction = std::clamp(collider.friction, 0.0f, 10.0f);
                instance.restitution = std::clamp(collider.bounciness, 0.0f, 1.0f);
                instance.shape =
                    detail::BuildShape(object, collider, doc.WorldMatrix(object.id));
                if (!instance.shape.valid) continue;
                instances_.push_back(instance);
            }
        }
    }

    void Integrate(float h) {
        for (auto& kv : bodies_) {
            Body& b = kv.second;
            if (!b.dynamic) continue;
            detail::Vec3 acceleration = detail::PMul(b.force, b.invMass);
            if (b.useGravity) acceleration.z -= kGravity;
            b.velocity = detail::PAdd(b.velocity, detail::PMul(acceleration, h));
            b.velocity = detail::PMul(b.velocity, 1.0f / (1.0f + b.drag * h));
            b.angularVelocity =
                detail::PAdd(b.angularVelocity, detail::PMul(InvInertiaWorld(b, b.torque), h));
            b.angularVelocity = detail::PMul(b.angularVelocity, 1.0f / (1.0f + b.angularDrag * h));
            b.position = detail::PAdd(b.position, detail::PMul(b.velocity, h));
            const float wLength = detail::PLength(b.angularVelocity);
            if (wLength > 1.0e-7f) {
                b.orientation = detail::M3Mul(
                    detail::M3FromAxisAngle(b.angularVelocity, wLength * h), b.orientation);
                b.orientation = detail::M3Orthonormalize(b.orientation);
            }
            b.force = {};
            b.torque = {};
        }
    }

    static std::uint64_t PairKey(int a, int b) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(a)) << 32) |
               static_cast<std::uint32_t>(b);
    }

    void Detect(float h) {
        (void)h;
        contacts_.clear();
        currentCollisions_.clear();
        currentCollisionIds_.clear();
        currentTriggers_.clear();
        currentTriggerIds_.clear();
        const int count = static_cast<int>(instances_.size());
        for (int i = 0; i < count; ++i) {
            const Instance& a = instances_[i];
            for (int j = i + 1; j < count; ++j) {
                const Instance& b = instances_[j];
                if (a.bodyRoot >= 0 && a.bodyRoot == b.bodyRoot) continue;
                const bool dynamicA = a.bodyRoot >= 0;
                const bool dynamicB = b.bodyRoot >= 0;
                if (!dynamicA && !dynamicB) continue;
                const std::uint64_t key = PairKey(i, j);
                if (a.trigger || b.trigger) {
                    detail::ContactPoint probe[4];
                    if (detail::CollideShapes(a.shape, b.shape, probe, 1) > 0) {
                        currentTriggers_.insert(key);
                        currentTriggerIds_[key] = std::make_pair(a.ownerId, b.ownerId);
                    }
                    continue;
                }
                detail::ContactPoint points[4];
                const int pointCount = detail::CollideShapes(a.shape, b.shape, points, 4);
                if (pointCount <= 0) continue;
                currentCollisions_.insert(key);
                currentCollisionIds_[key] = std::make_pair(a.ownerId, b.ownerId);
                const Body* pa = a.bodyRoot >= 0 ? Find(a.bodyRoot) : nullptr;
                const Body* pb = b.bodyRoot >= 0 ? Find(b.bodyRoot) : nullptr;
                const float friction = std::sqrt(std::max(0.0f, a.friction * b.friction));
                const float restitution = std::max(a.restitution, b.restitution);
                for (int k = 0; k < pointCount; ++k) {
                    Contact contact;
                    contact.bodyA = a.bodyRoot;
                    contact.bodyB = b.bodyRoot;
                    contact.normal = points[k].normal;
                    contact.penetration = points[k].penetration;
                    contact.friction = friction;
                    contact.rA = pa ? detail::PSub(points[k].point, pa->position) : Vec3{};
                    contact.rB = pb ? detail::PSub(points[k].point, pb->position) : Vec3{};
                    const Vec3 vA =
                        pa ? detail::PAdd(pa->velocity, detail::PCross(pa->angularVelocity, contact.rA))
                           : Vec3{};
                    const Vec3 vB =
                        pb ? detail::PAdd(pb->velocity, detail::PCross(pb->angularVelocity, contact.rB))
                           : Vec3{};
                    const float vn = detail::PDot(detail::PSub(vB, vA), contact.normal);
                    contact.target = vn < -1.0f ? -restitution * vn : 0.0f;
                    contacts_.push_back(contact);
                }
            }
        }
    }

    void Solve(float h) {
        (void)h;
        // Velocity constraints: non-penetration plus optional restitution.
        // Penetration is resolved separately by the position correction pass
        // below (split impulse style), so a resting or inelastic collider does
        // not gain kinetic energy just because it overlaps.
        for (int it = 0; it < 32; ++it) {
            for (Contact& c : contacts_) {
                Body* A = c.bodyA >= 0 ? Find(c.bodyA) : nullptr;
                Body* B = c.bodyB >= 0 ? Find(c.bodyB) : nullptr;
                const float invMassA = A ? A->invMass : 0.0f;
                const float invMassB = B ? B->invMass : 0.0f;
                const float invMassSum = invMassA + invMassB;
                if (invMassSum <= 0.0f) continue;
                const Vec3 rv = RelativeVelocity(A, B, c.rA, c.rB);
                const float vn = detail::PDot(rv, c.normal);
                const float k = invMassSum + AngularTerm(A, c.rA, c.normal) +
                                AngularTerm(B, c.rB, c.normal);
                if (k <= 1.0e-9f) continue;
                const float lambda = (c.target - vn) / k;
                const float oldImpulse = c.normalImpulse;
                c.normalImpulse = std::max(0.0f, oldImpulse + lambda);
                const Vec3 impulse = detail::PMul(c.normal, c.normalImpulse - oldImpulse);
                ApplyImpulse(A, detail::PMul(impulse, -1.0f), c.rA);
                ApplyImpulse(B, impulse, c.rB);

                // Coulomb friction.
                const Vec3 rv2 = RelativeVelocity(A, B, c.rA, c.rB);
                Vec3 tangent = detail::PSub(rv2, detail::PMul(c.normal, detail::PDot(rv2, c.normal)));
                const float tangentLength = detail::PLength(tangent);
                if (tangentLength > 1.0e-5f) {
                    tangent = detail::PMul(tangent, 1.0f / tangentLength);
                    const float kt = invMassSum + AngularTerm(A, c.rA, tangent) +
                                     AngularTerm(B, c.rB, tangent);
                    if (kt > 1.0e-9f) {
                        const float jt = -detail::PDot(rv2, tangent) / kt;
                        Vec3 newImpulse = detail::PAdd(c.tangentImpulse, detail::PMul(tangent, jt));
                        const float limit = c.friction * c.normalImpulse;
                        const float newLength = detail::PLength(newImpulse);
                        if (newLength > limit && newLength > 1.0e-9f) {
                            newImpulse = detail::PMul(newImpulse, limit / newLength);
                        }
                        const Vec3 deltaTangent = detail::PSub(newImpulse, c.tangentImpulse);
                        c.tangentImpulse = newImpulse;
                        ApplyImpulse(A, detail::PMul(deltaTangent, -1.0f), c.rA);
                        ApplyImpulse(B, deltaTangent, c.rB);
                    }
                }
            }
        }
        // Direct position correction: removes remaining overlap without adding
        // velocity, which keeps resting stacks calm. A face manifold can hold
        // up to four contacts for the same pair; correcting every one of them
        // would push the box out several times too far, so only the deepest
        // contact of each pair contributes.
        constexpr float kPenetrationSlop = 0.002f;
        for (size_t index = 0; index < contacts_.size(); ++index) {
            const Contact& c = contacts_[index];
            if (c.penetration <= kPenetrationSlop) continue;
            bool deepestForPair = true;
            for (size_t earlier = 0; earlier < index; ++earlier) {
                if (contacts_[earlier].bodyA == c.bodyA &&
                    contacts_[earlier].bodyB == c.bodyB &&
                    contacts_[earlier].penetration >= c.penetration) {
                    deepestForPair = false;
                    break;
                }
            }
            if (!deepestForPair) continue;
            Body* A = c.bodyA >= 0 ? Find(c.bodyA) : nullptr;
            Body* B = c.bodyB >= 0 ? Find(c.bodyB) : nullptr;
            const float invMassA = A ? A->invMass : 0.0f;
            const float invMassB = B ? B->invMass : 0.0f;
            const float sum = invMassA + invMassB;
            if (sum <= 0.0f) continue;
            const float correction = (c.penetration - kPenetrationSlop) * 0.4f / sum;
            if (A) A->position = detail::PSub(A->position, detail::PMul(c.normal, correction * invMassA));
            if (B) B->position = detail::PAdd(B->position, detail::PMul(c.normal, correction * invMassB));
        }
    }

    detail::Vec3 RelativeVelocity(const Body* A, const Body* B, const detail::Vec3& rA,
                                  const detail::Vec3& rB) const {
        const detail::Vec3 vA =
            A ? detail::PAdd(A->velocity, detail::PCross(A->angularVelocity, rA)) : Vec3{};
        const detail::Vec3 vB =
            B ? detail::PAdd(B->velocity, detail::PCross(B->angularVelocity, rB)) : Vec3{};
        return detail::PSub(vB, vA);
    }

    float AngularTerm(const Body* body, const detail::Vec3& r, const detail::Vec3& dir) const {
        if (!body) return 0.0f;
        const detail::Vec3 rn = detail::PCross(r, dir);
        return detail::PDot(rn, InvInertiaWorld(*body, rn));
    }

    void ApplyImpulse(Body* body, const detail::Vec3& impulse, const detail::Vec3& r) const {
        if (!body) return;
        body->velocity = detail::PAdd(body->velocity, detail::PMul(impulse, body->invMass));
        body->angularVelocity = detail::PAdd(
            body->angularVelocity, InvInertiaWorld(*body, detail::PCross(r, impulse)));
    }

    void EmitEvents() {
        // Several Collider components may live on one object. Contacts are
        // still solved per shape, but callbacks are reported once per pair of
        // owner objects (normalized by id), matching Unity's compound-collider
        // message behavior.
        const auto collectPairs = [this](const std::map<std::uint64_t, std::pair<int, int>>& ids) {
            std::map<std::uint64_t, std::pair<int, int>> pairs;
            for (const auto& entry : ids) {
                int a = entry.second.first;
                int b = entry.second.second;
                if (b < a) {
                    std::swap(a, b);
                }
                pairs.emplace(PairKey(a, b), std::make_pair(a, b));
            }
            return pairs;
        };
        const auto currentCollisionPairs = collectPairs(currentCollisionIds_);
        const auto currentTriggerPairs = collectPairs(currentTriggerIds_);
        const auto contactNormal = [&](int ownerA, int ownerB) {
            for (const auto& entry : currentCollisionIds_) {
                const int a = entry.second.first;
                const int b = entry.second.second;
                if ((a == ownerA && b == ownerB) || (a == ownerB && b == ownerA)) {
                    const int instanceA = static_cast<int>(entry.first >> 32);
                    const int instanceB = static_cast<int>(entry.first & 0xffffffffu);
                    if (instanceA >= 0 && instanceA < static_cast<int>(instances_.size()) &&
                        instanceB >= 0 && instanceB < static_cast<int>(instances_.size())) {
                        const Vec3 ca = instances_[instanceA].shape.center;
                        const Vec3 cb = instances_[instanceB].shape.center;
                        return detail::PNormalize(detail::PSub(cb, ca));
                    }
                }
            }
            return Vec3{};
        };
        for (const auto& entry : collisionPrevPairs_) {
            if (currentCollisionPairs.find(entry.first) == currentCollisionPairs.end()) {
                Event event;
                event.type = CollisionExit;
                event.colliderA = entry.second.first;
                event.colliderB = entry.second.second;
                events_.push_back(event);
            }
        }
        for (const auto& entry : currentCollisionPairs) {
            Event event;
            event.type = collisionPrevPairs_.count(entry.first) == 0 ? CollisionEnter
                                                                      : CollisionStay;
            event.colliderA = entry.second.first;
            event.colliderB = entry.second.second;
            event.normal = contactNormal(event.colliderA, event.colliderB);
            events_.push_back(event);
        }
        for (const auto& entry : triggerPrevPairs_) {
            if (currentTriggerPairs.find(entry.first) == currentTriggerPairs.end()) {
                Event event;
                event.type = TriggerExit;
                event.colliderA = entry.second.first;
                event.colliderB = entry.second.second;
                events_.push_back(event);
            }
        }
        for (const auto& entry : currentTriggerPairs) {
            Event event;
            event.type = triggerPrevPairs_.count(entry.first) == 0 ? TriggerEnter
                                                                   : TriggerStay;
            event.colliderA = entry.second.first;
            event.colliderB = entry.second.second;
            events_.push_back(event);
        }
        collisionPrevPairs_ = currentCollisionPairs;
        triggerPrevPairs_ = currentTriggerPairs;
        collisionPrev_ = currentCollisionIds_;
        triggerPrev_ = currentTriggerIds_;
    }

    std::map<int, Body> bodies_;
    std::vector<Instance> instances_;
    std::vector<Contact> contacts_;
    std::set<std::uint64_t> currentCollisions_;
    std::set<std::uint64_t> currentTriggers_;
    std::map<std::uint64_t, std::pair<int, int>> currentCollisionIds_;
    std::map<std::uint64_t, std::pair<int, int>> currentTriggerIds_;
    std::map<std::uint64_t, std::pair<int, int>> collisionPrev_;
    std::map<std::uint64_t, std::pair<int, int>> triggerPrev_;
    std::map<std::uint64_t, std::pair<int, int>> collisionPrevPairs_;
    std::map<std::uint64_t, std::pair<int, int>> triggerPrevPairs_;
    std::vector<Event> events_;
};

} // namespace physics
} // namespace intro
