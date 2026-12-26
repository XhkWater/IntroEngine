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
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui.vert" -o "${SPV_DIR}/ui.vert.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui_solid.frag" -o "${SPV_DIR}/ui_solid.frag.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui_text.frag" -o "${SPV_DIR}/ui_text.frag.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui_image.frag" -o "${SPV_DIR}/ui_image.frag.spv"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/ui_background.vert" -o "${SPV_DIR}/ui_background.vert.spv"
    COMMAND ${CMAKE_COMMAND}
        -DVERT=${SPV_DIR}/ui.vert.spv
        -DSOLID=${SPV_DIR}/ui_solid.frag.spv
        -DTEXT=${SPV_DIR}/ui_text.frag.spv
        -DIMAGE=${SPV_DIR}/ui_image.frag.spv
        -DBACKGROUND=${SPV_DIR}/ui_background.vert.spv
        -DOUT=${EMBEDDED_SHADERS}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv.cmake"
    DEPENDS
        "${SHADER_DIR}/ui.vert"
        "${SHADER_DIR}/ui_solid.frag"
        "${SHADER_DIR}/ui_text.frag"
        "${SHADER_DIR}/ui_image.frag"
        "${SHADER_DIR}/ui_background.vert"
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
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/shadow_visibility.comp" -o "${GPU_SHADOW_SPV}"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${GPU_SHADOW_SPV}
        -DARRAY_NAME=kGpuShadowSpirv
        -DOUT=${EMBEDDED_GPU_SHADOW}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    DEPENDS
        "${SHADER_DIR}/shadow_visibility.comp"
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
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/material_eval.comp" -o "${MATERIAL_SPV}"
    COMMAND ${CMAKE_COMMAND}
        -DIN=${MATERIAL_SPV}
        -DARRAY_NAME=kMaterialEvalSpirv
        -DOUT=${EMBEDDED_MATERIAL}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spv_single.cmake"
    DEPENDS
        "${SHADER_DIR}/material_eval.comp"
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
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player_scene.vert" -o "${PLAYER_SCENE_VERT_SPV}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player_scene.frag" -o "${PLAYER_SCENE_FRAG_SPV}"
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
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player_shadow.vert" -o "${PLAYER_SHADOW_VERT_SPV}"
    COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 "${SHADER_DIR}/player_shadow.frag" -o "${PLAYER_SHADOW_FRAG_SPV}"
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
        "${SHADER_DIR}/player_scene.vert"
        "${SHADER_DIR}/player_scene.frag"
        "${SHADER_DIR}/player_shadow.vert"
        "${SHADER_DIR}/player_shadow.frag"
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
    src/main.cpp
    src/app.cpp
    src/app.h
    src/common.h
    src/log.cpp
    src/log.h
    src/platform.cpp
    src/platform.h
    src/project_store.cpp
    src/project_store.h
    src/font.cpp
    src/font.h
    src/draw.cpp
    src/draw.h
    src/file_picker.cpp
    src/file_picker.h
    src/file_picker_window.cpp
    src/file_picker_window.h
    src/value_settings_window.cpp
    src/value_settings_window.h
    src/icons.cpp
    src/icons.h
    src/theme.cpp
    src/theme.h
    src/text_edit.cpp
    src/text_edit.h
    src/ui_types.h
    src/shortcuts.cpp
    src/shortcuts.h
    src/vk_context.cpp
    src/vk_context.h
    src/vk_renderer.cpp
    src/vk_renderer.h
    src/start_page.cpp
    src/start_page.h
    src/editor_page.cpp
    src/editor_page.h
    src/add_page.cpp
    src/add_page.h
    src/add_window.cpp
    src/add_window.h
    src/package_page.cpp
    src/package_page.h
    src/package_window.cpp
    src/package_window.h
    src/packaging.cpp
    src/packaging.h
    src/editor_workspace.cpp
    src/editor_workspace.h
    src/code_editor.cpp
    src/code_editor.h
    src/code_completion.cpp
    src/code_completion.h
    src/completion_data.inc
    src/scene.cpp
    src/scene.h
    src/scene_texture.cpp
    src/scene_texture.h
    src/scene_material.cpp
    src/scene_material.h
    src/scene_mesh_edit.cpp
    src/scene_history.cpp
    src/scene_outliner.cpp
    src/scene_properties.cpp
    src/scene_projection.h
    src/scripting.cpp
    src/scripting.h
    src/runtime/IE.h
    src/player.cpp
    src/player.h
    src/gpu_scene_renderer.cpp
    src/gpu_scene_renderer.h
    src/editor_layout.cpp
    src/editor_layout.h
    src/settings_page.cpp
    src/settings_page.h
    src/settings_window.cpp
    src/settings_window.h
    src/tray.cpp
    src/tray.h
    src/editor_window.cpp
    src/editor_window.h
    src/preview.cpp
    src/preview.h
    src/gpu_shadow.cpp
    src/gpu_shadow.h
    src/material_graph.cpp
    src/material_graph.h
    src/material_gpu.cpp
    src/material_gpu.h
    src/material_editor.cpp
    src/material_editor.h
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
)

set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_DPI_AWARE "PerMonitor")
