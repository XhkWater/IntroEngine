#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "common.h"

namespace intro {

// An Empty object only owns a Transform component. Rotation is stored as
// Euler angles in degrees (the unit shown by the properties panel).
struct SceneTransform {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 rotation{0.0f, 0.0f, 0.0f};
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

struct SceneObject {
    int id = 0;
    std::string name;
    int collectionId = 0;
    int parentObjectId = -1;
    SceneTransform transform;
};

struct SceneCollection {
    int id = 0;
    std::string name;
    int parentCollectionId = -1;
};

// Snapshot used by the outliner's copy / cut / paste commands. It stores the
// subtree by value so a copied item can be pasted more than once and into
// another scene panel.
struct SceneClipboard {
    struct ObjectEntry {
        int sourceId = 0;
        SceneObject data;
    };
    struct CollectionEntry {
        int sourceId = 0;
        SceneCollection data;
    };
    struct RootEntry {
        bool collection = false;
        int sourceId = 0;
    };
    std::vector<ObjectEntry> objects;
    std::vector<CollectionEntry> collections;
    std::vector<RootEntry> roots;
    bool cut = false;

    bool Empty() const { return roots.empty(); }
};

// Scene data model for .iscene files.
//
// The scene is a containment tree: the root collection contains nested
// collections and objects; objects may in turn contain child objects. Every
// object belongs to exactly one collection and a child object always lives in
// the same collection as its parent object. Collection ids and object ids are
// unique within one document so the outliner can use a single id for selection.
class SceneDocument {
public:
    SceneDocument();

    void Reset();

    int RootCollection() const { return rootId_; }
    const std::vector<SceneCollection>& Collections() const { return collections_; }
    const std::vector<SceneObject>& Objects() const { return objects_; }

    SceneCollection* FindCollection(int id);
    const SceneCollection* FindCollection(int id) const;
    SceneObject* FindObject(int id);
    const SceneObject* FindObject(int id) const;
    bool IsCollection(int id) const { return FindCollection(id) != nullptr; }
    bool IsObject(int id) const { return FindObject(id) != nullptr; }

    std::string UniqueObjectName(const std::string& base) const;
    std::string UniqueCollectionName(const std::string& base) const;

    // Creates an Empty object with default Transform in the given collection.
    int AddEmptyObject(int collectionId);
    // Creates a collection nested inside the given collection.
    int AddCollection(int parentCollectionId);
    bool RenameObject(int id, const std::string& newName, std::string& error);
    bool RenameCollection(int id, const std::string& newName, std::string& error);

    // Deletes an object together with its child objects.
    bool DeleteObject(int id);
    // Deletes a collection, its nested collections and all objects inside them.
    bool DeleteCollection(int id);

    bool CanMoveCollection(int collectionId, int newParentCollectionId) const;
    bool MoveCollection(int collectionId, int newParentCollectionId);
    bool CanMoveObjectToObject(int objectId, int newParentObjectId) const;
    // Moves an object (with its children) into a collection and unparents it.
    bool MoveObjectToCollection(int objectId, int collectionId);
    // Parents an object to another object and moves its subtree into the
    // parent's collection.
    bool MoveObjectToObject(int objectId, int newParentObjectId);
    bool ClearObjectParent(int objectId);
    bool IsAncestorObject(int ancestorId, int objectId) const;
    bool IsAncestorCollection(int ancestorId, int collectionId) const;

    std::vector<int> ChildCollectionIds(int parentCollectionId) const;
    std::vector<int> RootObjectIdsInCollection(int collectionId) const;
    std::vector<int> ChildObjectIds(int parentObjectId) const;
    // Object ids of the whole subtree, including objectId itself.
    std::vector<int> ObjectSubtreeIds(int objectId) const;

    std::vector<int> TopLevelIds(const std::vector<int>& ids) const;

    void CopySelectionToClipboard(const std::vector<int>& ids, SceneClipboard& out) const;
    // Pastes the snapshot into a collection, or parents pasted objects to
    // targetObjectId when it is valid. Returns the new top-level ids.
    std::vector<int> PasteClipboard(SceneClipboard& clip, int targetCollectionId,
                                    int targetObjectId);

    std::string ToJson() const;
    // Invalid or empty documents are replaced by a fresh scene containing only
    // the root collection. Returns false when the input could not be parsed.
    bool LoadFromJson(const std::string& text);
    bool LoadFromFile(const std::filesystem::path& path);
    bool SaveToFile(const std::filesystem::path& path) const;

private:
    int AllocateId() { return nextId_++; }
    std::vector<SceneObject>::iterator FindObjectIt(int id);
    std::vector<SceneCollection>::iterator FindCollectionIt(int id);

    std::vector<SceneCollection> collections_;
    std::vector<SceneObject> objects_;
    int rootId_ = 1;
    int nextId_ = 2;
};

} // namespace intro
