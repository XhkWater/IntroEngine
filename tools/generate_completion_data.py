#!/usr/bin/env python3
"""Regenerate src/editor/code/completion_data.inc from src/script/runtime/IE.h.

Run from the repository root after adding or renaming engine script API
symbols:

    python tools/generate_completion_data.py

The generated table feeds the code editor's C++ completion popup. Struct /
class public members and every ``enum class`` enumerator are discovered from
IE.h, so new declarations do not silently disappear from member completion.
Standard library and keyword data live in src/editor/code/code_completion.cpp.
"""
from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "src" / "script" / "runtime" / "IE.h"
OUTPUT = ROOT / "src" / "editor" / "code" / "completion_data.inc"


def strip_comments(source: str) -> str:
    """Remove C++ comments while keeping newlines and all code tokens."""
    out: list[str] = []
    i = 0
    n = len(source)
    while i < n:
        c = source[i]
        if c == '"' or c == "'":
            quote = c
            out.append(c)
            i += 1
            while i < n:
                ch = source[i]
                out.append(ch)
                i += 1
                if ch == "\\" and i < n:
                    out.append(source[i])
                    i += 1
                elif ch == quote:
                    break
            continue
        if c == "/" and i + 1 < n and source[i + 1] == "/":
            while i < n and source[i] != "\n":
                out.append(" ")
                i += 1
            continue
        if c == "/" and i + 1 < n and source[i + 1] == "*":
            out.extend("  ")
            i += 2
            while i + 1 < n and not (source[i] == "*" and source[i + 1] == "/"):
                out.append("\n" if source[i] == "\n" else " ")
                i += 1
            if i + 1 < n:
                out.extend("  ")
                i += 2
            continue
        out.append(c)
        i += 1
    return "".join(out)


def matching_brace(source: str, open_index: int) -> int:
    """Return the index of the brace matching source[open_index], or -1."""
    depth = 0
    i = open_index
    n = len(source)
    while i < n:
        c = source[i]
        if c == '"' or c == "'":
            quote = c
            i += 1
            while i < n:
                if source[i] == "\\":
                    i += 2
                    continue
                if source[i] == quote:
                    break
                i += 1
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return -1


def collapse(text: str) -> str:
    return re.sub(r"\s+", " ", text).strip()


def main() -> None:
    source = strip_comments(HEADER.read_text(encoding="utf-8"))
    symbols: list[tuple[str, str, str, str]] = []
    seen: set[tuple[str, str, str]] = set()

    def add(label: str, detail: str, kind: str, scope: str) -> None:
        key = (label, kind, scope)
        if not label or key in seen:
            return
        seen.add(key)
        symbols.append((label, detail, kind, scope))

    # Namespace blocks let definitions inside IE / IE::Detail be classified
    # without confusing them with similarly named user classes.
    namespaces: list[tuple[int, int, str]] = []
    for match in re.finditer(r"\bnamespace\s+([A-Za-z_]\w*)\s*\{", source):
        open_index = source.find("{", match.end() - 1)
        close_index = matching_brace(source, open_index)
        if close_index >= 0:
            namespaces.append((open_index, close_index, match.group(1)))
    namespaces.sort()

    def namespace_chain(position: int) -> list[str]:
        chain = [name for start, end, name in namespaces if start < position < end]
        return chain

    # Top-level names exposed by the generated IE.h header.
    add("IE", "namespace", "Namespace", "")
    add("IE_FIELD", "macro: marks an inspector field", "Macro", "")
    add("IE_SERVER_RPC", "macro: client -> server RPC on IE::NetworkBehaviour", "Macro", "")
    add("IE_CLIENT_RPC", "macro: server -> all clients RPC on IE::NetworkBehaviour", "Macro", "")
    add("IE_TARGET_RPC", "macro: server -> one client RPC on IE::NetworkBehaviour", "Macro", "")
    add("std", "namespace", "Namespace", "")
    for name, kind in (
        ("Detail", "Namespace"),
        ("Scene", "Namespace"),
        ("Action", "Namespace"),
    ):
        add(name, name, kind, "IE")

    # Discover every class / struct definition, its namespace and its bases.
    definitions: list[dict[str, object]] = []
    class_pattern = re.compile(
        r"\b(class|struct)\s+([A-Za-z_]\w*)\s*(?:final\s*)?(?::\s*([^{]+?))?\{"
    )
    for match in class_pattern.finditer(source):
        name = match.group(2)
        open_index = source.find("{", match.end() - 1)
        close_index = matching_brace(source, open_index)
        if close_index < 0:
            continue
        chain = namespace_chain(match.start())
        bases: list[str] = []
        base_text = match.group(3) or ""
        for base in base_text.split(","):
            base = re.sub(r"\b(public|protected|private|virtual)\b", " ", base)
            base = base.strip()
            if base:
                bases.append(base.split("::")[-1].strip())
        definitions.append(
            {
                "kind": match.group(1),
                "name": name,
                "open": open_index,
                "close": close_index,
                "body": source[open_index + 1 : close_index],
                "chain": chain,
                "bases": bases,
            }
        )

    # Every enum class and all of its enumerators. This covers KeyCode,
    # MouseButton, BuiltinComponent, ColliderShape, CapsuleDirection, ForceMode
    # and any enum added to IE.h later.
    enum_pattern = re.compile(
        r"\benum\s+class\s+([A-Za-z_]\w*)\s*(?::\s*[A-Za-z_][\w:]*)?\s*\{([^}]*)\};"
    )
    enum_names: set[str] = set()
    for match in enum_pattern.finditer(source):
        chain = namespace_chain(match.start())
        if chain not in (["IE"], ["IE", "Detail"]):
            continue
        enum_name = match.group(1)
        enum_names.add(enum_name)
        enum_scope = "::".join(chain + [enum_name])
        add(enum_name, enum_name, "Enum", "::".join(chain))
        for item in match.group(2).split(","):
            token = item.strip()
            if not token:
                continue
            item_match = re.match(r"([A-Za-z_]\w*)", token)
            if item_match:
                add(item_match.group(1), enum_name, "Enum", enum_scope)

    # Legacy KeyCode aliases are file-scope constants, not enumerators.
    for name in re.findall(r"\b(KEY_[A-Z0-9_]+)\s*=", source):
        add(name, "KeyCode alias", "Constant", "IE")

    # Register engine classes/types (excluding Detail's host-only ABI structs).
    for definition in definitions:
        if definition["chain"] == ["IE"]:
            name = str(definition["name"])
            add(name, name, "Enum" if name in enum_names else "Type", "IE")
    for name in (
        "Vector2", "Vector3", "Vector4", "Transform", "KeyCode", "MouseButton",
        "FieldValue", "ComponentProp", "BuiltinComponent", "GameObject", "Component",
        "ScriptApi", "Time", "Input", "Debug", "Scene", "Action", "Detail",
        "Collider", "Rigidbody", "ColliderShape", "CapsuleDirection", "ForceMode",
        "Audio", "Application", "Window",
        "NetworkVariable", "NetworkManager", "NetworkBehaviour",
    ):
        kind = (
            "Enum"
            if name in ("KeyCode", "MouseButton", "BuiltinComponent", "ColliderShape",
                        "CapsuleDirection", "ForceMode")
            else ("Namespace" if name in ("Detail", "Scene", "Action") else "Type")
        )
        add(name, name, kind, "IE")

    def parse_members(
        body: str, default_public: bool, type_name: str
    ) -> list[tuple[str, str, str]]:
        """Extract public fields and methods from one class/struct body."""
        result: list[tuple[str, str, str]] = []
        segments: list[tuple[str, bool]] = []
        access = default_public
        depth = 0
        segment_start = 0
        i = 0
        n = len(body)
        while i < n:
            c = body[i]
            if depth == 0 and c == ":":
                label = body[segment_start:i].strip()
                if label in ("public", "private", "protected"):
                    access = label == "public"
                    segment_start = i + 1
                    i += 1
                    continue
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
                if depth == 0:
                    segments.append((body[segment_start : i + 1], access))
                    segment_start = i + 1
            elif c == ";" and depth == 0:
                segments.append((body[segment_start : i + 1], access))
                segment_start = i + 1
            i += 1

        for raw, is_public in segments:
            if not is_public:
                continue
            text = collapse(raw).strip()
            if not text or text in (";", "{}", "}"):
                continue
            if re.match(r"^(friend|using|typedef|enum\s|class\s|struct\s|template\s*<[^>]*>\s*$)", text):
                # Function templates like "template <typename T> T* GetComponent()"
                # must stay: only skip standalone template headers and aliases.
                if text.startswith("template") and "(" not in text:
                    continue
                if not text.startswith("template"):
                    continue
            if text.startswith("~"):
                continue

            # Function-pointer data members: void (*Fn)(...);
            fp = re.match(r"^(.*?)\(\s*\*\s*([A-Za-z_]\w*)\s*\).*$", text)
            if fp:
                result.append((fp.group(2), text.rstrip(";").strip(), "Field"))
                continue

            paren = text.find("(")
            equals = text.find("=")
            if paren >= 0 and (equals < 0 or paren < equals):
                prefix = text[:paren].strip()
                if "operator" in prefix or not prefix:
                    continue
                names = re.findall(r"\b([A-Za-z_]\w*)\b", prefix)
                if not names:
                    continue
                name = names[-1]
                # Constructors / destructors are not useful member completions.
                if name == type_name:
                    continue
                detail = text
                brace = detail.find("{")
                if brace >= 0:
                    detail = detail[:brace]
                result.append((name, detail.strip(), "Method"))
                continue

            decl = text.split("=", 1)[0].strip()
            if decl.endswith(";"):
                decl = decl[:-1].strip()
            if not decl or decl.startswith("template"):
                continue
            # Arrays and bitfields use the identifier before their suffix.
            names = re.findall(r"\b([A-Za-z_]\w*)\b", decl)
            if not names:
                continue
            name = names[-1]
            # Private implementation fields (objectId_, componentName_, ...)
            # are not part of the script-facing API.
            if name.endswith("_") and name != "transform_":
                continue
            result.append((name, decl, "Field"))
        return result

    # Parse members first, then copy inherited base members into each derived
    # completion scope (e.g. UIButton gets UIElement::SetVisible etc).
    own_members: dict[str, list[tuple[str, str, str]]] = {}
    base_map: dict[str, list[str]] = {}
    for definition in definitions:
        chain = definition["chain"]
        if chain not in (["IE"], ["IE", "Detail"]):
            continue
        name = str(definition["name"])
        scope_key = "::".join(chain + [name])
        own_members[scope_key] = parse_members(
            str(definition["body"]), definition["kind"] == "struct", name
        )
        base_map[scope_key] = [str(base) for base in definition["bases"]]

    def all_members(scope_key: str, visiting: set[str] | None = None) -> list[tuple[str, str, str]]:
        visiting = set() if visiting is None else visiting
        if scope_key in visiting:
            return []
        visiting.add(scope_key)
        result = list(own_members.get(scope_key, []))
        names = {label for label, _, _ in result}
        for base in base_map.get(scope_key, []):
            base_scope = scope_key.rsplit("::", 1)[0] + "::" + base
            for label, detail, kind in all_members(base_scope, visiting):
                if label not in names:
                    names.add(label)
                    result.append((label, detail, kind))
        return result

    for scope_key in own_members:
        for label, detail, kind in all_members(scope_key):
            # A constructor's name is the class itself and is not useful as a
            # member completion after "." / "->".
            if kind == "Method" and label == scope_key.rsplit("::", 1)[-1]:
                continue
            add(label, detail, kind, scope_key)

    # Namespace-level helpers (not struct members) are curated here. Keep the
    # list in sync with IE.h when adding a free function to these namespaces.
    namespace_members: dict[str, list[tuple[str, str, str]]] = {
        "Scene": [
            ("IsIncluded", "bool IsIncluded(const std::string& sceneName)", "Method"),
            ("SwitchTo", "bool SwitchTo(const std::string& sceneName)", "Method"),
            ("CurrentScene", "std::string CurrentScene()", "Method"),
            ("SetViewportCamera", "bool SetViewportCamera(const GameObject& camera)", "Method"),
            ("GetViewportCamera", "GameObject GetViewportCamera()", "Method"),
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
            ("Stop", "bool Stop(const GameObject& object)", "Method"),
            ("StopCollection", "bool StopCollection(int collectionId)", "Method"),
            ("IsPlaying", "bool IsPlaying(const GameObject& object)", "Method"),
            ("StopAll", "void StopAll()", "Method"),
        ],
        "Detail": [
            ("RotateEulerDegrees", "Vector3 RotateEulerDegrees(const Vector3&,const Vector3&)", "Method"),
            ("g_getKey", "GetKeyFn", "Field"),
            ("g_deltaTime", "float", "Field"),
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
            ("g_sceneApi", "const SceneApi*", "Field"),
            ("g_networkApi", "const NetworkApi*", "Field"),
            ("RpcWriter", "struct RpcWriter (RPC argument writer)", "Type"),
            ("RpcReader", "using RpcReader = ByteReader (RPC argument reader)", "Type"),
            ("ByteWriter", "class ByteWriter", "Type"),
            ("ByteReader", "class ByteReader", "Type"),
        ],
    }
    for namespace_name, items in namespace_members.items():
        for label, detail, kind in items:
            add(label, detail, kind, "IE::" + namespace_name)

    lines = [
        "// Generated from src/script/runtime/IE.h by tools/generate_completion_data.py. Do not edit by hand."
    ]
    for label, detail, kind, scope in symbols:
        escaped_label = label.replace("\\", "\\\\").replace('"', '\\"')
        escaped_detail = detail.replace("\\", "\\\\").replace('"', '\\"')
        lines.append(
            f'SYMBOL("{escaped_label}", "{escaped_detail}", CompletionKind::{kind}, "{scope}"),'
        )
    OUTPUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"Wrote {len(symbols)} symbols to {OUTPUT}")


if __name__ == "__main__":
    main()
