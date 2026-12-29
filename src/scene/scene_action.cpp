#include "scene/scene_action.h"

#include "scene/scene.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace intro {
namespace {

class SceneActionEquationParser {
public:
    SceneActionEquationParser(const std::string& text, double t)
        : text_(text), t_(t) {}

    bool Parse(double& result) {
        SkipSpaces();
        if (pos_ >= text_.size()) {
            return false;
        }
        const double value = ParseExpression();
        SkipSpaces();
        if (!ok_ || pos_ != text_.size() || !std::isfinite(value)) {
            return false;
        }
        result = value;
        return true;
    }

private:
    const std::string& text_;
    double t_ = 0.0;
    size_t pos_ = 0;
    bool ok_ = true;

    void SkipSpaces() {
        while (pos_ < text_.size() &&
               (text_[pos_] == ' ' || text_[pos_] == '\t' ||
                text_[pos_] == '\r' || text_[pos_] == '\n')) {
            ++pos_;
        }
    }

    bool Match(char c) {
        SkipSpaces();
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    double ParseExpression() {
        double value = ParseTerm();
        while (ok_) {
            if (Match('+')) {
                value += ParseTerm();
            } else if (Match('-')) {
                value -= ParseTerm();
            } else {
                break;
            }
        }
        return value;
    }

    double ParseTerm() {
        double value = ParseUnary();
        while (ok_) {
            if (Match('*')) {
                value *= ParseUnary();
            } else if (Match('/')) {
                const double divisor = ParseUnary();
                if (std::fabs(divisor) < 1.0e-12) {
                    ok_ = false;
                    return 0.0;
                }
                value /= divisor;
            } else {
                break;
            }
        }
        return value;
    }

    double ParsePower() {
        double value = ParsePrimary();
        if (Match('^')) {
            // Exponentiation binds tighter than unary minus and is
            // right-associative: -2^2 == -(2^2), 2^3^2 == 2^(3^2).
            const double exponent = ParseUnary();
            value = std::pow(value, exponent);
            if (!std::isfinite(value)) {
                ok_ = false;
                return 0.0;
            }
        }
        return value;
    }

    double ParseUnary() {
        if (Match('+')) {
            return ParseUnary();
        }
        if (Match('-')) {
            return -ParseUnary();
        }
        return ParsePower();
    }

    double ParsePrimary() {
        SkipSpaces();
        if (pos_ >= text_.size()) {
            ok_ = false;
            return 0.0;
        }
        if (Match('(')) {
            const double value = ParseExpression();
            if (!Match(')')) {
                ok_ = false;
            }
            return value;
        }
        const char c = text_[pos_];
        if ((c >= '0' && c <= '9') || c == '.') {
            const char* begin = text_.c_str() + pos_;
            char* end = nullptr;
            const double value = std::strtod(begin, &end);
            if (end == begin || !std::isfinite(value)) {
                ok_ = false;
                return 0.0;
            }
            pos_ = static_cast<size_t>(end - text_.c_str());
            return value;
        }
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
            const size_t start = pos_;
            while (pos_ < text_.size()) {
                const char ch = text_[pos_];
                if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                      (ch >= '0' && ch <= '9') || ch == '_')) {
                    break;
                }
                ++pos_;
            }
            std::string name = text_.substr(start, pos_ - start);
            for (char& ch : name) {
                if (ch >= 'A' && ch <= 'Z') {
                    ch = static_cast<char>(ch - 'A' + 'a');
                }
            }
            if (name == "t" || name == "x") {
                return t_;
            }
            if (name == "pi") {
                return 3.14159265358979323846;
            }
            if (name == "e") {
                return 2.71828182845904523536;
            }
            if (name == "tau") {
                return 6.28318530717958647692;
            }
            if (!Match('(')) {
                ok_ = false;
                return 0.0;
            }
            std::vector<double> args;
            if (!Match(')')) {
                for (;;) {
                    args.push_back(ParseExpression());
                    if (!ok_) {
                        return 0.0;
                    }
                    if (Match(')')) {
                        break;
                    }
                    if (!Match(',')) {
                        ok_ = false;
                        return 0.0;
                    }
                }
            }
            return ApplyFunction(name, args);
        }
        ok_ = false;
        return 0.0;
    }

    double ApplyFunction(const std::string& name, const std::vector<double>& args) {
        const auto need = [&](size_t count) {
            if (args.size() != count) {
                ok_ = false;
                return false;
            }
            return true;
        };
        if (name == "sin") return need(1) ? std::sin(args[0]) : 0.0;
        if (name == "cos") return need(1) ? std::cos(args[0]) : 0.0;
        if (name == "tan") return need(1) ? std::tan(args[0]) : 0.0;
        if (name == "asin") return need(1) ? std::asin(args[0]) : 0.0;
        if (name == "acos") return need(1) ? std::acos(args[0]) : 0.0;
        if (name == "atan") return need(1) ? std::atan(args[0]) : 0.0;
        if (name == "sqrt") return need(1) ? std::sqrt(std::max(0.0, args[0])) : 0.0;
        if (name == "abs") return need(1) ? std::fabs(args[0]) : 0.0;
        if (name == "exp") return need(1) ? std::exp(args[0]) : 0.0;
        if (name == "log" || name == "ln")
            return need(1) && args[0] > 0.0 ? std::log(args[0]) : (ok_ = false, 0.0);
        if (name == "log10")
            return need(1) && args[0] > 0.0 ? std::log10(args[0]) : (ok_ = false, 0.0);
        if (name == "floor") return need(1) ? std::floor(args[0]) : 0.0;
        if (name == "ceil") return need(1) ? std::ceil(args[0]) : 0.0;
        if (name == "round") return need(1) ? std::round(args[0]) : 0.0;
        if (name == "sign") return need(1) ? (args[0] > 0.0 ? 1.0 : (args[0] < 0.0 ? -1.0 : 0.0)) : 0.0;
        if (name == "min") {
            if (args.size() < 2) {
                ok_ = false;
                return 0.0;
            }
            return *std::min_element(args.begin(), args.end());
        }
        if (name == "max") {
            if (args.size() < 2) {
                ok_ = false;
                return 0.0;
            }
            return *std::max_element(args.begin(), args.end());
        }
        if (name == "pow") return need(2) ? std::pow(args[0], args[1]) : 0.0;
        if (name == "clamp") return need(3) ? std::clamp(args[0], args[1], args[2]) : 0.0;
        if (name == "smoothstep") {
            if (need(3)) {
                const double span = args[2] - args[1];
                if (std::fabs(span) < 1.0e-12) {
                    return args[0] >= args[2] ? 1.0 : 0.0;
                }
                const double t = std::clamp((args[0] - args[1]) / span, 0.0, 1.0);
                return t * t * (3.0 - 2.0 * t);
            }
            return 0.0;
        }
        ok_ = false;
        return 0.0;
    }
};

double SceneActionEaseIn(SceneActionInterpolation curve, double t) {
    t = std::clamp(t, 0.0, 1.0);
    constexpr double kPi = 3.14159265358979323846;
    switch (curve) {
    case SceneActionInterpolation::Sine:
        return 1.0 - std::cos(t * kPi * 0.5);
    case SceneActionInterpolation::Quad:
        return t * t;
    case SceneActionInterpolation::Cubic:
        return t * t * t;
    case SceneActionInterpolation::Quart:
        return t * t * t * t;
    case SceneActionInterpolation::Quint:
        return t * t * t * t * t;
    case SceneActionInterpolation::Expo:
        return t <= 0.0 ? 0.0 : std::pow(2.0, 10.0 * t - 10.0);
    case SceneActionInterpolation::Circ:
        return 1.0 - std::sqrt(std::max(0.0, 1.0 - t * t));
    case SceneActionInterpolation::Back: {
        constexpr double c1 = 1.70158;
        constexpr double c3 = c1 + 1.0;
        return c3 * t * t * t - c1 * t * t;
    }
    case SceneActionInterpolation::Bounce: {
        const auto bounceOut = [](double x) {
            constexpr double n1 = 7.5625;
            constexpr double d1 = 2.75;
            if (x < 1.0 / d1) {
                return n1 * x * x;
            }
            if (x < 2.0 / d1) {
                x -= 1.5 / d1;
                return n1 * x * x + 0.75;
            }
            if (x < 2.5 / d1) {
                x -= 2.25 / d1;
                return n1 * x * x + 0.9375;
            }
            x -= 2.625 / d1;
            return n1 * x * x + 0.984375;
        };
        return 1.0 - bounceOut(1.0 - t);
    }
    case SceneActionInterpolation::Elastic: {
        if (t <= 0.0) return 0.0;
        if (t >= 1.0) return 1.0;
        constexpr double c4 = (2.0 * kPi) / 3.0;
        return -std::pow(2.0, 10.0 * t - 10.0) *
               std::sin((t * 10.0 - 10.75) * c4);
    }
    default:
        return t;
    }
}

} // namespace

const char* SceneActionInterpolationName(SceneActionInterpolation interpolation) {
    switch (interpolation) {
    case SceneActionInterpolation::Linear: return "linear";
    case SceneActionInterpolation::Constant: return "constant";
    case SceneActionInterpolation::Bezier: return "bezier";
    case SceneActionInterpolation::Sine: return "sine";
    case SceneActionInterpolation::Quad: return "quad";
    case SceneActionInterpolation::Cubic: return "cubic";
    case SceneActionInterpolation::Quart: return "quart";
    case SceneActionInterpolation::Quint: return "quint";
    case SceneActionInterpolation::Expo: return "expo";
    case SceneActionInterpolation::Circ: return "circ";
    case SceneActionInterpolation::Back: return "back";
    case SceneActionInterpolation::Bounce: return "bounce";
    case SceneActionInterpolation::Elastic: return "elastic";
    case SceneActionInterpolation::Custom: return "custom";
    }
    return "linear";
}

bool SceneActionParseInterpolation(const std::string& name,
                                   SceneActionInterpolation& out) {
    std::string lower;
    lower.reserve(name.size());
    for (unsigned char c : name) {
        lower.push_back(static_cast<char>(std::tolower(c)));
    }
    static const struct {
        const char* name;
        SceneActionInterpolation interpolation;
    } names[] = {
        {"linear", SceneActionInterpolation::Linear},
        {"constant", SceneActionInterpolation::Constant},
        {"bezier", SceneActionInterpolation::Bezier},
        {"sine", SceneActionInterpolation::Sine},
        {"quad", SceneActionInterpolation::Quad},
        {"cubic", SceneActionInterpolation::Cubic},
        {"quart", SceneActionInterpolation::Quart},
        {"quint", SceneActionInterpolation::Quint},
        {"expo", SceneActionInterpolation::Expo},
        {"circ", SceneActionInterpolation::Circ},
        {"back", SceneActionInterpolation::Back},
        {"bounce", SceneActionInterpolation::Bounce},
        {"elastic", SceneActionInterpolation::Elastic},
        {"custom", SceneActionInterpolation::Custom},
    };
    for (const auto& entry : names) {
        if (lower == entry.name) {
            out = entry.interpolation;
            return true;
        }
    }
    return false;
}

bool SceneActionIsEasingCurve(SceneActionInterpolation interpolation) {
    switch (interpolation) {
    case SceneActionInterpolation::Sine:
    case SceneActionInterpolation::Quad:
    case SceneActionInterpolation::Cubic:
    case SceneActionInterpolation::Quart:
    case SceneActionInterpolation::Quint:
    case SceneActionInterpolation::Expo:
    case SceneActionInterpolation::Circ:
    case SceneActionInterpolation::Back:
    case SceneActionInterpolation::Bounce:
    case SceneActionInterpolation::Elastic:
        return true;
    default:
        return false;
    }
}

bool SceneActionEvaluateEquation(const std::string& equation, double t, double& out) {
    SceneActionEquationParser parser(equation, t);
    return parser.Parse(out);
}

bool SceneActionEquationValid(const std::string& equation) {
    // Interior samples are required; endpoints may legitimately use functions
    // such as log(t) only defined on (0, 1]. Sampling falls back to linear at
    // an undefined endpoint.
    const double samples[] = {0.25, 0.5, 0.75};
    for (double t : samples) {
        double value = 0.0;
        if (!SceneActionEvaluateEquation(equation, t, value)) {
            return false;
        }
    }
    return true;
}

double SceneActionCurveFactor(double t, SceneActionInterpolation interpolation, int easing,
                              const std::string& equation) {
    t = std::clamp(t, 0.0, 1.0);
    switch (interpolation) {
    case SceneActionInterpolation::Constant:
        return 0.0;
    case SceneActionInterpolation::Linear:
        return t;
    case SceneActionInterpolation::Bezier:
        return t * t * (3.0 - 2.0 * t);
    case SceneActionInterpolation::Custom: {
        double value = t;
        if (SceneActionEvaluateEquation(equation, t, value) && std::isfinite(value)) {
            return value;
        }
        return t;
    }
    default:
        break;
    }
    // 0 = automatic (smooth in-out), 1 = ease in, 2 = ease out, 3 = ease in-out.
    if (easing == 1) {
        return SceneActionEaseIn(interpolation, t);
    }
    if (easing == 2) {
        return 1.0 - SceneActionEaseIn(interpolation, 1.0 - t);
    }
    if (t < 0.5) {
        return SceneActionEaseIn(interpolation, t * 2.0) * 0.5;
    }
    return 1.0 - SceneActionEaseIn(interpolation, (1.0 - t) * 2.0) * 0.5;
}

int SceneActionChannelCountForBones(size_t boneCount) {
    return kSceneActionChannelCount + static_cast<int>(boneCount) * 3;
}

bool SceneActionSampleChannel(const std::vector<SceneActionKeyframe>& keys, double frame,
                              float& out) {
    if (keys.empty()) {
        return false;
    }
    if (frame <= static_cast<double>(keys.front().frame)) {
        out = keys.front().value;
        return true;
    }
    if (frame >= static_cast<double>(keys.back().frame)) {
        out = keys.back().value;
        return true;
    }
    for (size_t i = 1; i < keys.size(); ++i) {
        if (frame <= static_cast<double>(keys[i].frame)) {
            const SceneActionKeyframe& a = keys[i - 1];
            const SceneActionKeyframe& b = keys[i];
            const float span = static_cast<float>(b.frame - a.frame);
            const double linearT =
                span > 0.0f
                    ? (frame - static_cast<double>(a.frame)) / static_cast<double>(span)
                    : 0.0;
            const double factor =
                SceneActionCurveFactor(linearT, a.interpolation, a.easing, a.equation);
            if (!std::isfinite(factor)) {
                out = a.value + (b.value - a.value) * static_cast<float>(linearT);
            } else {
                out = a.value + (b.value - a.value) * static_cast<float>(factor);
            }
            return true;
        }
    }
    out = keys.back().value;
    return true;
}

bool SceneActionApplyToObjects(SceneDocument& doc, const SceneActionClip& clip,
                               double frame, const std::vector<int>& targetObjectIds) {
    if (!std::isfinite(frame)) {
        return false;
    }
    bool changed = false;
    for (int objectId : targetObjectIds) {
        const auto entry = clip.tracks.find(objectId);
        if (entry == clip.tracks.end()) {
            continue;
        }
        SceneObject* object = doc.FindObject(objectId);
        if (object == nullptr) {
            continue;
        }
        const int channelCount =
            std::min(SceneActionChannelCountForBones(object->bones.size()),
                     static_cast<int>(entry->second.size()));
        const auto sampleApply = [&](int channel, float& out) {
            if (channel < 0 || channel >= channelCount) {
                return false;
            }
            if (!SceneActionSampleChannel(entry->second[static_cast<size_t>(channel)],
                                          frame, out)) {
                return false;
            }
            if (out != out) {
                return false;
            }
            return true;
        };
        const auto applyVector = [&](int base, Vec3& vector) {
            float* components[3] = {&vector.x, &vector.y, &vector.z};
            for (int i = 0; i < 3; ++i) {
                float value = 0.0f;
                if (!sampleApply(base + i, value)) {
                    continue;
                }
                if (*components[i] != value) {
                    *components[i] = value;
                    changed = true;
                }
            }
        };
        applyVector(0, object->transform.position);
        applyVector(3, object->transform.rotation);
        applyVector(6, object->transform.scale);
        for (size_t b = 0; b < object->bones.size(); ++b) {
            applyVector(kSceneActionChannelCount + static_cast<int>(b) * 3,
                        object->bones[b].rotation);
        }
    }
    return changed;
}

} // namespace intro
