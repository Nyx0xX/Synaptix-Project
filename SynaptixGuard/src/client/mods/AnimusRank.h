#pragma once

namespace Mods {
namespace AnimusRank {

    // Initializes the hook to override CAnimus::GetGrade()
    void Init();

    // Applies settings received from the server
    void ApplyServerRankings(const char* data, int size);

} // namespace AnimusRank
} // namespace Mods
