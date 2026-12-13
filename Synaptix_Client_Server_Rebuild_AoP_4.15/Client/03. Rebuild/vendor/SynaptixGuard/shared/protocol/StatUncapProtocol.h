#pragma once
#include <cstdint>
#include <cstddef>

#pragma pack(push, 1)

// ============================================================================
// SYNAPTIX 32-BIT STAT UNCAP WIRE PROTOCOL DEFINITIONS
// Replaces historical 16-bit payload truncations with full 32-bit fields
// ============================================================================

// [11,3] MaxHFSP - 12 bytes (Native: 6 bytes)
struct _max_hfsp_zocl_32 {
    uint32_t dwMaxHP;
    uint32_t dwMaxFP;
    uint32_t dwMaxST;
};
static_assert(sizeof(_max_hfsp_zocl_32) == 12, "_max_hfsp_zocl_32 must be 12 bytes");

// [11,2] Recover - 16 bytes (Native: 8 bytes)
struct _recover_zocl_32 {
    uint32_t dwHP;
    uint32_t dwFP;
    uint32_t dwST;
    uint32_t dwDP;
};
static_assert(sizeof(_recover_zocl_32) == 16, "_recover_zocl_32 must be 16 bytes");

// [11,133] AlterMaxDP - 4 bytes (Native: 2 bytes)
struct _max_dp_zocl_32 {
    uint32_t dwMaxDP;
};
static_assert(sizeof(_max_dp_zocl_32) == 4, "_max_dp_zocl_32 must be 4 bytes");

// [11,14] AlterHPInform - 4 bytes (Native: 2 bytes)
struct _alter_hp_inform_zocl_32 {
    uint32_t dwHP;
};
static_assert(sizeof(_alter_hp_inform_zocl_32) == 4, "_alter_hp_inform_zocl_32 must be 4 bytes");

// [11,12] AlterSPInform - 4 bytes (Native: 2 bytes)
struct _alter_sp_inform_zocl_32 {
    uint32_t dwNewSP;
};
static_assert(sizeof(_alter_sp_inform_zocl_32) == 4, "_alter_sp_inform_zocl_32 must be 4 bytes");

// [17,13] SetHPInform - 4 bytes (Native: 2 bytes)
struct _set_hp_inform_zocl_32 {
    uint32_t dwHP;
};
static_assert(sizeof(_set_hp_inform_zocl_32) == 4, "_set_hp_inform_zocl_32 must be 4 bytes");

// [17,14] SetSPInform - 4 bytes (Native: 2 bytes)
struct _set_sp_inform_zocl_32 {
    uint32_t dwSP;
};
static_assert(sizeof(_set_sp_inform_zocl_32) == 4, "_set_sp_inform_zocl_32 must be 4 bytes");

// ============================================================================
// COMBAT DAMAGE UNCAP WIRE STRUCTURES (Phase 2)
// ============================================================================

// Widened DamList element: 14 bytes (Native: 10 bytes)
struct _attack_dam_list_t_32 {
    uint8_t  byDstID;         // +0: Entity type
    uint32_t dwDstSerial;     // +1: Entity serial (4 bytes)
    uint32_t dwDamage;        // +5: Damage (4 bytes, Native was uint16_t)
    uint8_t  bActive;         // +9: Weapon-active success flag (1 byte)
    uint32_t dwActiveDamage;  // +10: Active damage (4 bytes, Native was uint16_t)
};
static_assert(sizeof(_attack_dam_list_t_32) == 14, "_attack_dam_list_t_32 must be 14 bytes");

// [5,7] Normal Attack Result Header (11 bytes)
struct _attack_gen_result_zocl_header_32 {
    uint8_t  byAtterID;       // +0
    uint32_t dwAtterSerial;   // +1
    uint8_t  byAttackPart;    // +5
    uint16_t wBulletIndex;    // +6
    uint8_t  bCritical;       // +8
    uint8_t  bWPActive;       // +9
    uint8_t  byListNum;       // +10
};
static_assert(sizeof(_attack_gen_result_zocl_header_32) == 11, "Header must be 11 bytes");

// [5,8] Skill Attack Result Header (19 bytes)
struct _attack_skill_result_zocl_header_32 {
    uint8_t  byAtterID;       // +0
    uint32_t dwAtterSerial;   // +1
    uint8_t  byEffectCode;    // +5
    uint16_t wSkillIndex;     // +6
    uint8_t  bySkillLv;       // +8
    uint8_t  byAttackPart;    // +9
    uint16_t wBulletIndex;    // +10
    uint8_t  bCritical;       // +12
    int16_t  zAttackPos[2];   // +13
    uint8_t  bWPActive;       // +17
    uint8_t  byListNum;       // +18
};
static_assert(sizeof(_attack_skill_result_zocl_header_32) == 19, "Header must be 19 bytes");

// [5,9] Force Attack Result Header (15 bytes)
struct _attack_force_result_zocl_header_32 {
    uint8_t  byAtterID;       // +0
    uint32_t dwAtterSerial;   // +1
    uint8_t  byForceIndex;    // +5
    uint8_t  byForceLv;       // +6
    int16_t  zAreaPos[2];     // +7
    uint8_t  byAttackPart;    // +11
    uint8_t  bCritical;       // +12
    uint8_t  bWPActive;       // +13
    uint8_t  byListNum;       // +14
};
static_assert(sizeof(_attack_force_result_zocl_header_32) == 15, "Header must be 15 bytes");

// [5,25] Self-Destruct Attack Result Header (10 bytes)
struct _attack_selfdestruct_result_zocl_header_32 {
    uint8_t  byAtterID;       // +0
    uint32_t dwAtterSerial;   // +1
    uint8_t  byAttackPart;    // +5
    uint16_t wBulletIndex;    // +6
    uint8_t  bCritical;       // +8
    uint8_t  byListNum;       // +9
};
static_assert(sizeof(_attack_selfdestruct_result_zocl_header_32) == 10, "Header must be 10 bytes");

#pragma pack(pop)
