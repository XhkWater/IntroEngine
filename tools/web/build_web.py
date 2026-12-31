#!/usr/bin/env python3
"""Build the static, frontend-only Intro Engine web package.

The native editor invokes this after it has written the generated script glue
and copied the project files.  The script compiles the C++ components and the
small web host bridge to a WASI reactor WebAssembly module with clang, then
emits plain HTML/CSS/JS assets.  There is no server-side runtime.
"""

from __future__ import annotations

import argparse
import base64
import html
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path
from typing import NoReturn


def fail(message: str) -> "NoReturn":
    print(f"[web] {message}", file=sys.stderr)
    raise SystemExit(2)


def read_json(path: Path):
    with path.open("r", encoding="utf-8-sig") as stream:
        return json.load(stream)


def find_default_scene(project_root: Path, project: dict) -> Path:
    candidates = []
    default_scene = project.get("defaultScene")
    if isinstance(default_scene, str) and default_scene.strip():
        candidates.append(project_root / default_scene)
    candidates.append(project_root / "Assets" / "Scenes" / "Main.iscene")
    if candidates[0].is_file():
        return candidates[0].resolve()
    if candidates[1].is_file():
        return candidates[1].resolve()
    scenes = sorted(project_root.rglob("*.iscene"))
    if not scenes:
        fail("项目没有默认场景，无法打包 Web")
    return scenes[0].resolve()


def resolve_included_scenes(project_root: Path, project: dict, default_scene: Path) -> list[Path]:
    """Resolve 项目设置 > 包含场景; the default scene is always included."""
    root = project_root.resolve()
    raw = project.get("includedScenes")
    scenes: list[Path] = []
    if isinstance(raw, list):
        for entry in raw:
            if not isinstance(entry, str) or not entry.strip():
                continue
            candidate = (root / entry).resolve()
            try:
                candidate.relative_to(root)
            except ValueError:
                continue
            if candidate.suffix.lower() == ".iscene" and candidate.is_file() and candidate not in scenes:
                scenes.append(candidate)
    else:
        scenes = sorted(p.resolve() for p in root.rglob("*.iscene"))
    if default_scene not in scenes:
        scenes.insert(0, default_scene)
    return scenes


def resolve_sysroot(source_root: Path) -> Path:
    env = os.environ.get("INTRO_WASI_SYSROOT")
    if env:
        path = Path(env)
        if path.is_dir():
            return path
        fail(f"INTRO_WASI_SYSROOT 不存在：{path}")
    base = source_root / "tools" / "wasi-sysroot" / "node_modules" / "wasi-sysroot-wasm32-wasip1"
    if base.is_dir():
        return base
    fail(
        "找不到 WASI C++ 工具链。请先运行 tools\\web\\setup_toolchain.ps1 "
        "（或安装 clang 22 并设置 INTRO_WASI_SYSROOT）"
    )


def resolve_clang() -> Path:
    for candidate in (
        os.environ.get("INTRO_CLANGXX"),
        shutil.which("clang++"),
        r"C:\Program Files\LLVM\bin\clang++.exe",
    ):
        if candidate and Path(candidate).is_file():
            return Path(candidate)
    fail("找不到 clang++（需要 LLVM 22；可用 INTRO_CLANGXX 显式指定）")


def compile_scripts(source_root: Path, project_root: Path, glue: Path,
                    wasm_out: Path) -> None:
    base = resolve_sysroot(source_root)
    clang = resolve_clang()
    sysroot = base / "lib" / "wasm32-wasip1"
    cxx_inc = base / "include" / "wasm32-wasip1" / "noeh" / "c++" / "v1"
    c_inc = base / "include" / "wasm32-wasip1"
    required = [
        cxx_inc,
        c_inc,
        sysroot / "crt1-reactor.o",
        sysroot / "noeh" / "libc++.a",
        sysroot / "noeh" / "libc++abi.a",
        sysroot / "libc.a",
        sysroot / "libm.a",
    ]
    missing = [str(path) for path in required if not path.exists()]
    if missing:
        fail("WASI 工具链不完整，缺少：" + "；".join(missing))

    args = [
        str(clang),
        "--target=wasm32-wasip1",
        f"--sysroot={sysroot}",
        "-isystem", str(cxx_inc),
        "-isystem", str(c_inc),
        "-fno-exceptions",
        "-fdeclspec",
        "-Wno-ignored-attributes",
        "-O2",
        "-DNDEBUG",
        "-mexec-model=reactor",
        "-nostdlib",
        "-Wl,--no-entry",
        "-Wl,--export-memory",
        "-I", str(source_root / "src"),
        "-I", str(source_root / "third_party"),
    ]
    # The glue concatenates all user .cpp files into one translation unit, so
    # quote includes must still resolve relative to each original script folder.
    include_dirs = {project_root}
    for directory, dirnames, _ in os.walk(project_root):
        dirnames[:] = [d for d in dirnames if d not in {"build", ".git", ".vs", ".intro_build"}]
        if any(name.lower().endswith(".cpp") for name in os.listdir(directory)):
            include_dirs.add(Path(directory))
    for directory in sorted(include_dirs, key=lambda p: str(p).lower()):
        args.extend(["-I", str(directory)])
    args.extend([
        str(glue),
        str(source_root / "src" / "web" / "script_host.cpp"),
        str(source_root / "src" / "web" / "web_builtins.cpp"),
        str(sysroot / "crt1-reactor.o"),
        str(sysroot / "noeh" / "libc++.a"),
        str(sysroot / "noeh" / "libc++abi.a"),
        str(sysroot / "libc.a"),
        str(sysroot / "libm.a"),
    ])
    if os.environ.get("INTRO_WEB_DEBUG") == "1":
        args.append("-g")
    else:
        args.append("-Wl,--strip-debug")
    exports = [
        "web_script_init", "web_script_class_count", "web_script_class_name",
        "web_script_class_source", "web_script_field_count", "web_script_field_name",
        "web_script_field_type", "web_component_create", "web_component_call_start",
        "web_component_call_update", "web_component_call_fixed",
        "web_component_call_destroy", "web_component_free", "web_component_get_field",
        "web_component_set_field", "web_component_get_string", "web_component_set_string",
        "web_component_call_physics",
        "web_set_transform", "web_get_transform", "web_set_time", "web_fixed_interval",
        "web_reset_scene_state",
        "web_alloc", "web_free",
    ]
    args.extend(f"-Wl,--export={name}" for name in exports)
    args.extend(["-o", str(wasm_out)])
    process = subprocess.run(
        args,
        cwd=str(source_root),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    output = process.stdout.strip()
    if output:
        print(output)
    if process.returncode != 0 or not wasm_out.is_file():
        fail("WebAssembly 脚本编译失败，请查看上面的 clang 诊断")
    if wasm_out.stat().st_size < 1024:
        fail("WebAssembly 脚本输出异常（文件过小）")


def compile_native_runtime(source_root: Path, wasm_out: Path) -> None:
    """Compile the desktop physics/action code to a second WASI reactor.

    It is linked against the compact scene model in src/web/wasm_include and
    the real physics_world.h / scene_action.cpp sources, so the browser runs
    the same rigid-body and action-curve implementation as the Windows player.
    """
    base = resolve_sysroot(source_root)
    clang = resolve_clang()
    sysroot = base / "lib" / "wasm32-wasip1"
    cxx_inc = base / "include" / "wasm32-wasip1" / "noeh" / "c++" / "v1"
    c_inc = base / "include" / "wasm32-wasip1"
    args = [
        str(clang),
        "--target=wasm32-wasip1",
        f"--sysroot={sysroot}",
        "-isystem", str(cxx_inc),
        "-isystem", str(c_inc),
        "-fno-exceptions",
        "-fdeclspec",
        "-Wno-ignored-attributes",
        "-O2",
        "-DNDEBUG",
        "-mexec-model=reactor",
        "-nostdlib",
        "-Wl,--no-entry",
        "-Wl,--export-memory",
        "-I", str(source_root / "src" / "web" / "wasm_include"),
        "-I", str(source_root / "src"),
        "-I", str(source_root / "third_party"),
        str(source_root / "src" / "web" / "physics_host.cpp"),
        str(source_root / "src" / "scene" / "scene_action.cpp"),
        str(source_root / "src" / "web" / "web_builtins.cpp"),
        str(sysroot / "crt1-reactor.o"),
        str(sysroot / "noeh" / "libc++.a"),
        str(sysroot / "noeh" / "libc++abi.a"),
        str(sysroot / "libc.a"),
        str(sysroot / "libm.a"),
    ]
    exports = [
        "web_phys_step", "web_phys_apply", "web_phys_move", "web_phys_set_position",
        "web_phys_set_rotation", "web_phys_set_velocity", "web_phys_set_angular_velocity",
        "web_phys_has_body", "web_phys_body", "web_action_apply",
        "web_runtime_alloc", "web_runtime_free",
    ]
    args.extend(f"-Wl,--export={name}" for name in exports)
    args.extend(["-o", str(wasm_out)])
    process = subprocess.run(
        args, cwd=str(source_root), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace",
    )
    output = process.stdout.strip()
    if output:
        print(output)
    if process.returncode != 0 or not wasm_out.is_file():
        fail("WebAssembly 运行时编译失败，请查看上面的 clang 诊断")


def collect_assets(project_root: Path, staging: Path, included_scenes: list[Path]) -> dict:
    """Embed project assets so file:// packages work without a web server."""
    generated = {
        "index.html", "runtime.js", "styles.css", "project_data.js", "scripts_data.js",
        "scripts.wasm", "runtime.wasm",
    }
    text_suffixes = {".iscene", ".imaterial", ".intro", ".cpp", ".h", ".hpp", ".json",
                     ".txt", ".md", ".vert", ".frag", ".wgsl", ".glsl"}
    skipped_dirs = {"build", ".git", ".intro_build", ".web_build", "node_modules", ".vs"}
    included_scene_names = {p.relative_to(project_root.resolve()).as_posix().lower()
                            for p in included_scenes}
    assets = {}
    total = 0
    for directory, dirnames, filenames in os.walk(project_root):
        dirnames[:] = sorted(d for d in dirnames if d not in skipped_dirs)
        for filename in sorted(filenames):
            path = Path(directory) / filename
            relative = path.relative_to(project_root).as_posix()
            if relative in generated or relative.startswith("."):
                continue
            if path.suffix.lower() == ".iscene" and relative.lower() not in included_scene_names:
                continue
            try:
                size = path.stat().st_size
            except OSError:
                continue
            if size > 96 * 1024 * 1024 or total + size > 256 * 1024 * 1024:
                continue
            try:
                data = path.read_bytes()
            except OSError:
                continue
            if path.suffix.lower() in text_suffixes:
                try:
                    assets[relative] = {"text": data.decode("utf-8-sig")}
                except UnicodeDecodeError:
                    assets[relative] = {"base64": base64.b64encode(data).decode("ascii")}
            else:
                assets[relative] = {"base64": base64.b64encode(data).decode("ascii")}
            total += size
    return assets


def write_data_files(source_root: Path, staging: Path, project_root: Path,
                     project: dict, scene_path: Path, included_scenes: list[Path], wasm_out: Path,
                     runtime_wasm: Path) -> None:
    scene = read_json(scene_path)
    relative_scene = scene_path.relative_to(project_root.resolve()).as_posix()
    included_refs = [p.relative_to(project_root.resolve()).as_posix() for p in included_scenes]
    data = {
        "project": project,
        "defaultScene": relative_scene,
        "scene": scene,
        "includedScenes": included_refs,
        "assets": collect_assets(project_root, staging, included_scenes),
        "build": {
            "engine": "Intro Engine",
            "renderer": "WebGPU",
            "scriptRuntime": "WebAssembly (WASI)",
            "nativeRuntime": "WebAssembly (physics + actions)",
        },
    }
    js = "/* Generated by Intro Engine web packaging. */\n"
    js += "window.__IE_PROJECT_DATA__ = "
    js += json.dumps(data, ensure_ascii=False, separators=(",", ":"))
    js += ";\n"
    (staging / "project_data.js").write_text(js, encoding="utf-8")

    encoded = base64.b64encode(wasm_out.read_bytes()).decode("ascii")
    (staging / "scripts_data.js").write_text(
        "/* Generated by Intro Engine web packaging. */\n"
        "window.__IE_SCRIPTS_WASM_BASE64 = \"" + encoded + "\";\n",
        encoding="utf-8",
    )
    runtime_encoded = base64.b64encode(runtime_wasm.read_bytes()).decode("ascii")
    js += "window.__IE_RUNTIME_WASM_BASE64 = \"" + runtime_encoded + "\";\n"
    (staging / "project_data.js").write_text(js, encoding="utf-8")
    runtime_dir = source_root / "src" / "web" / "runtime"
    for asset in sorted(runtime_dir.iterdir()):
        if asset.is_file() and asset.suffix.lower() in {".js", ".css"}:
            shutil.copy2(asset, staging / asset.name)
    title = str(project.get("name") or staging.name)
    index = (runtime_dir / "index.html").read_text(encoding="utf-8")
    index = index.replace("__INTRO_TITLE__", html.escape(title))
    (staging / "index.html").write_text(index, encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-root", required=True)
    parser.add_argument("--project-root", required=True)
    parser.add_argument("--staging", required=True)
    parser.add_argument("--glue", required=True)
    parser.add_argument("--package-name", required=True)
    args = parser.parse_args()

    source_root = Path(args.source_root).resolve()
    project_root = Path(args.project_root).resolve()
    staging = Path(args.staging).resolve()
    glue = Path(args.glue).resolve()
    project_file = project_root / "project.intro"
    if not project_file.is_file():
        fail("项目缺少 project.intro")
    project = read_json(project_file)
    scene_path = find_default_scene(project_root, project)
    included_scenes = resolve_included_scenes(project_root, project, scene_path)
    wasm_out = staging / "scripts.wasm"
    compile_scripts(source_root, project_root, glue, wasm_out)
    runtime_wasm = staging / "runtime.wasm"
    compile_native_runtime(source_root, runtime_wasm)
    write_data_files(source_root, staging, project_root, project, scene_path,
                     included_scenes, wasm_out, runtime_wasm)
    print(
        f"[web] packaged scripts.wasm ({wasm_out.stat().st_size} bytes), "
        f"scene {scene_path.name}, entry index.html"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
