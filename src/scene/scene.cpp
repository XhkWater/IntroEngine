#include "scene/scene.h"
#include "scene/scene_material.h"
#include "script/scripting.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

namespace intro {
#include "parts/scene_part01.ipp"
#include "parts/scene_part02.ipp"
#include "parts/scene_part03.ipp"
} // namespace intro
