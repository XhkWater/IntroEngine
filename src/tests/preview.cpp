#include "tests/preview.h"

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
#include "parts/preview_part01.ipp"
#include "parts/preview_part02.ipp"
#include "parts/preview_part03.ipp"
#include "parts/preview_part04.ipp"
#include "parts/preview_part05.ipp"
#include "parts/preview_part06.ipp"
#include "parts/preview_part07.ipp"
#include "parts/preview_part08.ipp"
#include "parts/preview_part09.ipp"
#include "parts/preview_part10.ipp"
#include "parts/preview_part11.ipp"
#include "parts/preview_part12.ipp"
#include "parts/preview_part13.ipp"
#include "parts/preview_part14.ipp"
#include "parts/preview_part15.ipp"
#include "parts/preview_part16.ipp"
} // namespace intro
