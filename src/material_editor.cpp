#include "material_editor.h"

#include "draw.h"
#include "font.h"
#include "log.h"
#include "material_gpu.h"
#include "platform.h"
#include "scene_material.h"
#include "scene_texture.h"
#include "text_edit.h"
#include "theme.h"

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

constexpr int kMaxImagePickerVisibleItems = 5;
constexpr size_t kMaxImageCandidates = 80;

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

bool IsBakedMaterialImage(const std::string& relative) {
    return relative.rfind("Materials/Baked/", 0) == 0;
}

std::vector<std::string> DiscoverProjectImages(const std::filesystem::path& projectRoot) {
    std::vector<std::string> result;
    if (projectRoot.empty()) {
        return result;
    }
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(
        projectRoot, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::recursive_directory_iterator end;
    size_t visited = 0;
    while (!ec && it != end && result.size() < kMaxImageCandidates && visited < 20000) {
        ++visited;
        const std::filesystem::directory_entry& entry = *it;
        std::error_code entryEc;
        if (entry.is_directory(entryEc)) {
            const std::string name = LowerAscii(entry.path().filename().generic_u8string());
            if (name == ".git" || name == "build" || name == "node_modules" || name == ".vs" ||
                name == "out") {
                it.disable_recursion_pending();
            }
        } else if (entry.is_regular_file(entryEc) && HasSupportedImageExtension(entry.path())) {
            std::error_code relEc;
            const std::filesystem::path relative =
                std::filesystem::relative(entry.path(), projectRoot, relEc);
            if (!relEc && !relative.empty()) {
                const std::string text = relative.generic_u8string();
                if (text.rfind("..", 0) != 0) {
                    result.push_back(text);
                }
            }
        }
        it.increment(ec);
    }
    std::sort(result.begin(), result.end(), [](const std::string& a, const std::string& b) {
        const bool bakedA = IsBakedMaterialImage(a);
        const bool bakedB = IsBakedMaterialImage(b);
        if (bakedA != bakedB) {
            return !bakedA; // Source images before generated bakes.
        }
        return LowerAscii(a) < LowerAscii(b);
    });
    return result;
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

struct MaterialEditor::Impl {
    explicit Impl(FontAtlas& fontAtlas) : fonts(fontAtlas) {}

    FontAtlas& fonts;
    Theme theme;
    MaterialPalette palette;
    float scale = 1.0f;
    std::filesystem::path projectRoot;
    std::filesystem::path materialPath;
    std::filesystem::path bakeDir;
    bool loaded = false;
    bool persisted = false;
    bool dirty = false;
    std::string saveError;
    Graph graph;
    int graphRevision = 0;
    int selectedNodeId = -1;
    int selectedLink = -1;
    // Undo / redo timeline: one snapshot per committed graph edit. The entry
    // at historyIndex is the state currently loaded in `graph`.
    struct HistoryEntry {
        Graph graph;
        int selectedNodeId = -1;
        int selectedLink = -1;
        std::string label;
    };
    std::vector<HistoryEntry> historyEntries;
    int historyIndex = -1;
    std::string materialName = "烤铜釉";
    std::string materialFileStem = "forge_copper";

    // View and panel layout.
    float panX = 24.0f;
    float panY = 20.0f;
    float zoom = 1.0f;
    bool viewInitialized = false;
    bool viewManual = false;
    float lastCanvasW = -1.0f;
    float lastCanvasH = -1.0f;
    bool showRight = true;
    int rightTab = 0;
    float rightScroll = 0.0f;
    float rightContentHeight = 0.0f;
    Rect bodyRect{};
    Rect toolbarRect{};
    Rect contentRect{};
    Rect statusRect{};
    Rect canvasRect{};
    Rect rightPaneRect{};
    Rect previewCardRect{};
    Rect previewImageRect{};
    Rect bottomCardRect{};
    Rect inspectorBodyRect{};
    Rect inspectorViewRect{};
    Rect tabNodeRect{};
    Rect tabBakeRect{};
    Rect materialOrbRect{};
    Rect titleRect{};
    Rect pillRect{};
    Rect addButtonRect{};
    Rect fitButtonRect{};
    Rect bakeButtonRect{};
    bool saveDialogOpen = false;
    TextEditState saveDialogText;
    std::string saveDialogError;
    Rect saveDialogRect{};
    Rect saveDialogInputRect{};
    Rect saveDialogConfirmRect{};
    Rect saveDialogCancelRect{};
    Rect bakeStartRect{};
    std::array<Rect, 4> bakeResolutionRects{};
    std::array<Rect, 6> bakeMapRects{};
    std::vector<Hit> hits;
    std::vector<Hit> inspectorHits;
    float lastTime = 0.0;
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    CursorType cursor = CursorType::Arrow;
    int hoverNodeId = -1;
    PinRef hoverPin;
    PinRef wireHoverPin;

    // Editing state.
    bool editing = false;
    TextEditState editText;
    Hit editHit;
    std::string editError;
    DragMode dragMode = DragMode::None;
    struct NodeDragState {
        int nodeId = -1;
        float lastMouseX = 0.0f;
        float lastMouseY = 0.0f;
        bool moved = false;
    } nodeDrag;
    struct WireDragState {
        bool active = false;
        bool fromOutput = true;
        int nodeId = -1;
        int pin = -1;
    } wireDrag;
    struct PanDragState {
        float startMouseX = 0.0f;
        float startMouseY = 0.0f;
        float startPanX = 0.0f;
        float startPanY = 0.0f;
        bool spaceHeld = false;
    } panDrag;
    struct ScalarDragState {
        Hit hit;
        float startMouseX = 0.0f;
        float startValue = 0.0f;
        bool moved = false;
    } scalarDrag;

    // Popup menu.
    PopupKind popupKind = PopupKind::None;
    Rect popupRect{};
    std::vector<Rect> popupItems;
    std::vector<int> popupValues;
    int popupHover = -1;
    EnumKind popupEnumKind = EnumKind::None;
    int popupNodeId = -1;
    int popupSlot = -1;
    float pendingAddX = 0.0f;
    float pendingAddY = 0.0f;
    float toastUntil = -10.0f;
    std::string toastText;

    // GPU preview.
    bool previewDirty = true;
    bool previewAvailable = false;
    std::string previewError;
    std::vector<Color> previewPixels;
    double previewMs = 0.0;
    int packedRevision = -1;
    bool packedValid = false;
    std::vector<MaterialGpuNode> gpuNodes;
    std::vector<MaterialGpuLink> gpuLinks;
    std::vector<MaterialGpuImage> gpuImages;
    // 64x64 letterboxed RGBA8 thumbnails shown in the image node inspector.
    std::vector<std::vector<Color>> gpuImageThumbs;
    std::string gpuImageError;
    struct ImageFileStamp {
        std::filesystem::path path;
        std::filesystem::file_time_type writeTime{};
        std::uintmax_t size = 0;
        bool exists = false;
    };
    std::vector<ImageFileStamp> imageStamps;
    int surfaceNode = -1;
    int bumpNode = -1;

    // In-panel image file picker (no native window is created).
    bool imagePickerOpen = false;
    int imagePickerNodeId = -1;
    TextEditState imagePickerText;
    std::string imagePickerError;
    std::vector<std::string> imagePickerCandidates;
    std::vector<Rect> imagePickerItemRects;
    int imagePickerScroll = 0;
    int imagePickerHover = -1;
    Rect imagePickerRect{};
    Rect imagePickerInputRect{};
    Rect imagePickerConfirmRect{};
    Rect imagePickerCancelRect{};
    Rect imagePickerListRect{};

    // Bake state.
    int bakeResolution = kDefaultBakeResolution;
    std::array<bool, 6> bakeMapEnabled{true, true, true, true, false, false};
    struct BakeJob {
        bool active = false;
        bool hasResult = false;
        bool hasError = false;
        std::vector<int> maps;
        size_t next = 0;
        int resolution = kDefaultBakeResolution;
        float progress = 0.0f;
        double elapsedMs = 0.0;
        std::string message;
        std::vector<std::string> files;
    } bakeJob;

    // Geometry helpers.
    float S(float dip) const { return dip * scale; }
    int Px(float dip) const {
        return std::max(1, static_cast<int>(std::lround(dip * scale)));
    }
    float Baseline(const Rect& rect, int face, int pixelSize) const {
        const float ascent = fonts.Ascent(face, pixelSize);
        const float descent = fonts.Descent(face, pixelSize);
        return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
    }
    float NodeHeightDip(NodeType type) const {
        const NodeDesc& info = NodeInfo(type);
        const int rows = std::max(info.inputCount, info.outputCount);
        return kNodeHeaderDip + 22.0f + static_cast<float>(rows) * kNodePinSpacingDip;
    }
    Rect NodeDipRect(const GraphNode& node) const {
        return {node.x, node.y, kNodeWidthDip, NodeHeightDip(node.type)};
    }
    Vec2 BrokenPinDip(const GraphNode& node, bool output, int pin) const {
        const float row = static_cast<float>(pin);
        return {output ? node.x + kNodeWidthDip : node.x,
                node.y + kNodeHeaderDip + 23.0f + row * kNodePinSpacingDip};
    }
    Vec2 ScreenFromGraph(Vec2 p) const {
        const float graphScale = scale * zoom;
        return {canvasRect.x + panX + p.x * graphScale, canvasRect.y + panY + p.y * graphScale};
    }
    Vec2 GraphFromScreen(float x, float y) const {
        const float z = std::max(scale * zoom, 0.01f);
        return {(x - canvasRect.x - panX) / z, (y - canvasRect.y - panY) / z};
    }
    Rect NodeScreenRect(const GraphNode& node) const {
        const Rect dip = NodeDipRect(node);
        const Vec2 p = ScreenFromGraph({dip.x, dip.y});
        return {p.x, p.y, dip.w * scale * zoom, dip.h * scale * zoom};
    }
    Vec2 PinCenterScreen(const GraphNode& node, bool output, int pin) const {
        return ScreenFromGraph(BrokenPinDip(node, output, pin));
    }
    Rect PinHitRect(const GraphNode& node, bool output, int pin) const {
        const Vec2 c = PinCenterScreen(node, output, pin);
        const float r = std::max(S(8.0f), S(5.0f) * zoom);
        return {c.x - r, c.y - r, r * 2.0f, r * 2.0f};
    }

    // Document / persistence.
    void EnsureLoaded();
    void ResetToDefault();
    bool SaveGraph();
    bool SaveMaterialAs(const std::string& fileName, std::string* error);
    bool OpenMaterialFile(const std::filesystem::path& path, std::string* error);
    void OpenSaveDialog();
    void CancelSaveDialog();
    bool CommitSaveDialog(std::string* error);
    void OpenImagePicker(int nodeId);
    void CancelImagePicker();
    void LayoutImagePicker();
    bool CommitImagePicker(std::string* error);
    void DrawImagePicker(DrawList& dl);
    const MaterialGpuImage* LoadedImageForNode(const GraphNode& node) const;
    bool NodeFeedsOutput(int nodeId) const;
    void BuildImageThumbnails();
    void RecordImageStamps();
    bool ImageInputsChanged() const;
    std::string MaterialRelativeLabel() const;
    void DrawSaveDialog(DrawList& dl);
    void TouchGraph(bool persist);
    void ResetHistory();
    void CommitHistory(const std::string& label);
    void RestoreHistory(int index);
    bool UndoHistory();
    bool RedoHistory();
    std::string ParamLabelForSlot(NodeType type, int slot) const;
    std::string HitHistoryLabel(const Hit& hit) const;
    void EnsurePacked();
    void EnsurePreview();
    void FitView();
    void UpdateLayout(const Rect& body);
    void ClampRightScroll();

    // Input helpers.
    PinRef PinAt(float x, float y) const;
    int NodeAt(float x, float y) const;
    int LinkAt(float x, float y) const;
    Hit* HitAt(float x, float y);
    const Hit* HitAt(float x, float y) const;
    void AddHit(const Hit& hit) { hits.push_back(hit); }
    void AddInspectorHit(const Hit& hit) {
        if (inspectorViewRect.contains(hit.rect.center())) {
            inspectorHits.push_back(hit);
            hits.push_back(hit);
        }
    }
    bool ContainsKey(const UiInput& input, int key) const {
        return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
    }
    bool ContainsHeldKey(const UiInput& input, int key) const {
        return std::find(input.keysHeld.begin(), input.keysHeld.end(), key) != input.keysHeld.end();
    }
    void SetToast(const std::string& text);
    float CurrentHitValue(const Hit& hit) const;
    bool ApplyHitValue(const Hit& hit, float value, int decimals = 3);
    void BeginTextEdit(const Hit& hit);
    bool CommitTextEdit(bool keepEditingOnError);
    void CancelTextEdit();
    bool SameHitTarget(const Hit& a, const Hit& b) const;
    std::string HitDisplayText(const Hit& hit) const;
    float HitNormalized(const Hit& hit, float value) const;
    void HandleHitPress(const Hit& hit);
    void OpenAddPopup(float x, float y, bool fromToolbar);
    void OpenEnumPopup(const Hit& hit);
    void ActivatePopupItem(int index);
    void DeleteSelection();
    void BeginWireDrag(const PinRef& origin);
    void FinishWireDrag(const UiInput& input);
    bool WireCandidate(const PinRef& candidate) const;
    void SelectNode(int id);
    void UpdateEditInput(const UiInput& input);
    void UpdateDragInput(const UiInput& input);
    void UpdatePointerHover(const UiInput& input);
    void UpdateShortcuts(const UiInput& input, bool& handled);
    bool Update(const UiInput& input, const Rect& body);

    // Baking.
    bool StartBakeInternal(std::string* error);
    bool AdvanceBakeOneMap(std::string* error);
    std::string BakeFilePath(int mapIndex) const;
    std::filesystem::path BakeFilePathNative(int mapIndex) const;

    // Drawing.
    void Draw(DrawList& dl, const Rect& body);
    void DrawToolbar(DrawList& dl);
    void DrawCanvas(DrawList& dl);
    void DrawWire(DrawList& dl, Vec2 from, Vec2 to, Color color, bool selected);
    std::vector<Vec2> WireCurve(Vec2 from, Vec2 to) const;
    void DrawNodes(DrawList& dl);
    void DrawNode(DrawList& dl, const GraphNode& node);
    void DrawRightPane(DrawList& dl);
    void DrawPreviewCard(DrawList& dl);
    void DrawBottomTabs(DrawList& dl);
    void DrawInspector(DrawList& dl);
    void DrawRampEditor(DrawList& dl, const GraphNode& node, float x, float& y, float right);
    void DrawBakePanel(DrawList& dl);
    void DrawStatus(DrawList& dl);
    void DrawPopup(DrawList& dl);
    Color PinColor(PinKind kind) const;
    Color WireColorFor(PinKind kind, bool selected) const;
    void DrawCard(DrawList& dl, const Rect& rect, float radius);
    void DrawButton(DrawList& dl, const Rect& rect, const std::string& label, Color bg, Color bgHover,
                    Color border, Color textColor, bool hovered, bool bold = true);
    void DrawFieldBox(DrawList& dl, const Rect& rect, bool hovered, bool focused, float normalized,
                      Color fillTint);
    float DrawWrappedText(DrawList& dl, const std::string& text, float x, float top, float maxWidth,
                          int face, int pixelSize, Color color, float lineGap);
    void DrawSmallIconChevron(DrawList& dl, Vec2 center, Color color);
    void DrawSmallIconClose(DrawList& dl, Vec2 center, float size, Color color);
    void DrawSmallIconCheck(DrawList& dl, const Rect& box, Color color);
    void DrawNodeGlyph(DrawList& dl, const Rect& box, Color color);
    void DrawToolbarButton(DrawList& dl, const Rect& rect, const std::string& label, HitKind kind,
                           int style);
};

void MaterialEditor::Impl::EnsureLoaded() {
    if (loaded) {
        return;
    }
    loaded = true;
    materialPath = projectRoot.empty()
                       ? std::filesystem::path{}
                       : (projectRoot / L"Materials" / L"forge_copper.imaterial");
    bakeDir = projectRoot.empty() ? std::filesystem::path{}
                                  : (projectRoot / L"Materials" / L"Baked");
    graph = MakeDefaultGraph();
    graphRevision = std::max(1, graphRevision + 1);
    previewDirty = true;
    selectedLink = -1;
    selectedNodeId = -1;
    persisted = false;
    dirty = false;
    saveError.clear();
    if (!materialPath.empty()) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(materialPath, ec)) {
            std::ifstream file(materialPath, std::ios::binary);
            if (file) {
                std::ostringstream buffer;
                buffer << file.rdbuf();
                Graph loadedGraph;
                if (DeserializeGraph(buffer.str(), loadedGraph)) {
                    graph = std::move(loadedGraph);
                    persisted = true;
                } else {
                    saveError = "材质文件无法解析，已载入示例";
                    LogWarn("Material graph file could not be parsed: '%s'",
                            platform::PathToUtf8(materialPath).c_str());
                }
                graphRevision = std::max(1, graphRevision + 1);
                previewDirty = true;
            }
        }
    }
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Noise) {
            selectedNodeId = node.id;
            break;
        }
    }
    if (selectedNodeId < 0 && !graph.nodes.empty()) {
        selectedNodeId = graph.nodes.front().id;
    }
    ResetHistory();
    viewInitialized = false;
    viewManual = false;
    rightScroll = 0.0f;
    rightTab = 0;
    dragMode = DragMode::None;
    editing = false;
    popupKind = PopupKind::None;
    wireDrag = WireDragState{};
    packedRevision = -1;
    packedValid = false;
    gpuImages.clear();
    gpuImageThumbs.clear();
    gpuImageError.clear();
    imageStamps.clear();
    previewAvailable = false;
    previewError.clear();
    previewPixels.clear();
    bakeJob = BakeJob{};
    saveDialogOpen = false;
    saveDialogError.clear();
    saveDialogText = TextEditState{};
    CancelImagePicker();
}

void MaterialEditor::Impl::ResetToDefault() {
    graph = MakeDefaultGraph();
    graphRevision = std::max(1, graphRevision + 1);
    previewDirty = true;
    selectedLink = -1;
    selectedNodeId = -1;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Noise) {
            selectedNodeId = node.id;
            break;
        }
    }
    ResetHistory();
    rightScroll = 0.0f;
    rightTab = 0;
    editing = false;
    dragMode = DragMode::None;
    popupKind = PopupKind::None;
    CancelImagePicker();
    wireDrag = WireDragState{};
    viewInitialized = false;
    viewManual = false;
    packedRevision = -1;
    packedValid = false;
    gpuImages.clear();
    gpuImageThumbs.clear();
    gpuImageError.clear();
    imageStamps.clear();
    dirty = true;
    saveError.clear();
    if (!materialPath.empty()) {
        SaveGraph();
    }
}

bool MaterialEditor::Impl::SaveGraph() {
    if (materialPath.empty()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(materialPath.parent_path(), ec);
    if (ec) {
        saveError = "无法创建 Materials 目录";
        dirty = true;
        return false;
    }
    std::ofstream file(materialPath, std::ios::binary | std::ios::trunc);
    if (!file) {
        saveError = "无法写入材质文件";
        dirty = true;
        LogWarn("Could not open material file for writing: '%s'",
                platform::PathToUtf8(materialPath).c_str());
        return false;
    }
    const std::string text = SerializeGraph(graph);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file) {
        saveError = "保存材质文件失败";
        dirty = true;
        return false;
    }
    persisted = true;
    dirty = false;
    saveError.clear();
    return true;
}

std::string MaterialEditor::Impl::MaterialRelativeLabel() const {
    if (materialPath.empty()) {
        return {};
    }
    if (!projectRoot.empty()) {
        std::error_code ec;
        const std::filesystem::path relative = std::filesystem::relative(materialPath, projectRoot, ec);
        if (!ec && !relative.empty()) {
            const std::string generic = relative.generic_u8string();
            if (generic.rfind("..", 0) != 0) {
                return generic;
            }
        }
    }
    return platform::PathToUtf8(materialPath);
}

bool MaterialEditor::Impl::SaveMaterialAs(const std::string& fileName, std::string* error) {
    auto fail = [&](const std::string& message) {
        saveError = message;
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    if (projectRoot.empty()) {
        return fail("未打开项目，无法保存材质文件");
    }
    std::string name = TrimSceneMaterialFile(fileName);
    if (name.empty()) {
        return fail("请输入材质文件名");
    }
    // Material files live directly under <project>/Materials. Reject path
    // separators and invalid Windows filename characters instead of silently
    // writing somewhere other than the project.
    if (name.size() > 120 || name == "." || name == "..") {
        return fail("材质文件名无效或过长");
    }
    for (const char c : name) {
        if (static_cast<unsigned char>(c) < 0x20) {
            return fail("材质文件名包含无效字符");
        }
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' ||
            c == '<' || c == '>' || c == '|') {
            return fail("材质文件名不能包含路径或 : * ? 等字符");
        }
    }
    const std::string suffix = ".imaterial";
    if (name.size() <= suffix.size() ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
        name += suffix;
    }
    if (name.size() <= suffix.size()) {
        return fail("请输入材质文件名");
    }
    const std::filesystem::path target = projectRoot / L"Materials" / platform::PathFromUtf8(name);
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        return fail("无法创建 Materials 目录");
    }
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    if (!file) {
        return fail("无法写入材质文件");
    }
    const std::string text = SerializeGraph(graph);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file) {
        return fail("保存材质文件失败");
    }
    materialPath = target;
    materialFileStem = SceneMaterialFileStem(name);
    materialName = materialFileStem == "forge_copper" ? "烤铜釉" : materialFileStem;
    persisted = true;
    dirty = false;
    saveError.clear();
    SetToast("已保存材质：" + name);
    LogInfo("Material saved as: %s", platform::PathToUtf8(target).c_str());
    return true;
}

bool MaterialEditor::Impl::OpenMaterialFile(const std::filesystem::path& path, std::string* error) {
    auto fail = [&](const std::string& message) {
        SetToast(message);
        LogWarn("Could not open material file: %s", message.c_str());
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    const std::filesystem::path normalized = path.lexically_normal();
    if (normalized.empty() ||
        LowerAscii(platform::PathToUtf8(normalized.extension())) != ".imaterial") {
        return fail("请选择 .imaterial 材质文件");
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(normalized, ec)) {
        return fail("找不到材质文件：" + platform::PathToUtf8(normalized.filename()));
    }
    std::ifstream file(normalized, std::ios::binary);
    if (!file) {
        return fail("无法读取材质文件：" + platform::PathToUtf8(normalized.filename()));
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    Graph loaded;
    if (!DeserializeGraph(buffer.str(), loaded)) {
        return fail("材质文件无法解析：" + platform::PathToUtf8(normalized.filename()));
    }

    materialPath = normalized;
    materialFileStem = SceneMaterialFileStem(platform::PathToUtf8(normalized.filename()));
    materialName = materialFileStem == "forge_copper" ? "烤铜釉" : materialFileStem;
    graph = std::move(loaded);
    graphRevision = std::max(1, graphRevision + 1);
    previewDirty = true;
    persisted = true;
    dirty = false;
    saveError.clear();
    selectedLink = -1;
    selectedNodeId = -1;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Noise) {
            selectedNodeId = node.id;
            break;
        }
    }
    if (selectedNodeId < 0 && !graph.nodes.empty()) {
        selectedNodeId = graph.nodes.front().id;
    }
    ResetHistory();
    viewInitialized = false;
    viewManual = false;
    rightScroll = 0.0f;
    rightTab = 0;
    dragMode = DragMode::None;
    editing = false;
    popupKind = PopupKind::None;
    wireDrag = WireDragState{};
    packedRevision = -1;
    packedValid = false;
    gpuImages.clear();
    gpuImageThumbs.clear();
    gpuImageError.clear();
    imageStamps.clear();
    previewAvailable = false;
    previewError.clear();
    previewPixels.clear();
    bakeJob = BakeJob{};
    saveDialogOpen = false;
    saveDialogError.clear();
    saveDialogText = TextEditState{};
    CancelImagePicker();
    SetToast("已打开材质：" + platform::PathToUtf8(normalized.filename()));
    LogInfo("Material opened: %s", platform::PathToUtf8(normalized).c_str());
    return true;
}

void MaterialEditor::Impl::OpenSaveDialog() {
    saveDialogOpen = true;
    saveDialogText = TextEditState{};
    saveDialogText.text = materialPath.empty() ? std::string("forge_copper.imaterial")
                                               : platform::PathToUtf8(materialPath.filename());
    saveDialogText.SelectAll();
    saveDialogText.blinkStart = lastTime;
    saveDialogError.clear();
}

void MaterialEditor::Impl::CancelSaveDialog() {
    saveDialogOpen = false;
    saveDialogError.clear();
    saveDialogText = TextEditState{};
}

bool MaterialEditor::Impl::CommitSaveDialog(std::string* error) {
    std::string message;
    if (!SaveMaterialAs(saveDialogText.text, &message)) {
        saveDialogError = message;
        if (error) {
            *error = message;
        }
        return false;
    }
    CancelSaveDialog();
    if (error) {
        error->clear();
    }
    return true;
}

// ---------------------------------------------------------------------------
// External image picker (drawn inside the panel; never opens a native dialog)
// ---------------------------------------------------------------------------

void MaterialEditor::Impl::OpenImagePicker(int nodeId) {
    const GraphNode* node = FindNode(graph, nodeId);
    if (!node || node->type != NodeType::Image) {
        return;
    }
    imagePickerOpen = true;
    imagePickerNodeId = nodeId;
    imagePickerText = TextEditState{};
    imagePickerText.text = node->imagePath;
    imagePickerText.caret = imagePickerText.text.size();
    imagePickerText.anchor = 0;
    imagePickerText.blinkStart = lastTime;
    imagePickerError.clear();
    imagePickerCandidates = DiscoverProjectImages(projectRoot);
    imagePickerScroll = 0;
    imagePickerHover = -1;
    editing = false;
    popupKind = PopupKind::None;
    LayoutImagePicker();
}

void MaterialEditor::Impl::CancelImagePicker() {
    imagePickerOpen = false;
    imagePickerNodeId = -1;
    imagePickerText = TextEditState{};
    imagePickerError.clear();
    imagePickerCandidates.clear();
    imagePickerItemRects.clear();
    imagePickerScroll = 0;
    imagePickerHover = -1;
    imagePickerRect = {};
    imagePickerInputRect = {};
    imagePickerConfirmRect = {};
    imagePickerCancelRect = {};
    imagePickerListRect = {};
}

void MaterialEditor::Impl::LayoutImagePicker() {
    const float pad = S(20.0f);
    const float titleH = S(24.0f);
    const float hintH = S(18.0f);
    const float inputH = S(32.0f);
    const float errorH = S(18.0f);
    const float rowH = S(28.0f);
    const float buttonH = S(32.0f);
    const int total = static_cast<int>(imagePickerCandidates.size());
    const int visible = std::min(total, kMaxImagePickerVisibleItems);
    imagePickerScroll = std::clamp(imagePickerScroll, 0, std::max(0, total - visible));
    const float listBlock = total > 0 ? S(10.0f) + S(18.0f) + rowH * static_cast<float>(visible) + S(4.0f) : 0.0f;
    const float width = std::min(S(480.0f), std::max(S(280.0f), bodyRect.w - S(32.0f)));
    const float height = pad + titleH + S(2.0f) + hintH + S(8.0f) + inputH + S(6.0f) + errorH +
                         listBlock + S(14.0f) + buttonH + pad;
    imagePickerRect = {bodyRect.x + (bodyRect.w - width) * 0.5f,
                       bodyRect.y + std::max(0.0f, (bodyRect.h - height) * 0.5f), width, height};
    const float left = imagePickerRect.x + pad;
    const float right = imagePickerRect.right() - pad;
    float y = imagePickerRect.y + pad + titleH + S(2.0f) + hintH + S(8.0f);
    imagePickerInputRect = {left, y, right - left, inputH};
    y += inputH + S(6.0f) + errorH;
    imagePickerListRect = {};
    imagePickerItemRects.clear();
    if (total > 0) {
        y += S(10.0f) + S(18.0f);
        imagePickerListRect = {left, y, right - left, rowH * static_cast<float>(visible)};
        for (int i = 0; i < visible; ++i) {
            imagePickerItemRects.push_back(
                {left, y + rowH * static_cast<float>(i), right - left, rowH});
        }
        y += rowH * static_cast<float>(visible) + S(4.0f);
    }
    y += S(14.0f);
    imagePickerCancelRect = {right - S(96.0f) - S(8.0f) - S(86.0f), y, S(86.0f), buttonH};
    imagePickerConfirmRect = {right - S(96.0f), y, S(96.0f), buttonH};
}

bool MaterialEditor::Impl::CommitImagePicker(std::string* error) {
    auto fail = [&](const std::string& message) {
        imagePickerError = message;
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    GraphNode* node = FindNode(graph, imagePickerNodeId);
    if (!node || node->type != NodeType::Image) {
        return fail("所选图片节点已不存在");
    }
    const std::string raw = TrimSceneMaterialFile(imagePickerText.text);
    if (raw.empty()) {
        return fail("请输入图片文件路径");
    }
    const std::filesystem::path resolved = ResolveMaterialImagePath(projectRoot, raw);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(resolved, ec)) {
        return fail("找不到图片文件：" + raw);
    }
    if (!HasSupportedImageExtension(resolved)) {
        return fail("不支持的图片格式（支持 PNG / JPG / BMP / GIF / TIFF）");
    }
    std::string loadError;
    SceneTexturePtr texture = LoadSceneTextureFile(resolved, loadError);
    if (!texture || !texture->Valid()) {
        return fail(loadError.empty() ? "无法读取图片" : "无法读取图片：" + loadError);
    }
    const std::string stored = StoredImagePathFor(projectRoot, resolved);
    const bool changed = node->imagePath != stored;
    node->imagePath = stored;
    imagePickerOpen = false;
    imagePickerError.clear();
    imagePickerText = TextEditState{};
    imagePickerCandidates.clear();
    imagePickerItemRects.clear();
    imagePickerHover = -1;
    if (changed) {
        TouchGraph(true);
        CommitHistory("设置图片：" + platform::PathToUtf8(resolved.filename()));
        SetToast("已设置图片：" + platform::PathToUtf8(resolved.filename()) + " · " +
                 std::to_string(texture->width) + "×" + std::to_string(texture->height));
    } else {
        SetToast("图片未变化");
    }
    if (error) {
        error->clear();
    }
    return true;
}

void MaterialEditor::Impl::DrawImagePicker(DrawList& dl) {
    if (!imagePickerOpen) {
        return;
    }
    LayoutImagePicker();
    dl.ResetScissor();
    dl.AddRect(bodyRect, Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 145 : 72)});
    const Rect& card = imagePickerRect;
    dl.AddRoundedRect({card.x, card.y + S(5.0f), card.w, card.h}, S(12.0f),
                      Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 110 : 32)});
    dl.AddRoundedRect(card, S(12.0f), palette.cardBg);
    dl.AddRoundedRectOutline(card, S(12.0f), std::max(1.0f, S(1.0f)), palette.cardBorder);
    const float pad = S(20.0f);
    const float rowH = S(28.0f);
    const float left = card.x + pad;
    const float right = card.right() - pad;
    float y = card.y + pad;
    const Rect titleRect{left, y, right - left, S(24.0f)};
    dl.AddText(fonts, left, Baseline(titleRect, kFaceBold, Px(13.5f)), "选择图片纹理", kFaceBold,
               Px(13.5f), palette.text);
    y += S(24.0f) + S(2.0f);
    const Rect hintRect{left, y, right - left, S(18.0f)};
    dl.AddTextEllipsized(fonts, left, Baseline(hintRect, kFaceRegular, Px(10.4f)),
                         "输入项目相对路径或绝对路径 · 支持 PNG / JPG / BMP / GIF / TIFF",
                         kFaceRegular, Px(10.4f), palette.textMuted, right - left);
    y += S(18.0f) + S(8.0f);
    const Rect& input = imagePickerInputRect;
    const bool inputHovered = input.contains(mouseX, mouseY);
    dl.AddRoundedRect(input, S(7.0f), inputHovered ? palette.inputHover : palette.inputBg);
    dl.AddRoundedRectOutline(input, S(7.0f), std::max(1.0f, S(1.25f)),
                             !imagePickerError.empty() ? palette.danger : palette.accent);
    const int inputPx = Px(12.0f);
    const float textInset = S(9.0f);
    const float baseline = Baseline(input, kFaceRegular, inputPx);
    dl.SetScissor(input.inset(S(2.0f)));
    if (!imagePickerText.text.empty() && imagePickerText.HasSelection()) {
        const float startX = input.x + textInset + fonts.MeasurePrefix(
                                                          imagePickerText.text,
                                                          imagePickerText.SelectionStart(),
                                                          kFaceRegular, inputPx);
        const float endX = input.x + textInset + fonts.MeasurePrefix(
                                                        imagePickerText.text,
                                                        imagePickerText.SelectionEnd(),
                                                        kFaceRegular, inputPx);
        if (endX > startX) {
            dl.AddRect({startX, input.y + S(4.0f), endX - startX, input.h - S(8.0f)},
                       WithAlpha(palette.accent, 80));
        }
    }
    if (imagePickerText.text.empty()) {
        dl.AddText(fonts, input.x + textInset, baseline, "例如 Textures/wood.png 或 C:\\Pictures\\wood.png",
                   kFaceRegular, inputPx, palette.textMuted);
    } else {
        dl.AddText(fonts, input.x + textInset, baseline, imagePickerText.text, kFaceRegular,
                   inputPx, palette.text);
    }
    const double elapsed = std::max(0.0, lastTime - imagePickerText.blinkStart);
    if (elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58) {
        const float caretX =
            input.x + textInset +
            fonts.MeasurePrefix(imagePickerText.text, imagePickerText.caret, kFaceRegular, inputPx);
        dl.AddRect({caretX, input.y + S(5.0f), std::max(1.0f, S(1.5f)), input.h - S(10.0f)},
                   palette.accent);
    }
    dl.ResetScissor();
    y += S(32.0f) + S(6.0f);
    const Rect errorRect{left, y, right - left, S(18.0f)};
    if (!imagePickerError.empty()) {
        dl.AddTextEllipsized(fonts, left, Baseline(errorRect, kFaceRegular, Px(10.5f)),
                             imagePickerError, kFaceRegular, Px(10.5f), palette.danger,
                             right - left);
    } else {
        dl.AddTextEllipsized(fonts, left, Baseline(errorRect, kFaceRegular, Px(10.5f)),
                             "Enter 确认 · Esc 取消；也可直接点击下方项目图片",
                             kFaceRegular, Px(10.5f), palette.textMuted, right - left);
    }
    y += S(18.0f);
    const int total = static_cast<int>(imagePickerCandidates.size());
    if (total > 0) {
        y += S(10.0f);
        const Rect listLabel{left, y, right - left, S(18.0f)};
        dl.AddText(fonts, left, Baseline(listLabel, kFaceRegular, Px(10.2f)), "项目中的图片",
                   kFaceRegular, Px(10.2f), palette.textMuted);
        const std::string range =
            std::to_string(imagePickerScroll + 1) + "–" +
            std::to_string(std::min(total, imagePickerScroll + kMaxImagePickerVisibleItems)) + " / " +
            std::to_string(total);
        const float rangeW = fonts.Measure(range, kFaceRegular, Px(10.2f));
        dl.AddText(fonts, right - rangeW, Baseline(listLabel, kFaceRegular, Px(10.2f)), range,
                   kFaceRegular, Px(10.2f), palette.textMuted);
        y += S(18.0f);
        const int px = Px(11.0f);
        for (size_t i = 0; i < imagePickerItemRects.size(); ++i) {
            const int absolute = imagePickerScroll + static_cast<int>(i);
            if (absolute >= total) {
                break;
            }
            const Rect item = imagePickerItemRects[i];
            const std::string& candidate = imagePickerCandidates[static_cast<size_t>(absolute)];
            const bool hovered = static_cast<int>(i) == imagePickerHover;
            if (hovered) {
                dl.AddRoundedRect(item, S(6.0f), palette.popupHover);
            }
            dl.AddCircle({item.x + S(9.0f), item.center().y}, S(2.8f),
                         IsBakedMaterialImage(candidate) ? palette.warning : palette.accent, 14);
            dl.AddTextEllipsized(fonts, item.x + S(20.0f), Baseline(item, kFaceRegular, px),
                                 candidate, kFaceRegular, px,
                                 hovered ? palette.text : palette.textDim,
                                 std::max(0.0f, item.w - S(24.0f)));
        }
        y += rowH * static_cast<float>(static_cast<int>(imagePickerItemRects.size())) + S(4.0f);
    }
    y += S(14.0f);
    DrawButton(dl, imagePickerCancelRect, "取消", palette.inputBg, palette.inputHover,
               palette.inputHover, palette.text,
               imagePickerCancelRect.contains(mouseX, mouseY), true);
    DrawButton(dl, imagePickerConfirmRect, "使用图片", palette.accent, palette.accentHover,
               WithAlpha(palette.accentHover, 150), palette.accentText,
               imagePickerConfirmRect.contains(mouseX, mouseY), true);
}

void MaterialEditor::Impl::TouchGraph(bool persist) {
    ++graphRevision;
    previewDirty = true;
    dirty = true;
    if (persist) {
        SaveGraph();
    }
}

void MaterialEditor::Impl::ResetHistory() {
    historyEntries.clear();
    historyIndex = -1;
    HistoryEntry baseline;
    baseline.graph = graph;
    baseline.selectedNodeId = selectedNodeId;
    baseline.selectedLink = selectedLink;
    baseline.label = "初始状态";
    historyEntries.push_back(std::move(baseline));
    historyIndex = 0;
}

void MaterialEditor::Impl::CommitHistory(const std::string& label) {
    if (historyIndex < 0 || historyIndex >= static_cast<int>(historyEntries.size())) {
        ResetHistory();
        return;
    }
    const HistoryEntry& previous = historyEntries[static_cast<size_t>(historyIndex)];
    if (SerializeGraph(previous.graph) == SerializeGraph(graph)) {
        // The edit was a no-op (for example a field committed with its old
        // value): keep the existing timeline and do not add a duplicate row.
        return;
    }
    HistoryEntry entry;
    entry.graph = graph;
    entry.selectedNodeId = selectedNodeId;
    entry.selectedLink = selectedLink;
    entry.label = label.empty() ? "编辑材质" : label;
    // A new edit after undo discards the abandoned redo branch.
    if (historyIndex + 1 < static_cast<int>(historyEntries.size())) {
        historyEntries.resize(static_cast<size_t>(historyIndex + 1));
    }
    historyEntries.push_back(std::move(entry));
    historyIndex = static_cast<int>(historyEntries.size()) - 1;
    if (static_cast<int>(historyEntries.size()) > kMaxMaterialHistoryEntries) {
        const int drop = static_cast<int>(historyEntries.size()) - kMaxMaterialHistoryEntries;
        historyEntries.erase(historyEntries.begin(),
                             historyEntries.begin() + static_cast<std::ptrdiff_t>(drop));
        historyIndex -= drop;
    }
}

void MaterialEditor::Impl::RestoreHistory(int index) {
    if (index < 0 || index >= static_cast<int>(historyEntries.size())) {
        return;
    }
    if (index == historyIndex) {
        return;
    }
    editing = false;
    editError.clear();
    editText = TextEditState{};
    dragMode = DragMode::None;
    nodeDrag = NodeDragState{};
    scalarDrag = ScalarDragState{};
    wireDrag = WireDragState{};
    popupKind = PopupKind::None;
    popupHover = -1;
    CancelImagePicker();
    const HistoryEntry& entry = historyEntries[static_cast<size_t>(index)];
    graph = entry.graph;
    selectedNodeId = FindNode(graph, entry.selectedNodeId) ? entry.selectedNodeId : -1;
    selectedLink = entry.selectedLink >= 0 && entry.selectedLink < static_cast<int>(graph.links.size())
                       ? entry.selectedLink
                       : -1;
    historyIndex = index;
    ++graphRevision;
    previewDirty = true;
    dirty = true;
    SaveGraph();
}

bool MaterialEditor::Impl::UndoHistory() {
    if (historyIndex <= 0 || historyIndex >= static_cast<int>(historyEntries.size())) {
        return false;
    }
    RestoreHistory(historyIndex - 1);
    SetToast("已撤销：" + historyEntries[static_cast<size_t>(historyIndex)].label);
    return true;
}

bool MaterialEditor::Impl::RedoHistory() {
    if (historyIndex < 0 ||
        historyIndex + 1 >= static_cast<int>(historyEntries.size())) {
        return false;
    }
    RestoreHistory(historyIndex + 1);
    SetToast("已重做：" + historyEntries[static_cast<size_t>(historyIndex)].label);
    return true;
}

std::string MaterialEditor::Impl::ParamLabelForSlot(NodeType type, int slot) const {
    for (const ParamDesc& desc : NodeInfo(type).params) {
        if (desc.slot == slot && desc.kind != ParamKind::Ramp) {
            return desc.label;
        }
    }
    return "参数";
}

std::string MaterialEditor::Impl::HitHistoryLabel(const Hit& hit) const {
    const GraphNode* node = FindNode(graph, hit.nodeId);
    const std::string nodeTitle = node ? NodeInfo(node->type).title : "节点";
    switch (hit.kind) {
    case HitKind::Scalar:
        return "调整参数：" + nodeTitle + " · " +
               (node ? ParamLabelForSlot(node->type, hit.slot) : std::string("参数"));
    case HitKind::RampPosition:
        return "调整色带色标位置";
    case HitKind::RampColor:
        return "调整色带颜色";
    default:
        return "编辑" + nodeTitle;
    }
}

void MaterialEditor::Impl::EnsurePacked() {
    if (packedRevision == graphRevision && packedValid) {
        return;
    }
    gpuImageError.clear();
    packedValid = BuildMaterialGpuGraph(graph, gpuNodes, gpuLinks, surfaceNode, bumpNode,
                                        projectRoot, &gpuImages, &gpuImageError);
    BuildImageThumbnails();
    RecordImageStamps();
    packedRevision = graphRevision;
}

void MaterialEditor::Impl::BuildImageThumbnails() {
    constexpr int kThumb = 64;
    gpuImageThumbs.clear();
    gpuImageThumbs.reserve(gpuImages.size());
    for (const MaterialGpuImage& image : gpuImages) {
        std::vector<Color> thumb(static_cast<size_t>(kThumb) * kThumb, Color{0x0A, 0x10, 0x18, 255});
        if (image.width == 0 || image.height == 0 ||
            image.rgba.size() != static_cast<size_t>(image.width) * image.height * 4u) {
            gpuImageThumbs.push_back(std::move(thumb));
            continue;
        }
        const float scale = std::min(static_cast<float>(kThumb) / static_cast<float>(image.width),
                                     static_cast<float>(kThumb) / static_cast<float>(image.height));
        const int drawW = std::max(1, static_cast<int>(std::lround(image.width * scale)));
        const int drawH = std::max(1, static_cast<int>(std::lround(image.height * scale)));
        const int offsetX = (kThumb - drawW) / 2;
        const int offsetY = (kThumb - drawH) / 2;
        for (int y = 0; y < drawH; ++y) {
            const uint32_t sy = std::min(image.height - 1u,
                                         static_cast<uint32_t>(y * image.height / drawH));
            for (int x = 0; x < drawW; ++x) {
                const uint32_t sx = std::min(image.width - 1u,
                                             static_cast<uint32_t>(x * image.width / drawW));
                const size_t src = (static_cast<size_t>(sy) * image.width + sx) * 4u;
                Color pixel{image.rgba[src], image.rgba[src + 1u], image.rgba[src + 2u], 255};
                thumb[static_cast<size_t>(offsetY + y) * kThumb + offsetX + x] = pixel;
            }
        }
        gpuImageThumbs.push_back(std::move(thumb));
    }
}

void MaterialEditor::Impl::RecordImageStamps() {
    imageStamps.clear();
    for (const GraphNode& node : graph.nodes) {
        if (node.type != NodeType::Image || node.imagePath.empty()) {
            continue;
        }
        ImageFileStamp stamp;
        stamp.path = ResolveMaterialImagePath(projectRoot, node.imagePath);
        std::error_code ec;
        stamp.exists = std::filesystem::is_regular_file(stamp.path, ec);
        if (stamp.exists) {
            const auto writeTime = std::filesystem::last_write_time(stamp.path, ec);
            if (!ec) {
                stamp.writeTime = writeTime;
                stamp.size = std::filesystem::file_size(stamp.path, ec);
            }
            if (ec) {
                stamp.exists = false;
            }
        }
        imageStamps.push_back(std::move(stamp));
    }
}

bool MaterialEditor::Impl::ImageInputsChanged() const {
    for (const ImageFileStamp& stamp : imageStamps) {
        std::error_code ec;
        const bool exists = std::filesystem::is_regular_file(stamp.path, ec);
        if (ec || exists != stamp.exists) {
            return true;
        }
        if (!exists) {
            continue;
        }
        const auto writeTime = std::filesystem::last_write_time(stamp.path, ec);
        if (ec || writeTime != stamp.writeTime) {
            return true;
        }
        const std::uintmax_t size = std::filesystem::file_size(stamp.path, ec);
        if (ec || size != stamp.size) {
            return true;
        }
    }
    return false;
}

const MaterialGpuImage* MaterialEditor::Impl::LoadedImageForNode(const GraphNode& node) const {
    if (node.type != NodeType::Image || node.imagePath.empty()) {
        return nullptr;
    }
    const std::string key = ResolveMaterialImagePath(projectRoot, node.imagePath).generic_u8string();
    const std::string lowerKey = LowerAscii(key);
    for (const MaterialGpuImage& image : gpuImages) {
        if (LowerAscii(image.sourcePath) == lowerKey) {
            return &image;
        }
    }
    return nullptr;
}

bool MaterialEditor::Impl::NodeFeedsOutput(int nodeId) const {
    std::set<int> visited;
    std::vector<int> stack{nodeId};
    while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        if (!visited.insert(current).second) {
            continue;
        }
        const GraphNode* node = FindNode(graph, current);
        if (node && node->type == NodeType::Output) {
            return true;
        }
        for (const GraphLink& link : graph.links) {
            if (link.fromNode == current) {
                stack.push_back(link.toNode);
            }
        }
    }
    return false;
}

void MaterialEditor::Impl::EnsurePreview() {
    if (!previewDirty && !previewPixels.empty()) {
        return;
    }
    EnsurePacked();
    if (!packedValid) {
        previewAvailable = false;
        previewError = "材质没有有效的输出节点";
        previewPixels.clear();
        previewDirty = false;
        return;
    }
    const int width = kPreviewPixelW * kPreviewSuperSample;
    const int height = kPreviewPixelH * kPreviewSuperSample;
    std::vector<Color> full;
    std::string error;
    const bool ok = EvaluateMaterialGpu(gpuNodes, gpuLinks, width, height,
                                         MaterialComputeMode::Preview, surfaceNode, bumpNode,
                                         full, &error, &gpuImages);
    if (!ok) {
        previewAvailable = false;
        previewError = error.empty() ? "GPU 预览不可用" : error;
        previewPixels.clear();
        previewDirty = false;
        return;
    }
    previewPixels.assign(static_cast<size_t>(kPreviewPixelW) * kPreviewPixelH, Color{});
    for (int y = 0; y < kPreviewPixelH; ++y) {
        for (int x = 0; x < kPreviewPixelW; ++x) {
            unsigned int r = 0;
            unsigned int g = 0;
            unsigned int b = 0;
            for (int oy = 0; oy < kPreviewSuperSample; ++oy) {
                for (int ox = 0; ox < kPreviewSuperSample; ++ox) {
                    const Color& c = full[static_cast<size_t>(y * kPreviewSuperSample + oy) * width +
                                              static_cast<size_t>(x * kPreviewSuperSample + ox)];
                    r += c.r;
                    g += c.g;
                    b += c.b;
                }
            }
            const int samples = kPreviewSuperSample * kPreviewSuperSample;
            previewPixels[static_cast<size_t>(y) * kPreviewPixelW + x] = {
                static_cast<uint8_t>((r + samples / 2) / samples),
                static_cast<uint8_t>((g + samples / 2) / samples),
                static_cast<uint8_t>((b + samples / 2) / samples), 255};
        }
    }
    previewAvailable = true;
    previewError.clear();
    previewDirty = false;
    previewMs = QueryMaterialGpuStats().lastDispatchMilliseconds;
}

void MaterialEditor::Impl::FitView() {
    if (canvasRect.w <= 1.0f || canvasRect.h <= 1.0f || graph.nodes.empty()) {
        panX = 24.0f;
        panY = 20.0f;
        zoom = 1.0f;
        return;
    }
    float minX = 1.0e9f;
    float minY = 1.0e9f;
    float maxX = -1.0e9f;
    float maxY = -1.0e9f;
    for (const GraphNode& node : graph.nodes) {
        const Rect r = NodeDipRect(node);
        minX = std::min(minX, r.x);
        minY = std::min(minY, r.y);
        maxX = std::max(maxX, r.right());
        maxY = std::max(maxY, r.bottom());
    }
    const float graphW = std::max(1.0f, maxX - minX);
    const float graphH = std::max(1.0f, maxY - minY);
    const float margin = 34.0f;
    const float fitX = (canvasRect.w / scale - margin * 2.0f) / graphW;
    const float fitY = (canvasRect.h / scale - margin * 2.0f) / graphH;
    zoom = std::clamp(std::min({fitX, fitY, 1.05f}), kMinZoom, kMaxZoom);
    panX = (canvasRect.w - graphW * scale * zoom) * 0.5f - minX * scale * zoom;
    panY = (canvasRect.h - graphH * scale * zoom) * 0.5f - minY * scale * zoom;
}

void MaterialEditor::Impl::ClampRightScroll() {
    const float viewport = inspectorBodyRect.h;
    const float maxScroll = std::max(0.0f, rightContentHeight - viewport);
    rightScroll = std::clamp(rightScroll, 0.0f, maxScroll);
}

void MaterialEditor::Impl::UpdateLayout(const Rect& body) {
    bodyRect = body;
    const float toolbarH = std::min(S(kToolbarHeightDip), body.h);
    const float statusH = std::min(S(kStatusHeightDip), std::max(0.0f, body.h - toolbarH));
    toolbarRect = {body.x, body.y, body.w, toolbarH};
    statusRect = {body.x, body.bottom() - statusH, body.w, statusH};
    contentRect = {body.x, body.y + toolbarH, body.w,
                   std::max(0.0f, body.h - toolbarH - statusH)};
    const float logicalWidth = body.w / std::max(scale, 0.01f);
    showRight = logicalWidth >= 660.0f && contentRect.h > S(190.0f);
    if (showRight) {
        const float rightWidthDip = std::clamp(logicalWidth * 0.268f, 276.0f, 326.0f);
        const float rw = std::min(contentRect.w, S(rightWidthDip));
        rightPaneRect = {contentRect.right() - rw, contentRect.y, rw, contentRect.h};
        canvasRect = {contentRect.x, contentRect.y, contentRect.w - rw, contentRect.h};
    } else {
        rightPaneRect = {};
        canvasRect = contentRect;
    }
    if (!viewInitialized ||
        (!viewManual && (std::fabs(canvasRect.w - lastCanvasW) > 0.5f ||
                         std::fabs(canvasRect.h - lastCanvasH) > 0.5f))) {
        FitView();
        viewInitialized = true;
    }
    lastCanvasW = canvasRect.w;
    lastCanvasH = canvasRect.h;

    // Toolbar geometry (hit-testing mirrors drawing).
    const float cy = toolbarRect.center().y;
    float x = toolbarRect.x + S(18.0f);
    materialOrbRect = {x, cy - S(12.0f), S(24.0f), S(24.0f)};
    x += S(34.0f);
    const int titlePx = Px(14.0f);
    const float titleW = fonts.Measure(materialName, kFaceBold, titlePx);
    titleRect = {x, cy - S(14.0f), titleW + S(3.0f), S(28.0f)};
    x += titleW;
    const int pillPx = Px(10.5f);
    const float pillW = fonts.Measure("主材质", kFaceRegular, pillPx) + S(18.0f);
    pillRect = {x + S(11.0f), cy - S(10.0f), pillW, S(20.0f)};
    x = pillRect.right() + S(22.0f);
    const float buttonH = S(30.0f);
    addButtonRect = {x, cy - buttonH * 0.5f, S(116.0f), buttonH};
    fitButtonRect = {addButtonRect.right() + S(8.0f), cy - buttonH * 0.5f, S(82.0f), buttonH};
    bakeButtonRect = {};
    if (showRight) {
        bakeButtonRect = {toolbarRect.right() - S(16.0f) - S(110.0f), cy - buttonH * 0.5f,
                          S(110.0f), buttonH};
    }
    if (pillRect.right() + S(14.0f) > addButtonRect.x) {
        pillRect = {};
    }
    if (fitButtonRect.right() + S(12.0f) > toolbarRect.right() - S(12.0f)) {
        fitButtonRect = {};
    }
    if (addButtonRect.right() > toolbarRect.right() - S(8.0f)) {
        addButtonRect.w = std::max(0.0f, toolbarRect.right() - addButtonRect.x - S(8.0f));
    }

    previewCardRect = {};
    previewImageRect = {};
    bottomCardRect = {};
    inspectorBodyRect = {};
    inspectorViewRect = {};
    tabNodeRect = {};
    tabBakeRect = {};
    if (showRight) {
        const float marginX = S(14.0f);
        const float top = rightPaneRect.y + S(12.0f);
        const float cardW = rightPaneRect.w - marginX * 2.0f;
        const float innerInset = S(14.0f);
        const float imgW = cardW - innerInset * 2.0f;
        const float imgH = imgW / kPreviewAspect;
        const float headerH = S(22.0f);
        const float footerH = S(18.0f);
        const float cardH = innerInset + headerH + S(10.0f) + imgH + S(9.0f) + footerH + innerInset;
        previewCardRect = {rightPaneRect.x + marginX, top, cardW, cardH};
        previewImageRect = {previewCardRect.x + innerInset,
                            previewCardRect.y + innerInset + headerH + S(10.0f), imgW, imgH};
        const float bottomY = previewCardRect.bottom() + S(12.0f);
        bottomCardRect = {previewCardRect.x, bottomY, cardW,
                          std::max(0.0f, rightPaneRect.bottom() - S(12.0f) - bottomY)};
        inspectorBodyRect = {bottomCardRect.x + S(1.0f),
                             bottomCardRect.y + S(kBottomTabHeightDip), bottomCardRect.w - S(2.0f),
                             std::max(0.0f, bottomCardRect.h - S(kBottomTabHeightDip))};
        inspectorViewRect = inspectorBodyRect;
        tabNodeRect = {bottomCardRect.x + S(12.0f), bottomCardRect.y + S(6.0f), S(88.0f),
                       S(32.0f)};
        tabBakeRect = {tabNodeRect.right() + S(2.0f), tabNodeRect.y, S(70.0f), S(32.0f)};
    }
    ClampRightScroll();
}

// ---------------------------------------------------------------------------
// Document values and editor hit targets
// ---------------------------------------------------------------------------

void MaterialEditor::Impl::SelectNode(int id) {
    if (FindNode(graph, id) == nullptr) {
        return;
    }
    selectedNodeId = id;
    selectedLink = -1;
}

void MaterialEditor::Impl::SetToast(const std::string& text) {
    toastText = text;
    toastUntil = lastTime + 2.8f;
}

PinRef MaterialEditor::Impl::PinAt(float x, float y) const {
    for (auto it = graph.nodes.rbegin(); it != graph.nodes.rend(); ++it) {
        const NodeDesc& info = NodeInfo(it->type);
        for (int pin = 0; pin < info.outputCount; ++pin) {
            if (PinHitRect(*it, true, pin).contains(x, y)) {
                return {it->id, true, pin};
            }
        }
        for (int pin = 0; pin < info.inputCount; ++pin) {
            if (PinHitRect(*it, false, pin).contains(x, y)) {
                return {it->id, false, pin};
            }
        }
    }
    return {};
}

int MaterialEditor::Impl::NodeAt(float x, float y) const {
    for (auto it = graph.nodes.rbegin(); it != graph.nodes.rend(); ++it) {
        const Rect r = NodeScreenRect(*it);
        if (r.contains(x, y)) {
            return it->id;
        }
    }
    return -1;
}

std::vector<Vec2> MaterialEditor::Impl::WireCurve(Vec2 from, Vec2 to) const {
    const float dx = std::max(std::fabs(to.x - from.x) * 0.5f, S(44.0f) * std::min(zoom, 1.1f));
    const Vec2 c1{from.x + dx, from.y};
    const Vec2 c2{to.x - dx, to.y};
    std::vector<Vec2> points;
    points.reserve(29);
    for (int i = 0; i <= 28; ++i) {
        points.push_back(CubicPoint(from, c1, c2, to, static_cast<float>(i) / 28.0f));
    }
    return points;
}

int MaterialEditor::Impl::LinkAt(float x, float y) const {
    int best = -1;
    float bestDistance = std::max(S(6.5f), S(4.0f) * zoom);
    for (size_t i = 0; i < graph.links.size(); ++i) {
        const GraphLink& link = graph.links[i];
        const GraphNode* fromNode = FindNode(graph, link.fromNode);
        const GraphNode* toNode = FindNode(graph, link.toNode);
        if (!fromNode || !toNode) {
            continue;
        }
        const std::vector<Vec2> points =
            WireCurve(PinCenterScreen(*fromNode, true, link.fromPin),
                      PinCenterScreen(*toNode, false, link.toPin));
        for (size_t j = 1; j < points.size(); ++j) {
            const float d = DistanceToSegment({x, y}, points[j - 1], points[j]);
            if (d < bestDistance) {
                bestDistance = d;
                best = static_cast<int>(i);
            }
        }
    }
    return best;
}

const Hit* MaterialEditor::Impl::HitAt(float x, float y) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->rect.contains(x, y)) {
            return &(*it);
        }
    }
    return nullptr;
}

Hit* MaterialEditor::Impl::HitAt(float x, float y) {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->rect.contains(x, y)) {
            return &(*it);
        }
    }
    return nullptr;
}

bool MaterialEditor::Impl::SameHitTarget(const Hit& a, const Hit& b) const {
    return a.kind == b.kind && a.nodeId == b.nodeId && a.slot == b.slot &&
           a.component == b.component && a.aux == b.aux;
}

float MaterialEditor::Impl::CurrentHitValue(const Hit& hit) const {
    const GraphNode* node = FindNode(graph, hit.nodeId);
    if (!node) {
        return 0.0f;
    }
    switch (hit.kind) {
    case HitKind::Scalar:
        if (hit.component >= 0) {
            return node->params[static_cast<size_t>(hit.slot + hit.component)];
        }
        return node->params[static_cast<size_t>(hit.slot)];
    case HitKind::RampPosition:
        return node->params[static_cast<size_t>(kSlotRampPosition0 + hit.aux)];
    case HitKind::RampColor:
        return node->params[static_cast<size_t>(kSlotRampColor0 + hit.aux * 3 + hit.component)];
    default:
        return 0.0f;
    }
}

std::string MaterialEditor::Impl::HitDisplayText(const Hit& hit) const {
    const float value = CurrentHitValue(hit);
    if (hit.kind == HitKind::RampPosition) {
        return FormatFloat(value, 2);
    }
    if (!std::isfinite(value)) {
        return "0.00";
    }
    return FormatFloat(value, 2);
}

float MaterialEditor::Impl::HitNormalized(const Hit& hit, float value) const {
    const float range = hit.maxValue - hit.minValue;
    if (range <= 0.000001f) {
        return 0.0f;
    }
    return std::clamp((value - hit.minValue) / range, 0.0f, 1.0f);
}

bool MaterialEditor::Impl::ApplyHitValue(const Hit& hit, float value, int decimals) {
    GraphNode* node = FindNode(graph, hit.nodeId);
    if (!node) {
        return false;
    }
    const float factor = std::pow(10.0f, static_cast<float>(decimals));
    const float rounded = std::round(value * factor) / factor;
    switch (hit.kind) {
    case HitKind::Scalar: {
        const float clamped = std::clamp(rounded, hit.minValue, hit.maxValue);
        if (hit.component >= 0) {
            node->params[static_cast<size_t>(hit.slot + hit.component)] = clamped;
        } else {
            node->params[static_cast<size_t>(hit.slot)] = clamped;
        }
        return true;
    }
    case HitKind::RampPosition:
        RampMoveStop(*node, hit.aux, rounded);
        return true;
    case HitKind::RampColor:
        node->params[static_cast<size_t>(kSlotRampColor0 + hit.aux * 3 + hit.component)] =
            std::clamp(rounded, 0.0f, 1.0f);
        return true;
    default:
        return false;
    }
}

void MaterialEditor::Impl::BeginTextEdit(const Hit& hit) {
    editing = true;
    editHit = hit;
    editError.clear();
    editText = TextEditState{};
    editText.text = FormatEditableFloat(CurrentHitValue(hit));
    editText.caret = editText.text.size();
    editText.anchor = editText.caret;
    editText.blinkStart = lastTime;
}

void MaterialEditor::Impl::CancelTextEdit() {
    editing = false;
    editError.clear();
    editText = TextEditState{};
}

bool MaterialEditor::Impl::CommitTextEdit(bool keepEditingOnError) {
    if (!editing) {
        return true;
    }
    float value = 0.0f;
    bool valid = ParseFiniteFloat(editText.text, value);
    if (valid) {
        if (editHit.kind == HitKind::RampPosition) {
            valid = value >= 0.0f && value <= 1.0f;
        } else {
            valid = value >= editHit.minValue - 0.0001f && value <= editHit.maxValue + 0.0001f;
        }
    }
    if (!valid) {
        if (keepEditingOnError) {
            editError = "超出范围或不是有效数字";
            return false;
        }
        CancelTextEdit();
        return false;
    }
    if (!ApplyHitValue(editHit, value, 4)) {
        CancelTextEdit();
        return false;
    }
    const Hit committed = editHit;
    editing = false;
    editError.clear();
    editText = TextEditState{};
    TouchGraph(true);
    CommitHistory(HitHistoryLabel(committed));
    return true;
}

void MaterialEditor::Impl::UpdateShortcuts(const UiInput& input, bool& handled) {
    if (editing || popupKind != PopupKind::None) {
        return;
    }
    const bool insideBody = bodyRect.contains(mouseX, mouseY);
    if (!insideBody) {
        return;
    }
    if (input.ctrl && !input.alt) {
        if (ContainsKey(input, GLFW_KEY_Z) && !input.shift) {
            if (UndoHistory()) {
                handled = true;
                return;
            }
        } else if (ContainsKey(input, GLFW_KEY_Y)) {
            if (RedoHistory()) {
                handled = true;
                return;
            }
        }
    }
    if (!input.ctrl && !input.alt) {
        if (ContainsKey(input, GLFW_KEY_DELETE) || ContainsKey(input, GLFW_KEY_BACKSPACE)) {
            if (selectedNodeId >= 0 || selectedLink >= 0) {
                DeleteSelection();
                handled = true;
                return;
            }
        }
        if (input.shift && ContainsKey(input, GLFW_KEY_A) && canvasRect.contains(mouseX, mouseY)) {
            OpenAddPopup(mouseX, mouseY, false);
            handled = true;
            return;
        }
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (wireDrag.active) {
            wireDrag = WireDragState{};
            handled = true;
        } else if (dragMode == DragMode::Node || dragMode == DragMode::Scalar) {
            dragMode = DragMode::None;
            handled = true;
        } else if (selectedLink >= 0 || selectedNodeId >= 0) {
            selectedLink = -1;
            selectedNodeId = -1;
            handled = true;
        }
    }
}

void MaterialEditor::Impl::DeleteSelection() {
    if (selectedLink >= 0) {
        if (RemoveLink(graph, selectedLink)) {
            selectedLink = -1;
            TouchGraph(true);
            CommitHistory("删除连接");
            SetToast("已删除连接");
        }
        selectedLink = -1;
        return;
    }
    GraphNode* node = FindNode(graph, selectedNodeId);
    if (!node) {
        selectedNodeId = -1;
        return;
    }
    if (node->type == NodeType::Output) {
        SetToast("材质输出节点不可删除");
        return;
    }
    const std::string title = NodeInfo(node->type).title;
    if (DeleteNode(graph, selectedNodeId)) {
        selectedNodeId = -1;
        selectedLink = -1;
        TouchGraph(true);
        CommitHistory("删除节点：" + title);
        SetToast("已删除：" + title);
    }
}

bool MaterialEditor::Impl::WireCandidate(const PinRef& candidate) const {
    if (!wireDrag.active || !candidate.Valid()) {
        return false;
    }
    const GraphNode* origin = FindNode(graph, wireDrag.nodeId);
    const GraphNode* target = FindNode(graph, candidate.nodeId);
    if (!origin || !target) {
        return false;
    }
    if (candidate.nodeId == wireDrag.nodeId) {
        return false;
    }
    const NodeDesc& originInfo = NodeInfo(origin->type);
    const NodeDesc& targetInfo = NodeInfo(target->type);
    if (wireDrag.fromOutput) {
        if (candidate.output || candidate.pin < 0 || candidate.pin >= targetInfo.inputCount ||
            wireDrag.pin < 0 || wireDrag.pin >= originInfo.outputCount) {
            return false;
        }
        return PinKindCompatible(originInfo.outputs[wireDrag.pin].kind,
                                 targetInfo.inputs[candidate.pin].kind) &&
               CanConnect(graph, origin->id, wireDrag.pin, target->id, candidate.pin);
    }
    if (!candidate.output || candidate.pin < 0 || candidate.pin >= targetInfo.outputCount ||
        wireDrag.pin < 0 || wireDrag.pin >= originInfo.inputCount) {
        return false;
    }
    return PinKindCompatible(targetInfo.outputs[candidate.pin].kind,
                             originInfo.inputs[wireDrag.pin].kind) &&
           CanConnect(graph, target->id, candidate.pin, origin->id, wireDrag.pin);
}

void MaterialEditor::Impl::BeginWireDrag(const PinRef& origin) {
    const GraphNode* node = FindNode(graph, origin.nodeId);
    if (!node) {
        return;
    }
    wireDrag = WireDragState{};
    if (origin.output) {
        wireDrag = {true, true, origin.nodeId, origin.pin};
        dragMode = DragMode::Wire;
        selectedLink = -1;
        return;
    }
    const int existing = LinkAtInput(graph, origin.nodeId, origin.pin);
    if (existing >= 0) {
        const GraphLink link = graph.links[static_cast<size_t>(existing)];
        RemoveLink(graph, existing);
        selectedLink = -1;
        wireDrag = {true, true, link.fromNode, link.fromPin};
        dragMode = DragMode::Wire;
        TouchGraph(false);
    } else {
        wireDrag = {true, false, origin.nodeId, origin.pin};
        dragMode = DragMode::Wire;
        selectedLink = -1;
    }
}

void MaterialEditor::Impl::FinishWireDrag(const UiInput& input) {
    const PinRef target = PinAt(input.mouseX, input.mouseY);
    std::string error;
    bool connected = false;
    if (target.Valid() && target.nodeId != wireDrag.nodeId) {
        int fromNode = -1;
        int fromPin = -1;
        int toNode = -1;
        int toPin = -1;
        if (wireDrag.fromOutput && !target.output) {
            fromNode = wireDrag.nodeId;
            fromPin = wireDrag.pin;
            toNode = target.nodeId;
            toPin = target.pin;
        } else if (!wireDrag.fromOutput && target.output) {
            fromNode = target.nodeId;
            fromPin = target.pin;
            toNode = wireDrag.nodeId;
            toPin = wireDrag.pin;
        }
        if (fromNode >= 0) {
            if (CanConnect(graph, fromNode, fromPin, toNode, toPin, &error)) {
                connected = Connect(graph, fromNode, fromPin, toNode, toPin);
                if (connected) {
                    selectedNodeId = toNode;
                    selectedLink = -1;
                    TouchGraph(true);
                    CommitHistory("连接节点");
                    SetToast("已连接 · " + std::string(NodeInfo(FindNode(graph, toNode)->type).title));
                }
            } else if (!error.empty()) {
                SetToast(error);
            }
        }
    }
    if (!connected) {
        if (dirty) {
            SaveGraph();
        }
        // Re-routing an input detaches its old wire while the drag is in
        // progress; cancelling or dropping on empty canvas is still an edit.
        CommitHistory("断开连接");
    }
    wireDrag = WireDragState{};
    if (dragMode == DragMode::Wire) {
        dragMode = DragMode::None;
    }
}

void MaterialEditor::Impl::OpenAddPopup(float x, float y, bool fromToolbar) {
    popupKind = PopupKind::AddNode;
    popupEnumKind = EnumKind::None;
    popupNodeId = -1;
    popupSlot = -1;
    popupItems.clear();
    popupValues.clear();
    popupHover = -1;
    bool hasOutput = false;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Output) {
            hasOutput = true;
        }
    }
    const float itemH = S(29.0f);
    const float pad = S(6.0f);
    const float width = S(228.0f);
    for (int i = 0; i < static_cast<int>(NodeType::Count); ++i) {
        if (i == static_cast<int>(NodeType::Image)) {
            continue; // Presented with the other texture nodes below.
        }
        const NodeType type = static_cast<NodeType>(i);
        if (type == NodeType::Output && hasOutput) {
            continue;
        }
        popupValues.push_back(i);
        if (type == NodeType::Checker) {
            popupValues.push_back(static_cast<int>(NodeType::Image));
        }
    }
    const float height = pad * 2.0f + itemH * static_cast<float>(popupValues.size());
    float px = x;
    float py = y;
    if (fromToolbar) {
        px = addButtonRect.x;
        py = addButtonRect.bottom() + S(6.0f);
        const Vec2 center = GraphFromScreen(canvasRect.center().x, canvasRect.center().y);
        pendingAddX = center.x - kNodeWidthDip * 0.5f;
        pendingAddY = center.y - 72.0f / std::max(zoom, 0.01f);
    } else {
        px = x - S(14.0f);
        py = y - S(10.0f);
        const Vec2 point = GraphFromScreen(x, y);
        pendingAddX = point.x - 36.0f / std::max(zoom, 0.01f);
        pendingAddY = point.y - 20.0f / std::max(zoom, 0.01f);
    }
    px = std::clamp(px, bodyRect.x + S(8.0f), std::max(bodyRect.x + S(8.0f), bodyRect.right() - S(8.0f) - width));
    py = std::clamp(py, bodyRect.y + S(8.0f), std::max(bodyRect.y + S(8.0f), bodyRect.bottom() - S(8.0f) - height));
    popupRect = {px, py, width, height};
    for (size_t i = 0; i < popupValues.size(); ++i) {
        popupItems.push_back({px + S(5.0f), py + pad + itemH * static_cast<float>(i), width - S(10.0f), itemH});
    }
}

void MaterialEditor::Impl::OpenEnumPopup(const Hit& hit) {
    const GraphNode* node = FindNode(graph, hit.nodeId);
    if (!node) {
        return;
    }
    popupKind = PopupKind::Enum;
    popupEnumKind = hit.enumKind;
    popupNodeId = hit.nodeId;
    popupSlot = hit.slot;
    popupItems.clear();
    popupValues.clear();
    popupHover = -1;
    const int count = EnumOptionCount(hit.enumKind);
    const float itemH = S(29.0f);
    const float pad = S(6.0f);
    const float width = S(168.0f);
    for (int i = 0; i < count; ++i) {
        popupValues.push_back(i);
    }
    const float height = pad * 2.0f + itemH * static_cast<float>(count);
    float px = std::clamp(hit.rect.x, bodyRect.x + S(8.0f),
                          std::max(bodyRect.x + S(8.0f), bodyRect.right() - S(8.0f) - width));
    float py = hit.rect.bottom() + S(4.0f);
    if (py + height > bodyRect.bottom() - S(8.0f)) {
        py = hit.rect.y - S(4.0f) - height;
    }
    py = std::clamp(py, bodyRect.y + S(8.0f),
                    std::max(bodyRect.y + S(8.0f), bodyRect.bottom() - S(8.0f) - height));
    popupRect = {px, py, width, height};
    for (int i = 0; i < count; ++i) {
        popupItems.push_back({px + S(5.0f), py + pad + itemH * static_cast<float>(i), width - S(10.0f), itemH});
    }
}

void MaterialEditor::Impl::ActivatePopupItem(int index) {
    if (index < 0 || index >= static_cast<int>(popupValues.size())) {
        return;
    }
    if (popupKind == PopupKind::AddNode) {
        const NodeType type = static_cast<NodeType>(popupValues[static_cast<size_t>(index)]);
        const int id = AddNode(graph, type, pendingAddX, pendingAddY);
        if (id >= 0) {
            selectedNodeId = id;
            selectedLink = -1;
            rightTab = 0;
            rightScroll = 0.0f;
            TouchGraph(true);
            CommitHistory("添加节点：" + std::string(NodeInfo(type).title));
            SetToast("已添加：" + std::string(NodeInfo(type).title));
        } else {
            SetToast("无法添加节点");
        }
    } else if (popupKind == PopupKind::Enum) {
        GraphNode* node = FindNode(graph, popupNodeId);
        if (node) {
            const float value = static_cast<float>(popupValues[static_cast<size_t>(index)]);
            const std::string paramLabel = ParamLabelForSlot(node->type, popupSlot);
            node->params[static_cast<size_t>(popupSlot)] = value;
            TouchGraph(true);
            CommitHistory("修改参数：" + paramLabel + " → " +
                          EnumLabel(popupEnumKind, popupValues[static_cast<size_t>(index)]));
        }
    }
}

void MaterialEditor::Impl::HandleHitPress(const Hit& hit) {
    switch (hit.kind) {
    case HitKind::ToolbarAdd:
        OpenAddPopup(addButtonRect.x, addButtonRect.bottom() + S(6.0f), true);
        break;
    case HitKind::ToolbarFit:
        viewManual = false;
        viewInitialized = false;
        FitView();
        viewInitialized = true;
        SetToast("已适应画布");
        break;
    case HitKind::ToolbarBake:
        if (showRight) {
            rightTab = 1;
            rightScroll = 0.0f;
            ClampRightScroll();
        }
        break;
    case HitKind::TabInspector:
        rightTab = 0;
        rightScroll = 0.0f;
        ClampRightScroll();
        break;
    case HitKind::TabBake:
        rightTab = 1;
        rightScroll = 0.0f;
        ClampRightScroll();
        break;
    case HitKind::NodeDuplicate: {
        const GraphNode* source = FindNode(graph, hit.nodeId);
        if (source && source->type != NodeType::Output) {
            const NodeType sourceType = source->type;
            const int copy = DuplicateNode(graph, hit.nodeId, 28.0f);
            if (copy >= 0) {
                selectedNodeId = copy;
                selectedLink = -1;
                rightScroll = 0.0f;
                TouchGraph(true);
                CommitHistory("复制节点：" + std::string(NodeInfo(sourceType).title));
                SetToast(std::string("已复制：") + NodeInfo(sourceType).title);
            }
        }
        break;
    }
    case HitKind::NodeDelete:
        selectedNodeId = hit.nodeId;
        selectedLink = -1;
        DeleteSelection();
        break;
    case HitKind::LinkedDisconnect:
        if (hit.aux >= 0) {
            DisconnectInput(graph, hit.nodeId, hit.aux);
            TouchGraph(true);
            CommitHistory("断开连接");
            SetToast("已断开连接");
        }
        break;
    case HitKind::EnumField:
        OpenEnumPopup(hit);
        break;
    case HitKind::ImageChoose:
        OpenImagePicker(hit.nodeId);
        break;
    case HitKind::ImageClear: {
        GraphNode* node = FindNode(graph, hit.nodeId);
        if (node && node->type == NodeType::Image && !node->imagePath.empty()) {
            node->imagePath.clear();
            TouchGraph(true);
            CommitHistory("清除图片");
            SetToast("已清除图片");
        }
        break;
    }
    case HitKind::RampAdd:
        if (RampAddStop(graph, hit.nodeId)) {
            TouchGraph(true);
            CommitHistory("添加色带色标");
        }
        break;
    case HitKind::RampRemove:
        if (RampRemoveStop(graph, hit.nodeId, hit.aux)) {
            TouchGraph(true);
            CommitHistory("删除色带色标");
        }
        break;
    case HitKind::Scalar:
    case HitKind::RampPosition:
    case HitKind::RampColor:
        scalarDrag.hit = hit;
        scalarDrag.startMouseX = mouseX;
        scalarDrag.startValue = CurrentHitValue(hit);
        scalarDrag.moved = false;
        dragMode = DragMode::Scalar;
        break;
    case HitKind::BakeResolution:
        if (!bakeJob.active) {
            bakeResolution = hit.aux;
        }
        break;
    case HitKind::BakeMap:
        if (!bakeJob.active && hit.aux >= 0 && hit.aux < 6) {
            bakeMapEnabled[static_cast<size_t>(hit.aux)] =
                !bakeMapEnabled[static_cast<size_t>(hit.aux)];
        }
        break;
    case HitKind::BakeStart: {
        std::string error;
        if (!StartBakeInternal(&error) && !error.empty()) {
            SetToast(error);
        }
        break;
    }
    case HitKind::None:
    default:
        break;
    }
}

void MaterialEditor::Impl::UpdateEditInput(const UiInput& input) {
    cursor = editHit.rect.contains(input.mouseX, input.mouseY) ? CursorType::IBeam : CursorType::Arrow;
    if (input.mousePressed) {
        if (editHit.rect.contains(input.mouseX, input.mouseY)) {
            editText.SetCaret(editText.text.size());
            editError.clear();
            return;
        }
        (void)CommitTextEdit(false);
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelTextEdit();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER) ||
        ContainsKey(input, GLFW_KEY_TAB)) {
        (void)CommitTextEdit(true);
        return;
    }
    TextEditLimits limits;
    limits.maxBytes = 32;
    limits.maxCodepoints = 32;
    limits.tabToSpace = true;
    bool changed = TextEditHandleKeys(editText, input, limits);
    changed = TextEditHandleChars(editText, input, limits) || changed;
    if (changed) {
        editError.clear();
        editText.blinkStart = lastTime;
    }
}

void MaterialEditor::Impl::UpdateDragInput(const UiInput& input) {
    if (dragMode == DragMode::Pan) {
        panX = panDrag.startPanX + (input.mouseX - panDrag.startMouseX);
        panY = panDrag.startPanY + (input.mouseY - panDrag.startMouseY);
        cursor = CursorType::Hand;
        if (!input.mouseDownMiddle && !(panDrag.spaceHeld && input.mouseDown)) {
            dragMode = DragMode::None;
            panDrag = PanDragState{};
        }
        return;
    }
    if (dragMode == DragMode::Node) {
        GraphNode* node = FindNode(graph, nodeDrag.nodeId);
        if (!node || !input.mouseDown) {
            if (nodeDrag.moved) {
                const std::string title = node ? std::string(NodeInfo(node->type).title) : std::string("节点");
                if (dirty) {
                    SaveGraph();
                }
                CommitHistory("移动节点：" + title);
            }
            dragMode = DragMode::None;
            nodeDrag = NodeDragState{};
            return;
        }
        const float dx = input.mouseX - nodeDrag.lastMouseX;
        const float dy = input.mouseY - nodeDrag.lastMouseY;
        if (!nodeDrag.moved &&
            std::hypot(input.mouseX - (nodeDrag.lastMouseX), input.mouseY - (nodeDrag.lastMouseY)) > 0.01f) {
            // Threshold is evaluated from the press point stored as the drag
            // anchor; small hand jitter must not move the node.
            if (std::fabs(dx) + std::fabs(dy) >= std::max(1.5f, S(2.5f))) {
                nodeDrag.moved = true;
            }
        }
        if (nodeDrag.moved) {
            node->x += dx / std::max(scale * zoom, 0.01f);
            node->y += dy / std::max(scale * zoom, 0.01f);
            node->x = std::clamp(node->x, -4000.0f, 4000.0f);
            node->y = std::clamp(node->y, -4000.0f, 4000.0f);
            nodeDrag.lastMouseX = input.mouseX;
            nodeDrag.lastMouseY = input.mouseY;
            ++graphRevision;
            previewDirty = true;
            dirty = true;
        }
        cursor = CursorType::Hand;
        if (input.mouseReleased) {
            if (nodeDrag.moved) {
                const std::string title = std::string(NodeInfo(node->type).title);
                SaveGraph();
                CommitHistory("移动节点：" + title);
            }
            dragMode = DragMode::None;
            nodeDrag = NodeDragState{};
        }
        return;
    }
    if (dragMode == DragMode::Wire) {
        cursor = CursorType::Hand;
        if (input.mousePressedRight || ContainsKey(input, GLFW_KEY_ESCAPE)) {
            if (dirty) {
                SaveGraph();
            }
            CommitHistory("断开连接");
            wireDrag = WireDragState{};
            dragMode = DragMode::None;
            return;
        }
        if (input.mouseReleased) {
            FinishWireDrag(input);
        } else if (!input.mouseDown) {
            // Synthetic release without the down flag.
            if (wireDrag.active) {
                wireDrag = WireDragState{};
            }
            if (dirty) {
                SaveGraph();
            }
            CommitHistory("断开连接");
            dragMode = DragMode::None;
        }
        return;
    }
    if (dragMode == DragMode::Scalar) {
        cursor = CursorType::Hand;
        if (input.mouseDown) {
            const float dx = input.mouseX - scalarDrag.startMouseX;
            if (!scalarDrag.moved && std::fabs(dx) >= std::max(1.5f, S(2.5f))) {
                scalarDrag.moved = true;
            }
            if (scalarDrag.moved) {
                const float delta = dx / std::max(scale, 0.01f) * scalarDrag.hit.dragPerDip;
                const float next = std::clamp(scalarDrag.startValue + delta,
                                              scalarDrag.hit.minValue, scalarDrag.hit.maxValue);
                if (ApplyHitValue(scalarDrag.hit, next, 3)) {
                    ++graphRevision;
                    previewDirty = true;
                    dirty = true;
                }
            }
            return;
        }
        if (input.mouseReleased) {
            if (scalarDrag.moved) {
                const std::string label = HitHistoryLabel(scalarDrag.hit);
                SaveGraph();
                CommitHistory(label);
            } else {
                BeginTextEdit(scalarDrag.hit);
            }
            dragMode = DragMode::None;
            scalarDrag = ScalarDragState{};
            return;
        }
        if (scalarDrag.moved) {
            const std::string label = HitHistoryLabel(scalarDrag.hit);
            if (dirty) {
                SaveGraph();
            }
            CommitHistory(label);
        }
        dragMode = DragMode::None;
        scalarDrag = ScalarDragState{};
    }
}

void MaterialEditor::Impl::UpdatePointerHover(const UiInput& input) {
    hoverNodeId = -1;
    hoverPin = {};
    wireHoverPin = {};
    const bool insideBody = bodyRect.contains(input.mouseX, input.mouseY);
    if (!insideBody) {
        return;
    }
    if (canvasRect.contains(input.mouseX, input.mouseY)) {
        hoverPin = PinAt(input.mouseX, input.mouseY);
        if (!hoverPin.Valid()) {
            hoverNodeId = NodeAt(input.mouseX, input.mouseY);
        }
        cursor = (hoverPin.Valid() || hoverNodeId >= 0) ? CursorType::Hand : CursorType::Arrow;
        if (wireDrag.active) {
            wireHoverPin = PinAt(input.mouseX, input.mouseY);
        }
        return;
    }
    const Hit* hit = HitAt(input.mouseX, input.mouseY);
    if (hit) {
        cursor = (hit->kind == HitKind::Scalar || hit->kind == HitKind::RampPosition ||
                  hit->kind == HitKind::RampColor)
                     ? CursorType::Hand
                     : CursorType::Hand;
    }
}

// ---------------------------------------------------------------------------
// Baking (one texture map per UI frame so progress is visible)
// ---------------------------------------------------------------------------

std::filesystem::path MaterialEditor::Impl::BakeFilePathNative(int mapIndex) const {
    const std::string fileName = materialFileStem + "_" + kBakeMapSuffixes[mapIndex] + ".png";
    return bakeDir / platform::PathFromUtf8(fileName);
}

std::string MaterialEditor::Impl::BakeFilePath(int mapIndex) const {
    return platform::PathToUtf8(BakeFilePathNative(mapIndex));
}

bool MaterialEditor::Impl::StartBakeInternal(std::string* error) {
    auto fail = [&](const std::string& message) {
        bakeJob = BakeJob{};
        bakeJob.hasError = true;
        bakeJob.message = message;
        if (error) {
            *error = message;
        }
        return false;
    };
    if (bakeJob.active) {
        if (error) {
            error->clear();
        }
        return true;
    }
    if (error) {
        error->clear();
    }
    std::vector<int> maps;
    for (int i = 0; i < 6; ++i) {
        if (bakeMapEnabled[static_cast<size_t>(i)]) {
            maps.push_back(i);
        }
    }
    if (maps.empty()) {
        return fail("请至少选择一张贴图");
    }
    if (projectRoot.empty()) {
        return fail("未打开项目目录，无法写入烘焙贴图");
    }
    EnsurePacked();
    if (!packedValid) {
        return fail("材质没有有效的输出节点");
    }
    if (!gpuImageError.empty()) {
        return fail("图片纹理不可用：" + gpuImageError);
    }
    std::error_code ec;
    std::filesystem::create_directories(bakeDir, ec);
    if (ec) {
        return fail("无法创建烘焙输出目录");
    }
    BakeJob job;
    job.active = true;
    job.maps = std::move(maps);
    job.resolution = bakeResolution;
    job.message = "正在准备 GPU 烘焙…";
    bakeJob = std::move(job);
    LogInfo("Material bake started: %s, %zu map(s), %d px", materialName.c_str(),
            bakeJob.maps.size(), bakeJob.resolution);
    return true;
}

bool MaterialEditor::Impl::AdvanceBakeOneMap(std::string* error) {
    if (error) {
        error->clear();
    }
    if (!bakeJob.active) {
        return !bakeJob.hasError;
    }
    auto fail = [&](const std::string& message) {
        bakeJob.active = false;
        bakeJob.hasError = true;
        bakeJob.hasResult = false;
        bakeJob.message = "烘焙失败：" + message;
        if (error) {
            *error = message;
        }
        LogWarn("Material bake failed: %s", message.c_str());
        return false;
    };
    if (bakeJob.next >= bakeJob.maps.size()) {
        bakeJob.active = false;
        bakeJob.hasResult = true;
        bakeJob.progress = 1.0f;
        bakeJob.message = "已烘焙 " + std::to_string(bakeJob.maps.size()) + " 张贴图 · " +
                          FormatMilliseconds(bakeJob.elapsedMs) + " ms";
        return true;
    }
    const int map = bakeJob.maps[bakeJob.next];
    const int resolution = bakeJob.resolution;
    const MaterialComputeMode mode = static_cast<MaterialComputeMode>(map + 1);
    const auto started = std::chrono::steady_clock::now();
    std::vector<Color> rgba;
    std::string gpuError;
    if (!EvaluateMaterialGpu(gpuNodes, gpuLinks, resolution, resolution, mode, surfaceNode,
                             bumpNode, rgba, &gpuError, &gpuImages)) {
        return fail(gpuError.empty() ? "Vulkan 计算不可用" : gpuError);
    }
    std::vector<unsigned char> rgb(static_cast<size_t>(resolution) * resolution * 3u);
    for (size_t i = 0; i < rgba.size(); ++i) {
        rgb[i * 3u] = rgba[i].r;
        rgb[i * 3u + 1u] = rgba[i].g;
        rgb[i * 3u + 2u] = rgba[i].b;
    }
    std::vector<unsigned char> png;
    png.reserve(static_cast<size_t>(resolution) * resolution / 3u);
    if (stbi_write_png_to_func(&PngWriteMemory, &png, resolution, resolution, 3, rgb.data(),
                               resolution * 3) == 0 ||
        png.empty()) {
        return fail("PNG 编码失败");
    }
    const std::filesystem::path path = BakeFilePathNative(map);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return fail("无法写入 " + platform::PathToUtf8(path));
    }
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    out.flush();
    if (!out) {
        return fail("写入贴图失败：" + platform::PathToUtf8(path));
    }
    const auto finished = std::chrono::steady_clock::now();
    bakeJob.elapsedMs += std::chrono::duration<double, std::milli>(finished - started).count();
    bakeJob.files.push_back(platform::PathToUtf8(path));
    ++bakeJob.next;
    bakeJob.progress = static_cast<float>(bakeJob.next) / static_cast<float>(bakeJob.maps.size());
    LogInfo("Baked %s (%dx%d) -> %s", kBakeMapLabels[map], resolution, resolution,
            platform::PathToUtf8(path).c_str());
    if (bakeJob.next >= bakeJob.maps.size()) {
        bakeJob.active = false;
        bakeJob.hasResult = true;
        bakeJob.hasError = false;
        bakeJob.progress = 1.0f;
        bakeJob.message = "已烘焙 " + std::to_string(bakeJob.maps.size()) + " 张贴图 · " +
                          FormatMilliseconds(bakeJob.elapsedMs) + " ms";
    } else {
        bakeJob.message = "正在烘焙 " + std::to_string(bakeJob.next + 1) + " / " +
                          std::to_string(bakeJob.maps.size()) + " · " + kBakeMapLabels[map] +
                          " 完成";
    }
    return true;
}

bool MaterialEditor::Impl::Update(const UiInput& inputIn, const Rect& body) {
    const UiInput& input = inputIn;
    lastTime = static_cast<float>(input.time);
    mouseX = input.mouseX;
    mouseY = input.mouseY;
    UpdateLayout(body);
    EnsureLoaded();
    if (packedValid && ImageInputsChanged()) {
        // The referenced PNG/JPG changed on disk: re-decode and refresh the preview.
        ++graphRevision;
        previewDirty = true;
    }
    if (bakeJob.active && bakeJob.next < bakeJob.maps.size()) {
        (void)AdvanceBakeOneMap(nullptr);
    }
    if (previewDirty) {
        EnsurePreview();
    }
    cursor = CursorType::Arrow;

    if (saveDialogOpen) {
        cursor = saveDialogInputRect.contains(mouseX, mouseY) ? CursorType::IBeam
                                                               : CursorType::Arrow;
        if (input.mousePressed) {
            if (saveDialogConfirmRect.w > 1.0f &&
                saveDialogConfirmRect.contains(mouseX, mouseY)) {
                (void)CommitSaveDialog(nullptr);
            } else if (saveDialogCancelRect.w > 1.0f &&
                       saveDialogCancelRect.contains(mouseX, mouseY)) {
                CancelSaveDialog();
            } else if (saveDialogInputRect.w > 1.0f &&
                       saveDialogInputRect.contains(mouseX, mouseY)) {
                saveDialogText.SetCaret(saveDialogText.text.size());
                saveDialogText.blinkStart = lastTime;
            } else if (!saveDialogRect.contains(mouseX, mouseY)) {
                CancelSaveDialog();
            }
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            CancelSaveDialog();
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            (void)CommitSaveDialog(nullptr);
            return true;
        }
        TextEditLimits limits;
        limits.maxBytes = 150;
        limits.maxCodepoints = 64;
        limits.tabToSpace = false;
        bool changed = TextEditHandleKeys(saveDialogText, input, limits);
        changed = TextEditHandleChars(saveDialogText, input, limits) || changed;
        if (changed) {
            saveDialogError.clear();
            saveDialogText.blinkStart = lastTime;
        }
        return true;
    }

    if (imagePickerOpen) {
        const bool insidePicker = imagePickerRect.contains(mouseX, mouseY);
        if (insidePicker && std::fabs(input.scrollY) > 0.0001f) {
            imagePickerScroll -= input.scrollY > 0.0f ? 1 : -1;
            LayoutImagePicker();
        }
        LayoutImagePicker();
        imagePickerHover = -1;
        for (size_t i = 0; i < imagePickerItemRects.size(); ++i) {
            if (imagePickerItemRects[i].contains(mouseX, mouseY)) {
                imagePickerHover = static_cast<int>(i);
                break;
            }
        }
        if (imagePickerInputRect.contains(mouseX, mouseY)) {
            cursor = CursorType::IBeam;
        } else if (imagePickerHover >= 0 ||
                   imagePickerConfirmRect.contains(mouseX, mouseY) ||
                   imagePickerCancelRect.contains(mouseX, mouseY)) {
            cursor = CursorType::Hand;
        } else {
            cursor = CursorType::Arrow;
        }
        if (input.mousePressed) {
            if (imagePickerConfirmRect.contains(mouseX, mouseY)) {
                (void)CommitImagePicker(nullptr);
            } else if (imagePickerCancelRect.contains(mouseX, mouseY)) {
                CancelImagePicker();
            } else if (imagePickerInputRect.contains(mouseX, mouseY)) {
                imagePickerText.SetCaret(imagePickerText.text.size());
                imagePickerText.blinkStart = lastTime;
            } else if (imagePickerHover >= 0) {
                const int index = imagePickerScroll + imagePickerHover;
                if (index >= 0 && index < static_cast<int>(imagePickerCandidates.size())) {
                    imagePickerText.text = imagePickerCandidates[static_cast<size_t>(index)];
                    imagePickerText.caret = imagePickerText.text.size();
                    imagePickerText.anchor = imagePickerText.caret;
                    imagePickerText.blinkStart = lastTime;
                    imagePickerError.clear();
                }
            } else if (!insidePicker) {
                CancelImagePicker();
            }
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            CancelImagePicker();
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            (void)CommitImagePicker(nullptr);
            return true;
        }
        TextEditLimits limits;
        limits.maxBytes = 900;
        limits.maxCodepoints = 450;
        limits.tabToSpace = false;
        bool changed = TextEditHandleKeys(imagePickerText, input, limits);
        changed = TextEditHandleChars(imagePickerText, input, limits) || changed;
        if (changed) {
            imagePickerError.clear();
            imagePickerText.blinkStart = lastTime;
        }
        return true;
    }

    if (popupKind != PopupKind::None) {
        popupHover = -1;
        for (size_t i = 0; i < popupItems.size(); ++i) {
            if (popupItems[i].contains(mouseX, mouseY)) {
                popupHover = static_cast<int>(i);
                break;
            }
        }
        if (input.mousePressed || input.mousePressedRight) {
            if (input.mousePressed && popupHover >= 0) {
                ActivatePopupItem(popupHover);
            }
            popupKind = PopupKind::None;
            popupHover = -1;
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            popupKind = PopupKind::None;
            popupHover = -1;
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            if (popupHover >= 0) {
                ActivatePopupItem(popupHover);
                popupKind = PopupKind::None;
            }
            return true;
        }
        cursor = popupHover >= 0 ? CursorType::Hand : CursorType::Arrow;
        return false;
    }

    if (editing) {
        if (input.mousePressed) {
            const bool insideEdit = editHit.rect.contains(mouseX, mouseY);
            if (insideEdit) {
                UpdateEditInput(input);
                return true;
            }
            const bool wasInBody = bodyRect.contains(mouseX, mouseY);
            (void)CommitTextEdit(false);
            return wasInBody;
        }
        UpdateEditInput(input);
        return true;
    }

    if (dragMode != DragMode::None) {
        UpdateDragInput(input);
        if (dragMode == DragMode::Wire) {
            wireHoverPin = PinAt(mouseX, mouseY);
        }
        return true;
    }

    const bool insideBody = bodyRect.contains(mouseX, mouseY);
    const bool insideCanvas = canvasRect.contains(mouseX, mouseY);
    const bool insidePane = showRight && rightPaneRect.contains(mouseX, mouseY);

    if (insideCanvas) {
        if (input.mousePressedMiddle) {
            panDrag = {mouseX, mouseY, panX, panY, false};
            dragMode = DragMode::Pan;
            viewManual = true;
            cursor = CursorType::Hand;
            return true;
        }
        if (input.mousePressed && ContainsHeldKey(input, GLFW_KEY_SPACE)) {
            panDrag = {mouseX, mouseY, panX, panY, true};
            dragMode = DragMode::Pan;
            viewManual = true;
            cursor = CursorType::Hand;
            return true;
        }
        if (std::fabs(input.scrollY) > 0.0001f) {
            const Vec2 graphPoint = GraphFromScreen(mouseX, mouseY);
            const float newZoom =
                std::clamp(zoom * std::pow(1.12f, input.scrollY), kMinZoom, kMaxZoom);
            if (std::fabs(newZoom - zoom) > 0.00001f) {
                zoom = newZoom;
                panX = mouseX - canvasRect.x - graphPoint.x * zoom * scale;
                panY = mouseY - canvasRect.y - graphPoint.y * zoom * scale;
                viewManual = true;
            }
            return true;
        }
    } else if (insidePane && std::fabs(input.scrollY) > 0.0001f) {
        rightScroll -= input.scrollY * S(44.0f);
        ClampRightScroll();
        return true;
    }
    if (!insideBody) {
        UpdatePointerHover(input);
        bool handled = false;
        UpdateShortcuts(input, handled);
        return false;
    }

    if (input.mousePressedRight) {
        if (insideCanvas) {
            const int nodeId = NodeAt(mouseX, mouseY);
            if (nodeId >= 0) {
                SelectNode(nodeId);
            } else {
                OpenAddPopup(mouseX, mouseY, false);
            }
        }
        return true;
    }
    if (input.mousePressed) {
        Hit* hit = HitAt(mouseX, mouseY);
        if (hit) {
            HandleHitPress(*hit);
            return true;
        }
        if (insideCanvas) {
            const PinRef pin = PinAt(mouseX, mouseY);
            if (pin.Valid()) {
                BeginWireDrag(pin);
                return true;
            }
            const int nodeId = NodeAt(mouseX, mouseY);
            if (nodeId >= 0) {
                const bool changed = selectedNodeId != nodeId;
                SelectNode(nodeId);
                if (changed) {
                    rightScroll = 0.0f;
                }
                nodeDrag = {nodeId, mouseX, mouseY, false};
                dragMode = DragMode::Node;
                cursor = CursorType::Hand;
                return true;
            }
            const int link = LinkAt(mouseX, mouseY);
            if (link >= 0) {
                selectedLink = link;
                selectedNodeId = -1;
                return true;
            }
            selectedLink = -1;
            selectedNodeId = -1;
            return true;
        }
        return true;
    }
    if (input.mouseReleased) {
        UpdatePointerHover(input);
        return false;
    }

    UpdatePointerHover(input);
    bool handled = false;
    UpdateShortcuts(input, handled);
    return handled;
}

// ---------------------------------------------------------------------------
// Drawing primitives and palette helpers
// ---------------------------------------------------------------------------

Color MaterialEditor::Impl::PinColor(PinKind kind) const {
    switch (kind) {
    case PinKind::Color:
        return palette.wireColor;
    case PinKind::Vector:
        return palette.wireVector;
    case PinKind::Shader:
        return palette.wireShader;
    case PinKind::Float:
    default:
        return palette.wireFloat;
    }
}

Color MaterialEditor::Impl::WireColorFor(PinKind kind, bool selected) const {
    return selected ? palette.wireSelected : PinColor(kind);
}

void MaterialEditor::Impl::DrawCard(DrawList& dl, const Rect& rect, float radius) {
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    const float shadow = palette.dark ? S(4.0f) : S(2.0f);
    dl.AddRoundedRect({rect.x, rect.y + shadow, rect.w, rect.h}, radius, palette.cardShadow);
    dl.AddRoundedRect(rect, radius, palette.cardBg);
    dl.AddRoundedRectOutline(rect, radius, std::max(1.0f, S(1.0f)), palette.cardBorder);
}

void MaterialEditor::Impl::DrawButton(DrawList& dl, const Rect& rect, const std::string& label,
                                      Color bg, Color bgHover, Color border, Color textColor,
                                      bool hovered, bool bold) {
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    const float radius = S(8.0f);
    dl.AddRoundedRect(rect, radius, hovered ? bgHover : bg);
    if (border.a > 0) {
        dl.AddRoundedRectOutline(rect, radius, std::max(1.0f, S(1.0f)), border);
    }
    const int face = bold ? kFaceBold : kFaceRegular;
    const int px = Px(12.0f);
    const float width = fonts.Measure(label, face, px);
    dl.AddText(fonts, rect.x + (rect.w - width) * 0.5f, Baseline(rect, face, px), label, face, px,
               textColor);
}

void MaterialEditor::Impl::DrawFieldBox(DrawList& dl, const Rect& rect, bool hovered, bool focused,
                                        float normalized, Color fillTint) {
    const float radius = S(6.0f);
    dl.AddRoundedRect(rect, radius, hovered || focused ? palette.inputHover : palette.inputBg);
    const float t = std::clamp(normalized, 0.0f, 1.0f);
    if (t > 0.008f && rect.w > S(6.0f)) {
        const float fillW = std::max(S(3.0f), (rect.w - S(2.0f)) * t);
        fillTint.a = palette.dark ? 58 : 38;
        dl.AddRoundedRect({rect.x + S(1.0f), rect.y + S(1.0f), fillW, rect.h - S(2.0f)},
                          std::max(1.0f, radius - S(1.0f)), fillTint);
    }
    const Color border = focused ? palette.accent
                                 : (hovered ? palette.inputHoverBorder : palette.inputBorder);
    const float thickness = focused ? std::max(1.5f, S(1.6f)) : std::max(1.0f, S(1.0f));
    dl.AddRoundedRectOutline(rect, radius, thickness, border);
}

float MaterialEditor::Impl::DrawWrappedText(DrawList& dl, const std::string& text, float x, float top,
                                            float maxWidth, int face, int pixelSize, Color color,
                                            float lineGap) {
    if (text.empty()) {
        return top;
    }
    std::vector<std::string> lines;
    std::string current;
    size_t index = 0;
    while (index < text.size()) {
        const size_t next = Utf8NextIndex(text, index);
        const std::string glyph = text.substr(index, next - index);
        index = next;
        if (glyph == "\n") {
            lines.push_back(current);
            current.clear();
            continue;
        }
        const std::string candidate = current + glyph;
        if (!current.empty() && fonts.Measure(candidate, face, pixelSize) > maxWidth) {
            lines.push_back(current);
            current = glyph;
        } else {
            current = candidate;
        }
    }
    if (!current.empty() || lines.empty()) {
        lines.push_back(current);
    }
    const float lineHeight = fonts.LineHeight(face, pixelSize) + lineGap;
    float y = top;
    for (const std::string& line : lines) {
        dl.AddText(fonts, x, y + fonts.Ascent(face, pixelSize), line, face, pixelSize, color);
        y += lineHeight;
    }
    return y;
}

void MaterialEditor::Impl::DrawSmallIconChevron(DrawList& dl, Vec2 center, Color color) {
    const float w = S(3.6f);
    const float h = S(2.0f);
    const float thick = std::max(1.2f, S(1.4f));
    dl.AddLine({center.x - w, center.y - h}, {center.x, center.y + h}, thick, color);
    dl.AddLine({center.x, center.y + h}, {center.x + w, center.y - h}, thick, color);
}

void MaterialEditor::Impl::DrawSmallIconClose(DrawList& dl, Vec2 center, float size, Color color) {
    const float s = size * 0.5f;
    const float thick = std::max(1.2f, S(1.4f));
    dl.AddLine({center.x - s, center.y - s}, {center.x + s, center.y + s}, thick, color);
    dl.AddLine({center.x + s, center.y - s}, {center.x - s, center.y + s}, thick, color);
}

void MaterialEditor::Impl::DrawSmallIconCheck(DrawList& dl, const Rect& box, Color color) {
    const float thick = std::max(1.4f, S(1.8f));
    dl.AddLine({box.x + box.w * 0.22f, box.y + box.h * 0.52f},
               {box.x + box.w * 0.43f, box.y + box.h * 0.73f}, thick, color);
    dl.AddLine({box.x + box.w * 0.43f, box.y + box.h * 0.73f},
               {box.x + box.w * 0.80f, box.y + box.h * 0.28f}, thick, color);
}

void MaterialEditor::Impl::DrawNodeGlyph(DrawList& dl, const Rect& box, Color color) {
    const float thick = std::max(1.1f, S(1.25f));
    const Vec2 a{box.x + box.w * 0.22f, box.y + box.h * 0.30f};
    const Vec2 b{box.x + box.w * 0.78f, box.y + box.h * 0.24f};
    const Vec2 c{box.x + box.w * 0.50f, box.y + box.h * 0.76f};
    dl.AddLine(a, b, thick, color);
    dl.AddLine(a, c, thick, color);
    dl.AddCircle(a, S(2.1f), color, 12);
    dl.AddCircle(b, S(2.1f), color, 12);
    dl.AddCircle(c, S(2.1f), color, 12);
}

void MaterialEditor::Impl::DrawToolbarButton(DrawList& dl, const Rect& rect,
                                             const std::string& label, HitKind kind, int style) {
    if (rect.w <= S(24.0f) || rect.h <= 2.0f) {
        return;
    }
    const bool hovered = rect.contains(mouseX, mouseY) && popupKind == PopupKind::None;
    if (style == 2) {
        const Color bg = rightTab == 1 ? palette.accent : Mix(palette.accent, palette.toolbarBg, 0.06f);
        DrawButton(dl, rect, label, bg, palette.accentHover, WithAlpha(palette.accentHover, 180),
                   palette.accentText, hovered, true);
    } else if (style == 0) {
        const Color bg = Mix(palette.toolbarBg, palette.accent, palette.dark ? 0.16f : 0.09f);
        const Color hoverBg = Mix(palette.toolbarBg, palette.accent, palette.dark ? 0.25f : 0.16f);
        DrawButton(dl, rect, label, bg, hoverBg, WithAlpha(palette.accent, 115),
                   palette.accentSoftText, hovered, true);
    } else {
        const Color bg = hovered ? palette.inputHover : Color{0, 0, 0, 0};
        DrawButton(dl, rect, label, bg, palette.inputHover, WithAlpha(palette.inputBorder, 190),
                   hovered ? palette.text : palette.textDim, hovered, false);
    }
    Hit hit;
    hit.kind = kind;
    hit.rect = rect;
    AddHit(hit);
}

// ---------------------------------------------------------------------------
// Canvas: wires and Blender-style nodes
// ---------------------------------------------------------------------------

void MaterialEditor::Impl::DrawWire(DrawList& dl, Vec2 from, Vec2 to, Color color, bool selected) {
    const std::vector<Vec2> points = WireCurve(from, to);
    if (points.size() < 2) {
        return;
    }
    const float base = std::max(1.7f, S(2.5f) * std::min(zoom, 1.1f));
    Color shadowColor{0, 0, 0, static_cast<uint8_t>(palette.dark ? 105 : 34)};
    if (!palette.dark) {
        shadowColor = {0x1A, 0x2C, 0x44, 34};
    }
    dl.AddPolyline(points.data(), static_cast<int>(points.size()),
                   base + (selected ? S(2.2f) : S(1.2f)), shadowColor, false);
    if (selected) {
        dl.AddPolyline(points.data(), static_cast<int>(points.size()), base + S(5.0f),
                       WithAlpha(palette.copper, palette.dark ? 55 : 44), false);
    }
    dl.AddPolyline(points.data(), static_cast<int>(points.size()), selected ? base + S(0.5f) : base,
                   color, false);
}

void MaterialEditor::Impl::DrawNodes(DrawList& dl) {
    for (const GraphNode& node : graph.nodes) {
        DrawNode(dl, node);
    }
}

void MaterialEditor::Impl::DrawNode(DrawList& dl, const GraphNode& node) {
    const Rect r = NodeScreenRect(node);
    if (r.w <= 2.0f || r.h <= 2.0f) {
        return;
    }
    const NodeDesc& info = NodeInfo(node.type);
    const float gs = scale * zoom;
    const bool selected = node.id == selectedNodeId;
    const bool hovered = node.id == hoverNodeId && dragMode != DragMode::Pan;
    const float radius = std::max(4.0f, S(9.0f) * zoom);
    dl.AddRoundedRect({r.x, r.y + std::max(2.0f, S(4.0f) * zoom), r.w, r.h}, radius,
                      palette.nodeShadow);
    const Color border = selected ? palette.copper
                                  : (hovered ? Mix(palette.nodeBorder, palette.text, 0.32f)
                                             : palette.nodeBorder);
    const float thick = selected ? std::max(1.8f, S(1.8f) * zoom)
                                 : std::max(1.1f, S(1.2f) * zoom);
    dl.AddRoundedRect(r, radius, border);
    const Rect inner = r.inset(thick);
    const float innerRadius = std::max(1.0f, radius - thick);
    dl.AddRoundedRect(inner, innerRadius, palette.nodeBody);

    const float headerH = kNodeHeaderDip * gs;
    const Rect headerRect{inner.x, inner.y, inner.w, headerH};
    const Color headerFill = hovered ? Mix(info.header, Hex(0xFFFFFF), palette.dark ? 0.075f : 0.03f)
                                     : info.header;
    dl.AddRoundedRect(headerRect, innerRadius, headerFill);
    // Square off only the lower header corners; the top follows the node radius.
    dl.AddRect({headerRect.x, headerRect.bottom() - innerRadius, headerRect.w, innerRadius},
               headerFill);
    dl.AddRect({headerRect.x + innerRadius, headerRect.bottom() - std::max(1.0f, S(1.0f)),
                headerRect.w - innerRadius * 2.0f, std::max(1.0f, S(1.0f))},
               WithAlpha(Hex(0x000000), palette.dark ? 38 : 22));
    const int titlePx = std::max(9, static_cast<int>(std::lround(13.0f * gs)));
    dl.AddTextEllipsized(fonts, headerRect.x + 13.0f * gs, Baseline(headerRect, kFaceBold, titlePx),
                         info.title, kFaceBold, titlePx, palette.nodeTitle,
                         std::max(0.0f, headerRect.w - 24.0f * gs));

    const int pinPx = std::max(9, static_cast<int>(std::lround(11.3f * gs)));
    const float labelInset = 13.0f * gs;
    const float pinR = std::max(3.0f, 4.2f * gs);
    auto drawPin = [&](int pin, bool output) {
        const NodeDesc& owner = info;
        const PinDesc& desc = output ? owner.outputs[pin] : owner.inputs[pin];
        const Vec2 center = PinCenterScreen(node, output, pin);
        const Color color = PinColor(desc.kind);
        const bool isHover = hoverPin.Valid() && hoverPin.nodeId == node.id &&
                             hoverPin.output == output && hoverPin.pin == pin;
        const bool isWireHover = wireDrag.active && wireHoverPin.Valid() &&
                                 wireHoverPin.nodeId == node.id &&
                                 wireHoverPin.output == output && wireHoverPin.pin == pin;
        const PinRef thisPin{node.id, output, pin};
        const bool candidate = wireDrag.active && WireCandidate(thisPin);
        if (candidate) {
            dl.AddRing(center, pinR * 2.15f, pinR * 1.38f,
                       WithAlpha(palette.copper, isWireHover ? 235 : (palette.dark ? 125 : 145)), 24);
        }
        if (isHover || isWireHover) {
            dl.AddCircle(center, pinR * 2.25f, WithAlpha(palette.copper, 72), 24);
        }
        if (output) {
            dl.AddCircle(center, pinR, color, 24);
            dl.AddCircle(center, pinR * 0.36f, WithAlpha(palette.nodeBody, palette.dark ? 185 : 120), 14);
        } else {
            const bool connected = LinkAtInput(graph, node.id, pin) >= 0;
            if (connected) {
                dl.AddCircle(center, pinR, color, 24);
                dl.AddCircle(center, pinR * 0.36f, WithAlpha(palette.nodeBody, palette.dark ? 125 : 80), 14);
            } else {
                dl.AddCircle(center, pinR * 1.08f, color, 24);
                dl.AddCircle(center, pinR * 0.50f, palette.nodeBody, 18);
            }
        }
    };
    for (int pin = 0; pin < info.inputCount; ++pin) {
        const float cy = r.y + (kNodeHeaderDip + 23.0f + static_cast<float>(pin) * kNodePinSpacingDip) * gs;
        const float baseline = cy + (fonts.Ascent(kFaceRegular, pinPx) -
                                     fonts.Descent(kFaceRegular, pinPx)) * 0.5f;
        dl.AddTextEllipsized(fonts, r.x + labelInset, baseline, info.inputs[pin].name, kFaceRegular,
                             pinPx, palette.nodeText,
                             std::max(0.0f, r.w - labelInset * 2.0f - fonts.Measure("返回", kFaceRegular, pinPx)));
    }
    for (int pin = 0; pin < info.outputCount; ++pin) {
        const float cy = r.y + (kNodeHeaderDip + 23.0f + static_cast<float>(pin) * kNodePinSpacingDip) * gs;
        const float baseline = cy + (fonts.Ascent(kFaceRegular, pinPx) -
                                     fonts.Descent(kFaceRegular, pinPx)) * 0.5f;
        const float width = fonts.Measure(info.outputs[pin].name, kFaceRegular, pinPx);
        dl.AddText(fonts, r.right() - labelInset - width, baseline, info.outputs[pin].name,
                   kFaceRegular, pinPx, palette.nodeText);
    }
    for (int pin = 0; pin < info.inputCount; ++pin) {
        drawPin(pin, false);
    }
    for (int pin = 0; pin < info.outputCount; ++pin) {
        drawPin(pin, true);
    }
}

void MaterialEditor::Impl::DrawCanvas(DrawList& dl) {
    if (canvasRect.w <= 1.0f || canvasRect.h <= 1.0f) {
        return;
    }
    dl.SetScissor(canvasRect);
    const int gradientBands = 24;
    for (int i = 0; i < gradientBands; ++i) {
        const float t0 = static_cast<float>(i) / static_cast<float>(gradientBands);
        const float y0 = canvasRect.y + canvasRect.h * t0;
        const float y1 = canvasRect.y + canvasRect.h * static_cast<float>(i + 1) / static_cast<float>(gradientBands);
        dl.AddRect({canvasRect.x, y0, canvasRect.w, y1 - y0 + 0.5f},
                   Mix(palette.canvasTop, palette.canvasBottom, t0));
    }
    // Dot blueprint grid, anchored to the visible graph transform.
    const float spacing = std::max(S(8.0f), S(28.0f) * zoom);
    const float radius = std::max(0.85f, S(1.05f) * std::min(1.0f, zoom + 0.05f));
    const float startX = canvasRect.x + PositiveModulo(panX, spacing);
    const float startY = canvasRect.y + PositiveModulo(panY, spacing);
    int col = 0;
    for (float x = startX; x < canvasRect.right(); x += spacing, ++col) {
        int row = 0;
        for (float y = startY; y < canvasRect.bottom(); y += spacing, ++row) {
            const bool major = (col % 4 == 0) && (row % 4 == 0);
            dl.AddCircle({x, y}, major ? radius * 1.38f : radius,
                         major ? palette.dotMajor : palette.dot, 8);
        }
    }

    // Dependencies first: wires underneath nodes.
    for (size_t i = 0; i < graph.links.size(); ++i) {
        const GraphLink& link = graph.links[i];
        const GraphNode* fromNode = FindNode(graph, link.fromNode);
        const GraphNode* toNode = FindNode(graph, link.toNode);
        if (!fromNode || !toNode) {
            continue;
        }
        const NodeDesc& fromInfo = NodeInfo(fromNode->type);
        if (link.fromPin < 0 || link.fromPin >= fromInfo.outputCount) {
            continue;
        }
        const PinKind kind = fromInfo.outputs[link.fromPin].kind;
        DrawWire(dl, PinCenterScreen(*fromNode, true, link.fromPin),
                 PinCenterScreen(*toNode, false, link.toPin),
                 WireColorFor(kind, static_cast<int>(i) == selectedLink),
                 static_cast<int>(i) == selectedLink);
    }
    if (dragMode == DragMode::Wire && wireDrag.active) {
        const GraphNode* origin = FindNode(graph, wireDrag.nodeId);
        if (origin) {
            const NodeDesc& originInfo = NodeInfo(origin->type);
            PinKind kind = PinKind::Float;
            Vec2 from{};
            Vec2 to{mouseX, mouseY};
            if (wireDrag.fromOutput) {
                if (wireDrag.pin >= 0 && wireDrag.pin < originInfo.outputCount) {
                    kind = originInfo.outputs[wireDrag.pin].kind;
                }
                from = PinCenterScreen(*origin, true, wireDrag.pin);
            } else {
                if (wireDrag.pin >= 0 && wireDrag.pin < originInfo.inputCount) {
                    kind = originInfo.inputs[wireDrag.pin].kind;
                }
                from = PinCenterScreen(*origin, false, wireDrag.pin);
                std::swap(from, to);
            }
            DrawWire(dl, from, to, WithAlpha(PinColor(kind), 225), false);
            dl.AddCircle({mouseX, mouseY}, std::max(3.2f, S(4.2f) * zoom), PinColor(kind), 18);
        }
    }
    DrawNodes(dl);
    dl.ResetScissor();
}

void MaterialEditor::Impl::DrawToolbar(DrawList& dl) {
    dl.AddRect(toolbarRect, palette.toolbarBg);
    const float line = std::max(1.0f, S(1.0f));
    dl.AddRect({toolbarRect.x, toolbarRect.bottom() - line, toolbarRect.w, line},
               palette.toolbarBorder);

    // Material orb: a copper-glazed coin.
    const Vec2 orb = materialOrbRect.center();
    const float orbR = materialOrbRect.w * 0.5f;
    dl.AddCircle({orb.x, orb.y + S(1.2f)}, orbR, Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 90 : 24)}, 32);
    dl.AddCircle(orb, orbR, Hex(0xC87538), 32);
    dl.AddCircle({orb.x - orbR * 0.16f, orb.y + orbR * 0.10f}, orbR * 0.62f, Hex(0x1B7775), 28);
    dl.AddCircle({orb.x - orbR * 0.34f, orb.y - orbR * 0.35f}, orbR * 0.22f,
                 WithAlpha(Hex(0xFFF3E0), palette.dark ? 120 : 95), 20);
    dl.AddRing(orb, orbR, orbR - std::max(1.0f, S(1.3f)), WithAlpha(palette.copper, 185), 36);

    const int titlePx = Px(14.0f);
    dl.AddText(fonts, titleRect.x, Baseline(titleRect, kFaceBold, titlePx), materialName, kFaceBold,
               titlePx, palette.text);
    if (pillRect.w > 2.0f) {
        const float pillR = pillRect.h * 0.5f;
        dl.AddRoundedRect(pillRect, pillR, WithAlpha(palette.accent, palette.dark ? 34 : 22));
        dl.AddRoundedRectOutline(pillRect, pillR, std::max(1.0f, S(1.0f)),
                                 WithAlpha(palette.accent, palette.dark ? 95 : 75));
        const int pillPx = Px(10.5f);
        const float pillTextW = fonts.Measure("主材质", kFaceRegular, pillPx);
        dl.AddText(fonts, pillRect.x + (pillRect.w - pillTextW) * 0.5f,
                   Baseline(pillRect, kFaceRegular, pillPx), "主材质", kFaceRegular, pillPx,
                   palette.accentSoftText);
    }
    DrawToolbarButton(dl, addButtonRect, "+ 添加节点", HitKind::ToolbarAdd, 0);
    DrawToolbarButton(dl, fitButtonRect, "适应画布", HitKind::ToolbarFit, 1);
    DrawToolbarButton(dl, bakeButtonRect, "烘焙贴图", HitKind::ToolbarBake, 2);
}

// ---------------------------------------------------------------------------
// Right column: live GPU preview, inspector tabs and bake settings
// ---------------------------------------------------------------------------

void MaterialEditor::Impl::DrawPreviewCard(DrawList& dl) {
    DrawCard(dl, previewCardRect, S(14.0f));
    const float inset = S(14.0f);
    const Rect inner = previewCardRect.inset(inset);
    const Rect header{inner.x, inner.y, inner.w, S(22.0f)};
    const Color stateColor = previewAvailable ? palette.success
                                              : (previewError.empty() ? palette.warning : palette.danger);
    dl.AddCircle({header.x + S(4.0f), header.y + header.h * 0.5f}, S(3.5f), stateColor, 18);
    const int headerPx = Px(13.0f);
    dl.AddText(fonts, header.x + S(14.0f), Baseline(header, kFaceBold, headerPx), "实时预览",
               kFaceBold, headerPx, palette.text);
    const int pillPx = Px(10.0f);
    const std::string pillText = previewAvailable ? "GPU 实时" : "GPU 不可用";
    const float pillW = fonts.Measure(pillText, kFaceBold, pillPx) + S(24.0f);
    const float pillH = S(21.0f);
    const Rect pill{header.right() - pillW, header.y + (header.h - pillH) * 0.5f, pillW, pillH};
    dl.AddRoundedRect(pill, pillH * 0.5f, WithAlpha(stateColor, palette.dark ? 26 : 18));
    dl.AddRoundedRectOutline(pill, pillH * 0.5f, std::max(1.0f, S(1.0f)), WithAlpha(stateColor, 100));
    dl.AddCircle({pill.x + S(10.0f), pill.center().y}, S(2.5f), stateColor, 14);
    dl.AddText(fonts, pill.x + S(17.0f), Baseline(pill, kFaceBold, pillPx), pillText, kFaceBold,
               pillPx, stateColor);

    const Rect image = previewImageRect;
    if (image.w > 2.0f && image.h > 2.0f) {
        const float frameRadius = S(12.0f);
        const float shadowY = S(3.0f);
        dl.AddRoundedRect({image.x, image.y + shadowY, image.w, image.h}, frameRadius,
                          Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 105 : 28)});
        if (previewAvailable && !previewPixels.empty()) {
            // The UI renderer samples bitmaps without alpha blending, so round
            // the studio preview by masking its corner pixels to the card.
            std::vector<Color> roundedPixels = previewPixels;
            const float rpx = std::max(0.0f, frameRadius * static_cast<float>(kPreviewPixelW) /
                                                 std::max(1.0f, image.w));
            const float w = static_cast<float>(kPreviewPixelW);
            const float h = static_cast<float>(kPreviewPixelH);
            for (int py = 0; py < kPreviewPixelH; ++py) {
                for (int px = 0; px < kPreviewPixelW; ++px) {
                    const float cx = static_cast<float>(px) + 0.5f;
                    const float cy = static_cast<float>(py) + 0.5f;
                    float ox = -1.0f;
                    float oy = -1.0f;
                    if (cx < rpx && cy < rpx) {
                        ox = rpx;
                        oy = rpx;
                    } else if (cx > w - rpx && cy < rpx) {
                        ox = w - rpx;
                        oy = rpx;
                    } else if (cx < rpx && cy > h - rpx) {
                        ox = rpx;
                        oy = h - rpx;
                    } else if (cx > w - rpx && cy > h - rpx) {
                        ox = w - rpx;
                        oy = h - rpx;
                    }
                    if (ox >= 0.0f) {
                        const float dx = cx - ox;
                        const float dy = cy - oy;
                        if (dx * dx + dy * dy > rpx * rpx) {
                            roundedPixels[static_cast<size_t>(py) * kPreviewPixelW + px] =
                                palette.cardBg;
                            roundedPixels[static_cast<size_t>(py) * kPreviewPixelW + px].a = 255;
                        }
                    }
                }
            }
            dl.AddImage(image, kPreviewPixelW, kPreviewPixelH, roundedPixels.data());
        } else {
            dl.AddRoundedRect(image, frameRadius, Hex(0x0A1018));
            const int centerPx = Px(12.0f);
            const std::string centerTitle =
                previewError.empty() ? "正在编译 GPU 计算管线…" : "GPU 预览不可用";
            const float centerW = fonts.Measure(centerTitle, kFaceBold, centerPx);
            dl.AddText(fonts, image.x + (image.w - centerW) * 0.5f,
                       image.y + image.h * 0.5f - S(6.0f), centerTitle, kFaceBold, centerPx,
                       previewError.empty() ? Hex(0xB9C6D8) : Hex(0xFFD1CC));
            if (!previewError.empty()) {
                const int errorPx = Px(10.5f);
                dl.AddTextEllipsized(fonts, image.x + S(18.0f),
                                     image.y + image.h * 0.5f + S(14.0f), previewError,
                                     kFaceRegular, errorPx, Hex(0xFF9A93),
                                     std::max(0.0f, image.w - S(36.0f)));
            }
        }
        dl.AddRoundedRectOutline(image, frameRadius, std::max(1.0f, S(1.1f)), palette.previewFrame);
        // A subtle glassy highlight along the upper rim of the image.
        dl.AddLine({image.x + frameRadius, image.y + S(1.3f)},
                   {image.right() - frameRadius, image.y + S(1.3f)}, std::max(1.0f, S(1.0f)),
                   WithAlpha(Hex(0xFFFFFF), palette.dark ? 24 : 75));
    }
    const float footerTop = image.bottom() + S(9.0f);
    const Rect footer{inner.x, footerTop, inner.w, S(18.0f)};
    const int footerPx = Px(10.5f);
    std::string leftText;
    Color leftColor = palette.textMuted;
    if (previewAvailable) {
        leftText = "Vulkan Compute · " + FormatMilliseconds(previewMs) + " ms";
        leftColor = palette.successText;
        if (!gpuImageError.empty()) {
            leftText = "图片纹理异常 · 请检查图片节点";
            leftColor = palette.danger;
        }
    } else if (!previewError.empty()) {
        leftText = "实时计算不可用";
        leftColor = palette.danger;
    } else {
        leftText = "正在准备实时预览…";
    }
    const std::string rightText = "640 × 400";
    const float rightW = fonts.Measure(rightText, kFaceRegular, footerPx);
    const float leftMax = std::max(0.0f, footer.w - rightW - S(10.0f));
    dl.AddTextEllipsized(fonts, footer.x, Baseline(footer, kFaceRegular, footerPx), leftText,
                         kFaceRegular, footerPx, leftColor, leftMax);
    dl.AddText(fonts, footer.right() - rightW, Baseline(footer, kFaceRegular, footerPx), rightText,
               kFaceRegular, footerPx, palette.textMuted);
}

void MaterialEditor::Impl::DrawBottomTabs(DrawList& dl) {
    DrawCard(dl, bottomCardRect, S(14.0f));
    const struct TabSpec {
        Rect rect;
        const char* label;
        int index;
        HitKind kind;
    } tabs[2] = {{tabNodeRect, "节点属性", 0, HitKind::TabInspector},
                 {tabBakeRect, "烘焙", 1, HitKind::TabBake}};
    const int px = Px(12.5f);
    for (const TabSpec& tab : tabs) {
        if (tab.rect.w <= 1.0f) {
            continue;
        }
        const bool active = rightTab == tab.index;
        const bool hovered = tab.rect.contains(mouseX, mouseY) && popupKind == PopupKind::None;
        if (hovered && !active) {
            dl.AddRoundedRect(tab.rect.inset(S(2.0f)), S(7.0f), WithAlpha(palette.accent, palette.dark ? 24 : 16));
        }
        Hit hit;
        hit.kind = tab.kind;
        hit.rect = tab.rect;
        AddHit(hit);
    }
    const float separatorY = bottomCardRect.y + S(kBottomTabHeightDip) - std::max(1.0f, S(1.0f));
    dl.AddRect({bottomCardRect.x + S(12.0f), separatorY, bottomCardRect.w - S(24.0f),
                std::max(1.0f, S(1.0f))},
               palette.separator);
    for (const TabSpec& tab : tabs) {
        if (tab.rect.w <= 1.0f) {
            continue;
        }
        const bool active = rightTab == tab.index;
        const int face = active ? kFaceBold : kFaceRegular;
        const float width = fonts.Measure(tab.label, face, px);
        dl.AddText(fonts, tab.rect.x + (tab.rect.w - width) * 0.5f, Baseline(tab.rect, face, px),
                   tab.label, face, px, active ? palette.text : palette.textDim);
        if (active) {
            const float underlineW = std::min(tab.rect.w - S(24.0f), width + S(10.0f));
            dl.AddRoundedRect({tab.rect.x + (tab.rect.w - underlineW) * 0.5f,
                               separatorY - S(2.0f), underlineW, std::max(2.2f, S(2.5f))},
                              S(1.25f), palette.accent);
        }
    }
}

void MaterialEditor::Impl::DrawInspector(DrawList& dl) {
    inspectorHits.clear();
    const Rect view = inspectorViewRect;
    if (view.w <= 2.0f || view.h <= 2.0f) {
        return;
    }
    dl.SetScissor(view);
    const GraphNode* constNode = FindNode(graph, selectedNodeId);
    if (!constNode) {
        const float cx = view.center().x;
        const float cy = view.y + std::min(view.h * 0.38f, S(86.0f));
        const Rect badge{cx - S(22.0f), cy - S(22.0f), S(44.0f), S(44.0f)};
        dl.AddRoundedRect(badge, S(12.0f), WithAlpha(palette.accent, palette.dark ? 26 : 18));
        dl.AddRoundedRectOutline(badge, S(12.0f), std::max(1.0f, S(1.0f)), WithAlpha(palette.accent, 85));
        DrawNodeGlyph(dl, badge.inset(S(9.0f)), palette.accentSoftText);
        const int titlePx = Px(13.5f);
        const std::string title = "选择一个节点";
        const float tw = fonts.Measure(title, kFaceBold, titlePx);
        Rect titleRect{cx - tw * 0.5f, badge.bottom() + S(14.0f), tw, S(22.0f)};
        dl.AddText(fonts, titleRect.x, Baseline(titleRect, kFaceBold, titlePx), title, kFaceBold,
                   titlePx, palette.text);
        const int hintPx = Px(11.0f);
        const std::string hint = "点击画布中的节点以调整材质参数";
        const float hw = fonts.Measure(hint, kFaceRegular, hintPx);
        Rect hintRect{cx - hw * 0.5f, titleRect.bottom() + S(5.0f), hw, S(18.0f)};
        dl.AddText(fonts, hintRect.x, Baseline(hintRect, kFaceRegular, hintPx), hint, kFaceRegular,
                   hintPx, palette.textMuted);
        dl.ResetScissor();
        rightContentHeight = view.h;
        rightScroll = 0.0f;
        return;
    }
    GraphNode& node = *FindNode(graph, selectedNodeId);
    const NodeDesc& info = NodeInfo(node.type);
    const float x = inspectorBodyRect.x + S(16.0f);
    const float right = inspectorBodyRect.right() - S(16.0f);
    float y = inspectorBodyRect.y + S(10.0f) - rightScroll;
    const float labelPx = static_cast<float>(Px(11.3f));
    const int labelFontPx = static_cast<int>(labelPx);
    const int valuePx = Px(11.0f);
    const int valueFontPx = valuePx;
    const float labelColumn = S(92.0f);
    const float fieldX = x + labelColumn;
    const float fieldW = std::max(S(40.0f), right - fieldX);
    const float rowH = S(33.0f);

    auto nodeDescription = [](NodeType type) -> const char* {
        switch (type) {
        case NodeType::TexCoord:
            return "输出表面的 UV 坐标，驱动噪波、波纹和棋盘格的纹理空间。";
        case NodeType::Mapping:
            return "平移、旋转并缩放二维纹理坐标。";
        case NodeType::Noise:
            return "多倍频分形噪波，为表面的斑驳、氧化与釉色过渡提供细节。";
        case NodeType::Voronoi:
            return "基于细胞距离的程序化纹理，适合鳞片、裂纹和镶嵌图案。";
        case NodeType::Wave:
            return "生成带状或环形的波纹图案，可叠加扭曲与细节。";
        case NodeType::Checker:
            return "交替排列的双色棋盘格，适合检查 UV 或制作拼贴。";
        case NodeType::Image:
            return "从项目或本机读取外部图片（PNG / JPG / BMP / GIF / TIFF）。颜色输出原始 sRGB 颜色，系数输出亮度；向量输入可接入映射节点。";
        case NodeType::ColorRamp:
            return "将标量映射为多段颜色渐变，可从铜锈青色过渡到暖金釉面。";
        case NodeType::MixColor:
            return "按系数混合两种颜色，支持混合、相乘、相加、滤色与叠加。";
        case NodeType::Math:
            return "执行标量运算，用于调节图案的对比度、强度与相位。";
        case NodeType::Bump:
            return "由高度变化推导切线空间法线，同时作用于实时着色与法线贴图烘焙。";
        case NodeType::Principled:
            return "物理渲染表面。基础色、金属度、粗糙度与自发光均参与 GPU 实时计算。";
        case NodeType::Output:
            return "材质的最终输出。表面连接 BSDF，高度连接用于高度贴图烘焙的标量。";
        default:
            return "";
        }
    };
    auto dragSensitivity = [&](const ParamDesc& desc) -> float {
        if (node.type == NodeType::Mapping) {
            if (desc.slot == kSlotInput0) return 0.5f;
            if (desc.slot == kSlotInput1 || desc.slot == kSlotInput2) return 0.04f;
            return 0.02f;
        }
        if (node.type == NodeType::Math) {
            return 0.15f;
        }
        if (node.type == NodeType::Noise) {
            if (desc.slot == kSlotInput0) return 0.06f;
            if (desc.slot == kSlotInput1) return 0.04f;
            if (desc.slot == kSlotInput2) return 0.005f;
            return 0.008f;
        }
        if (node.type == NodeType::Voronoi || node.type == NodeType::Checker) {
            if (desc.slot == kSlotInput0) return 0.07f;
            return 0.005f;
        }
        if (node.type == NodeType::Wave) {
            if (desc.slot == kSlotInput0) return 0.07f;
            if (desc.slot == kSlotInput1) return 0.035f;
            return 0.03f;
        }
        if (node.type == NodeType::Bump) {
            return desc.slot == kSlotInput2 ? 0.0015f : 0.006f;
        }
        if (desc.maxValue - desc.minValue > 10.0f) {
            return 0.05f;
        }
        return 0.005f;
    };
    auto linkedPill = [&](const Rect& field, int pin, bool hovered) {
        const GraphNode& current = *FindNode(graph, node.id);
        const NodeDesc& ownerInfo = NodeInfo(current.type);
        const PinKind kind = ownerInfo.inputs[pin].kind;
        dl.AddRoundedRect(field, S(6.0f), hovered ? palette.inputHover : palette.inputBg);
        dl.AddRoundedRectOutline(field, S(6.0f), std::max(1.0f, S(1.0f)),
                                 hovered ? WithAlpha(PinColor(kind), 150) : WithAlpha(PinColor(kind), 70));
        const Vec2 dot{field.x + S(12.0f), field.center().y};
        dl.AddCircle(dot, S(3.4f), PinColor(kind), 16);
        dl.AddCircle(dot, S(1.5f), palette.inputBg, 12);
        const int px = Px(11.0f);
        dl.AddText(fonts, field.x + S(22.0f), Baseline(field, kFaceRegular, px), "已连接", kFaceRegular,
                   px, Mix(PinColor(kind), palette.text, 0.22f));
        DrawSmallIconClose(dl, {field.right() - S(13.0f), field.center().y}, S(7.0f),
                           hovered ? palette.text : palette.textMuted);
        Hit hit;
        hit.kind = HitKind::LinkedDisconnect;
        hit.rect = field;
        hit.nodeId = node.id;
        hit.aux = pin;
        AddInspectorHit(hit);
    };

    // Node identity badge and compact actions.
    const Rect badge{x, y, S(34.0f), S(34.0f)};
    dl.AddRoundedRect(badge, S(9.0f), info.header);
    dl.AddCircle({badge.x + S(9.0f), badge.y + S(9.0f)}, S(7.0f), WithAlpha(Hex(0xFFFFFF), 20), 20);
    DrawNodeGlyph(dl, badge.inset(S(9.0f)), WithAlpha(Hex(0xFFFFFF), 235));
    const float actionsW = S(26.0f) * 2.0f + S(6.0f);
    Rect duplicateRect{right - actionsW, y + S(4.0f), S(26.0f), S(26.0f)};
    Rect deleteRect{right - S(26.0f), y + S(4.0f), S(26.0f), S(26.0f)};
    for (int action = 0; action < 2; ++action) {
        const Rect btn = action == 0 ? duplicateRect : deleteRect;
        const bool enabled = action == 0 ? (node.type != NodeType::Output) : true;
        const bool hov = enabled && btn.contains(mouseX, mouseY);
        dl.AddRoundedRect(btn, S(7.0f), hov ? palette.inputHover : palette.inputBg);
        dl.AddRoundedRectOutline(btn, S(7.0f), std::max(1.0f, S(1.0f)),
                                 hov ? palette.inputHoverBorder : palette.inputBorder);
        const Color ic = enabled ? (hov ? palette.text : palette.textDim) : palette.textMuted;
        if (action == 0) {
            dl.AddRoundedRectOutline({btn.x + S(7.5f), btn.y + S(9.0f), S(9.0f), S(9.0f)}, S(2.0f),
                                     S(1.15f), ic);
            dl.AddRoundedRectOutline({btn.x + S(11.0f), btn.y + S(6.5f), S(9.0f), S(9.0f)}, S(2.0f),
                                     S(1.15f), ic);
        } else {
            dl.AddLine({btn.x + S(7.5f), btn.y + S(8.5f)}, {btn.right() - S(7.5f), btn.y + S(8.5f)},
                       std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.x + S(10.5f), btn.y + S(8.5f)}, {btn.x + S(11.2f), btn.y + S(19.5f)},
                       std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.right() - S(10.5f), btn.y + S(8.5f)},
                       {btn.right() - S(11.2f), btn.y + S(19.5f)}, std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.x + S(11.2f), btn.y + S(19.5f)},
                       {btn.right() - S(11.2f), btn.y + S(19.5f)}, std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.x + S(13.0f), btn.y + S(6.0f)}, {btn.right() - S(13.0f), btn.y + S(6.0f)},
                       std::max(1.2f, S(1.35f)), ic);
        }
        if (enabled) {
            Hit hit;
            hit.kind = action == 0 ? HitKind::NodeDuplicate : HitKind::NodeDelete;
            hit.rect = btn;
            hit.nodeId = node.id;
            AddInspectorHit(hit);
        }
    }
    const float titleX = x + S(44.0f);
    const float titleMaxW = std::max(S(40.0f), duplicateRect.x - S(6.0f) - titleX);
    const Rect titleBox{titleX, y - S(1.0f), titleMaxW, S(22.0f)};
    const int titlePx = Px(15.0f);
    dl.AddTextEllipsized(fonts, titleX, Baseline(titleBox, kFaceBold, titlePx), info.title,
                         kFaceBold, titlePx, palette.text, titleMaxW);
    const Rect subtitleBox{titleX, y + S(20.0f), titleMaxW, S(15.0f)};
    const int subPx = Px(10.2f);
    dl.AddTextEllipsized(fonts, titleX, Baseline(subtitleBox, kFaceRegular, subPx), info.subtitle,
                         kFaceRegular, subPx, palette.textMuted, titleMaxW);
    y += S(34.0f) + S(11.0f);

    const int descPx = Px(11.3f);
    y = DrawWrappedText(dl, nodeDescription(node.type), x, y, right - x, kFaceRegular, descPx,
                        palette.textDim, S(3.2f));
    y += S(8.0f);
    dl.AddRect({x, y, right - x, std::max(1.0f, S(1.0f))}, palette.separator);
    y += S(11.0f);

    auto drawEnumRow = [&](const ParamDesc& desc) {
        const Rect row{x, y, right - x, S(34.0f)};
        const Rect field{fieldX, y + S(3.0f), fieldW, S(28.0f)};
        const bool hov = field.contains(mouseX, mouseY) || (popupKind == PopupKind::Enum &&
                                                            popupNodeId == node.id &&
                                                            popupSlot == desc.slot);
        dl.AddText(fonts, x, Baseline(row, kFaceRegular, labelFontPx), desc.label, kFaceRegular,
                   labelFontPx, palette.textDim);
        dl.AddRoundedRect(field, S(6.0f), hov ? palette.inputHover : palette.inputBg);
        dl.AddRoundedRectOutline(field, S(6.0f), hov ? std::max(1.2f, S(1.25f)) : std::max(1.0f, S(1.0f)),
                                 hov ? palette.inputHoverBorder : palette.inputBorder);
        const int count = EnumOptionCount(desc.enumKind);
        const int index = std::clamp(static_cast<int>(std::lround(node.params[static_cast<size_t>(desc.slot)])),
                                     0, std::max(count - 1, 0));
        dl.AddTextEllipsized(fonts, field.x + S(10.0f), Baseline(field, kFaceRegular, valueFontPx),
                             EnumLabel(desc.enumKind, index), kFaceRegular, valueFontPx, palette.text,
                             std::max(0.0f, field.w - S(32.0f)));
        DrawSmallIconChevron(dl, {field.right() - S(13.0f), field.center().y}, palette.textDim);
        Hit hit;
        hit.kind = HitKind::EnumField;
        hit.rect = field;
        hit.nodeId = node.id;
        hit.slot = desc.slot;
        hit.enumKind = desc.enumKind;
        AddInspectorHit(hit);
        y += S(33.0f);
    };

    auto drawFloatRow = [&](const ParamDesc& desc) {
        const Rect row{x, y, right - x, rowH};
        const Rect field{fieldX, y + (rowH - S(28.0f)) * 0.5f, fieldW, S(28.0f)};
        const bool linked = desc.pin >= 0 && IsInputConnected(graph, node.id, desc.pin);
        const bool hov = field.contains(mouseX, mouseY);
        dl.AddText(fonts, x, Baseline(row, kFaceRegular, labelFontPx), desc.label, kFaceRegular,
                   labelFontPx, linked ? palette.textMuted : palette.textDim);
        if (linked) {
            linkedPill(field, desc.pin, hov);
            y += rowH;
            return;
        }
        Hit hit;
        hit.kind = HitKind::Scalar;
        hit.rect = field;
        hit.nodeId = node.id;
        hit.slot = desc.slot;
        hit.component = -1;
        hit.minValue = desc.minValue;
        hit.maxValue = desc.maxValue;
        hit.dragPerDip = dragSensitivity(desc);
        const bool dragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, hit);
        const bool focused = editing && SameHitTarget(editHit, hit);
        const float value = node.params[static_cast<size_t>(desc.slot)];
        DrawFieldBox(dl, field, hov || dragging, focused, HitNormalized(hit, value), palette.accent);
        if (focused) {
            const float textStart = field.x + S(9.0f);
            const int editPx = valuePx;
            dl.AddText(fonts, textStart, Baseline(field, kFaceRegular, editPx), editText.text,
                       kFaceRegular, editPx, palette.text);
            const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
            if (blink) {
                const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                     kFaceRegular, editPx);
                dl.AddRect({caretX, field.y + S(6.0f), std::max(1.2f, S(1.3f)), field.h - S(12.0f)},
                           palette.accentSoftText);
            }
            if (!editError.empty()) {
                dl.AddRoundedRectOutline(field, S(6.0f), std::max(1.4f, S(1.5f)), palette.danger);
            }
        } else {
            const std::string shown = HitDisplayText(hit);
            const float tw = fonts.Measure(shown, kFaceRegular, valueFontPx);
            dl.AddText(fonts, field.right() - S(9.0f) - tw, Baseline(field, kFaceRegular, valueFontPx),
                       shown, kFaceRegular, valueFontPx, hov || dragging ? palette.text : palette.textDim);
        }
        AddInspectorHit(hit);
        y += rowH;
    };

    auto drawColorRow = [&](const ParamDesc& desc) {
        const Rect row{x, y, right - x, rowH};
        const Rect pillField{fieldX, y + (rowH - S(28.0f)) * 0.5f, fieldW, S(28.0f)};
        const bool linked = desc.pin >= 0 && IsInputConnected(graph, node.id, desc.pin);
        dl.AddText(fonts, x, Baseline(row, kFaceRegular, labelFontPx), desc.label, kFaceRegular,
                   labelFontPx, linked ? palette.textMuted : palette.textDim);
        if (linked) {
            linkedPill(pillField, desc.pin, pillField.contains(mouseX, mouseY));
            y += rowH;
            return;
        }
        const Rect swatch{x + S(49.0f), y + (rowH - S(20.0f)) * 0.5f, S(20.0f), S(20.0f)};
        const Color rgb = RgbToColor(node.params[static_cast<size_t>(desc.slot)],
                                     node.params[static_cast<size_t>(desc.slot + 1)],
                                     node.params[static_cast<size_t>(desc.slot + 2)]);
        dl.AddRoundedRect(swatch, S(6.0f), palette.inputBorder);
        dl.AddRoundedRect(swatch.inset(std::max(1.0f, S(1.3f))), S(4.5f), rgb);
        const float fieldsX = swatch.right() + S(7.0f);
        const float gap = S(4.0f);
        const float fieldWidth = std::max(S(20.0f), (right - fieldsX - gap * 2.0f) / 3.0f);
        const char* letters[3] = {"R", "G", "B"};
        const Color channelColors[3] = {
            palette.dark ? Hex(0xEB8480) : Hex(0xC44F4F),
            palette.dark ? Hex(0x64C99A) : Hex(0x16815C),
            palette.dark ? Hex(0x80A9F7) : Hex(0x3E6DCF)};
        const float fieldH = S(26.0f);
        for (int c = 0; c < 3; ++c) {
            const Rect f{fieldsX + static_cast<float>(c) * (fieldWidth + gap),
                         y + (rowH - fieldH) * 0.5f, fieldWidth, fieldH};
            Hit hit;
            hit.kind = HitKind::Scalar;
            hit.rect = f;
            hit.nodeId = node.id;
            hit.slot = desc.slot;
            hit.component = c;
            hit.minValue = 0.0f;
            hit.maxValue = 1.0f;
            hit.dragPerDip = 0.004f;
            const bool hov = f.contains(mouseX, mouseY);
            const bool dragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, hit);
            const bool focused = editing && SameHitTarget(editHit, hit);
            const float value = node.params[static_cast<size_t>(desc.slot + c)];
            DrawFieldBox(dl, f, hov || dragging, focused, value, channelColors[c]);
            const int letterPx = Px(9.3f);
            const int numberPx = Px(10.3f);
            dl.AddText(fonts, f.x + S(5.0f), Baseline(f, kFaceBold, letterPx), letters[c],
                       kFaceBold, letterPx, channelColors[c]);
            if (focused) {
                const float textStart = f.x + S(16.5f);
                dl.AddText(fonts, textStart, Baseline(f, kFaceRegular, numberPx), editText.text,
                           kFaceRegular, numberPx, palette.text);
                const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
                if (blink) {
                    const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                         kFaceRegular, numberPx);
                    dl.AddRect({caretX, f.y + S(5.0f), std::max(1.1f, S(1.2f)), f.h - S(10.0f)},
                               palette.accentSoftText);
                }
                if (!editError.empty()) {
                    dl.AddRoundedRectOutline(f, S(6.0f), std::max(1.4f, S(1.5f)), palette.danger);
                }
            } else {
                const std::string shown = FormatFloat(value, 2);
                const float tw = fonts.Measure(shown, kFaceRegular, numberPx);
                const float rightPad = S(5.0f);
                const float leftAfterLetter = f.x + S(16.5f);
                const float tx = std::max(leftAfterLetter, f.right() - rightPad - tw);
                dl.AddText(fonts, tx, Baseline(f, kFaceRegular, numberPx), shown, kFaceRegular,
                           numberPx, hov || dragging ? palette.text : palette.textDim);
            }
            AddInspectorHit(hit);
        }
        y += rowH;
    };

    auto drawImageRow = [&](const ParamDesc& desc) {
        (void)desc;
        const Rect labelRow{x, y, right - x, S(18.0f)};
        dl.AddText(fonts, x, Baseline(labelRow, kFaceRegular, labelFontPx), "图片", kFaceRegular,
                   labelFontPx, palette.textDim);
        y += S(21.0f);
        const MaterialGpuImage* image = LoadedImageForNode(node);
        const bool hasPath = !node.imagePath.empty();
        const bool reachable = NodeFeedsOutput(node.id);
        const bool failed = hasPath && image == nullptr && reachable;
        const std::filesystem::path resolved =
            hasPath ? ResolveMaterialImagePath(projectRoot, node.imagePath) : std::filesystem::path{};
        const std::string fileName =
            hasPath ? platform::PathToUtf8(resolved.filename()) : std::string();
        const float cardH = S(74.0f);
        const Rect card{x, y, right - x, cardH};
        dl.AddRoundedRect(card, S(9.0f), palette.inputBg);
        dl.AddRoundedRectOutline(card, S(9.0f), std::max(1.0f, S(1.0f)),
                                 failed ? WithAlpha(palette.danger, 180) : palette.inputBorder);
        const Rect thumb{card.x + S(9.0f), card.y + (cardH - S(56.0f)) * 0.5f, S(56.0f),
                         S(56.0f)};
        dl.AddRoundedRect(thumb, S(6.0f), palette.inputBorder);
        bool drewThumb = false;
        if (image && image >= gpuImages.data() &&
            image < gpuImages.data() + static_cast<std::ptrdiff_t>(gpuImages.size())) {
            const size_t index = static_cast<size_t>(image - gpuImages.data());
            if (index < gpuImageThumbs.size() &&
                gpuImageThumbs[index].size() == 64u * 64u) {
                const Rect inner = thumb.inset(std::max(1.0f, S(1.4f)));
                dl.AddImage(inner, 64, 64, gpuImageThumbs[index].data());
                drewThumb = true;
            }
        }
        if (!drewThumb) {
            const Vec2 c = thumb.center();
            const Color glyph = failed ? palette.danger : palette.textMuted;
            dl.AddRoundedRectOutline({c.x - S(10.0f), c.y - S(8.0f), S(20.0f), S(16.0f)}, S(3.0f),
                                     S(1.3f), WithAlpha(glyph, 190));
            dl.AddCircle({c.x - S(4.6f), c.y - S(3.2f)}, S(1.7f), WithAlpha(glyph, 200), 10);
            dl.AddLine({c.x - S(8.0f), c.y + S(5.0f)}, {c.x - S(1.8f), c.y - S(1.6f)}, S(1.3f),
                       WithAlpha(glyph, 200));
            dl.AddLine({c.x - S(1.8f), c.y - S(1.6f)}, {c.x + S(3.2f), c.y + S(2.6f)}, S(1.3f),
                       WithAlpha(glyph, 200));
            dl.AddLine({c.x + S(3.2f), c.y + S(2.6f)}, {c.x + S(8.0f), c.y - S(1.0f)}, S(1.3f),
                       WithAlpha(glyph, 200));
        }
        const float textX = thumb.right() + S(10.0f);
        const float textW = std::max(0.0f, card.right() - S(9.0f) - textX);
        const int namePx = Px(11.4f);
        const int metaPx = Px(10.0f);
        const std::string name = hasPath ? fileName : std::string("未选择图片");
        const Rect nameRect{textX, card.y + S(13.0f), textW, S(20.0f)};
        dl.AddTextEllipsized(fonts, textX, Baseline(nameRect, kFaceBold, namePx), name, kFaceBold,
                             namePx, !hasPath ? palette.textMuted : (failed ? palette.danger : palette.text),
                             textW);
        std::string meta;
        Color metaColor = palette.textMuted;
        if (image) {
            const bool external = std::filesystem::path(node.imagePath).is_absolute();
            meta = std::to_string(image->width) + " × " + std::to_string(image->height) + " · " +
                   (external ? "外部文件" : "项目内文件");
            if (!reachable) {
                meta += " · 未连接输出";
            }
            metaColor = palette.textDim;
        } else if (failed) {
            meta = "图片缺失或无法解码";
            metaColor = palette.danger;
        } else if (hasPath) {
            meta = "尚未连接到材质输出";
        } else {
            meta = "PNG / JPG / BMP / GIF / TIFF";
        }
        const Rect metaRect{textX, card.y + S(37.0f), textW, S(18.0f)};
        dl.AddTextEllipsized(fonts, textX, Baseline(metaRect, kFaceRegular, metaPx), meta,
                             kFaceRegular, metaPx, metaColor, textW);
        y = card.bottom() + S(8.0f);
        const float gap = S(6.0f);
        const float clearW = S(70.0f);
        const float buttonH = S(30.0f);
        const float chooseW = std::max(S(60.0f), right - x - (hasPath ? clearW + gap : 0.0f));
        const Rect chooseRect{x, y, chooseW, buttonH};
        const bool chooseHover = chooseRect.contains(mouseX, mouseY) && popupKind == PopupKind::None &&
                                 !imagePickerOpen;
        const Color chooseBg =
            Mix(palette.inputBg, palette.accent, palette.dark ? 0.24f : 0.14f);
        const Color chooseHoverBg =
            Mix(palette.inputBg, palette.accent, palette.dark ? 0.34f : 0.22f);
        DrawButton(dl, chooseRect, hasPath ? "更换图片…" : "选择图片…", chooseBg, chooseHoverBg,
                   WithAlpha(palette.accent, 125), palette.accentSoftText, chooseHover, true);
        Hit chooseHit;
        chooseHit.kind = HitKind::ImageChoose;
        chooseHit.rect = chooseRect;
        chooseHit.nodeId = node.id;
        AddInspectorHit(chooseHit);
        if (hasPath) {
            const Rect clearRect{right - clearW, y, clearW, buttonH};
            const bool clearHover = clearRect.contains(mouseX, mouseY) &&
                                    popupKind == PopupKind::None && !imagePickerOpen;
            DrawButton(dl, clearRect, "清除", clearHover ? WithAlpha(palette.danger, palette.dark ? 30 : 20)
                                                              : palette.inputBg,
                       palette.inputHover, palette.inputBorder,
                       clearHover ? palette.danger : palette.textDim, clearHover, false);
            Hit clearHit;
            clearHit.kind = HitKind::ImageClear;
            clearHit.rect = clearRect;
            clearHit.nodeId = node.id;
            AddInspectorHit(clearHit);
        }
        y += buttonH + S(8.0f);
        if (failed) {
            const std::string message =
                gpuImageError.find(node.imagePath) != std::string::npos
                    ? gpuImageError
                    : ("图片纹理无法加载：" + node.imagePath);
            y = DrawWrappedText(dl, message, x, y, right - x, kFaceRegular, Px(10.2f),
                                palette.danger, S(2.5f));
            y += S(5.0f);
        }
    };

    for (const ParamDesc& desc : info.params) {
        if (desc.kind == ParamKind::Float) {
            drawFloatRow(desc);
        } else if (desc.kind == ParamKind::Color) {
            drawColorRow(desc);
        } else if (desc.kind == ParamKind::Enum) {
            drawEnumRow(desc);
        } else if (desc.kind == ParamKind::Ramp) {
            DrawRampEditor(dl, node, x, y, right);
        } else if (desc.kind == ParamKind::Image) {
            drawImageRow(desc);
        }
    }
    if (info.params.empty()) {
        const int hintPx = Px(11.3f);
        y = DrawWrappedText(dl, "这个节点没有可调参数。将它的输出端口拖到其他节点的输入端口即可参与材质。",
                            x, y, right - x, kFaceRegular, hintPx, palette.textMuted, S(3.5f));
    }
    rightContentHeight = std::max(view.h, (y + rightScroll + S(14.0f)) - inspectorBodyRect.y);
    ClampRightScroll();
    dl.ResetScissor();
}

void MaterialEditor::Impl::DrawRampEditor(DrawList& dl, const GraphNode& node, float x, float& y,
                                          float right) {
    auto& p = node.params;
    const int stops = std::clamp(static_cast<int>(std::lround(p[kSlotRampStops])), 2, 4);
    const float innerW = right - x;
    const Rect bar{x, y, innerW, S(28.0f)};
    const float barRadius = S(8.0f);
    dl.AddRoundedRect(bar, barRadius, palette.inputBorder);
    const Rect strip = bar.inset(S(3.5f));
    dl.AddRoundedRect(strip, S(5.0f), palette.inputBg);
    const int columns = 96;
    for (int i = 0; i < columns; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(columns);
        const Vec3 rgb = RampSample(node, t);
        const float x0 = strip.x + strip.w * static_cast<float>(i) / static_cast<float>(columns);
        const float x1 = strip.x + strip.w * static_cast<float>(i + 1) / static_cast<float>(columns);
        dl.AddRect({x0, strip.y, x1 - x0 + 0.6f, strip.h}, RgbToColor(rgb.x, rgb.y, rgb.z));
    }
    dl.AddRoundedRectOutline(bar, barRadius, std::max(1.0f, S(1.0f)), palette.inputHoverBorder);
    const float handleLeft = bar.x + S(7.0f);
    const float handleSpan = std::max(1.0f, bar.w - S(14.0f));
    for (int s = 0; s < stops; ++s) {
        const float pos = p[static_cast<size_t>(kSlotRampPosition0 + s)];
        const float cx = handleLeft + handleSpan * pos;
        const Color stopColor = RgbToColor(p[static_cast<size_t>(kSlotRampColor0 + s * 3)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 1)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 2)]);
        dl.AddCircle({cx, bar.center().y}, S(6.6f), Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 120 : 55)}, 20);
        dl.AddCircle({cx, bar.center().y}, S(5.2f), stopColor, 20);
        dl.AddRing({cx, bar.center().y}, S(5.2f), S(4.0f), WithAlpha(Hex(0xFFFFFF), 235), 22);
    }
    y = bar.bottom() + S(11.0f);
    const float stopRowH = S(31.0f);
    const float swatchW = S(20.0f);
    const float gap = S(4.0f);
    const float removeW = S(20.0f);
    const float positionW = S(48.0f);
    const float fieldsX = x + swatchW + S(6.0f);
    const float rgbWidth = std::max(S(24.0f),
                                    (right - fieldsX - removeW - positionW - gap * 3.0f) / 3.0f);
    const float fieldH = S(25.0f);
    const int letterPx = Px(9.2f);
    const int numberPx = Px(10.2f);
    const Color channelColors[3] = {
        palette.dark ? Hex(0xEB8480) : Hex(0xC44F4F),
        palette.dark ? Hex(0x64C99A) : Hex(0x16815C),
        palette.dark ? Hex(0x80A9F7) : Hex(0x3E6DCF)};
    const char* letters[3] = {"R", "G", "B"};
    for (int s = 0; s < stops; ++s) {
        const Rect row{x, y, innerW, stopRowH};
        const Rect swatch{x, y + (stopRowH - swatchW) * 0.5f, swatchW, swatchW};
        const Color stopColor = RgbToColor(p[static_cast<size_t>(kSlotRampColor0 + s * 3)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 1)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 2)]);
        dl.AddRoundedRect(swatch, S(6.0f), palette.inputBorder);
        dl.AddRoundedRect(swatch.inset(std::max(1.0f, S(1.3f))), S(4.5f), stopColor);
        // RGB triple.
        for (int c = 0; c < 3; ++c) {
            const Rect f{fieldsX + static_cast<float>(c) * (rgbWidth + gap),
                         y + (stopRowH - fieldH) * 0.5f, rgbWidth, fieldH};
            Hit hit;
            hit.kind = HitKind::RampColor;
            hit.rect = f;
            hit.nodeId = node.id;
            hit.slot = kSlotRampColor0 + s * 3 + c;
            hit.component = c;
            hit.aux = s;
            hit.minValue = 0.0f;
            hit.maxValue = 1.0f;
            hit.dragPerDip = 0.004f;
            const bool hov = f.contains(mouseX, mouseY);
            const bool dragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, hit);
            const bool focused = editing && SameHitTarget(editHit, hit);
            const float value = p[static_cast<size_t>(kSlotRampColor0 + s * 3 + c)];
            DrawFieldBox(dl, f, hov || dragging, focused, value, channelColors[c]);
            dl.AddText(fonts, f.x + S(4.5f), Baseline(f, kFaceBold, letterPx), letters[c], kFaceBold,
                       letterPx, channelColors[c]);
            if (focused) {
                const float textStart = f.x + S(14.5f);
                dl.AddText(fonts, textStart, Baseline(f, kFaceRegular, numberPx), editText.text,
                           kFaceRegular, numberPx, palette.text);
                const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
                if (blink) {
                    const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                         kFaceRegular, numberPx);
                    dl.AddRect({caretX, f.y + S(5.0f), std::max(1.0f, S(1.15f)), f.h - S(10.0f)},
                               palette.accentSoftText);
                }
                if (!editError.empty()) {
                    dl.AddRoundedRectOutline(f, S(6.0f), std::max(1.3f, S(1.5f)), palette.danger);
                }
            } else {
                const std::string shown = FormatFloat(value, 2);
                const float tw = fonts.Measure(shown, kFaceRegular, numberPx);
                const float tx = std::max(f.x + S(14.5f), f.right() - S(4.0f) - tw);
                dl.AddText(fonts, tx, Baseline(f, kFaceRegular, numberPx), shown, kFaceRegular,
                           numberPx, hov || dragging ? palette.text : palette.textDim);
            }
            AddInspectorHit(hit);
        }
        // Position.
        const float positionX = fieldsX + rgbWidth * 3.0f + gap * 3.0f;
        const Rect positionRect{positionX, y + (stopRowH - fieldH) * 0.5f, positionW, fieldH};
        Hit positionHit;
        positionHit.kind = HitKind::RampPosition;
        positionHit.rect = positionRect;
        positionHit.nodeId = node.id;
        positionHit.aux = s;
        positionHit.minValue = 0.0f;
        positionHit.maxValue = 1.0f;
        positionHit.dragPerDip = 0.0035f;
        const float position = p[static_cast<size_t>(kSlotRampPosition0 + s)];
        const bool posHover = positionRect.contains(mouseX, mouseY);
        const bool posDragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, positionHit);
        const bool posFocused = editing && SameHitTarget(editHit, positionHit);
        DrawFieldBox(dl, positionRect, posHover || posDragging, posFocused, position, palette.accent);
        if (posFocused) {
            const float textStart = positionRect.x + S(6.0f);
            dl.AddText(fonts, textStart, Baseline(positionRect, kFaceRegular, numberPx), editText.text,
                       kFaceRegular, numberPx, palette.text);
            const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
            if (blink) {
                const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                     kFaceRegular, numberPx);
                dl.AddRect({caretX, positionRect.y + S(5.0f), std::max(1.0f, S(1.15f)),
                            positionRect.h - S(10.0f)},
                           palette.accentSoftText);
            }
            if (!editError.empty()) {
                dl.AddRoundedRectOutline(positionRect, S(6.0f), std::max(1.3f, S(1.5f)), palette.danger);
            }
        } else {
            const std::string shown = FormatFloat(position, 2);
            const float tw = fonts.Measure(shown, kFaceRegular, numberPx);
            dl.AddText(fonts, positionRect.right() - S(5.0f) - tw,
                       Baseline(positionRect, kFaceRegular, numberPx), shown, kFaceRegular, numberPx,
                       posHover || posDragging ? palette.text : palette.textDim);
        }
        AddInspectorHit(positionHit);
        // Remove stop.
        const Rect removeRect{right - removeW, y + (stopRowH - removeW) * 0.5f, removeW, removeW};
        const bool removable = stops > 2;
        const bool removeHover = removable && removeRect.contains(mouseX, mouseY);
        if (removeHover) {
            dl.AddRoundedRect(removeRect, S(5.0f), WithAlpha(palette.danger, palette.dark ? 34 : 22));
        }
        DrawSmallIconClose(dl, removeRect.center(), S(6.8f),
                           removable ? (removeHover ? palette.danger : palette.textMuted)
                                     : WithAlpha(palette.textMuted, 70));
        if (removable) {
            Hit removeHit;
            removeHit.kind = HitKind::RampRemove;
            removeHit.rect = removeRect;
            removeHit.nodeId = node.id;
            removeHit.aux = s;
            AddInspectorHit(removeHit);
        }
        y += stopRowH + S(2.0f);
    }
    if (stops < 4) {
        const Rect addRect{x, y + S(3.0f), innerW, S(28.0f)};
        const bool hov = addRect.contains(mouseX, mouseY);
        dl.AddRoundedRect(addRect, S(7.0f), hov ? WithAlpha(palette.accent, palette.dark ? 32 : 18)
                                                  : Color{0, 0, 0, 0});
        dl.AddRoundedRectOutline(addRect, S(7.0f), std::max(1.0f, S(1.0f)),
                                 WithAlpha(palette.accent, hov ? 125 : 68));
        const int addPx = Px(11.2f);
        const std::string label = "+ 添加色标";
        const float tw = fonts.Measure(label, kFaceBold, addPx);
        dl.AddText(fonts, addRect.x + (addRect.w - tw) * 0.5f, Baseline(addRect, kFaceBold, addPx),
                   label, kFaceBold, addPx, palette.accentSoftText);
        Hit addHit;
        addHit.kind = HitKind::RampAdd;
        addHit.rect = addRect;
        addHit.nodeId = node.id;
        AddInspectorHit(addHit);
        y += S(35.0f);
    } else {
        y += S(3.0f);
    }
}

void MaterialEditor::Impl::DrawBakePanel(DrawList& dl) {
    const Rect view = inspectorViewRect;
    if (view.w <= 2.0f || view.h <= 2.0f) {
        return;
    }
    dl.SetScissor(view);
    const float x = inspectorBodyRect.x + S(16.0f);
    const float right = inspectorBodyRect.right() - S(16.0f);
    float y = inspectorBodyRect.y + S(12.0f) - rightScroll;
    const int bodyPx = Px(11.2f);
    const int labelPx = Px(10.8f);

    y = DrawWrappedText(dl, "把节点结果离线烘焙为 PNG 贴图，用于引擎或 DCC。", x, y, right - x,
                        kFaceRegular, bodyPx, palette.textMuted, S(3.0f));
    y += S(9.0f);

    // Resolution.
    Rect labelRect{x, y, right - x, S(17.0f)};
    dl.AddText(fonts, x, Baseline(labelRect, kFaceBold, labelPx), "分辨率", kFaceBold, labelPx,
               palette.textDim);
    const int currentIndex = [&]() {
        for (int i = 0; i < 4; ++i) {
            if (kBakeResolutions[i] == bakeResolution) return i;
        }
        return 2;
    }();
    dl.AddText(fonts, right - fonts.Measure("像素", kFaceRegular, labelPx),
               Baseline(labelRect, kFaceRegular, labelPx), "像素", kFaceRegular, labelPx,
               palette.textMuted);
    y += S(20.0f);
    const float resGap = S(6.0f);
    const float resW = (right - x - resGap * 3.0f) / 4.0f;
    const float resH = S(29.0f);
    for (int i = 0; i < 4; ++i) {
        const Rect f{x + static_cast<float>(i) * (resW + resGap), y, resW, resH};
        bakeResolutionRects[static_cast<size_t>(i)] = f;
        const bool active = currentIndex == i;
        const bool hov = f.contains(mouseX, mouseY) && !bakeJob.active;
        if (active) {
            dl.AddRoundedRect(f, S(7.0f), palette.accent);
        } else {
            dl.AddRoundedRect(f, S(7.0f), hov ? palette.inputHover : palette.inputBg);
            dl.AddRoundedRectOutline(f, S(7.0f), std::max(1.0f, S(1.0f)),
                                     hov ? palette.inputHoverBorder : palette.inputBorder);
        }
        const int px = Px(10.5f);
        const std::string label = std::to_string(kBakeResolutions[i]);
        const float tw = fonts.Measure(label, active ? kFaceBold : kFaceRegular, px);
        dl.AddText(fonts, f.x + (f.w - tw) * 0.5f,
                   Baseline(f, active ? kFaceBold : kFaceRegular, px), label,
                   active ? kFaceBold : kFaceRegular, px,
                   active ? palette.accentText : palette.textDim);
        Hit hit;
        hit.kind = HitKind::BakeResolution;
        hit.rect = f;
        hit.aux = kBakeResolutions[i];
        AddHit(hit);
    }
    y += resH + S(12.0f);

    // Channels.
    Rect mapLabelRect{x, y, right - x, S(17.0f)};
    dl.AddText(fonts, x, Baseline(mapLabelRect, kFaceBold, labelPx), "贴图通道", kFaceBold, labelPx,
               palette.textDim);
    const std::string enabledCount = std::to_string(
        static_cast<int>(std::count(bakeMapEnabled.begin(), bakeMapEnabled.end(), true))) + " / 6";
    dl.AddText(fonts, right - fonts.Measure(enabledCount, kFaceRegular, labelPx),
               Baseline(mapLabelRect, kFaceRegular, labelPx), enabledCount, kFaceRegular, labelPx,
               palette.textMuted);
    y += S(20.0f);
    const float chipGapX = S(7.0f);
    const float chipGapY = S(6.0f);
    const float chipW = (right - x - chipGapX) * 0.5f;
    const float chipH = S(30.0f);
    for (int i = 0; i < 6; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const Rect chip{x + static_cast<float>(col) * (chipW + chipGapX),
                        y + static_cast<float>(row) * (chipH + chipGapY), chipW, chipH};
        bakeMapRects[static_cast<size_t>(i)] = chip;
        const bool enabled = bakeMapEnabled[static_cast<size_t>(i)];
        const bool hov = chip.contains(mouseX, mouseY) && !bakeJob.active;
        if (enabled) {
            dl.AddRoundedRect(chip, S(8.0f), WithAlpha(palette.accent, palette.dark ? 28 : 18));
            dl.AddRoundedRectOutline(chip, S(8.0f), std::max(1.0f, S(1.0f)),
                                     WithAlpha(palette.accent, hov ? 170 : 115));
        } else {
            dl.AddRoundedRect(chip, S(8.0f), hov ? palette.inputHover : palette.inputBg);
            dl.AddRoundedRectOutline(chip, S(8.0f), std::max(1.0f, S(1.0f)),
                                     hov ? palette.inputHoverBorder : palette.inputBorder);
        }
        const float boxSize = S(15.0f);
        const Rect box{chip.x + S(10.0f), chip.y + (chip.h - boxSize) * 0.5f, boxSize, boxSize};
        if (enabled) {
            dl.AddRoundedRect(box, S(4.0f), palette.accent);
            DrawSmallIconCheck(dl, box, palette.accentText);
        } else {
            dl.AddRoundedRect(box, S(4.0f), palette.inputBg);
            dl.AddRoundedRectOutline(box, S(4.0f), std::max(1.0f, S(1.1f)), palette.inputHoverBorder);
        }
        const int px = Px(11.0f);
        dl.AddTextEllipsized(fonts, box.right() + S(8.0f), Baseline(chip, kFaceRegular, px),
                             kBakeMapLabels[i], kFaceRegular, px,
                             enabled ? palette.text : palette.textDim,
                             std::max(0.0f, chip.right() - box.right() - S(15.0f)));
        Hit hit;
        hit.kind = HitKind::BakeMap;
        hit.rect = chip;
        hit.aux = i;
        AddHit(hit);
    }
    y += 3.0f * chipH + 2.0f * chipGapY + S(12.0f);

    // Bake action.
    bakeStartRect = {x, y, right - x, S(35.0f)};
    const bool startHover = bakeStartRect.contains(mouseX, mouseY) && !bakeJob.active;
    const bool activeJob = bakeJob.active;
    const Color startBg = activeJob ? WithAlpha(palette.accent, 135) : palette.accent;
    DrawButton(dl, bakeStartRect,
               activeJob ? ("正在烘焙 " + std::to_string(bakeJob.next + 1) + " / " +
                            std::to_string(bakeJob.maps.size()))
                         : "开始烘焙",
               startBg, palette.accentHover, WithAlpha(palette.accentHover, 150),
               palette.accentText, startHover, true);
    Hit startHit;
    startHit.kind = HitKind::BakeStart;
    startHit.rect = bakeStartRect;
    AddHit(startHit);
    y += bakeStartRect.h + S(9.0f);

    // Progress + result message.
    const Rect progress{x, y, right - x, S(5.0f)};
    dl.AddRoundedRect(progress, S(2.5f), palette.inputBg);
    const float progressValue = activeJob || bakeJob.hasResult ? std::clamp(bakeJob.progress, 0.0f, 1.0f)
                                                               : 0.0f;
    if (progressValue > 0.01f) {
        dl.AddRoundedRect({progress.x, progress.y, std::max(S(5.0f), progress.w * progressValue),
                           progress.h},
                          S(2.5f), bakeJob.hasError ? palette.danger
                                                     : (bakeJob.hasResult ? palette.success : palette.accent));
    }
    y += progress.h + S(7.0f);
    std::string status = bakeJob.message;
    Color statusColor = palette.textMuted;
    if (bakeJob.hasError) {
        statusColor = palette.danger;
    } else if (bakeJob.hasResult) {
        statusColor = palette.successText;
    } else if (activeJob) {
        statusColor = palette.textDim;
    } else {
        status = "输出到 Materials/Baked · RGBA → PNG";
    }
    const int statusPx = Px(10.8f);
    const Rect statusBox{x, y, right - x, S(30.0f)};
    float afterStatus = y + S(17.0f);
    if (bakeJob.hasError) {
        afterStatus = DrawWrappedText(dl, status, x, y, right - x, kFaceRegular, statusPx,
                                      statusColor, S(2.5f));
    } else {
        dl.AddTextEllipsized(fonts, x, Baseline(statusBox, kFaceRegular, statusPx), status,
                             kFaceRegular, statusPx, statusColor, right - x);
    }
    y = afterStatus;
    if (bakeJob.hasResult && !bakeJob.files.empty()) {
        y += S(7.0f);
        dl.AddRect({x, y, right - x, std::max(1.0f, S(1.0f))}, palette.separator);
        y += S(8.0f);
        for (const std::string& file : bakeJob.files) {
            const size_t slash = file.find_last_of("/\\");
            const std::string name = slash == std::string::npos ? file : file.substr(slash + 1);
            const Rect lineRect{x, y, right - x, S(16.0f)};
            dl.AddCircle({x + S(3.0f), lineRect.center().y}, S(2.1f), palette.success, 12);
            const int filePx = Px(10.3f);
            dl.AddTextEllipsized(fonts, x + S(11.0f), Baseline(lineRect, kFaceRegular, filePx), name,
                                 kFaceRegular, filePx, palette.textDim, right - x - S(11.0f));
            y += S(17.0f);
        }
    }
    rightContentHeight = std::max(view.h, (y + rightScroll + S(14.0f)) - inspectorBodyRect.y);
    ClampRightScroll();
    dl.ResetScissor();
}

void MaterialEditor::Impl::DrawStatus(DrawList& dl) {
    dl.AddRect(statusRect, palette.statusBg);
    dl.AddRect({statusRect.x, statusRect.y, statusRect.w, std::max(1.0f, S(1.0f))},
               palette.toolbarBorder);
    const int px = Px(10.8f);
    const float cy = statusRect.center().y;
    float leftX = statusRect.x + S(15.0f);
    Color dotColor = palette.success;
    std::string leftText;
    Color leftColor = palette.textMuted;
    if (!saveError.empty()) {
        dotColor = palette.danger;
        leftText = saveError;
        leftColor = palette.danger;
    } else if (!persisted) {
        dotColor = palette.accent;
        leftText = "新材质 · 修改后自动保存到 Materials";
        leftColor = palette.textDim;
    } else if (dirty) {
        dotColor = palette.warning;
        leftText = "正在保存…";
        leftColor = palette.textDim;
    } else {
        leftText = "已保存 · " + MaterialRelativeLabel();
        leftColor = palette.textMuted;
    }
    Rect leftRect{leftX, statusRect.y, statusRect.w * 0.46f, statusRect.h};
    const float leftMax = statusRect.w * 0.42f;
    if (leftMax > fonts.Measure("已保存", kFaceRegular, px) + S(18.0f)) {
        dl.AddCircle({leftX + S(3.0f), cy}, S(3.1f), dotColor, 14);
        dl.AddTextEllipsized(fonts, leftX + S(12.0f), Baseline(leftRect, kFaceRegular, px), leftText,
                             kFaceRegular, px, leftColor, leftMax - S(12.0f));
    }
    const std::string rightText = std::to_string(graph.nodes.size()) + " 个节点  ·  " +
                                  std::to_string(graph.links.size()) + " 条连接";
    const float rightW = fonts.Measure(rightText, kFaceRegular, px);
    const float rightX = statusRect.right() - S(15.0f) - rightW;
    if (statusRect.w > S(460.0f)) {
        dl.AddText(fonts, rightX, Baseline(statusRect, kFaceRegular, px), rightText, kFaceRegular, px,
                   palette.textMuted);
    }
    const float centerLeft = leftX + S(12.0f) + std::min(leftMax - S(12.0f),
                                                         fonts.Measure(leftText, kFaceRegular, px));
    const float centerRight = statusRect.w > S(460.0f) ? rightX - S(12.0f) : statusRect.right() - S(12.0f);
    const float centerX = std::max(centerLeft + S(12.0f), leftX + statusRect.w * 0.42f);
    const float centerW = centerRight - centerX;
    if (centerW > S(100.0f)) {
        std::string hint;
        Color hintColor = palette.textMuted;
        if (editing && !editError.empty()) {
            hint = editError;
            hintColor = palette.danger;
        } else if (!toastText.empty() && lastTime < toastUntil) {
            hint = toastText;
            hintColor = palette.copper;
        } else if (dragMode == DragMode::Wire) {
            hint = "拖到兼容端口松开以连接 · Esc 取消";
            hintColor = palette.textDim;
        } else if (dragMode == DragMode::Pan) {
            hint = "平移画布中…";
            hintColor = palette.textDim;
        } else {
            hint = "拖动端口连接  ·  中键平移  ·  滚轮缩放  ·  右键添加节点";
        }
        const float tw = fonts.Measure(hint, kFaceRegular, px);
        dl.AddTextEllipsized(fonts, centerX + std::max(0.0f, (centerW - tw) * 0.5f),
                             Baseline(statusRect, kFaceRegular, px), hint, kFaceRegular, px,
                             hintColor, centerW);
    }
}

void MaterialEditor::Impl::DrawPopup(DrawList& dl) {
    if (popupKind == PopupKind::None || popupItems.empty()) {
        return;
    }
    dl.ResetScissor();
    const float radius = S(10.0f);
    dl.AddRoundedRect({popupRect.x, popupRect.y + S(5.0f), popupRect.w, popupRect.h}, radius,
                      Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 115 : 38)});
    dl.AddRoundedRect(popupRect, radius, palette.popupBg);
    dl.AddRoundedRectOutline(popupRect, radius, std::max(1.0f, S(1.0f)), palette.popupBorder);
    for (size_t i = 0; i < popupItems.size() && i < popupValues.size(); ++i) {
        const Rect item = popupItems[i];
        const bool hovered = static_cast<int>(i) == popupHover;
        if (hovered) {
            dl.AddRoundedRect(item.inset(S(1.0f)), S(6.0f), palette.popupHover);
        }
        if (popupKind == PopupKind::AddNode) {
            const NodeType type = static_cast<NodeType>(popupValues[i]);
            const NodeDesc& info = NodeInfo(type);
            dl.AddCircle({item.x + S(14.0f), item.center().y}, S(4.1f), info.header, 18);
            dl.AddRing({item.x + S(14.0f), item.center().y}, S(5.6f), S(4.8f),
                       WithAlpha(info.header, hovered ? 150 : 55), 20);
            const int px = Px(11.8f);
            dl.AddText(fonts, item.x + S(27.0f), Baseline(item, kFaceRegular, px), info.title,
                       kFaceRegular, px, palette.text);
            const int categoryPx = Px(9.6f);
            const float cw = fonts.Measure(info.category, kFaceRegular, categoryPx);
            dl.AddText(fonts, item.right() - S(9.0f) - cw, Baseline(item, kFaceRegular, categoryPx),
                       info.category, kFaceRegular, categoryPx, palette.textMuted);
        } else if (popupKind == PopupKind::Enum) {
            const int option = popupValues[i];
            const GraphNode* node = FindNode(graph, popupNodeId);
            const int selected =
                node ? static_cast<int>(std::lround(node->params[static_cast<size_t>(popupSlot)])) : -1;
            const int px = Px(11.6f);
            if (option == selected) {
                DrawSmallIconCheck(dl, {item.x + S(6.0f), item.center().y - S(7.0f), S(14.0f), S(14.0f)},
                                   palette.accent);
            }
            dl.AddText(fonts, item.x + S(29.0f),
                       Baseline(item, option == selected ? kFaceBold : kFaceRegular, px),
                       EnumLabel(popupEnumKind, option),
                       option == selected ? kFaceBold : kFaceRegular, px,
                       option == selected ? palette.accentSoftText : palette.text);
        }
    }
}

void MaterialEditor::Impl::DrawSaveDialog(DrawList& dl) {
    if (!saveDialogOpen) {
        saveDialogRect = {};
        saveDialogInputRect = {};
        saveDialogConfirmRect = {};
        saveDialogCancelRect = {};
        return;
    }
    dl.ResetScissor();
    dl.AddRect(bodyRect, Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 145 : 72)});
    const float width = std::min(S(430.0f), std::max(S(240.0f), bodyRect.w - S(32.0f)));
    const float height = S(188.0f);
    saveDialogRect = {bodyRect.x + (bodyRect.w - width) * 0.5f,
                      bodyRect.y + (bodyRect.h - height) * 0.5f, width, height};
    const Rect& card = saveDialogRect;
    dl.AddRoundedRect({card.x, card.y + S(5.0f), card.w, card.h}, S(12.0f),
                      Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 110 : 32)});
    dl.AddRoundedRect(card, S(12.0f), palette.cardBg);
    dl.AddRoundedRectOutline(card, S(12.0f), std::max(1.0f, S(1.0f)), palette.cardBorder);
    const float pad = S(20.0f);
    const float left = card.x + pad;
    const float right = card.right() - pad;
    const Rect titleRect{left, card.y + S(15.0f), right - left, S(24.0f)};
    dl.AddText(fonts, left, Baseline(titleRect, kFaceBold, Px(13.5f)), "保存到材质文件",
               kFaceBold, Px(13.5f), palette.text);
    const Rect hintRect{left, titleRect.bottom() + S(2.0f), right - left, S(18.0f)};
    dl.AddTextEllipsized(fonts, left, Baseline(hintRect, kFaceRegular, Px(10.4f)),
                         "保存位置：项目目录 / Materials", kFaceRegular, Px(10.4f),
                         palette.textMuted, right - left);
    saveDialogInputRect = {left, hintRect.bottom() + S(8.0f), right - left, S(32.0f)};
    const Rect& input = saveDialogInputRect;
    dl.AddRoundedRect(input, S(7.0f), palette.inputBg);
    dl.AddRoundedRectOutline(input, S(7.0f), std::max(1.0f, S(1.25f)),
                             saveDialogError.empty() ? palette.accent : palette.danger);
    const int inputPx = Px(12.0f);
    const float textInset = S(9.0f);
    const float baseline = Baseline(input, kFaceRegular, inputPx);
    dl.SetScissor(input.inset(S(2.0f)));
    if (!saveDialogText.text.empty() && saveDialogText.HasSelection()) {
        const float startX =
            input.x + textInset + fonts.MeasurePrefix(saveDialogText.text,
                                                     saveDialogText.SelectionStart(),
                                                     kFaceRegular, inputPx);
        const float endX =
            input.x + textInset + fonts.MeasurePrefix(saveDialogText.text,
                                                     saveDialogText.SelectionEnd(),
                                                     kFaceRegular, inputPx);
        if (endX > startX) {
            dl.AddRect({startX, input.y + S(4.0f), endX - startX, input.h - S(8.0f)},
                       WithAlpha(palette.accent, 80));
        }
    }
    if (saveDialogText.text.empty()) {
        dl.AddText(fonts, input.x + textInset, baseline, "例如 forge_copper.imaterial",
                   kFaceRegular, inputPx, palette.textMuted);
    } else {
        dl.AddText(fonts, input.x + textInset, baseline, saveDialogText.text, kFaceRegular,
                   inputPx, palette.text);
    }
    const double elapsed = std::max(0.0, lastTime - saveDialogText.blinkStart);
    if (elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58) {
        const float caretX =
            input.x + textInset + fonts.MeasurePrefix(saveDialogText.text,
                                                     saveDialogText.caret, kFaceRegular, inputPx);
        dl.AddRect({caretX, input.y + S(5.0f), std::max(1.0f, S(1.5f)), input.h - S(10.0f)},
                   palette.accent);
    }
    dl.ResetScissor();
    const Rect errorRect{left, input.bottom() + S(5.0f), right - left, S(18.0f)};
    if (!saveDialogError.empty()) {
        dl.AddTextEllipsized(fonts, left, Baseline(errorRect, kFaceRegular, Px(10.5f)),
                             saveDialogError, kFaceRegular, Px(10.5f), palette.danger,
                             right - left);
    } else {
        dl.AddTextEllipsized(fonts, left, Baseline(errorRect, kFaceRegular, Px(10.5f)),
                             "Enter 保存 · Esc 取消；之后修改节点会自动保存到该文件",
                             kFaceRegular, Px(10.5f), palette.textMuted, right - left);
    }
    const float buttonH = S(32.0f);
    const float buttonY = card.bottom() - pad - buttonH;
    saveDialogCancelRect = {right - S(86.0f) - S(8.0f) - S(86.0f), buttonY, S(86.0f), buttonH};
    saveDialogConfirmRect = {right - S(86.0f), buttonY, S(86.0f), buttonH};
    DrawButton(dl, saveDialogCancelRect, "取消", palette.inputBg, palette.inputHover,
               palette.inputHover, palette.text, saveDialogCancelRect.contains(mouseX, mouseY),
               true);
    DrawButton(dl, saveDialogConfirmRect, "保存", palette.accent, palette.accentHover,
               WithAlpha(palette.accentHover, 150), palette.accentText,
               saveDialogConfirmRect.contains(mouseX, mouseY), true);
}

void MaterialEditor::Impl::DrawRightPane(DrawList& dl) {
    if (!showRight || rightPaneRect.w <= 2.0f) {
        return;
    }
    dl.AddRect(rightPaneRect, palette.paneBg);
    dl.AddRect({rightPaneRect.x, rightPaneRect.y, std::max(1.0f, S(1.0f)), rightPaneRect.h},
               palette.separator);
    if (previewCardRect.h > S(40.0f)) {
        DrawPreviewCard(dl);
    }
    if (bottomCardRect.h > S(60.0f)) {
        DrawBottomTabs(dl);
        if (rightTab == 0) {
            DrawInspector(dl);
        } else {
            DrawBakePanel(dl);
        }
    }
}

void MaterialEditor::Impl::Draw(DrawList& dl, const Rect& body) {
    UpdateLayout(body);
    EnsureLoaded();
    if (previewDirty) {
        EnsurePreview();
    }
    hits.clear();
    inspectorHits.clear();
    bakeStartRect = {};
    for (Rect& rect : bakeResolutionRects) rect = {};
    for (Rect& rect : bakeMapRects) rect = {};
    DrawToolbar(dl);
    DrawCanvas(dl);
    if (showRight) {
        DrawRightPane(dl);
    }
    DrawStatus(dl);
    DrawPopup(dl);
    DrawSaveDialog(dl);
    DrawImagePicker(dl);
    dl.ResetScissor();
}

// ---------------------------------------------------------------------------
// Public facade
// ---------------------------------------------------------------------------

MaterialEditor::MaterialEditor(FontAtlas& fonts) : impl_(std::make_unique<Impl>(fonts)) {
    impl_->theme = MakeTheme(true);
    impl_->palette = MakePalette(impl_->theme);
}

MaterialEditor::~MaterialEditor() = default;

void MaterialEditor::SetTheme(const Theme& theme) {
    impl_->theme = theme;
    impl_->palette = MakePalette(theme);
}

void MaterialEditor::SetScale(float scale) {
    const float next = std::max(0.5f, scale);
    if (std::fabs(next - impl_->scale) > 0.0001f) {
        impl_->scale = next;
        impl_->viewInitialized = false;
        impl_->viewManual = false;
        impl_->lastCanvasW = -1.0f;
        impl_->lastCanvasH = -1.0f;
    }
}

void MaterialEditor::SetProjectRoot(const std::filesystem::path& root) {
    if (impl_->projectRoot == root && impl_->loaded) {
        return;
    }
    impl_->projectRoot = root;
    impl_->loaded = false;
    impl_->EnsureLoaded();
}

bool MaterialEditor::Update(const UiInput& input, const Rect& bodyRect) {
    return impl_->Update(input, bodyRect);
}

void MaterialEditor::Draw(DrawList& drawList, const Rect& bodyRect) {
    impl_->Draw(drawList, bodyRect);
}

CursorType MaterialEditor::Cursor() const { return impl_->cursor; }

bool MaterialEditor::HasActiveInteraction() const {
    return impl_->editing || impl_->dragMode != DragMode::None ||
           impl_->popupKind != PopupKind::None || impl_->wireDrag.active ||
           impl_->saveDialogOpen || impl_->imagePickerOpen;
}

void MaterialEditor::ResetToDefaultForPreview() {
    impl_->EnsureLoaded();
    impl_->ResetToDefault();
}

void MaterialEditor::ResetViewForPreview() {
    impl_->viewManual = false;
    impl_->viewInitialized = false;
    impl_->FitView();
    impl_->viewInitialized = true;
}

bool MaterialEditor::SelectNodeForPreview(material::NodeType type) {
    impl_->EnsureLoaded();
    for (const material::GraphNode& node : impl_->graph.nodes) {
        if (node.type == type) {
            impl_->SelectNode(node.id);
            impl_->rightTab = 0;
            impl_->rightScroll = 0.0f;
            return true;
        }
    }
    return false;
}

bool MaterialEditor::SelectNodeById(int id) {
    impl_->EnsureLoaded();
    if (!FindNode(impl_->graph, id)) {
        return false;
    }
    impl_->SelectNode(id);
    return true;
}

void MaterialEditor::SetRightTabForPreview(int tab) {
    impl_->EnsureLoaded();
    impl_->rightTab = std::clamp(tab, 0, 1);
    impl_->rightScroll = 0.0f;
    impl_->ClampRightScroll();
}

void MaterialEditor::SetBakeResolutionForPreview(int resolution) {
    for (int candidate : kBakeResolutions) {
        if (candidate == resolution) {
            impl_->bakeResolution = resolution;
            return;
        }
    }
}

void MaterialEditor::SetBakeMapEnabledForPreview(int mapIndex, bool enabled) {
    if (mapIndex >= 0 && mapIndex < 6) {
        impl_->bakeMapEnabled[static_cast<size_t>(mapIndex)] = enabled;
    }
}

bool MaterialEditor::RecomputePreviewForPreview(std::string* error) {
    impl_->EnsureLoaded();
    impl_->previewDirty = true;
    impl_->EnsurePreview();
    if (error) {
        *error = impl_->previewError;
    }
    return impl_->previewAvailable;
}

bool MaterialEditor::StartBakeForPreview(std::string* error) {
    impl_->EnsureLoaded();
    return impl_->StartBakeInternal(error);
}

bool MaterialEditor::AdvanceBakeOneMapForPreview(std::string* error) {
    return impl_->AdvanceBakeOneMap(error);
}

bool MaterialEditor::RunBakeForPreview(std::string* error) {
    impl_->EnsureLoaded();
    if (!impl_->StartBakeInternal(error)) {
        return false;
    }
    std::string mapError;
    while (impl_->bakeJob.active && impl_->bakeJob.next < impl_->bakeJob.maps.size()) {
        if (!impl_->AdvanceBakeOneMap(&mapError)) {
            if (error) {
                *error = mapError;
            }
            return false;
        }
    }
    if (error) {
        error->clear();
    }
    return impl_->bakeJob.hasResult && !impl_->bakeJob.hasError;
}

void MaterialEditor::SetSelectedLinkForPreview(int linkIndex) {
    impl_->EnsureLoaded();
    if (linkIndex >= 0 && linkIndex < static_cast<int>(impl_->graph.links.size())) {
        impl_->selectedLink = linkIndex;
        impl_->selectedNodeId = -1;
    } else {
        impl_->selectedLink = -1;
    }
}

int MaterialEditor::AddNodeForPreview(material::NodeType type, float x, float y) {
    impl_->EnsureLoaded();
    const int id = material::AddNode(impl_->graph, type, x, y);
    if (id >= 0) {
        impl_->TouchGraph(true);
        impl_->CommitHistory("添加节点：" + std::string(NodeInfo(type).title));
    }
    return id;
}

bool MaterialEditor::ConnectForPreview(int fromNode, int fromPin, int toNode, int toPin) {
    impl_->EnsureLoaded();
    if (!material::Connect(impl_->graph, fromNode, fromPin, toNode, toPin)) {
        return false;
    }
    impl_->TouchGraph(true);
    impl_->CommitHistory("连接节点");
    return true;
}

bool MaterialEditor::SetNodeImagePathForPreview(int nodeId, const std::string& storedPath) {
    impl_->EnsureLoaded();
    material::GraphNode* node = material::FindNode(impl_->graph, nodeId);
    if (!node || node->type != material::NodeType::Image) {
        return false;
    }
    node->imagePath = storedPath;
    impl_->TouchGraph(true);
    impl_->CommitHistory("设置图片");
    return true;
}

void MaterialEditor::OpenImagePickerForPreview(int nodeId) {
    impl_->EnsureLoaded();
    impl_->OpenImagePicker(nodeId);
}

bool MaterialEditor::SaveMaterialAs(const std::string& fileName, std::string* error) {
    impl_->EnsureLoaded();
    return impl_->SaveMaterialAs(fileName, error);
}

bool MaterialEditor::OpenMaterialFile(const std::filesystem::path& path, std::string* error) {
    impl_->EnsureLoaded();
    return impl_->OpenMaterialFile(path, error);
}

void MaterialEditor::OpenSaveDialogForPreview() {
    impl_->EnsureLoaded();
    impl_->OpenSaveDialog();
}

void MaterialEditor::SetSaveDialogTextForPreview(const std::string& text) {
    impl_->saveDialogText.text = text;
    impl_->saveDialogText.caret = text.size();
    impl_->saveDialogText.anchor = 0;
    impl_->saveDialogError.clear();
}

bool MaterialEditor::CommitSaveDialogForPreview(std::string* error) {
    return impl_->CommitSaveDialog(error);
}

void MaterialEditor::CancelSaveDialogForPreview() { impl_->CancelSaveDialog(); }

Rect MaterialEditor::InspectorImageChooseRect() const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::ImageChoose && hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

Rect MaterialEditor::InspectorImageClearRect() const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::ImageClear && hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

bool MaterialEditor::ImagePickerOpen() const { return impl_->imagePickerOpen; }

Rect MaterialEditor::ImagePickerRect() const { return impl_->imagePickerRect; }

Rect MaterialEditor::ImagePickerInputRect() const { return impl_->imagePickerInputRect; }

Rect MaterialEditor::ImagePickerConfirmRect() const { return impl_->imagePickerConfirmRect; }

Rect MaterialEditor::ImagePickerCancelRect() const { return impl_->imagePickerCancelRect; }

void MaterialEditor::SetImagePickerTextForPreview(const std::string& text) {
    impl_->imagePickerText.text = text;
    impl_->imagePickerText.caret = text.size();
    impl_->imagePickerText.anchor = 0;
    impl_->imagePickerText.blinkStart = impl_->lastTime;
    impl_->imagePickerError.clear();
}

bool MaterialEditor::CommitImagePickerForPreview(std::string* error) {
    impl_->EnsureLoaded();
    return impl_->CommitImagePicker(error);
}

void MaterialEditor::CancelImagePickerForPreview() { impl_->CancelImagePicker(); }

std::string MaterialEditor::ImageError() const { return impl_->gpuImageError; }

const material::Graph& MaterialEditor::GraphData() const {
    impl_->EnsureLoaded();
    return impl_->graph;
}

int MaterialEditor::NodeCount() const { return static_cast<int>(GraphData().nodes.size()); }
int MaterialEditor::LinkCount() const { return static_cast<int>(GraphData().links.size()); }
int MaterialEditor::SelectedNodeId() const { return impl_->selectedNodeId; }
int MaterialEditor::SelectedLinkIndex() const { return impl_->selectedLink; }
bool MaterialEditor::CanUndoHistory() const {
    impl_->EnsureLoaded();
    return impl_->historyIndex > 0 &&
           impl_->historyIndex < static_cast<int>(impl_->historyEntries.size());
}
bool MaterialEditor::CanRedoHistory() const {
    impl_->EnsureLoaded();
    return impl_->historyIndex >= 0 &&
           impl_->historyIndex + 1 < static_cast<int>(impl_->historyEntries.size());
}
int MaterialEditor::HistoryCount() const {
    impl_->EnsureLoaded();
    return static_cast<int>(impl_->historyEntries.size());
}
int MaterialEditor::HistoryIndex() const {
    impl_->EnsureLoaded();
    return impl_->historyIndex;
}
std::string MaterialEditor::HistoryLabelAt(int index) const {
    impl_->EnsureLoaded();
    if (index < 0 || index >= static_cast<int>(impl_->historyEntries.size())) {
        return {};
    }
    return impl_->historyEntries[static_cast<size_t>(index)].label;
}
bool MaterialEditor::UndoHistory() {
    impl_->EnsureLoaded();
    return impl_->UndoHistory();
}
bool MaterialEditor::RedoHistory() {
    impl_->EnsureLoaded();
    return impl_->RedoHistory();
}
bool MaterialEditor::JumpHistory(int index) {
    impl_->EnsureLoaded();
    if (index < 0 || index >= static_cast<int>(impl_->historyEntries.size()) ||
        index == impl_->historyIndex) {
        return index >= 0 && index < static_cast<int>(impl_->historyEntries.size());
    }
    impl_->RestoreHistory(index);
    impl_->SetToast("已恢复到：" + impl_->historyEntries[static_cast<size_t>(index)].label);
    return true;
}
bool MaterialEditor::GraphSaved() const { return impl_->persisted && !impl_->dirty; }
bool MaterialEditor::GraphDirty() const { return impl_->dirty; }

std::string MaterialEditor::SaveStatus() const {
    if (!impl_->saveError.empty()) {
        return impl_->saveError;
    }
    if (!impl_->persisted) {
        return "新材质 · 尚未保存";
    }
    return impl_->dirty ? "未保存" : "已保存";
}

bool MaterialEditor::PreviewAvailable() const { return impl_->previewAvailable; }
std::string MaterialEditor::PreviewError() const { return impl_->previewError; }
double MaterialEditor::PreviewMilliseconds() const { return impl_->previewMs; }
int MaterialEditor::PreviewPixelWidth() const { return kPreviewPixelW; }
int MaterialEditor::PreviewPixelHeight() const { return kPreviewPixelH; }
int MaterialEditor::MaterialRevision() const { return impl_->graphRevision; }

Rect MaterialEditor::CanvasRect() const { return impl_->canvasRect; }
Rect MaterialEditor::RightPaneRect() const { return impl_->rightPaneRect; }

Rect MaterialEditor::NodeRect(int nodeId) const {
    const material::GraphNode* node = FindNode(impl_->graph, nodeId);
    return node ? impl_->NodeScreenRect(*node) : Rect{};
}

Rect MaterialEditor::PinRect(int nodeId, bool output, int pin) const {
    const material::GraphNode* node = FindNode(impl_->graph, nodeId);
    return node ? impl_->PinHitRect(*node, output, pin) : Rect{};
}

Rect MaterialEditor::ToolbarAddRect() const { return impl_->addButtonRect; }
Rect MaterialEditor::ToolbarFitRect() const { return impl_->fitButtonRect; }
Rect MaterialEditor::ToolbarBakeRect() const { return impl_->bakeButtonRect; }
Rect MaterialEditor::SaveDialogRect() const { return impl_->saveDialogRect; }
Rect MaterialEditor::SaveDialogInputRect() const { return impl_->saveDialogInputRect; }
Rect MaterialEditor::SaveDialogConfirmRect() const { return impl_->saveDialogConfirmRect; }
Rect MaterialEditor::SaveDialogCancelRect() const { return impl_->saveDialogCancelRect; }
bool MaterialEditor::SaveDialogOpen() const { return impl_->saveDialogOpen; }
Rect MaterialEditor::TabNodeRect() const { return impl_->tabNodeRect; }
Rect MaterialEditor::TabBakeRect() const { return impl_->tabBakeRect; }
Rect MaterialEditor::PreviewImageRect() const { return impl_->previewImageRect; }
Rect MaterialEditor::BakeStartRect() const { return impl_->bakeStartRect; }

Rect MaterialEditor::BakeResolutionRect(int resolution) const {
    for (int i = 0; i < 4; ++i) {
        if (kBakeResolutions[i] == resolution) {
            return impl_->bakeResolutionRects[static_cast<size_t>(i)];
        }
    }
    return {};
}

Rect MaterialEditor::BakeMapRect(int mapIndex) const {
    if (mapIndex < 0 || mapIndex >= 6) {
        return {};
    }
    return impl_->bakeMapRects[static_cast<size_t>(mapIndex)];
}

Rect MaterialEditor::InspectorControlRect(int slot, int component) const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::Scalar && hit.slot == slot && hit.component == component &&
            hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

Rect MaterialEditor::InspectorEnumRect(int slot) const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::EnumField && hit.slot == slot &&
            hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

bool MaterialEditor::BakeActive() const { return impl_->bakeJob.active; }
bool MaterialEditor::BakeHasResult() const { return impl_->bakeJob.hasResult; }
bool MaterialEditor::BakeHasError() const { return impl_->bakeJob.hasError; }
float MaterialEditor::BakeProgress() const { return impl_->bakeJob.progress; }
std::string MaterialEditor::BakeMessage() const { return impl_->bakeJob.message; }
const std::vector<std::string>& MaterialEditor::BakeFiles() const { return impl_->bakeJob.files; }
std::filesystem::path MaterialEditor::MaterialFilePath() const {
    impl_->EnsureLoaded();
    return impl_->materialPath;
}
std::string MaterialEditor::MaterialFileLabel() const { return impl_->MaterialRelativeLabel(); }
std::filesystem::path MaterialEditor::BakeDirectory() const { return impl_->bakeDir; }

} // namespace intro
