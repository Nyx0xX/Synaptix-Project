#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace UIConfigProtocol {
constexpr uint16_t Version = 1;
constexpr size_t MaxBody = 16384;
constexpr uint16_t MaxRecords = 64;
constexpr char Capability[] = "@UIConfig/1";
constexpr char Feature[] = "RecreateLobby";
constexpr std::array<size_t, 6> Limits{{128, 128, 256, 48, 48, 48}};
constexpr std::array<const char*, 6> Defaults{{"Reforged Faith Online", "Episode 1: Ether of Heaven",
    "A covenant above Novus.", "START", "CREDITS", "EXIT"}};
#pragma pack(push, 1)
struct Request { uint16_t version; uint16_t reserved; };
struct Reply { uint16_t version; uint16_t count; uint32_t generation; uint32_t flags; };
struct Record { char feature[32]; uint16_t field; uint16_t bytes; };
#pragma pack(pop)
static_assert(sizeof(Request) == 4 && sizeof(Reply) == 12 && sizeof(Record) == 36, "UI config packing");
static_assert(offsetof(Record, field) == 32 && offsetof(Record, bytes) == 34, "UI config offsets");
struct LobbyText {
    std::array<std::string, 6> text;
    uint32_t generation = 1;
    uint32_t flags = 1;
    LobbyText() { for (size_t i = 0; i < text.size(); ++i) text[i] = Defaults[i]; }
};
// Strict UTF-8 scalar validation; reject control characters even on unknown fields.
inline bool PlainText(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<uint8_t>(s[i++]);
        uint32_t cp = c, minimum = 0; size_t extra = 0;
        if (c >= 0xC2 && c <= 0xDF) { cp = c & 31; extra = 1; minimum = 0x80; }
        else if (c >= 0xE0 && c <= 0xEF) { cp = c & 15; extra = 2; minimum = 0x800; }
        else if (c >= 0xF0 && c <= 0xF4) { cp = c & 7; extra = 3; minimum = 0x10000; }
        else if (c >= 0x80) return false;
        if (extra > s.size() - i) return false;
        while (extra--) {
            const auto next = static_cast<uint8_t>(s[i++]);
            if ((next & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (next & 63);
        }
        if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) ||
            cp < 32 || (cp >= 0x7F && cp <= 0x9F)) return false;
    }
    return true;
}
inline bool ValidField(size_t i, const std::string& value) {
    return i < Limits.size() && value.size() <= Limits[i] && PlainText(value) &&
        (i == 2 || value.find_first_not_of(' ') != std::string::npos);
}
inline bool ValidName(const char* name, size_t& length) {
    length = 0; while (length < 32 && name[length]) ++length;
    if (length == 0 || length == 32 || name[0] < 'A' || name[0] > 'Z') return false;
    for (size_t i = 1; i < length; ++i)
        if (!((name[i] >= 'A' && name[i] <= 'Z') || (name[i] >= 'a' && name[i] <= 'z') ||
            (name[i] >= '0' && name[i] <= '9'))) return false;
    for (size_t i = length; i < 32; ++i) if (name[i]) return false;
    return true;
}
inline bool Decode(const char* data, size_t size, LobbyText& out) {
    if (!data || size < sizeof(Reply) || size > MaxBody) return false;
    Reply head{}; std::memcpy(&head, data, sizeof(head));
    if (head.version != Version || head.count > MaxRecords || !head.generation || (head.flags & ~1u)) return false;
    LobbyText candidate; candidate.generation = head.generation; candidate.flags = head.flags;
    size_t offset = sizeof(head); unsigned found = 0;
    std::set<std::pair<std::string, uint16_t>> seen;
    for (uint16_t i = 0; i < head.count; ++i) {
        if (size - offset < sizeof(Record)) return false;
        Record rec{}; std::memcpy(&rec, data + offset, sizeof(rec)); offset += sizeof(rec);
        size_t nameLength = 0;
        if (!ValidName(rec.feature, nameLength) || !rec.field || rec.bytes > 256 || rec.bytes > size - offset) return false;
        const std::string name(rec.feature, nameLength), value(data + offset, rec.bytes); offset += rec.bytes;
        if (!seen.emplace(name, rec.field).second || !PlainText(value)) return false;
        if (name == Feature && rec.field <= 6) {
            const size_t index = rec.field - 1;
            if (!ValidField(index, value)) return false;
            candidate.text[index] = value; found |= 1u << index;
        }
    }
    if (offset != size || found != 63) return false;
    out = std::move(candidate); return true;
}
inline std::vector<char> Encode(const LobbyText& value) {
    for (size_t i = 0; i < 6; ++i) if (!ValidField(i, value.text[i])) return {};
    if (!value.generation || (value.flags & ~1u)) return {};
    Reply head{Version, 6, value.generation, value.flags};
    std::vector<char> bytes(sizeof(head)); std::memcpy(bytes.data(), &head, sizeof(head));
    for (size_t i = 0; i < 6; ++i) {
        Record rec{}; std::memcpy(rec.feature, Feature, sizeof(Feature));
        rec.field = static_cast<uint16_t>(i + 1); rec.bytes = static_cast<uint16_t>(value.text[i].size());
        const auto start = bytes.size(); bytes.resize(start + sizeof(rec));
        std::memcpy(bytes.data() + start, &rec, sizeof(rec));
        bytes.insert(bytes.end(), value.text[i].begin(), value.text[i].end());
    }
    return bytes;
}
// A content-only connection must never erase another connection's IP session.
enum class SessionRole { Unknown, General, UIContent };
inline bool ClearsSession(SessionRole role) { return role == SessionRole::General; }
}
