#pragma once
#include "mods/windows/WindowModule.h"
#include <cstddef>

namespace Mods { namespace Windows {

const ModuleDescriptor* const* AllModules(size_t& count);

} }
