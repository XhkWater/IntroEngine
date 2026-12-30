#!/usr/bin/env python3
"""Regenerate src/editor/code/completion_data.inc from src/script/runtime/IE.h.

Run from the repository root after adding or renaming engine script API
symbols:

    python tools/generate_completion_data.py

The generated table feeds the code editor's C++ completion popup. Standard
library and keyword data live in src/editor/code/code_completion.cpp.
"""
from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "src" / "script" / "runtime" / "IE.h"
OUTPUT = ROOT / "src" / "editor" / "code" / "completion_data.inc"


def main() -> None:
    source = HEADER.read_text(encoding="utf-8")
    source = re.sub(r"//.*", "", source)
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)

    symbols: list[tuple[str, str, str, str]] = []

    def add(label: str, detail: str, kind: str, scope: str) -> None:
        symbols.append((label, detail, kind, scope))

    add("IE", "namespace", "Namespace", "")
    add("IE_FIELD", "macro: marks an inspector field", "Macro", "")
    add("std", "namespace", "Namespace", "")

    for name in ("Vector2", "Vector3", "Vector4", "Transform", "KeyCode", "MouseButton",
                 "FieldValue", "ComponentProp", "BuiltinComponent", "GameObject", "Component",
                 "ScriptApi", "Time", "Input", "Debug", "Scene", "Action", "Detail",
                 "Collider", "Rigidbody", "ColliderShape", "CapsuleDirection", "ForceMode",
                 "Audio", "Window"):
        kind = ("Enum" if name in ("KeyCode", "MouseButton", "ColliderShape", "CapsuleDirection", "ForceMode") else
                ("Namespace" if name in ("Detail", "Scene", "Action") else "Type"))
        add(name, name, kind, "IE")

    enum_match = re.search(r"enum class KeyCode\s*:\s*int\s*\{(.*?)\};", source, re.S)
    if not enum_match:
        raise SystemExit("KeyCode enum not found in IE.h")
    seen_enums: set[str] = set()
    for name in re.findall(r"\b([A-Za-z_]\w*)\s*=\s*-?\d+", enum_match.group(1)):
        if name not in seen_enums:
            seen_enums.add(name)
            add(name, "KeyCode", "Enum", "IE::KeyCode")

    mouse_match = re.search(r"enum class MouseButton\s*:\s*int\s*\{(.*?)\};", source, re.S)
    if mouse_match:
        seen_mouse: set[str] = set()
        for name in re.findall(r"\b([A-Za-z_]\w*)\s*=\s*-?\d+", mouse_match.group(1)):
            if name not in seen_mouse:
                seen_mouse.add(name)
                add(name, "MouseButton", "Enum", "IE::MouseButton")

    builtin_match = re.search(r"enum class BuiltinComponent\s*:\s*int\s*\{(.*?)\};", source, re.S)
    if builtin_match:
        seen_builtin: set[str] = set()
        for name in re.findall(r"\b([A-Za-z_]\w*)\s*=\s*-?\d+", builtin_match.group(1)):
            if name not in seen_builtin:
                seen_builtin.add(name)
                add(name, "BuiltinComponent", "Enum", "IE::BuiltinComponent")

    for name in re.findall(r"\b(KEY_[A-Z0-9_]+)\s*=", source):
        add(name, "KeyCode alias", "Constant", "IE")

    members: dict[str, list[tuple[str, str, str]]] = {
        "Vector2": [
            ("x", "float", "Field"), ("y", "float", "Field"),
            ("zero", "const Vector2", "Constant"), ("one", "const Vector2", "Constant"),
        ],
        "Vector3": [
            ("x", "float", "Field"), ("y", "float", "Field"), ("z", "float", "Field"),
            ("zero", "const Vector3", "Constant"), ("one", "const Vector3", "Constant"),
            ("up", "const Vector3", "Constant"), ("down", "const Vector3", "Constant"),
            ("left", "const Vector3", "Constant"), ("right", "const Vector3", "Constant"),
            ("forward", "const Vector3", "Constant"), ("back", "const Vector3", "Constant"),
        ],
        "Vector4": [
            ("x", "float", "Field"), ("y", "float", "Field"),
            ("z", "float", "Field"), ("w", "float", "Field"),
            ("zero", "const Vector4", "Constant"), ("one", "const Vector4", "Constant"),
        ],
        "Transform": [
            ("position", "Vector3", "Field"), ("rotation", "Vector3", "Field"),
            ("scale", "Vector3", "Field"),
            ("forward", "Vector3 forward() const", "Method"),
            ("back", "Vector3 back() const", "Method"),
            ("right", "Vector3 right() const", "Method"),
            ("left", "Vector3 left() const", "Method"),
            ("up", "Vector3 up() const", "Method"),
            ("down", "Vector3 down() const", "Method"),
        ],
        "Time": [
            ("GetDeltaTime", "static float GetDeltaTime()", "Method"),
            ("DeltaTime", "static float DeltaTime()", "Method"),
            ("GetFPS", "static float GetFPS()", "Method"),
            ("FPS", "static float FPS()", "Method"),
            ("deltaTime", "static float", "Field"),
            ("fps", "static float", "Field"),
        ],
        "Input": [
            ("GetKey", "static bool GetKey(KeyCode key)", "Method"),
            ("GetKeyDown", "static bool GetKeyDown(KeyCode key)", "Method"),
            ("TryGetMousePosition", "static bool TryGetMousePosition(Vector2& position)", "Method"),
            ("GetMousePosition", "static Vector2 GetMousePosition()", "Method"),
            ("SetMousePosition", "static bool SetMousePosition(float x, float y)", "Method"),
            ("GetMouseButton", "static bool GetMouseButton(MouseButton button)", "Method"),
            ("GetMouseButtonDown", "static bool GetMouseButtonDown(MouseButton button)", "Method"),
            ("GetMouseButtonUp", "static bool GetMouseButtonUp(MouseButton button)", "Method"),
        ],
        "Audio": [
            ("Play", "static bool Play(const std::string& path, bool loop=false, float volume=1.0f)", "Method"),
            ("Play", "static bool Play(const std::string& path, float volume)", "Method"),
            ("PlayOneShot", "static bool PlayOneShot(const std::string& path, float volume=1.0f)", "Method"),
            ("Stop", "static void Stop()", "Method"),
            ("Pause", "static bool Pause()", "Method"),
            ("Resume", "static bool Resume()", "Method"),
            ("IsPlaying", "static bool IsPlaying()", "Method"),
            ("IsPaused", "static bool IsPaused()", "Method"),
            ("SetVolume", "static bool SetVolume(float volume)", "Method"),
            ("GetVolume", "static float GetVolume()", "Method"),
            ("GetDuration", "static float GetDuration()", "Method"),
            ("GetPosition", "static float GetPosition()", "Method"),
            ("SetPosition", "static bool SetPosition(float seconds)", "Method"),
        ],
        "Window": [
            ("GetWidth", "static int GetWidth()", "Method"),
            ("GetHeight", "static int GetHeight()", "Method"),
            ("GetSize", "static Vector2 GetSize()", "Method"),
            ("SetSize", "static bool SetSize(int width, int height)", "Method"),
            ("GetPosition", "static Vector2 GetPosition()", "Method"),
            ("SetPosition", "static bool SetPosition(int x, int y)", "Method"),
            ("GetTitle", "static std::string GetTitle()", "Method"),
            ("SetTitle", "static bool SetTitle(const std::string& title)", "Method"),
            ("IsFullscreen", "static bool IsFullscreen()", "Method"),
            ("SetFullscreen", "static bool SetFullscreen(bool fullscreen)", "Method"),
            ("ToggleFullscreen", "static bool ToggleFullscreen()", "Method"),
            ("IsDecorated", "static bool IsDecorated()", "Method"),
            ("SetDecorated", "static bool SetDecorated(bool decorated)", "Method"),
            ("IsTitleBarVisible", "static bool IsTitleBarVisible()", "Method"),
            ("SetTitleBarVisible", "static bool SetTitleBarVisible(bool visible)", "Method"),
        ],
        "FieldValue": [
            ("type", "int", "Field"), ("value", "double[4]", "Field"),
            ("text", "std::string", "Field"),
        ],
        "ComponentProp": [
            ("component", "std::string", "Field"), ("field", "std::string", "Field"),
            ("value", "FieldValue", "Field"),
            ("ComponentProp", "ComponentProp(const std::string&,const std::string&,const FieldValue&)", "Method"),
        ],
        "GameObject": [
            ("GameObject", "GameObject(int objectId)", "Method"),
            ("Id", "int Id() const", "Method"),
            ("IsValid", "bool IsValid() const", "Method"),
            ("GetName", "std::string GetName() const", "Method"),
            ("SetName", "bool SetName(const std::string& name) const", "Method"),
            ("GetParentId", "int GetParentId() const", "Method"),
            ("GetParent", "GameObject GetParent() const", "Method"),
            ("SetParent", "bool SetParent(const GameObject& parent, bool keepWorldTransform=true) const", "Method"),
            ("SetParentId", "bool SetParentId(int parentId, bool keepWorldTransform=true) const", "Method"),
            ("ClearParent", "bool ClearParent(bool keepWorldTransform=true) const", "Method"),
            ("GetCollectionId", "int GetCollectionId() const", "Method"),
            ("SetCollection", "bool SetCollection(int collectionId) const", "Method"),
            ("Delete", "bool Delete() const", "Method"),
            ("GetTransform", "Transform* GetTransform() const", "Method"),
            ("PlayAction", "bool PlayAction(const std::string& actionName, bool loop=true, bool recursive=true) const", "Method"),
            ("StopAction", "bool StopAction() const", "Method"),
            ("IsActionPlaying", "bool IsActionPlaying() const", "Method"),
            ("GetMeshRendererCount", "int GetMeshRendererCount() const", "Method"),
            ("GetFaceRenderer", "int GetFaceRenderer(int polygonIndex) const", "Method"),
            ("SetFaceRenderer", "bool SetFaceRenderer(int polygonIndex, int rendererIndex) const", "Method"),
            ("SetFaceRenderers", "bool SetFaceRenderers(const std::vector<int>& polygonIndices, int rendererIndex) const", "Method"),
            ("HasComponent", "bool HasComponent(BuiltinComponent type) const", "Method"),
            ("AddComponent", "Component* AddComponent(const std::string& className) const", "Method"),
            ("AddComponent", "bool AddComponent(BuiltinComponent type) const", "Method"),
            ("AddComponentByName", "Component* AddComponentByName(const std::string& className) const", "Method"),
            ("RemoveComponent", "bool RemoveComponent(BuiltinComponent type) const", "Method"),
            ("RemoveComponent", "bool RemoveComponent(Component* component) const", "Method"),
            ("GetComponent", "template<T> T* GetComponent() const", "Method"),
            ("GetComponents", "template<T> std::vector<T*> GetComponents() const", "Method"),
            ("GetComponentByName", "Component* GetComponentByName(const std::string& className) const", "Method"),
            ("GetFieldType", "int GetFieldType(const std::string& component, const std::string& field) const", "Method"),
            ("GetField", "bool GetField(const std::string& component, const std::string& field, FieldValue& out) const", "Method"),
            ("SetField", "bool SetField(const std::string& component, const std::string& field, const FieldValue& value) const", "Method"),
            ("GetFloat", "float GetFloat(const std::string& component, const std::string& field, float fallback=0) const", "Method"),
            ("GetInt", "int GetInt(const std::string& component, const std::string& field, int fallback=0) const", "Method"),
            ("GetBool", "bool GetBool(const std::string& component, const std::string& field, bool fallback=false) const", "Method"),
            ("GetVector2", "Vector2 GetVector2(const std::string& component, const std::string& field, const Vector2& fallback=Vector2::zero) const", "Method"),
            ("GetVector3", "Vector3 GetVector3(const std::string& component, const std::string& field, const Vector3& fallback=Vector3::zero) const", "Method"),
            ("GetVector4", "Vector4 GetVector4(const std::string& component, const std::string& field, const Vector4& fallback=Vector4::zero) const", "Method"),
            ("GetString", "std::string GetString(const std::string& component, const std::string& field, const std::string& fallback={}) const", "Method"),
            ("SetFloat", "bool SetFloat(const std::string& component, const std::string& field, float value) const", "Method"),
            ("SetInt", "bool SetInt(const std::string& component, const std::string& field, int value) const", "Method"),
            ("SetBool", "bool SetBool(const std::string& component, const std::string& field, bool value) const", "Method"),
            ("SetVector2", "bool SetVector2(const std::string& component, const std::string& field, const Vector2& value) const", "Method"),
            ("SetVector3", "bool SetVector3(const std::string& component, const std::string& field, const Vector3& value) const", "Method"),
            ("SetVector4", "bool SetVector4(const std::string& component, const std::string& field, const Vector4& value) const", "Method"),
            ("SetString", "bool SetString(const std::string& component, const std::string& field, const std::string& value) const", "Method"),
        ],
        "Scene": [
            ("RootCollectionId", "int RootCollectionId()", "Method"),
            ("FindObject", "GameObject FindObject(const std::string& name, int collectionId=-1)", "Method"),
            ("FindCollectionId", "int FindCollectionId(const std::string& name, int parentCollectionId=-1)", "Method"),
            ("CreateCollection", "int CreateCollection(const std::string& name, int parentCollectionId=-1)", "Method"),
            ("CreateObject", "GameObject CreateObject(const std::string& name, const GameObject& parent=GameObject(), int collectionId=-1, std::initializer_list<const char*> components={}, std::initializer_list<ComponentProp> properties={})", "Method"),
            ("DuplicateObject", "GameObject DuplicateObject(const GameObject& source, const GameObject& parent=GameObject(), int collectionId=-1)", "Method"),
        ],
        "Action": [
            ("Exists", "bool Exists(const std::string& actionName)", "Method"),
            ("Play", "bool Play(const GameObject& object, const std::string& actionName, bool loop=true, bool recursive=true)", "Method"),
            ("PlayCollection", "bool PlayCollection(int collectionId, const std::string& actionName, bool loop=true)", "Method"),
            ("PlayCollection", "bool PlayCollection(const std::string& collectionName, const std::string& actionName, bool loop=true)", "Method"),
            ("Stop", "bool Stop(const GameObject& object)", "Method"),
            ("StopCollection", "bool StopCollection(int collectionId)", "Method"),
            ("StopCollection", "bool StopCollection(const std::string& collectionName)", "Method"),
            ("IsPlaying", "bool IsPlaying(const GameObject& object)", "Method"),
            ("StopAll", "void StopAll()", "Method"),
        ],
        "Debug": [
            ("Info", "static void Info(const std::string& message)", "Method"),
            ("Warn", "static void Warn(const std::string& message)", "Method"),
            ("Error", "static void Error(const std::string& message)", "Method"),
        ],
        "Component": [
            ("Start", "virtual void Start()", "Method"),
            ("Update", "virtual void Update()", "Method"),
            ("Destroy", "virtual void Destroy()", "Method"),
            ("GetComponent", "template<T> T* GetComponent()", "Method"),
            ("GetComponents", "template<T> std::vector<T*> GetComponents()", "Method"),
            ("transform_", "Transform*", "Field"),
        ],
        "ScriptApi": [
            ("InitRuntime", "void (*)(bool (*)(int))", "Field"),
            ("SetDeltaTime", "void (*)(float)", "Field"),
            ("GetClassCount", "int (*)()", "Field"),
            ("GetClassName", "const char* (*)(int)", "Field"),
            ("GetFieldCount", "int (*)(int)", "Field"),
            ("GetFieldName", "const char* (*)(int,int)", "Field"),
            ("GetFieldType", "int (*)(int,int)", "Field"),
            ("GetFieldValue", "void (*)(int,Component*,int,double*)", "Field"),
            ("SetFieldValue", "void (*)(int,Component*,int,const double*)", "Field"),
            ("Create", "Component* (*)(int)", "Field"),
            ("Destroy", "void (*)(int,Component*)", "Field"),
            ("AttachTransform", "void (*)(Component*,Transform*)", "Field"),
            ("CallStart", "void (*)(Component*)", "Field"),
            ("CallUpdate", "void (*)(Component*)", "Field"),
            ("CallDestroy", "void (*)(Component*)", "Field"),
            ("InitComponentLookup", "void (*)(...)", "Field"),
            ("GetFieldString", "const char* (*)(int,Component*,int)", "Field"),
            ("SetFieldString", "void (*)(int,Component*,int,const char*)", "Field"),
            ("InitDebug", "void (*)(Detail::DebugLogFn)", "Field"),
            ("InitMouse", "void (*)(Detail::GetMousePositionFn,Detail::SetMousePositionFn)", "Field"),
            ("InitMouseButtons", "void (*)(Detail::MouseButtonFn,Detail::MouseButtonFn,Detail::MouseButtonFn)", "Field"),
            ("InitGameObject", "void (*)(const Detail::GameObjectApi*)", "Field"),
            ("GetClassSourcePath", "const char* (*)(int)", "Field"),
            ("SetFPS", "void (*)(float)", "Field"),
            ("InitAudio", "void (*)(const Detail::AudioApi*)", "Field"),
            ("InitWindow", "void (*)(const Detail::WindowApi*)", "Field"),
        ],
        "Detail": [
            ("RotateEulerDegrees", "Vector3 RotateEulerDegrees(const Vector3&,const Vector3&)", "Method"),
            ("g_getKey", "GetKeyFn", "Field"), ("g_deltaTime", "float", "Field"),
            ("g_fps", "float", "Field"),
            ("g_findComponent", "FindComponentFn", "Field"),
            ("g_findComponents", "FindComponentsFn", "Field"),
            ("g_debugLog", "DebugLogFn", "Field"),
            ("g_getMousePosition", "GetMousePositionFn", "Field"),
            ("g_setMousePosition", "SetMousePositionFn", "Field"),
            ("g_getMouseButton", "MouseButtonFn", "Field"),
            ("g_getMouseButtonDown", "MouseButtonFn", "Field"),
            ("g_getMouseButtonUp", "MouseButtonFn", "Field"),
            ("g_gameObjectApi", "const GameObjectApi*", "Field"),
            ("g_audioApi", "const AudioApi*", "Field"),
            ("g_windowApi", "const WindowApi*", "Field"),
        ],
    }
    for cls, items in members.items():
        for name, detail, kind in items:
            add(name, detail, kind, "IE::" + cls)

    seen: set[tuple[str, str, str]] = set()
    lines = [
        "// Generated from src/script/runtime/IE.h by tools/generate_completion_data.py. Do not edit by hand."
    ]
    for label, detail, kind, scope in symbols:
        key = (label, kind, scope)
        if key in seen:
            continue
        seen.add(key)
        escaped_label = label.replace("\\", "\\\\").replace('"', '\\"')
        escaped_detail = detail.replace("\\", "\\\\").replace('"', '\\"')
        lines.append(
            f'SYMBOL("{escaped_label}", "{escaped_detail}", CompletionKind::{kind}, "{scope}"),'
        )

    OUTPUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"Wrote {len(seen)} symbols to {OUTPUT}")


if __name__ == "__main__":
    main()
