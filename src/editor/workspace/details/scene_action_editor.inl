// Blender-style action editor docked below the scene editor.  It edits
// per-object transform keyframes (9 channels: position / rotation / scale
// XYZ) at a per-action fps (default 24), with a draggable top edge, a slim collapsed bar and a
// play / pause + insert-keyframe header.  All state is transient per panel;
// keyframes are not serialized into the scene file.
namespace {

constexpr int kSceneActionFps = 24;
constexpr int kSceneActionChannelCount = 9;
constexpr float kSceneActionMaxFrame = 120.0f;

struct SceneActionLayoutRects {
    Rect dock{};
    Rect header{};
    Rect actionButton{};
    Rect playButton{};
    Rect keyButton{};
    Rect newButton{};
    Rect renameButton{};
    Rect deleteButton{};
    Rect fpsValue{};
    Rect endValue{};
    Rect list{};
    Rect timeline{};
    Rect ruler{};
    Rect objectRow{};
    std::vector<Rect> channelRows;
    float rowHeight = 0.0f;
    bool collapsed = false;
    bool valid = false;
};

SceneActionLayoutRects ComputeSceneActionLayout(const Rect& dock, float s, bool collapsed,
                                                int boneCount = 0) {
    SceneActionLayoutRects r{};
    r.dock = dock;
    r.collapsed = collapsed;
    if (dock.w <= s * 8.0f || dock.h <= s * 4.0f) {
        return r;
    }
    r.valid = true;
    r.header = {dock.x, dock.y, dock.w, collapsed ? dock.h : std::min(s * 28.0f, dock.h)};
    const float btnH = std::min(s * 20.0f, std::max(s * 14.0f, r.header.h - s * 6.0f));
    const float btnY = r.header.y + (r.header.h - btnH) * 0.5f;
    const float gap = s * 5.0f;
    const float scaleW = std::min(1.0f, std::max(0.55f, r.header.w / (s * 540.0f)));
    const float keyW = s * 66.0f * scaleW;
    const float playW = s * 46.0f * scaleW;
    const float delW = s * 42.0f * scaleW;
    const float renW = s * 42.0f * scaleW;
    const float newW = s * 40.0f * scaleW;
    float right = r.header.right() - s * 8.0f;
    r.keyButton = {right - keyW, btnY, keyW, btnH};
    right = r.keyButton.x - gap;
    r.playButton = {right - playW, btnY, playW, btnH};
    right = r.playButton.x - gap;
    r.deleteButton = {right - delW, btnY, delW, btnH};
    right = r.deleteButton.x - gap;
    r.renameButton = {right - renW, btnY, renW, btnH};
    right = r.renameButton.x - gap;
    r.newButton = {right - newW, btnY, newW, btnH};
    right = r.newButton.x - gap;
    const float fpsValW = s * 62.0f * scaleW;
    r.fpsValue = {right - fpsValW, btnY, fpsValW, btnH};
    right = r.fpsValue.x - gap;
    const float endValW = s * 62.0f * scaleW;
    r.endValue = {right - endValW, btnY, endValW, btnH};
    right = r.endValue.x - gap;
    const float actionW = std::min(s * 150.0f, std::max(s * 56.0f, right - (dock.x + s * 96.0f)));
    r.actionButton = {right - actionW, btnY, actionW, btnH};
    if (collapsed) {
        return r;
    }
    const float bodyTop = r.header.bottom();
    const float bodyH = std::max(0.0f, dock.bottom() - bodyTop);
    if (bodyH <= 1.0f) {
        return r;
    }
    const float listW = std::min(s * 170.0f, std::max(s * 96.0f, dock.w * 0.24f));
    r.list = {dock.x, bodyTop, std::min(listW, dock.w), bodyH};
    r.timeline = {r.list.right(), bodyTop, std::max(0.0f, dock.w - r.list.w), bodyH};
    const int channelCount = kSceneActionChannelCount + std::max(0, boneCount) * 3;
    const int totalRows = 1 + channelCount;
    r.rowHeight = std::max(1.0f, std::min(s * 22.0f, bodyH / static_cast<float>(totalRows)));
    r.objectRow = {r.list.x, bodyTop, r.list.w, r.rowHeight};
    r.channelRows.resize(static_cast<size_t>(channelCount));
    for (int i = 0; i < channelCount; ++i) {
        r.channelRows[static_cast<size_t>(i)] = {
            r.list.x, bodyTop + r.rowHeight * static_cast<float>(i + 1), r.list.w, r.rowHeight};
    }
    const float rulerH = std::min(s * 18.0f, r.timeline.h);
    r.ruler = {r.timeline.x, r.timeline.y, r.timeline.w, rulerH};
    return r;
}

constexpr int kSceneActionDropdownMaxItems = 10;

template <typename ActionState>
int SceneActionDropdownFirstIndex(const ActionState& action) {
    const int count = static_cast<int>(action.actions.size());
    const int maxFirst = std::max(0, count - kSceneActionDropdownMaxItems);
    int first = std::clamp(action.actionDropdownFirst, 0, maxFirst);
    if (action.currentAction >= 0 &&
        action.currentAction < first) {
        first = action.currentAction;
    } else if (action.currentAction >= first + kSceneActionDropdownMaxItems) {
        first = action.currentAction - kSceneActionDropdownMaxItems + 1;
    }
    return std::clamp(first, 0, maxFirst);
}

template <typename LayoutRects>
Rect SceneActionDropdownItemRect(const LayoutRects& layout, float s, int visibleIndex) {
    const float rowH = s * 24.0f;
    return {layout.actionButton.x, layout.actionButton.bottom() + s * 2.0f +
                                       rowH * static_cast<float>(visibleIndex),
            std::max(layout.actionButton.w, s * 150.0f), rowH};
}

template <typename LayoutRects>
Rect SceneActionDropdownPanelRect(const LayoutRects& layout, float s, int itemCount) {
    const float pad = s * 3.0f;
    if (itemCount <= 0) {
        return {};
    }
    const Rect first = SceneActionDropdownItemRect(layout, s, 0);
    const float rowH = s * 24.0f;
    return {first.x, first.y - pad, first.w,
            rowH * static_cast<float>(itemCount) + pad * 2.0f};
}

struct SceneActionCurvePresetInfo {
    const char* label;
    SceneActionInterpolation interpolation;
};

constexpr int kSceneActionCurvePresetColumns = 7;
constexpr int kSceneActionCurvePresetCount = 14;
constexpr int kSceneActionEasingCount = 4;

const SceneActionCurvePresetInfo kSceneActionCurvePresets[kSceneActionCurvePresetCount] = {
    {"线性", SceneActionInterpolation::Linear},
    {"常量", SceneActionInterpolation::Constant},
    {"贝塞尔", SceneActionInterpolation::Bezier},
    {"正弦", SceneActionInterpolation::Sine},
    {"二次", SceneActionInterpolation::Quad},
    {"三次", SceneActionInterpolation::Cubic},
    {"四次", SceneActionInterpolation::Quart},
    {"五次", SceneActionInterpolation::Quint},
    {"指数", SceneActionInterpolation::Expo},
    {"圆形", SceneActionInterpolation::Circ},
    {"回弹", SceneActionInterpolation::Back},
    {"弹跳", SceneActionInterpolation::Bounce},
    {"弹性", SceneActionInterpolation::Elastic},
    {"自定义", SceneActionInterpolation::Custom},
};

const char* const kSceneActionEasingLabels[kSceneActionEasingCount] = {
    "自动", "缓入", "缓出", "缓入缓出",
};

struct SceneActionCurveLayoutRects {
    Rect panel{};
    Rect title{};
    Rect subtitle{};
    Rect closeButton{};
    Rect presets[kSceneActionCurvePresetCount]{};
    Rect easingButtons[kSceneActionEasingCount]{};
    Rect equationLabel{};
    Rect equationField{};
    Rect applyButton{};
    Rect error{};
};

SceneActionCurveLayoutRects ComputeSceneActionCurveLayout(
    const SceneActionLayoutRects& layout, const Rect& panelRect, float s) {
    SceneActionCurveLayoutRects r{};
    if (!layout.valid || panelRect.w <= s * 40.0f || panelRect.h <= s * 40.0f) {
        return r;
    }
    const float margin = s * 12.0f;
    const float width =
        std::min(s * 452.0f, std::max(s * 290.0f, panelRect.w - s * 24.0f));
    const float height = s * 218.0f;
    float x = panelRect.center().x - width * 0.5f;
    x = std::clamp(x, panelRect.x + margin, panelRect.right() - width - margin);
    const float bottomLimit = std::min(panelRect.bottom() - margin,
                                       layout.dock.bottom() - margin);
    float y = bottomLimit - height;
    y = std::max(panelRect.y + margin, y);
    r.panel = {x, y, width, height};
    const float innerX = r.panel.x + margin;
    const float innerW = r.panel.w - margin * 2.0f;
    float cursorY = r.panel.y + margin;
    const float closeSize = s * 18.0f;
    r.title = {innerX, cursorY, std::max(0.0f, innerW - closeSize - s * 6.0f),
               s * 20.0f};
    r.closeButton = {r.panel.right() - margin - closeSize, cursorY, closeSize, closeSize};
    cursorY += s * 21.0f;
    r.subtitle = {innerX, cursorY, innerW, s * 14.0f};
    cursorY += s * 14.0f + s * 7.0f;
    const float gap = s * 5.0f;
    const float gridW = (innerW - gap * static_cast<float>(kSceneActionCurvePresetColumns - 1)) /
                        static_cast<float>(kSceneActionCurvePresetColumns);
    const float gridH = s * 26.0f;
    for (int i = 0; i < kSceneActionCurvePresetCount; ++i) {
        const int col = i % kSceneActionCurvePresetColumns;
        const int row = i / kSceneActionCurvePresetColumns;
        r.presets[i] = {innerX + static_cast<float>(col) * (gridW + gap),
                        cursorY + static_cast<float>(row) * (gridH + gap), gridW, gridH};
    }
    cursorY += gridH * 2.0f + gap + s * 7.0f;
    const float easeW =
        (innerW - gap * static_cast<float>(kSceneActionEasingCount - 1)) /
        static_cast<float>(kSceneActionEasingCount);
    const float easeH = s * 24.0f;
    for (int i = 0; i < kSceneActionEasingCount; ++i) {
        r.easingButtons[i] = {innerX + static_cast<float>(i) * (easeW + gap), cursorY,
                              easeW, easeH};
    }
    cursorY += easeH + s * 8.0f;
    const float eqH = s * 28.0f;
    const float applyW = s * 50.0f;
    const float labelW = s * 38.0f;
    r.equationLabel = {innerX, cursorY, labelW, eqH};
    r.equationField = {innerX + labelW, cursorY,
                       std::max(0.0f, innerW - labelW - applyW - s * 6.0f), eqH};
    r.applyButton = {r.panel.right() - margin - applyW, cursorY, applyW, eqH};
    cursorY += eqH + s * 4.0f;
    r.error = {innerX, cursorY, innerW, s * 13.0f};
    return r;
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

size_t SceneActionTextCaretFromMouse(const TextEditState& state, const Rect& field,
                                     float mouseX, const FontAtlas& fonts, int px,
                                     float padX, float scrollX) {
    if (field.w <= 0.0f || field.h <= 0.0f) {
        return state.caret;
    }
    const float local = mouseX - field.x - padX + scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t index = 0;
    size_t best = 0;
    float bestDistance = local;
    while (index < state.text.size()) {
        const size_t next = Utf8NextIndex(state.text, index);
        const float width = fonts.MeasurePrefix(state.text, next, kFaceRegular, px);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
}

void SceneActionRefreshTextScroll(TextEditState& state, float& scrollX,
                                  const Rect& field, const FontAtlas& fonts,
                                  int px, float padX) {
    if (field.w <= 0.0f || field.h <= 0.0f) {
        scrollX = 0.0f;
        return;
    }
    const float maxWidth = std::max(0.0f, field.w - padX * 2.0f);
    const float caretX = fonts.MeasurePrefix(state.text, state.caret, kFaceRegular, px);
    if (caretX - scrollX > maxWidth) {
        scrollX = caretX - maxWidth;
    } else if (caretX - scrollX < 0.0f) {
        scrollX = caretX;
    }
    const float textWidth = fonts.Measure(state.text, kFaceRegular, px);
    const float maxScroll = std::max(0.0f, textWidth - maxWidth);
    scrollX = std::clamp(scrollX, 0.0f, maxScroll);
}

// FPS accepts digits only. TextEditState keeps byte offsets, so rebuild both
// selection ends while dropping any character that is not 0-9.
void SceneActionFilterDigits(TextEditState& state) {
    std::string filtered;
    filtered.reserve(state.text.size());
    size_t caret = 0;
    size_t anchor = 0;
    for (size_t i = 0; i < state.text.size(); ++i) {
        if (i == state.caret) {
            caret = filtered.size();
        }
        if (i == state.anchor) {
            anchor = filtered.size();
        }
        if (state.text[i] >= '0' && state.text[i] <= '9') {
            filtered.push_back(state.text[i]);
        }
    }
    if (state.caret == state.text.size()) {
        caret = filtered.size();
    }
    if (state.anchor == state.text.size()) {
        anchor = filtered.size();
    }
    state.text = std::move(filtered);
    state.caret = caret;
    state.anchor = anchor;
    state.Normalize();
}

bool SceneActionCaretVisible(double time, double blinkStart) {
    const double elapsed = std::max(0.0, time - blinkStart);
    return elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
}

std::string SceneActionChannelLabel(const SceneObject* object, int channel) {
    static const char* kTransformLabels[kSceneActionChannelCount] = {
        "位置 X", "位置 Y", "位置 Z", "旋转 X", "旋转 Y", "旋转 Z",
        "缩放 X", "缩放 Y", "缩放 Z",
    };
    if (channel >= 0 && channel < kSceneActionChannelCount) {
        return kTransformLabels[channel];
    }
    if (!object || channel < kSceneActionChannelCount) {
        return {};
    }
    const int boneChannel = channel - kSceneActionChannelCount;
    const int boneIndex = boneChannel / 3;
    const int axis = boneChannel % 3;
    if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= object->bones.size()) {
        return {};
    }
    static const char* kAxisNames[3] = {"X", "Y", "Z"};
    return object->bones[static_cast<size_t>(boneIndex)].name + " 旋转 " + kAxisNames[axis];
}

float SceneActionTimelineX(const Rect& timeline, double frame) {
    if (timeline.w <= 0.0f) {
        return timeline.x;
    }
    const double clamped = std::clamp(frame, 0.0, static_cast<double>(kSceneActionMaxFrame));
    return timeline.x +
           static_cast<float>(clamped / kSceneActionMaxFrame) * timeline.w;
}

double SceneActionFrameAtX(const Rect& timeline, float x) {
    if (timeline.w <= 0.0f) {
        return 0.0;
    }
    const float t = std::clamp((x - timeline.x) / timeline.w, 0.0f, 1.0f);
    return static_cast<double>(t) * kSceneActionMaxFrame;
}

// The ruler is time-based: its major tick step is chosen from the action's
// duration (max frame / fps) so 1 second always spans exactly `fps` frames.
double SceneActionRulerMajorStepSeconds(double duration, int maxIntervals) {
    static constexpr double kSteps[] = {0.01, 0.02, 0.05, 0.1, 0.2, 0.25,
                                        0.5,  1.0,  2.0,  5.0, 10.0, 20.0,
                                        30.0, 60.0, 120.0};
    for (double step : kSteps) {
        if (duration <= step * static_cast<double>(maxIntervals) + 1.0e-9) {
            return step;
        }
    }
    return 120.0;
}

int SceneActionRulerMaxIntervals(float timelineWidth, float s) {
    return std::clamp(
        static_cast<int>(std::floor(timelineWidth / std::max(1.0f, s * 36.0f))), 2, 10);
}

std::string SceneActionRulerTimeLabel(double seconds, double step) {
    int decimals = 0;
    if (step < 1.0) {
        decimals = std::fabs(step * 10.0 - std::round(step * 10.0)) < 1.0e-6
                       ? 1
                       : (std::fabs(step * 100.0 - std::round(step * 100.0)) < 1.0e-6
                              ? 2
                              : 3);
    }
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, seconds);
    std::string label(buffer);
    if (label == "-0" || label == "-0.0" || label == "-0.00" || label == "-0.000") {
        label = "0";
    }
    return label + "s";
}

void DrawSceneActionDiamond(DrawList& drawList, Vec2 center, float half, Color color) {
    const Vec2 points[4] = {
        {center.x, center.y - half},
        {center.x + half, center.y},
        {center.x, center.y + half},
        {center.x - half, center.y},
    };
    drawList.AddPolygonFan(points, 4, color);
}

template <typename Key>
bool SampleSceneActionChannel(const std::vector<Key>& keys, double frame, float& out) {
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
            const Key& a = keys[i - 1];
            const Key& b = keys[i];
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

} // namespace

Rect EditorWorkspace::SceneActionRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? SceneActionDockRect(*panel) : Rect{};
}

Rect EditorWorkspace::SceneActionSplitterRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const Rect dock = SceneActionDockRect(*panel);
    if (dock.w <= 0.0f || dock.h <= 0.0f) {
        return {};
    }
    const float thickness = S(8.0f);
    return {dock.x, dock.y - thickness * 0.5f, dock.w, thickness};
}

bool EditorWorkspace::SceneActionCollapsed(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->sceneAction.collapsed;
}

double EditorWorkspace::SceneActionPlayhead(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->sceneAction.playhead : 0.0;
}

int EditorWorkspace::SceneActionKeyframeCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return 0;
    }
    int count = 0;
    for (const auto& entry : clip->tracks) {
        for (const auto& keys : entry.second) {
            count += static_cast<int>(keys.size());
        }
    }
    return count;
}

bool EditorWorkspace::SceneActionPlaying(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->sceneAction.playing;
}

Rect EditorWorkspace::SceneActionControlRect(int panelId, const std::string& control) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount = object ? static_cast<int>(object->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, panel->sceneAction.collapsed, boneCount);
    if (!layout.valid) {
        return {};
    }
    if (control == "action") return layout.actionButton;
    if (control == "fps") return layout.fpsValue;
    if (control == "end") return layout.endValue;
    if (control == "new") return layout.newButton;
    if (control == "rename") return layout.renameButton;
    if (control == "delete") return layout.deleteButton;
    if (control == "play") return layout.playButton;
    if (control == "key") return layout.keyButton;
    if (control == "timeline") return layout.timeline;
    if (control == "ruler") return layout.ruler;
    return {};
}

Rect EditorWorkspace::SceneActionTimelineRect(int panelId) const {
    return SceneActionControlRect(panelId, "timeline");
}

double EditorWorkspace::SceneActionRulerStep(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->sceneAction.collapsed) {
        return 0.0;
    }
    const SceneObject* object =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount = object ? static_cast<int>(object->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, false, boneCount);
    if (!layout.valid || layout.timeline.w <= 1.0f) {
        return 0.0;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    const double fps =
        static_cast<double>(std::clamp(clip ? clip->fps : kSceneActionFps, 1, 240));
    const double duration = static_cast<double>(kSceneActionMaxFrame) / fps;
    return SceneActionRulerMajorStepSeconds(
        duration, SceneActionRulerMaxIntervals(layout.timeline.w, scale_));
}

Rect EditorWorkspace::SceneActionKeyframeRect(int panelId, int objectId, int channel,
                                              int frame) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->sceneAction.collapsed) {
        return {};
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return {};
    }
    const auto track = clip->tracks.find(objectId);
    if (track == clip->tracks.end() || channel < 0 ||
        static_cast<size_t>(channel) >= track->second.size()) {
        return {};
    }
    const auto& keys = track->second[static_cast<size_t>(channel)];
    if (std::none_of(keys.begin(), keys.end(),
                     [&](const SceneActionKeyframe& key) { return key.frame == frame; })) {
        return {};
    }
    const SceneObject* active = panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount = active ? static_cast<int>(active->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, false, boneCount);
    if (!layout.valid || channel >= static_cast<int>(layout.channelRows.size())) {
        return {};
    }
    const Rect& row = layout.channelRows[static_cast<size_t>(channel)];
    if (row.h <= 0.5f) {
        return {};
    }
    const float x = SceneActionTimelineX(layout.timeline, static_cast<double>(frame));
    const float radius = std::max(S(7.0f), S(4.0f));
    return {x - radius, row.center().y - radius, radius * 2.0f, radius * 2.0f};
}

bool EditorWorkspace::SceneActionCurveEditorOpen(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor &&
           panel->sceneAction.curveEditor.open;
}

Rect EditorWorkspace::SceneActionCurvePresetRect(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->sceneAction.curveEditor.open ||
        index < 0 || index >= kSceneActionCurvePresetCount) {
        return {};
    }
    const SceneObject* object =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount = object ? static_cast<int>(object->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, panel->sceneAction.collapsed, boneCount);
    return ComputeSceneActionCurveLayout(layout, panel->rect, scale_).presets[index];
}

Rect EditorWorkspace::SceneActionCurveEasingRect(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->sceneAction.curveEditor.open ||
        index < 0 || index >= kSceneActionEasingCount) {
        return {};
    }
    const SceneObject* object =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount = object ? static_cast<int>(object->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, panel->sceneAction.collapsed, boneCount);
    return ComputeSceneActionCurveLayout(layout, panel->rect, scale_).easingButtons[index];
}

Rect EditorWorkspace::SceneActionCurveEquationRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->sceneAction.curveEditor.open) {
        return {};
    }
    const SceneObject* object =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount = object ? static_cast<int>(object->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, panel->sceneAction.collapsed, boneCount);
    return ComputeSceneActionCurveLayout(layout, panel->rect, scale_).equationField;
}

Rect EditorWorkspace::SceneActionCurveApplyRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->sceneAction.curveEditor.open) {
        return {};
    }
    const SceneObject* object =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount = object ? static_cast<int>(object->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, panel->sceneAction.collapsed, boneCount);
    return ComputeSceneActionCurveLayout(layout, panel->rect, scale_).applyButton;
}

int EditorWorkspace::SceneActionSelectedKeyframeCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor
               ? static_cast<int>(panel->sceneAction.selectedKeyframes.size())
               : 0;
}

SceneActionInterpolation EditorWorkspace::SceneActionKeyframeInterpolation(
    int panelId, int objectId, int channel, int frame) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return SceneActionInterpolation::Linear;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return SceneActionInterpolation::Linear;
    }
    const auto track = clip->tracks.find(objectId);
    if (track == clip->tracks.end() || channel < 0 ||
        static_cast<size_t>(channel) >= track->second.size()) {
        return SceneActionInterpolation::Linear;
    }
    for (const SceneActionKeyframe& key : track->second[static_cast<size_t>(channel)]) {
        if (key.frame == frame) {
            return key.interpolation;
        }
    }
    return SceneActionInterpolation::Linear;
}

int EditorWorkspace::SceneActionKeyframeEasing(int panelId, int objectId, int channel,
                                                int frame) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return -1;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return -1;
    }
    const auto track = clip->tracks.find(objectId);
    if (track == clip->tracks.end() || channel < 0 ||
        static_cast<size_t>(channel) >= track->second.size()) {
        return -1;
    }
    for (const SceneActionKeyframe& key : track->second[static_cast<size_t>(channel)]) {
        if (key.frame == frame) {
            return key.easing;
        }
    }
    return -1;
}

std::string EditorWorkspace::SceneActionKeyframeEquation(int panelId, int objectId,
                                                          int channel, int frame) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return {};
    }
    const auto track = clip->tracks.find(objectId);
    if (track == clip->tracks.end() || channel < 0 ||
        static_cast<size_t>(channel) >= track->second.size()) {
        return {};
    }
    for (const SceneActionKeyframe& key : track->second[static_cast<size_t>(channel)]) {
        if (key.frame == frame) {
            return key.equation;
        }
    }
    return {};
}

bool EditorWorkspace::SetSceneObjectTransformForPreview(int panelId, int objectId,
                                                        const Vec3& position,
                                                        const Vec3& rotation,
                                                        const Vec3& scale) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        return false;
    }
    object->transform.position = position;
    object->transform.rotation = rotation;
    object->transform.scale = scale;
    MarkSceneDirty(*panel);
    return true;
}

const EditorWorkspace::SceneActionClip* EditorWorkspace::CurrentSceneActionClip(
    const SceneActionState& action) const {
    if (action.currentAction < 0 ||
        static_cast<size_t>(action.currentAction) >= action.actions.size()) {
        return nullptr;
    }
    return &action.actions[static_cast<size_t>(action.currentAction)];
}

EditorWorkspace::SceneActionClip* EditorWorkspace::CurrentSceneActionClip(
    SceneActionState& action) {
    if (action.currentAction < 0 ||
        static_cast<size_t>(action.currentAction) >= action.actions.size()) {
        return nullptr;
    }
    return &action.actions[static_cast<size_t>(action.currentAction)];
}

int EditorWorkspace::SceneActionChannelCountForObject(const SceneObject& object) {
    return kSceneActionChannelCount +
           static_cast<int>(object.bones.size()) * 3;
}

std::vector<int> EditorWorkspace::SelectedSceneActionObjectIds(const Panel& panel) const {
    std::vector<int> ids;
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return ids;
    }
    for (const SceneObject& object : panel.scene.doc.Objects()) {
        if (panel.scene.selected.count(object.id) > 0) {
            ids.push_back(object.id);
        }
    }
    if (ids.empty() && panel.scene.activeObject >= 0 &&
        panel.scene.doc.FindObject(panel.scene.activeObject)) {
        ids.push_back(panel.scene.activeObject);
    }
    return ids;
}

EditorWorkspace::SceneActionClip& EditorWorkspace::EnsureSceneActionClip(Panel& panel) {
    SceneActionState& action = panel.sceneAction;
    if (SceneActionClip* current = CurrentSceneActionClip(action)) {
        return *current;
    }
    if (action.actions.empty()) {
        for (int suffix = 1;; ++suffix) {
            const std::string candidate = "动作 " + std::to_string(suffix);
            bool taken = false;
            for (const SceneActionClip& clip : action.actions) {
                if (clip.name == candidate) {
                    taken = true;
                    break;
                }
            }
            if (!taken) {
                SceneActionClip clip;
                clip.name = candidate;
                action.actions.push_back(std::move(clip));
                break;
            }
        }
    }
    action.currentAction = 0;
    return action.actions[0];
}

std::string EditorWorkspace::SceneActionName(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    return clip ? clip->name : std::string();
}

std::vector<std::string> EditorWorkspace::SceneActionNames(int panelId) const {
    std::vector<std::string> names;
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return names;
    }
    for (const SceneActionClip& clip : panel->sceneAction.actions) {
        names.push_back(clip.name);
    }
    return names;
}

bool EditorWorkspace::SceneActionExists(int panelId, const std::string& actionName) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    for (const SceneActionClip& clip : panel->sceneAction.actions) {
        if (clip.name == actionName) {
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::SelectSceneAction(int panelId, const std::string& actionName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    for (size_t i = 0; i < action.actions.size(); ++i) {
        if (action.actions[i].name == actionName) {
            action.currentAction = static_cast<int>(i);
            action.renaming = false;
            action.fpsEditing = false;
            action.endFrameEditing = false;
            action.actionDropdownOpen = false;
            action.curveEditor.open = false;
            action.selectedKeyframes.clear();
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::CreateSceneAction(int panelId, const std::string& actionName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    std::string name = actionName;
    if (name.empty()) {
        for (int suffix = 1;; ++suffix) {
            const std::string candidate = "动作 " + std::to_string(suffix);
            bool taken = false;
            for (const SceneActionClip& clip : action.actions) {
                if (clip.name == candidate) {
                    taken = true;
                    break;
                }
            }
            if (!taken) {
                name = candidate;
                break;
            }
        }
    } else {
        for (const SceneActionClip& clip : action.actions) {
            if (clip.name == name) {
                return false;
            }
        }
    }
    SceneActionClip clip;
    clip.name = name;
    action.actions.push_back(std::move(clip));
    action.currentAction = static_cast<int>(action.actions.size()) - 1;
    action.renaming = false;
    action.fpsEditing = false;
    action.endFrameEditing = false;
    action.actionDropdownOpen = false;
    action.curveEditor.open = false;
    action.selectedKeyframes.clear();
    return true;
}

bool EditorWorkspace::RenameSceneAction(int panelId, const std::string& oldName,
                                        const std::string& newName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    std::string trimmed = newName;
    while (!trimmed.empty() &&
           (trimmed.front() == ' ' || trimmed.front() == '\t')) {
        trimmed.erase(trimmed.begin());
    }
    while (!trimmed.empty() &&
           (trimmed.back() == ' ' || trimmed.back() == '\t')) {
        trimmed.pop_back();
    }
    if (trimmed.empty()) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    SceneActionClip* target = nullptr;
    for (SceneActionClip& clip : action.actions) {
        if (clip.name == trimmed && clip.name != oldName) {
            return false;
        }
        if (clip.name == oldName) {
            target = &clip;
        }
    }
    if (!target) {
        return false;
    }
    target->name = trimmed;
    action.renaming = false;
    action.renameError = false;
    action.actionDropdownOpen = false;
    return true;
}

bool EditorWorkspace::DeleteSceneAction(int panelId, const std::string& actionName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    for (size_t i = 0; i < action.actions.size(); ++i) {
        if (action.actions[i].name != actionName) {
            continue;
        }
        action.actions.erase(action.actions.begin() + static_cast<std::ptrdiff_t>(i));
        if (action.actions.empty()) {
            action.currentAction = -1;
        } else if (action.currentAction >= static_cast<int>(action.actions.size())) {
            action.currentAction = static_cast<int>(action.actions.size()) - 1;
        } else if (action.currentAction > static_cast<int>(i)) {
            --action.currentAction;
        }
        action.renaming = false;
        action.fpsEditing = false;
        action.endFrameEditing = false;
        action.actionDropdownOpen = false;
        action.curveEditor.open = false;
        action.selectedKeyframes.clear();
        action.playing = false;
        action.lastPlayTime = -1.0;
        action.playingObjectIds.clear();
        return true;
    }
    return false;
}

int EditorWorkspace::SceneActionFps(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 24;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    return clip ? std::clamp(clip->fps, 1, 240) : 24;
}

int EditorWorkspace::SceneActionFpsForAction(int panelId,
                                             const std::string& actionName) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0;
    }
    for (const SceneActionClip& clip : panel->sceneAction.actions) {
        if (clip.name == actionName) {
            return std::clamp(clip.fps, 1, 240);
        }
    }
    return 0;
}

bool EditorWorkspace::SetSceneActionFps(int panelId, int fps) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return false;
    }
    clip->fps = std::clamp(fps, 1, 240);
    return true;
}

bool EditorWorkspace::SetSceneActionFpsForAction(int panelId, const std::string& actionName,
                                                  int fps) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    for (SceneActionClip& clip : panel->sceneAction.actions) {
        if (clip.name == actionName) {
            clip.fps = std::clamp(fps, 1, 240);
            return true;
        }
    }
    return false;
}

int EditorWorkspace::SceneActionEndFrame(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 120;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    return clip ? std::clamp(clip->endFrame, 1, static_cast<int>(kSceneActionMaxFrame))
                : static_cast<int>(kSceneActionMaxFrame);
}

int EditorWorkspace::SceneActionEndFrameForAction(int panelId,
                                                  const std::string& actionName) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0;
    }
    for (const SceneActionClip& clip : panel->sceneAction.actions) {
        if (clip.name == actionName) {
            return std::clamp(clip.endFrame, 1, static_cast<int>(kSceneActionMaxFrame));
        }
    }
    return 0;
}

bool EditorWorkspace::SetSceneActionEndFrame(int panelId, int frame) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return false;
    }
    clip->endFrame = std::clamp(frame, 1, static_cast<int>(kSceneActionMaxFrame));
    if (panel->sceneAction.playhead > static_cast<double>(clip->endFrame)) {
        panel->sceneAction.playhead = static_cast<double>(clip->endFrame);
        ApplySceneActionAnimation(*panel);
    }
    return true;
}

bool EditorWorkspace::SetSceneActionEndFrameForAction(int panelId,
                                                      const std::string& actionName,
                                                      int frame) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    for (size_t i = 0; i < panel->sceneAction.actions.size(); ++i) {
        SceneActionClip& clip = panel->sceneAction.actions[i];
        if (clip.name != actionName) {
            continue;
        }
        clip.endFrame = std::clamp(frame, 1, static_cast<int>(kSceneActionMaxFrame));
        if (static_cast<int>(i) == panel->sceneAction.currentAction &&
            panel->sceneAction.playhead > static_cast<double>(clip.endFrame)) {
            panel->sceneAction.playhead = static_cast<double>(clip.endFrame);
            ApplySceneActionAnimation(*panel);
        }
        return true;
    }
    return false;
}

void EditorWorkspace::AppendSceneActionObjectTargets(const SceneDocument& doc, int objectId,
                                                      std::vector<int>& targets,
                                                      std::set<int>& seen) const {
    for (int id : doc.ObjectSubtreeIds(objectId)) {
        if (seen.insert(id).second) {
            targets.push_back(id);
        }
    }
}

std::vector<int> EditorWorkspace::SelectedSceneActionPlaybackTargets(
    const Panel& panel) const {
    std::vector<int> targets;
    std::set<int> seen;
    for (int objectId : SelectedSceneActionObjectIds(panel)) {
        AppendSceneActionObjectTargets(panel.scene.doc, objectId, targets, seen);
    }
    return targets;
}

std::vector<int> EditorWorkspace::SceneActionCollectionTargets(const SceneDocument& doc,
                                                               int collectionId) const {
    std::vector<int> targets;
    if (!doc.IsCollection(collectionId)) {
        return targets;
    }
    std::set<int> seen;
    std::vector<int> collections{collectionId};
    for (size_t i = 0; i < collections.size(); ++i) {
        const int current = collections[i];
        for (int child : doc.ChildCollectionIds(current)) {
            collections.push_back(child);
        }
        for (const SceneObject& object : doc.Objects()) {
            if (object.collectionId == current) {
                AppendSceneActionObjectTargets(doc, object.id, targets, seen);
            }
        }
    }
    return targets;
}

bool EditorWorkspace::StartSceneActionPlayback(Panel& panel, const std::string& actionName,
                                               std::vector<int> targets) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    SceneActionState& action = panel.sceneAction;
    int clipIndex = -1;
    for (size_t i = 0; i < action.actions.size(); ++i) {
        if (action.actions[i].name == actionName) {
            clipIndex = static_cast<int>(i);
            break;
        }
    }
    if (clipIndex < 0 || targets.empty()) {
        return false;
    }
    action.currentAction = clipIndex;
    action.actionDropdownOpen = false;
    action.renaming = false;
    action.fpsEditing = false;
    action.endFrameEditing = false;
    action.selectedKeyframes.clear();
    action.curveEditor.open = false;
    action.playingObjectIds = std::move(targets);
    action.playing = true;
    action.scrubbing = false;
    action.playhead = 0.0;
    action.lastPlayTime = -1.0;
    ApplySceneActionAnimation(panel);
    return true;
}

bool EditorWorkspace::PlaySceneActionOnObject(int panelId, const std::string& actionName,
                                              int objectId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.doc.IsObject(objectId)) {
        return false;
    }
    std::vector<int> targets;
    std::set<int> seen;
    AppendSceneActionObjectTargets(panel->scene.doc, objectId, targets, seen);
    return StartSceneActionPlayback(*panel, actionName, std::move(targets));
}

bool EditorWorkspace::PlaySceneAction(int panelId, const std::string& actionName,
                                      int rootObjectId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const int root = rootObjectId >= 0 ? rootObjectId : panel->scene.activeObject;
    if (root < 0 || !panel->scene.doc.FindObject(root)) {
        return false;
    }
    std::vector<int> targets;
    std::set<int> seen;
    AppendSceneActionObjectTargets(panel->scene.doc, root, targets, seen);
    return StartSceneActionPlayback(*panel, actionName, std::move(targets));
}

bool EditorWorkspace::PlaySceneActionOnCollection(int panelId,
                                                  const std::string& actionName,
                                                  int collectionId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    return StartSceneActionPlayback(
        *panel, actionName,
        SceneActionCollectionTargets(panel->scene.doc, collectionId));
}

bool EditorWorkspace::PlaySceneActionOnObjects(int panelId, const std::string& actionName,
                                               const std::vector<int>& objectIds) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    std::vector<int> targets;
    std::set<int> seen;
    for (int objectId : objectIds) {
        if (panel->scene.doc.IsObject(objectId)) {
            AppendSceneActionObjectTargets(panel->scene.doc, objectId, targets, seen);
        }
    }
    return StartSceneActionPlayback(*panel, actionName, std::move(targets));
}

std::vector<int> EditorWorkspace::SceneActionPlaybackTargets(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return panel->sceneAction.playingObjectIds;
}

void EditorWorkspace::StopSceneAction(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    panel->sceneAction.playing = false;
    panel->sceneAction.scrubbing = false;
    panel->sceneAction.lastPlayTime = -1.0;
    panel->sceneAction.playingObjectIds.clear();
}

float EditorWorkspace::SceneActionDockHeight(const Panel& panel) const {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return 0.0f;
    }
    const float top = panel.headerRect.bottom();
    const float rawH = std::max(0.0f, panel.rect.bottom() - top);
    if (rawH <= S(40.0f)) {
        return 0.0f;
    }
    if (panel.sceneAction.collapsed) {
        return std::min(S(26.0f), rawH * 0.5f);
    }
    const float minH = std::min(S(110.0f), rawH * 0.5f);
    const float maxH = std::max(minH, rawH * 0.7f);
    return std::clamp(rawH * panel.sceneAction.ratio, minH, maxH);
}

Rect EditorWorkspace::SceneActionDockRect(const Panel& panel) const {
    const float h = SceneActionDockHeight(panel);
    if (h <= 0.0f) {
        return {};
    }
    return {panel.rect.x, panel.rect.bottom() - h, panel.rect.w, h};
}

Rect EditorWorkspace::SceneActionSplitterRect(const Panel& panel) const {
    const Rect dock = SceneActionDockRect(panel);
    if (dock.w <= 0.0f || dock.h <= 0.0f) {
        return {};
    }
    const float thickness = S(8.0f);
    return {dock.x, dock.y - thickness * 0.5f, dock.w, thickness};
}

int EditorWorkspace::SceneActionSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
            !panel->scene.loaded) {
            continue;
        }
        const Rect hit = SceneActionSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneActionSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneActionSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
        activeSceneActionSplitter_ = SceneSideSplitterState{};
        return;
    }
    const float rawTop = panel->headerRect.bottom();
    const float rawH = std::max(0.0f, panel->rect.bottom() - rawTop);
    if (rawH <= S(40.0f)) {
        return;
    }
    const float dockTop = input.mouseY - activeSceneActionSplitter_.grabOffset;
    const float desiredH = panel->rect.bottom() - dockTop;
    // Dragging the edge down past the collapse threshold hides the dock into a
    // slim bottom bar; dragging up again restores the last expanded height.
    if (desiredH < S(56.0f)) {
        panel->sceneAction.collapsed = true;
        panel->sceneAction.actionDropdownOpen = false;
        panel->sceneAction.playing = false;
        panel->sceneAction.scrubbing = false;
        return;
    }
    panel->sceneAction.collapsed = false;
    const float minH = std::min(S(110.0f), rawH * 0.5f);
    const float maxH = std::max(minH, rawH * 0.7f);
    panel->sceneAction.ratio = std::clamp(desiredH, minH, maxH) / rawH;
}

void EditorWorkspace::ApplySceneActionAnimation(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneActionState& action = panel.sceneAction;
    const SceneActionClip* clip = CurrentSceneActionClip(action);
    if (!clip) {
        return;
    }
    std::vector<int> objectIds;
    // Explicit script targets are already expanded recursively (collection /
    // object list / parent root). UI playback expands the current viewport /
    // outliner selection the same way, so selecting a parent plays its whole
    // child-object subtree. Children without channels are simply skipped.
    objectIds = action.playingObjectIds.empty()
                    ? SelectedSceneActionPlaybackTargets(panel)
                    : action.playingObjectIds;
    bool changed = false;
    for (int objectId : objectIds) {
        const auto entry = clip->tracks.find(objectId);
        SceneObject* object = panel.scene.doc.FindObject(objectId);
        if (!object || entry == clip->tracks.end()) {
            continue;
        }
        const int channelCount =
            std::min(SceneActionChannelCountForObject(*object),
                     static_cast<int>(entry->second.size()));
        const auto sampleApply = [&](int channel, float& out) {
            if (channel < 0 || channel >= channelCount) {
                return false;
            }
            if (!SampleSceneActionChannel(entry->second[static_cast<size_t>(channel)],
                                          action.playhead, out)) {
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
    if (changed) {
        MarkSceneDirty(panel);
    }
}

void EditorWorkspace::UpdateSceneActionPlayback(double time) {
    for (auto& panelPtr : panels_) {
        Panel& panel = *panelPtr;
        if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
            panel.sceneAction.playing = false;
            panel.sceneAction.scrubbing = false;
            continue;
        }
        SceneActionState& action = panel.sceneAction;
        if (!action.playing || action.scrubbing) {
            action.lastPlayTime = -1.0;
            continue;
        }
        if (action.lastPlayTime < 0.0) {
            action.lastPlayTime = time;
        }
        double dt = time - action.lastPlayTime;
        action.lastPlayTime = time;
        dt = std::clamp(dt, 0.0, 0.25);
        const SceneActionClip* currentClip = CurrentSceneActionClip(action);
        const int fps = std::clamp(currentClip ? currentClip->fps : kSceneActionFps, 1, 240);
        const int endFrame = std::clamp(
            currentClip ? currentClip->endFrame : static_cast<int>(kSceneActionMaxFrame), 1,
            static_cast<int>(kSceneActionMaxFrame));
        const double loopEnd = static_cast<double>(endFrame);
        action.playhead += dt * static_cast<double>(fps);
        if (action.playhead > loopEnd) {
            action.playhead = std::fmod(action.playhead, loopEnd + 1.0);
        }
        ApplySceneActionAnimation(panel);
    }
}

void EditorWorkspace::InsertSceneActionKeyframes(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    const std::vector<int> objectIds = SelectedSceneActionObjectIds(panel);
    if (objectIds.empty()) {
        return;
    }
    const int frame = static_cast<int>(
        std::llround(std::max(0.0, std::min(panel.sceneAction.playhead,
                                               static_cast<double>(kSceneActionMaxFrame)))));
    SceneActionClip& clip = EnsureSceneActionClip(panel);
    const int selected = panel.sceneAction.selectedChannel;
    bool inserted = false;
    for (int objectId : objectIds) {
        SceneObject* object = panel.scene.doc.FindObject(objectId);
        if (!object) {
            continue;
        }
        const Vec3& p = object->transform.position;
        const Vec3& r = object->transform.rotation;
        const Vec3& s = object->transform.scale;
        std::vector<float> values = {p.x, p.y, p.z, r.x, r.y, r.z, s.x, s.y, s.z};
        for (const SceneBone& bone : object->bones) {
            values.push_back(bone.rotation.x);
            values.push_back(bone.rotation.y);
            values.push_back(bone.rotation.z);
        }
        auto& channels = clip.tracks[object->id];
        if (channels.size() < values.size()) {
            channels.resize(values.size());
        }
        const int channelCount = static_cast<int>(values.size());
        for (int c = 0; c < channelCount; ++c) {
            if (selected >= 0 && c != selected) {
                continue;
            }
            auto& keys = channels[static_cast<size_t>(c)];
            auto it = std::lower_bound(
                keys.begin(), keys.end(), frame,
                [](const SceneActionKeyframe& key, int value) { return key.frame < value; });
            if (it != keys.end() && it->frame == frame) {
                it->value = values[static_cast<size_t>(c)];
            } else {
                SceneActionKeyframe key{};
                key.frame = frame;
                key.value = values[static_cast<size_t>(c)];
                keys.insert(it, key);
            }
            inserted = true;
        }
    }
    if (inserted) {
        MarkSceneDirty(panel);
    }
}

void EditorWorkspace::DeleteSelectedSceneActionKeyframes(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneActionState& action = panel.sceneAction;
    SceneActionClip* clip = CurrentSceneActionClip(action);
    if (!clip || action.selectedKeyframes.empty()) {
        return;
    }
    bool changed = false;
    for (const SceneActionKeyframeRef& ref : action.selectedKeyframes) {
        auto track = clip->tracks.find(ref.objectId);
        if (track == clip->tracks.end() || ref.channel < 0 ||
            static_cast<size_t>(ref.channel) >= track->second.size()) {
            continue;
        }
        auto& keys = track->second[static_cast<size_t>(ref.channel)];
        const size_t before = keys.size();
        keys.erase(std::remove_if(keys.begin(), keys.end(),
                                  [&](const SceneActionKeyframe& key) {
                                      return key.frame == ref.frame;
                                  }),
                   keys.end());
        changed = changed || keys.size() != before;
    }
    action.selectedKeyframes.clear();
    action.curveEditor.open = false;
    action.curveEditor.equationMouseSelecting = false;
    if (changed) {
        MarkSceneDirty(panel);
        ApplySceneActionAnimation(panel);
    }
}

bool EditorWorkspace::CommitSceneActionRename(Panel& panel) {
    SceneActionState& action = panel.sceneAction;
    if (!action.renaming) {
        return false;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(action);
    const std::string oldName = clip ? clip->name : std::string();
    if (oldName.empty() ||
        !RenameSceneAction(panel.id, oldName, action.renameEdit.text)) {
        action.renameError = true;
        return false;
    }
    action.renaming = false;
    action.renameError = false;
    action.renameMouseSelecting = false;
    return true;
}

void EditorWorkspace::CommitSceneActionFps(Panel& panel) {
    SceneActionState& action = panel.sceneAction;
    if (!action.fpsEditing) {
        return;
    }
    SceneActionClip* clip = CurrentSceneActionClip(action);
    if (!clip && panel.scene.activeObject >= 0) {
        clip = &EnsureSceneActionClip(panel);
    }
    if (clip) {
        int value = 0;
        int digits = 0;
        for (char c : action.fpsEdit.text) {
            if (c >= '0' && c <= '9') {
                value = std::min(1000, value * 10 + (c - '0'));
                ++digits;
            }
        }
        if (digits > 0) {
            clip->fps = std::clamp(value, 1, 240);
        }
    }
    action.fpsEditing = false;
    action.fpsMouseSelecting = false;
    action.fpsEdit.anchor = action.fpsEdit.caret;
}

void EditorWorkspace::CommitSceneActionEndFrame(Panel& panel) {
    SceneActionState& action = panel.sceneAction;
    if (!action.endFrameEditing) {
        return;
    }
    SceneActionClip* clip = CurrentSceneActionClip(action);
    if (!clip && panel.scene.activeObject >= 0) {
        clip = &EnsureSceneActionClip(panel);
    }
    if (clip) {
        int value = 0;
        int digits = 0;
        for (char c : action.endFrameEdit.text) {
            if (c >= '0' && c <= '9') {
                value = std::min(10000, value * 10 + (c - '0'));
                ++digits;
            }
        }
        if (digits > 0) {
            clip->endFrame =
                std::clamp(value, 1, static_cast<int>(kSceneActionMaxFrame));
            if (action.playhead > static_cast<double>(clip->endFrame)) {
                action.playhead = static_cast<double>(clip->endFrame);
                ApplySceneActionAnimation(panel);
            }
        }
    }
    action.endFrameEditing = false;
    action.endFrameMouseSelecting = false;
    action.endFrameEdit.anchor = action.endFrameEdit.caret;
}

void EditorWorkspace::OpenSceneActionCurveEditor(Panel& panel) {
    SceneActionState& action = panel.sceneAction;
    if (action.selectedKeyframes.size() != 2) {
        return;
    }
    const SceneActionKeyframeRef& first = action.selectedKeyframes[0];
    const SceneActionKeyframeRef& second = action.selectedKeyframes[1];
    if (first.objectId != second.objectId || first.channel != second.channel ||
        first.frame == second.frame) {
        return;
    }
    SceneActionClip* clip = CurrentSceneActionClip(action);
    if (!clip) {
        return;
    }
    const auto track = clip->tracks.find(first.objectId);
    if (track == clip->tracks.end() || first.channel < 0 ||
        static_cast<size_t>(first.channel) >= track->second.size()) {
        return;
    }
    const int frameA = std::min(first.frame, second.frame);
    const int frameB = std::max(first.frame, second.frame);
    const auto& keys = track->second[static_cast<size_t>(first.channel)];
    const auto left = std::find_if(keys.begin(), keys.end(),
                                   [&](const SceneActionKeyframe& key) {
                                       return key.frame == frameA;
                                   });
    const auto right = std::find_if(keys.begin(), keys.end(),
                                    [&](const SceneActionKeyframe& key) {
                                        return key.frame == frameB;
                                    });
    if (left == keys.end() || right == keys.end()) {
        return;
    }
    SceneActionCurveEditorState& editor = action.curveEditor;
    editor = SceneActionCurveEditorState{};
    editor.open = true;
    editor.objectId = first.objectId;
    editor.channel = first.channel;
    editor.frameA = frameA;
    editor.frameB = frameB;
    editor.interpolation = left->interpolation;
    editor.easing = std::clamp(left->easing, 0, 3);
    editor.equation.text =
        left->equation.empty() ? std::string("t") : left->equation;
    editor.equation.SelectAll();
    editor.equation.blinkStart = time_;
    action.renaming = false;
    action.fpsEditing = false;
    action.actionDropdownOpen = false;
}

bool EditorWorkspace::ApplySceneActionCurveEditor(Panel& panel, bool close) {
    SceneActionState& action = panel.sceneAction;
    SceneActionCurveEditorState& editor = action.curveEditor;
    if (!editor.open) {
        return false;
    }
    if (editor.interpolation == SceneActionInterpolation::Custom &&
        !SceneActionEquationValid(editor.equation.text)) {
        editor.error = "方程无效：变量 t，支持 + - * / ^ 及 sin/cos/sqrt/pow 等函数";
        return false;
    }
    SceneActionClip* clip = CurrentSceneActionClip(action);
    if (!clip) {
        editor.open = false;
        return false;
    }
    auto track = clip->tracks.find(editor.objectId);
    if (track == clip->tracks.end() || editor.channel < 0 ||
        static_cast<size_t>(editor.channel) >= track->second.size()) {
        editor.open = false;
        return false;
    }
    auto& keys = track->second[static_cast<size_t>(editor.channel)];
    // Blender stores interpolation on the key that starts a segment: the
    // selected pair A -> B edits A's outgoing segment. Any keys in between keep
    // their own interpolation untouched.
    const auto keyIt = std::find_if(keys.begin(), keys.end(),
                                    [&](const SceneActionKeyframe& key) {
                                        return key.frame == editor.frameA;
                                    });
    if (keyIt == keys.end()) {
        editor.open = false;
        return false;
    }
    const bool custom =
        editor.interpolation == SceneActionInterpolation::Custom;
    const int easing = std::clamp(editor.easing, 0, 3);
    bool changed = keyIt->interpolation != editor.interpolation ||
                   keyIt->easing != easing ||
                   (custom ? keyIt->equation != editor.equation.text
                           : !keyIt->equation.empty());
    keyIt->interpolation = editor.interpolation;
    keyIt->easing = easing;
    if (custom) {
        keyIt->equation = editor.equation.text;
    } else {
        keyIt->equation.clear();
    }
    editor.error.clear();
    if (close) {
        editor.open = false;
        editor.equationMouseSelecting = false;
    }
    if (changed) {
        MarkSceneDirty(panel);
        ApplySceneActionAnimation(panel);
    }
    return true;
}

bool EditorWorkspace::HandleSceneActionCurveOverlayInput(Panel& panel,
                                                         const UiInput& input) {
    SceneActionState& action = panel.sceneAction;
    SceneActionCurveEditorState& editor = action.curveEditor;
    if (!editor.open) {
        return false;
    }
    const SceneObject* activeObject = panel.scene.doc.FindObject(panel.scene.activeObject);
    const int boneCount = activeObject ? static_cast<int>(activeObject->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(panel), scale_, action.collapsed, boneCount);
    const SceneActionCurveLayoutRects curve =
        ComputeSceneActionCurveLayout(layout, panel.rect, scale_);
    if (curve.panel.w <= 0.0f || curve.panel.h <= 0.0f) {
        editor.open = false;
        editor.equationMouseSelecting = false;
        return false;
    }
    const int equationPx = Px(11.0f);
    const float equationPad = S(6.0f);
    const auto refreshEquation = [&]() {
        SceneActionRefreshTextScroll(editor.equation, editor.equationScrollX,
                                     curve.equationField, fonts_, equationPx, equationPad);
    };
    const auto selectEquationAll = [&]() {
        editor.interpolation = SceneActionInterpolation::Custom;
        if (editor.equation.text.empty()) {
            editor.equation.text = "t";
        }
        editor.equation.SelectAll();
        editor.equation.blinkStart = time_;
        editor.equationMouseSelecting = false;
        editor.equationScrollX = 0.0f;
        editor.error.clear();
        refreshEquation();
    };

    if (input.mousePressedRight) {
        editor.open = false;
        editor.equationMouseSelecting = false;
        editor.error.clear();
        return true;
    }
    if (input.mousePressed) {
        if (curve.closeButton.contains(mouseX_, mouseY_)) {
            editor.open = false;
            editor.equationMouseSelecting = false;
            editor.error.clear();
            return true;
        }
        if (curve.applyButton.contains(mouseX_, mouseY_)) {
            (void)ApplySceneActionCurveEditor(panel, true);
            return true;
        }
        for (int i = 0; i < kSceneActionCurvePresetCount; ++i) {
            if (!curve.presets[i].contains(mouseX_, mouseY_)) {
                continue;
            }
            const SceneActionInterpolation interpolation =
                kSceneActionCurvePresets[i].interpolation;
            if (interpolation == SceneActionInterpolation::Custom) {
                selectEquationAll();
            } else {
                editor.interpolation = interpolation;
                editor.equationMouseSelecting = false;
                editor.error.clear();
            }
            return true;
        }
        const int easing = [&]() {
            for (int i = 0; i < kSceneActionEasingCount; ++i) {
                if (curve.easingButtons[i].contains(mouseX_, mouseY_)) {
                    return i;
                }
            }
            return -1;
        }();
        if (easing >= 0) {
            // Disabled easing buttons still swallow the click instead of
            // dismissing the popup.
            if (SceneActionIsEasingCurve(editor.interpolation)) {
                editor.easing = easing;
            }
            return true;
        }
        if (curve.equationField.contains(mouseX_, mouseY_)) {
            if (editor.interpolation != SceneActionInterpolation::Custom) {
                editor.interpolation = SceneActionInterpolation::Custom;
                if (editor.equation.text.empty()) {
                    editor.equation.text = "t";
                }
                editor.equationScrollX = 0.0f;
            }
            const size_t clicked = SceneActionTextCaretFromMouse(
                editor.equation, curve.equationField, mouseX_, fonts_, equationPx,
                equationPad, editor.equationScrollX);
            if (input.shift) {
                editor.equation.caret = clicked;
            } else {
                editor.equation.SetCaret(clicked);
            }
            editor.equation.blinkStart = time_;
            editor.equationMouseSelecting = true;
            editor.error.clear();
            refreshEquation();
            return true;
        }
        // Clicking outside dismisses the floating editor without applying
        // pending preset changes, matching a lightweight popup.
        editor.open = false;
        editor.equationMouseSelecting = false;
        editor.error.clear();
        return true;
    }
    if (editor.equationMouseSelecting && input.mouseDown) {
        editor.equation.caret = SceneActionTextCaretFromMouse(
            editor.equation, curve.equationField, mouseX_, fonts_, equationPx,
            equationPad, editor.equationScrollX);
        editor.equation.blinkStart = time_;
        refreshEquation();
        return true;
    }
    if (input.mouseReleased) {
        editor.equationMouseSelecting = false;
        return true;
    }
    if (input.keys.empty() && input.chars.empty()) {
        if (editor.interpolation == SceneActionInterpolation::Custom) {
            refreshEquation();
        }
        return false;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        editor.open = false;
        editor.equationMouseSelecting = false;
        editor.error.clear();
        return true;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        (void)ApplySceneActionCurveEditor(panel, true);
        return true;
    }
    if (editor.interpolation == SceneActionInterpolation::Custom) {
        const std::string beforeText = editor.equation.text;
        const size_t beforeCaret = editor.equation.caret;
        const size_t beforeAnchor = editor.equation.anchor;
        TextEditLimits limits;
        limits.maxCodepoints = 160;
        limits.tabToSpace = false;
        bool changed = TextEditHandleKeys(editor.equation, input, limits);
        changed = TextEditHandleChars(editor.equation, input, limits) || changed;
        if (editor.equation.text != beforeText || editor.equation.caret != beforeCaret ||
            editor.equation.anchor != beforeAnchor) {
            editor.equation.blinkStart = time_;
        }
        if (changed) {
            editor.error.clear();
        }
        refreshEquation();
    }
    return true;
}

bool EditorWorkspace::HandleSceneActionOverlayInput(const UiInput& input) {
    const auto hasOverlay = [](const Panel& panel) {
        if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
            return false;
        }
        const SceneActionState& action = panel.sceneAction;
        return action.renaming || action.fpsEditing || action.endFrameEditing ||
               action.curveEditor.open;
    };
    Panel* panel = nullptr;
    if (Panel* active = FindPanel(activePanelId_); active && hasOverlay(*active)) {
        panel = active;
    }
    if (!panel) {
        for (auto& candidate : panels_) {
            if (hasOverlay(*candidate)) {
                panel = candidate.get();
                break;
            }
        }
    }
    if (!panel) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    const bool hasEvent = input.mousePressed || input.mousePressedRight ||
                          input.mouseDown || input.mouseReleased || !input.keys.empty() ||
                          !input.chars.empty() || std::fabs(input.scrollY) > 0.0001f;
    if (hasEvent) {
        // Presses inside a text field are consumed here before the general
        // panel dispatch, so explicitly focus the owning panel.
        activePanelId_ = panel->id;
    }
    const SceneObject* activeObject =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    const int boneCount =
        activeObject ? static_cast<int>(activeObject->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(*panel), scale_, action.collapsed, boneCount);

    if (action.curveEditor.open) {
        if (!hasEvent) {
            return false;
        }
        return HandleSceneActionCurveOverlayInput(*panel, input);
    }
    if (action.renaming) {
        const int px = Px(10.0f);
        const float padX = S(6.0f);
        const auto refresh = [&]() {
            SceneActionRefreshTextScroll(action.renameEdit, action.renameScrollX,
                                         layout.actionButton, fonts_, px, padX);
        };
        const auto cancel = [&]() {
            action.renaming = false;
            action.renameMouseSelecting = false;
            action.renameError = false;
        };
        if (input.mousePressedRight) {
            cancel();
            return true;
        }
        if (input.mousePressed) {
            if (layout.valid && layout.actionButton.contains(mouseX_, mouseY_)) {
                const size_t clicked = SceneActionTextCaretFromMouse(
                    action.renameEdit, layout.actionButton, mouseX_, fonts_, px,
                    padX, action.renameScrollX);
                if (input.shift) {
                    action.renameEdit.caret = clicked;
                } else {
                    action.renameEdit.SetCaret(clicked);
                }
                action.renameEdit.blinkStart = time_;
                action.renameMouseSelecting = true;
                action.renameError = false;
                refresh();
                return true;
            }
            // Clicking elsewhere commits a valid name. Empty or duplicate names
            // are discarded on blur so the click can still reach its target.
            if (!CommitSceneActionRename(*panel)) {
                cancel();
            }
            action.renameMouseSelecting = false;
            return false;
        }
        if (action.renameMouseSelecting && input.mouseDown) {
            action.renameEdit.caret = SceneActionTextCaretFromMouse(
                action.renameEdit, layout.actionButton, mouseX_, fonts_, px,
                padX, action.renameScrollX);
            action.renameEdit.blinkStart = time_;
            refresh();
            return true;
        }
        if (input.mouseReleased) {
            action.renameMouseSelecting = false;
            return true;
        }
        if (input.keys.empty() && input.chars.empty()) {
            refresh();
            return false;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            cancel();
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            (void)CommitSceneActionRename(*panel);
            return true;
        }
        const std::string beforeText = action.renameEdit.text;
        const size_t beforeCaret = action.renameEdit.caret;
        const size_t beforeAnchor = action.renameEdit.anchor;
        TextEditLimits limits;
        limits.maxCodepoints = 48;
        limits.tabToSpace = false;
        bool changed = TextEditHandleKeys(action.renameEdit, input, limits);
        changed = TextEditHandleChars(action.renameEdit, input, limits) || changed;
        if (action.renameEdit.text != beforeText ||
            action.renameEdit.caret != beforeCaret ||
            action.renameEdit.anchor != beforeAnchor) {
            action.renameEdit.blinkStart = time_;
        }
        if (changed) {
            action.renameError = false;
        }
        refresh();
        return true;
    }
    if (action.fpsEditing) {
        const int px = Px(10.0f);
        const float padX = S(6.0f);
        const auto refresh = [&]() {
            SceneActionRefreshTextScroll(action.fpsEdit, action.fpsScrollX,
                                         layout.fpsValue, fonts_, px, padX);
        };
        const auto cancel = [&]() {
            action.fpsEditing = false;
            action.fpsMouseSelecting = false;
        };
        if (input.mousePressedRight) {
            CommitSceneActionFps(*panel);
            return true;
        }
        if (input.mousePressed) {
            if (layout.valid && layout.fpsValue.contains(mouseX_, mouseY_)) {
                const size_t clicked = SceneActionTextCaretFromMouse(
                    action.fpsEdit, layout.fpsValue, mouseX_, fonts_, px, padX,
                    action.fpsScrollX);
                if (input.shift) {
                    action.fpsEdit.caret = clicked;
                } else {
                    action.fpsEdit.SetCaret(clicked);
                }
                action.fpsEdit.blinkStart = time_;
                action.fpsMouseSelecting = true;
                refresh();
                return true;
            }
            CommitSceneActionFps(*panel);
            return false;
        }
        if (action.fpsMouseSelecting && input.mouseDown) {
            action.fpsEdit.caret = SceneActionTextCaretFromMouse(
                action.fpsEdit, layout.fpsValue, mouseX_, fonts_, px, padX,
                action.fpsScrollX);
            action.fpsEdit.blinkStart = time_;
            refresh();
            return true;
        }
        if (input.mouseReleased) {
            action.fpsMouseSelecting = false;
            return true;
        }
        if (input.keys.empty() && input.chars.empty()) {
            refresh();
            return false;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            cancel();
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            CommitSceneActionFps(*panel);
            return true;
        }
        const std::string beforeText = action.fpsEdit.text;
        const size_t beforeCaret = action.fpsEdit.caret;
        const size_t beforeAnchor = action.fpsEdit.anchor;
        TextEditLimits limits;
        limits.maxCodepoints = 3;
        limits.tabToSpace = false;
        (void)TextEditHandleKeys(action.fpsEdit, input, limits);
        (void)TextEditHandleChars(action.fpsEdit, input, limits);
        SceneActionFilterDigits(action.fpsEdit);
        if (action.fpsEdit.text != beforeText || action.fpsEdit.caret != beforeCaret ||
            action.fpsEdit.anchor != beforeAnchor) {
            action.fpsEdit.blinkStart = time_;
        }
        refresh();
        return true;
    }
    if (action.endFrameEditing) {
        const int px = Px(10.0f);
        const float padX = S(6.0f);
        const auto refresh = [&]() {
            SceneActionRefreshTextScroll(action.endFrameEdit, action.endFrameScrollX,
                                         layout.endValue, fonts_, px, padX);
        };
        const auto cancel = [&]() {
            action.endFrameEditing = false;
            action.endFrameMouseSelecting = false;
        };
        if (input.mousePressedRight) {
            CommitSceneActionEndFrame(*panel);
            return true;
        }
        if (input.mousePressed) {
            if (layout.valid && layout.endValue.contains(mouseX_, mouseY_)) {
                const size_t clicked = SceneActionTextCaretFromMouse(
                    action.endFrameEdit, layout.endValue, mouseX_, fonts_, px, padX,
                    action.endFrameScrollX);
                if (input.shift) {
                    action.endFrameEdit.caret = clicked;
                } else {
                    action.endFrameEdit.SetCaret(clicked);
                }
                action.endFrameEdit.blinkStart = time_;
                action.endFrameMouseSelecting = true;
                refresh();
                return true;
            }
            CommitSceneActionEndFrame(*panel);
            return false;
        }
        if (action.endFrameMouseSelecting && input.mouseDown) {
            action.endFrameEdit.caret = SceneActionTextCaretFromMouse(
                action.endFrameEdit, layout.endValue, mouseX_, fonts_, px, padX,
                action.endFrameScrollX);
            action.endFrameEdit.blinkStart = time_;
            refresh();
            return true;
        }
        if (input.mouseReleased) {
            action.endFrameMouseSelecting = false;
            return true;
        }
        if (input.keys.empty() && input.chars.empty()) {
            refresh();
            return false;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            cancel();
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            CommitSceneActionEndFrame(*panel);
            return true;
        }
        const std::string beforeText = action.endFrameEdit.text;
        const size_t beforeCaret = action.endFrameEdit.caret;
        const size_t beforeAnchor = action.endFrameEdit.anchor;
        TextEditLimits limits;
        limits.maxCodepoints = 3;
        limits.tabToSpace = false;
        (void)TextEditHandleKeys(action.endFrameEdit, input, limits);
        (void)TextEditHandleChars(action.endFrameEdit, input, limits);
        SceneActionFilterDigits(action.endFrameEdit);
        if (action.endFrameEdit.text != beforeText ||
            action.endFrameEdit.caret != beforeCaret ||
            action.endFrameEdit.anchor != beforeAnchor) {
            action.endFrameEdit.blinkStart = time_;
        }
        refresh();
        return true;
    }
    return false;
}

bool EditorWorkspace::HandleSceneActionKeys(const UiInput& input) {
    if (press_.kind != PressKind::None || input.mousePressed ||
        input.mousePressedRight || draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
        outlinerDragPanelId_ >= 0 || activeSplitter_.node != nullptr ||
        activeSceneSplitter_.panelId >= 0 || activeSceneSideSplitter_.panelId >= 0 ||
        activeSceneUvSplitter_.panelId >= 0 || activeSceneActionSplitter_.panelId >= 0) {
        return false;
    }
    Panel* panel = nullptr;
    if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
        if (hovered->type == PanelType::SceneEditor && hovered->scene.loaded) {
            const Rect dock = SceneActionDockRect(*hovered);
            if (dock.w > 0.0f && dock.contains(mouseX_, mouseY_)) {
                panel = hovered;
            }
        }
    }
    if (!panel) {
        panel = FindPanel(activePanelId_);
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    // Text fields and the curve popup are normally consumed earlier by
    // HandleSceneActionOverlayInput; never let shortcuts leak past them.
    if (action.renaming || action.fpsEditing || action.endFrameEditing ||
        action.curveEditor.open) {
        return true;
    }
    if (action.actionDropdownOpen) {
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            action.actionDropdownOpen = false;
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            action.actionDropdownOpen = false;
            return true;
        }
        const int count = static_cast<int>(action.actions.size());
        const int first = SceneActionDropdownFirstIndex(action);
        const int visible = std::min(count - first, kSceneActionDropdownMaxItems);
        if ((ContainsKey(input, GLFW_KEY_DOWN) || ContainsKey(input, GLFW_KEY_UP)) &&
            visible > 0) {
            const int delta = ContainsKey(input, GLFW_KEY_DOWN) ? 1 : -1;
            if (action.currentAction < first || action.currentAction >= first + visible) {
                action.currentAction = first;
            } else {
                action.currentAction =
                    first + (action.currentAction - first + delta + visible) % visible;
            }
            action.actionDropdownFirst = first;
            return true;
        }
        if (input.ctrl || input.alt) {
            return true;
        }
    }
    if (input.ctrl || input.alt) {
        return false;
    }
    if (ContainsKey(input, GLFW_KEY_SPACE)) {
        action.playing = !action.playing;
        if (action.playing) {
            // UI playback follows the current viewport/outliner selection;
            // scripted PlaySceneAction keeps its explicit recursive root.
            action.playingObjectIds.clear();
        }
        action.lastPlayTime = -1.0;
        return true;
    }
    if (ContainsKey(input, GLFW_KEY_I)) {
        action.playing = false;
        action.lastPlayTime = -1.0;
        InsertSceneActionKeyframes(*panel);
        return true;
    }
    if (ContainsKey(input, GLFW_KEY_DELETE) && !action.selectedKeyframes.empty() &&
        !action.actionDropdownOpen) {
        action.playing = false;
        action.lastPlayTime = -1.0;
        DeleteSelectedSceneActionKeyframes(*panel);
        return true;
    }
    if (ContainsKey(input, GLFW_KEY_T)) {
        OpenSceneActionCurveEditor(*panel);
        if (action.curveEditor.open) {
            action.playing = false;
            action.lastPlayTime = -1.0;
        }
        return action.curveEditor.open;
    }
    if (ContainsKey(input, GLFW_KEY_LEFT) || ContainsKey(input, GLFW_KEY_RIGHT)) {
        const double step = input.shift ? 6.0 : 1.0;
        const double delta = ContainsKey(input, GLFW_KEY_RIGHT) ? step : -step;
        action.playing = false;
        action.lastPlayTime = -1.0;
        action.playhead = std::clamp(action.playhead + delta, 0.0,
                                     static_cast<double>(kSceneActionMaxFrame));
        action.playingObjectIds.clear();
        ApplySceneActionAnimation(*panel);
        return true;
    }
    return false;
}

void EditorWorkspace::HandleSceneActionPress(Panel& panel, const UiInput& input) {
    (void)input;
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneActionState& action = panel.sceneAction;
    const SceneObject* activeObject = panel.scene.doc.FindObject(panel.scene.activeObject);
    const int boneCount = activeObject ? static_cast<int>(activeObject->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(panel), scale_, action.collapsed, boneCount);
    if (!layout.valid) {
        return;
    }
    if (action.collapsed) {
        action.collapsed = false;
        return;
    }
    if (layout.playButton.contains(mouseX_, mouseY_)) {
        action.playing = !action.playing;
        if (action.playing) {
            action.playingObjectIds.clear();
            if (!CurrentSceneActionClip(action) && panel.scene.activeObject >= 0) {
                (void)EnsureSceneActionClip(panel);
            }
        }
        action.lastPlayTime = -1.0;
        return;
    }
    if (layout.keyButton.contains(mouseX_, mouseY_)) {
        action.playing = false;
        InsertSceneActionKeyframes(panel);
        return;
    }
    if (action.actionDropdownOpen) {
        const int count = static_cast<int>(action.actions.size());
        const int first = SceneActionDropdownFirstIndex(action);
        const int visible = std::min(count - first, kSceneActionDropdownMaxItems);
        for (int i = 0; i < visible; ++i) {
            const Rect item = SceneActionDropdownItemRect(layout, scale_, i);
            if (item.contains(mouseX_, mouseY_)) {
                action.currentAction = first + i;
                action.actionDropdownOpen = false;
                action.renaming = false;
                return;
            }
        }
        const Rect dropdown =
            SceneActionDropdownPanelRect(layout, scale_, visible);
        if (dropdown.w > 0.0f && dropdown.contains(mouseX_, mouseY_)) {
            action.actionDropdownOpen = false;
            return;
        }
        action.actionDropdownOpen = false;
        if (layout.actionButton.contains(mouseX_, mouseY_)) {
            return;
        }
    }
    if (layout.actionButton.contains(mouseX_, mouseY_)) {
        if (action.actions.empty()) {
            (void)CreateSceneAction(panel.id);
        }
        action.actionDropdownOpen = !action.actionDropdownOpen;
        action.actionDropdownFirst = 0;
        action.renaming = false;
        return;
    }
    if (layout.fpsValue.contains(mouseX_, mouseY_)) {
        SceneActionClip* current = CurrentSceneActionClip(action);
        if (!current && panel.scene.activeObject >= 0) {
            current = &EnsureSceneActionClip(panel);
        }
        if (current) {
            action.fpsEditing = true;
            action.fpsEdit.text = std::to_string(std::clamp(current->fps, 1, 240));
            action.fpsEdit.SelectAll();
            action.fpsEdit.blinkStart = time_;
            action.fpsScrollX = 0.0f;
            action.fpsMouseSelecting = false;
            action.endFrameEditing = false;
            action.endFrameMouseSelecting = false;
            action.renaming = false;
            action.renameMouseSelecting = false;
            action.actionDropdownOpen = false;
            action.curveEditor.open = false;
        }
        return;
    }
    if (layout.endValue.contains(mouseX_, mouseY_)) {
        SceneActionClip* current = CurrentSceneActionClip(action);
        if (!current && panel.scene.activeObject >= 0) {
            current = &EnsureSceneActionClip(panel);
        }
        if (current) {
            action.endFrameEditing = true;
            action.endFrameEdit.text =
                std::to_string(std::clamp(current->endFrame, 1,
                                          static_cast<int>(kSceneActionMaxFrame)));
            action.endFrameEdit.SelectAll();
            action.endFrameEdit.blinkStart = time_;
            action.endFrameScrollX = 0.0f;
            action.endFrameMouseSelecting = false;
            action.renaming = false;
            action.renameMouseSelecting = false;
            action.fpsEditing = false;
            action.fpsMouseSelecting = false;
            action.actionDropdownOpen = false;
            action.curveEditor.open = false;
        }
        return;
    }
    if (layout.newButton.contains(mouseX_, mouseY_)) {
        (void)CreateSceneAction(panel.id);
        return;
    }
    if (layout.renameButton.contains(mouseX_, mouseY_)) {
        if (const SceneActionClip* clip = CurrentSceneActionClip(action)) {
            action.renaming = true;
            action.renameEdit.text = clip->name;
            action.renameEdit.SelectAll();
            action.renameEdit.blinkStart = time_;
            action.renameScrollX = 0.0f;
            action.renameMouseSelecting = false;
            action.renameError = false;
            action.renameOriginal = clip->name;
            action.fpsEditing = false;
            action.fpsMouseSelecting = false;
            action.endFrameEditing = false;
            action.endFrameMouseSelecting = false;
            action.actionDropdownOpen = false;
            action.curveEditor.open = false;
        }
        return;
    }
    if (layout.deleteButton.contains(mouseX_, mouseY_)) {
        if (const SceneActionClip* clip = CurrentSceneActionClip(action)) {
            (void)DeleteSceneAction(panel.id, clip->name);
        }
        return;
    }
    if (layout.objectRow.contains(mouseX_, mouseY_)) {
        action.selectedChannel = -1;
        return;
    }
    for (size_t i = 0; i < layout.channelRows.size(); ++i) {
        if (layout.channelRows[i].h > 0.0f &&
            layout.channelRows[i].contains(mouseX_, mouseY_)) {
            action.selectedChannel = static_cast<int>(i);
            return;
        }
    }
    if (layout.timeline.w > 0.0f && layout.timeline.contains(mouseX_, mouseY_)) {
        // Keyframe diamonds take precedence over scrubbing. Click selects one
        // key; Ctrl/Shift-click adds or removes a key so T can compare two.
        const SceneActionClip* clip = CurrentSceneActionClip(action);
        bool hitKey = false;
        SceneActionKeyframeRef hitRef{};
        if (clip && activeObject) {
            const auto track = clip->tracks.find(activeObject->id);
            if (track != clip->tracks.end()) {
                const float half = std::max(2.6f, std::min(S(4.2f), layout.rowHeight * 0.3f));
                const float hitRadius = std::max(S(7.0f), half + S(3.0f));
                float bestDistance = hitRadius;
                for (size_t c = 0; c < layout.channelRows.size() &&
                                   c < track->second.size(); ++c) {
                    const Rect& row = layout.channelRows[c];
                    if (row.h <= 0.5f) {
                        continue;
                    }
                    for (const SceneActionKeyframe& key : track->second[c]) {
                        const float dx =
                            std::fabs(mouseX_ - SceneActionTimelineX(layout.timeline, key.frame));
                        const float dy = std::fabs(mouseY_ - row.center().y);
                        const float distance = dx + dy;
                        if (distance <= bestDistance) {
                            bestDistance = distance;
                            hitKey = true;
                            hitRef = {activeObject->id, static_cast<int>(c), key.frame};
                        }
                    }
                }
            }
        }
        if (hitKey) {
            const auto selected = std::find_if(
                action.selectedKeyframes.begin(), action.selectedKeyframes.end(),
                [&](const SceneActionKeyframeRef& ref) {
                    return ref.objectId == hitRef.objectId && ref.channel == hitRef.channel &&
                           ref.frame == hitRef.frame;
                });
            if (input.ctrl || input.shift) {
                if (selected != action.selectedKeyframes.end()) {
                    action.selectedKeyframes.erase(selected);
                } else {
                    action.selectedKeyframes.push_back(hitRef);
                }
            } else {
                action.selectedKeyframes.clear();
                action.selectedKeyframes.push_back(hitRef);
            }
            action.playing = false;
            action.lastPlayTime = -1.0;
            action.scrubbing = false;
            action.playingObjectIds.clear();
            action.playhead = static_cast<double>(hitRef.frame);
            ApplySceneActionAnimation(panel);
            return;
        }
        action.selectedKeyframes.clear();
        action.playing = false;
        action.lastPlayTime = -1.0;
        action.scrubbing = true;
        action.playingObjectIds.clear();
        action.playhead = SceneActionFrameAtX(layout.timeline, mouseX_);
        ApplySceneActionAnimation(panel);
    }
}

void EditorWorkspace::DrawSceneActionEditor(DrawList& drawList, Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    const Rect dock = SceneActionDockRect(panel);
    if (dock.w <= 0.0f || dock.h <= 0.0f) {
        return;
    }
    SceneActionState& action = panel.sceneAction;
    const SceneObject* activeObject = panel.scene.doc.FindObject(panel.scene.activeObject);
    const int boneCount = activeObject ? static_cast<int>(activeObject->bones.size()) : 0;
    const SceneActionLayoutRects layout =
        ComputeSceneActionLayout(dock, scale_, action.collapsed, boneCount);
    if (!layout.valid) {
        return;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(action);
    const auto channelsEnd = clip ? clip->tracks.end() : decltype(clip->tracks.end()){};
    const auto channels =
        activeObject && clip ? clip->tracks.find(activeObject->id) : channelsEnd;
    const bool hasChannels = clip && channels != clip->tracks.end();
    const int currentFrame =
        static_cast<int>(std::llround(std::clamp(action.playhead, 0.0,
                                                 static_cast<double>(kSceneActionMaxFrame))));
    const bool mouseInDock = dock.contains(mouseX_, mouseY_) && modal_.kind == ModalKind::None &&
                             !actionMenu_.open;

    // Dock background, header strip and top divider.
    drawList.AddRect(dock, theme_.contentBg);
    drawList.AddRect(layout.header, theme_.navBg);
    drawList.AddRect({dock.x, dock.y, dock.w, std::max(1.0f, S(1.0f))}, theme_.divider);

    // Header title with the active object name and current frame.
    const int titlePx = Px(12.0f);
    std::string title = "动作编辑器";
    if (action.collapsed) {
        title += "  ·  点击展开";
        if (activeObject) {
            title += "  ·  " + activeObject->name;
        }
    } else if (activeObject) {
        title += "  ·  " + activeObject->name + "  ·  帧 " + std::to_string(currentFrame);
    } else {
        title += "  ·  未选择物体";
    }
    if (!action.collapsed) {
        const size_t selectedKeys = action.selectedKeyframes.size();
        if (selectedKeys == 1) {
            title += "  ·  已选 1 个关键帧（Ctrl/Shift 加选 · Delete 删除）";
        } else if (selectedKeys == 2) {
            title += "  ·  已选 2 个关键帧（T 曲线 · Delete 删除）";
        } else if (selectedKeys > 2) {
            title += "  ·  已选 " + std::to_string(selectedKeys) + " 个关键帧（Delete 删除）";
        }
    }
    const float titleX = layout.header.x + S(10.0f);
    const float titleRight = std::max(titleX + S(16.0f), layout.actionButton.x - S(8.0f));
    drawList.AddTextEllipsized(fonts_, titleX,
                               BaselineInRect(layout.header, kFaceBold, titlePx), title,
                               kFaceBold, titlePx, theme_.text, titleRight - titleX);

    // Header buttons: action selector, new / rename / delete action, play and
    // insert keyframe.
    const auto drawHeaderButton = [&](const Rect& rect, const std::string& label, bool active,
                                      bool hot) {
        if (rect.w <= 1.0f || rect.h <= 1.0f) {
            return;
        }
        const Color bg = active ? WithAlpha(theme_.accent, 235)
                                : (hot ? theme_.menuHover : theme_.fieldBg);
        drawList.AddRoundedRect(rect, S(5.0f), bg);
        drawList.AddRoundedRectOutline(rect, S(5.0f), std::max(1.0f, S(1.0f)),
                                       active ? theme_.accent : theme_.fieldBorder);
        const int px = Px(10.0f);
        const float textW =
            std::min(fonts_.Measure(label, kFaceBold, px), rect.w - S(8.0f));
        if (textW > 0.0f) {
            drawList.AddTextEllipsized(
                fonts_, rect.center().x - textW * 0.5f, BaselineInRect(rect, kFaceBold, px),
                label, kFaceBold, px, active ? theme_.accentText : theme_.text,
                rect.w - S(8.0f));
        }
    };
    // Standard single-line text field used by action rename, FPS and the
    // custom equation. It supports selection highlighting, horizontal scroll
    // and a blinking caret just like the explorer/property inputs.
    const auto drawTextField = [&](const Rect& field, const TextEditState& state,
                                   float scrollX, int px, bool error,
                                   const std::string& placeholder) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        drawList.AddRoundedRect(field, S(5.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                       error ? theme_.danger : theme_.fieldBorderFocus);
        const float padX = S(6.0f);
        const float textStart = field.x + padX - scrollX;
        const float baseline = BaselineInRect(field, kFaceRegular, px);
        drawList.SetScissor(field.inset(S(1.0f)));
        if (state.text.empty() && !placeholder.empty()) {
            drawList.AddTextEllipsized(fonts_, field.x + padX, baseline, placeholder,
                                       kFaceRegular, px, theme_.textFaint,
                                       std::max(0.0f, field.w - padX * 2.0f));
        }
        if (!state.text.empty() && state.HasSelection()) {
            const float startX = textStart + fonts_.MeasurePrefix(
                state.text, state.SelectionStart(), kFaceRegular, px);
            const float endX = textStart + fonts_.MeasurePrefix(
                state.text, state.SelectionEnd(), kFaceRegular, px);
            if (endX > startX) {
                drawList.AddRect({startX, field.y + S(3.0f), endX - startX,
                                  field.h - S(6.0f)},
                                 WithAlpha(theme_.accent, 78));
            }
        }
        if (!state.text.empty()) {
            drawList.AddText(fonts_, textStart, baseline, state.text, kFaceRegular, px,
                             theme_.text);
        }
        if (SceneActionCaretVisible(time_, state.blinkStart)) {
            const float caretX = textStart + fonts_.MeasurePrefix(
                state.text, state.caret, kFaceRegular, px);
            drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                              field.h - S(8.0f)},
                             theme_.accent);
        }
        drawList.ResetScissor();
    };
    if (action.renaming) {
        drawTextField(layout.actionButton, action.renameEdit, action.renameScrollX,
                      Px(10.0f), action.renameError, "动作名");
    } else if (layout.actionButton.w > 1.0f && layout.actionButton.h > 1.0f) {
        // Action selector: styled like a combo box with a downward chevron.
        const std::string actionLabel = clip ? clip->name : std::string("无动作");
        const Rect& rect = layout.actionButton;
        const bool hovered = mouseInDock && rect.contains(mouseX_, mouseY_);
        const bool open = action.actionDropdownOpen;
        const Color bg = (open || hovered) ? theme_.menuHover : theme_.fieldBg;
        drawList.AddRoundedRect(rect, S(5.0f), bg);
        drawList.AddRoundedRectOutline(rect, S(5.0f), std::max(1.0f, S(1.0f)),
                                       open ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const int px = Px(10.0f);
        const float chevronSize = S(12.0f);
        const Rect chevron{rect.right() - chevronSize - S(5.0f),
                           rect.center().y - chevronSize * 0.5f, chevronSize, chevronSize};
        const float textMax = std::max(0.0f, chevron.x - rect.x - S(8.0f));
        drawList.AddTextEllipsized(fonts_, rect.x + S(8.0f),
                                   BaselineInRect(rect, kFaceBold, px), actionLabel,
                                   kFaceBold, px, theme_.text, textMax);
        icons::Chevron(drawList, chevron, action.actionDropdownOpen,
                       theme_.textDim);
    }
    if (action.fpsEditing) {
        drawTextField(layout.fpsValue, action.fpsEdit, action.fpsScrollX, Px(10.0f),
                      false, "FPS");
    } else if (layout.fpsValue.w > 1.0f && layout.fpsValue.h > 1.0f) {
        const Rect& field = layout.fpsValue;
        const bool hovered = mouseInDock && field.contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None && !actionMenu_.open;
        drawList.AddRoundedRect(field, S(5.0f),
                                hovered ? theme_.menuHover : theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                       hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const int px = Px(10.0f);
        const std::string fpsLabel =
            std::to_string(std::clamp(clip ? clip->fps : kSceneActionFps, 1, 240)) + " FPS";
        drawList.AddTextEllipsized(
            fonts_, field.x + S(6.0f), BaselineInRect(field, kFaceRegular, px), fpsLabel,
            kFaceRegular, px, clip ? theme_.text : theme_.textFaint,
            std::max(0.0f, field.w - S(12.0f)));
    }
    if (action.endFrameEditing) {
        drawTextField(layout.endValue, action.endFrameEdit, action.endFrameScrollX, Px(10.0f),
                      false, "结束帧");
    } else if (layout.endValue.w > 1.0f && layout.endValue.h > 1.0f) {
        const Rect& field = layout.endValue;
        const bool hovered = mouseInDock && field.contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None && !actionMenu_.open;
        drawList.AddRoundedRect(field, S(5.0f),
                                hovered ? theme_.menuHover : theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                       hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const int px = Px(10.0f);
        const int endFrame = std::clamp(
            clip ? clip->endFrame : static_cast<int>(kSceneActionMaxFrame), 1,
            static_cast<int>(kSceneActionMaxFrame));
        const std::string endLabel = "结束 " + std::to_string(endFrame);
        drawList.AddTextEllipsized(
            fonts_, field.x + S(6.0f), BaselineInRect(field, kFaceRegular, px), endLabel,
            kFaceRegular, px, clip ? theme_.text : theme_.textFaint,
            std::max(0.0f, field.w - S(12.0f)));
    }
    drawHeaderButton(layout.newButton, "新建", false,
                     mouseInDock && layout.newButton.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.renameButton, "改名", action.renaming,
                     mouseInDock && layout.renameButton.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.deleteButton, "删除", false,
                     mouseInDock && layout.deleteButton.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.playButton, action.playing ? "暂停" : "播放", action.playing,
                     mouseInDock && layout.playButton.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.keyButton, "关键帧", false,
                     mouseInDock && layout.keyButton.contains(mouseX_, mouseY_));

    // Splitter highlight on the dock's top edge.
    if (activeSceneActionSplitter_.panelId == panel.id ||
        hoverSceneActionSplitterPanelId_ == panel.id) {
        const bool active = activeSceneActionSplitter_.panelId == panel.id;
        const float lineH = active ? S(2.0f) : S(1.5f);
        drawList.AddRect({dock.x, dock.y - lineH * 0.5f, dock.w, lineH},
                         WithAlpha(theme_.accent, active ? 255 : 180));
    }

    if (action.collapsed || layout.timeline.w <= 1.0f || layout.timeline.h <= 1.0f) {
        return;
    }

    // Left channel list and right timeline backgrounds.
    drawList.AddRect(layout.list, theme_.contentBg);
    drawList.AddRect(layout.timeline, theme_.editorBg);
    drawList.AddRect({layout.timeline.x, layout.timeline.y, std::max(1.0f, S(1.0f)),
                      layout.timeline.h},
                     theme_.divider);
    drawList.AddRect({dock.x, layout.header.bottom(), dock.w,
                      std::max(1.0f, S(1.0f))},
                     theme_.divider);

    const float rowH = layout.rowHeight;
    const int rowPx = Px(10.0f);

    // Object row (selects all channels).
    const bool objectRowSelected = action.selectedChannel < 0;
    if (objectRowSelected) {
        drawList.AddRect(layout.objectRow, theme_.rowHover);
    } else if (mouseInDock && layout.objectRow.contains(mouseX_, mouseY_)) {
        drawList.AddRect(layout.objectRow, WithAlpha(theme_.rowHover, 140));
    }
    drawList.AddRect({layout.objectRow.x, layout.objectRow.y, S(2.0f), layout.objectRow.h},
                     objectRowSelected ? theme_.accent : WithAlpha(theme_.accent, 90));
    drawList.AddTextEllipsized(
        fonts_, layout.objectRow.x + S(10.0f),
        BaselineInRect(layout.objectRow, kFaceBold, rowPx),
        activeObject ? activeObject->name : std::string("未选择物体"), kFaceBold, rowPx,
        activeObject ? theme_.text : theme_.textFaint, layout.objectRow.w - S(18.0f));

    // Transform channel rows followed by one 3-axis rotation row per bone.
    for (size_t i = 0; i < layout.channelRows.size(); ++i) {
        const Rect& row = layout.channelRows[i];
        if (row.h <= 0.5f) {
            continue;
        }
        const bool selected = action.selectedChannel == static_cast<int>(i);
        if (selected) {
            drawList.AddRect(row, WithAlpha(theme_.accent, 46));
            drawList.AddRect({row.x, row.y, S(2.0f), row.h}, theme_.accent);
        } else if (mouseInDock && row.contains(mouseX_, mouseY_)) {
            drawList.AddRect(row, WithAlpha(theme_.rowHover, 150));
        }
        const Color labelColor = selected ? theme_.accent
                                          : (activeObject ? theme_.textDim : theme_.textFaint);
        drawList.AddTextEllipsized(fonts_, row.x + S(14.0f),
                                   BaselineInRect(row, kFaceRegular, rowPx),
                                   SceneActionChannelLabel(activeObject,
                                                           static_cast<int>(i)),
                                   kFaceRegular, rowPx, labelColor, row.w - S(36.0f));
        // Small diamond indicator when this channel holds a key at the playhead.
        if (hasChannels && i < channels->second.size()) {
            const auto& keys = channels->second[i];
            const bool onKey = std::any_of(
                keys.begin(), keys.end(),
                [&](const SceneActionKeyframe& key) { return key.frame == currentFrame; });
            if (onKey) {
                const Color dotColor{0xE8, 0xB3, 0x4D, 255};
                DrawSceneActionDiamond(drawList,
                                       {row.right() - S(12.0f), row.center().y},
                                       std::max(2.0f, S(3.4f)), selected ? theme_.accent : dotColor);
            }
        }
    }

    // Timeline row separators.
    const float timelineBottom = layout.timeline.bottom();
    const int rowDivisions = static_cast<int>(layout.channelRows.size()) + 1;
    for (int i = 1; i < rowDivisions; ++i) {
        const float y = layout.timeline.y + rowH * static_cast<float>(i);
        if (y < timelineBottom) {
            drawList.AddRect({layout.timeline.x, y, layout.timeline.w,
                              std::max(1.0f, S(1.0f))},
                             WithAlpha(theme_.divider, 90));
        }
    }

    // Time ruler driven by this action's FPS. Major ticks are whole fractions
    // of a second (1s == fps frames), with four minor subdivisions each; the
    // step automatically gets finer for short durations and coarser for long.
    drawList.AddRect(layout.ruler, theme_.navBg);
    drawList.AddRect({layout.ruler.x, layout.ruler.bottom(), layout.ruler.w,
                      std::max(1.0f, S(1.0f))},
                     theme_.divider);
    const int tickPx = Px(8.0f);
    const double rulerFps = static_cast<double>(
        std::clamp(clip ? clip->fps : kSceneActionFps, 1, 240));
    const double rulerDuration = static_cast<double>(kSceneActionMaxFrame) / rulerFps;
    const double majorStepSeconds = SceneActionRulerMajorStepSeconds(
        rulerDuration, SceneActionRulerMaxIntervals(layout.timeline.w, scale_));
    constexpr int kMinorTicksPerMajor = 4;
    const double tickStepSeconds = majorStepSeconds / kMinorTicksPerMajor;
    const int tickCount = std::max(
        1, static_cast<int>(std::ceil(rulerDuration / tickStepSeconds - 1.0e-9)));
    for (int tick = 0; tick <= tickCount; ++tick) {
        const double tickSeconds = static_cast<double>(tick) * tickStepSeconds;
        const double frame = tickSeconds * rulerFps;
        if (frame > static_cast<double>(kSceneActionMaxFrame) + 1.0e-4) {
            break;
        }
        const float x = SceneActionTimelineX(layout.timeline, frame);
        const bool major = (tick % kMinorTicksPerMajor) == 0;
        const float tickH = major ? std::min(S(9.0f), layout.ruler.h * 0.5f)
                                  : std::min(S(5.0f), layout.ruler.h * 0.3f);
        drawList.AddLine({x, layout.ruler.bottom() - tickH}, {x, layout.ruler.bottom()},
                         std::max(1.0f, S(1.0f)),
                         major ? theme_.textDim : theme_.textFaint);
        if (major && tick > 0) {
            drawList.AddRect({x, layout.timeline.y + layout.ruler.h, std::max(1.0f, S(1.0f)),
                              std::max(0.0f, timelineBottom - (layout.timeline.y + layout.ruler.h))},
                             WithAlpha(theme_.divider, 110));
        }
        if (major) {
            const std::string label =
                SceneActionRulerTimeLabel(tickSeconds, majorStepSeconds);
            const float width = fonts_.Measure(label, kFaceRegular, tickPx);
            float textX = x + S(3.0f);
            if (textX + width > layout.ruler.right() - S(2.0f)) {
                textX = layout.ruler.right() - S(2.0f) - width;
            }
            drawList.AddText(fonts_, textX,
                             BaselineInRect(layout.ruler, kFaceRegular, tickPx), label,
                             kFaceRegular, tickPx, theme_.textDim);
        }
    }

    // The editable end frame ends the active playback range. Area to the right
    // of it is dimmed but remains available for adding keys and extending the
    // range again later.
    if (clip) {
        const int endFrame = std::clamp(clip->endFrame, 1,
                                        static_cast<int>(kSceneActionMaxFrame));
        const float endX = SceneActionTimelineX(layout.timeline,
                                                static_cast<double>(endFrame));
        const float bodyTop = layout.timeline.y + layout.ruler.h;
        if (endX < layout.timeline.right() - 1.0f) {
            drawList.AddRect({endX, bodyTop, layout.timeline.right() - endX,
                              std::max(0.0f, timelineBottom - bodyTop)},
                             Color{0, 0, 0, 92});
        }
        drawList.AddLine({endX, bodyTop}, {endX, timelineBottom},
                         std::max(1.5f, S(1.6f)), WithAlpha(theme_.accent, 235));
        drawList.AddRect({endX - S(3.0f), layout.ruler.bottom() - S(9.0f),
                          S(6.0f), S(9.0f)},
                         WithAlpha(theme_.accent, 255));
    }

    // Keyframe diamonds, live playhead and empty-state hint.
    if (!activeObject) {
        const std::string hint = "在场景大纲中选择物体，按 I 或在时间轴上插入关键帧";
        const int hintPx = Px(11.0f);
        const float width = std::min(fonts_.Measure(hint, kFaceRegular, hintPx),
                                     layout.timeline.w - S(24.0f));
        if (width > 0.0f) {
            drawList.AddTextEllipsized(
                fonts_, layout.timeline.center().x - width * 0.5f,
                layout.timeline.center().y + S(4.0f), hint, kFaceRegular, hintPx,
                theme_.textFaint, layout.timeline.w - S(24.0f));
        }
    } else if (hasChannels) {
        const Color keyColor{0xE8, 0xB3, 0x4D, 255};
        const float half = std::max(2.6f, std::min(S(4.2f), rowH * 0.3f));
        // Summary diamonds on the object row (union of all channel frames).
        std::vector<int> objectFrames;
        for (const auto& keys : channels->second) {
            for (const SceneActionKeyframe& key : keys) {
                objectFrames.push_back(key.frame);
            }
        }
        std::sort(objectFrames.begin(), objectFrames.end());
        objectFrames.erase(std::unique(objectFrames.begin(), objectFrames.end()),
                           objectFrames.end());
        for (int frame : objectFrames) {
            const float x = SceneActionTimelineX(layout.timeline,
                                                 static_cast<double>(frame));
            const bool atPlayhead = frame == currentFrame;
            DrawSceneActionDiamond(
                drawList, {x, layout.objectRow.center().y}, half,
                atPlayhead ? Color{0xFF, 0xE2, 0x8A, 255}
                           : (action.selectedChannel < 0 ? keyColor
                                                         : WithAlpha(keyColor, 175)));
        }
        for (size_t c = 0; c < layout.channelRows.size() &&
                           c < channels->second.size(); ++c) {
            const Rect& row = layout.channelRows[c];
            if (row.h <= 0.5f) {
                continue;
            }
            const bool selected =
                action.selectedChannel < 0 || action.selectedChannel == static_cast<int>(c);
            for (const SceneActionKeyframe& key : channels->second[c]) {
                const float x = SceneActionTimelineX(layout.timeline,
                                                     static_cast<double>(key.frame));
                const bool atPlayhead = key.frame == currentFrame;
                const bool keySelected = std::any_of(
                    action.selectedKeyframes.begin(), action.selectedKeyframes.end(),
                    [&](const SceneActionKeyframeRef& ref) {
                        return ref.objectId == activeObject->id &&
                               ref.channel == static_cast<int>(c) && ref.frame == key.frame;
                    });
                if (keySelected) {
                    DrawSceneActionDiamond(drawList, {x, row.center().y},
                                           half + std::max(1.5f, S(1.8f)), theme_.accent);
                }
                DrawSceneActionDiamond(
                    drawList, {x, row.center().y}, half,
                    keySelected ? theme_.accentText
                                : (atPlayhead
                                       ? Color{0xFF, 0xE2, 0x8A, 255}
                                       : (selected ? keyColor : WithAlpha(keyColor, 150))));
            }
        }
    }

    // Vertical playhead line and ruler marker.  (Bones are drawn by
    // DrawSceneBones below in the viewport overlay pass.)
    // -- end DrawSceneActionEditor --
    {
        const float x = SceneActionTimelineX(layout.timeline, action.playhead);
        drawList.AddLine({x, layout.timeline.y + layout.ruler.h}, {x, timelineBottom},
                         std::max(1.5f, S(1.5f)), WithAlpha(theme_.accent, 235));
        const Vec2 head[3] = {
            {x - S(4.5f), layout.ruler.y},
            {x + S(4.5f), layout.ruler.y},
            {x, layout.ruler.y + std::min(S(8.0f), layout.ruler.h)},
        };
        drawList.AddPolygonFan(head, 3, theme_.accent);
    }

    // Action selector dropdown: drawn last so it overlays the timeline.
    if (action.actionDropdownOpen && !action.collapsed) {
        const int count = static_cast<int>(action.actions.size());
        const int first = SceneActionDropdownFirstIndex(action);
        const int visible = std::min(count - first, kSceneActionDropdownMaxItems);
        if (visible > 0) {
            const Rect panelRect =
                SceneActionDropdownPanelRect(layout, scale_, visible);
            drawList.AddRoundedRect(panelRect, S(6.0f), theme_.dialogBg);
            drawList.AddRoundedRectOutline(panelRect, S(6.0f), std::max(1.0f, S(1.0f)),
                                           theme_.fieldBorderFocus);
            const int itemPx = Px(11.0f);
            for (int i = 0; i < visible; ++i) {
                const Rect item = SceneActionDropdownItemRect(layout, scale_, i);
                const bool current = (first + i) == action.currentAction;
                const bool hovered = item.contains(mouseX_, mouseY_) &&
                                     modal_.kind == ModalKind::None && !actionMenu_.open;
                if (current) {
                    drawList.AddRect(item.inset(S(2.0f)),
                                     WithAlpha(theme_.accent, 60));
                } else if (hovered) {
                    drawList.AddRect(item.inset(S(2.0f)), theme_.menuHover);
                }
                drawList.AddTextEllipsized(
                    fonts_, item.x + S(9.0f),
                    BaselineInRect(item, kFaceRegular, itemPx),
                    action.actions[static_cast<size_t>(first + i)].name, kFaceRegular,
                    itemPx, current ? theme_.text : theme_.textDim,
                    item.w - S(18.0f));
            }
            if (first > 0) {
                const Rect top = SceneActionDropdownItemRect(layout, scale_, 0);
                drawList.AddText(fonts_, top.x + S(5.0f), top.y + S(9.0f), "▲",
                                 kFaceRegular, Px(7.0f), theme_.textFaint);
            }
            if (first + visible < count) {
                const Rect bottom =
                    SceneActionDropdownItemRect(layout, scale_, visible - 1);
                drawList.AddText(fonts_, bottom.x + S(5.0f),
                                 bottom.bottom() - S(2.0f), "▼", kFaceRegular,
                                 Px(7.0f), theme_.textFaint);
            }
        }
    }

    // T function-curve popup. It is modal over the dock, so it is drawn last.
    if (action.curveEditor.open && !action.collapsed) {
        const SceneActionCurveEditorState& editor = action.curveEditor;
        const SceneActionCurveLayoutRects curve =
            ComputeSceneActionCurveLayout(layout, panel.rect, scale_);
        if (curve.panel.w > 0.0f && curve.panel.h > 0.0f) {
            drawList.AddRoundedRect({curve.panel.x - S(1.0f), curve.panel.y + S(3.0f),
                                     curve.panel.w + S(2.0f), curve.panel.h + S(2.0f)},
                                    S(10.0f), WithAlpha(Color{0, 0, 0, 255}, 70));
            drawList.AddRoundedRect(curve.panel, S(9.0f), theme_.dialogBg);
            drawList.AddRoundedRectOutline(curve.panel, S(9.0f), std::max(1.0f, S(1.0f)),
                                           theme_.fieldBorderFocus);
            const int titlePx = Px(12.0f);
            drawList.AddTextEllipsized(
                fonts_, curve.title.x, BaselineInRect(curve.title, kFaceBold, titlePx),
                "函数曲线", kFaceBold, titlePx, theme_.text, curve.title.w);
            const std::string subtitle = "帧 " + std::to_string(editor.frameA) + " → " +
                                         std::to_string(editor.frameB) +
                                         "  ·  选择两个关键帧之间的插值";
            const int subtitlePx = Px(9.0f);
            drawList.AddTextEllipsized(
                fonts_, curve.subtitle.x,
                BaselineInRect(curve.subtitle, kFaceRegular, subtitlePx), subtitle,
                kFaceRegular, subtitlePx, theme_.textDim, curve.subtitle.w);
            drawHeaderButton(curve.closeButton, "×", false,
                             curve.closeButton.contains(mouseX_, mouseY_));

            const int presetPx = Px(10.0f);
            for (int i = 0; i < kSceneActionCurvePresetCount; ++i) {
                const Rect& rect = curve.presets[i];
                if (rect.w <= 1.0f || rect.h <= 1.0f) {
                    continue;
                }
                const bool active =
                    editor.interpolation == kSceneActionCurvePresets[i].interpolation;
                const bool hot = rect.contains(mouseX_, mouseY_);
                drawList.AddRoundedRect(rect, S(4.0f),
                                        active ? WithAlpha(theme_.accent, 220)
                                               : (hot ? theme_.menuHover : theme_.fieldBg));
                drawList.AddRoundedRectOutline(
                    rect, S(4.0f), std::max(1.0f, S(1.0f)),
                    active ? theme_.accent : theme_.fieldBorder);
                const int face = active ? kFaceBold : kFaceRegular;
                const std::string label = kSceneActionCurvePresets[i].label;
                const float textW = std::min(fonts_.Measure(label, face, presetPx),
                                             rect.w - S(6.0f));
                if (textW > 0.0f) {
                    drawList.AddTextEllipsized(
                        fonts_, rect.center().x - textW * 0.5f,
                        BaselineInRect(rect, face, presetPx), label, face, presetPx,
                        active ? theme_.accentText : theme_.text, rect.w - S(6.0f));
                }
            }

            const bool easingCurve = SceneActionIsEasingCurve(editor.interpolation);
            const int easePx = Px(9.5f);
            for (int i = 0; i < kSceneActionEasingCount; ++i) {
                const Rect& rect = curve.easingButtons[i];
                if (rect.w <= 1.0f || rect.h <= 1.0f) {
                    continue;
                }
                const bool active = easingCurve && editor.easing == i;
                const bool hot = easingCurve && rect.contains(mouseX_, mouseY_);
                drawList.AddRoundedRect(
                    rect, S(4.0f),
                    active ? WithAlpha(theme_.accent, 120)
                           : (hot ? theme_.menuHover : theme_.fieldBg));
                drawList.AddRoundedRectOutline(
                    rect, S(4.0f), std::max(1.0f, S(1.0f)),
                    active ? theme_.accent : theme_.fieldBorder);
                const int face = active ? kFaceBold : kFaceRegular;
                const std::string label = kSceneActionEasingLabels[i];
                const float textW = std::min(fonts_.Measure(label, face, easePx),
                                             rect.w - S(6.0f));
                if (textW > 0.0f) {
                    drawList.AddTextEllipsized(
                        fonts_, rect.center().x - textW * 0.5f,
                        BaselineInRect(rect, face, easePx), label, face, easePx,
                        !easingCurve ? theme_.textFaint
                                     : (active ? theme_.text : theme_.textDim),
                        rect.w - S(6.0f));
                }
            }

            const int eqPx = Px(11.0f);
            drawList.AddTextEllipsized(
                fonts_, curve.equationLabel.x,
                BaselineInRect(curve.equationLabel, kFaceBold, eqPx), "f(t) =",
                kFaceBold, eqPx, theme_.textDim, curve.equationLabel.w - S(4.0f));
            if (editor.interpolation == SceneActionInterpolation::Custom) {
                drawTextField(curve.equationField, editor.equation,
                              editor.equationScrollX, eqPx, !editor.error.empty(), "t");
            } else if (curve.equationField.w > 1.0f && curve.equationField.h > 1.0f) {
                const Rect& field = curve.equationField;
                drawList.AddRoundedRect(field, S(5.0f), theme_.fieldBg);
                drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                               theme_.fieldBorder);
                const std::string preview =
                    editor.equation.text.empty() ? std::string("t") : editor.equation.text;
                drawList.AddTextEllipsized(
                    fonts_, field.x + S(6.0f), BaselineInRect(field, kFaceRegular, eqPx),
                    preview, kFaceRegular, eqPx, theme_.textFaint,
                    std::max(0.0f, field.w - S(12.0f)));
            }
            drawHeaderButton(curve.applyButton, "应用", true,
                             curve.applyButton.contains(mouseX_, mouseY_));

            const int notePx = Px(9.0f);
            if (!editor.error.empty()) {
                drawList.AddTextEllipsized(
                    fonts_, curve.error.x,
                    BaselineInRect(curve.error, kFaceRegular, notePx), editor.error,
                    kFaceRegular, notePx, theme_.danger, curve.error.w);
            } else {
                const std::string note =
                    editor.interpolation == SceneActionInterpolation::Custom
                        ? "方程变量为 t（0–1），支持 + - * / ^、sin、cos、sqrt、pow 等"
                        : "选择「自定义」后可直接输入方程；回车或点「应用」确认";
                drawList.AddTextEllipsized(
                    fonts_, curve.error.x,
                    BaselineInRect(curve.error, kFaceRegular, notePx), note,
                    kFaceRegular, notePx, theme_.textFaint, curve.error.w);
            }
        }
    }
}

void EditorWorkspace::DrawSceneBones(DrawList& drawList, const Panel& panel) {
    if (!panel.scene.loaded || panel.scene.editMode || panel.scene.materialMode ||
        panel.view.cameraPreview.active) {
        return;
    }
    const SceneDocument& doc = panel.scene.doc;
    if (doc.Objects().empty()) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
        return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                        matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                        matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                        matrix.m[2][3]};
    };
    for (const SceneObject& object : doc.Objects()) {
        if (object.bones.empty()) {
            continue;
        }
        const bool active = object.id == panel.scene.activeObject;
        std::vector<SceneBoneJointSelection> selectedJoints =
            panel.scene.selectedBoneJoints;
        if (selectedJoints.empty() && panel.scene.selectedBoneJoint.Valid()) {
            selectedJoints.push_back(panel.scene.selectedBoneJoint);
        }
        const auto jointIsSelected = [&](int boneIndex, bool tail) {
            for (const SceneBoneJointSelection& joint : selectedJoints) {
                if (joint.objectId == object.id && joint.boneIndex == boneIndex &&
                    joint.tail == tail) {
                    return true;
                }
            }
            return false;
        };
        const Mat4 world = doc.WorldMatrix(object.id);
        const std::vector<Mat4> poses = SceneBonePoseMatrices(doc, object.id);
        for (size_t b = 0; b < object.bones.size(); ++b) {
            const SceneBone& bone = object.bones[b];
            const Mat4& pose = poses[b];
            const Vec3 localHead = transformPoint(pose, bone.head);
            const Vec3 localTail = transformPoint(pose, bone.tail);
            const Vec3 worldHead = transformPoint(world, localHead);
            const Vec3 worldTail = transformPoint(world, localTail);
            const bool poseTarget =
                panel.scene.poseMode && object.id == panel.scene.editObjectId;
            const bool selected =
                (poseTarget || (!panel.scene.poseMode && active)) &&
                panel.scene.selectedBone == static_cast<int>(b);
            const bool headJointSelected = jointIsSelected(static_cast<int>(b), false);
            const bool tailJointSelected = jointIsSelected(static_cast<int>(b), true);
            const Color color =
                selected ? Color{0xFF, 0xD9, 0x6A, 255}
                         : (active ? WithAlpha(theme_.accent, 235)
                                   : Color{0xE0, 0x9A, 0x43, 175});
            const float width = selected ? std::max(2.5f, S(3.0f))
                                         : (active ? std::max(2.0f, S(2.2f))
                                                   : std::max(1.2f, S(1.5f)));
            Vec2 a{};
            Vec2 c{};
            float depthA = 0.0f;
            float depthB = 0.0f;
            if (!ProjectSceneSegmentWithDepth(camera, worldHead, worldTail, a, c, depthA,
                                              depthB, 0.05f)) {
                continue;
            }
            drawList.AddLine(a, c, width, color);
            // Small joint markers at the head and tail, plus a short cross on
            // the bone body so chains read clearly from any angle.
            const float jointR = selected ? std::max(3.0f, S(4.0f))
                                          : std::max(2.0f, S(2.8f));
            if (headJointSelected) {
                drawList.AddCircle(a, jointR + S(1.2f), Color{0xFF, 0xF4, 0xC2, 255}, 16);
                drawList.AddRing(a, jointR + S(5.0f), jointR + S(3.2f),
                                 Color{0xFF, 0xD9, 0x6A, 245}, 24);
            } else {
                drawList.AddCircle(a, jointR, color, 12);
            }
            if (tailJointSelected) {
                drawList.AddCircle(c, jointR + S(1.2f), Color{0xFF, 0xF4, 0xC2, 255}, 16);
                drawList.AddRing(c, jointR + S(5.0f), jointR + S(3.2f),
                                 Color{0xFF, 0xD9, 0x6A, 245}, 24);
            } else {
                drawList.AddCircle(c, jointR * 0.8f, color, 10);
            }
            const Vec2 mid{(a.x + c.x) * 0.5f, (a.y + c.y) * 0.5f};
            const Vec2 dir{c.x - a.x, c.y - a.y};
            const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
            if (len > 1.0e-3f) {
                const Vec2 normal{-dir.y / len, dir.x / len};
                const float shoulder = std::min(len * 0.22f, S(7.0f));
                const Vec2 s1{mid.x + normal.x * shoulder, mid.y + normal.y * shoulder};
                const Vec2 s2{mid.x - normal.x * shoulder, mid.y - normal.y * shoulder};
                drawList.AddLine(s1, s2, std::max(1.0f, width * 0.6f), color);
            }
        }
    }
}
