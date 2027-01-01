#include "material/material_editor.h"

#include "render/draw.h"
#include "render/font.h"
#include "core/i18n.h"
#include "core/log.h"
#include "material/material_gpu.h"
#include "core/platform.h"
#include "scene/scene_material.h"
#include "scene/scene_texture.h"
#include "ui/text_edit.h"
#include "render/theme.h"

#include <GLFW/glfw3.h>
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <utility>

namespace intro {

#include "details/material_editor_support.inl"
#include "details/material_editor_impl.inl"
#include "details/material_editor_document.inl"
#include "details/material_editor_interaction.inl"
#include "details/material_editor_render.inl"
#include "details/material_editor_api.inl"
} // namespace intro
