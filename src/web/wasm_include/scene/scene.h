#pragma once

// Small scene model used by the browser-side native runtime bridge.  The
// desktop player uses the full SceneDocument implementation in scene.cpp; the
// physics and action code only need the data members and the few lookup
// helpers below, so compiling this header keeps the WASM bridge compact and
// free of filesystem / serialization dependencies.

#include "core/common.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace intro {

struct Mat4 {
    float m[4][4]{};
};

inline Mat4 IdentityMat4() {
    Mat4 result;
    for (int i = 0; i < 4; ++i) result.m[i][i] = 1.0f;
    return result;
}

inline Mat4 MultiplyMat4(const Mat4& a, const Mat4& b) {
    Mat4 result;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            result.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] +
                             a.m[r][2] * b.m[2][c] + a.m[r][3] * b.m[3][c];
        }
    }
    return result;
}

struct SceneTransform {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 rotation{0.0f, 0.0f, 0.0f};
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

inline Mat4 SceneLocalMatrix(const SceneTransform& transform) {
    const float x = transform.rotation.x * kPi / 180.0f;
    const float y = transform.rotation.y * kPi / 180.0f;
    const float z = transform.rotation.z * kPi / 180.0f;
    const float cx = std::cos(x);
    const float sx = std::sin(x);
    const float cy = std::cos(y);
    const float sy = std::sin(y);
    const float cz = std::cos(z);
    const float sz = std::sin(z);
    Mat4 matrix;
    matrix.m[0][0] = cz * cy * transform.scale.x;
    matrix.m[0][1] = (cz * sy * sx - sz * cx) * transform.scale.y;
    matrix.m[0][2] = (cz * sy * cx + sz * sx) * transform.scale.z;
    matrix.m[0][3] = transform.position.x;
    matrix.m[1][0] = sz * cy * transform.scale.x;
    matrix.m[1][1] = (sz * sy * sx + cz * cx) * transform.scale.y;
    matrix.m[1][2] = (sz * sy * cx - cz * sx) * transform.scale.z;
    matrix.m[1][3] = transform.position.y;
    matrix.m[2][0] = -sy * transform.scale.x;
    matrix.m[2][1] = cy * sx * transform.scale.y;
    matrix.m[2][2] = cy * cx * transform.scale.z;
    matrix.m[2][3] = transform.position.z;
    matrix.m[3][3] = 1.0f;
    return matrix;
}

enum class SceneColliderShape : int { Auto = 0, Box = 1, Capsule = 2 };
enum class SceneCapsuleDirection : int { X = 0, Y = 1, Z = 2 };

struct SceneCollider {
    bool isTrigger = false;
    float friction = 0.5f;
    float bounciness = 0.0f;
    SceneColliderShape shape = SceneColliderShape::Auto;
    Vec3 boxPosition{0.0f, 0.0f, 0.0f};
    Vec3 boxRotation{0.0f, 0.0f, 0.0f};
    Vec3 boxScale{1.0f, 1.0f, 1.0f};
    Vec3 capsulePosition{0.0f, 0.0f, 0.0f};
    float capsuleRadius = 0.5f;
    float capsuleHeight = 2.0f;
    SceneCapsuleDirection capsuleDirection = SceneCapsuleDirection::Y;
};

struct SceneRigidbody {
    float mass = 1.0f;
    float drag = 0.0f;
    float angularDrag = 0.05f;
    bool useGravity = true;
    bool interpolate = false;
};

struct SceneMesh {
    std::vector<Vec3> vertices;
    std::vector<std::vector<uint32_t>> polygons;
};

inline bool SceneMeshLocalBounds(const SceneMesh& mesh, Vec3& min, Vec3& max) {
    if (mesh.vertices.empty()) return false;
    min = max = mesh.vertices[0];
    for (const Vec3& vertex : mesh.vertices) {
        min.x = std::min(min.x, vertex.x);
        min.y = std::min(min.y, vertex.y);
        min.z = std::min(min.z, vertex.z);
        max.x = std::max(max.x, vertex.x);
        max.y = std::max(max.y, vertex.y);
        max.z = std::max(max.z, vertex.z);
    }
    return true;
}

struct SceneBone {
    Vec3 rotation{0.0f, 0.0f, 0.0f};
};

struct SceneObject {
    int id = -1;
    std::string name;
    int parentObjectId = -1;
    int collectionId = 1;
    Mat4 parentInverse = IdentityMat4();
    SceneTransform transform;
    std::optional<SceneMesh> mesh;
    std::optional<SceneCollider> collider;
    std::vector<SceneCollider> extraColliders;
    std::optional<SceneRigidbody> rigidbody;
    std::vector<SceneBone> bones;

    int ColliderCount() const {
        return (collider.has_value() ? 1 : 0) + static_cast<int>(extraColliders.size());
    }
    const SceneCollider* ColliderAt(int index) const {
        if (index < 0) return nullptr;
        if (index == 0) return collider.has_value() ? &*collider : nullptr;
        index -= 1;
        if (index < static_cast<int>(extraColliders.size())) {
            return &extraColliders[static_cast<size_t>(index)];
        }
        return nullptr;
    }
};

class SceneDocument {
public:
    std::vector<SceneObject> objects;
    std::vector<std::pair<int, SceneTransform>> presentationOverrides;

    const std::vector<SceneObject>& Objects() const { return objects; }

    SceneObject* FindObject(int id) {
        for (SceneObject& object : objects) {
            if (object.id == id) return &object;
        }
        return nullptr;
    }
    const SceneObject* FindObject(int id) const {
        for (const SceneObject& object : objects) {
            if (object.id == id) return &object;
        }
        return nullptr;
    }

    Mat4 WorldMatrix(int objectId) const {
        const SceneObject* object = FindObject(objectId);
        if (!object) return IdentityMat4();
        const SceneTransform* transform = &object->transform;
        for (const auto& entry : presentationOverrides) {
            if (entry.first == objectId) {
                transform = &entry.second;
                break;
            }
        }
        const Mat4 local = SceneLocalMatrix(*transform);
        if (object->parentObjectId < 0 || !FindObject(object->parentObjectId)) {
            return local;
        }
        return MultiplyMat4(MultiplyMat4(WorldMatrix(object->parentObjectId),
                                         object->parentInverse),
                            local);
    }

    void SetPresentationOverride(int objectId, const SceneTransform& transform) {
        for (auto& entry : presentationOverrides) {
            if (entry.first == objectId) {
                entry.second = transform;
                return;
            }
        }
        presentationOverrides.emplace_back(objectId, transform);
    }
    void ClearPresentationOverrides() { presentationOverrides.clear(); }

    std::vector<int> ObjectSubtreeIds(int objectId) const {
        std::vector<int> result;
        if (!FindObject(objectId)) return result;
        std::vector<int> stack{objectId};
        while (!stack.empty()) {
            const int current = stack.back();
            stack.pop_back();
            result.push_back(current);
            for (const SceneObject& object : objects) {
                if (object.parentObjectId == current) stack.push_back(object.id);
            }
        }
        return result;
    }
};

} // namespace intro
