#pragma once

namespace Mods {
namespace UpgradeRateAndProtection {

static constexpr int kUpgradeGradeCount = 12;
static constexpr int kNativeMaxUpgradeGrade = 10;

// Maps raw item grade to the custom upgrade table index [0..11].
// Unknown or out-of-range grades (negative or >= 12, including legacy Grade 18)
// fall back safely to Grade 0.
inline int ClampUpgradeTableGrade(int rawGrade) {
  return (rawGrade >= 0 && rawGrade < kUpgradeGradeCount) ? rawGrade : 0;
}

// Clamps raw item grade to [0..10] strictly for native ZoneServer pc_UpgradeItem
// table indexing (s_dwItemUpgSucRate[11][7] / s_dwItemMissRate[11][7] /
// s_dwTalikMissRate[11][7]) to prevent out-of-bounds stack reads on Grade >= 11.
inline char ClampNativeUpgradeGrade(char rawGrade) {
  int g = static_cast<int>(rawGrade);
  if (g < 0)
    return 0;
  if (g > kNativeMaxUpgradeGrade)
    return static_cast<char>(kNativeMaxUpgradeGrade);
  return rawGrade;
}

void Install();

} // namespace UpgradeRateAndProtection
} // namespace Mods
