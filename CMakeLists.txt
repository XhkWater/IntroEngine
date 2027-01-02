cmake_minimum_required(VERSION 3.25)

project(IntroEngine VERSION 0.1.0 LANGUAGES C CXX)

# CMake can mis-detect MSVC's localized /showIncludes prefix when the host code
# page is not UTF-8 (the compiler itself writes UTF-8). That breaks Ninja's
# header dependency tracking. Repair the known Chinese-locale mis-decoding so
# incremental builds remain reliable.
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
    if(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX MATCHES "娉|鍖|ㄦ")
        set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:  ")
        set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:  ")
    endif()
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Link the static MSVC runtime into the editor/player executable. "File ->
# Package" appends the project to a copy of this executable, so the packaged
# game must start on a clean Windows machine without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT WIN32)
    message(FATAL_ERROR "Intro Engine's start page currently targets Windows (MSVC).")
endif()

# ---------------------------------------------------------------------------
# Vulkan (shipped with the installed Vulkan SDK; VULKAN_SDK is set by it)
# ---------------------------------------------------------------------------
find_package(Vulkan REQUIRED)
message(STATUS "Vulkan SDK: ${Vulkan_INCLUDE_DIRS}")

find_program(GLSLANG_VALIDATOR
    NAMES glslangValidator glslangValidator.exe
    HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin"
)
if(NOT GLSLANG_VALIDATOR)
    message(FATAL_ERROR "glslangValidator was not found. Install the Vulkan SDK and set VULKAN_SDK.")
endif()

# ---------------------------------------------------------------------------
# Vendored third-party libraries (all inside the project directory)
# ---------------------------------------------------------------------------
set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)
set(GLFW_LIBRARY_TYPE   STATIC CACHE STRING "" FORCE)
add_subdirectory(third_party/glfw EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# Shader compilation + embedding
# ---------------------------------------------------------------------------
set(SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(SPV_DIR "${GENERATED_DIR}/spv")
set(EMBEDDED_SHADERS "${GENERATED_DIR}/ui_shaders.h")

add_custom_command(
    OUTPUT "${EMBEDDED_SHADERS}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${SPV_DIR}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui/ui.vert" -o "${SPV_DIR}/ui.vert.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui/ui_solid.frag" -o "${SPV_DIR}/ui_solid.frag.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui/ui_text.frag" -o "${SPV_DIR}/ui_text.frag.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui/ui_image.frag" -o "${SPV_DIR}/ui_image.frag.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui/ui_background.vert" -o "${SPV_DIR}/ui_background.vert.spv"
    COMMAND ${CMAKE_COMMAND}
        -DVERT=${SPV_DIR}/ui.vert.spv
        -DSOLID=${SPV_DIR}/ui_solid.frag.spv
        -DTEXT=${SPV_DIR}/ui_text.frag.spv
        -DIMAGE=${SPV_DIR}/ui_image.frag.spv
        -DBACKGROUND=${SPV_DIR}/ui_background.vert.spv
        -DOUT=${EMBEDDED_SHADERS}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv.cmake"
    DEPENDS
        "${SHADER_DIR}/ui/ui.vert"
        "${SHADER_DIR}/ui/ui_solid.frag"
        "${SHADER_DIR}/ui/ui_text.frag"
        "${SHADER_DIR}/ui/ui_image.frag"
        "${SHADER_DIR}/ui/ui_background.vert"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv.cmake"
    COMMENT "Compiling and embedding UI shaders"
    VERBATIM
)
add_custom_target(intro_shaders DEPENDS "${EMBEDDED_SHADERS}")

# GPU shadow visibility compute shader (Vulkan 1.2 SPIR-V, embedded in the exe).
set(GPU_SHADOW_SPV "${SPV_DIR}/shadow_visibility.comp.spv")
set(EMBEDDED_GPU_SHADOW "${GENERATED_DIR}/gpu_shadow_shader.h")
add_custom_command(
    OUTPUT "${EMBEDDED_GPU_SHADOW}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${SPV_DIR}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/shadow/shadow_visibility.comp" -o "${GPU_SHADOW_SPV}"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${GPU_SHADOW_SPV}
        -DARRAY_NAME=kGpuShadowSpirv
        -DOUT=${EMBEDDED_GPU_SHADOW}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    DEPENDS
        "${SHADER_DIR}/shadow/shadow_visibility.comp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    COMMENT "Compiling and embedding GPU shadow compute shader"
    VERBATIM
)
add_custom_target(intro_gpu_shaders DEPENDS "${EMBEDDED_GPU_SHADOW}")

# GPU material graph evaluator (realtime PBR preview + texture baking, embedded).
set(MATERIAL_SPV "${SPV_DIR}/material_eval.comp.spv")
set(EMBEDDED_MATERIAL "${GENERATED_DIR}/material_eval_shader.h")
add_custom_command(
    OUTPUT "${EMBEDDED_MATERIAL}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${SPV_DIR}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/material/material_eval.comp" -o "${MATERIAL_SPV}"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${MATERIAL_SPV}
        -DARRAY_NAME=kMaterialEvalSpirv
        -DOUT=${EMBEDDED_MATERIAL}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    DEPENDS
        "${SHADER_DIR}/material/material_eval.comp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    COMMENT "Compiling and embedding GPU material evaluator"
    VERBATIM
)
add_custom_target(intro_material_shaders DEPENDS "${EMBEDDED_MATERIAL}")

# GPU scene renderer for the standalone player (vertex/fragment pipeline).
set(PLAYER_SCENE_VERT_SPV "${SPV_DIR}/player_scene.vert.spv")
set(PLAYER_SCENE_FRAG_SPV "${SPV_DIR}/player_scene.frag.spv")
set(EMBEDDED_PLAYER_SCENE_VERT "${GENERATED_DIR}/player_scene_vert.h")
set(EMBEDDED_PLAYER_SCENE_FRAG "${GENERATED_DIR}/player_scene_frag.h")
set(PLAYER_SHADOW_VERT_SPV "${SPV_DIR}/player_shadow.vert.spv")
set(PLAYER_SHADOW_FRAG_SPV "${SPV_DIR}/player_shadow.frag.spv")
set(EMBEDDED_PLAYER_SHADOW_VERT "${GENERATED_DIR}/player_shadow_vert.h")
set(EMBEDDED_PLAYER_SHADOW_FRAG "${GENERATED_DIR}/player_shadow_frag.h")
add_custom_command(
    OUTPUT "${EMBEDDED_PLAYER_SCENE_VERT}" "${EMBEDDED_PLAYER_SCENE_FRAG}"
           "${EMBEDDED_PLAYER_SHADOW_VERT}" "${EMBEDDED_PLAYER_SHADOW_FRAG}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${SPV_DIR}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player/scene/player_scene.vert" -o "${PLAYER_SCENE_VERT_SPV}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player/scene/player_scene.frag" -o "${PLAYER_SCENE_FRAG_SPV}"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${PLAYER_SCENE_VERT_SPV}
        -DARRAY_NAME=kPlayerSceneVertSpirv
        -DOUT=${EMBEDDED_PLAYER_SCENE_VERT}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${PLAYER_SCENE_FRAG_SPV}
        -DARRAY_NAME=kPlayerSceneFragSpirv
        -DOUT=${EMBEDDED_PLAYER_SCENE_FRAG}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player/shadow/player_shadow.vert" -o "${PLAYER_SHADOW_VERT_SPV}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player/shadow/player_shadow.frag" -o "${PLAYER_SHADOW_FRAG_SPV}"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${PLAYER_SHADOW_VERT_SPV}
        -DARRAY_NAME=kPlayerShadowVertSpirv
        -DOUT=${EMBEDDED_PLAYER_SHADOW_VERT}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${PLAYER_SHADOW_FRAG_SPV}
        -DARRAY_NAME=kPlayerShadowFragSpirv
        -DOUT=${EMBEDDED_PLAYER_SHADOW_FRAG}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    DEPENDS
        "${SHADER_DIR}/player/scene/player_scene.vert"
        "${SHADER_DIR}/player/scene/player_scene.frag"
        "${SHADER_DIR}/player/shadow/player_shadow.vert"
        "${SHADER_DIR}/player/shadow/player_shadow.frag"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    COMMENT "Compiling and embedding the player GPU scene shaders"
    VERBATIM
)
add_custom_target(intro_player_scene DEPENDS "${EMBEDDED_PLAYER_SCENE_VERT}" "${EMBEDDED_PLAYER_SCENE_FRAG}"
    "${EMBEDDED_PLAYER_SHADOW_VERT}" "${EMBEDDED_PLAYER_SHADOW_FRAG}")

# ---------------------------------------------------------------------------
# Application
# ---------------------------------------------------------------------------
add_executable(IntroEngine WIN32
    src/app/main.cpp
    src/app/app.cpp
    src/app/app.h
    src/core/common.h
    src/core/i18n.cpp
    src/core/i18n.h
    src/core/log.cpp
    src/core/log.h
    src/core/platform.cpp
    src/core/platform.h
    src/project/project_store.cpp
    src/project/project_store.h
    src/project/project_scene_list.cpp
    src/project/project_scene_list.h
    src/render/font.cpp
    src/render/font.h
    src/render/draw.cpp
    src/render/draw.h
    src/render/ui_widgets.cpp
    src/render/ui_widgets.h
    src/ui/dialogs/file_picker.cpp
    src/ui/dialogs/file_picker.h
    src/ui/dialogs/file_picker_window.cpp
    src/ui/dialogs/file_picker_window.h
    src/editor/floating_panel_window.cpp
    src/editor/floating_panel_window.h
    src/ui/dialogs/value_settings_window.cpp
    src/ui/dialogs/value_settings_window.h
    src/render/icons.cpp
    src/render/icons.h
    src/render/theme.cpp
    src/render/theme.h
    src/ui/text_edit.cpp
    src/ui/text_edit.h
    src/core/ui_types.h
    src/ui/shortcuts.cpp
    src/ui/shortcuts.h
    src/render/vk_context.cpp
    src/render/vk_context.h
    src/render/vk_renderer.cpp
    src/render/vk_renderer.h
    src/ui/pages/start_page.cpp
    src/ui/pages/start_page.h
    src/ui/pages/editor_page.cpp
    src/ui/pages/editor_page.h
    src/ui/pages/add_page.cpp
    src/ui/pages/add_page.h
    src/ui/dialogs/add_window.cpp
    src/ui/dialogs/add_window.h
    src/ui/pages/package_page.cpp
    src/ui/pages/package_page.h
    src/ui/dialogs/package_window.cpp
    src/ui/dialogs/package_window.h
    src/project/packaging.cpp
    src/project/packaging.h
    src/plugin/intro_plugin_api.h
    src/plugin/plugin_manager.cpp
    src/plugin/plugin_manager.h
    src/editor/workspace/editor_workspace.cpp
    src/editor/workspace/editor_workspace.h
    src/editor/code/code_editor.cpp
    src/editor/code/code_editor.h
    src/editor/code/code_completion.cpp
    src/editor/code/code_completion.h
    src/editor/terminal/terminal.cpp
    src/editor/terminal/terminal.h
    src/editor/code/completion_data.inc
    src/scene/scene.cpp
    src/scene/scene.h
    src/scene/scene_action.cpp
    src/scene/scene_action.h
    src/scene/scene_ui.cpp
    src/scene/scene_texture.cpp
    src/scene/scene_texture.h
    src/scene/scene_material.cpp
    src/scene/scene_material.h
    src/editor/workspace/scene_mesh_edit.cpp
    src/scene/scene_history.cpp
    src/editor/workspace/scene_outliner.cpp
    src/editor/workspace/scene_properties.cpp
    src/render/scene_projection.h
    src/script/scripting.cpp
    src/script/scripting.h
    src/script/runtime/IE.h
    src/player/player.cpp
    src/player/player.h
    src/player/mp4_writer.cpp
    src/player/mp4_writer.h
    src/net/net_transport.cpp
    src/net/net_transport.h
    src/render/gpu/gpu_scene_renderer.cpp
    src/render/gpu/gpu_scene_renderer.h
    src/editor/editor_layout.cpp
    src/editor/editor_layout.h
    src/ui/pages/settings_page.cpp
    src/ui/pages/settings_page.h
    src/ui/dialogs/settings_window.cpp
    src/ui/dialogs/settings_window.h
    src/app/tray.cpp
    src/app/tray.h
    src/editor/editor_window.cpp
    src/editor/editor_window.h
    src/tests/preview.cpp
    src/tests/preview.h
    src/render/gpu/gpu_shadow.cpp
    src/render/gpu/gpu_shadow.h
    src/material/material_graph.cpp
    src/material/material_graph.h
    src/material/material_gpu.cpp
    src/material/material_gpu.h
    src/material/material_editor.cpp
    src/material/material_editor.h
    "${EMBEDDED_GPU_SHADOW}"
    "${EMBEDDED_MATERIAL}"
    "${EMBEDDED_SHADERS}"
    "${EMBEDDED_PLAYER_SCENE_VERT}"
    "${EMBEDDED_PLAYER_SCENE_FRAG}"
)
add_dependencies(IntroEngine intro_shaders)
add_dependencies(IntroEngine intro_gpu_shaders)
add_dependencies(IntroEngine intro_material_shaders)
add_dependencies(IntroEngine intro_player_scene)

target_include_directories(IntroEngine PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    "${GENERATED_DIR}"
)

target_compile_definitions(IntroEngine PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
    GLFW_INCLUDE_NONE
    INTRO_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_options(IntroEngine PRIVATE /utf-8 /W3 /permissive-)

# The editor viewport and the comprehensive self-test use large Debug stack
# frames. Reserve enough stack that unoptimised Debug builds do not hit the
# 1 MB default during rendering / self-test. The extra reserve is only
# committed on demand, so Release behaviour is unchanged in practice.
target_link_options(IntroEngine PRIVATE /STACK:8388608)

target_link_libraries(IntroEngine PRIVATE
    glfw
    Vulkan::Vulkan
    dwmapi
    shell32
    ole32
    uuid
    shlwapi
    comctl32
    imm32
    windowscodecs
    winmm
    ws2_32
    mfplat
    mfreadwrite
    mfuuid
)

set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_DPI_AWARE "PerMonitor")
