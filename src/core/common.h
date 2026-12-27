#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace intro {

constexpr float kPi = 3.14159265358979323846f;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    float right() const { return x + w; }
    float bottom() const { return y + h; }
    Vec2 center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    bool empty() const { return w <= 0.0f || h <= 0.0f; }

    bool contains(float px, float py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
    bool contains(Vec2 p) const { return contains(p.x, p.y); }

    Rect inset(float amount) const {
        return {x + amount, y + amount, w - amount * 2.0f, h - amount * 2.0f};
    }
    Rect inset(float left, float top, float rightAmount, float bottomAmount) const {
        return {x + left, y + top, w - left - rightAmount, h - top - bottomAmount};
    }
    Rect intersect(const Rect& other) const {
        const float nx = std::max(x, other.x);
        const float ny = std::max(y, other.y);
        const float nr = std::min(right(), other.right());
        const float nb = std::min(bottom(), other.bottom());
        return {nx, ny, std::max(0.0f, nr - nx), std::max(0.0f, nb - ny)};
    }
};

struct Color {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 255;
};

constexpr Color Hex(uint32_t rgb, uint8_t alpha = 255) {
    return {static_cast<uint8_t>((rgb >> 16) & 0xFF),
            static_cast<uint8_t>((rgb >> 8) & 0xFF),
            static_cast<uint8_t>(rgb & 0xFF), alpha};
}

constexpr uint32_t PackColor(Color c) {
    return static_cast<uint32_t>(c.r) | (static_cast<uint32_t>(c.g) << 8) |
           (static_cast<uint32_t>(c.b) << 16) | (static_cast<uint32_t>(c.a) << 24);
}

inline Color Mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto mix = [t](uint8_t x, uint8_t y) {
        return static_cast<uint8_t>(std::lround(static_cast<float>(x) +
                                                (static_cast<float>(y) - x) * t));
    };
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a)};
}

inline Color WithAlpha(Color c, uint8_t alpha) {
    c.a = alpha;
    return c;
}

inline float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

// Small animation helpers shared by the menus and popups.
inline float EaseOutCubic(float t) {
    t = Clamp01(t);
    const float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

// Moves a 0..1 progress value toward target, taking `seconds` to cross the
// whole range regardless of the frame time.
inline float Approach(float current, float target, float dt, float seconds) {
    if (seconds <= 0.0f || dt <= 0.0f) {
        return current;
    }
    const float step = dt / seconds;
    if (current < target) {
        return std::min(target, current + step);
    }
    return std::max(target, current - step);
}

// Multiplies an existing color's alpha by an animation opacity in 0..1.
inline Color WithOpacity(Color c, float opacity) {
    c.a = static_cast<uint8_t>(
        std::lround(static_cast<float>(c.a) * Clamp01(opacity)));
    return c;
}

// ---------------------------------------------------------------------------
// UTF-8 helpers. The whole UI uses UTF-8 strings; Win32 boundaries convert.
// ---------------------------------------------------------------------------

inline uint32_t Utf8Decode(std::string_view text, size_t& index) {
    if (index >= text.size()) {
        return 0;
    }
    const auto c0 = static_cast<unsigned char>(text[index]);
    if (c0 < 0x80) {
        ++index;
        return c0;
    }
    auto continuation = [&](size_t at) {
        return at < text.size() &&
               (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80;
    };
    if ((c0 & 0xE0) == 0xC0 && continuation(index + 1)) {
        const uint32_t cp = ((c0 & 0x1Fu) << 6) |
                            (static_cast<unsigned char>(text[index + 1]) & 0x3Fu);
        index += 2;
        return cp;
    }
    if ((c0 & 0xF0) == 0xE0 && continuation(index + 1) && continuation(index + 2)) {
        const uint32_t cp = ((c0 & 0x0Fu) << 12) |
                            ((static_cast<unsigned char>(text[index + 1]) & 0x3Fu) << 6) |
                            (static_cast<unsigned char>(text[index + 2]) & 0x3Fu);
        index += 3;
        return cp;
    }
    if ((c0 & 0xF8) == 0xF0 && continuation(index + 1) && continuation(index + 2) &&
        continuation(index + 3)) {
        const uint32_t cp = ((c0 & 0x07u) << 18) |
                            ((static_cast<unsigned char>(text[index + 1]) & 0x3Fu) << 12) |
                            ((static_cast<unsigned char>(text[index + 2]) & 0x3Fu) << 6) |
                            (static_cast<unsigned char>(text[index + 3]) & 0x3Fu);
        index += 4;
        return cp;
    }
    ++index;
    return 0xFFFD;
}

inline std::string Utf8Encode(uint32_t cp) {
    std::string out;
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

inline size_t Utf8PrevIndex(std::string_view text, size_t index) {
    if (index == 0 || text.empty()) {
        return 0;
    }
    --index;
    while (index > 0 && (static_cast<unsigned char>(text[index]) & 0xC0) == 0x80) {
        --index;
    }
    return index;
}

inline size_t Utf8NextIndex(std::string_view text, size_t index) {
    if (index >= text.size()) {
        return text.size();
    }
    size_t at = index;
    (void)Utf8Decode(text, at);
    return at;
}

inline std::string TrimAscii(std::string value) {
    auto isSpace = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    size_t begin = 0;
    while (begin < value.size() && isSpace(static_cast<unsigned char>(value[begin]))) {
        ++begin;
    }
    size_t end = value.size();
    while (end > begin && isSpace(static_cast<unsigned char>(value[end - 1]))) {
        --end;
    }
    return value.substr(begin, end - begin);
}

inline std::string ToLowerAscii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return value;
}

inline bool ContainsCaseInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > haystack.size()) {
        return false;
    }
    auto lower = [](char c) -> char {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    };
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (lower(haystack[i + j]) != lower(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

} // namespace intro
