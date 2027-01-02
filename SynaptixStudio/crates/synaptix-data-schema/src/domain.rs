use crate::visibility::Visibility;
use schemars::JsonSchema;
use serde::{Deserialize, Serialize};
use std::fmt;

/// Canonical ADR-0001 Phase 2 domain subfolders under `SynaptixData/tables/<domain>/`.
#[derive(
    Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize, JsonSchema,
)]
#[serde(rename_all = "snake_case")]
pub enum DomainFolder {
    Items,
    Combat,
    Characters,
    Economy,
    World,
    System,
}

impl DomainFolder {
    pub const ALL: [DomainFolder; 6] = [
        DomainFolder::Items,
        DomainFolder::Combat,
        DomainFolder::Characters,
        DomainFolder::Economy,
        DomainFolder::World,
        DomainFolder::System,
    ];

    pub fn as_str(self) -> &'static str {
        match self {
            Self::Items => "items",
            Self::Combat => "combat",
            Self::Characters => "characters",
            Self::Economy => "economy",
            Self::World => "world",
            Self::System => "system",
        }
    }

    pub fn display_name(self) -> &'static str {
        match self {
            Self::Items => "Items",
            Self::Combat => "Combat & Skills",
            Self::Characters => "Characters & Monsters",
            Self::Economy => "Economy & Combine",
            Self::World => "World & Quests",
            Self::System => "System & UI",
        }
    }

    pub fn from_str_opt(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "items" => Some(Self::Items),
            "combat" => Some(Self::Combat),
            "characters" => Some(Self::Characters),
            "economy" => Some(Self::Economy),
            "world" => Some(Self::World),
            "system" => Some(Self::System),
            _ => None,
        }
    }
}

impl fmt::Display for DomainFolder {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.as_str())
    }
}

/// Classification of legacy localized string tables (`ND*` and `*_str`) extracted into
/// `SynaptixData/strings/<locale>/<TargetTable>.jsonl`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum LegacyStringKind {
    ItemNames,
    ItemDescription,
    SkillForce,
    Character,
    Map,
    Quest,
    Store,
    LegacyStr,
}

/// Mapping from a legacy string table to its canonical target table and string kind.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LegacyStringMapping {
    pub target_table: String,
    pub kind: LegacyStringKind,
}

/// Normalizes known case-mismatched and `Item_*`-prefixed legacy table names into a single
/// canonical table name so Client `.edf` sub-tables and Server `.dat` tables merge cleanly.
pub fn canonical_table_name(legacy_name: &str) -> String {
    let trimmed = legacy_name.trim();
    let stripped = trimmed
        .strip_prefix("Item_")
        .or_else(|| trimmed.strip_prefix("item_"))
        .unwrap_or(trimmed);

    match stripped.to_ascii_lowercase().as_str() {
        "amuletitem" => "AmuletItem".to_string(),
        "animusitem" => "AnimusItem".to_string(),
        "bagitem" => "BagItem".to_string(),
        "batteryitem" => "BatteryItem".to_string(),
        "bootitem" => "BootItem".to_string(),
        "boxitem" => "BoxItem".to_string(),
        "bulletitem" => "BulletItem".to_string(),
        "capeitem" => "CapeItem".to_string(),
        "cloakitem" => "CloakItem".to_string(),
        "couponitem" => "CouponItem".to_string(),
        "dungeonkeyitem" => "DungeonKeyItem".to_string(),
        "eventitem" => "EventItem".to_string(),
        "faceitem" => "FaceItem".to_string(),
        "firecracker" => "FireCracker".to_string(),
        "forceitem" => "ForceItem".to_string(),
        "gauntletitem" => "GauntletItem".to_string(),
        "guardtoweritem" => "GuardTowerItem".to_string(),
        "helmetitem" => "HelmetItem".to_string(),
        "loweritem" => "LowerItem".to_string(),
        "maketoolitem" => "MakeToolItem".to_string(),
        "mapitem" => "MapItem".to_string(),
        "mountitem" => "MountItem".to_string(),
        "oreitem" => "OreItem".to_string(),
        "pageritem" => "PagerItem".to_string(),
        "potionitem" => "PotionItem".to_string(),
        "radaritem" => "RadarItem".to_string(),
        "recoveryitem" => "RecoveryItem".to_string(),
        "resourceitem" => "ResourceItem".to_string(),
        "ringitem" => "RingItem".to_string(),
        "shielditem" => "ShieldItem".to_string(),
        "siegekititem" => "SiegeKitItem".to_string(),
        "ticketitem" => "TicketItem".to_string(),
        "townitem" => "TownItem".to_string(),
        "trapitem" => "TrapItem".to_string(),
        "unitbulletitem" => "UnitBulletItem".to_string(),
        "unitframeitem" => "UnitFrameItem".to_string(),
        "unitheaditem" => "UnitHeadItem".to_string(),
        "unitkeyitem" => "UnitKeyItem".to_string(),
        "unitloweritem" => "UnitLowerItem".to_string(),
        "unitshoulderitem" => "UnitShoulderItem".to_string(),
        "unitupperitem" => "UnitUpperItem".to_string(),
        "unitweaponitem" => "UnitWeaponItem".to_string(),
        "unmannedminer" => "UnmannedMiner".to_string(),
        "upperitem" => "UpperItem".to_string(),
        "weaponitem" => "WeaponItem".to_string(),
        "setitemeff" | "itemseteffect" => "ItemSetEffect".to_string(),
        "timeritem" | "itemtimer" => "ItemTimer".to_string(),
        "storelist" | "store" => "StoreList".to_string(),
        "cashshop" | "itemcash" => "CashShop".to_string(),
        _ => stripped.to_string(),
    }
}

/// Identifies whether `table_name` is a legacy localized string table (`ND*` or `*_str`)
/// and returns its canonical target table name and string extraction kind.
pub fn classify_legacy_string_table(table_name: &str) -> Option<LegacyStringMapping> {
    let trimmed = table_name.trim();
    let lower = trimmed.to_ascii_lowercase();

    if let Some(rest) = trimmed
        .strip_prefix("NDItem_")
        .or_else(|| trimmed.strip_prefix("nditem_"))
    {
        if let Some(base) = rest
            .strip_suffix("_Names")
            .or_else(|| rest.strip_suffix("_names"))
        {
            return Some(LegacyStringMapping {
                target_table: canonical_table_name(base),
                kind: LegacyStringKind::ItemNames,
            });
        }
        if let Some(base) = rest
            .strip_suffix("_Desc")
            .or_else(|| rest.strip_suffix("_desc"))
        {
            return Some(LegacyStringMapping {
                target_table: canonical_table_name(base),
                kind: LegacyStringKind::ItemDescription,
            });
        }
        return Some(LegacyStringMapping {
            target_table: canonical_table_name(rest),
            kind: LegacyStringKind::ItemNames,
        });
    }

    if let Some(rest) = trimmed
        .strip_prefix("NDSkillForce_")
        .or_else(|| trimmed.strip_prefix("ndskillforce_"))
    {
        return Some(LegacyStringMapping {
            target_table: canonical_table_name(rest),
            kind: LegacyStringKind::SkillForce,
        });
    }

    if let Some(rest) = trimmed
        .strip_prefix("NDCharacter_")
        .or_else(|| trimmed.strip_prefix("ndcharacter_"))
    {
        let target = match rest.to_ascii_lowercase().as_str() {
            "monster" => "MonsterCharacter".to_string(),
            "npc" => "NPCCharacter".to_string(),
            "player" => "PlayerCharacter".to_string(),
            "animus" => "AnimusCharacter".to_string(),
            "guardtower" => "GuardTowerCharacter".to_string(),
            _ => canonical_table_name(rest),
        };
        return Some(LegacyStringMapping {
            target_table: target,
            kind: LegacyStringKind::Character,
        });
    }

    if let Some(rest) = trimmed
        .strip_prefix("NDMap_")
        .or_else(|| trimmed.strip_prefix("ndmap_"))
    {
        return Some(LegacyStringMapping {
            target_table: canonical_table_name(rest),
            kind: LegacyStringKind::Map,
        });
    }

    if let Some(rest) = trimmed
        .strip_prefix("NDQuest_")
        .or_else(|| trimmed.strip_prefix("ndquest_"))
    {
        return Some(LegacyStringMapping {
            target_table: canonical_table_name(rest),
            kind: LegacyStringKind::Quest,
        });
    }

    if let Some(rest) = trimmed
        .strip_prefix("NDStore_")
        .or_else(|| trimmed.strip_prefix("ndstore_"))
    {
        return Some(LegacyStringMapping {
            target_table: canonical_table_name(rest),
            kind: LegacyStringKind::Store,
        });
    }

    if lower.ends_with("_str") && trimmed.len() > 4 {
        let base = &trimmed[..trimmed.len() - 4];
        return Some(LegacyStringMapping {
            target_table: canonical_table_name(base),
            kind: LegacyStringKind::LegacyStr,
        });
    }

    None
}

/// Assigns a canonical table name to one of the 6 ADR-0001 Phase 2 domain subfolders.
pub fn classify_table_domain(table_name: &str) -> DomainFolder {
    let lower = table_name.trim().to_ascii_lowercase();

    // 1. Economy & crafting / store / loot / mining
    if lower.contains("combine")
        || lower.contains("store")
        || lower.contains("shop")
        || lower.contains("cash")
        || lower.contains("trade")
        || lower.contains("auction")
        || lower.contains("exchange")
        || lower.contains("ore")
        || lower.contains("mine")
        || lower.contains("loot")
        || lower.contains("boxitemout")
        || lower.contains("drop")
        || lower.contains("upgrade")
        || lower.contains("make")
        || lower.contains("price")
        || lower.contains("currency")
        || lower.contains("tax")
        || lower.contains("golden")
        || lower.contains("coupon")
        || lower.contains("ticket")
    {
        return DomainFolder::Economy;
    }

    // 2. Combat, skills, forces, buffs, class progression, PvP
    if lower.contains("skill")
        || lower.contains("force")
        || lower.contains("buff")
        || lower.contains("effect")
        || lower.contains("class")
        || lower.contains("pvp")
        || lower.contains("battle")
        || lower.contains("attack")
        || lower.contains("bullet")
        || lower.contains("trap")
        || lower.contains("siege")
        || lower.contains("tower")
        || lower.contains("animus")
        || lower.contains("holy")
        || lower.contains("chip")
        || lower.contains("war")
        || lower.contains("exp")
        || lower.contains("mastery")
        || lower.contains("combat")
        || lower.contains("setitem")
        || lower.contains("itemset")
    {
        return DomainFolder::Combat;
    }

    // 3. Characters, monsters, NPCs, units/MAU
    if lower.contains("monster")
        || lower.contains("mob")
        || lower.contains("npc")
        || lower.contains("character")
        || lower.contains("player")
        || lower.contains("race")
        || lower.contains("face")
        || lower.contains("hair")
        || lower.contains("unit")
        || lower.contains("mau")
        || lower.contains("patriarch")
        || lower.contains("guild")
        || lower.contains("party")
    {
        return DomainFolder::Characters;
    }

    // 4. World, maps, portals, quests, dungeons, events
    if lower.contains("map")
        || lower.contains("zone")
        || lower.contains("portal")
        || lower.contains("quest")
        || lower.contains("dungeon")
        || lower.contains("eventship")
        || lower.contains("event")
        || lower.contains("spawn")
        || lower.contains("region")
        || lower.contains("area")
        || lower.contains("weather")
        || lower.contains("world")
        || lower.contains("town")
        || lower.contains("bind")
    {
        return DomainFolder::World;
    }

    // 5. Items (weapons, armor, accessories, consumables, bags, etc.)
    if lower.starts_with("item_")
        || lower.ends_with("item")
        || lower.contains("weapon")
        || lower.contains("armor")
        || lower.contains("shield")
        || lower.contains("helmet")
        || lower.contains("upper")
        || lower.contains("lower")
        || lower.contains("gauntlet")
        || lower.contains("boot")
        || lower.contains("cloak")
        || lower.contains("cape")
        || lower.contains("amulet")
        || lower.contains("ring")
        || lower.contains("potion")
        || lower.contains("recovery")
        || lower.contains("bag")
        || lower.contains("battery")
        || lower.contains("radar")
        || lower.contains("pager")
        || lower.contains("resource")
        || lower.contains("firecracker")
        || lower.contains("miner")
        || lower.contains("mount")
        || lower.contains("box")
        || lower.contains("timer")
    {
        return DomainFolder::Items;
    }

    // 6. System, UI, localization fallback, misc
    DomainFolder::System
}

/// Returns `true` for tables whose contents are strictly server-authoritative by default
/// (drop tables, loot tables, AI configs, mining/cutting rates, server-only rules).
pub fn is_sensitive_server_only_table(table_name: &str) -> bool {
    let lower = table_name.trim().to_ascii_lowercase();
    matches!(
        lower.as_str(),
        "boxitemout"
            | "itemlooting"
            | "monstercharacterai"
            | "orecutting"
            | "mineore"
            | "itemlooting_ext"
    ) || lower.contains("looting")
        || lower.contains("droptable")
        || lower.contains("drop_rate")
        || lower.ends_with("ai")
        || lower.contains("anticheat")
}

/// Returns `true` for fields that MUST default to `Visibility::Server` (deny-by-default)
/// to protect drop rates, RNG weights, combat formulas, AI ranges, anti-cheat bounds,
/// GM/staff flags, and unmapped/placeholder columns from ever leaking to Client/Web.
pub fn is_sensitive_field_name(field_name: &str) -> bool {
    let lower = field_name.trim().to_ascii_lowercase();
    const SENSITIVE_PATTERNS: &[&str] = &[
        "drop",
        "loot",
        "rng",
        "rate",
        "prob",
        "chance",
        "weight",
        "formula",
        "coeff",
        "ai_",
        "aggro",
        "patrol",
        "detect",
        "anticheat",
        "anti_cheat",
        "bound",
        "gm",
        "admin",
        "staff",
        "secret",
        "internal",
        "server",
        "unk",
        "unknown",
        "pad",
        "padding",
        "reserved",
        "dummy",
        "unused",
        "placeholder",
        "col_",
        "field_",
        "success",
        "fail",
        "destroy",
        "break",
        "penal",
        "canary",
    ];
    SENSITIVE_PATTERNS.iter().any(|pat| lower.contains(pat))
}

/// Computes the strict ADR-0001 default [`Visibility`] for a field during unified import.
///
/// - Sensitive tables or sensitive/unmapped/placeholder field names ALWAYS resolve to
///   `Visibility::Server` (deny-by-default).
/// - Non-sensitive fields present in legacy Client tables resolve to `Visibility::Client`.
/// - Server-only fields resolve to `Visibility::Server`.
pub fn default_field_visibility(
    table_name: &str,
    field_name: &str,
    from_client: bool,
    _from_server: bool,
) -> Visibility {
    if is_sensitive_server_only_table(table_name) || is_sensitive_field_name(field_name) {
        return Visibility::Server;
    }
    if from_client {
        Visibility::Client
    } else {
        Visibility::Server
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn canonical_name_normalizes_client_and_case_mismatches() {
        assert_eq!(canonical_table_name("Item_AmuletItem"), "AmuletItem");
        assert_eq!(canonical_table_name("bagItem"), "BagItem");
        assert_eq!(canonical_table_name("Item_BagItem"), "BagItem");
        assert_eq!(canonical_table_name("baTteryItem"), "BatteryItem");
        assert_eq!(canonical_table_name("cloaKItem"), "CloakItem");
        assert_eq!(canonical_table_name("TOWNItem"), "TownItem");
        assert_eq!(canonical_table_name("UNmannedminer"), "UnmannedMiner");
        assert_eq!(canonical_table_name("SetItemEff"), "ItemSetEffect");
        assert_eq!(canonical_table_name("TimerItem"), "ItemTimer");
        assert_eq!(canonical_table_name("Store"), "StoreList");
        assert_eq!(canonical_table_name("itemcash"), "CashShop");
    }

    #[test]
    fn string_table_classifier_maps_nd_and_str_tables() {
        let m = classify_legacy_string_table("NDItem_AmuletItem_Names");
        assert_eq!(
            m,
            Some(LegacyStringMapping {
                target_table: "AmuletItem".to_string(),
                kind: LegacyStringKind::ItemNames,
            })
        );
        let m2 = classify_legacy_string_table("shielDItem_str");
        assert_eq!(
            m2,
            Some(LegacyStringMapping {
                target_table: "ShieldItem".to_string(),
                kind: LegacyStringKind::LegacyStr,
            })
        );
        assert_eq!(classify_legacy_string_table("AmuletItem"), None);
    }

    #[test]
    fn visibility_is_strict_deny_by_default() {
        assert_eq!(
            default_field_visibility("AmuletItem", "drop_rate", true, true),
            Visibility::Server
        );
        assert_eq!(
            default_field_visibility("BoxItemOut", "Code", true, true),
            Visibility::Server
        );
        assert_eq!(
            default_field_visibility("AmuletItem", "LvLim", true, true),
            Visibility::Client
        );
        assert_eq!(
            default_field_visibility("AmuletItem", "ServerOnlyFlag", false, true),
            Visibility::Server
        );
    }
}
