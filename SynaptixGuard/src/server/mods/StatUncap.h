#pragma once
#include <stdint.h>

namespace SynaptixStatUncap {
    void Install();
    uint32_t GetStatCap(const char* key, uint32_t defaultCap);
}
