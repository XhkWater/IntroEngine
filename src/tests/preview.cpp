#include "tests/preview.h"
#include "player/player.h"

#include "ui/pages/add_page.h"
#include "ui/dialogs/add_window.h"
#include "core/common.h"
#include "render/draw.h"
#include "editor/editor_layout.h"
#include "ui/pages/editor_page.h"
#include "editor/workspace/editor_workspace.h"
#include "editor/editor_window.h"
#include "ui/dialogs/file_picker.h"
#include "render/font.h"
#include "render/gpu/gpu_shadow.h"
#include "core/log.h"
#include "material/material_editor.h"
#include "material/material_gpu.h"
#include "material/material_graph.h"
#include "ui/pages/package_page.h"
#include "ui/dialogs/package_window.h"
#include "project/packaging.h"
#include "core/platform.h"
#include "project/project_store.h"
#include "scene/scene_material.h"
#include "scene/scene_texture.h"
#include "ui/pages/settings_page.h"
#include "ui/dialogs/settings_window.h"
#include "ui/shortcuts.h"
#include "ui/pages/start_page.h"
#include "render/theme.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"
#include "physics/physics_world.h"

#include <GLFW/glfw3.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <atomic>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <shellapi.h>
#include <shlobj.h>

namespace intro {

#include "details/preview_fixtures.inl"
#include "details/preview_gallery_editor.inl"
#include "details/preview_gallery_dialogs.inl"
#include "details/preview_gallery_high_dpi.inl"
#include "details/editor_window_smoke.inl"
#include "details/self_test_unbound_scene_drop.inl"
#include "details/self_test_grid_render_distance.inl"
#include "details/self_test_grid_occlusion.inl"
#include "details/self_test_store_isolation.inl"
#include "details/self_test_camera_preview.inl"
#include "details/self_test_core.inl"
#include "details/self_test_scripting.inl"
#include "details/self_test_physics.inl"
#include "details/self_test_file_workflow.inl"
#include "details/self_test_navigation_lighting.inl"
#include "details/self_test_outliner.inl"
#include "details/self_test_join.inl"
#include "details/self_test_editor_preferences.inl"
#include "details/self_test_components.inl"
#include "details/self_test_ui.inl"
#include "details/self_test_shapes_edit_mode.inl"
#include "details/self_test_material_mode.inl"
#include "details/self_test_uv_materials.inl"
#include "details/self_test_mesh_rendering.inl"
#include "details/self_test_extrude.inl"
#include "details/self_test_subdivide.inl"
#include "details/self_test_knife_tools.inl"
#include "details/self_test_editor_view_modes.inl"
#include "details/self_test_flat_primitives.inl"
#include "details/self_test_skeleton.inl"
#include "details/self_test_scene_action.inl"
#include "details/self_test_projection_cut.inl"
#include "details/self_test_inward_extrude.inl"
#include "details/self_test_uv_assignment.inl"
#include "details/self_test_material_graph.inl"
#include "details/self_test_material_files.inl"
#include "details/self_test_material_editing.inl"
#include "details/self_test_material_gpu.inl"
#include "details/self_test_camera.inl"
#include "details/self_test_solid_shading.inl"
#include "details/self_test_auto_smooth.inl"
#include "details/self_test_code_editor.inl"
#include "details/self_test_appearance.inl"
#include "details/self_test_packaging.inl"
} // namespace intro
