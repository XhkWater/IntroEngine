#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace intro {

class SceneDocument;

// Per-segment interpolation used by the action editor's function-curve editor
// and by runtime action playback. The values mirror Blender's keyframe
// interpolation choices; Custom evaluates the user's f(t) equation with t in
// [0, 1].
enum class SceneActionInterpolation {
    Linear = 0,
    Constant,
    Bezier,
    Sine,
    Quad,
    Cubic,
    Quart,
    Quint,
    Expo,
    Circ,
    Back,
    Bounce,
    Elastic,
    Custom,
};

constexpr int kSceneActionFps = 24;
constexpr int kSceneActionChannelCount = 9;
constexpr int kSceneActionMaxFps = 240;
constexpr float kSceneActionMaxFrame = 120.0f;

// One transform-channel keyframe in the action editor's timeline. The nine
// channels of an object are position XYZ (0..2), rotation XYZ in degrees
// (3..5) and scale XYZ (6..8), followed by three local Euler rotation channels
// per bone of that object.
struct SceneActionKeyframe {
    int frame = 0;
    float value = 0.0f;
    SceneActionInterpolation interpolation = SceneActionInterpolation::Linear;
    // 0 = automatic, 1 = ease in, 2 = ease out, 3 = ease in-out.
    int easing = 0;
    std::string equation;
};

// One named action clip. Classes are stored on the scene document so they are
// serialized with the scene and are available to the player's script API.
struct SceneActionClip {
    std::string name;
    int fps = kSceneActionFps;
    int endFrame = 120;
    std::map<int, std::vector<std::vector<SceneActionKeyframe>>> tracks;
};

// Serialized interpolation identifiers (lower-case enum names).
const char* SceneActionInterpolationName(SceneActionInterpolation interpolation);
bool SceneActionParseInterpolation(const std::string& name,
                                   SceneActionInterpolation& out);

// Function-curve helpers shared by the editor and runtime playback.
bool SceneActionIsEasingCurve(SceneActionInterpolation interpolation);
bool SceneActionEvaluateEquation(const std::string& equation, double t, double& out);
bool SceneActionEquationValid(const std::string& equation);
double SceneActionCurveFactor(double t, SceneActionInterpolation interpolation, int easing,
                              const std::string& equation);

// Number of channels stored for an object with `boneCount` bones.
int SceneActionChannelCountForBones(size_t boneCount);

// Samples one sorted channel at a (possibly fractional) frame. Leaves `out`
// untouched and returns false when the channel has no keyframes.
bool SceneActionSampleChannel(const std::vector<SceneActionKeyframe>& keys, double frame,
                              float& out);

// Samples `clip` at `frame` onto the listed objects, writing transform
// position / rotation / scale and every bone's local rotation into `doc`.
// Objects without a track or channels without keyframes are left untouched.
// Returns true when at least one value changed.
bool SceneActionApplyToObjects(SceneDocument& doc, const SceneActionClip& clip,
                               double frame, const std::vector<int>& targetObjectIds);

} // namespace intro
