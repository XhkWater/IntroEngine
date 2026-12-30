#include "render/ui_widgets.h"

#include "core/log.h"
#include "core/platform.h"
#include "render/draw.h"
#include "render/font.h"
#include "scene/scene_texture.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <unordered_map>
#include <vector>

namespace intro {
namespace {

float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Sub3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale3(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
Vec3 Add3(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

Vec3 TransformPoint(const Mat4& m, const Vec3& p) {
    return {m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
            m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
            m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
}

float UiFloat(const SceneUiElement& ui) { return ui.type == SceneUiWidgetType::Slider ? ui.value : 0.0f; }

Color ApplyOpacity(Color c, float opacity) {
    c.a = static_cast<uint8_t>(std::lround(static_cast<float>(c.a) * opacity));
    return c;
}

std::filesystem::path ResolveUiAsset(const std::filesystem::path& projectRoot,
                                     const std::string& stored) {
    if (stored.empty()) {
        return {};
    }
    std::filesystem::path path = platform::PathFromUtf8(stored);
    if (path.is_relative() && !projectRoot.empty()) {
        path = projectRoot / path;
    }
    return path.lexically_normal();
}

struct FontEntry {
    std::vector<unsigned char> data;
    stbtt_fontinfo info{};
    bool valid = false;
};

class UiFontStore {
public:
    const FontEntry* Get(const std::string& path) {
        auto it = fonts_.find(path);
        if (it != fonts_.end()) {
            return it->second.valid ? &it->second : nullptr;
        }
        FontEntry entry;
        std::ifstream stream(platform::PathFromUtf8(path), std::ios::binary | std::ios::ate);
        if (stream) {
            const std::streamsize size = stream.tellg();
            if (size > 0) {
                stream.seekg(0, std::ios::beg);
                entry.data.resize(static_cast<size_t>(size));
                if (stream.read(reinterpret_cast<char*>(entry.data.data()), size)) {
                    int offset = stbtt_GetFontOffsetForIndex(entry.data.data(), 0);
                    if (offset < 0) offset = 0;
                    entry.valid = stbtt_InitFont(&entry.info, entry.data.data(), offset) != 0;
                }
            }
        }
        auto [inserted, ok] = fonts_.emplace(path, std::move(entry));
        (void)ok;
        return inserted->second.valid ? &inserted->second : nullptr;
    }

private:
    std::unordered_map<std::string, FontEntry> fonts_;
};

UiFontStore& GlobalFonts() {
    static UiFontStore store;
    return store;
}

struct Framebuffer {
    int w = 0;
    int h = 0;
    std::vector<Color> pixels;
};

float RoundedDistance(float px, float py, float x, float y, float w, float h, float radius) {
    const float hx = w * 0.5f;
    const float hy = h * 0.5f;
    const float r = std::min({radius, hx, hy});
    const float qx = std::fabs(px - (x + hx)) - hx + r;
    const float qy = std::fabs(py - (y + hy)) - hy + r;
    return std::min(std::max(qx, qy), 0.0f) +
           std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) +
                     std::max(qy, 0.0f) * std::max(qy, 0.0f)) -
           r;
}

void BlendPixel(Framebuffer& fb, int x, int y, Color color) {
    if (x < 0 || y < 0 || x >= fb.w || y >= fb.h || color.a == 0) {
        return;
    }
    Color& dst = fb.pixels[static_cast<size_t>(y) * fb.w + x];
    const float sa = static_cast<float>(color.a) / 255.0f;
    const float da = static_cast<float>(dst.a) / 255.0f;
    const float outA = sa + da * (1.0f - sa);
    if (outA <= 0.0001f) {
        dst = {0, 0, 0, 0};
        return;
    }
    const auto channel = [&](uint8_t src, uint8_t d) {
        const float value = (static_cast<float>(src) * sa + static_cast<float>(d) * da * (1.0f - sa)) / outA;
        return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(value)), 0, 255));
    };
    dst = {channel(color.r, dst.r), channel(color.g, dst.g), channel(color.b, dst.b),
           static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255))};
}

void FillRounded(Framebuffer& fb, float x, float y, float w, float h, float radius, Color color) {
    if (w <= 0.0f || h <= 0.0f || color.a == 0) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(x - 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(y - 1.0f)));
    const int x1 = std::min(fb.w - 1, static_cast<int>(std::ceil(x + w + 1.0f)));
    const int y1 = std::min(fb.h - 1, static_cast<int>(std::ceil(y + h + 1.0f)));
    for (int py = y0; py <= y1; ++py) {
        for (int px = x0; px <= x1; ++px) {
            const float d = RoundedDistance(px + 0.5f, py + 0.5f, x, y, w, h, radius);
            const float coverage = std::clamp(0.5f - d, 0.0f, 1.0f);
            if (coverage > 0.001f) {
                Color c = color;
                c.a = static_cast<uint8_t>(std::lround(static_cast<float>(color.a) * coverage));
                BlendPixel(fb, px, py, c);
            }
        }
    }
}

void StrokeRounded(Framebuffer& fb, float x, float y, float w, float h, float radius,
                   float thickness, Color color) {
    if (w <= 0.0f || h <= 0.0f || thickness <= 0.0f || color.a == 0) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(x - thickness - 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(y - thickness - 1.0f)));
    const int x1 = std::min(fb.w - 1, static_cast<int>(std::ceil(x + w + thickness + 1.0f)));
    const int y1 = std::min(fb.h - 1, static_cast<int>(std::ceil(y + h + thickness + 1.0f)));
    const float half = thickness * 0.5f;
    for (int py = y0; py <= y1; ++py) {
        for (int px = x0; px <= x1; ++px) {
            const float d = std::fabs(RoundedDistance(px + 0.5f, py + 0.5f, x, y, w, h, radius));
            const float coverage = std::clamp(half + 0.5f - d, 0.0f, 1.0f);
            if (coverage > 0.001f) {
                Color c = color;
                c.a = static_cast<uint8_t>(std::lround(static_cast<float>(color.a) * coverage));
                BlendPixel(fb, px, py, c);
            }
        }
    }
}

void FillCircle(Framebuffer& fb, float cx, float cy, float radius, Color color) {
    if (radius <= 0.0f || color.a == 0) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - radius - 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - radius - 1.0f)));
    const int x1 = std::min(fb.w - 1, static_cast<int>(std::ceil(cx + radius + 1.0f)));
    const int y1 = std::min(fb.h - 1, static_cast<int>(std::ceil(cy + radius + 1.0f)));
    for (int py = y0; py <= y1; ++py) {
        for (int px = x0; px <= x1; ++px) {
            const float dx = px + 0.5f - cx;
            const float dy = py + 0.5f - cy;
            const float d = std::sqrt(dx * dx + dy * dy) - radius;
            const float coverage = std::clamp(0.5f - d, 0.0f, 1.0f);
            if (coverage > 0.001f) {
                Color c = color;
                c.a = static_cast<uint8_t>(std::lround(static_cast<float>(color.a) * coverage));
                BlendPixel(fb, px, py, c);
            }
        }
    }
}

void DrawSegment(Framebuffer& fb, float ax, float ay, float bx, float by, float thickness,
                 Color color) {
    if (thickness <= 0.0f || color.a == 0) return;
    const float half = thickness * 0.5f;
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, bx) - half - 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, by) - half - 1.0f)));
    const int x1 = std::min(fb.w - 1, static_cast<int>(std::ceil(std::max(ax, bx) + half + 1.0f)));
    const int y1 = std::min(fb.h - 1, static_cast<int>(std::ceil(std::max(ay, by) + half + 1.0f)));
    const float dx = bx - ax;
    const float dy = by - ay;
    const float lengthSq = dx * dx + dy * dy;
    for (int py = y0; py <= y1; ++py) {
        for (int px = x0; px <= x1; ++px) {
            const float qx = px + 0.5f - ax;
            const float qy = py + 0.5f - ay;
            const float t = lengthSq > 0.0001f
                                ? std::clamp((qx * dx + qy * dy) / lengthSq, 0.0f, 1.0f)
                                : 0.0f;
            const float ex = qx - dx * t;
            const float ey = qy - dy * t;
            const float coverage = std::clamp(half + 0.5f - std::sqrt(ex * ex + ey * ey), 0.0f, 1.0f);
            if (coverage > 0.001f) {
                Color c = color;
                c.a = static_cast<uint8_t>(std::lround(static_cast<float>(color.a) * coverage));
                BlendPixel(fb, px, py, c);
            }
        }
    }
}

std::vector<uint32_t> DecodeCodepoints(const std::string& text) {
    std::vector<uint32_t> result;
    size_t index = 0;
    while (index < text.size()) {
        const uint32_t cp = Utf8Decode(text, index);
        if (cp != 0) result.push_back(cp);
    }
    return result;
}

const FontEntry* PickGlyphFont(const FontEntry* preferred, const FontEntry* fallback, uint32_t cp) {
    if (preferred != nullptr && stbtt_FindGlyphIndex(&preferred->info, static_cast<int>(cp)) != 0) {
        return preferred;
    }
    if (fallback != nullptr && stbtt_FindGlyphIndex(&fallback->info, static_cast<int>(cp)) != 0) {
        return fallback;
    }
    return preferred != nullptr ? preferred : fallback;
}

float GlyphAdvance(const FontEntry* font, float pixelSize, uint32_t cp) {
    if (font == nullptr) return 0.0f;
    const float scale = stbtt_ScaleForPixelHeight(&font->info, pixelSize);
    int advance = 0;
    int bearing = 0;
    stbtt_GetCodepointHMetrics(&font->info, static_cast<int>(cp), &advance, &bearing);
    return static_cast<float>(advance) * scale;
}

float MeasureUiText(const std::vector<uint32_t>& cps, const FontEntry* preferred,
                    const FontEntry* fallback, float pixelSize) {
    float width = 0.0f;
    int previous = 0;
    const FontEntry* previousFont = nullptr;
    for (uint32_t cp : cps) {
        const FontEntry* font = PickGlyphFont(preferred, fallback, cp);
        if (font == nullptr) continue;
        if (previousFont == font && previous != 0) {
            const float scale = stbtt_ScaleForPixelHeight(&font->info, pixelSize);
            width += static_cast<float>(stbtt_GetCodepointKernAdvance(
                         &font->info, previous, static_cast<int>(cp))) * scale;
        }
        width += GlyphAdvance(font, pixelSize, cp);
        previous = static_cast<int>(cp);
        previousFont = font;
    }
    return width;
}

float FontAscent(const FontEntry* font, float pixelSize) {
    if (font == nullptr) return pixelSize * 0.8f;
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&font->info, &ascent, &descent, &gap);
    return static_cast<float>(ascent) * stbtt_ScaleForPixelHeight(&font->info, pixelSize);
}

float DrawUiText(Framebuffer& fb, FontAtlas& fonts, const std::filesystem::path& projectRoot,
                 const std::string& fontFile, const std::string& text, float x, float baseline,
                 float pixelSize, Color color, float maxWidth, bool ellipsis) {
    const FontEntry* fallback = GlobalFonts().Get(fonts.RegularFontPath());
    const FontEntry* preferred = fallback;
    if (!fontFile.empty()) {
        const std::filesystem::path resolved = ResolveUiAsset(projectRoot, fontFile);
        std::error_code ec;
        if (!resolved.empty() && std::filesystem::is_regular_file(resolved, ec)) {
            if (const FontEntry* custom = GlobalFonts().Get(platform::PathToUtf8(resolved))) {
                preferred = custom;
            }
        }
    }
    std::vector<uint32_t> cps = DecodeCodepoints(text);
    if (cps.empty() || pixelSize < 1.0f) return 0.0f;
    if (maxWidth > 0.0f && ellipsis &&
        MeasureUiText(cps, preferred, fallback, pixelSize) > maxWidth) {
        const std::vector<uint32_t> dots = DecodeCodepoints("…");
        const float dotsWidth = MeasureUiText(dots, preferred, fallback, pixelSize);
        while (cps.size() > 1 &&
               MeasureUiText(cps, preferred, fallback, pixelSize) + dotsWidth > maxWidth) {
            cps.pop_back();
        }
        cps.insert(cps.end(), dots.begin(), dots.end());
    }
    float pen = x;
    int previous = 0;
    const FontEntry* previousFont = nullptr;
    const int drawX = static_cast<int>(std::floor(x));
    for (uint32_t cp : cps) {
        const FontEntry* font = PickGlyphFont(preferred, fallback, cp);
        if (font == nullptr) continue;
        const float scale = stbtt_ScaleForPixelHeight(&font->info, pixelSize);
        if (previousFont == font && previous != 0) {
            pen += static_cast<float>(stbtt_GetCodepointKernAdvance(
                       &font->info, previous, static_cast<int>(cp))) * scale;
        }
        int advance = 0, bearing = 0;
        stbtt_GetCodepointHMetrics(&font->info, static_cast<int>(cp), &advance, &bearing);
        const float advancePx = static_cast<float>(advance) * scale;
        if (pen - drawX > maxWidth + advancePx) {
            break;
        }
        if (cp != ' ' && cp != '\t' && cp != 0xA0) {
            int gw = 0, gh = 0, gx = 0, gy = 0;
            unsigned char* bitmap = stbtt_GetCodepointBitmap(
                &font->info, scale, scale, static_cast<int>(cp), &gw, &gh, &gx, &gy);
            if (bitmap != nullptr) {
                const int originX = static_cast<int>(std::lround(pen)) + gx;
                const int originY = static_cast<int>(std::lround(baseline)) + gy;
                for (int gyi = 0; gyi < gh; ++gyi) {
                    for (int gxi = 0; gxi < gw; ++gxi) {
                        if (originX + gxi < drawX || originX + gxi >= drawX + static_cast<int>(maxWidth + 1.0f)) {
                            continue;
                        }
                        const unsigned char alpha = bitmap[static_cast<size_t>(gyi) * gw + gxi];
                        if (alpha == 0) continue;
                        Color c = color;
                        c.a = static_cast<uint8_t>(std::lround(static_cast<float>(color.a) *
                                                               (static_cast<float>(alpha) / 255.0f)));
                        BlendPixel(fb, originX + gxi, originY + gyi, c);
                    }
                }
                stbtt_FreeBitmap(bitmap, nullptr);
            }
        }
        pen += advancePx;
        previous = static_cast<int>(cp);
        previousFont = font;
    }
    return pen - x;
}

struct ImageEntry {
    bool attempted = false;
    int width = 0;
    int height = 0;
    std::vector<Color> pixels;
};

std::unordered_map<std::string, ImageEntry>& ImageCache() {
    static std::unordered_map<std::string, ImageEntry> cache;
    return cache;
}

const ImageEntry* LoadUiImage(const std::filesystem::path& projectRoot, const std::string& stored) {
    if (stored.empty()) return nullptr;
    const std::filesystem::path resolved = ResolveUiAsset(projectRoot, stored);
    const std::string key = platform::PathToUtf8(resolved);
    auto& cache = ImageCache();
    auto it = cache.find(key);
    if (it == cache.end()) {
        ImageEntry entry;
        entry.attempted = true;
        std::error_code ec;
        if (std::filesystem::is_regular_file(resolved, ec)) {
            std::string error;
            SceneTexturePtr texture = LoadSceneTextureFile(resolved, error);
            if (texture && texture->Valid()) {
                entry.width = static_cast<int>(texture->width);
                entry.height = static_cast<int>(texture->height);
                const size_t count = static_cast<size_t>(entry.width) *
                                     static_cast<size_t>(entry.height);
                entry.pixels.resize(count);
                for (size_t i = 0; i < count; ++i) {
                    entry.pixels[i] = {texture->rgba[i * 4 + 0], texture->rgba[i * 4 + 1],
                                       texture->rgba[i * 4 + 2], texture->rgba[i * 4 + 3]};
                }
            }
        }
        it = cache.emplace(key, std::move(entry)).first;
    }
    return it->second.width > 0 ? &it->second : nullptr;
}

void BlitImage(Framebuffer& fb, float x, float y, float w, float h, const ImageEntry& image,
               float opacity) {
    if (w <= 0.0f || h <= 0.0f || image.width <= 0 || image.height <= 0) return;
    const float scale = std::min(w / image.width, h / image.height);
    const float dw = image.width * scale;
    const float dh = image.height * scale;
    const float dx = x + (w - dw) * 0.5f;
    const float dy = y + (h - dh) * 0.5f;
    const int x0 = std::max(0, static_cast<int>(std::floor(dx)));
    const int y0 = std::max(0, static_cast<int>(std::floor(dy)));
    const int x1 = std::min(fb.w - 1, static_cast<int>(std::ceil(dx + dw)));
    const int y1 = std::min(fb.h - 1, static_cast<int>(std::ceil(dy + dh)));
    for (int py = y0; py <= y1; ++py) {
        const float v = (py + 0.5f - dy) / dh;
        if (v < 0.0f || v >= 1.0f) continue;
        const int sy = std::clamp(static_cast<int>(v * image.height), 0, image.height - 1);
        for (int px = x0; px <= x1; ++px) {
            const float u = (px + 0.5f - dx) / dw;
            if (u < 0.0f || u >= 1.0f) continue;
            const int sx = std::clamp(static_cast<int>(u * image.width), 0, image.width - 1);
            Color c = image.pixels[static_cast<size_t>(sy) * image.width + sx];
            c.a = static_cast<uint8_t>(std::lround(static_cast<float>(c.a) * opacity));
            BlendPixel(fb, px, py, c);
        }
    }
}

struct DrawFlags {
    bool hovered = false;
    bool pressed = false;
    bool focused = false;
    bool dragging = false;
    bool caret = false;
    // Live InputField editing state (only valid while focused). The indices
    // are byte offsets into the widget's original inputText; -1 means "end".
    bool editing = false;
    int caretIndex = -1;
    int anchorIndex = -1;
};

std::string PasswordText(const std::string& text) {
    std::string result;
    size_t index = 0;
    while (index < text.size()) {
        const uint32_t cp = Utf8Decode(text, index);
        if (cp == '\n') {
            result.push_back('\n');
        } else {
            result += "•";
        }
    }
    return result;
}

std::string TickInputText(const SceneUiElement& ui) {
    return ui.password ? PasswordText(ui.inputText) : ui.inputText;
}

// Maps a byte offset in the original inputText to the matching byte offset in
// the displayed text. Password mode replaces every non-newline codepoint with
// the 3-byte bullet '•', so offsets are not interchangeable.
size_t InputDisplayOffset(const std::string& original, bool password, int originalOffset) {
    const size_t target =
        originalOffset < 0
            ? original.size()
            : std::min(static_cast<size_t>(originalOffset), original.size());
    if (!password) {
        size_t offset = target;
        while (offset > 0 && offset < original.size() &&
               (static_cast<unsigned char>(original[offset]) & 0xC0) == 0x80) {
            --offset;
        }
        return offset;
    }
    size_t index = 0;
    size_t shown = 0;
    while (index < original.size()) {
        size_t next = index;
        const uint32_t cp = Utf8Decode(original, next);
        if (index >= target || next > target) break;
        shown += cp == '\n' ? 1u : 3u;
        index = next;
    }
    return shown;
}

// Inverse of InputDisplayOffset: displayed byte offset -> original byte offset.
size_t InputOriginalOffset(const std::string& original, bool password, size_t shownOffset) {
    if (!password) {
        return std::min(shownOffset, original.size());
    }
    size_t index = 0;
    size_t shown = 0;
    while (index < original.size()) {
        size_t next = index;
        const uint32_t cp = Utf8Decode(original, next);
        const size_t length = cp == '\n' ? 1u : 3u;
        if (shown + length > shownOffset) break;
        shown += length;
        index = next;
    }
    return index;
}

void BuildCheckbox(Framebuffer& fb, const SceneUiElement& ui, FontAtlas& fonts,
                   const std::filesystem::path& projectRoot, float S, const DrawFlags& flags) {
    const float w = static_cast<float>(fb.w);
    const float h = static_cast<float>(fb.h);
    const float pad = std::min(ui.padding * S, h * 0.3f);
    if ((flags.hovered || flags.pressed) && ui.accentColor.a > 0) {
        FillRounded(fb, 0.0f, 0.0f, w, h, ui.cornerRadius * S,
                    WithAlpha(ui.accentColor, flags.pressed ? 42 : 24));
    }
    const float box = std::min(h - pad * 2.0f, w * 0.16f);
    const float bx = pad;
    const float by = (h - box) * 0.5f;
    const float radius = std::min(box * 0.24f, ui.cornerRadius * S * 0.8f);
    if (ui.checked) {
        FillRounded(fb, bx, by, box, box, radius, ui.accentColor);
        DrawSegment(fb, bx + box * 0.22f, by + box * 0.52f, bx + box * 0.42f, by + box * 0.72f,
                    std::max(1.5f, box * 0.10f), Color{12, 20, 34, 255});
        DrawSegment(fb, bx + box * 0.42f, by + box * 0.72f, bx + box * 0.80f, by + box * 0.28f,
                    std::max(1.5f, box * 0.10f), Color{12, 20, 34, 255});
    } else {
        FillRounded(fb, bx, by, box, box, radius, WithAlpha(ui.backgroundColor, 190));
        StrokeRounded(fb, bx, by, box, box, radius, std::max(1.0f, box * 0.065f),
                      flags.hovered ? ui.accentColor : WithAlpha(ui.textColor, 150));
    }
    const float textX = bx + box + pad * 0.75f;
    const float maxWidth = std::max(0.0f, w - textX - pad);
    const float pixel = ui.fontSize * S;
    const float baseline = (h - pixel) * 0.5f + FontAscent(
        GlobalFonts().Get(fonts.RegularFontPath()), pixel) + 1.0f;
    DrawUiText(fb, fonts, projectRoot, ui.fontFile, ui.text, textX, baseline, pixel,
               ui.textColor, maxWidth, true);
}

void ResolveFontPair(FontAtlas& fonts, const std::filesystem::path& projectRoot,
                     const std::string& fontFile, const FontEntry*& preferred,
                     const FontEntry*& fallback) {
    fallback = GlobalFonts().Get(fonts.RegularFontPath());
    preferred = fallback;
    if (fontFile.empty()) return;
    const std::filesystem::path resolved = ResolveUiAsset(projectRoot, fontFile);
    std::error_code ec;
    if (!resolved.empty() && std::filesystem::is_regular_file(resolved, ec)) {
        if (const FontEntry* custom = GlobalFonts().Get(platform::PathToUtf8(resolved))) {
            preferred = custom;
        }
    }
}

void BuildSlider(Framebuffer& fb, const SceneUiElement& ui, FontAtlas& fonts,
                 const std::filesystem::path& projectRoot, float S, const DrawFlags& flags) {
    const float w = static_cast<float>(fb.w);
    const float h = static_cast<float>(fb.h);
    const float padX = std::min(ui.padding * S, w * 0.25f);
    const float trackH = std::max(4.0f, h * 0.115f);
    const float knob = std::max(trackH * 1.7f, h * 0.21f);
    const float left = padX + knob * 0.5f;
    const float right = w - padX - knob * 0.5f;
    const float trackY = h * 0.69f;
    const float ratio = std::clamp((ui.value - ui.minValue) / (ui.maxValue - ui.minValue), 0.0f, 1.0f);
    FillRounded(fb, left, trackY - trackH * 0.5f, right - left, trackH, trackH * 0.5f,
                WithAlpha(ui.textColor, 48));
    const float fillRight = left + (right - left) * ratio;
    if (fillRight > left + 0.5f) {
        FillRounded(fb, left, trackY - trackH * 0.5f, fillRight - left, trackH, trackH * 0.5f,
                    ui.accentColor);
    }
    const Color knobColor = flags.dragging ? Mix(ui.accentColor, Color{255, 255, 255, 255}, 0.28f)
                                           : ui.accentColor;
    FillCircle(fb, fillRight, trackY, flags.hovered || flags.dragging ? knob * 0.62f : knob * 0.54f,
               knobColor);
    if (ui.showValue && ui.fontSize * S >= 7.0f) {
        char buffer[64]{};
        std::snprintf(buffer, sizeof(buffer), "%.2f", static_cast<double>(ui.value));
        const float pixel = ui.fontSize * S;
        const FontEntry* preferred = nullptr;
        const FontEntry* fallback = nullptr;
        ResolveFontPair(fonts, projectRoot, ui.fontFile, preferred, fallback);
        const float ascent = FontAscent(preferred != nullptr ? preferred : fallback, pixel);
        // Value chip at the top-right; the left side stays empty so the track
        // remains the dominant affordance.
        const std::string valueText(buffer);
        const std::vector<uint32_t> cps = DecodeCodepoints(valueText);
        const float measured = MeasureUiText(cps, preferred, fallback, pixel);
        const float maxWidth = std::max(0.0f, w - padX * 2.0f);
        const float valueX = std::max(padX, w - padX - std::min(measured, maxWidth));
        DrawUiText(fb, fonts, projectRoot, ui.fontFile, valueText,
                   valueX, std::min(padX * 0.4f, h * 0.12f) + ascent,
                   pixel, ui.textColor, maxWidth, measured > maxWidth);
    }
}

void BuildButton(Framebuffer& fb, const SceneUiElement& ui, FontAtlas& fonts,
                 const std::filesystem::path& projectRoot, float S, const DrawFlags& flags) {
    const float w = static_cast<float>(fb.w);
    const float h = static_cast<float>(fb.h);
    const float radius = std::min(ui.cornerRadius * S, std::min(w, h) * 0.5f);
    Color background = flags.pressed ? ui.pressedColor : (flags.hovered ? ui.hoverColor : ui.backgroundColor);
    FillRounded(fb, 0.0f, 0.0f, w, h, radius, background);
    if (flags.hovered) {
        StrokeRounded(fb, 0.75f, 0.75f, w - 1.5f, h - 1.5f, std::max(0.0f, radius - 0.75f),
                      1.5f, Color{255, 255, 255, 54});
    }
    const float pixel = ui.fontSize * S;
    const float pad = ui.padding * S;
    const float maxWidth = std::max(0.0f, w - pad * 2.0f);
    const FontEntry* preferred = nullptr;
    const FontEntry* fallback = nullptr;
    ResolveFontPair(fonts, projectRoot, ui.fontFile, preferred, fallback);
    const std::vector<uint32_t> cps = DecodeCodepoints(ui.text);
    const float textWidth = MeasureUiText(cps, preferred, fallback, pixel);
    const float x = std::max(pad, (w - textWidth) * 0.5f);
    const float baseline = (h - pixel) * 0.5f + FontAscent(preferred != nullptr ? preferred : fallback, pixel);
    DrawUiText(fb, fonts, projectRoot, ui.fontFile, ui.text, x, baseline, pixel, ui.textColor,
               maxWidth, true);
}

void BuildTextWidget(Framebuffer& fb, const SceneUiElement& ui, FontAtlas& fonts,
                     const std::filesystem::path& projectRoot, float S, const DrawFlags& flags) {
    (void)flags;
    const float w = static_cast<float>(fb.w);
    const float h = static_cast<float>(fb.h);
    if (ui.backgroundColor.a > 0) {
        FillRounded(fb, 0.0f, 0.0f, w, h, ui.cornerRadius * S, ui.backgroundColor);
    }
    const float pad = ui.padding * S;
    const float pixel = ui.fontSize * S;
    const float maxWidth = std::max(1.0f, w - pad * 2.0f);
    const FontEntry* preferred = nullptr;
    const FontEntry* fallback = nullptr;
    ResolveFontPair(fonts, projectRoot, ui.fontFile, preferred, fallback);
    const auto encode = [](const std::vector<uint32_t>& cps) {
        std::string out;
        for (uint32_t cp : cps) out += Utf8Encode(cp);
        return out;
    };
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= ui.text.size()) {
        const size_t newline = ui.text.find('\n', start);
        const std::string paragraph =
            ui.text.substr(start, newline == std::string::npos ? std::string::npos
                                                               : newline - start);
        std::vector<uint32_t> current;
        for (uint32_t cp : DecodeCodepoints(paragraph)) {
            current.push_back(cp);
            if (current.size() > 1 &&
                MeasureUiText(current, preferred, fallback, pixel) > maxWidth) {
                current.pop_back();
                lines.push_back(encode(current));
                current.clear();
                current.push_back(cp);
            }
        }
        lines.push_back(encode(current));
        if (newline == std::string::npos) break;
        start = newline + 1;
    }
    const float ascent = FontAscent(preferred != nullptr ? preferred : fallback, pixel);
    const float lineHeight = pixel * 1.24f;
    const int visibleLines = std::max(1, static_cast<int>((h - pad * 2.0f) / lineHeight));
    bool clipped = false;
    if (static_cast<int>(lines.size()) > visibleLines) {
        lines.resize(static_cast<size_t>(visibleLines));
        clipped = true;
    }
    if (clipped && !lines.empty()) {
        std::vector<uint32_t> tail = DecodeCodepoints(lines.back());
        tail.push_back(0x2026u);
        while (tail.size() > 1 &&
               MeasureUiText(tail, preferred, fallback, pixel) > maxWidth) {
            tail.erase(tail.end() - 2);
        }
        lines.back() = encode(tail);
    }
    // Text is laid out top-left inside its draggable box; overflowing lines
    // are clipped and end with an ellipsis.
    float baseline = pad + ascent;
    for (const std::string& line : lines) {
        DrawUiText(fb, fonts, projectRoot, ui.fontFile, line, pad, baseline, pixel, ui.textColor,
                   maxWidth, true);
        baseline += lineHeight;
    }
}

void BuildInput(Framebuffer& fb, const SceneUiElement& ui, FontAtlas& fonts,
                const std::filesystem::path& projectRoot, float S, const DrawFlags& flags) {
    const float w = static_cast<float>(fb.w);
    const float h = static_cast<float>(fb.h);
    const float radius = std::min(ui.cornerRadius * S, std::min(w, h) * 0.5f);
    FillRounded(fb, 0.0f, 0.0f, w, h, radius, ui.backgroundColor);
    const Color border = flags.focused ? ui.accentColor
                                       : (flags.hovered ? WithAlpha(ui.accentColor, 190)
                                                        : WithAlpha(ui.textColor, 64));
    StrokeRounded(fb, 1.0f, 1.0f, w - 2.0f, h - 2.0f, std::max(0.0f, radius - 1.0f),
                  flags.focused ? std::max(2.0f, 2.0f * S) : std::max(1.0f, 1.25f * S), border);
    const float pad = std::min(ui.padding * S, w * 0.25f);
    const float pixel = ui.fontSize * S;
    const FontEntry* preferred = nullptr;
    const FontEntry* fallback = nullptr;
    ResolveFontPair(fonts, projectRoot, ui.fontFile, preferred, fallback);
    const FontEntry* measureFont = preferred != nullptr ? preferred : fallback;
    const float ascent = FontAscent(measureFont, pixel);
    const std::string shown = TickInputText(ui);
    const bool empty = shown.empty();
    const float textWidth = std::max(0.0f, w - pad * 2.0f - 3.0f * S);
    const float lineHeight = pixel * 1.25f;
    const float topBaseline = pad + ascent;
    const float centerBaseline = (h - pixel) * 0.5f + ascent;
    const auto measure = [&](const std::string& text) {
        return MeasureUiText(DecodeCodepoints(text), preferred, fallback, pixel);
    };

    // Split the displayed text into logical lines. The layout is shared by
    // drawing and hit testing (InputCaretPosition mirrors this mapping).
    std::vector<std::pair<size_t, size_t>> lines;
    size_t lineBegin = 0;
    while (true) {
        const size_t newline = shown.find('\n', lineBegin);
        const size_t lineEnd = newline == std::string::npos ? shown.size() : newline;
        lines.emplace_back(lineBegin, lineEnd);
        if (newline == std::string::npos) break;
        lineBegin = newline + 1;
    }
    const int maxLines = ui.multiline
                             ? std::max(1, static_cast<int>((h - pad * 2.0f) / lineHeight))
                             : 1;
    const int firstLine = std::max(0, static_cast<int>(lines.size()) - maxLines);
    const auto lineOfOffset = [&](size_t offset) -> size_t {
        for (size_t i = 0; i < lines.size(); ++i) {
            if (offset <= lines[i].second) return i;
        }
        return lines.empty() ? 0 : lines.size() - 1;
    };
    // Caret / selection live in the original inputText; translate them into
    // displayed byte offsets (password bullets have a different byte length).
    const bool editing = flags.focused && flags.editing;
    const size_t caretShown = editing ? std::min(InputDisplayOffset(ui.inputText, ui.password,
                                                                    flags.caretIndex),
                                                 shown.size())
                                      : shown.size();
    const size_t anchorShown = editing ? std::min(InputDisplayOffset(ui.inputText, ui.password,
                                                                     flags.anchorIndex),
                                                  shown.size())
                                       : shown.size();
    const size_t caretLine = lineOfOffset(caretShown);
    const size_t caretLineStart = lines[caretLine].first;
    const size_t caretLineEnd = lines[caretLine].second;
    const float caretXInLine =
        measure(shown.substr(caretLineStart,
                             std::min(caretShown, caretLineEnd) - caretLineStart));
    const float caretLineWidth =
        measure(shown.substr(caretLineStart, caretLineEnd - caretLineStart));
    // Single-line editing scrolls horizontally so the caret stays visible.
    // Multiline fields keep the left edge fixed and clip overflowing lines.
    float scrollX = 0.0f;
    if (flags.focused && !ui.multiline && caretXInLine > textWidth) {
        scrollX = std::min(caretXInLine - textWidth, std::max(0.0f, caretLineWidth - textWidth));
    }
    const auto baselineForLine = [&](size_t line) -> float {
        if (!ui.multiline) return centerBaseline;
        return topBaseline +
               static_cast<float>(line - static_cast<size_t>(firstLine)) * lineHeight;
    };
    const auto lineTopForLine = [&](size_t line) -> float {
        return baselineForLine(line) - ascent;
    };

    if (empty) {
        if (!ui.placeholder.empty()) {
            DrawUiText(fb, fonts, projectRoot, ui.fontFile, ui.placeholder, pad,
                       ui.multiline ? topBaseline : centerBaseline, pixel,
                       WithAlpha(ui.textColor, 130), textWidth, true);
        }
    } else {
        // Selection highlight first so the glyphs stay readable on top of it.
        if (editing && caretShown != anchorShown) {
            const size_t selStart = std::min(caretShown, anchorShown);
            const size_t selEnd = std::max(caretShown, anchorShown);
            const size_t lastLine =
                std::min(lines.size(), static_cast<size_t>(firstLine + maxLines));
            for (size_t i = static_cast<size_t>(firstLine); i < lastLine; ++i) {
                const size_t overlapStart = std::max(selStart, lines[i].first);
                const size_t overlapEnd = std::min(selEnd, lines[i].second);
                if (overlapEnd <= overlapStart) continue;
                float x0 = pad - scrollX +
                           measure(shown.substr(lines[i].first, overlapStart - lines[i].first));
                float x1 = pad - scrollX +
                           measure(shown.substr(lines[i].first, overlapEnd - lines[i].first));
                x0 = std::clamp(x0, pad, pad + textWidth);
                x1 = std::clamp(x1, pad, pad + textWidth);
                if (x1 > x0) {
                    FillRounded(fb, x0, lineTopForLine(i) + 1.0f, x1 - x0,
                                pixel * 1.08f, 0.0f, WithAlpha(ui.accentColor, 96));
                }
            }
        }
        const size_t lastLine =
            std::min(lines.size(), static_cast<size_t>(firstLine + maxLines));
        for (size_t i = static_cast<size_t>(firstLine); i < lastLine; ++i) {
            const std::string lineText = shown.substr(lines[i].first, lines[i].second - lines[i].first);
            DrawUiText(fb, fonts, projectRoot, ui.fontFile, lineText, pad - scrollX,
                       baselineForLine(i), pixel, ui.textColor, textWidth + scrollX,
                       !ui.multiline && !flags.focused);
        }
    }
    if (flags.focused && flags.caret) {
        const size_t lastLine =
            std::min(lines.size(), static_cast<size_t>(firstLine + maxLines));
        if (caretLine >= static_cast<size_t>(firstLine) &&
            caretLine < lastLine) {
            const float caretX = pad - scrollX + std::min(caretXInLine, textWidth);
            const float caretTop = lineTopForLine(caretLine);
            FillRounded(fb, caretX, caretTop, std::max(1.5f, 2.0f * S),
                        std::max(pixel * 1.05f, 2.0f), 0.0f, ui.textColor);
        }
    }
}

void BuildImageWidget(Framebuffer& fb, const SceneUiElement& ui, FontAtlas& fonts,
                      const std::filesystem::path& projectRoot, float S, const DrawFlags& flags) {
    (void)flags;
    const float w = static_cast<float>(fb.w);
    const float h = static_cast<float>(fb.h);
    if (ui.backgroundColor.a > 0) {
        FillRounded(fb, 0.0f, 0.0f, w, h, ui.cornerRadius * S, ui.backgroundColor);
    }
    const float pad = ui.padding * S;
    const ImageEntry* image = LoadUiImage(projectRoot, ui.imageFile);
    if (image != nullptr) {
        BlitImage(fb, pad, pad, std::max(0.0f, w - pad * 2.0f), std::max(0.0f, h - pad * 2.0f),
                  *image, std::clamp(ui.opacity, 0.0f, 1.0f));
    } else {
        const float pixel = std::min(ui.fontSize * S, h * 0.38f);
        const float ascent = FontAscent(GlobalFonts().Get(fonts.RegularFontPath()), pixel);
        const float baseline = (h - pixel) * 0.5f + ascent;
        const std::string label = ui.text.empty() ? std::string("图片") : ui.text;
        const FontEntry* preferred = nullptr;
        const FontEntry* fallback = nullptr;
        ResolveFontPair(fonts, projectRoot, ui.fontFile, preferred, fallback);
        const float width = MeasureUiText(DecodeCodepoints(label), preferred, fallback, pixel);
        DrawUiText(fb, fonts, projectRoot, ui.fontFile, label, std::max(pad, (w - width) * 0.5f),
                   baseline, pixel, ui.textColor, std::max(0.0f, w - pad * 2.0f), true);
    }
}

void BuildWidgetBitmap(Framebuffer& fb, const SceneUiElement& source, FontAtlas& fonts,
                       const std::filesystem::path& projectRoot, float logicalWidth,
                       const DrawFlags& flags) {
    SceneUiElement ui = source;
    const float opacity = std::clamp(ui.opacity, 0.0f, 1.0f);
    const auto fade = [&](Color c) { return ApplyOpacity(c, opacity); };
    ui.backgroundColor = fade(ui.backgroundColor);
    ui.textColor = fade(ui.textColor);
    ui.hoverColor = fade(ui.hoverColor);
    ui.pressedColor = fade(ui.pressedColor);
    ui.accentColor = fade(ui.accentColor);
    const float S = static_cast<float>(fb.w) / std::max(1.0f, logicalWidth);
    switch (ui.type) {
    case SceneUiWidgetType::Image:
        BuildImageWidget(fb, ui, fonts, projectRoot, S, flags);
        break;
    case SceneUiWidgetType::Text:
        BuildTextWidget(fb, ui, fonts, projectRoot, S, flags);
        break;
    case SceneUiWidgetType::Button:
        BuildButton(fb, ui, fonts, projectRoot, S, flags);
        break;
    case SceneUiWidgetType::Checkbox:
        BuildCheckbox(fb, ui, fonts, projectRoot, S, flags);
        break;
    case SceneUiWidgetType::Slider:
        BuildSlider(fb, ui, fonts, projectRoot, S, flags);
        break;
    case SceneUiWidgetType::InputField:
        BuildInput(fb, ui, fonts, projectRoot, S, flags);
        break;
    case SceneUiWidgetType::Panel:
        break;
    }
}

void HashBytes(uint64_t& hash, const void* data, size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
}

template <typename T>
void HashValue(uint64_t& hash, const T& value) {
    HashBytes(hash, &value, sizeof(T));
}

void HashString(uint64_t& hash, const std::string& value) {
    const uint64_t size = value.size();
    HashValue(hash, size);
    HashBytes(hash, value.data(), value.size());
}

uint64_t WidgetBitmapKey(const SceneUiElement& ui, uint32_t width, uint32_t height,
                         const DrawFlags& flags, const std::filesystem::path& projectRoot) {
    uint64_t hash = 1469598103934665603ull;
    HashValue(hash, ui.type);
    HashValue(hash, width);
    HashValue(hash, height);
    HashValue(hash, flags.hovered);
    HashValue(hash, flags.pressed);
    HashValue(hash, flags.focused);
    HashValue(hash, flags.dragging);
    HashValue(hash, flags.caret);
    HashValue(hash, flags.editing);
    HashValue(hash, flags.caretIndex);
    HashValue(hash, flags.anchorIndex);
    HashString(hash, ui.imageFile);
    HashString(hash, ui.fontFile);
    HashString(hash, ui.text);
    HashString(hash, ui.placeholder);
    HashString(hash, ui.password ? PasswordText(ui.inputText) : ui.inputText);
    HashString(hash, platform::PathToUtf8(projectRoot));
    const float numbers[] = {ui.fontSize, ui.cornerRadius, ui.padding, ui.opacity,
                             ui.value, ui.minValue, ui.maxValue, ui.step,
                             ui.textRectTopLeft.x, ui.textRectTopLeft.y,
                             ui.textRectBottomRight.x, ui.textRectBottomRight.y};
    HashBytes(hash, numbers, sizeof(numbers));
    const Color colors[] = {ui.backgroundColor, ui.textColor, ui.hoverColor,
                            ui.pressedColor, ui.accentColor};
    HashBytes(hash, colors, sizeof(colors));
    const int integers[] = {ui.maxLength, ui.checked ? 1 : 0, ui.multiline ? 1 : 0,
                            ui.password ? 1 : 0, ui.visible ? 1 : 0,
                            ui.showValue ? 1 : 0};
    HashBytes(hash, integers, sizeof(integers));
    return hash;
}

bool ProjectUiPoint(const UiWidgetCamera& camera, const Vec2& viewport, const Vec3& world,
                    Vec2& out, float& depth) {
    const Vec3 relative = Sub3(world, camera.eye);
    const float x = Dot3(relative, camera.right);
    const float y = Dot3(relative, camera.up);
    const float z = Dot3(relative, camera.forward);
    if (!(z > camera.nearPlane) || z > camera.farPlane) {
        return false;
    }
    const float halfH = viewport.y * 0.5f;
    if (camera.perspective) {
        const float focal = halfH / std::max(1.0e-5f, camera.tanHalfFov);
        out = {viewport.x * 0.5f + x / z * focal, viewport.y * 0.5f - y / z * focal};
    } else {
        const float sx = halfH / std::max(0.05f, camera.orthoSize);
        out = {viewport.x * 0.5f + x * sx, viewport.y * 0.5f - y * sx};
    }
    depth = z;
    return std::isfinite(out.x) && std::isfinite(out.y);
}

bool PointInQuad(const Vec2 corners[4], float x, float y) {
    bool hasPositive = false;
    bool hasNegative = false;
    for (int i = 0; i < 4; ++i) {
        const Vec2& a = corners[i];
        const Vec2& b = corners[(i + 1) % 4];
        const float cross = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
        if (cross > 0.001f) hasPositive = true;
        if (cross < -0.001f) hasNegative = true;
    }
    return !(hasPositive && hasNegative);
}

struct GeometryResult {
    Vec2 corners[4]{};
    float depth = 0.0f;
    float hudScale = 1.0f;
    bool valid = false;
};

struct PanelGeometry {
    int panelId = -1;
    bool hud = false;
    int layer = 0;
    Vec2 corners[4]{};
    float depth = 0.0f;
    float fit = 1.0f;
    bool valid = false;
};

PanelGeometry ComputePanelGeometry(const SceneDocument& document, const SceneObject& object,
                                   const Vec2& viewport, const Vec2& viewportOrigin,
                                   const UiWidgetCamera& camera) {
    PanelGeometry result;
    if (!object.ui.has_value() || object.ui->type != SceneUiWidgetType::Panel ||
        !object.ui->visible || viewport.x <= 0.0f || viewport.y <= 0.0f ||
        !document.IsObjectEffectivelyVisible(object.id)) {
        return result;
    }
    result.panelId = object.id;
    const SceneUiElement& ui = *object.ui;
    const SceneTransform& t = object.transform;
    if (ui.hud) {
        const float fit =
            std::min(viewport.x / std::max(1.0f, ui.hudDesignSize.x),
                     viewport.y / std::max(1.0f, ui.hudDesignSize.y));
        const float w = ui.panelSize.x * fit * std::max(0.001f, std::fabs(t.scale.x));
        const float h = ui.panelSize.y * fit * std::max(0.001f, std::fabs(t.scale.y));
        const float viewLeft = viewportOrigin.x;
        const float viewTop = viewportOrigin.y;
        const float viewRight = viewportOrigin.x + viewport.x;
        const float viewBottom = viewportOrigin.y + viewport.y;
        const float viewCenterX = viewportOrigin.x + viewport.x * 0.5f;
        const float offsetX = t.position.x * fit;
        const float offsetY = t.position.y * fit;
        float left = viewLeft;
        float top = viewTop;
        switch (static_cast<SceneUiHudAnchor>(std::clamp(ui.hudAnchor, 0, 6))) {
        case SceneUiHudAnchor::TopLeft:
            left = viewLeft + offsetX;
            top = viewTop - offsetY;
            break;
        case SceneUiHudAnchor::TopCenter:
            left = viewCenterX + offsetX - w * 0.5f;
            top = viewTop - offsetY;
            break;
        case SceneUiHudAnchor::TopRight:
            left = viewRight + offsetX - w;
            top = viewTop - offsetY;
            break;
        case SceneUiHudAnchor::BottomLeft:
            left = viewLeft + offsetX;
            top = viewBottom - offsetY - h;
            break;
        case SceneUiHudAnchor::BottomCenter:
            left = viewCenterX + offsetX - w * 0.5f;
            top = viewBottom - offsetY - h;
            break;
        case SceneUiHudAnchor::BottomRight:
            left = viewRight + offsetX - w;
            top = viewBottom - offsetY - h;
            break;
        case SceneUiHudAnchor::Center:
            left = viewCenterX + offsetX - w * 0.5f;
            top = (viewTop + viewBottom) * 0.5f - offsetY - h * 0.5f;
            break;
        }
        result.hud = true;
        result.layer = ui.layer;
        result.fit = fit;
        const float panelScaleX = std::max(0.001f, std::fabs(t.scale.x));
        const float panelScaleY = std::max(0.001f, std::fabs(t.scale.y));
        const float angle = t.rotation.z * 3.14159265358979323846f / 180.0f;
        const float cs = std::cos(angle);
        const float sn = std::sin(angle);
        const float hw = ui.panelSize.x * 0.5f * panelScaleX;
        const float hh = ui.panelSize.y * 0.5f * panelScaleY;
        const float cx = left + w * 0.5f;
        const float cy = top + h * 0.5f;
        const float local[4][2] = {{-hw, hh}, {hw, hh}, {hw, -hh}, {-hw, -hh}};
        for (int i = 0; i < 4; ++i) {
            const float rx = local[i][0] * cs - local[i][1] * sn;
            const float ry = local[i][0] * sn + local[i][1] * cs;
            result.corners[i] = {cx + rx * fit, cy - ry * fit};
        }
        result.depth = -1.0e30f;
        result.valid = w > 0.01f && h > 0.01f;
        return result;
    }
    // World panels lie in the object's local XZ plane (local +X right, +Z up
    // on the panel), like the original world-space UI billboards.
    const float w = ui.panelSize.x * 0.01f * std::max(0.0001f, std::fabs(t.scale.x));
    const float h = ui.panelSize.y * 0.01f * std::max(0.0001f, std::fabs(t.scale.z));
    const Mat4 world = document.WorldMatrix(object.id);
    const Vec3 local[4] = {{-w * 0.5f, 0.0f, h * 0.5f},
                           {w * 0.5f, 0.0f, h * 0.5f},
                           {w * 0.5f, 0.0f, -h * 0.5f},
                           {-w * 0.5f, 0.0f, -h * 0.5f}};
    float depthSum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        float depth = 0.0f;
        if (!ProjectUiPoint(camera, viewport, TransformPoint(world, local[i]), result.corners[i],
                            depth)) {
            return PanelGeometry{};
        }
        result.corners[i].x += viewportOrigin.x;
        result.corners[i].y += viewportOrigin.y;
        depthSum += depth;
    }
    result.depth = depthSum * 0.25f;
    result.hud = false;
    result.valid = true;
    return result;
}

GeometryResult ComputeWidgetGeometry(const SceneDocument& document, const SceneObject& object,
                                     const SceneObject& panel, const PanelGeometry& panelGeometry,
                                     const Vec2& viewport, const Vec2& viewportOrigin,
                                     const UiWidgetCamera& camera) {
    GeometryResult result;
    if (!object.ui.has_value() || object.ui->type == SceneUiWidgetType::Panel ||
        !object.ui->visible || !panel.ui.has_value() ||
        panel.ui->type != SceneUiWidgetType::Panel || !panelGeometry.valid ||
        !document.IsObjectEffectivelyVisible(object.id)) {
        return result;
    }
    const SceneUiElement& ui = *object.ui;
    Vec2 logical = SceneUiLogicalSize(ui.type);
    if (ui.type == SceneUiWidgetType::Text || ui.type == SceneUiWidgetType::InputField) {
        logical = {std::max(1.0f, ui.textRectBottomRight.x - ui.textRectTopLeft.x),
                   std::max(1.0f, ui.textRectTopLeft.y - ui.textRectBottomRight.y)};
    }
    const SceneTransform& panelTransform = panel.transform;
    // Local X/Y of the widget and any intermediate parents, in design pixels
    // relative to the panel centre. Z and rotation are intentionally ignored.
    Vec2 offset{object.transform.position.x, object.transform.position.y};
    size_t guard = 0;
    for (int parent = object.parentObjectId;
         parent != -1 && parent != panel.id && guard++ <= document.Objects().size();) {
        const SceneObject* node = document.FindObject(parent);
        if (node == nullptr) {
            break;
        }
        offset.x += node->transform.position.x;
        offset.y += node->transform.position.y;
        parent = node->parentObjectId;
    }
    const float widgetScaleX = std::max(0.0001f, std::fabs(object.transform.scale.x));
    const float widgetScaleY = std::max(0.0001f, std::fabs(object.transform.scale.y));
    float localLeft = -logical.x * 0.5f;
    float localRight = logical.x * 0.5f;
    float localTop = logical.y * 0.5f;
    float localBottom = -logical.y * 0.5f;
    if (ui.type == SceneUiWidgetType::Text || ui.type == SceneUiWidgetType::InputField) {
        localLeft = ui.textRectTopLeft.x;
        localRight = ui.textRectBottomRight.x;
        localTop = ui.textRectTopLeft.y;
        localBottom = ui.textRectBottomRight.y;
    }
    const float angle = object.transform.rotation.z * 3.14159265358979323846f / 180.0f;
    const float cs = std::cos(angle);
    const float sn = std::sin(angle);
    const auto mapLocal = [&](float lx, float ly) {
        const float sx = lx * widgetScaleX;
        const float sy = ly * widgetScaleY;
        return Vec2{offset.x + sx * cs - sy * sn, offset.y + sx * sn + sy * cs};
    };
    const Vec2 design[4] = {mapLocal(localLeft, localTop), mapLocal(localRight, localTop),
                            mapLocal(localRight, localBottom), mapLocal(localLeft, localBottom)};
    if (panelGeometry.hud) {
        const float fit = panelGeometry.fit;
        const float panelScaleX = std::max(0.001f, std::fabs(panelTransform.scale.x));
        const float panelScaleY = std::max(0.001f, std::fabs(panelTransform.scale.y));
        const Vec2 center{(panelGeometry.corners[0].x + panelGeometry.corners[2].x) * 0.5f,
                          (panelGeometry.corners[0].y + panelGeometry.corners[2].y) * 0.5f};
        const float panelAngle =
            panelTransform.rotation.z * 3.14159265358979323846f / 180.0f;
        const float pc = std::cos(panelAngle);
        const float ps = std::sin(panelAngle);
        for (int i = 0; i < 4; ++i) {
            const float sx = design[i].x * panelScaleX;
            const float sy = design[i].y * panelScaleY;
            const float rx = sx * pc - sy * ps;
            const float ry = sx * ps + sy * pc;
            result.corners[i] = {center.x + rx * fit, center.y - ry * fit};
        }
        result.hudScale = fit;
        result.depth = -1.0e30f;
        const float w = (localRight - localLeft) * widgetScaleX * fit * panelScaleX;
        const float h = (localTop - localBottom) * widgetScaleY * fit * panelScaleY;
        result.valid = w > 0.01f && h > 0.01f;
        return result;
    }
    const Mat4 world = document.WorldMatrix(panel.id);
    float depthSum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        float depth = 0.0f;
        const Vec3 point{design[i].x * 0.01f, 0.0f, design[i].y * 0.01f};
        if (!ProjectUiPoint(camera, viewport, TransformPoint(world, point), result.corners[i],
                            depth)) {
            return GeometryResult{};
        }
        result.corners[i].x += viewportOrigin.x;
        result.corners[i].y += viewportOrigin.y;
        depthSum += depth;
    }
    result.depth = depthSum * 0.25f;
    result.valid = true;
    return result;
}

bool IsUiInteractiveType(SceneUiWidgetType type) {
    return type == SceneUiWidgetType::Button || type == SceneUiWidgetType::Checkbox ||
           type == SceneUiWidgetType::Slider || type == SceneUiWidgetType::InputField;
}

} // namespace

void UiWidgetSystem::Reset() {
    states_.clear();
    geometry_.clear();
    bitmaps_.clear();
    hudScales_.clear();
    clicked_.clear();
    hoverId_ = -1;
    pressedId_ = -1;
    focusedId_ = -1;
    draggingId_ = -1;
    time_ = 0.0;
    lastDrawnWidgetCount_ = 0;
    lastDrawnPanelCount_ = 0;
}

bool UiWidgetSystem::WasClicked(int objectId) const {
    return std::find(clicked_.begin(), clicked_.end(), objectId) != clicked_.end();
}

bool UiWidgetSystem::IsDragging(int objectId) const {
    return draggingId_ == objectId;
}

void UiWidgetSystem::ClearInteraction() {
    clicked_.clear();
    hoverId_ = -1;
    pressedId_ = -1;
    focusedId_ = -1;
    draggingId_ = -1;
    for (auto& [id, state] : states_) {
        state.focused = false;
        state.dragging = false;
    }
}

bool UiWidgetSystem::WidgetScreenRect(int objectId, Rect& out) const {
    auto it = geometry_.find(objectId);
    if (it == geometry_.end()) {
        return false;
    }
    const WidgetGeometry& g = it->second;
    float minX = g.corners[0].x, maxX = g.corners[0].x;
    float minY = g.corners[0].y, maxY = g.corners[0].y;
    for (int i = 1; i < 4; ++i) {
        minX = std::min(minX, g.corners[i].x);
        maxX = std::max(maxX, g.corners[i].x);
        minY = std::min(minY, g.corners[i].y);
        maxY = std::max(maxY, g.corners[i].y);
    }
    out = {minX, minY, maxX - minX, maxY - minY};
    return true;
}

bool UiWidgetSystem::WidgetQuad(int objectId, Vec2 corners[4]) const {
    auto it = geometry_.find(objectId);
    if (it == geometry_.end()) {
        return false;
    }
    for (int i = 0; i < 4; ++i) corners[i] = it->second.corners[i];
    return true;
}

int UiWidgetSystem::HitTest(const SceneDocument& document, float x, float y) const {
    int bestId = -1;
    bool bestHud = false;
    bool bestPanel = false;
    int bestLayer = 0;
    float bestDepth = std::numeric_limits<float>::max();
    for (const SceneObject& object : document.Objects()) {
        if (!object.ui.has_value() || !document.IsObjectEffectivelyVisible(object.id)) {
            continue;
        }
        auto found = geometry_.find(object.id);
        if (found == geometry_.end()) continue;
        const WidgetGeometry& geometry = found->second;
        if (!PointInQuad(geometry.corners, x, y)) continue;
        const bool better = [&]() {
            if (bestId < 0) return true;
            if (geometry.hud != bestHud) return geometry.hud;
            if (geometry.hud) {
                if (geometry.layer != bestLayer) return geometry.layer < bestLayer;
                if (geometry.isPanel != bestPanel) return !geometry.isPanel;
                return true;
            }
            const float eps = 1.0e-4f;
            if (std::fabs(geometry.depth - bestDepth) > eps) {
                return geometry.depth < bestDepth;
            }
            if (geometry.isPanel != bestPanel) return !geometry.isPanel;
            return true;
        }();
        if (!better) continue;
        bestId = object.id;
        bestHud = geometry.hud;
        bestPanel = geometry.isPanel;
        bestLayer = geometry.layer;
        bestDepth = geometry.depth;
    }
    return bestId;
}

float UiWidgetSystem::LastHudScale(int objectId) const {
    auto it = hudScales_.find(objectId);
    return it != hudScales_.end() ? it->second : 0.0f;
}

void UiWidgetSystem::ApplySliderValue(SceneDocument& document, const WidgetGeometry& geometry,
                                      float mouseX, float mouseY) {
    SceneObject* object = document.FindObject(geometry.objectId);
    if (object == nullptr || !object->ui.has_value() ||
        object->ui->type != SceneUiWidgetType::Slider) {
        return;
    }
    SceneUiElement& ui = *object->ui;
    const Vec2 logical = SceneUiLogicalSize(ui.type);
    const Vec2& topLeft = geometry.corners[0];
    const Vec2& topRight = geometry.corners[1];
    const float dx = topRight.x - topLeft.x;
    const float dy = topRight.y - topLeft.y;
    const float lengthSq = dx * dx + dy * dy;
    if (lengthSq <= 1.0e-8f) {
        return;
    }
    float t = ((mouseX - topLeft.x) * dx + (mouseY - topLeft.y) * dy) / lengthSq;
    const float pad = std::min(ui.padding, logical.x * 0.25f);
    const float knob = std::max(logical.y * 0.115f * 1.7f, logical.y * 0.21f);
    const float leftFrac = (pad + knob * 0.5f) / logical.x;
    const float rightFrac = 1.0f - leftFrac;
    t = std::clamp((t - leftFrac) / std::max(1.0e-5f, rightFrac - leftFrac), 0.0f, 1.0f);
    float value = ui.minValue + t * (ui.maxValue - ui.minValue);
    if (ui.step > 1.0e-6f) {
        value = ui.minValue + std::round((value - ui.minValue) / ui.step) * ui.step;
    }
    ui.value = value;
    NormalizeSceneUiElement(ui);
}

size_t UiWidgetSystem::InputCaretPosition(const SceneUiElement& ui, const WidgetGeometry& geometry,
                                          float mouseX, float mouseY, FontAtlas* fonts,
                                          const std::filesystem::path& projectRoot,
                                          const TextEditState* draft) const {
    const Vec2& topLeft = geometry.corners[0];
    const Vec2& topRight = geometry.corners[1];
    const Vec2& bottomLeft = geometry.corners[3];
    const float ux = topRight.x - topLeft.x;
    const float uy = topRight.y - topLeft.y;
    const float vx = bottomLeft.x - topLeft.x;
    const float vy = bottomLeft.y - topLeft.y;
    const float lengthU = ux * ux + uy * uy;
    const float lengthV = vx * vx + vy * vy;
    if (lengthU <= 1.0e-8f || lengthV <= 1.0e-8f) return ui.inputText.size();
    const float u = std::clamp(
        ((mouseX - topLeft.x) * ux + (mouseY - topLeft.y) * uy) / lengthU, 0.0f, 1.0f);
    const float v = std::clamp(
        ((mouseX - topLeft.x) * vx + (mouseY - topLeft.y) * vy) / lengthV, 0.0f, 1.0f);
    const float logicalW = std::max(1.0f, ui.textRectBottomRight.x - ui.textRectTopLeft.x);
    const float screenW = std::sqrt(lengthU);
    const float screenH = std::sqrt(lengthV);
    // Same render scale BuildInput receives (bitmap width / logical width).
    const float S = screenW / logicalW;
    const float pad = std::min(ui.padding * S, screenW * 0.25f);
    const float textWidth = std::max(0.0f, screenW - pad * 2.0f - 3.0f * S);
    const float pixel = ui.fontSize * S;
    const float lineHeight = pixel * 1.25f;
    const float localX = u * screenW - pad;
    const float localY = v * screenH;

    const FontEntry* preferred = nullptr;
    const FontEntry* fallback = nullptr;
    if (fonts != nullptr) {
        ResolveFontPair(*fonts, projectRoot, ui.fontFile, preferred, fallback);
    }
    const auto measure = [&](const std::string& text) -> float {
        const std::vector<uint32_t> cps = DecodeCodepoints(text);
        if (preferred != nullptr || fallback != nullptr) {
            return MeasureUiText(cps, preferred, fallback, pixel);
        }
        return static_cast<float>(cps.size()) * pixel * 0.55f;
    };
    const auto originalOffset = [&](size_t shownOffset) {
        return InputOriginalOffset(ui.inputText, ui.password, shownOffset);
    };

    const std::string shown = TickInputText(ui);
    std::vector<std::pair<size_t, size_t>> lines;
    size_t lineBegin = 0;
    while (true) {
        const size_t newline = shown.find('\n', lineBegin);
        const size_t lineEnd = newline == std::string::npos ? shown.size() : newline;
        lines.emplace_back(lineBegin, lineEnd);
        if (newline == std::string::npos) break;
        lineBegin = newline + 1;
    }
    size_t caretLine = 0;
    if (ui.multiline) {
        const int maxLines = std::max(1, static_cast<int>((screenH - pad * 2.0f) / lineHeight));
        const int firstLine = std::max(0, static_cast<int>(lines.size()) - maxLines);
        const int lastVisible =
            std::min(static_cast<int>(lines.size()), firstLine + maxLines) - 1;
        const int line = static_cast<int>(std::floor((localY - pad) / std::max(1.0f, lineHeight)));
        if (line < firstLine) {
            return originalOffset(lines[static_cast<size_t>(firstLine)].first);
        }
        if (line > lastVisible) {
            return originalOffset(lines[static_cast<size_t>(lastVisible)].second);
        }
        caretLine = static_cast<size_t>(std::max(0, line));
    }
    const size_t lineStart = lines[caretLine].first;
    const size_t lineEnd = lines[caretLine].second;
    const std::string lineText = shown.substr(lineStart, lineEnd - lineStart);
    float scrollX = 0.0f;
    if (!ui.multiline && draft != nullptr) {
        // Mirror BuildInput: a focused single-line field scrolls to its caret.
        const size_t draftShown = std::min(
            InputDisplayOffset(ui.inputText, ui.password, static_cast<int>(draft->caret)),
            lineEnd);
        const float prefixEnd =
            draftShown > lineStart ? measure(shown.substr(lineStart, draftShown - lineStart)) : 0.0f;
        const float lineWidth = measure(lineText);
        if (prefixEnd > textWidth) {
            scrollX = std::min(prefixEnd - textWidth, std::max(0.0f, lineWidth - textWidth));
        }
    }
    const float local = localX + scrollX;
    if (local <= 0.0f) {
        return originalOffset(lineStart);
    }
    size_t cursor = 0;
    size_t best = 0;
    float bestDistance = local;
    while (cursor < lineText.size()) {
        const size_t next = Utf8NextIndex(lineText, cursor);
        const float width = measure(lineText.substr(0, next));
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        cursor = next;
    }
    return originalOffset(lineStart + best);
}

void UiWidgetSystem::Update(SceneDocument& document, const Vec2& viewportSize,
                            const UiWidgetCamera& camera, const UiWidgetInput& input,
                            float deltaTime, FontAtlas* fonts,
                            const std::filesystem::path& projectRoot) {
    time_ += std::max(0.0f, deltaTime);
    clicked_.clear();
    geometry_.clear();
    hudScales_.clear();

    std::unordered_map<int, PanelGeometry> panels;
    for (const SceneObject& object : document.Objects()) {
        if (!object.ui.has_value() || object.ui->type != SceneUiWidgetType::Panel) {
            continue;
        }
        PanelGeometry panelGeometry =
            ComputePanelGeometry(document, object, viewportSize, {0.0f, 0.0f}, camera);
        if (!panelGeometry.valid) {
            continue;
        }
        panels.emplace(object.id, panelGeometry);
        WidgetGeometry geometry;
        geometry.objectId = object.id;
        geometry.hud = panelGeometry.hud;
        geometry.isPanel = true;
        geometry.layer = panelGeometry.layer;
        for (int i = 0; i < 4; ++i) geometry.corners[i] = panelGeometry.corners[i];
        geometry.depth = panelGeometry.depth;
        geometry_.emplace(object.id, geometry);
        if (panelGeometry.hud) {
            hudScales_[object.id] = panelGeometry.fit;
        }
    }
    for (const SceneObject& object : document.Objects()) {
        if (!object.ui.has_value() || object.ui->type == SceneUiWidgetType::Panel) {
            continue;
        }
        const int panelId = document.NearestUiPanelAncestor(object.id);
        const auto foundPanel = panels.find(panelId);
        if (foundPanel == panels.end()) {
            continue;
        }
        const SceneObject* panel = document.FindObject(panelId);
        if (panel == nullptr) {
            continue;
        }
        const GeometryResult result = ComputeWidgetGeometry(
            document, object, *panel, foundPanel->second, viewportSize, {0.0f, 0.0f}, camera);
        if (!result.valid) {
            continue;
        }
        WidgetGeometry geometry;
        geometry.objectId = object.id;
        geometry.hud = foundPanel->second.hud;
        geometry.layer = foundPanel->second.layer;
        for (int i = 0; i < 4; ++i) geometry.corners[i] = result.corners[i];
        geometry.depth = result.depth;
        geometry_.emplace(object.id, geometry);
        if (geometry.hud) {
            hudScales_[object.id] = result.hudScale;
        }
    }

    int hit = -1;
    bool hitHud = false;
    bool hitPanel = false;
    int hitLayer = 0;
    float hitDepth = std::numeric_limits<float>::max();
    auto hitCandidate = [&](int objectId) {
        auto found = geometry_.find(objectId);
        if (found == geometry_.end()) return;
        const WidgetGeometry& geometry = found->second;
        const bool better = [&]() {
            if (hit < 0) return true;
            if (geometry.hud != hitHud) return geometry.hud;
            if (geometry.hud) {
                if (geometry.layer != hitLayer) return geometry.layer < hitLayer;
                if (geometry.isPanel != hitPanel) return !geometry.isPanel;
                return true; // Later document order paints above.
            }
            const float eps = 1.0e-4f;
            if (std::fabs(geometry.depth - hitDepth) > eps) {
                return geometry.depth < hitDepth;
            }
            if (geometry.isPanel != hitPanel) return !geometry.isPanel;
            return true;
        }();
        if (!better) return;
        hit = objectId;
        hitHud = geometry.hud;
        hitPanel = geometry.isPanel;
        hitLayer = geometry.layer;
        hitDepth = geometry.depth;
    };
    for (const SceneObject& object : document.Objects()) {
        if (!object.ui.has_value() || !IsUiInteractiveType(object.ui->type)) continue;
        auto found = geometry_.find(object.id);
        if (found == geometry_.end()) continue;
        if (!PointInQuad(found->second.corners, input.mouseX, input.mouseY)) continue;
        hitCandidate(object.id);
    }
    hoverId_ = hit;

    if (focusedId_ >= 0) {
        const SceneObject* focused = document.FindObject(focusedId_);
        if (focused == nullptr || !focused->ui.has_value() ||
            focused->ui->type != SceneUiWidgetType::InputField || !focused->ui->visible ||
            !document.IsObjectEffectivelyVisible(focusedId_)) {
            auto it = states_.find(focusedId_);
            if (it != states_.end()) {
                it->second.focused = false;
                it->second.editActive = false;
                it->second.mouseSelecting = false;
            }
            focusedId_ = -1;
        }
    }

    const auto addClicked = [&](int id) {
        if (id >= 0 && std::find(clicked_.begin(), clicked_.end(), id) == clicked_.end()) {
            clicked_.push_back(id);
        }
    };
    const auto stopDrag = [&]() {
        if (draggingId_ >= 0) {
            states_[draggingId_].dragging = false;
            draggingId_ = -1;
        }
    };
    const auto blur = [&]() {
        if (focusedId_ >= 0) {
            auto it = states_.find(focusedId_);
            if (it != states_.end()) {
                it->second.focused = false;
                it->second.editActive = false;
                it->second.mouseSelecting = false;
            }
            focusedId_ = -1;
        }
    };

    if (input.mousePressed) {
        pressedId_ = -1;
        if (focusedId_ >= 0 && hit != focusedId_) {
            blur();
        }
        if (hit >= 0) {
            SceneObject* object = document.FindObject(hit);
            if (object != nullptr && object->ui.has_value()) {
                if (object->ui->type == SceneUiWidgetType::InputField) {
                    if (focusedId_ != hit) {
                        blur();
                        focusedId_ = hit;
                    }
                    WidgetState& ws = states_[hit];
                    ws.focused = true;
                    ws.mouseSelecting = true;
                    ws.blinkStart = time_;
                    // Start from the scene's text. The draft mirrors inputText
                    // after every edit; scripts changing inputText resync below.
                    ws.edit.text = object->ui->inputText;
                    ws.edit.Normalize();
                    ws.edit.caret = ws.edit.text.size();
                    ws.edit.anchor = ws.edit.caret;
                    ws.editActive = true;
                    const float clickDx = input.mouseX - ws.lastClickX;
                    const float clickDy = input.mouseY - ws.lastClickY;
                    if (time_ - ws.lastClickTime <= 0.45 &&
                        clickDx * clickDx + clickDy * clickDy <= 25.0f) {
                        ws.clickCount = ws.clickCount >= 3 ? 1 : ws.clickCount + 1;
                    } else {
                        ws.clickCount = 1;
                    }
                    ws.lastClickTime = time_;
                    ws.lastClickX = input.mouseX;
                    ws.lastClickY = input.mouseY;
                    const auto geometryIt = geometry_.find(hit);
                    if (geometryIt != geometry_.end()) {
                        const size_t clicked = InputCaretPosition(
                            *object->ui, geometryIt->second, input.mouseX, input.mouseY,
                            fonts, projectRoot, &ws.edit);
                        if (ws.clickCount == 2) {
                            TextEditSelectWord(ws.edit, clicked);
                        } else if (ws.clickCount >= 3) {
                            ws.edit.SelectAll();
                        } else if (input.shift) {
                            ws.edit.caret = clicked;
                        } else {
                            ws.edit.SetCaret(clicked);
                        }
                    }
                } else {
                    pressedId_ = hit;
                    if (object->ui->type == SceneUiWidgetType::Slider) {
                        stopDrag();
                        draggingId_ = hit;
                        states_[hit].dragging = true;
                        ApplySliderValue(document, geometry_[hit], input.mouseX, input.mouseY);
                    }
                }
            }
        } else {
            stopDrag();
        }
    }

    if (input.mouseDown) {
        if (pressedId_ >= 0 && hit != pressedId_) {
            pressedId_ = -1;
        }
        if (draggingId_ >= 0) {
            ApplySliderValue(document, geometry_[draggingId_], input.mouseX, input.mouseY);
        }
        // Drag selection in the focused field. The pointer may leave the box;
        // the caret is clamped to the closest text position.
        if (focusedId_ >= 0) {
            SceneObject* focused = document.FindObject(focusedId_);
            auto stateIt = states_.find(focusedId_);
            const auto geometryIt = geometry_.find(focusedId_);
            if (focused != nullptr && focused->ui.has_value() &&
                stateIt != states_.end() && geometryIt != geometry_.end() &&
                stateIt->second.mouseSelecting && stateIt->second.editActive) {
                stateIt->second.edit.caret = InputCaretPosition(
                    *focused->ui, geometryIt->second, input.mouseX, input.mouseY,
                    fonts, projectRoot, &stateIt->second.edit);
                stateIt->second.blinkStart = time_;
            }
        }
    }

    if (input.mouseReleased) {
        if (pressedId_ >= 0 && hit == pressedId_) {
            SceneObject* object = document.FindObject(pressedId_);
            if (object != nullptr && object->ui.has_value()) {
                if (object->ui->type == SceneUiWidgetType::Button) {
                    addClicked(pressedId_);
                } else if (object->ui->type == SceneUiWidgetType::Checkbox) {
                    object->ui->checked = !object->ui->checked;
                    addClicked(pressedId_);
                } else if (object->ui->type == SceneUiWidgetType::Slider) {
                    addClicked(pressedId_);
                }
            }
        }
        if (draggingId_ >= 0) {
            const int sliderId = draggingId_;
            ApplySliderValue(document, geometry_[sliderId], input.mouseX, input.mouseY);
            addClicked(sliderId);
            stopDrag();
        }
        for (auto& [id, state] : states_) {
            state.mouseSelecting = false;
        }
        pressedId_ = -1;
    }

    // Keyboard input goes to the focused input field. Clicks elsewhere blur it
    // above; Escape cancels focus, Enter commits single-line text (and inserts
    // a newline in multiline fields). Editing goes through the same
    // TextEditState helpers as the editor fields, so selection, clipboard and
    // caret movement behave consistently.
    if (focusedId_ >= 0) {
        SceneObject* object = document.FindObject(focusedId_);
        auto stateIt = states_.find(focusedId_);
        if (object != nullptr && object->ui.has_value() &&
            object->ui->type == SceneUiWidgetType::InputField &&
            stateIt != states_.end()) {
            WidgetState& ws = stateIt->second;
            SceneUiElement& ui = *object->ui;
            if (!ws.editActive || ws.edit.text != ui.inputText) {
                // First frame of focus, or a script replaced the text: adopt
                // the scene value and put the caret at the end.
                ws.edit.text = ui.inputText;
                ws.edit.Normalize();
                ws.edit.caret = ws.edit.text.size();
                ws.edit.anchor = ws.edit.caret;
                ws.editActive = true;
            }
            TextEditLimits limits;
            limits.maxCodepoints =
                ui.maxLength > 0 ? static_cast<size_t>(ui.maxLength) : 0;
            limits.tabToSpace = false;
            limits.allowNewline = ui.multiline;
            UiInput editInput;
            editInput.ctrl = input.ctrl;
            editInput.shift = input.shift;
            editInput.alt = input.alt;
            editInput.keys = input.keys;
            editInput.chars = input.chars;
            bool changed = false;
            bool blurAfter = false;
            if (!input.keys.empty() || !input.chars.empty()) {
                ws.blinkStart = time_;
            }
            for (int key : input.keys) {
                if (key == GLFW_KEY_ESCAPE) {
                    blurAfter = true;
                    break;
                }
                if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
                    if (ui.multiline && !input.ctrl) {
                        changed = TextEditInsertText(ws.edit, "\n", limits) || changed;
                    } else {
                        blurAfter = true;
                        break;
                    }
                }
            }
            if (!blurAfter) {
                changed = TextEditHandleKeys(ws.edit, editInput, limits) || changed;
                changed = TextEditHandleChars(ws.edit, editInput, limits) || changed;
            }
            if (changed) {
                ui.inputText = ws.edit.text;
                NormalizeSceneUiElement(ui);
                if (ws.edit.text != ui.inputText) {
                    ws.edit.text = ui.inputText;
                    ws.edit.Normalize();
                }
                ws.blinkStart = time_;
            }
            if (blurAfter) {
                blur();
            }
        }
    }
}

void UiWidgetSystem::Draw(const SceneDocument& document, const Vec2& viewportSize,
                          const UiWidgetCamera& camera, FontAtlas& fonts, DrawList& drawList,
                          const std::filesystem::path& projectRoot, bool interactive,
                          const Vec2& viewportOrigin, bool drawHud) {
    geometry_.clear();
    hudScales_.clear();
    lastDrawnWidgetCount_ = 0;
    lastDrawnPanelCount_ = 0;
    if (viewportSize.x <= 0.0f || viewportSize.y <= 0.0f) {
        return;
    }

    std::unordered_map<int, PanelGeometry> panels;
    std::vector<int> panelOrder;
    for (const SceneObject& object : document.Objects()) {
        if (!object.ui.has_value() || object.ui->type != SceneUiWidgetType::Panel) {
            continue;
        }
        const PanelGeometry panelGeometry =
            ComputePanelGeometry(document, object, viewportSize, viewportOrigin, camera);
        if (!panelGeometry.valid || (panelGeometry.hud && !drawHud)) {
            continue;
        }
        panels.emplace(object.id, panelGeometry);
        panelOrder.push_back(object.id);
        WidgetGeometry geometry;
        geometry.objectId = object.id;
        geometry.hud = panelGeometry.hud;
        geometry.isPanel = true;
        geometry.layer = panelGeometry.layer;
        for (int i = 0; i < 4; ++i) geometry.corners[i] = panelGeometry.corners[i];
        geometry.depth = panelGeometry.depth;
        geometry_.emplace(object.id, geometry);
        if (panelGeometry.hud) {
            hudScales_[object.id] = panelGeometry.fit;
        }
    }
    // World panels are painted far to near; HUD panels always sit above the
    // world and are painted from larger to smaller layer numbers, so the
    // smallest layer ends up closest to the camera.
    std::stable_sort(panelOrder.begin(), panelOrder.end(), [&](int a, int b) {
        const PanelGeometry& pa = panels[a];
        const PanelGeometry& pb = panels[b];
        if (pa.hud != pb.hud) {
            return !pa.hud;
        }
        if (!pa.hud) {
            return pa.depth > pb.depth;
        }
        return pa.layer > pb.layer;
    });

    for (int panelId : panelOrder) {
        const auto panelFound = panels.find(panelId);
        if (panelFound == panels.end()) {
            continue;
        }
        const PanelGeometry& panelGeometry = panelFound->second;
        const SceneObject* panel = document.FindObject(panelId);
        if (panel == nullptr || !panel->ui.has_value()) {
            continue;
        }

        // Panel background: RGBA fill in panel design pixels. HUD panels keep
        // rounded corners; world panels use the projected quad (solid).
        const SceneUiElement& panelUi = *panel->ui;
        Color background = panelUi.backgroundColor;
        background.a = static_cast<uint8_t>(std::lround(
            std::clamp(static_cast<float>(background.a) * panelUi.opacity, 0.0f, 255.0f)));
        if (background.a > 0) {
            const bool hudRotated = std::fabs(panel->transform.rotation.z) > 1.0e-4f;
            if (panelGeometry.hud && !hudRotated) {
                float minX = panelGeometry.corners[0].x, maxX = minX;
                float minY = panelGeometry.corners[0].y, maxY = minY;
                for (int i = 1; i < 4; ++i) {
                    minX = std::min(minX, panelGeometry.corners[i].x);
                    maxX = std::max(maxX, panelGeometry.corners[i].x);
                    minY = std::min(minY, panelGeometry.corners[i].y);
                    maxY = std::max(maxY, panelGeometry.corners[i].y);
                }
                const float radius = panelUi.cornerRadius * panelGeometry.fit *
                                     std::max(std::fabs(panel->transform.scale.x),
                                              std::fabs(panel->transform.scale.y));
                drawList.AddRoundedRect({minX, minY, maxX - minX, maxY - minY}, radius,
                                        background);
            } else {
                drawList.AddImageQuad(panelGeometry.corners, 1, 1, &background);
            }
        }
        ++lastDrawnPanelCount_;

        for (const SceneObject& object : document.Objects()) {
            if (!object.ui.has_value() || object.ui->type == SceneUiWidgetType::Panel ||
                document.NearestUiPanelAncestor(object.id) != panelId) {
                continue;
            }
            const GeometryResult result = ComputeWidgetGeometry(
                document, object, *panel, panelGeometry, viewportSize, viewportOrigin, camera);
            if (!result.valid) {
                continue;
            }
            WidgetGeometry geometry;
            geometry.objectId = object.id;
            geometry.hud = panelGeometry.hud;
            geometry.layer = panelGeometry.layer;
            for (int i = 0; i < 4; ++i) geometry.corners[i] = result.corners[i];
            geometry.depth = result.depth;
            geometry_.emplace(object.id, geometry);
            if (geometry.hud) {
                hudScales_[object.id] = result.hudScale;
            }

            const SceneUiElement& ui = *object.ui;
            Vec2 logical = SceneUiLogicalSize(ui.type);
            if (ui.type == SceneUiWidgetType::Text ||
                ui.type == SceneUiWidgetType::InputField) {
                logical = {std::max(1.0f, ui.textRectBottomRight.x - ui.textRectTopLeft.x),
                           std::max(1.0f, ui.textRectTopLeft.y - ui.textRectBottomRight.y)};
            }
            float quality = 1.0f;
            if (geometry.hud) {
                quality = result.hudScale *
                          std::max(std::fabs(panel->transform.scale.x * object.transform.scale.x),
                                   std::fabs(panel->transform.scale.y * object.transform.scale.y));
            } else {
                const auto distance = [](const Vec2& a, const Vec2& b) {
                    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
                };
                const float screenW =
                    std::max(distance(geometry.corners[0], geometry.corners[1]),
                             distance(geometry.corners[3], geometry.corners[2]));
                const float screenH =
                    std::max(distance(geometry.corners[0], geometry.corners[3]),
                             distance(geometry.corners[1], geometry.corners[2]));
                quality = std::max(screenW / logical.x, screenH / logical.y);
            }
            quality = std::clamp(quality, 0.4f, 2.5f);
            quality = std::min(quality, 1024.0f / std::max(logical.x, logical.y));
            const uint32_t pixelW = static_cast<uint32_t>(
                std::clamp(static_cast<int>(std::lround(logical.x * quality)), 2, 1024));
            const uint32_t pixelH = static_cast<uint32_t>(
                std::clamp(static_cast<int>(std::lround(logical.y * quality)), 2, 1024));

            DrawFlags flags;
            if (interactive) {
                flags.hovered = hoverId_ == object.id;
                flags.pressed = pressedId_ == object.id;
                flags.focused = focusedId_ == object.id;
                flags.dragging = draggingId_ == object.id;
                flags.caret = flags.focused && std::fmod(time_, 1.05) < 0.58;
                if (flags.focused && ui.type == SceneUiWidgetType::InputField) {
                    const auto stateIt = states_.find(object.id);
                    if (stateIt != states_.end() && stateIt->second.editActive) {
                        flags.editing = true;
                        flags.caretIndex = static_cast<int>(
                            std::min(stateIt->second.edit.caret, stateIt->second.edit.text.size()));
                        flags.anchorIndex = static_cast<int>(
                            std::min(stateIt->second.edit.anchor, stateIt->second.edit.text.size()));
                    }
                }
            }
            const uint64_t key = WidgetBitmapKey(ui, pixelW, pixelH, flags, projectRoot);
            CachedBitmap& cached = bitmaps_[object.id];
            if (cached.key != key || cached.width != pixelW || cached.height != pixelH ||
                cached.pixels.size() != static_cast<size_t>(pixelW) * pixelH) {
                Framebuffer fb;
                fb.w = static_cast<int>(pixelW);
                fb.h = static_cast<int>(pixelH);
                fb.pixels.assign(static_cast<size_t>(pixelW) * pixelH, Color{0, 0, 0, 0});
                BuildWidgetBitmap(fb, ui, fonts, projectRoot, logical.x, flags);
                cached.key = key;
                cached.width = pixelW;
                cached.height = pixelH;
                cached.pixels = std::move(fb.pixels);
            }
            drawList.AddImageQuad(geometry.corners, pixelW, pixelH, cached.pixels.data());
            ++lastDrawnWidgetCount_;
        }
    }
}

} // namespace intro
