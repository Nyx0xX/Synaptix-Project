/**
 * Canonical RF Online Age of Patron (AoP) 4.15 enumerations.
 * All numeric codes match the RF_WORLD and item table binary layouts.
 */

export enum RaceCode {
  BELMALE = 0,
  BELFEMALE = 1,
  CORMALE = 2,
  CORFEMALE = 3,
  ACCRETIA = 4,
}

export type FactionName = 'Bellato' | 'Cora' | 'Accretia';

export const RACE_TO_FACTION: Record<RaceCode, FactionName> = {
  [RaceCode.BELMALE]: 'Bellato',
  [RaceCode.BELFEMALE]: 'Bellato',
  [RaceCode.CORMALE]: 'Cora',
  [RaceCode.CORFEMALE]: 'Cora',
  [RaceCode.ACCRETIA]: 'Accretia',
};

export enum CharacterArchetype {
  WARRIOR = 'warrior',
  RANGER = 'ranger',
  SPIRITUALIST = 'spiritualist',
  SPECIALIST = 'specialist',
}

/**
 * RF AoP 4.15 Item Table Categories (0..36).
 */
export enum ItemCategory {
  UPPER_ARMOR = 0,
  LOWER_ARMOR = 1,
  GLOVES = 2,
  SHOES = 3,
  HELMET = 4,
  SHIELD = 5,
  WEAPON = 6,
  CLOAK = 7,
  RING = 8,
  AMULET = 9,
  BULLET = 10,
  MAKE_TOOL = 11,
  BAG = 12,
  POTION = 13,
  FORCE = 14,
  BATTERY = 15,
  ORE = 16,
  RESOURCE = 17,
  UNIT_KEY = 18,
  BOOTY = 19,
  MAP = 20,
  TOWN = 21,
  BATTLE_DUNGEON_KEY = 22,
  ANIMUS = 23,
  GUARD_TOWER = 24,
  TRAP = 25,
  SIEGE_KIT = 26,
  TICKET = 27,
  EVENT = 28,
  RECOVERY = 29,
  BOX = 30,
  FIRECRACKER = 31,
  UNMANNED_MINER = 32,
  RADAR = 33,
  PAGER = 34,
  COUPON = 35,
  COMBINE = 36,
}

/**
 * RF AoP 4.15 Talic Upgrade Socket Types (0..13).
 */
export enum TalicType {
  KEEN = 0,
  DESTRUCTION = 1,
  DARKNESS = 2,
  CHAOS = 3,
  HATRED = 4,
  FAVOR = 5,
  WISDOM = 6,
  SACRED_FIRE = 7,
  BELIEF = 8,
  GUARD = 9,
  GLORY = 10,
  GRACE = 11,
  MERCY = 12,
  IGNORANT = 13,
}

export const TALIC_METADATA: Record<
  TalicType,
  { name: string; colorHex: string; shortCode: string; iconUrl: string }
> = {
  [TalicType.KEEN]: {
    name: 'Keen Talic',
    colorHex: '#ecf0f1',
    shortCode: 'KN',
    iconUrl: '/assets/talics/talic-0.png',
  },
  [TalicType.DESTRUCTION]: {
    name: 'Destruction Talic',
    colorHex: '#e67e22',
    shortCode: 'DS',
    iconUrl: '/assets/talics/talic-1.png',
  },
  [TalicType.DARKNESS]: {
    name: 'Darkness Talic',
    colorHex: '#8e44ad',
    shortCode: 'DK',
    iconUrl: '/assets/talics/talic-2.png',
  },
  [TalicType.CHAOS]: {
    name: 'Chaos Talic',
    colorHex: '#c0392b',
    shortCode: 'CH',
    iconUrl: '/assets/talics/talic-3.png',
  },
  [TalicType.HATRED]: {
    name: 'Hatred Talic',
    colorHex: '#9b59b6',
    shortCode: 'HT',
    iconUrl: '/assets/talics/talic-4.png',
  },
  [TalicType.FAVOR]: {
    name: 'Favor Talic',
    colorHex: '#f1c40f',
    shortCode: 'FV',
    iconUrl: '/assets/talics/talic-5.png',
  },
  [TalicType.WISDOM]: {
    name: 'Wisdom Talic',
    colorHex: '#3498db',
    shortCode: 'WS',
    iconUrl: '/assets/talics/talic-6.png',
  },
  [TalicType.SACRED_FIRE]: {
    name: 'Sacred Fire Talic',
    colorHex: '#e74c3c',
    shortCode: 'SF',
    iconUrl: '/assets/talics/talic-7.png',
  },
  [TalicType.BELIEF]: {
    name: 'Belief Talic',
    colorHex: '#1abc9c',
    shortCode: 'BL',
    iconUrl: '/assets/talics/talic-8.png',
  },
  [TalicType.GUARD]: {
    name: 'Guard Talic',
    colorHex: '#95a5a6',
    shortCode: 'GD',
    iconUrl: '/assets/talics/talic-9.png',
  },
  [TalicType.GLORY]: {
    name: 'Glory Talic',
    colorHex: '#d8b065',
    shortCode: 'GL',
    iconUrl: '/assets/talics/talic-10.png',
  },
  [TalicType.GRACE]: {
    name: 'Grace Talic',
    colorHex: '#8fc9ea',
    shortCode: 'GR',
    iconUrl: '/assets/talics/talic-11.png',
  },
  [TalicType.MERCY]: {
    name: 'Mercy Talic',
    colorHex: '#2ecc71',
    shortCode: 'MC',
    iconUrl: '/assets/talics/talic-12.png',
  },
  [TalicType.IGNORANT]: {
    name: 'Restoration Talic',
    colorHex: '#d9534f',
    shortCode: 'RS',
    iconUrl: '/assets/talics/talic-13.png',
  },
};

/**
 * Canonical RF AoP 4.15 / SynaptixGuard Item Grade visual palette (grades 0..11).
 * Matches `SynaptixGuard/src/client/mods/GradeVisuals.cpp`.
 */
export const ITEM_GRADE_METADATA: Record<number, { name: string; colorHex: string }> = {
  0: { name: 'Normal', colorHex: '#C8D9FF' },
  1: { name: 'Intense', colorHex: '#FFFF80' },
  2: { name: 'Type C', colorHex: '#BD91FF' },
  3: { name: 'Relic', colorHex: '#FC9D07' },
  4: { name: 'Ancient', colorHex: '#0099FF' },
  5: { name: 'Dimensional', colorHex: '#FFCCFF' },
  6: { name: 'Archon', colorHex: '#9AF0FC' },
  7: { name: 'Heroic', colorHex: '#66FF66' },
  8: { name: 'Heroic', colorHex: '#66FF66' },
  9: { name: 'Sovereign', colorHex: '#ECD0A6' },
  10: { name: 'Crimson', colorHex: '#FF3B0D' },
  11: { name: 'Normal', colorHex: '#C8D9FF' },
};

export function getItemGradeColor(grade: number | undefined | null): string | undefined {
  if (typeof grade !== 'number' || !Number.isFinite(grade)) {
    return undefined;
  }
  const normalized = Math.trunc(grade);
  if (normalized < 0 || normalized > 11) {
    return undefined;
  }
  return ITEM_GRADE_METADATA[normalized]?.colorHex;
}
