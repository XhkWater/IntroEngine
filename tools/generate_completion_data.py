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

    for name in ("Vector2", "Vector3", "Vector4", "Transform", "KeyCode", "Component",
                 "ScriptApi", "Time", "Input", "Debug", "Detail"):
        kind = "Enum" if name == "KeyCode" else ("Namespace" if name == "Detail" else "Type")
        add(name, name, kind, "IE")

    enum_match = re.search(r"enum class KeyCode\s*:\s*int\s*\{(.*?)\};", source, re.S)
    if not enum_match:
        raise SystemExit("KeyCode enum not found in IE.h")
    seen_enums: set[str] = set()
    for name in re.findall(r"\b([A-Za-z_]\w*)\s*=\s*-?\d+", enum_match.group(1)):
        if name not in seen_enums:
            seen_enums.add(name)
            add(name, "KeyCode", "Enum", "IE::KeyCode")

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
            ("deltaTime", "static float", "Field"),
        ],
        "Input": [
            ("GetKey", "static bool GetKey(KeyCode key)", "Method"),
            ("GetKeyDown", "static bool GetKeyDown(KeyCode key)", "Method"),
            ("TryGetMousePosition", "static bool TryGetMousePosition(Vector2& position)", "Method"),
            ("GetMousePosition", "static Vector2 GetMousePosition()", "Method"),
            ("SetMousePosition", "static bool SetMousePosition(float x, float y)", "Method"),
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
        ],
        "Detail": [
            ("RotateEulerDegrees", "Vector3 RotateEulerDegrees(const Vector3&,const Vector3&)", "Method"),
            ("g_getKey", "GetKeyFn", "Field"), ("g_deltaTime", "float", "Field"),
            ("g_findComponent", "FindComponentFn", "Field"),
            ("g_findComponents", "FindComponentsFn", "Field"),
            ("g_debugLog", "DebugLogFn", "Field"),
            ("g_getMousePosition", "GetMousePositionFn", "Field"),
            ("g_setMousePosition", "SetMousePositionFn", "Field"),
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
