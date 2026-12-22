#include "scene_texture.h"

#include "platform.h"
#include "scene.h"

#include <wincodec.h>
#include <wrl/client.h>
#include <objbase.h>
#include <shlwapi.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace intro {
namespace {

using Microsoft::WRL::ComPtr;

constexpr uint32_t kMaxTextureDimension = 4096;

struct ComScope {
    HRESULT result = RPC_E_CHANGED_MODE;
    bool uninitialize = false;
    ComScope() {
        result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        uninitialize = SUCCEEDED(result);
    }
    ~ComScope() {
        if (uninitialize) {
            CoUninitialize();
        }
    }
};

bool CreateWicFactory(ComPtr<IWICImagingFactory>& factory) {
    ComScope com;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory2, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr)) {
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory));
    }
    return SUCCEEDED(hr) && factory != nullptr;
}

SceneTexturePtr DecodeWicFrame(IWICImagingFactory* factory, IWICBitmapDecoder* decoder,
                               std::string name, std::string& error) {
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame)) || !frame) {
        error = "无法读取图片帧";
        return nullptr;
    }
    UINT width = 0;
    UINT height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0) {
        error = "图片尺寸无效";
        return nullptr;
    }
    if (width > kMaxTextureDimension || height > kMaxTextureDimension) {
        error = "图片过大（单边最多 4096 像素）";
        return nullptr;
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) || !converter) {
        error = "无法创建图片格式转换器";
        return nullptr;
    }
    if (FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
        error = "不支持的图片像素格式";
        return nullptr;
    }
    SceneTexture texture;
    texture.name = std::move(name);
    texture.width = width;
    texture.height = height;
    texture.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    if (FAILED(converter->CopyPixels(nullptr, width * 4u,
                                     static_cast<UINT>(texture.rgba.size()),
                                     texture.rgba.data()))) {
        error = "图片解码失败";
        return nullptr;
    }
    return std::make_shared<const SceneTexture>(std::move(texture));
}

// --- procedural built-in textures -----------------------------------------

struct RGB {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

RGB MixRgb(const RGB& a, const RGB& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

uint8_t ToByte(float value) {
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

float Hash2D(int x, int y, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^
                 static_cast<uint32_t>(y) * 0x85EBCA77u ^ seed * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0xFFFFFFu);
}

float SmoothNoise(float x, float y, uint32_t seed) {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(ix);
    const float fy = y - static_cast<float>(iy);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float a = Hash2D(ix, iy, seed);
    const float b = Hash2D(ix + 1, iy, seed);
    const float c = Hash2D(ix, iy + 1, seed);
    const float d = Hash2D(ix + 1, iy + 1, seed);
    return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
}

void PaintUvGrid(std::vector<uint8_t>& rgba, uint32_t size) {
    // A Blender-style UV test card: four saturated accent families in an 8x8
    // checker, each cell with a soft diagonal gradient and a crisp white grid.
    const std::array<RGB, 4> palette = {{
        {0.145f, 0.365f, 0.760f}, // blue
        {0.930f, 0.475f, 0.180f}, // orange
        {0.090f, 0.585f, 0.590f}, // teal
        {0.905f, 0.755f, 0.310f}, // amber
    }};
    const float cellSize = static_cast<float>(size) / 8.0f;
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float fx = static_cast<float>(x) + 0.5f;
            const float fy = static_cast<float>(y) + 0.5f;
            const int cx = std::min(7, static_cast<int>(fx / cellSize));
            const int cy = std::min(7, static_cast<int>(fy / cellSize));
            const bool even = ((cx + cy) & 1) == 0;
            RGB base = even ? palette[static_cast<size_t>((cx + cy / 2) & 3)]
                            : MixRgb(palette[static_cast<size_t>((cx * 3 + cy) & 3)],
                                     RGB{0.08f, 0.11f, 0.18f}, 0.62f);
            const float lx = (fx - static_cast<float>(cx) * cellSize) / cellSize;
            const float ly = (fy - static_cast<float>(cy) * cellSize) / cellSize;
            const float gradient = 0.84f + 0.22f * (lx * 0.55f + (1.0f - ly) * 0.45f);
            RGB color{base.r * gradient, base.g * gradient, base.b * gradient};
            // Soft inner highlight near the top-left of each cell.
            const float dx = lx - 0.25f;
            const float dy = ly - 0.25f;
            const float glow = std::max(0.0f, 1.0f - (dx * dx + dy * dy) * 7.0f) * 0.10f;
            color = MixRgb(color, {1.0f, 1.0f, 1.0f}, glow);
            // Crisp white cell border and a thinner darker inner line.
            const float px = fx - static_cast<float>(cx) * cellSize;
            const float py = fy - static_cast<float>(cy) * cellSize;
            const float edge = std::min(std::min(px, cellSize - px), std::min(py, cellSize - py));
            if (edge < 1.15f) {
                color = MixRgb(color, {0.96f, 0.97f, 1.0f}, 0.86f);
            } else if (edge < 2.3f) {
                color = MixRgb(color, {0.05f, 0.07f, 0.12f}, 0.28f);
            }
            // 0-1 boundary and centre guides make the mapping easy to read.
            const bool outer = x < 2 || y < 2 || x + 2 >= size || y + 2 >= size;
            const bool centre = x == size / 2 || y == size / 2;
            if (outer) {
                color = {0.93f, 0.95f, 1.0f};
            } else if (centre && ((x + y) & 1) == 0) {
                color = MixRgb(color, {0.98f, 0.99f, 1.0f}, 0.42f);
            }
            // Orientation markers: a white arrow head near the top-right and
            // a small dark ring near the bottom-left.
            const float nx = fx / static_cast<float>(size);
            const float ny = fy / static_cast<float>(size);
            if (nx > 0.80f && nx < 0.93f && ny > 0.06f && ny < 0.19f) {
                const float ax = (0.93f - nx) / 0.13f;
                const float ay = std::fabs(ny - 0.125f) / 0.065f;
                if (ay < ax * 0.9f + 0.05f) {
                    color = {0.98f, 0.99f, 1.0f};
                }
            }
            const float ring = std::sqrt((nx - 0.12f) * (nx - 0.12f) +
                                         (ny - 0.875f) * (ny - 0.875f));
            if (ring > 0.042f && ring < 0.062f) {
                color = {0.05f, 0.07f, 0.12f};
            }
            const size_t index = (static_cast<size_t>(y) * size + x) * 4u;
            rgba[index + 0] = ToByte(color.r);
            rgba[index + 1] = ToByte(color.g);
            rgba[index + 2] = ToByte(color.b);
            rgba[index + 3] = 255;
        }
    }
}

void PaintChecker(std::vector<uint8_t>& rgba, uint32_t size) {
    const float cellSize = static_cast<float>(size) / 8.0f;
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const int cx = static_cast<int>((static_cast<float>(x) + 0.5f) / cellSize);
            const int cy = static_cast<int>((static_cast<float>(y) + 0.5f) / cellSize);
            const bool even = ((cx + cy) & 1) == 0;
            RGB color = even ? RGB{0.86f, 0.87f, 0.89f} : RGB{0.16f, 0.18f, 0.22f};
            const float fx = static_cast<float>(x) + 0.5f;
            const float fy = static_cast<float>(y) + 0.5f;
            const float px = fx - static_cast<float>(cx) * cellSize;
            const float py = fy - static_cast<float>(cy) * cellSize;
            const float edge = std::min(std::min(px, cellSize - px), std::min(py, cellSize - py));
            if (edge < 1.0f) {
                color = even ? RGB{0.55f, 0.58f, 0.64f} : RGB{0.09f, 0.10f, 0.13f};
            }
            const size_t index = (static_cast<size_t>(y) * size + x) * 4u;
            rgba[index + 0] = ToByte(color.r);
            rgba[index + 1] = ToByte(color.g);
            rgba[index + 2] = ToByte(color.b);
            rgba[index + 3] = 255;
        }
    }
}

void PaintBrick(std::vector<uint8_t>& rgba, uint32_t size) {
    constexpr int rows = 8;
    constexpr int columns = 4;
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float fx = static_cast<float>(x) / static_cast<float>(size);
            const float fy = static_cast<float>(y) / static_cast<float>(size);
            const float rowPos = fy * rows;
            const int row = static_cast<int>(std::floor(rowPos));
            const float offset = (row & 1) ? 0.5f : 0.0f;
            const float colPos = fx * columns + offset;
            const int col = static_cast<int>(std::floor(colPos));
            const float bx = colPos - static_cast<float>(col);
            const float by = rowPos - static_cast<float>(row);
            const float grain = SmoothNoise(fx * 48.0f, fy * 48.0f, 11u) * 0.12f +
                                SmoothNoise(fx * 160.0f, fy * 160.0f, 23u) * 0.05f;
            const float variation = (Hash2D(col & 3, row, 7u) - 0.5f) * 0.10f;
            RGB brick{0.66f + grain + variation, 0.255f + grain * 0.55f + variation * 0.4f,
                      0.165f + grain * 0.35f + variation * 0.3f};
            const float mortar = 0.055f;
            const float edge = std::min(std::min(bx, 1.0f - bx) / columns,
                                        std::min(by, 1.0f - by) / rows);
            if (edge < mortar * 0.55f) {
                brick = {0.72f + grain * 0.5f, 0.69f + grain * 0.5f, 0.63f + grain * 0.5f};
            } else if (edge < mortar) {
                brick = MixRgb(brick, {0.36f, 0.32f, 0.28f}, 0.45f);
            }
            const size_t index = (static_cast<size_t>(y) * size + x) * 4u;
            rgba[index + 0] = ToByte(brick.r);
            rgba[index + 1] = ToByte(brick.g);
            rgba[index + 2] = ToByte(brick.b);
            rgba[index + 3] = 255;
        }
    }
}

void PaintWood(std::vector<uint8_t>& rgba, uint32_t size) {
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float fx = static_cast<float>(x) / static_cast<float>(size);
            const float fy = static_cast<float>(y) / static_cast<float>(size);
            const float warp = SmoothNoise(fx * 4.0f, fy * 10.0f, 5u) * 0.35f +
                               SmoothNoise(fx * 12.0f, fy * 24.0f, 17u) * 0.12f;
            const float rings = std::sin((fx * 7.0f + warp + fy * 0.35f) * 6.2831853f * 2.4f);
            const float fine = std::sin((fx * 31.0f + warp * 2.0f) * 6.2831853f) * 0.5f + 0.5f;
            const float t = std::clamp(0.48f + rings * 0.26f + (fine - 0.5f) * 0.13f, 0.0f, 1.0f);
            const RGB dark{0.29f, 0.155f, 0.075f};
            const RGB light{0.74f, 0.48f, 0.245f};
            RGB color = MixRgb(dark, light, t);
            const float plank = std::fabs(fy * 4.0f - std::round(fy * 4.0f));
            if (plank < 0.018f) {
                color = MixRgb(color, {0.16f, 0.085f, 0.045f}, 0.55f);
            }
            const size_t index = (static_cast<size_t>(y) * size + x) * 4u;
            rgba[index + 0] = ToByte(color.r);
            rgba[index + 1] = ToByte(color.g);
            rgba[index + 2] = ToByte(color.b);
            rgba[index + 3] = 255;
        }
    }
}

SceneTexturePtr GenerateBuiltin(const std::string& id) {
    constexpr uint32_t kSize = 256;
    SceneTexture texture;
    texture.builtinId = id;
    texture.width = kSize;
    texture.height = kSize;
    texture.rgba.assign(static_cast<size_t>(kSize) * kSize * 4u, 0);
    if (id == "checker") {
        texture.name = "棋盘格";
        PaintChecker(texture.rgba, kSize);
    } else if (id == "brick") {
        texture.name = "砖墙";
        PaintBrick(texture.rgba, kSize);
    } else if (id == "wood") {
        texture.name = "木纹";
        PaintWood(texture.rgba, kSize);
    } else {
        texture.builtinId = "uv_grid";
        texture.name = "UV 网格";
        PaintUvGrid(texture.rgba, kSize);
    }
    return std::make_shared<const SceneTexture>(std::move(texture));
}

const std::unordered_map<std::string, SceneTexturePtr>& BuiltinCache() {
    static const std::unordered_map<std::string, SceneTexturePtr> cache = [] {
        std::unordered_map<std::string, SceneTexturePtr> result;
        for (const char* id : {"uv_grid", "checker", "brick", "wood"}) {
            result.emplace(id, GenerateBuiltin(id));
        }
        return result;
    }();
    return cache;
}

std::string Base64Encode(const uint8_t* data, size_t size) {
    static const char* kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        const uint32_t b0 = data[i];
        const uint32_t b1 = i + 1 < size ? data[i + 1] : 0;
        const uint32_t b2 = i + 2 < size ? data[i + 2] : 0;
        const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kAlphabet[(triple >> 18) & 0x3F]);
        out.push_back(kAlphabet[(triple >> 12) & 0x3F]);
        out.push_back(i + 1 < size ? kAlphabet[(triple >> 6) & 0x3F] : '=');
        out.push_back(i + 2 < size ? kAlphabet[triple & 0x3F] : '=');
    }
    return out;
}

std::vector<uint8_t> Base64Decode(const std::string& text) {
    std::array<int, 256> table{};
    table.fill(-1);
    const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i) {
        table[static_cast<unsigned char>(alphabet[i])] = i;
    }
    std::vector<uint8_t> out;
    out.reserve(text.size() / 4 * 3);
    uint32_t buffer = 0;
    int bits = 0;
    for (unsigned char c : text) {
        if (c == '=' || c == '\r' || c == '\n' || c == ' ' || c == '\t') {
            continue;
        }
        const int value = table[c];
        if (value < 0) {
            return {};
        }
        buffer = (buffer << 6) | static_cast<uint32_t>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xFFu));
        }
    }
    return out;
}

float WrapCoordinate(float value, float limit, bool repeat) {
    if (repeat) {
        value -= std::floor(value / limit) * limit;
    } else {
        value = std::clamp(value, 0.0f, limit);
    }
    return value;
}

} // namespace

const std::vector<std::string>& BuiltinSceneTextureIds() {
    static const std::vector<std::string> ids = {"uv_grid", "checker", "brick", "wood"};
    return ids;
}

const char* BuiltinSceneTextureName(const std::string& id) {
    if (id == "checker") {
        return "棋盘格";
    }
    if (id == "brick") {
        return "砖墙";
    }
    if (id == "wood") {
        return "木纹";
    }
    return "UV 网格";
}

SceneTexturePtr MakeBuiltinSceneTexture(const std::string& id) {
    const auto& cache = BuiltinCache();
    const auto found = cache.find(id);
    return found != cache.end() ? found->second : cache.at("uv_grid");
}

const char* BuiltinSceneTextureLabel(const SceneTexturePtr& texture) {
    return texture ? texture->name.c_str() : "UV 预览";
}

SceneTexturePtr MakeSceneTextureFromRGBA(std::string name, uint32_t width, uint32_t height,
                                         std::vector<uint8_t> rgba) {
    auto texture = std::make_shared<SceneTexture>();
    texture->name = std::move(name);
    texture->width = width;
    texture->height = height;
    texture->rgba = std::move(rgba);
    if (!texture->Valid()) {
        return nullptr;
    }
    return texture;
}

SceneTexturePtr LoadSceneTextureFile(const std::filesystem::path& path, std::string& error) {
    error.clear();
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
        error = "找不到贴图文件";
        return nullptr;
    }
    ComPtr<IWICImagingFactory> factory;
    if (!CreateWicFactory(factory)) {
        error = "无法初始化 Windows 图像解码组件";
        return nullptr;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnLoad, &decoder))) {
        error = "无法打开图片，支持 PNG / JPG / BMP / GIF / TIFF";
        return nullptr;
    }
    return DecodeWicFrame(factory.Get(), decoder.Get(),
                          platform::PathToUtf8(path.filename()), error);
}

bool EncodeSceneTexturePng(const SceneTexture& texture, std::vector<uint8_t>& png,
                           std::string& error) {
    error.clear();
    png.clear();
    if (!texture.Valid()) {
        error = "贴图数据无效";
        return false;
    }
    ComPtr<IWICImagingFactory> factory;
    if (!CreateWicFactory(factory)) {
        error = "无法初始化 Windows 图像编码组件";
        return false;
    }
    ComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) {
        error = "无法创建内存流";
        return false;
    }
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) {
        error = "无法初始化 PNG 编码器";
        return false;
    }
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr)) || !frame ||
        FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(texture.width, texture.height))) {
        error = "无法创建 PNG 图像帧";
        return false;
    }
    // WIC's PNG encoder consumes BGRA; swap R/B once while writing so the
    // decoded RGBA8 pixels stay pixel-identical to the source texture.
    std::vector<uint8_t> bgra(texture.rgba.size());
    for (size_t i = 0; i + 3 < texture.rgba.size(); i += 4) {
        bgra[i + 0] = texture.rgba[i + 2];
        bgra[i + 1] = texture.rgba[i + 1];
        bgra[i + 2] = texture.rgba[i + 0];
        bgra[i + 3] = texture.rgba[i + 3];
    }
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat32bppBGRA) {
        error = "PNG 像素格式不可用";
        return false;
    }
    if (FAILED(frame->WritePixels(texture.height, texture.width * 4u,
                                  static_cast<UINT>(bgra.size()), bgra.data())) ||
        FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
        error = "PNG 编码失败";
        return false;
    }
    HGLOBAL global = nullptr;
    if (FAILED(GetHGlobalFromStream(stream.Get(), &global)) || !global) {
        error = "无法读取编码后的 PNG 数据";
        return false;
    }
    const SIZE_T size = GlobalSize(global);
    const void* data = GlobalLock(global);
    if (!data || size == 0) {
        if (data) {
            GlobalUnlock(global);
        }
        error = "PNG 数据为空";
        return false;
    }
    png.assign(static_cast<const uint8_t*>(data),
               static_cast<const uint8_t*>(data) + size);
    GlobalUnlock(global);
    return true;
}

SceneTexturePtr DecodeSceneTexturePng(const uint8_t* data, size_t size, std::string& error) {
    error.clear();
    if (!data || size < 8) {
        error = "PNG 数据无效";
        return nullptr;
    }
    ComPtr<IWICImagingFactory> factory;
    if (!CreateWicFactory(factory)) {
        error = "无法初始化 Windows 图像解码组件";
        return nullptr;
    }
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(data, static_cast<UINT>(size)));
    if (!stream) {
        error = "无法创建 PNG 内存流";
        return nullptr;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr,
                                                WICDecodeMetadataCacheOnLoad, &decoder))) {
        error = "场景内嵌 PNG 解码失败";
        return nullptr;
    }
    return DecodeWicFrame(factory.Get(), decoder.Get(), "贴图", error);
}

std::string EncodeSceneTextureBase64(const SceneTexture& texture, std::string& error) {
    std::vector<uint8_t> png;
    if (!EncodeSceneTexturePng(texture, png, error)) {
        return {};
    }
    return Base64Encode(png.data(), png.size());
}

SceneTexturePtr DecodeSceneTextureBase64(const std::string& base64, const std::string& name,
                                         std::string& error) {
    const std::vector<uint8_t> png = Base64Decode(base64);
    if (png.empty()) {
        error = "内嵌贴图 Base64 无效";
        return nullptr;
    }
    SceneTexturePtr texture = DecodeSceneTexturePng(png.data(), png.size(), error);
    if (!texture) {
        return nullptr;
    }
    auto named = std::make_shared<SceneTexture>(*texture);
    named->name = name.empty() ? std::string("贴图") : name;
    return named;
}

Vec3 SampleSceneTexture(const SceneTexture& texture, float u, float v, bool repeat) {
    if (!texture.Valid()) {
        return {1.0f, 1.0f, 1.0f};
    }
    if (!std::isfinite(u) || !std::isfinite(v)) {
        return {0.0f, 0.0f, 0.0f};
    }
    const float width = static_cast<float>(texture.width);
    const float height = static_cast<float>(texture.height);
    const float px = WrapCoordinate(u * width - 0.5f, width, repeat);
    const float py = WrapCoordinate((1.0f - v) * height - 0.5f, height, repeat);
    const float floorX = std::floor(px);
    const float floorY = std::floor(py);
    const float tx = px - floorX;
    const float ty = py - floorY;
    const auto fetch = [&](int x, int y) -> Vec3 {
        if (repeat) {
            x = ((x % static_cast<int>(texture.width)) + static_cast<int>(texture.width)) %
                static_cast<int>(texture.width);
            y = ((y % static_cast<int>(texture.height)) + static_cast<int>(texture.height)) %
                static_cast<int>(texture.height);
        } else {
            x = std::clamp(x, 0, static_cast<int>(texture.width) - 1);
            y = std::clamp(y, 0, static_cast<int>(texture.height) - 1);
        }
        const size_t index = (static_cast<size_t>(y) * texture.width +
                              static_cast<size_t>(x)) * 4u;
        return {static_cast<float>(texture.rgba[index + 0]) / 255.0f,
                static_cast<float>(texture.rgba[index + 1]) / 255.0f,
                static_cast<float>(texture.rgba[index + 2]) / 255.0f};
    };
    const int x0 = static_cast<int>(floorX);
    const int y0 = static_cast<int>(floorY);
    const Vec3 c00 = fetch(x0, y0);
    const Vec3 c10 = fetch(x0 + 1, y0);
    const Vec3 c01 = fetch(x0, y0 + 1);
    const Vec3 c11 = fetch(x0 + 1, y0 + 1);
    const auto blend = [&](float a, float b, float c, float d) {
        return (a * (1.0f - tx) + b * tx) * (1.0f - ty) +
               (c * (1.0f - tx) + d * tx) * ty;
    };
    return {blend(c00.x, c10.x, c01.x, c11.x), blend(c00.y, c10.y, c01.y, c11.y),
            blend(c00.z, c10.z, c01.z, c11.z)};
}

Vec2 TransformMeshRendererUV(const SceneMeshRenderer& renderer, const Vec2& uv) {
    float x = (uv.x - 0.5f) * renderer.uvScale.x;
    float y = (uv.y - 0.5f) * renderer.uvScale.y;
    const float radians = renderer.uvRotation * kPi / 180.0f;
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    const float rotatedX = x * cosine - y * sine;
    const float rotatedY = x * sine + y * cosine;
    return {rotatedX + 0.5f + renderer.uvOffset.x, rotatedY + 0.5f + renderer.uvOffset.y};
}

bool ParseSceneTextureHexColor(const std::string& text, Vec3& color) {
    std::string value = text;
    if (!value.empty() && value[0] == '#') {
        value.erase(value.begin());
    }
    if (value.size() != 6) {
        return false;
    }
    unsigned int parsed = 0;
    for (char c : value) {
        parsed <<= 4;
        if (c >= '0' && c <= '9') {
            parsed |= static_cast<unsigned int>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            parsed |= static_cast<unsigned int>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            parsed |= static_cast<unsigned int>(c - 'A' + 10);
        } else {
            return false;
        }
    }
    color = {static_cast<float>((parsed >> 16) & 0xFFu) / 255.0f,
             static_cast<float>((parsed >> 8) & 0xFFu) / 255.0f,
             static_cast<float>(parsed & 0xFFu) / 255.0f};
    return true;
}

} // namespace intro
