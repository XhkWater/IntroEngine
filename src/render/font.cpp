#define STB_TRUETYPE_IMPLEMENTATION
#include "render/font.h"

#include "core/common.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/platform.h"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace intro {

bool FontAtlas::LoadFaceFromFile(Face& face, const std::string& path) {
    std::ifstream stream(platform::PathFromUtf8(path), std::ios::binary | std::ios::ate);
    if (!stream) {
        return false;
    }
    const std::streamsize size = stream.tellg();
    if (size <= 0) {
        return false;
    }
    stream.seekg(0, std::ios::beg);
    face.data.resize(static_cast<size_t>(size));
    if (!stream.read(reinterpret_cast<char*>(face.data.data()), size)) {
        face.data.clear();
        return false;
    }

    int offset = stbtt_GetFontOffsetForIndex(face.data.data(), 0);
    if (offset < 0) {
        offset = 0;
    }
    if (!stbtt_InitFont(&face.info, face.data.data(), offset)) {
        face.data.clear();
        return false;
    }
    face.valid = true;
    return true;
}

bool FontAtlas::LoadFace(Face& face, const std::vector<std::filesystem::path>& candidates,
                         std::string& loadedPath) {
    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (!std::filesystem::exists(candidate, ec)) {
            continue;
        }
        const std::string path = platform::PathToUtf8(candidate);
        if (LoadFaceFromFile(face, path)) {
            loadedPath = path;
            LogInfo("Loaded font: %s", path.c_str());
            return true;
        }
        LogWarn("Could not initialize font: %s", path.c_str());
    }
    return false;
}

bool FontAtlas::Load() {
    const std::filesystem::path fonts = platform::WindowsFontsDir();
    const std::vector<std::filesystem::path> regularCandidates = {
        fonts / L"msyh.ttc", fonts / L"msyh.ttf", fonts / L"simhei.ttf",
        fonts / L"segoeui.ttf"};
    const std::vector<std::filesystem::path> boldCandidates = {
        fonts / L"msyhbd.ttc", fonts / L"msyhbd.ttf", fonts / L"simhei.ttf",
        fonts / L"segoeui.ttf"};

    if (!LoadFace(faces_[0], regularCandidates, regularPath_)) {
        LogError("No usable UI font was found in %s", platform::PathToUtf8(fonts).c_str());
        return false;
    }

    if (!LoadFace(faces_[1], boldCandidates, boldPath_)) {
        LogWarn("No bold UI font available; reusing the regular font");
        faces_[1].data = faces_[0].data;
        const int offset = stbtt_GetFontOffsetForIndex(faces_[1].data.data(), 0);
        faces_[1].valid =
            stbtt_InitFont(&faces_[1].info, faces_[1].data.data(), offset < 0 ? 0 : offset) != 0;
        boldPath_ = regularPath_;
    }

    // Monospace face for the code editor. Consolas / Cascadia Mono carry the
    // programming glyphs we need; if neither exists, mirror the regular face
    // so code remains readable (including CJK fallback).
    const std::vector<std::filesystem::path> monoCandidates = {
        fonts / L"consola.ttf", fonts / L"CascadiaMono.ttf", fonts / L"cour.ttf",
        fonts / L"msyh.ttc"};
    if (!LoadFace(faces_[2], monoCandidates, monoPath_)) {
        faces_[2].data = faces_[0].data;
        const int offset = stbtt_GetFontOffsetForIndex(faces_[2].data.data(), 0);
        faces_[2].valid =
            stbtt_InitFont(&faces_[2].info, faces_[2].data.data(), offset < 0 ? 0 : offset) != 0;
        monoPath_ = regularPath_;
    }
    return faces_[0].valid;
}

bool FontAtlas::AllocateRegion(int width, int height, int& outX, int& outY) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (shelfX_ + width + 1 > kAtlasSize) {
        shelfX_ = 1;
        shelfY_ += shelfHeight_ + 1;
        shelfHeight_ = 0;
    }
    if (shelfY_ + height + 1 > kAtlasSize) {
        if (!atlasFull_) {
            atlasFull_ = true;
            LogError("Font atlas is full; some glyphs will not render");
        }
        return false;
    }
    outX = shelfX_;
    outY = shelfY_;
    shelfX_ += width + 1;
    shelfHeight_ = std::max(shelfHeight_, height);
    return true;
}

const GlyphInfo* FontAtlas::GetGlyph(int face, int pixelSize, uint32_t codepoint) {
    if (face < 0 || face > 2 || !faces_[face].valid || pixelSize <= 0) {
        return nullptr;
    }
    const uint64_t key = (static_cast<uint64_t>(face) << 56) |
                         (static_cast<uint64_t>(static_cast<uint32_t>(pixelSize)) << 32) |
                         codepoint;
    auto found = glyphs_.find(key);
    if (found != glyphs_.end()) {
        return &found->second.info;
    }

    Glyph glyph;
    glyph.info.valid = true;
    stbtt_fontinfo& info = faces_[face].info;
    const float scale = stbtt_ScaleForPixelHeight(&info, static_cast<float>(pixelSize));
    int advance = 0;
    int leftSideBearing = 0;
    stbtt_GetCodepointHMetrics(&info, static_cast<int>(codepoint), &advance, &leftSideBearing);
    glyph.info.advance = static_cast<float>(advance) * scale;

    if (codepoint == ' ' || codepoint == '\t' || codepoint == 0xA0) {
        auto [it, inserted] = glyphs_.emplace(key, std::move(glyph));
        (void)inserted;
        return &it->second.info;
    }

    int width = 0;
    int height = 0;
    int xoff = 0;
    int yoff = 0;
    unsigned char* bitmap =
        stbtt_GetCodepointBitmap(&info, scale, scale, static_cast<int>(codepoint), &width, &height,
                                 &xoff, &yoff);
    if (!bitmap || width <= 0 || height <= 0) {
        if (bitmap) {
            stbtt_FreeBitmap(bitmap, nullptr);
        }
        auto [it, inserted] = glyphs_.emplace(key, std::move(glyph));
        (void)inserted;
        return &it->second.info;
    }

    int atlasX = 0;
    int atlasY = 0;
    const int paddedWidth = width + 2;
    const int paddedHeight = height + 2;
    if (!AllocateRegion(paddedWidth, paddedHeight, atlasX, atlasY)) {
        stbtt_FreeBitmap(bitmap, nullptr);
        auto [it, inserted] = glyphs_.emplace(key, std::move(glyph));
        (void)inserted;
        return &it->second.info;
    }

    GlyphUpload upload;
    upload.x = atlasX;
    upload.y = atlasY;
    upload.width = paddedWidth;
    upload.height = paddedHeight;
    upload.pixels.assign(static_cast<size_t>(paddedWidth) * paddedHeight, 0);
    for (int row = 0; row < height; ++row) {
        std::memcpy(upload.pixels.data() + static_cast<size_t>(row + 1) * paddedWidth + 1,
                    bitmap + static_cast<size_t>(row) * width, static_cast<size_t>(width));
    }
    stbtt_FreeBitmap(bitmap, nullptr);
    uploads_.push_back(std::move(upload));

    glyph.info.hasBitmap = true;
    glyph.info.width = width;
    glyph.info.height = height;
    glyph.info.xoff = xoff;
    glyph.info.yoff = yoff;
    const float atlasSize = static_cast<float>(kAtlasSize);
    glyph.info.u0 = static_cast<float>(atlasX + 1) / atlasSize;
    glyph.info.v0 = static_cast<float>(atlasY + 1) / atlasSize;
    glyph.info.u1 = static_cast<float>(atlasX + 1 + width) / atlasSize;
    glyph.info.v1 = static_cast<float>(atlasY + 1 + height) / atlasSize;

    auto [it, inserted] = glyphs_.emplace(key, std::move(glyph));
    (void)inserted;
    return &it->second.info;
}

float FontAtlas::Measure(const std::string& text, int face, int pixelSize) const {
    // Mirror DrawList::AddText so layouts measured from Chinese literals match
    // the English text that is actually rendered.
    const char* mapped = TranslateUiText(text.c_str());
    if (mapped != text.c_str()) {
        const std::string translated(mapped);
        return MeasurePrefix(translated, translated.size(), face, pixelSize);
    }
    return MeasurePrefix(text, text.size(), face, pixelSize);
}

float FontAtlas::MeasurePrefix(const std::string& text, size_t bytes, int face,
                               int pixelSize) const {
    if (face < 0 || face > 2 || !faces_[face].valid || pixelSize <= 0) {
        return 0.0f;
    }
    const stbtt_fontinfo& info = faces_[face].info;
    const float scale = stbtt_ScaleForPixelHeight(&info, static_cast<float>(pixelSize));
    float width = 0.0f;
    int previous = 0;
    size_t index = 0;
    const size_t limit = std::min(bytes, text.size());
    while (index < limit) {
        const uint32_t cp = Utf8Decode(text, index);
        if (previous != 0) {
            width += static_cast<float>(stbtt_GetCodepointKernAdvance(
                         &info, previous, static_cast<int>(cp))) *
                     scale;
        }
        int advance = 0;
        int leftSideBearing = 0;
        stbtt_GetCodepointHMetrics(&info, static_cast<int>(cp), &advance, &leftSideBearing);
        width += static_cast<float>(advance) * scale;
        previous = static_cast<int>(cp);
    }
    return width;
}

float FontAtlas::Kerning(int face, int pixelSize, uint32_t previous, uint32_t codepoint) const {
    if (face < 0 || face > 2 || !faces_[face].valid || pixelSize <= 0) {
        return 0.0f;
    }
    const stbtt_fontinfo& info = faces_[face].info;
    const float scale = stbtt_ScaleForPixelHeight(&info, static_cast<float>(pixelSize));
    return static_cast<float>(stbtt_GetCodepointKernAdvance(
               &info, static_cast<int>(previous), static_cast<int>(codepoint))) *
           scale;
}

float FontAtlas::Ascent(int face, int pixelSize) const {
    if (face < 0 || face > 2 || !faces_[face].valid || pixelSize <= 0) {
        return 0.0f;
    }
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    stbtt_GetFontVMetrics(&faces_[face].info, &ascent, &descent, &lineGap);
    return static_cast<float>(ascent) *
           stbtt_ScaleForPixelHeight(&faces_[face].info, static_cast<float>(pixelSize));
}

float FontAtlas::Descent(int face, int pixelSize) const {
    if (face < 0 || face > 2 || !faces_[face].valid || pixelSize <= 0) {
        return 0.0f;
    }
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    stbtt_GetFontVMetrics(&faces_[face].info, &ascent, &descent, &lineGap);
    return static_cast<float>(descent) *
           stbtt_ScaleForPixelHeight(&faces_[face].info, static_cast<float>(pixelSize));
}

float FontAtlas::LineHeight(int face, int pixelSize) const {
    if (face < 0 || face > 2 || !faces_[face].valid || pixelSize <= 0) {
        return 0.0f;
    }
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    stbtt_GetFontVMetrics(&faces_[face].info, &ascent, &descent, &lineGap);
    return static_cast<float>(ascent - descent + lineGap) *
           stbtt_ScaleForPixelHeight(&faces_[face].info, static_cast<float>(pixelSize));
}

void FontAtlas::PrebakeAscii(int face, int pixelSize) {
    for (uint32_t cp = 32; cp <= 126; ++cp) {
        GetGlyph(face, pixelSize, cp);
    }
}

} // namespace intro
