-- =========================================================
-- Synaptix — Upgrade Rate & Protection
-- =========================================================
-- This mod is a proprietary work of Synaptix.
-- Licensed for use by authorized Synaptix users only.
-- Unauthorized distribution or modification is prohibited.
-- =========================================================
--
-- Overrides the native upgrade success/destroy/downgrade
-- rates per item grade (0-11) and upgrade level (+1..+7).
--
-- Each grade entry provides 7 rate sets, one per level:
--   { success%, destroy%, downgrade% }
--
--   success%   = probability upgrade succeeds
--   destroy%   = probability item is destroyed on failure
--   downgrade% = probability item downgrades on failure
--   remainder  = fallthrough → item destroyed
--
-- Example (Grade 0 → +1): { 25.0, 0, 100 }
--   25% success, 75% failure.
--   On failure: 0% destroy → 100% downgrade.
-- =========================================================

Mod_UpgradeRateAndProtection = {
    Enabled = true,

    Grades = {
        -- Grade 0
        [0]  = { {25.0,  0,100}, {18.8,  0,100}, {12.5,  0,100}, { 6.2,  0,100}, { 2.5, 16, 80}, { 1.2, 32, 60}, { 0.0, 64, 20} },
        -- Grade 1
        [1]  = { {25.0,  0,100}, {18.8,  0,100}, {12.5, 12, 76}, { 6.2, 16, 68}, { 2.5, 30, 40}, { 1.2, 44, 12}, { 0.0, 68,  5} },
        -- Grade 2
        [2]  = { {25.0,  0,100}, {18.8,  0,100}, {12.5,  0,100}, { 6.2, 10, 80}, { 2.5, 23, 55}, { 1.2, 35, 30}, { 0.0, 58,  5} },
        -- Grade 3
        [3]  = { {25.0,  0,100}, {18.8,  8, 70}, {12.5, 11, 55}, { 6.2, 15, 40}, { 2.5, 24,  5}, { 1.2, 33,  5}, { 0.0, 46,  5} },
        -- Grade 4
        [4]  = { { 8.2, 24,100}, { 6.2, 39, 27}, { 4.1, 62,  5}, { 2.1, 68,  5}, { 1.2, 75,  5}, { 0.4, 82,  5}, { 0.0, 90,  5} },
        -- Grade 5
        [5]  = { {16.0, 70,100}, {12.0, 77, 57}, { 8.0, 85, 36}, { 4.0, 93, 14}, { 2.4,100,  5}, { 0.8,100,  5}, { 0.0,100,  5} },
        -- Grade 6
        [6]  = { {12.8, 49,100}, { 9.6, 62, 49}, { 6.4, 76, 24}, { 3.2, 84,  5}, { 1.9, 92,  5}, { 0.6,100,  5}, { 0.0,100,  5} },
        -- Grade 7
        [7]  = { {10.2, 34,100}, { 7.7, 49, 39}, { 5.1, 69,  9}, { 2.6, 76,  5}, { 1.5, 83,  5}, { 0.5, 91,  5}, { 0.0,100,  5} },
        -- Grade 8
        [8]  = { {20.0,100,100}, {15.0,100, 64}, {10.0,100, 46}, { 5.0,100, 28}, { 3.0,100,  5}, { 1.0,100,  5}, { 0.0,100,  5} },
        -- Grade 9
        [9]  = { { 6.6, 17,100}, { 4.9, 32, 13}, { 3.3, 56,  5}, { 1.6, 61,  5}, { 1.0, 67,  5}, { 0.3, 74,  5}, { 0.0, 81,  5} },
        -- Grade 10
        [10] = { { 5.2, 12,100}, { 3.9, 25,  5}, { 2.6, 50,  5}, { 1.3, 55,  5}, { 0.8, 61,  5}, { 0.2, 67,  5}, { 0.0, 73,  5} },
        -- Grade 11 (Mythic / Absolute Zero)
        [11] = { { 4.1, 15,100}, { 3.1, 30,  5}, { 2.1, 55,  5}, { 1.0, 60,  5}, { 0.6, 66,  5}, { 0.1, 72,  5}, { 0.0, 78,  5} },
    },

    -- Protection system (prevents item destruction/downgrade on failure)
    Protection = {
        Enabled = true,
        ConsumeItem = true,

        AntiDestroy  = nil,   -- prevents item destruction (e.g. "irjad01")
        AntiDowngrade = nil,  -- prevents item downgrade (e.g. "irjad01")
    },
}
