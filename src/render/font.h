#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "stb_truetype.h"

namespace intro {

struct GlyphInfo {
    bool valid = false;
    bool hasBitmap = false;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    int width = 0;
    int height = 0;
    int xoff = 0;
    int yoff = 0;
    float advance = 0.0f;
};

struct GlyphUpload {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
};

class FontAtlas {
public:
    static constexpr int kAtlasSize = 2048;
    // Face 0 = UI regular, face 1 = UI bold, face 2 = monospace for the code
    // editor (falls back to face 0's glyphs when no monospace font is found).
    static constexpr int kFaceRegular = 0;
    static constexpr int kFaceBold = 1;
    static constexpr int kFaceMono = 2;

    bool Load();
    bool valid() const { return faces_[0].valid; }

    const GlyphInfo* GetGlyph(int face, int pixelSize, uint32_t codepoint);
    float Measure(const std::string& text, int face, int pixelSize) const;
    float MeasurePrefix(const std::string& text, size_t bytes, int face, int pixelSize) const;
    float Kerning(int face, int pixelSize, uint32_t previous, uint32_t codepoint) const;
    float Ascent(int face, int pixelSize) const;
    float Descent(int face, int pixelSize) const;
    float LineHeight(int face, int pixelSize) const;

    void PrebakeAscii(int face, int pixelSize);

    std::vector<GlyphUpload>& Uploads() { return uploads_; }
    const std::vector<GlyphUpload>& Uploads() const { return uploads_; }
    void ClearUploads() { uploads_.clear(); }

    const std::string& RegularFontPath() const { return regularPath_; }
    const std::string& BoldFontPath() const { return boldPath_; }
    const std::string& MonoFontPath() const { return monoPath_; }

private:
    struct Face {
        std::vector<unsigned char> data;
        stbtt_fontinfo info{};
        bool valid = false;
    };

    struct Glyph {
        GlyphInfo info;
    };

    bool LoadFace(Face& face, const std::vector<std::filesystem::path>& candidates,
                  std::string& loadedPath);
    bool LoadFaceFromFile(Face& face, const std::string& path);
    bool AllocateRegion(int width, int height, int& outX, int& outY);

    Face faces_[3];
    std::unordered_map<uint64_t, Glyph> glyphs_;
    std::vector<GlyphUpload> uploads_;
    int shelfX_ = 1;
    int shelfY_ = 1;
    int shelfHeight_ = 0;
    bool atlasFull_ = false;
    std::string regularPath_;
    std::string boldPath_;
    std::string monoPath_;
};

} // namespace intro
