import fs from 'node:fs';
import path from 'node:path';
import {
  CharacterArchetype,
  ItemCategory,
  RaceCode,
  TalicType,
} from '@reforged-faith/shared-contracts';
import type {
  BaseAppearance,
  CatalogSearchItem,
  EquippedSlot,
  InventoryItem,
  ItemSpriteDescriptor,
  TrunkItem,
} from '@reforged-faith/shared-contracts';

export interface CatalogItemRecord {
  id: number;
  code: string;
  name: string;
  category: number;
  iconIndex?: number;
  level?: number;
  raceCode?: string;
  modelCode?: string;
  grade?: number;
}

export interface CatalogClassRecord {
  code: string;
  name: string;
  race: string;
  tier: number;
}

export interface CatalogMapRecord {
  id: number;
  name: string;
}

export interface SpriteSheetEntry {
  category: number;
  url: string;
  columns: number;
  iconSize: number;
  iconIndexRange?: {
    start: number;
    end: number;
  };
}

export interface CatalogSpritesFile {
  defaultSprite: {
    url: string;
    columns: number;
    iconSize: number;
  };
  sheets: SpriteSheetEntry[];
}

export const RACE_CODE_NAMES: Record<RaceCode, string> = {
  [RaceCode.BELMALE]: 'BELMALE',
  [RaceCode.BELFEMALE]: 'BELFEMALE',
  [RaceCode.CORMALE]: 'CORMALE',
  [RaceCode.CORFEMALE]: 'CORFEMALE',
  [RaceCode.ACCRETIA]: 'ACCRETIA',
};

export const BASE_EQUIP_SLOT_NAMES: readonly { index: number; name: string }[] = [
  { index: 0, name: 'Upper Armor' },
  { index: 1, name: 'Lower Armor' },
  { index: 2, name: 'Gloves' },
  { index: 3, name: 'Shoes' },
  { index: 4, name: 'Helmet' },
  { index: 5, name: 'Shield' },
  { index: 6, name: 'Weapon' },
  { index: 7, name: 'Cloak' },
];

export const GENERAL_EQUIP_SLOT_NAMES: readonly { index: number; name: string }[] = [
  { index: 0, name: 'Left Ring' },
  { index: 1, name: 'Right Ring' },
  { index: 2, name: 'Left Amulet' },
  { index: 3, name: 'Right Amulet' },
  { index: 4, name: 'Ammo / Bullet' },
  { index: 5, name: 'Siege / Tool' },
];

const MOUNT_SPRITE_SHEET: Readonly<SpriteSheetEntry> = {
  category: ItemCategory.CLOAK,
  url: '/assets/item-sprites/item-1-39.png',
  columns: 32,
  iconSize: 64,
};

/**
 * Mirrors `IsMountDescriptor` in SynaptixGuard (`MountSystem.cpp`) so Mount items
 * stored in Cloak table (`category = 7`) resolve their icons from Sprite 39
 * (`item-1-39.png` / `item_s0_m38.png`) across Paperdoll, Inventory, Trunk, and Search.
 */
export function isMountCatalogRecord(record: Pick<CatalogItemRecord, 'category' | 'modelCode'>): boolean {
  if (record.category !== ItemCategory.CLOAK || !record.modelCode) {
    return false;
  }
  const desc = Number.parseInt(record.modelCode, 16) >>> 0;
  if (!Number.isFinite(desc) || desc === 0 || desc === 0xffffffff) {
    return false;
  }
  if (((desc >>> 28) & 0xf) !== 0) {
    return false;
  }
  const fixPart = (desc >>> 20) & 0xff;
  const group = (desc >>> 16) & 0xf;
  return fixPart === 200 || group === 8;
}

export const NO_UPGRADE_BITMASK = 0x0fffffff;

const NON_STACKABLE_EQUIPMENT_CATEGORIES: ReadonlySet<ItemCategory> = new Set([
  ItemCategory.UPPER_ARMOR,
  ItemCategory.LOWER_ARMOR,
  ItemCategory.GLOVES,
  ItemCategory.SHOES,
  ItemCategory.HELMET,
  ItemCategory.SHIELD,
  ItemCategory.WEAPON,
  ItemCategory.CLOAK,
  ItemCategory.RING,
  ItemCategory.AMULET,
]);

/**
 * Returns false for equipment/jewelry categories (0..9) where RF ZoneServer requires
 * `nItemCode_D = 0` and 1 row per item in `tbl_ItemCharge`, and true for stackable
 * categories (potions, ammo, talics/ores/booty, boxes, etc.).
 */
export function isStackableItemCategory(category: ItemCategory): boolean {
  return !NON_STACKABLE_EQUIPMENT_CATEGORIES.has(category);
}

/**
 * Packs a `tbl_base.EK0..EK7` equipment key (uint16 item index) with its
 * slot index (`tblCode`) into a 24-bit catalog ID matching `items.json`.
 */
export function packBaseEquipCatalogId(slotIndex: number, ek: number): number {
  return ek >= 0 && ek !== 0xffff ? ((slotIndex & 0xff) << 16) | (ek & 0xffff) : -1;
}

/**
 * Unpacks a `tbl_general.EK0..EK5` or `tbl_supplement.EK6` embellishment key
 * into a 24-bit catalog ID matching `items.json`.
 */
export function unpackEmbellKeyToCatalogId(ek: number): number {
  return ek >= 0 ? (((ek >>> 8) & 0xff) << 16) | ((ek >>> 16) & 0xffff) : -1;
}

/**
 * Unpacks a `tbl_inven.K0..K99` or `tbl_AccountTrunk.K0..K99` key
 * into a 24-bit catalog ID matching `items.json`.
 */
export function unpackInvenKeyToCatalogId(k: number): number {
  return k >= 0 ? (((k >>> 8) & 0xff) << 16) | ((k >>> 16) & 0xffff) : -1;
}

/**
 * Packs a catalog `tableCode` and `itemIndex` into `tbl_ItemCharge.nItemCode_K`.
 */
export function packItemChargeKey(tableCode: number, itemIndex: number): number {
  return (((itemIndex & 0xffff) << 16) | ((tableCode & 0xff) << 8)) | 0;
}

/**
 * Decodes `tbl_base.BaseShape` nibbles 0..5 (upper, lower, gloves, shoes, hair, face),
 * each clamped to `0..4`.
 */
export function decodeBaseShape(baseShape: number): BaseAppearance {
  if (!Number.isFinite(baseShape) || baseShape < 0) {
    return {
      upperIndex: 0,
      lowerIndex: 0,
      glovesIndex: 0,
      shoesIndex: 0,
      hairIndex: 0,
      faceIndex: 0,
    };
  }
  const unsigned = baseShape >>> 0;
  const clampNibble = (shift: number): number => Math.max(0, Math.min(4, (unsigned >>> shift) & 0xf));
  return {
    upperIndex: clampNibble(0),
    lowerIndex: clampNibble(4),
    glovesIndex: clampNibble(8),
    shoesIndex: clampNibble(12),
    hairIndex: clampNibble(16),
    faceIndex: clampNibble(20),
  };
}

/**
 * Decodes a signed 32-bit SQL `INT` (such as `tbl_base.Dalant` / `Gold` over 2.147B)
 * back into its unsigned 32-bit `DWORD` value (`0..4,294,967,295`).
 */
export function decodeUnsignedDword(raw: unknown): number {
  const value = Number(raw ?? 0);
  if (!Number.isFinite(value)) return 0;
  return Math.trunc(value) >>> 0;
}

export function decodeTalicBitmask(bitmask: number): {
  upgradeSlots: number;
  talics: TalicType[];
} {
  if (!Number.isFinite(bitmask) || bitmask === 0 || bitmask === NO_UPGRADE_BITMASK) {
    return { upgradeSlots: 0, talics: [] };
  }

  const unsigned = bitmask >>> 0;
  if (unsigned === 0xffffffff) {
    return { upgradeSlots: 0, talics: [] };
  }

  const rawSlots = (unsigned >>> 28) & 0xf;
  if (rawSlots === 0 || rawSlots > 7) {
    return { upgradeSlots: 0, talics: [] };
  }

  const talics: TalicType[] = [];
  for (let slot = 0; slot < rawSlots; slot += 1) {
    const nibble = (unsigned >>> (slot * 4)) & 0xf;
    if (nibble >= 0 && nibble <= 13) {
      talics.push(nibble as TalicType);
    }
  }

  return { upgradeSlots: rawSlots, talics };
}

export function encodeTalicBitmask(upgradeSlots: number, talics: readonly TalicType[]): number {
  const clampedSlots = Math.max(0, Math.min(7, Math.trunc(upgradeSlots)));
  if (clampedSlots === 0) {
    return NO_UPGRADE_BITMASK;
  }

  let bitmask = (clampedSlots & 0xf) << 28;
  for (let i = 0; i < 7; i += 1) {
    const talic = i < talics.length ? talics[i] : undefined;
    const nibble =
      i < clampedSlots && talic !== undefined && talic >= 0 && talic <= 13
        ? talic & 0xf
        : 0xf;
    bitmask |= (nibble & 0xf) << (i * 4);
  }
  return bitmask >>> 0;
}

export function normalizeRaceCode(rawRace: number): RaceCode {
  if (rawRace >= 0 && rawRace <= 4) {
    return rawRace as RaceCode;
  }
  return RaceCode.CORFEMALE;
}

export function resolveArchetypeFromClassCode(classCode: string): CharacterArchetype {
  const upper = classCode.trim().toUpperCase();
  const typeChar = upper.charAt(1);
  if (typeChar === 'W') return CharacterArchetype.WARRIOR;
  if (typeChar === 'R') return CharacterArchetype.RANGER;
  if (typeChar === 'F') return CharacterArchetype.SPIRITUALIST;
  if (typeChar === 'S') return CharacterArchetype.SPECIALIST;
  return CharacterArchetype.WARRIOR;
}

export interface RawInventoryRow {
  bagIndex: number;
  itemK?: number;
  itemCode?: string | null;
  quantity: number;
  upgradeBitmask: number;
  itemSerial: string;
}

export interface RawEquipmentSource {
  baseK: readonly number[];
  baseU: readonly number[];
  generalK: readonly number[];
  generalU: readonly number[];
  supplementK6?: number;
  supplementU6?: number;
  mountK?: number;
  mountU?: number;
}

export class ItemCodeDecoder {
  private readonly catalogDir: string;
  private loaded = false;
  private itemsById = new Map<number, CatalogItemRecord>();
  private itemsByCode = new Map<string, CatalogItemRecord>();
  private classesByCode = new Map<string, CatalogClassRecord>();
  private mapsById = new Map<number, CatalogMapRecord>();
  private sheetsByCategory = new Map<number, SpriteSheetEntry[]>();
  private defaultSpriteUrl = '/assets/item-sprites/item-1-12.png';

  constructor(catalogDir: string) {
    this.catalogDir = catalogDir;
  }

  private sanitizeOptionalSpriteUrl(url: string | undefined | null): string | undefined {
    if (!url || url.includes('unknown_sprite')) {
      return undefined;
    }
    return url;
  }

  private resolveSpriteSheet(
    category: number,
    iconIndex?: number,
  ): SpriteSheetEntry | undefined {
    const sheets = this.sheetsByCategory.get(category);
    if (!sheets || sheets.length === 0) {
      return undefined;
    }
    if (sheets.length === 1) {
      return sheets[0];
    }
    if (typeof iconIndex === 'number' && Number.isFinite(iconIndex) && iconIndex >= 0) {
      const idx = Math.trunc(iconIndex);
      const exact = sheets.find(
        (sheet) =>
          sheet.iconIndexRange !== undefined &&
          idx >= sheet.iconIndexRange.start &&
          idx <= sheet.iconIndexRange.end,
      );
      if (exact) {
        return exact;
      }
      let bestFallback: SpriteSheetEntry | undefined;
      for (const sheet of sheets) {
        if (sheet.iconIndexRange && idx >= sheet.iconIndexRange.start) {
          if (
            !bestFallback ||
            !bestFallback.iconIndexRange ||
            sheet.iconIndexRange.start > bestFallback.iconIndexRange.start
          ) {
            bestFallback = sheet;
          }
        }
      }
      if (bestFallback) {
        return bestFallback;
      }
    }
    return sheets[0];
  }

  private buildSpriteIcon(
    category: number,
    iconIndex?: number,
    isMount = false,
  ): ItemSpriteDescriptor | undefined {
    const sheet = isMount ? MOUNT_SPRITE_SHEET : this.resolveSpriteSheet(category, iconIndex);
    const url = this.sanitizeOptionalSpriteUrl(sheet?.url);
    if (!sheet || !url) {
      return undefined;
    }
    const safeIconIndex =
      typeof iconIndex === 'number' && Number.isFinite(iconIndex) && iconIndex >= 0
        ? Math.trunc(iconIndex)
        : 0;
    const rangeStart = sheet.iconIndexRange
      ? Math.max(0, Math.trunc(sheet.iconIndexRange.start))
      : 0;
    const columns = Math.max(1, Math.trunc(sheet.columns || 1));
    return {
      url,
      iconIndex: safeIconIndex,
      columns,
      iconSize: 64,
      rangeStart,
    };
  }

  private ensureLoaded(): void {
    if (this.loaded) return;
    this.loaded = true;

    const itemsPath = path.join(this.catalogDir, 'items.json');
    if (fs.existsSync(itemsPath)) {
      try {
        const raw = JSON.parse(fs.readFileSync(itemsPath, 'utf8')) as Record<
          string,
          CatalogItemRecord
        >;
        for (const item of Object.values(raw)) {
          if (typeof item.id === 'number') {
            this.itemsById.set(item.id, item);
          }
          if (typeof item.code === 'string') {
            this.itemsByCode.set(item.code.toLowerCase(), item);
          }
        }
      } catch {
        // Gracefully fall back to empty catalog if JSON is malformed
      }
    }

    const classesPath = path.join(this.catalogDir, 'classes.json');
    if (fs.existsSync(classesPath)) {
      try {
        const raw = JSON.parse(fs.readFileSync(classesPath, 'utf8')) as Record<
          string,
          CatalogClassRecord
        >;
        for (const cls of Object.values(raw)) {
          if (typeof cls.code === 'string') {
            this.classesByCode.set(cls.code.toUpperCase(), cls);
          }
        }
      } catch {
        // Ignore malformed class catalog
      }
    }

    const mapsPath = path.join(this.catalogDir, 'maps.json');
    if (fs.existsSync(mapsPath)) {
      try {
        const raw = JSON.parse(fs.readFileSync(mapsPath, 'utf8')) as Record<
          string,
          CatalogMapRecord
        >;
        for (const mapRec of Object.values(raw)) {
          if (typeof mapRec.id === 'number') {
            this.mapsById.set(mapRec.id, mapRec);
          }
        }
      } catch {
        // Ignore malformed map catalog
      }
    }

    const spritesPath = path.join(this.catalogDir, 'sprites.json');
    if (fs.existsSync(spritesPath)) {
      try {
        const raw = JSON.parse(fs.readFileSync(spritesPath, 'utf8')) as CatalogSpritesFile;
        if (raw.defaultSprite?.url && !raw.defaultSprite.url.includes('unknown_sprite')) {
          this.defaultSpriteUrl = raw.defaultSprite.url;
        }
        if (Array.isArray(raw.sheets)) {
          for (const sheet of raw.sheets) {
            const list = this.sheetsByCategory.get(sheet.category);
            if (list) {
              list.push(sheet);
            } else {
              this.sheetsByCategory.set(sheet.category, [sheet]);
            }
          }
        }
      } catch {
        // Ignore malformed sprites catalog
      }
    }
  }

  public getCatalogStats(): { items: number; classes: number; maps: number } {
    this.ensureLoaded();
    return {
      items: this.itemsById.size,
      classes: this.classesByCode.size,
      maps: this.mapsById.size,
    };
  }

  public resolveClassName(classCode: string): string {
    this.ensureLoaded();
    const hit = this.classesByCode.get(classCode.trim().toUpperCase());
    if (hit) return hit.name;
    return classCode || 'Adventurer';
  }

  public resolveMapName(mapId: number): string {
    this.ensureLoaded();
    const hit = this.mapsById.get(mapId);
    if (hit) return hit.name;
    return `Zone #${mapId}`;
  }

  public resolveItem(itemK?: number, itemCode?: string | null): {
    code: string;
    name: string;
    category: ItemCategory;
    spriteUrl: string | undefined;
    spriteIcon: ItemSpriteDescriptor | undefined;
    itemGrade: number | undefined;
  } {
    this.ensureLoaded();

    let record: CatalogItemRecord | undefined;
    if (typeof itemK === 'number' && itemK >= 0) {
      record = this.itemsById.get(itemK);
    }
    if (!record && itemCode) {
      record = this.itemsByCode.get(itemCode.trim().toLowerCase());
    }

    if (record) {
      const category =
        record.category >= 0 && record.category <= 36
          ? (record.category as ItemCategory)
          : ItemCategory.BOOTY;
      const spriteIcon = this.buildSpriteIcon(
        category,
        record.iconIndex,
        isMountCatalogRecord(record),
      );
      const itemGrade =
        typeof record.grade === 'number' &&
        Number.isInteger(record.grade) &&
        record.grade >= 0 &&
        record.grade <= 11
          ? record.grade
          : 0;
      return {
        code: record.code,
        name: record.name,
        category,
        spriteUrl: spriteIcon?.url,
        spriteIcon,
        itemGrade,
      };
    }

    const inferredTable =
      typeof itemK === 'number' && itemK >= 0 ? (itemK >>> 16) & 0xff : -1;
    const fallbackCategory =
      inferredTable >= 0 && inferredTable <= 36
        ? (inferredTable as ItemCategory)
        : ItemCategory.BOOTY;
    const fallbackCode =
      itemCode?.trim() ||
      (typeof itemK === 'number' && itemK >= 0 ? `item_${itemK & 0xffff}` : 'unknown');
    return {
      code: fallbackCode,
      name: this.formatFallbackItemName(fallbackCode),
      category: fallbackCategory,
      spriteUrl: undefined,
      spriteIcon: undefined,
      itemGrade: 0,
    };
  }

  public decodeEquipment(source: RawEquipmentSource): EquippedSlot[] {
    this.ensureLoaded();
    const slots: EquippedSlot[] = [];

    const resolveGeneralFallbackCategory = (generalIndex: number): ItemCategory => {
      if (generalIndex === 0 || generalIndex === 1) return ItemCategory.RING;
      if (generalIndex === 2 || generalIndex === 3) return ItemCategory.AMULET;
      return ItemCategory.BULLET;
    };

    for (const def of BASE_EQUIP_SLOT_NAMES) {
      const k = source.baseK[def.index] ?? -1;
      const u = source.baseU[def.index] ?? NO_UPGRADE_BITMASK;
      if (k < 0 || k === 0xffffffff) continue;

      const hit = this.itemsById.get(k);
      const resolved = hit ? this.resolveItem(k) : null;
      const itemIndex = k & 0xffff;
      const { upgradeSlots, talics } = decodeTalicBitmask(u);
      slots.push({
        slotIndex: def.index,
        slotName: def.name,
        itemCode: resolved ? resolved.code : `eq_${def.index}_${itemIndex}`,
        itemName: resolved ? resolved.name : `${def.name} #${itemIndex}`,
        category: resolved ? resolved.category : (def.index as ItemCategory),
        upgradeSlots,
        talics,
        durability: 100,
        ...(resolved?.spriteUrl ? { spriteUrl: resolved.spriteUrl } : {}),
        ...(resolved?.spriteIcon ? { spriteIcon: resolved.spriteIcon } : {}),
        ...(resolved?.itemGrade !== undefined ? { itemGrade: resolved.itemGrade } : {}),
      });
    }

    for (const def of GENERAL_EQUIP_SLOT_NAMES) {
      const k = source.generalK[def.index] ?? -1;
      const u = source.generalU[def.index] ?? NO_UPGRADE_BITMASK;
      if (k < 0 || k === 0xffffffff) continue;

      const hit = this.itemsById.get(k);
      const resolved = hit ? this.resolveItem(k) : null;
      const itemIndex = k & 0xffff;
      const { upgradeSlots, talics } = decodeTalicBitmask(u);
      slots.push({
        slotIndex: 8 + def.index,
        slotName: def.name,
        itemCode: resolved ? resolved.code : `emb_${def.index}_${itemIndex}`,
        itemName: resolved ? resolved.name : `${def.name} #${itemIndex}`,
        category: resolved ? resolved.category : resolveGeneralFallbackCategory(def.index),
        upgradeSlots,
        talics,
        ...(resolved?.spriteUrl ? { spriteUrl: resolved.spriteUrl } : {}),
        ...(resolved?.spriteIcon ? { spriteIcon: resolved.spriteIcon } : {}),
        ...(resolved?.itemGrade !== undefined ? { itemGrade: resolved.itemGrade } : {}),
      });
    }

    if (source.supplementK6 !== undefined && source.supplementK6 >= 0) {
      const hit = this.itemsById.get(source.supplementK6);
      const resolved = hit ? this.resolveItem(source.supplementK6) : null;
      const itemIndex = source.supplementK6 & 0xffff;
      const { upgradeSlots, talics } = decodeTalicBitmask(
        source.supplementU6 ?? NO_UPGRADE_BITMASK,
      );
      slots.push({
        slotIndex: 14,
        slotName: 'Ammo 3',
        itemCode: resolved ? resolved.code : `sup_6_${itemIndex}`,
        itemName: resolved ? resolved.name : `Ammo 3 #${itemIndex}`,
        category: resolved ? resolved.category : ItemCategory.BULLET,
        upgradeSlots,
        talics,
        ...(resolved?.spriteUrl ? { spriteUrl: resolved.spriteUrl } : {}),
        ...(resolved?.spriteIcon ? { spriteIcon: resolved.spriteIcon } : {}),
        ...(resolved?.itemGrade !== undefined ? { itemGrade: resolved.itemGrade } : {}),
      });
    }

    if (source.mountK !== undefined && source.mountK >= 0) {
      const hit = this.itemsById.get(source.mountK);
      const resolved = hit ? this.resolveItem(source.mountK) : null;
      const mountSpriteIcon = hit
        ? this.buildSpriteIcon(ItemCategory.CLOAK, hit.iconIndex, true)
        : resolved?.spriteIcon;
      const itemIndex = source.mountK & 0xffff;
      const { upgradeSlots, talics } = decodeTalicBitmask(
        source.mountU ?? NO_UPGRADE_BITMASK,
      );
      slots.push({
        slotIndex: 15,
        slotName: 'Mount',
        itemCode: resolved ? resolved.code : `mount_${itemIndex}`,
        itemName: resolved ? resolved.name : `Mount #${itemIndex}`,
        category: resolved ? resolved.category : ItemCategory.CLOAK,
        upgradeSlots,
        talics,
        ...(mountSpriteIcon?.url ? { spriteUrl: mountSpriteIcon.url } : resolved?.spriteUrl ? { spriteUrl: resolved.spriteUrl } : {}),
        ...(mountSpriteIcon ? { spriteIcon: mountSpriteIcon } : resolved?.spriteIcon ? { spriteIcon: resolved.spriteIcon } : {}),
        ...(resolved?.itemGrade !== undefined ? { itemGrade: resolved.itemGrade } : {}),
      });
    }

    return slots;
  }

  public decodeInventory(rows: readonly RawInventoryRow[]): InventoryItem[] {
    return rows
      .filter((row) => (row.itemK !== undefined && row.itemK >= 0) || Boolean(row.itemCode))
      .map((row) => {
        const resolved = this.resolveItem(row.itemK, row.itemCode);
        const { upgradeSlots, talics } = decodeTalicBitmask(row.upgradeBitmask);
        return {
          bagIndex: row.bagIndex,
          itemSerial: row.itemSerial,
          itemCode: resolved.code,
          itemName: resolved.name,
          category: resolved.category,
          quantity: Math.max(1, row.quantity),
          upgradeSlots,
          talics,
          ...(resolved.spriteUrl ? { spriteUrl: resolved.spriteUrl } : {}),
          ...(resolved.spriteIcon ? { spriteIcon: resolved.spriteIcon } : {}),
          ...(resolved.itemGrade !== undefined ? { itemGrade: resolved.itemGrade } : {}),
        };
      });
  }

  public decodeTrunk(rows: readonly RawInventoryRow[]): TrunkItem[] {
    return rows
      .filter((row) => (row.itemK !== undefined && row.itemK >= 0) || Boolean(row.itemCode))
      .map((row) => {
        const resolved = this.resolveItem(row.itemK, row.itemCode);
        const { upgradeSlots, talics } = decodeTalicBitmask(row.upgradeBitmask);
        return {
          trunkIndex: row.bagIndex,
          itemSerial: row.itemSerial,
          itemCode: resolved.code,
          itemName: resolved.name,
          category: resolved.category,
          quantity: Math.max(1, row.quantity),
          upgradeSlots,
          talics,
          ...(resolved.spriteUrl ? { spriteUrl: resolved.spriteUrl } : {}),
          ...(resolved.spriteIcon ? { spriteIcon: resolved.spriteIcon } : {}),
          ...(resolved.itemGrade !== undefined ? { itemGrade: resolved.itemGrade } : {}),
        };
      });
  }

  public findCatalogItemByCode(code: string): CatalogItemRecord | undefined {
    this.ensureLoaded();
    return this.itemsByCode.get(code.trim().toLowerCase());
  }

  public searchCatalogItems(query: string, limit = 20): CatalogSearchItem[] {
    this.ensureLoaded();
    const safeLimit = Math.max(1, Math.min(50, Math.trunc(limit) || 20));
    const q = query.trim().toLowerCase();

    const toSearchItem = (record: CatalogItemRecord): CatalogSearchItem => {
      const category =
        record.category >= 0 && record.category <= 36
          ? (record.category as ItemCategory)
          : ItemCategory.BOOTY;
      const spriteIcon = this.buildSpriteIcon(
        category,
        record.iconIndex,
        isMountCatalogRecord(record),
      );
      const itemGrade =
        typeof record.grade === 'number' &&
        Number.isInteger(record.grade) &&
        record.grade >= 0 &&
        record.grade <= 11
          ? record.grade
          : 0;
      return {
        id: record.id,
        code: record.code,
        name: record.name,
        category,
        level: record.level ?? 0,
        raceCode: record.raceCode ?? null,
        spriteUrl: spriteIcon?.url ?? this.defaultSpriteUrl,
        ...(spriteIcon ? { spriteIcon } : {}),
        itemGrade,
      };
    };

    if (!q) {
      const initial: CatalogSearchItem[] = [];
      for (const item of this.itemsById.values()) {
        initial.push(toSearchItem(item));
        if (initial.length >= safeLimit) break;
      }
      return initial;
    }

    const scored: Array<{ score: number; record: CatalogItemRecord }> = [];
    for (const record of this.itemsById.values()) {
      const codeLower = record.code.toLowerCase();
      const nameLower = record.name.toLowerCase();

      let score = -1;
      if (codeLower === q) {
        score = 0;
      } else if (codeLower.startsWith(q)) {
        score = 1;
      } else if (nameLower.startsWith(q)) {
        score = 2;
      } else if (codeLower.includes(q) || nameLower.includes(q)) {
        score = 3;
      }

      if (score >= 0) {
        if (scored.length >= 400 && score === 3) {
          // Avoid unbounded intermediate array when query is a very short common substring
          continue;
        }
        scored.push({ score, record });
      }
    }

    scored.sort((a, b) => {
      if (a.score !== b.score) return a.score - b.score;
      const lvDiff = (b.record.level ?? 0) - (a.record.level ?? 0);
      if (lvDiff !== 0) return lvDiff;
      return a.record.id - b.record.id;
    });

    return scored.slice(0, safeLimit).map((entry) => toSearchItem(entry.record));
  }

  private formatFallbackItemName(code: string): string {
    return code
      .replace(/[_-]+/g, ' ')
      .replace(/\b\w/g, (ch) => ch.toUpperCase());
  }
}
