//! Combat columns of the native `.dat` records, read by byte offset.
//!
//! Each struct is a partial view of the MSVC x64 record of the same name in
//! `ZoneServer_Regular_1_0_x64 (Default).exe.h`. The number after `@` is the native field offset
//! (`_base_fld` takes the first 68 bytes).

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::read_fixed_cstr;

use crate::m5_tables::_cont_param_list;
use crate::tables::GameDataTables;

/// A little-endian value at a fixed offset. Reads past the end of the row give zero.
pub trait NativeField: Sized {
    fn read(row: &[u8], off: usize) -> Self;
}

macro_rules! native_int {
    ($($t:ty),*) => {$(
        impl NativeField for $t {
            fn read(row: &[u8], off: usize) -> Self {
                const N: usize = std::mem::size_of::<$t>();
                let mut raw = [0u8; N];
                if let Some(src) = row.get(off..off + N) {
                    raw.copy_from_slice(src);
                }
                <$t>::from_le_bytes(raw)
            }
        }
    )*};
}
native_int!(i32, u32, u64);

impl NativeField for f32 {
    /// NaN and infinity never reach the formulas.
    fn read(row: &[u8], off: usize) -> Self {
        let value = f32::from_bits(u32::read(row, off));
        if value.is_finite() {
            value
        } else {
            0.0
        }
    }
}

impl<T: NativeField, const N: usize> NativeField for [T; N] {
    fn read(row: &[u8], off: usize) -> Self {
        std::array::from_fn(|i| T::read(row, off + i * std::mem::size_of::<T>()))
    }
}

/// `char[64]`.
impl NativeField for String {
    fn read(row: &[u8], off: usize) -> Self {
        row.get(off..off + 64)
            .map(|raw| read_fixed_cstr(raw).trim().to_string())
            .unwrap_or_default()
    }
}

macro_rules! native_row {
    ($(#[$meta:meta])* $name:ident, $size:literal, { $($(#[$fmeta:meta])* $field:ident: $t:ty = $off:literal),* $(,)? }) => {
        $(#[$meta])*
        #[derive(Debug, Clone, PartialEq)]
        pub struct $name {
            pub m_dwIndex: u32,
            $($(#[$fmeta])* pub $field: $t,)*
        }

        impl $name {
            pub const SIZE: usize = $size;

            pub fn decode(row: &[u8]) -> Option<Self> {
                (row.len() >= Self::SIZE).then(|| Self::read(row))
            }

            fn read(row: &[u8]) -> Self {
                Self {
                    m_dwIndex: u32::read(row, 0),
                    $($field: NativeField::read(row, $off),)*
                }
            }
        }

        /// Every field zero or empty.
        impl Default for $name {
            fn default() -> Self {
                Self::read(&[])
            }
        }
    };
}

native_row! {
    /// `_UNmannedminer_fld` (520 B): a mining machine that a player puts on a vein.
    UnmannedMinerRow, 520, {
        m_nLevelLim: i32 = 328,
        m_nDefFc: i32 = 360,
        m_fDefGap: f32 = 364,
        m_fDefFacing: f32 = 368,
        m_nMaxHP: i32 = 388,
    }
}

native_row!(
    /// `_PotionItem_fld` (item table 13).
    PotionRow, 664, {
        /// Strength among potions of the same kind.
        m_nPotionCheck: i32 = 340,
        /// 0 always, 1 only in peace mode, 2 only in battle mode, 3 only when dead.
        m_nUseState: i32 = 344,
        m_strTargetEff: String = 348,
        /// Milliseconds.
        m_fActDelay: f32 = 412,
        m_nDelayType: i32 = 416,
        m_nUseRange: i32 = 420,
        m_nLevelLim: i32 = 424,
        m_nUpLevelLim: i32 = 428,
        m_nPotionLim: i32 = 432,
        m_nMapCode: [i32; 5] = 436,
        m_strEffCode: String = 492,
        m_nEffArea: i32 = 556,
        m_nEffAreaVal: i32 = 560,
        m_nUsePCCash: i32 = 656,
    }
);

native_row!(
    /// `_skill_fld` of `PotionItemEffect.dat`. Only the values of the first level are used.
    PotionEffectRow, 1168, {
        /// One digit each: oneself, same race, enemy.
        m_strActableDst: String = 412,
        m_nTempEffectType: i32 = 884,
        m_fTempValue: f32 = 892,
        m_nContEffectType: i32 = 920,
        m_nEffLimType: i32 = 924,
        m_nEffLimType2: i32 = 928,
        m_nContEffectSec: i32 = 1116,
    }
);

native_row!(
    /// `_DfnEquipItem_fld`: tables 0-5 (armour and shield) and, with the same layout up to the
    /// effects, 7 (cloak).
    DfnEquipRow, 540, {
        m_nFixPart: i32 = 212,
        m_nLevelLim: i32 = 284,
        m_nGASpd: i32 = 364,
        /// Fire, water, soil, wind.
        m_fTol: [f32; 4] = 372,
        m_fDefFc: f32 = 388,
        m_nDefence_DP: i32 = 392,
        m_nMaxDP: i32 = 396,
        m_fDefGap: f32 = 400,
        m_fDefFacing: f32 = 404,
    }
);

native_row!(
    /// `_WeaponItem_fld`.
    WeaponRow, 844, {
        m_nActiveType: i32 = 212,
        m_strActiveCode_key: String = 216,
        m_nActiveEffLvl: i32 = 280,
        m_fActiveProba: f32 = 284,
        m_nFixPart: i32 = 288,
        m_strBulletType: String = 292,
        m_strEffBulletType: String = 356,
        m_nType: i32 = 420,
        m_nSubType: i32 = 424,
        m_nLevelLim: i32 = 556,
        m_nProperty: i32 = 636,
        m_fTol: [f32; 4] = 640,
        m_fAttGap: f32 = 656,
        m_nAttack_DP: i32 = 660,
        m_fGADst: f32 = 664,
        m_nGASpd: i32 = 668,
        m_nGAMinSelProb: i32 = 672,
        m_fGAMinAF: f32 = 676,
        m_nGAMaxSelProb: i32 = 680,
        m_fGAMaxAF: f32 = 684,
        m_nMAMinSelProb: i32 = 696,
        m_fMAMinAF: f32 = 700,
        m_nMAMaxSelProb: i32 = 704,
        m_fMAMaxAF: f32 = 708,
    }
);

native_row!(
    /// `_BulletItem_fld`.
    BulletRow, 640, {
        m_strBulletType: String = 276,
        m_strEffBulletType: String = 340,
        m_nEffectGroup: i32 = 448,
        m_nProperty: i32 = 452,
        m_fGAAF: f32 = 472,
        m_strEffectIndex: String = 476,
    }
);

native_row!(
    /// `_SiegeKitItem_fld`.
    SiegeKitRow, 504, {
        m_nUsableTyoe: i32 = 212,
        m_nSubType: i32 = 216,
        m_nDurUnit: i32 = 340,
        m_fMinDst: f32 = 356,
        m_fMaxDst: f32 = 360,
        m_nGACorSpd: i32 = 364,
        m_fGAAF: f32 = 368,
    }
);

native_row!(
    /// `_player_fld`, one row per race and sex.
    PlayerCharacterRow, 168, {
        m_fMoveWalkRate: f32 = 140,
        m_fMoveRunRate: f32 = 144,
        m_fHeight: f32 = 148,
        m_fWidth: f32 = 152,
        m_fAttackRange: f32 = 156,
        m_fDefGap: f32 = 160,
        m_fDefFacing: f32 = 164,
    }
);

native_row!(
    /// `_class_fld`.
    ClassRow, 2256, {
        m_nRaceCode: i32 = 68,
        m_nClass: i32 = 72,
        m_nGrade: i32 = 80,
        m_nUpGradeLv: i32 = 84,
        m_bUnitUsable: i32 = 1436,
        m_bAnimusUsable: i32 = 1440,
        m_bLauncherUsable: i32 = 1444,
        /// Weapon, armour and bullet making tools (`m_bWMKToolUsable` and the next two).
        m_bMKToolUsable: [i32; 3] = 1448,
        m_nMakeTrapMaxNum: i32 = 1460,
        /// Maximum HP, FP and SP points.
        m_nBnsForHFSP: [i32; 3] = 1464,
        m_nUpValueDefMastery: i32 = 1476,
        /// Counters added at a promotion (`m_MasteryLim`): weapon 2, special, defence, shield,
        /// making 3, skill 8, force 24.
        m_nBnsMastery: [i32; 40] = 1480,
        m_bSelectRewardItem: i32 = 1640,
    }
);

native_row!(
    /// `_RecoveryItem_fld` (table 30): gives lost EXP back.
    RecoveryRow, 320, {
        m_nLevelLim: i32 = 276,
        m_nUpLevelLim: i32 = 280,
        m_nMinRecoveryPro: i32 = 312,
        m_nMaxRecoveryPro: i32 = 316,
    }
);

native_row!(
    /// `_UnitPart_fld` (the six MAU part tables).
    UnitPartRow, 516, {
        m_nLevelLim: i32 = 288,
        m_nUpLevelLim: i32 = 292,
        m_nExpertID1: i32 = 296,
        m_nExpertLim1: i32 = 300,
        m_nExpertID2: i32 = 304,
        m_nExpertLim2: i32 = 308,
        m_nMoney: i32 = 380,
        m_nStdPrice: i32 = 384,
        m_nRepPrice: i32 = 392,
        m_nDesrepPrice: i32 = 396,
        m_nBstCha: i32 = 400,
        m_nBackSlt: i32 = 408,
        m_nWPType: i32 = 268,
        m_nEffectGroup: i32 = 272,
        m_nNeedBt: i32 = 276,
        m_fAttGap: f32 = 312,
        m_nAttack_DP: i32 = 316,
        m_fAttackRange: f32 = 320,
        m_nAttackDel: i32 = 324,
        m_fMoveSpdRev: f32 = 328,
        m_nGAMinAF: i32 = 332,
        m_nGAMaxAF: i32 = 336,
        m_nAttMastery: i32 = 340,
        m_nGAMinSelProb: i32 = 344,
        m_nGAMaxSelProb: i32 = 348,
        m_nDefFc: i32 = 352,
        m_nDefMastery: i32 = 356,
        m_nProperty: i32 = 360,
        m_nTol: [i32; 4] = 364,
        m_fBstSpd: f32 = 404,
    }
);

native_row!(
    /// `_UnitBullet_fld`.
    UnitBulletRow, 356, {
        m_nWPType: i32 = 200,
        m_nDurUnit: i32 = 208,
        m_nMoney: i32 = 212,
        m_nStdPrice: i32 = 216,
        m_fGAAF: f32 = 224,
        m_strEffectIndex: String = 228,
    }
);

native_row!(
    /// `_UnitFrame_fld`.
    UnitFrameRow, 648, {
        m_nFRAType: i32 = 68,
        m_nUnit_HP: i32 = 72,
        m_fDefGap: f32 = 76,
        m_fDefFacing: f32 = 80,
        m_fMoveRate_Seed: f32 = 84,
        m_fWidth: f32 = 92,
        m_nMoney: i32 = 96,
        m_nStdPrice: i32 = 100,
        m_nRepPrice: i32 = 124,
        m_bDestroy: i32 = 128,
        m_bRepair: i32 = 132,
    }
);

native_row!(
    /// `_animus_fld`.
    AnimusRow, 440, {
        m_nLevel: i32 = 68,
        m_nForLvUpExp: u64 = 72,
        m_nUseFP: i32 = 80,
        m_fPenalty: f32 = 84,
        m_fAttGap: f32 = 88,
        m_nAttack_DP: i32 = 92,
        m_nAttFcStd: i32 = 96,
        m_nMinAFSelProb: i32 = 100,
        m_nMaxAFSelProb: i32 = 104,
        m_nAttSklUnit: i32 = 108,
        m_nDefSklUnit: i32 = 112,
        m_fWeakPart: f32 = 116,
        m_nStdDefFc: i32 = 120,
        m_fDefGap: f32 = 124,
        m_fDefFacing: f32 = 128,
        m_nTol: [i32; 4] = 132,
        m_nMaxHP: i32 = 368,
        m_nHPRecDelay: i32 = 372,
        m_nHPRecUnit: i32 = 376,
        m_nMaxFP: i32 = 380,
        m_nFPRecDelay: i32 = 384,
        m_nFPRecUnit: i32 = 388,
        m_nAttSpd: i32 = 392,
        m_nAttMoTime1: i32 = 396,
        m_nCrtMoTime: i32 = 404,
        m_nViewExt: i32 = 408,
        m_nAttExt: i32 = 416,
        m_nMovSpd: i32 = 420,
        m_nWidth: i32 = 428,
    }
);

native_row!(
    /// `_AnimusItem_fld` (table 24).
    AnimusItemRow, 392, {
        /// Role: 1 guard, 2 area attack, 3 healer, 4 attack.
        m_nAnimusClass: i32 = 264,
        /// 1: only for the second summoner class.
        m_nAnimusType: i32 = 268,
    }
);

native_row!(
    /// `_GuardTowerItem_fld`.
    GuardTowerRow, 788, {
        m_nExpTime: i32 = 336,
        m_nLevel: i32 = 348,
        m_nWidth: i32 = 356,
        m_fAttGap: f32 = 360,
        m_nAttack_DP: i32 = 364,
        m_nGADst: i32 = 368,
        m_nGASpd: i32 = 372,
        m_nAttSklUnit: i32 = 376,
        m_nGAMinAF: i32 = 380,
        m_nGAMaxAF: i32 = 384,
        m_nGAMinSelProb: i32 = 388,
        m_nGAMaxSelProb: i32 = 392,
        m_nDefSklUnit: i32 = 396,
        m_nDefFc: i32 = 400,
        m_fDefGap: f32 = 404,
        m_fDefFacing: f32 = 408,
        m_nProperty: i32 = 412,
        m_nTol: [i32; 4] = 416,
        m_nMaxHP: i32 = 452,
    }
);

native_row!(
    /// `_TrapItem_fld`.
    TrapRow, 660, {
        m_nType: i32 = 72,
        m_nLevel: i32 = 332,
        m_nExpTimeSec: i32 = 348,
        m_nUpkeepTimeMin: i32 = 356,
        m_fReactionDst: f32 = 364,
        m_fAttGap: f32 = 368,
        m_nAttack_DP: i32 = 372,
        m_fGADst: f32 = 376,
        m_bSetTarget: i32 = 380,
        m_nAttSklUnit: i32 = 384,
        m_nGAMinAF: i32 = 388,
        m_nGAMaxAF: i32 = 392,
        m_nGAMinSelProb: i32 = 396,
        m_nGAMaxSelProb: i32 = 400,
        m_fMaxHP: f32 = 404,
        m_nDefSklUnit: i32 = 408,
        m_nDefFc: i32 = 412,
        m_fDefGap: f32 = 416,
        m_fDefFacing: f32 = 420,
        m_strEffcode: String = 424,
        m_nProperty: i32 = 488,
        m_nTol: [i32; 4] = 492,
    }
);

native_row!(
    /// `_monster_fld`, the combat part. Also used by holy stones and the holy keeper.
    MonsterCombatRow, 2484, {
        /// `-1`: every race may attack it, `3`: none.
        m_nRaceCode: i32 = 200,
        m_fLevel: f32 = 268,
        m_bMonsterCondition: i32 = 272,
        m_nCriticalTol: i32 = 276,
        m_bExpDown: i32 = 280,
        m_fExt: f32 = 292,
        m_fAttFcStd: f32 = 296,
        m_nAttack_DP: i32 = 300,
        m_nProperty: i32 = 304,
        m_fAttGap: f32 = 308,
        m_bAttRangeType: i32 = 312,
        m_nAttType: i32 = 316,
        m_fMinAFSelProb: f32 = 320,
        m_fMaxAFSelProb: f32 = 324,
        m_fAttSklUnit: f32 = 328,
        m_fDefSklUnit: f32 = 332,
        m_fWeakPart: f32 = 336,
        m_fStdDefFc: f32 = 344,
        m_fDefGap: f32 = 348,
        m_fDefFacing: f32 = 352,
        m_nShieldBlock: i32 = 356,
        m_nBlockPer: i32 = 360,
        m_fTol: [f32; 4] = 364,
        m_fForceAttStd: f32 = 1348,
        /// How many running effects are told to who selects it (`GetMaxDMGSFContCount`).
        m_nInjuryLimit: i32 = 1704,
        m_fMaxHP: f32 = 1708,
        m_fHPRecDelay: f32 = 1712,
        m_fHPRecUnit: f32 = 1716,
        m_fAttSpd: f32 = 1720,
        /// Stun time of a critical hit in milliseconds.
        m_fCrtMoTime: f32 = 1732,
        m_nViewAngle: i32 = 1736,
        m_nViewAngleCap: i32 = 1740,
        m_nCapacityValue: i32 = 1744,
        m_fViewExt: f32 = 1748,
        m_fAttExt: f32 = 1752,
        m_fWidth: f32 = 1780,
    }
);

native_row!(
    /// `_monster_fld`, the part that decides what a monster does.
    MonsterMindRow, 2484, {
        m_nMobGrade: i32 = 196,
        /// `m_nMobRace`: monsters of the same kind help each other.
        m_nSubRace: i32 = 204,
        m_nPincerCnt: i32 = 216,
        m_nPreAttRange: i32 = 220,
        m_nMinMoveDistance: i32 = 224,
        m_nMaxMoveDistance: i32 = 228,
        m_nMobAlienation: i32 = 232,
        m_nMinMoveArea: i32 = 236,
        m_nGuardRecallTimeMS: i32 = 244,
        m_nGuardingArea: i32 = 248,
        /// Seconds between two rankings of the aggro list, and until it is forgotten.
        m_nAPTime: i32 = 256,
        m_nAPReset: i32 = 260,
        /// Most curses at once.
        m_nInjuryLimit: i32 = 1704,
        /// Animation of an attack in milliseconds.
        m_fAttMoTime1: f32 = 1724,
        /// How far it looks for other monsters.
        m_fMRefExt: f32 = 1756,
        m_fWaitTime: f32 = 1784,
        m_nAsitReqRate: i32 = 1788,
        m_nAsitAptRate: i32 = 1792,
        m_nAsitType: i32 = 1796,
        /// Above 5 it attacks first (`.c:151880`).
        m_fEmoType: f32 = 2004,
        m_fOffensiveRate: f32 = 2008,
        m_nOffensiveType: i32 = 2012,
        m_fEmoImpStdTime: f32 = 2020,
        m_fGoodToOrd: f32 = 2024,
        m_fOrdToBad: f32 = 2028,
        m_fBadToWorse: f32 = 2032,
    }
);

/// Lists of `_monster_fld`.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct MonsterLists {
    /// `m_strSPCode[15]`.
    pub sp_codes: Vec<String>,
    /// `m_Child[3]`: monster code and count.
    pub children: Vec<(String, i32)>,
    /// `m_EmotionChecker[5]`: condition, class, code.
    pub emotions: Vec<(i32, i32, String)>,
}

impl MonsterLists {
    fn decode(row: &[u8]) -> Option<Self> {
        if row.len() < MonsterMindRow::SIZE {
            return None;
        }
        let used = |code: &String| !code.is_empty() && code != "0" && code != "-1";
        Some(Self {
            sp_codes: (0..15).map(|i| String::read(row, 380 + i * 64)).filter(used).collect(),
            children: (0..3)
                .map(|i| (String::read(row, 1800 + i * 68), i32::read(row, 1864 + i * 68)))
                .take_while(|(_, count)| *count > 0)
                .collect(),
            emotions: (0..5)
                .map(|i| 2116 + i * 72)
                .map(|at| (i32::read(row, at), i32::read(row, at + 4), String::read(row, at + 8)))
                .filter(|(condition, ..)| *condition > 0)
                .collect(),
        })
    }
}

native_row!(
    /// Columns that `_skill_fld` and `_force_fld` share and that decide who may use the effect.
    SfUseRow, 1088, {
        m_nClass: i32 = 68,
        m_nMastIndex: i32 = 76,
        m_nLv: i32 = 336,
        m_bEnable: i32 = 344,
        m_strUsableRace: String = 348,
        m_strActableDst: String = 412,
        m_strGradeLimit: String = 476,
        m_strFixWeapon: String = 544,
        m_bFixshield: i32 = 608,
        m_nNeedHP: i32 = 620,
        m_nNeedFP: i32 = 624,
        m_nNeedSP: i32 = 628,
        m_fActDelay: f32 = 668,
        m_bCumulType: i32 = 672,
        m_nCumulCounter: i32 = 676,
        m_nNewEffCount: i32 = 680,
        m_strEffectCode: String = 684,
    }
);

/// The lasting and the one-time effect of a skill or force. `_skill_fld` and `_force_fld` keep the
/// same columns at different offsets.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct EffectRow {
    pub m_nBonusDistance: i32,
    pub m_strRangeEffCode: String,
    /// `-1`: none.
    pub m_nTempEffectType: i32,
    pub m_fTempValue: [f32; 7],
    /// `-1` none, `0` harmful, `1` helpful.
    pub m_nContEffectType: i32,
    pub m_nContAreaType: i32,
    pub m_nContEffectSec: [i32; 7],
}

impl EffectRow {
    pub fn decode(row: &[u8], is_force: bool) -> Self {
        let [range, temp, value, cont, area, sec] = if is_force {
            [768, 832, 840, 868, 872, 1056]
        } else {
            [820, 884, 892, 920, 932, 1116]
        };
        Self {
            m_nBonusDistance: if is_force { 0 } else { i32::read(row, 816) },
            m_strRangeEffCode: String::read(row, range),
            m_nTempEffectType: i32::read(row, temp),
            m_fTempValue: NativeField::read(row, value),
            m_nContEffectType: i32::read(row, cont),
            m_nContAreaType: i32::read(row, area),
            m_nContEffectSec: NativeField::read(row, sec),
        }
    }
}

/// One entry of `_ResourceItem_fld::m_EffectData` (12 bytes): an effect that works while the item
/// is in the bag.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct HaveEffect {
    pub nEffCode: i32,
    pub fEffUnit: f32,
    pub fEffUnitMax: f32,
}

/// `m_nLevelLim`, `m_nUpLevelLim` and the `m_nExpertID` / `m_nExpertLim` pairs of an item.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct EquipRequirement {
    pub m_nLevelLim: i32,
    pub m_nUpLevelLim: i32,
    /// PvP grade 1-7, or 8 guild master, 9 council, 10 patriarch (`GetItemEquipGrade`).
    pub m_nClassGradeLim: i32,
    pub m_Expert: [(i32, i32); 2],
}

/// `_mastery_lim_data` (`WarriorMasteryLimit.dat` and the three other class types), one row per
/// level: the highest mastery that a class may reach.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct MasteryLimit {
    pub m_nMMastery: [i32; 2],
    pub m_nSMastery: i32,
    pub m_nDefMastery: i32,
    pub m_nPryMastery: i32,
    pub m_nMakeMastery: [i32; 3],
    pub m_nSkillMastery: [i32; 8],
    pub m_nForceMastery: [i32; 24],
}

impl MasteryLimit {
    pub const ROW_SIZE: usize = 232;

    pub fn decode(row: &[u8]) -> Option<Self> {
        (row.len() >= Self::ROW_SIZE).then(|| Self {
            m_nMMastery: NativeField::read(row, 72),
            m_nSMastery: NativeField::read(row, 80),
            m_nDefMastery: NativeField::read(row, 84),
            m_nPryMastery: NativeField::read(row, 88),
            m_nMakeMastery: NativeField::read(row, 92),
            m_nSkillMastery: NativeField::read(row, 104),
            m_nForceMastery: NativeField::read(row, 136),
        })
    }
}

fn atof(text: &str) -> f64 {
    text.trim().parse::<f64>().ok().filter(|v| v.is_finite()).unwrap_or(0.0)
}

impl GameDataTables {
    fn item_row(&self, table_code: usize, index: u16) -> Option<&[u8]> {
        let row = self.m_tblItemData.get(table_code)?.GetRecord(usize::from(index));
        row.or_else(|| if table_code == 7 { self.mount_row(index) } else { None })
    }

    /// Tables 0-5 only.
    pub fn dfn_equip_row(&self, part: usize, index: u16) -> Option<DfnEquipRow> {
        (part <= 5)
            .then(|| self.item_row(part, index))
            .flatten()
            .and_then(DfnEquipRow::decode)
    }

    /// `m_fEquipSpeed` of armour, shield (tables 0-5) and weapon (6).
    pub fn equip_speed(&self, table_code: u8, index: u16) -> Option<f32> {
        let row = self.item_row(usize::from(table_code), index)?;
        Some(f32::read(row, if table_code == 6 { 620 } else { 348 }))
    }

    /// Level and mastery that a worn item asks for (tables 0-10). `None` when the item has none.
    pub fn equip_requirement(&self, table_code: u8, index: u16) -> Option<EquipRequirement> {
        let row = self.item_row(usize::from(table_code), index)?;
        let (level, expert) = match table_code {
            0..=5 | 7 => (284, Some(296)),
            6 => (556, Some(568)),
            8 | 9 => (280, None),
            10 => (404, None),
            _ => return None,
        };
        let pair = |i: usize| {
            expert.map_or((-1, 0), |off| {
                (i32::read(row, off + i * 8), i32::read(row, off + i * 8 + 4))
            })
        };
        Some(EquipRequirement {
            m_nLevelLim: i32::read(row, level),
            m_nUpLevelLim: i32::read(row, level + 4),
            // Bullets (10) have no such column.
            m_nClassGradeLim: if table_code == 10 { 0 } else { i32::read(row, level + 8) },
            m_Expert: [pair(0), pair(1)],
        })
    }

    /// `m_strClassLim` and the two-hand mark of a weapon: which of the four class types may hold it.
    pub fn weapon_class_limit(&self, index: u16) -> Option<([bool; 4], bool)> {
        let row = self.item_row(6, index)?;
        let limit = row.get(492..496)?;
        Some((std::array::from_fn(|i| limit[i] == b'1'), i32::read(row, 288) == 100))
    }

    pub fn weapon_row(&self, index: u16) -> Option<WeaponRow> {
        self.item_row(6, index).and_then(WeaponRow::decode)
    }

    pub fn bullet_row(&self, index: u16) -> Option<BulletRow> {
        self.item_row(10, index).and_then(BulletRow::decode)
    }

    pub fn siege_kit_row(&self, index: u16) -> Option<SiegeKitRow> {
        self.item_row(27, index).and_then(SiegeKitRow::decode)
    }

    pub fn recovery_row(&self, index: u16) -> Option<RecoveryRow> {
        self.item_row(30, index).and_then(RecoveryRow::decode)
    }

    pub fn guard_tower_row(&self, index: u16) -> Option<GuardTowerRow> {
        self.item_row(25, index).and_then(GuardTowerRow::decode)
    }

    /// `_GuardTowerItem_fld::m_Material`: up to three `(item code, amount)` pairs.
    pub fn guard_tower_materials(&self, index: u16) -> Vec<(String, i32)> {
        let row = self.item_row(25, index).unwrap_or(&[]);
        (0..3)
            .map(|i| (String::read(row, 484 + i * 68), i32::read(row, 548 + i * 68)))
            .filter(|(code, amount)| !code.is_empty() && !code.starts_with("-1") && *amount > 0)
            .collect()
    }

    pub fn animus_item_row(&self, index: u16) -> Option<AnimusItemRow> {
        self.item_row(24, index).and_then(AnimusItemRow::decode)
    }

    /// Native: `GetAnimusFldFromExp` (`.c:135527`). The first level whose EXP limit is above `exp`.
    pub fn animus_row(&self, index: u16, exp: u64) -> Option<AnimusRow> {
        let table = self.m_tblAnimusGrowth.get(usize::from(index))?;
        for i in 0..80 {
            let row = AnimusRow::decode(table.GetRecord(i)?)?;
            if row.m_nForLvUpExp > exp {
                return Some(row);
            }
        }
        AnimusRow::decode(table.GetRecord(table.record_count().checked_sub(1)?)?)
    }

    /// Native: `GetAnimusFldFromLv` (`.c:135557`): the row of the level, else the last one.
    pub fn animus_row_of_level(&self, index: u16, level: i32) -> Option<AnimusRow> {
        let table = self.m_tblAnimusGrowth.get(usize::from(index))?;
        for i in 0..80 {
            let row = AnimusRow::decode(table.GetRecord(i)?)?;
            if row.m_nLevel == level {
                return Some(row);
            }
        }
        AnimusRow::decode(table.GetRecord(table.record_count().checked_sub(1)?)?)
    }

    pub fn unmanned_miner_row(&self, index: u16) -> Option<UnmannedMinerRow> {
        self.item_row(33, index).and_then(UnmannedMinerRow::decode)
    }

    pub fn trap_row(&self, index: u16) -> Option<TrapRow> {
        self.item_row(26, index).and_then(TrapRow::decode)
    }

    pub fn player_character_row(&self, race_sex: u8) -> Option<PlayerCharacterRow> {
        PlayerCharacterRow::decode(self.m_tblPlayer.GetRecord(usize::from(race_sex))?)
    }

    pub fn class_row(&self, index: u16) -> Option<ClassRow> {
        ClassRow::decode(self.m_tblClass.GetRecord(usize::from(index))?)
    }

    pub fn class_code(&self, index: u16) -> Option<String> {
        let row = self.m_tblClass.GetRecord(usize::from(index))?;
        Some(crate::_base_fld::from_row_prefix(row)?.m_strCode)
    }

    /// `_class_fld::m_strCh_Class`: the classes that this class can be promoted to.
    pub fn class_branches(&self, index: u16) -> [String; 8] {
        let row = self.m_tblClass.GetRecord(usize::from(index)).unwrap_or(&[]);
        std::array::from_fn(|i| String::read(row, 88 + i * 64))
    }

    /// `_class_fld::m_DefaultItem`: nine reward items of a promotion, `(item code, amount)`.
    pub fn class_reward_items(&self, index: u16) -> [(String, i32); 9] {
        let row = self.m_tblClass.GetRecord(usize::from(index)).unwrap_or(&[]);
        std::array::from_fn(|i| {
            let off = 1644 + i * 68;
            (String::read(row, off), i32::read(row, off + 64))
        })
    }

    /// `_class_fld::m_strLinkClassSkill`: the class skills that a class teaches.
    pub fn class_skills(&self, index: u16) -> Vec<String> {
        let Some(row) = self.m_tblClass.GetRecord(usize::from(index)) else {
            return Vec::new();
        };
        (0..10)
            .map(|i| <String as NativeField>::read(row, 796 + i * 64))
            .take_while(|code| !code.starts_with("-1") && !code.is_empty())
            .collect()
    }

    pub fn unit_part_row(&self, part: usize, index: u8) -> Option<UnitPartRow> {
        UnitPartRow::decode(self.m_tblUnitPart.get(part)?.GetRecord(usize::from(index))?)
    }

    /// `m_strDefFrame[frame]` of a part: whether it fits the frame.
    pub fn unit_part_fits(&self, part: usize, index: u8, frame: u8) -> bool {
        self.m_tblUnitPart
            .get(part)
            .and_then(|t| t.GetRecord(usize::from(index)))
            .and_then(|row| row.get(204 + usize::from(frame)))
            .is_some_and(|c| *c != b'0')
    }

    /// The parts that a new frame comes with (`m_strDFHead`...), `0xFF` for none.
    pub fn unit_base_parts(&self, frame: u8) -> Option<[u8; 6]> {
        let row = self.m_tblUnitFrame.GetRecord(usize::from(frame))?;
        let mut parts = [0xFF; 6];
        for (i, part) in parts.iter_mut().enumerate() {
            let code = zs_protocol::read_fixed_cstr(row.get(136 + i * 64..200 + i * 64)?);
            if !code.starts_with("-1") {
                *part = self.m_tblUnitPart.get(i)?.GetRecordByCode(&code)?.0 as u8;
            }
        }
        Some(parts)
    }

    /// Native: `gGetUnitKeyMatchFrame` (`.c:121481`): the key item (table 19) of a frame.
    pub fn unit_key_index(&self, frame: u8) -> Option<u16> {
        (0..u16::MAX)
            .map_while(|i| Some((i, self.item_row(19, i)?)))
            .find(|(_, row)| i32::read(row, 268) == i32::from(frame))
            .map(|(i, _)| i)
    }

    pub fn unit_bullet_row(&self, index: u16) -> Option<UnitBulletRow> {
        UnitBulletRow::decode(self.m_tblUnitBullet.GetRecord(usize::from(index))?)
    }

    pub fn unit_frame_row(&self, index: u8) -> Option<UnitFrameRow> {
        UnitFrameRow::decode(self.m_tblUnitFrame.GetRecord(usize::from(index))?)
    }

    pub fn monster_combat_row(&self, index: usize) -> Option<MonsterCombatRow> {
        MonsterCombatRow::decode(self.m_tblMonster.GetRecord(index)?)
    }

    pub fn monster_mind_row(&self, index: usize) -> Option<(MonsterMindRow, MonsterLists)> {
        let row = self.m_tblMonster.GetRecord(index)?;
        Some((MonsterMindRow::decode(row)?, MonsterLists::decode(row)?))
    }

    pub fn monster_combat_row_by_code(&self, code: &str) -> Option<MonsterCombatRow> {
        MonsterCombatRow::decode(self.m_tblMonster.GetRecordByCode(code)?.1)
    }

    pub fn monster_index(&self, code: &str) -> Option<u16> {
        u16::try_from(self.m_tblMonster.GetRecordByCode(code)?.0).ok()
    }

    /// Row of a bullet effect (`BulletItemEffect.dat`).
    pub fn bullet_effect_index(&self, code: &str) -> Option<u16> {
        u16::try_from(self.m_tblEffectData.get(3)?.GetRecordByCode(code)?.0).ok()
    }

    /// Row of a skill (`Skill.dat`).
    pub fn skill_index(&self, code: &str) -> Option<u16> {
        u16::try_from(self.m_tblEffectData.first()?.GetRecordByCode(code)?.0).ok()
    }

    pub fn sf_use_row(&self, effect_code: u8, index: u16) -> Option<SfUseRow> {
        let table = self.m_tblEffectData.get(usize::from(effect_code))?;
        SfUseRow::decode(table.GetRecord(usize::from(index))?)
    }

    /// `m_strCode` of a skill, force or class skill.
    pub fn effect_code_name(&self, effect_code: u8, index: u16) -> Option<String> {
        let table = self.m_tblEffectData.get(usize::from(effect_code))?;
        Some(crate::_base_fld::from_row_prefix(table.GetRecord(usize::from(index))?)?.m_strCode)
    }

    pub fn effect_row(&self, effect_code: u8, index: u16) -> Option<EffectRow> {
        let table = self.m_tblEffectData.get(usize::from(effect_code))?;
        Some(EffectRow::decode(table.GetRecord(usize::from(index))?, effect_code == 1))
    }

    /// `m_ContParamList` of any effect table.
    pub fn cont_param_list(&self, effect_code: u8, index: u16) -> Option<[_cont_param_list; 5]> {
        let row = self
            .m_tblEffectData
            .get(usize::from(effect_code))?
            .GetRecord(usize::from(index))?;
        let off = if effect_code == 1 { 876 } else { 936 };
        Some(std::array::from_fn(|i| {
            _cont_param_list::from_bytes_at(row, off + i * _cont_param_list::SIZE)
        }))
    }

    pub fn potion_row(&self, index: u16) -> Option<PotionRow> {
        PotionRow::decode(self.item_row(13, index)?)
    }

    pub fn potion_effect_index(&self, code: &str) -> Option<u16> {
        let (index, _) = self.m_tblPotionEffectData.GetRecordByCode(code)?;
        u16::try_from(index).ok()
    }

    pub fn potion_effect_row(&self, index: u16) -> Option<PotionEffectRow> {
        PotionEffectRow::decode(self.m_tblPotionEffectData.GetRecord(usize::from(index))?)
    }

    /// `m_ContParamList` of a potion effect.
    pub fn potion_params(&self, index: u16) -> Option<[_cont_param_list; 5]> {
        let row = self.m_tblPotionEffectData.GetRecord(usize::from(index))?;
        Some(std::array::from_fn(|i| {
            _cont_param_list::from_bytes_at(row, 936 + i * _cont_param_list::SIZE)
        }))
    }

    /// `_CheckPotionData` (`.c:404212`): whether the five conditions of a `CheckPotionEffect.dat`
    /// row hold. `value` reads a rate (0), an addition (1) or a state (2) of the target.
    pub fn potion_target_ok(&self, code: &str, value: &dyn Fn(i32, usize) -> f32) -> bool {
        let Some((_, row)) = self.m_tblPotionCheckData.GetRecordByCode(code) else {
            return true;
        };
        (0..5).map(|i| 140 + i * 16).all(|at| {
            let (kind, index) = (i32::read(row, at), i32::read(row, at + 4));
            let (want, how) = (f32::read(row, at + 8), i32::read(row, at + 12));
            let now = || value(kind, usize::try_from(index).unwrap_or(usize::MAX));
            match (kind, how) {
                (-1, _) => true,
                (0 | 1, -1) => want > now(),
                (0 | 1, 0) => want >= now(),
                (0..=2, 1) => want == now(),
                (0 | 1, 2) => now() >= want,
                (0 | 1, _) => now() > want,
                (2, _) => want == 1.0 - now(),
                _ => false,
            }
        })
    }

    /// `(m_nStartTime, m_nEffContTime)` of a resource item: start hour and minutes of a charm that
    /// only works at some hours (`.c:449250`), or `-1`.
    pub fn charm_hours(&self, index: u16) -> (i32, i32) {
        self.item_row(18, index).map_or((-1, -1), |row| (i32::read(row, 388), i32::read(row, 392)))
    }

    /// Bag effects of a resource item (table 18). Empty for account-bound (`m_nEffType1 == 1`)
    /// items (`.c:52560`).
    pub fn have_effects(&self, index: u16) -> Vec<HaveEffect> {
        let Some(row) = self.item_row(18, index) else {
            return Vec::new();
        };
        if i32::read(row, 396) == 1 {
            return Vec::new();
        }
        let count = i32::read(row, 408).clamp(0, 5) as usize;
        (0..count)
            .map(|i| HaveEffect {
                nEffCode: i32::read(row, 412 + i * 12),
                fEffUnit: f32::read(row, 416 + i * 12),
                fEffUnitMax: f32::read(row, 420 + i * 12),
            })
            .collect()
    }

    /// EXP needed to leave `level`. Native: `atof(m_strBellato)` of record `level` (`.c:123484`);
    /// the other race columns are never read.
    pub fn exp_limit(&self, level: u8) -> Option<f64> {
        self.m_tblExp
            .GetRecord(usize::from(level))
            .map(|row| atof(&String::read(row, 68)))
    }

    /// The mastery limits of a class type (0 warrior, 1 ranger, 2 spiritualist, 3 specialist).
    pub fn mastery_limit(&self, class_type: i32, level: u8) -> Option<MasteryLimit> {
        let table = self.m_tblMasteryLimit.get(usize::try_from(class_type).ok()?)?;
        MasteryLimit::decode(table.GetRecord(usize::from(level.max(1)) - 1)?)
    }
}
