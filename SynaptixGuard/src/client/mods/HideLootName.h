#pragma once

namespace Mods {
namespace HideLootName {

// Maximum characters in the replacement string (excluding null terminator)
constexpr int MAX_NAME_LENGTH = 31;
// Buffer size for the replacement string storage
constexpr int REPLACEMENT_BUFFER_SIZE = 64;

void Init();
void OnPacket(unsigned short opcode, const char* data, int size);
bool IsActive();

} // namespace HideLootName
} // namespace Mods
