// Material editor palette, formatting, image helpers, and hit/drag types.
namespace {

using namespace material;

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;
constexpr float kPreviewAspect = 1.6f; // 640 x 400 supersampled -> 320 x 200
constexpr int kPreviewPixelW = 320;
constexpr int kPreviewPixelH = 200;
constexpr int kPreviewSuperSample = 2;
constexpr int kBakeResolutions[4] = {256, 512, 1024, 2048};
constexpr int kDefaultBakeResolution = 1024;
constexpr float kNodeWidthDip = 196.0f;
constexpr float kNodeHeaderDip = 36.0f;
constexpr float kNodePinSpacingDip = 24.0f;
constexpr float kToolbarHeightDip = 48.0f;
constexpr float kStatusHeightDip = 28.0f;
constexpr float kBottomTabHeightDip = 42.0f;
constexpr float kMinZoom = 0.52f;
constexpr float kMaxZoom = 1.65f;
constexpr float kDefaultStartMarkerX = 24.0f;
constexpr int kMaxMaterialHistoryEntries = 64;

const char* const kBakeMapLabels[6] = {"基础色", "粗糙度", "金属度", "法线", "高度", "自发光"};
const char* const kBakeMapSuffixes[6] = {"BaseColor", "Roughness", "Metallic",
                                         "Normal", "Height", "Emission"};

struct MaterialPalette {
    bool dark = true;
    Color canvasTop{};
    Color canvasBottom{};
    Color dot{};
    Color dotMajor{};
    Color toolbarBg{};
    Color toolbarBorder{};
    Color paneBg{};
    Color statusBg{};
    Color cardBg{};
    Color cardBorder{};
    Color cardShadow{};
    Color inputBg{};
    Color inputHover{};
    Color inputBorder{};
    Color inputHoverBorder{};
    Color separator{};
    Color text{};
    Color textDim{};
    Color textMuted{};
    Color accent{};
    Color accentHover{};
    Color accentText{};
    Color accentSoftText{};
    Color copper{};
    Color success{};
    Color successText{};
    Color warning{};
    Color danger{};
    Color nodeBody{};
    Color nodeBorder{};
    Color nodeShadow{};
    Color nodeText{};
    Color nodeTitle{};
    Color wireFloat{};
    Color wireColor{};
    Color wireVector{};
    Color wireShader{};
    Color wireSelected{};
    Color previewFrame{};
    Color popupBg{};
    Color popupBorder{};
    Color popupHover{};
};

MaterialPalette MakePalette(const Theme& theme) {
    MaterialPalette p;
    p.dark = theme.dark;
    if (theme.dark) {
        p.canvasTop = Hex(0x0B0F16);
        p.canvasBottom = Hex(0x101721);
        p.dot = Hex(0x202C3D);
        p.dotMajor = Hex(0x2A3A50);
        p.toolbarBg = Hex(0x141A23);
        p.toolbarBorder = Hex(0x243041);
        p.paneBg = Hex(0x10161F);
        p.statusBg = Hex(0x0C1118);
        p.cardBg = Hex(0x171F2B);
        p.cardBorder = Hex(0x273549);
        p.cardShadow = Color{0, 0, 0, 90};
        p.inputBg = Hex(0x0E141D);
        p.inputHover = Hex(0x131B27);
        p.inputBorder = Hex(0x2B3A4F);
        p.inputHoverBorder = Hex(0x3D526E);
        p.separator = Hex(0x243144);
        p.text = Hex(0xEEF3FA);
        p.textDim = Hex(0x9DACC0);
        p.textMuted = Hex(0x6C7D94);
        p.accent = Hex(0x4F8CFF);
        p.accentHover = Hex(0x6AA0FF);
        p.accentText = Hex(0xFFFFFF);
        p.accentSoftText = Hex(0x9BC1FF);
        p.copper = Hex(0xFFA45C);
        p.success = Hex(0x42D7A4);
        p.successText = Hex(0x6FE0BB);
        p.warning = Hex(0xF5BB61);
        p.danger = Hex(0xFF7D75);
        p.nodeBody = Hex(0x1A2230);
        p.nodeBorder = Hex(0x344256);
        p.nodeShadow = Color{0, 0, 0, 110};
        p.nodeText = Hex(0xC1CDDF);
        p.nodeTitle = Hex(0xFFFFFF);
        p.wireFloat = Hex(0xB8C5D8);
        p.wireColor = Hex(0xF2CD66);
        p.wireVector = Hex(0x8B9DFB);
        p.wireShader = Hex(0x47D6A8);
        p.wireSelected = Hex(0xFFB071);
        p.previewFrame = Hex(0x2C3B50);
        p.popupBg = Hex(0x1B2432);
        p.popupBorder = Hex(0x38485F);
        p.popupHover = Hex(0x273549);
    } else {
        p.canvasTop = Hex(0xF1F4F9);
        p.canvasBottom = Hex(0xE6ECF4);
        p.dot = Hex(0xCCD5E2);
        p.dotMajor = Hex(0xB5C2D4);
        p.toolbarBg = Hex(0xFFFFFF);
        p.toolbarBorder = Hex(0xDCE3ED);
        p.paneBg = Hex(0xEEF2F7);
        p.statusBg = Hex(0xFFFFFF);
        p.cardBg = Hex(0xFFFFFF);
        p.cardBorder = Hex(0xD7E0EC);
        p.cardShadow = Color{0x20, 0x34, 0x50, 22};
        p.inputBg = Hex(0xF3F6FB);
        p.inputHover = Hex(0xEAF1FD);
        p.inputBorder = Hex(0xD4DEEB);
        p.inputHoverBorder = Hex(0x9FB8DF);
        p.separator = Hex(0xE0E7F0);
        p.text = Hex(0x162132);
        p.textDim = Hex(0x56677E);
        p.textMuted = Hex(0x8595AA);
        p.accent = Hex(0x2F70EE);
        p.accentHover = Hex(0x205FD8);
        p.accentText = Hex(0xFFFFFF);
        p.accentSoftText = Hex(0x2F70EE);
        p.copper = Hex(0xD97736);
        p.success = Hex(0x13946F);
        p.successText = Hex(0x117E60);
        p.warning = Hex(0xB77913);
        p.danger = Hex(0xD84A45);
        p.nodeBody = Hex(0xFFFFFF);
        p.nodeBorder = Hex(0xC9D4E3);
        p.nodeShadow = Color{0x18, 0x2A, 0x44, 38};
        p.nodeText = Hex(0x45566E);
        p.nodeTitle = Hex(0xFFFFFF);
        p.wireFloat = Hex(0x78899F);
        p.wireColor = Hex(0xC6921B);
        p.wireVector = Hex(0x536AD2);
        p.wireShader = Hex(0x118D6C);
        p.wireSelected = Hex(0xDB7B3A);
        p.previewFrame = Hex(0xC5D0DF);
        p.popupBg = Hex(0xFFFFFF);
        p.popupBorder = Hex(0xCCD7E6);
        p.popupHover = Hex(0xEDF3FD);
    }
    return p;
}

float PositiveModulo(float value, float modulus) {
    if (modulus <= 0.0001f) {
        return 0.0f;
    }
    float r = std::fmod(value, modulus);
    if (r < 0.0f) {
        r += modulus;
    }
    return r;
}

float DistanceToSegment(Vec2 p, Vec2 a, Vec2 b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lengthSq = dx * dx + dy * dy;
    if (lengthSq <= 0.00001f) {
        return std::hypot(p.x - a.x, p.y - a.y);
    }
    const float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSq, 0.0f, 1.0f);
    return std::hypot(p.x - (a.x + dx * t), p.y - (a.y + dy * t));
}

Vec2 CubicPoint(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, float t) {
    const float inv = 1.0f - t;
    const float b0 = inv * inv * inv;
    const float b1 = 3.0f * inv * inv * t;
    const float b2 = 3.0f * inv * t * t;
    const float b3 = t * t * t;
    return {p0.x * b0 + p1.x * b1 + p2.x * b2 + p3.x * b3,
            p0.y * b0 + p1.y * b1 + p2.y * b2 + p3.y * b3};
}

std::string FormatFloat(float value, int decimals = 2) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    if (std::strcmp(buffer, "-0.00") == 0) {
        return "0.00";
    }
    return buffer;
}

std::string FormatEditableFloat(float value) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    std::string text = buffer;
    while (text.size() > 1 && text.back() == '0') {
        text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    if (text == "-0") {
        text = "0";
    }
    return text;
}

std::string FormatMilliseconds(double milliseconds) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.1f", milliseconds);
    return buffer;
}

bool ParseFiniteFloat(const std::string& raw, float& outValue) {
    const std::string text = TrimAscii(raw);
    if (text.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    if (end == text.c_str() || errno == ERANGE || !std::isfinite(value)) {
        return false;
    }
    while (*end == ' ' || *end == '\t') {
        ++end;
    }
    if (*end != '\0') {
        return false;
    }
    outValue = value;
    return true;
}

Color RgbToColor(float r, float g, float b) {
    return {static_cast<uint8_t>(std::lround(Clamp01(r) * 255.0f)),
            static_cast<uint8_t>(std::lround(Clamp01(g) * 255.0f)),
            static_cast<uint8_t>(std::lround(Clamp01(b) * 255.0f)), 255};
}

void PngWriteMemory(void* context, void* data, int size) {
    if (!context || !data || size <= 0) {
        return;
    }
    auto* bytes = static_cast<std::vector<unsigned char>*>(context);
    const auto* begin = static_cast<const unsigned char*>(data);
    bytes->insert(bytes->end(), begin, begin + size);
}

std::string LowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool HasSupportedImageExtension(const std::filesystem::path& path) {
    const std::string ext = LowerAscii(path.extension().generic_u8string());
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".gif" ||
           ext == ".tif" || ext == ".tiff";
}

// Turns a resolved image path into the form stored in the material file:
// project-relative with forward slashes when inside the project, otherwise an
// absolute normalized path so external images can be referenced in place.
std::string StoredImagePathFor(const std::filesystem::path& projectRoot,
                               const std::filesystem::path& resolved) {
    std::error_code ec;
    std::filesystem::path absolute = std::filesystem::absolute(resolved, ec);
    if (ec) {
        absolute = resolved;
    }
    absolute = absolute.lexically_normal();
    if (!projectRoot.empty()) {
        std::error_code rootEc;
        std::filesystem::path root = std::filesystem::absolute(projectRoot, rootEc);
        if (!rootEc) {
            root = root.lexically_normal();
            std::string rootText = LowerAscii(root.generic_u8string());
            if (!rootText.empty() && rootText.back() != '/') {
                rootText.push_back('/');
            }
            const std::string absoluteText = absolute.generic_u8string();
            if (LowerAscii(absoluteText).rfind(rootText, 0) == 0 &&
                absoluteText.size() > rootText.size()) {
                return absoluteText.substr(rootText.size());
            }
        }
    }
    return absolute.generic_u8string();
}

enum class HitKind {
    None,
    ToolbarAdd,
    ToolbarFit,
    ToolbarBake,
    TabInspector,
    TabBake,
    NodeDuplicate,
    NodeDelete,
    Scalar,
    RampPosition,
    RampColor,
    LinkedDisconnect,
    EnumField,
    RampAdd,
    RampRemove,
    BakeResolution,
    BakeMap,
    BakeStart,
    ImageChoose,
    ImageClear,
};

struct Hit {
    HitKind kind = HitKind::None;
    Rect rect{};
    int nodeId = -1;
    int slot = -1;
    int component = -1;
    int aux = -1;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float dragPerDip = 0.005f;
    EnumKind enumKind = EnumKind::None;
};

enum class DragMode { None, Pan, Node, Wire, Scalar };
enum class PopupKind { None, AddNode, Enum };

struct PinRef {
    int nodeId = -1;
    bool output = false;
    int pin = -1;
    bool Valid() const { return nodeId >= 0 && pin >= 0; }
    bool operator==(const PinRef& other) const {
        return nodeId == other.nodeId && output == other.output && pin == other.pin;
    }
};

} // namespace
