#include "render/gpu/gpu_scene_renderer.h"
#include "core/i18n.h"

#include "core/log.h"
#include "core/platform.h"
#include "player_scene_frag.h"
#include "player_scene_vert.h"
#include "player_shadow_frag.h"
#include "player_shadow_vert.h"
#include "scene/scene.h"
#include "scene/scene_material.h"
#include "scene/scene_texture.h"
#include "render/vk_context.h"

#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>
#include <vector>

namespace intro {

#include "details/gpu_scene_renderer_support.inl"
#include "details/gpu_scene_renderer_pipelines.inl"
#include "details/gpu_scene_renderer_lighting.inl"
#include "details/gpu_scene_renderer_resources.inl"
#include "details/gpu_scene_renderer_frame.inl"
} // namespace intro
