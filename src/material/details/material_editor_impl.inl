// MaterialEditor::Impl state and editor-owned document data.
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
