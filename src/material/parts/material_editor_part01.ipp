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

struct MaterialEditor::Impl {
    explicit Impl(FontAtlas& fontAtlas) : fonts(fontAtlas) {}

    FontAtlas& fonts;
    Theme theme;
    MaterialPalette palette;
    float scale = 1.0f;
    std::filesystem::path projectRoot;
    std::filesystem::path materialPath;
    std::filesystem::path bakeDir;
    // No material document is open until OpenMaterialFile succeeds. The graph
    // stays empty and every editing / preview / bake entry point is inert.
    bool hasDocument = false;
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
    std::string materialName = "未打开材质";
    std::string materialFileStem;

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
    Rect inspectorImageDropRect{};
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

    // The host window supplies the independent project image chooser.
    std::function<void(int nodeId, const std::string& currentStoredPath)> imagePickerHandler;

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
    bool ApplyImagePath(int nodeId, const std::filesystem::path& path, std::string* error);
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
    // A fresh material editor starts without a document: it must never open
    // (or autosave to) a project material until the user explicitly chooses one
    // by double-clicking the title bar, dropping an .imaterial onto it, or
    // creating a material through 添加.
    hasDocument = false;
    materialPath.clear();
    materialFileStem.clear();
    materialName = "未打开材质";
    bakeDir = projectRoot.empty() ? std::filesystem::path{}
                                  : (projectRoot / L"Textures" / L"Baked");
    graph = Graph{};
    graphRevision = std::max(1, graphRevision + 1);
    previewDirty = false;
    selectedLink = -1;
    selectedNodeId = -1;
    persisted = false;
    dirty = false;
    saveError.clear();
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
}

void MaterialEditor::Impl::ResetToDefault() {
    hasDocument = true;
    materialPath = projectRoot.empty()
                       ? std::filesystem::path{}
                       : (projectRoot / L"Materials" / L"forge_copper.imaterial");
    materialFileStem = "forge_copper";
    materialName = "烤铜釉";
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
    if (hasDocument && !materialPath.empty()) {
        SaveGraph();
    }
}

bool MaterialEditor::Impl::SaveGraph() {
    if (!hasDocument || materialPath.empty()) {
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
    if (!hasDocument) {
        return fail("尚未打开材质");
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
    hasDocument = true;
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
// External image selection (hosted by the independent project image window)
// ---------------------------------------------------------------------------

bool MaterialEditor::Impl::ApplyImagePath(int nodeId, const std::filesystem::path& path,
                                          std::string* error) {
    auto fail = [&](const std::string& message) {
        SetToast(message);
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    GraphNode* node = FindNode(graph, nodeId);
    if (!node || node->type != NodeType::Image) {
        return fail("所选图片节点已不存在");
    }
    if (path.empty()) {
        return fail("请选择图片文件");
    }
    const std::filesystem::path resolved =
        ResolveMaterialImagePath(projectRoot, platform::PathToUtf8(path));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(resolved, ec)) {
        return fail("找不到图片文件：" + platform::PathToUtf8(path));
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
    if (changed) {
        node->imagePath = stored;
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
