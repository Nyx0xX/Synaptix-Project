#pragma once
#include <array>
#include <cstdint>
#include <cstring>
namespace Addresses { namespace NativeFont {
// RF 4.15: sub_8EDD00 (.c:771347) copies a face into font+8, max 80 bytes.
// sub_8AE050 (.c:727553) uses this object for normal text; the following
// two objects use the dedicated 010.TTF symbol face and must remain native.
inline constexpr uintptr_t FaceSetterRva = 0x4EDD00, PrimaryFontRva = 0x251E3A8;
inline constexpr uintptr_t SymbolFontRva = 0x251F398, LargeSymbolFontRva = 0x251EBA0;
inline constexpr uintptr_t CharsetRva = 0x7D4708, CacheReadyRva = 0x251E3A4;
inline constexpr std::array<unsigned char,16> FaceSetterBytes{{0x8b,0x44,0x24,0x04,0x85,0xc0,0x74,0x0f,0x6a,0x50,0x50,0x83,0xc1,0x08,0x51,0xe8}};
// Scope is the current Philippines/Latin Tahoma path (sub_761550,
// .c:560878-560924). Other locales keep their original glyph coverage.
inline bool UseReplacement(uintptr_t object, uintptr_t imageBase, unsigned charset, const char* source, bool enabled) {
    return enabled && object == imageBase + PrimaryFontRva && charset == 1 && source && std::strcmp(source,"Tahoma") == 0;
}
} }
