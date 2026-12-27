// Mesh-edit colors, UV previews, texture thumbnails, and shared worker schedulers.
namespace {

constexpr int kMeshFaceRegular = 0;
constexpr int kMeshFaceBold = 1;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

// Blender's Edit Mode uses warm orange for selected mesh elements. The
// viewport has a fixed dark background, so these colours deliberately do not
// follow the light / dark application theme.
const Color kMeshSelectOrange{0xFF, 0x99, 0x2E, 255};
const Color kMeshHoverOrange{0xFF, 0xC4, 0x78, 255};
const Color kMeshWireColor{0x12, 0x14, 0x19, 242};
const Color kMeshVertexRim{0xEC, 0xEF, 0xF4, 225};
const Color kMeshBarGlass{0x1B, 0x1C, 0x21, 244};
const Color kMeshBarGlassBorder{0x49, 0x4C, 0x56, 228};
const Color kMeshSegmentHover{0x30, 0x33, 0x3B, 240};
// 材质设置 mode uses a cool blue accent so it is never confused with the warm
// orange geometry-edit selection or with the material colours themselves.
const Color kMaterialAccent{0x4D, 0x9F, 0xFF, 255};
const Color kMaterialAccentBright{0x8C, 0xC4, 0xFF, 255};
const Color kMaterialWire{0xE6, 0xEB, 0xF3, 86};
// Boundaries between the repeated copies of the original texture tile.
const Color kUvTileEdgeColor{0xE8, 0xEE, 0xF8, 205};
const Color kUvTileEdgeShadow{0x06, 0x08, 0x0D, 140};
// The UV editor's texture is an infinite plane: every integer UV cell repeats
// the active texture through wrap sampling. Cell colours follow the current
// zoom / pan so the whole canvas stays covered, and the density increases
// while zooming in so the original texture remains legible.
//
// Material Mode used to emit up to 256x256 = 65,536 SolidRects on every frame
// for this mosaic (about 393k vertices and several MB of UI upload per frame),
// which made Material Mode much slower than Object Mode even when nothing was
// moving. The sampled mosaic is now kept as one RGBA8 CPU bitmap and submitted
// as a single textured quad. The sampled pixels are cached for the current
// texture / canvas / zoom / pan, so static frames only re-upload one 256 KB
// bitmap and re-sample nothing.
void AddUvEditorMosaic(DrawList& drawList, const SceneTexturePtr& texturePtr, const Rect& canvas,
                       const UvEditorView& view) {
    if (!texturePtr || !texturePtr->Valid() || canvas.w <= 1.0f || canvas.h <= 1.0f) {
        return;
    }
    const SceneTexture& texture = *texturePtr;
    struct UvMosaicCache {
        // Holding the shared_ptr keeps the cached texture alive, so a newly
        // created texture can never reuse the same address and alias the cache.
        SceneTexturePtr texture;
        float canvasX = 0.0f;
        float canvasY = 0.0f;
        float canvasW = -1.0f;
        float canvasH = -1.0f;
        float zoom = 0.0f;
        Vec2 center{};
        int columns = 0;
        int rows = 0;
        std::vector<Color> pixels;
    };
    static thread_local UvMosaicCache cache;
    const bool cacheHit = cache.texture == texturePtr && cache.columns > 0 &&
                          cache.canvasX == canvas.x && cache.canvasY == canvas.y &&
                          cache.canvasW == canvas.w && cache.canvasH == canvas.h &&
                          cache.zoom == view.zoom && cache.center.x == view.center.x &&
                          cache.center.y == view.center.y;
    if (!cacheHit) {
        const float detail = std::clamp(view.zoom, 1.0f, 2.0f);
        const int columns = std::clamp(
            static_cast<int>(std::lround(std::max(canvas.w, canvas.h) * detail / 2.5f)), 128,
            256);
        const int rows = std::clamp(
            static_cast<int>(std::lround(canvas.h / std::max(1.0f, canvas.w) * columns)), 128,
            256);
        std::vector<Color> pixels(static_cast<size_t>(columns) * static_cast<size_t>(rows));
        const float cellW = canvas.w / static_cast<float>(columns);
        const float cellH = canvas.h / static_cast<float>(rows);
        const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
        const Vec2 centre = canvas.center();
        for (int row = 0; row < rows; ++row) {
            const float screenY = canvas.y + (static_cast<float>(row) + 0.5f) * cellH;
            const float v = view.center.y + (centre.y - screenY) / pixelsPerUnit;
            Color* outRow = pixels.data() + static_cast<size_t>(row) * columns;
            for (int column = 0; column < columns; ++column) {
                const float screenX = canvas.x + (static_cast<float>(column) + 0.5f) * cellW;
                const float u = view.center.x + (screenX - centre.x) / pixelsPerUnit;
                const Vec3 sample = SampleSceneTexture(texture, u, v, true);
                outRow[column] = {
                    static_cast<uint8_t>(
                        std::lround(std::clamp(sample.x, 0.0f, 1.0f) * 255.0f)),
                    static_cast<uint8_t>(
                        std::lround(std::clamp(sample.y, 0.0f, 1.0f) * 255.0f)),
                    static_cast<uint8_t>(
                        std::lround(std::clamp(sample.z, 0.0f, 1.0f) * 255.0f)),
                    255};
            }
        }
        cache.texture = texturePtr;
        cache.canvasX = canvas.x;
        cache.canvasY = canvas.y;
        cache.canvasW = canvas.w;
        cache.canvasH = canvas.h;
        cache.zoom = view.zoom;
        cache.center = view.center;
        cache.columns = columns;
        cache.rows = rows;
        cache.pixels = std::move(pixels);
    }
    drawList.AddImage(canvas, static_cast<uint32_t>(cache.columns),
                      static_cast<uint32_t>(cache.rows), cache.pixels.data());
}

constexpr float kUvEditorZoomFactor = 1.2f;
constexpr float kUvEditorMaxCenter = 100000.0f;

void ClampUvEditorCenter(UvEditorView& view) {
    view.center.x = std::clamp(view.center.x, -kUvEditorMaxCenter, kUvEditorMaxCenter);
    view.center.y = std::clamp(view.center.y, -kUvEditorMaxCenter, kUvEditorMaxCenter);
}

// Wheel zoom keeps the UV coordinate under the pointer anchored on screen.
void ZoomUvEditorView(UvEditorView& view, const Rect& canvas, float x, float y, float steps) {
    if (canvas.w <= 1.0f || canvas.h <= 1.0f || !std::isfinite(steps)) {
        return;
    }
    const float clampedSteps = std::clamp(steps, -10.0f, 10.0f);
    const float nextZoom = std::clamp(
        view.zoom * std::pow(kUvEditorZoomFactor, clampedSteps), kUvEditorMinZoom,
        kUvEditorMaxZoom);
    if (!std::isfinite(nextZoom) || std::fabs(nextZoom - view.zoom) < 1.0e-7f) {
        return;
    }
    const Vec2 anchor = UvCanvasToEditor(canvas, view, x, y);
    view.zoom = nextZoom;
    const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
    const Vec2 centre = canvas.center();
    view.center.x = anchor.x - (x - centre.x) / pixelsPerUnit;
    view.center.y = anchor.y + (y - centre.y) / pixelsPerUnit;
    ClampUvEditorCenter(view);
}

// Left-drag pan: the UV content follows the pointer one-to-one on screen.
void PanUvEditorView(UvEditorView& view, const Rect& canvas, const Vec2& startCenter, float dx,
                     float dy) {
    if (canvas.w <= 1.0f || canvas.h <= 1.0f) {
        return;
    }
    const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
    view.center.x = startCenter.x - dx / pixelsPerUnit;
    view.center.y = startCenter.y + dy / pixelsPerUnit;
    ClampUvEditorCenter(view);
}

void AddMaterialThumbnail(DrawList& drawList, const SceneTexture& texture, const Rect& rect,
                          int cells, uint8_t alpha = 255) {
    if (!texture.Valid() || rect.w <= 1.0f || rect.h <= 1.0f || cells <= 0) {
        return;
    }
    std::vector<SolidRect> pixels;
    pixels.reserve(static_cast<size_t>(cells) * static_cast<size_t>(cells));
    const float cellW = rect.w / static_cast<float>(cells);
    const float cellH = rect.h / static_cast<float>(cells);
    for (int row = 0; row < cells; ++row) {
        const float v = 1.0f - (static_cast<float>(row) + 0.5f) / static_cast<float>(cells);
        for (int column = 0; column < cells; ++column) {
            const float u = (static_cast<float>(column) + 0.5f) / static_cast<float>(cells);
            const Vec3 sample = SampleSceneTexture(texture, u, v, false);
            SolidRect pixel;
            pixel.rect = {rect.x + static_cast<float>(column) * cellW,
                          rect.y + static_cast<float>(row) * cellH, cellW + 0.25f,
                          cellH + 0.25f};
            pixel.color = {
                static_cast<uint8_t>(std::lround(std::clamp(sample.x, 0.0f, 1.0f) * 255.0f)),
                static_cast<uint8_t>(std::lround(std::clamp(sample.y, 0.0f, 1.0f) * 255.0f)),
                static_cast<uint8_t>(std::lround(std::clamp(sample.z, 0.0f, 1.0f) * 255.0f)),
                alpha};
            pixels.push_back(pixel);
        }
    }
    drawList.AddSolidRects(pixels.data(), pixels.size());
}

// Persistent workers for pixel-parallel software rendering (solid rasterising,
// shadow rays and surface emission). Reusing the threads avoids paying OS
// thread-creation cost on every viewport frame.
class SceneWorkerPool {
public:
    SceneWorkerPool() {
        const unsigned hardware = std::thread::hardware_concurrency();
        const int totalThreads =
            hardware > 1u ? std::min(18, static_cast<int>(hardware)) : 1;
        for (int i = 1; i < totalThreads; ++i) {
            workers_.emplace_back([this]() { WorkerLoop(); });
        }
    }

    ~SceneWorkerPool() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            ++generation_;
        }
        wake_.notify_all();
        for (std::thread& worker : workers_) {
            worker.join();
        }
    }

    SceneWorkerPool(const SceneWorkerPool&) = delete;
    SceneWorkerPool& operator=(const SceneWorkerPool&) = delete;

    void Run(const std::function<void()>& task) {
        if (workers_.empty()) {
            task();
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            task_ = &task;
            pendingWorkers_ = workers_.size();
            ++generation_;
        }
        wake_.notify_all();
        task();
        std::unique_lock<std::mutex> lock(mutex_);
        finished_.wait(lock, [this]() { return pendingWorkers_ == 0; });
        task_ = nullptr;
    }

private:
    void WorkerLoop() {
        uint64_t seenGeneration = 0;
        for (;;) {
            const std::function<void()>* task = nullptr;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [&]() {
                    return stopping_ || generation_ != seenGeneration;
                });
                if (stopping_) {
                    return;
                }
                seenGeneration = generation_;
                task = task_;
            }
            if (task != nullptr) {
                (*task)();
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (--pendingWorkers_ == 0) {
                    finished_.notify_one();
                }
            }
        }
    }

    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable finished_;
    const std::function<void()>* task_ = nullptr;
    size_t pendingWorkers_ = 0;
    uint64_t generation_ = 0;
    bool stopping_ = false;
};

SceneWorkerPool& GlobalSceneWorkerPool() {
    static SceneWorkerPool pool;
    return pool;
}

// Chooses between the hand-optimised CPU ray caster and the Vulkan compute
// path at runtime. The CPU path wins on small scenes because it avoids a
// queue round trip; dense shadow-heavy scenes are sent to the GPU after two
// consecutive slow CPU frames. If a GPU trial turns out slower, or a periodic
// CPU probe is faster, the scheduler backs off for progressively longer
// periods so it can never oscillate or repeatedly pay for a losing dispatch.
struct ShadowGpuScheduler {
    bool configured = false;
    bool alwaysGpu = false;
    bool preferGpu = false;
    int heavyCpuFrames = 0;
    int slowGpuFrames = 0;
    int gpuFramesSinceProbe = 0;
    int rejectedTrials = 0;
    double lastCpuRawMs = 0.0;
    double lastGpuRawMs = 0.0;
    std::chrono::steady_clock::time_point cooldownUntil{};
};

ShadowGpuScheduler& SceneShadowGpuScheduler() {
    static thread_local ShadowGpuScheduler scheduler;
    return scheduler;
}
