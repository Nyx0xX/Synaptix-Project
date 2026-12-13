#pragma once
#include <algorithm>
#include <cstddef>
#include <cstring>

namespace UI { namespace ChatEmotes {

inline constexpr int Count = 12;
inline constexpr int Columns = 6;
inline constexpr int Rows = 2;
inline constexpr int InlineSize = 26;
inline constexpr int BubbleSize = 30;
inline constexpr int PickerCell = 30;
inline constexpr int PickerIcon = 24;
inline constexpr int TriggerSize = 18;

inline constexpr const char* Tokens[Count] = {
    ":heh:", ":bleh:", ":ez:", ":sip:", ":uwu:", ":bonk:",
    ":sob:", ":sus:", ":clown:", ":panik:", ":rip:", ":gg:"
};

inline constexpr const char* Names[Count] = {
    "Heh (:heh:)", "Bleh (:bleh:)", "EZ (:ez:)", "Sip (:sip:)",
    "Uwu (:uwu:)", "Bonk (:bonk:)", "Sob (:sob:)", "Sus (:sus:)",
    "Clown (:clown:)", "Panik (:panik:)", "RIP (:rip:)", "GG (:gg:)"
};

struct Alias { const char* token; int id; };
inline constexpr Alias Aliases[] = {
    {":smile:", 0}, {":grin:", 1}, {":cool:", 2}, {":heart:", 4}, {":love:", 4},
    {":angry:", 5}, {":sad:", 6}, {":cry:", 6}, {":surprise:", 9}, {":sleep:", 10},
    {":wink:", 11}, {":laugh:", 11}
};

// Matches primary tokens and legacy aliases starting at src[0].
inline bool MatchToken(const char* src, size_t remaining, int& id, size_t& len) {
    if (!src || remaining < 4 || src[0] != ':') return false;
    for (int i = 0; i < Count; ++i) {
        const size_t n = std::strlen(Tokens[i]);
        if (n <= remaining && std::memcmp(src, Tokens[i], n) == 0) {
            id = i; len = n; return true;
        }
    }
    for (const Alias& a : Aliases) {
        const size_t n = std::strlen(a.token);
        if (n <= remaining && std::memcmp(src, a.token, n) == 0) {
            id = a.id; len = n; return true;
        }
    }
    return false;
}

inline bool ContainsToken(const char* src, size_t len) {
    if (!src || !len) return false;
    for (size_t i = 0; i < len; ++i) {
        if (src[i] != ':') continue;
        int id = 0; size_t matched = 0;
        if (MatchToken(src + i, len - i, id, matched)) return true;
    }
    return false;
}

// Computes crisp per-row vertical placement inside CGUITextBoard without inflating
// spacing between plain text lines. Unused/clipped rows receive visible[i] = false.
inline void LayoutRows(int yTop, int boardH, int fontH, int spacing, int emoteSize,
                       bool bottomAnchor, bool atBottom, const bool* hasEmote,
                       int count, int* outTop, int* outH, bool* outVisible) {
    if (!hasEmote || !outTop || !outH || !outVisible || count <= 0 || boardH <= 0) return;
    const int baseH = (std::max)(1, fontH + spacing);
    const int emoteH = (std::max)(baseH, emoteSize + 4);
    for (int i = 0; i < count; ++i) {
        outH[i] = hasEmote[i] ? emoteH : baseH;
        outVisible[i] = false;
        outTop[i] = 0;
    }
    if (bottomAnchor && atBottom) {
        int cursor = yTop + boardH;
        for (int i = count - 1; i >= 0; --i) {
            const int top = cursor - outH[i];
            if (top < yTop - 2) break;
            outTop[i] = top;
            outVisible[i] = true;
            cursor = top;
        }
        return;
    }
    int cursor = yTop;
    const int yBottom = yTop + boardH;
    for (int i = 0; i < count; ++i) {
        if (cursor + outH[i] > yBottom + 2) break;
        outTop[i] = cursor;
        outVisible[i] = true;
        cursor += outH[i];
    }
}

inline void AtlasUv(int id, int atlasW, int atlasH, float& u0, float& v0, float& u1, float& v1) {
    const int clamped = (id >= 0 && id < Count) ? id : 0;
    const float cw = atlasW > 0 ? static_cast<float>(atlasW) / Columns : 128.0f;
    const float ch = atlasH > 0 ? static_cast<float>(atlasH) / Rows : 128.0f;
    const float aw = atlasW > 0 ? static_cast<float>(atlasW) : cw * Columns;
    const float ah = atlasH > 0 ? static_cast<float>(atlasH) : ch * Rows;
    const float col = static_cast<float>(clamped % Columns);
    const float row = static_cast<float>(clamped / Columns);
    u0 = (col * cw + 0.5f) / aw;
    v0 = (row * ch + 0.5f) / ah;
    u1 = ((col + 1.0f) * cw - 0.5f) / aw;
    v1 = ((row + 1.0f) * ch - 0.5f) / ah;
}

} }
