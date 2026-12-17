import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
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

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);

export const DEFAULT_CATALOG_DIR = path.resolve(__dirname, '..', '..', 'data', 'catalog');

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

const CATEGORY_LOWER_NAMES: readonly string[] = Array.from({ length: 37 }, (_, code) => {
  const enumName = ItemCategory[code];
  return typeof enumName === 'string' ? enumName.toLowerCase() : 'booty';
});

const CATEGORY_NAME_TO_CODE = new Map<string, number>();
for (let code = 0; code < CATEGORY_LOWER_NAMES.length; code += 1) {
  const lower = CATEGORY_LOWER_NAMES[code]!;
  CATEGORY_NAME_TO_CODE.set(lower, code);
  CATEGORY_NAME_TO_CODE.set(lower.replace(/_/g, ' '), code);
  CATEGORY_NAME_TO_CODE.set(lower.replace(/_/g, '-'), code);
}

function normalizeCategoryCode(rawCategory: number): number {
  return rawCategory >= 0 && rawCategory <= 36 ? Math.trunc(rawCategory) : ItemCategory.BOOTY;
}

function parseCategoryFilter(category: number | string | null | undefined): number | null {
  if (category === undefined || category === null) return null;
  if (typeof category === 'number') {
    if (!Number.isFinite(category)) return null;
    const truncated = Math.trunc(category);
    return truncated >= 0 && truncated <= 36 ? truncated : -1;
  }
  const normalized = category.trim().toLowerCase();
  if (!normalized || normalized === 'all') return null;
  if (/^\d+$/.test(normalized)) {
    const parsed = Number.parseInt(normalized, 10);
    return parsed >= 0 && parsed <= 36 ? parsed : -1;
  }
  return CATEGORY_NAME_TO_CODE.get(normalized) ?? -1;
}

interface CatalogIndexState {
  itemsById: Map<number, CatalogItemRecord>;
  itemsByCode: Map<string, CatalogItemRecord>;
  ordinalByCode: Map<string, number>;
  classesByCode: Map<string, CatalogClassRecord>;
  mapsById: Map<number, CatalogMapRecord>;
  sheetsByCategory: Map<number, SpriteSheetEntry[]>;
  defaultSpriteUrl: string;
  records: CatalogItemRecord[];
  lowerCodes: string[];
  lowerNames: string[];
  lowerCategories: string[];
  categoryCodes: Uint8Array;
  trigramIndex: Map<string, Uint32Array>;
  codePrefix1: Map<string, Uint32Array>;
  codePrefix2: Map<string, Uint32Array>;
  namePrefix1: Map<string, Uint32Array>;
  namePrefix2: Map<string, Uint32Array>;
  categoryBuckets: Map<number, Uint32Array>;
}

function pushDeduplicatedPosting(
  buckets: Map<string, number[]>,
  key: string,
  ordinal: number,
): void {
  const list = buckets.get(key);
  if (list) {
    if (list[list.length - 1] !== ordinal) {
      list.push(ordinal);
    }
  } else {
    buckets.set(key, [ordinal]);
  }
}

function finalizePostingMap(buckets: Map<string, number[]>): Map<string, Uint32Array> {
  const result = new Map<string, Uint32Array>();
  for (const [key, list] of buckets.entries()) {
    result.set(key, Uint32Array.from(list));
  }
  return result;
}

function indexTrigramsForText(
  buckets: Map<string, number[]>,
  text: string,
  ordinal: number,
): void {
  const end = text.length - 2;
  for (let i = 0; i < end; i += 1) {
    pushDeduplicatedPosting(buckets, text.slice(i, i + 3), ordinal);
  }
}

function gallopLowerBound(arr: Uint32Array, target: number, start: number): number {
  const len = arr.length;
  if (start >= len || arr[start]! >= target) return start;
  let step = 1;
  let lo = start;
  let hi = start + step;
  while (hi < len && arr[hi]! < target) {
    lo = hi;
    step <<= 1;
    hi = lo + step;
  }
  if (hi > len) hi = len;
  while (lo < hi) {
    const mid = (lo + hi) >>> 1;
    if (arr[mid]! < target) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo;
}

/**
 * Lazily streams the intersection of pre-sorted `Uint32Array` posting lists
 * (ordered by ascending length) with zero intermediate array allocations,
 * terminating as soon as `visitor` returns `false`.
 */
function forEachIntersection(
  lists: readonly Uint32Array[],
  visitor: (ordinal: number) => boolean,
): void {
  const k = lists.length;
  if (k === 0) return;
  const shortest = lists[0]!;
  if (k === 1) {
    for (let i = 0; i < shortest.length; i += 1) {
      if (!visitor(shortest[i]!)) return;
    }
    return;
  }

  const cursors = new Int32Array(k);
  for (let i = 0; i < shortest.length; i += 1) {
    const candidate = shortest[i]!;
    let matched = true;
    for (let j = 1; j < k; j += 1) {
      const list = lists[j]!;
      const pos = gallopLowerBound(list, candidate, cursors[j]!);
      cursors[j] = pos;
      if (pos >= list.length) {
        return;
      }
      if (list[pos] !== candidate) {
        matched = false;
        break;
      }
    }
    if (matched) {
      if (!visitor(candidate)) return;
    }
  }
}

function buildCatalogIndexState(rawFiles: {
  itemsRaw: string | null;
  classesRaw: string | null;
  mapsRaw: string | null;
  spritesRaw: string | null;
}): CatalogIndexState {
  const itemsById = new Map<number, CatalogItemRecord>();
  const itemsByCode = new Map<string, CatalogItemRecord>();
  const classesByCode = new Map<string, CatalogClassRecord>();
  const mapsById = new Map<number, CatalogMapRecord>();
  const sheetsByCategory = new Map<number, SpriteSheetEntry[]>();
  let defaultSpriteUrl = '/assets/item-sprites/item-1-12.png';

  if (rawFiles.itemsRaw) {
    try {
      const raw = JSON.parse(rawFiles.itemsRaw) as Record<string, CatalogItemRecord>;
      for (const item of Object.values(raw)) {
        if (typeof item.id === 'number') {
          itemsById.set(item.id, item);
        }
        if (typeof item.code === 'string') {
          itemsByCode.set(item.code.toLowerCase(), item);
        }
      }
    } catch {
      // Gracefully fall back to empty catalog if JSON is malformed
    }
  }

  if (rawFiles.classesRaw) {
    try {
      const raw = JSON.parse(rawFiles.classesRaw) as Record<string, CatalogClassRecord>;
      for (const cls of Object.values(raw)) {
        if (typeof cls.code === 'string') {
          classesByCode.set(cls.code.toUpperCase(), cls);
        }
      }
    } catch {
      // Ignore malformed class catalog
    }
  }

  if (rawFiles.mapsRaw) {
    try {
      const raw = JSON.parse(rawFiles.mapsRaw) as Record<string, CatalogMapRecord>;
      for (const mapRec of Object.values(raw)) {
        if (typeof mapRec.id === 'number') {
          mapsById.set(mapRec.id, mapRec);
        }
      }
    } catch {
      // Ignore malformed map catalog
    }
  }

  if (rawFiles.spritesRaw) {
    try {
      const raw = JSON.parse(rawFiles.spritesRaw) as CatalogSpritesFile;
      if (raw.defaultSprite?.url && !raw.defaultSprite.url.includes('unknown_sprite')) {
        defaultSpriteUrl = raw.defaultSprite.url;
      }
      if (Array.isArray(raw.sheets)) {
        for (const sheet of raw.sheets) {
          const list = sheetsByCategory.get(sheet.category);
          if (list) {
            list.push(sheet);
          } else {
            sheetsByCategory.set(sheet.category, [sheet]);
          }
        }
      }
    } catch {
      // Ignore malformed sprites catalog
    }
  }

  // Sort once by (level DESC, id ASC) so every posting list is pre-sorted in final rank order
  const records = Array.from(itemsById.values());
  records.sort((a, b) => {
    const lvDiff = (b.level ?? 0) - (a.level ?? 0);
    if (lvDiff !== 0) return lvDiff;
    return a.id - b.id;
  });

  const count = records.length;
  const lowerCodes = new Array<string>(count);
  const lowerNames = new Array<string>(count);
  const lowerCategories = new Array<string>(count);
  const categoryCodes = new Uint8Array(count);
  const ordinalByCode = new Map<string, number>();

  const trigramTemp = new Map<string, number[]>();
  const codePrefix1Temp = new Map<string, number[]>();
  const codePrefix2Temp = new Map<string, number[]>();
  const namePrefix1Temp = new Map<string, number[]>();
  const namePrefix2Temp = new Map<string, number[]>();
  const categoryTemp = new Map<number, number[]>();

  for (let idx = 0; idx < count; idx += 1) {
    const record = records[idx]!;
    const codeLower = typeof record.code === 'string' ? record.code.toLowerCase() : '';
    const nameLower = typeof record.name === 'string' ? record.name.toLowerCase() : '';
    const catCode = normalizeCategoryCode(record.category);

    lowerCodes[idx] = codeLower;
    lowerNames[idx] = nameLower;
    categoryCodes[idx] = catCode;
    lowerCategories[idx] = CATEGORY_LOWER_NAMES[catCode] ?? 'booty';

    if (codeLower && !ordinalByCode.has(codeLower)) {
      ordinalByCode.set(codeLower, idx);
    }

    const catList = categoryTemp.get(catCode);
    if (catList) {
      catList.push(idx);
    } else {
      categoryTemp.set(catCode, [idx]);
    }

    if (codeLower.length >= 1) {
      pushDeduplicatedPosting(codePrefix1Temp, codeLower.slice(0, 1), idx);
      if (codeLower.length >= 2) {
        pushDeduplicatedPosting(codePrefix2Temp, codeLower.slice(0, 2), idx);
      }
      if (codeLower.length >= 3) {
        indexTrigramsForText(trigramTemp, codeLower, idx);
      }
    }

    if (nameLower.length >= 1) {
      pushDeduplicatedPosting(namePrefix1Temp, nameLower.slice(0, 1), idx);
      if (nameLower.length >= 2) {
        pushDeduplicatedPosting(namePrefix2Temp, nameLower.slice(0, 2), idx);
      }
      if (nameLower.length >= 3) {
        indexTrigramsForText(trigramTemp, nameLower, idx);
      }
    }
  }

  const categoryBuckets = new Map<number, Uint32Array>();
  for (const [catCode, list] of categoryTemp.entries()) {
    categoryBuckets.set(catCode, Uint32Array.from(list));
  }

  return {
    itemsById,
    itemsByCode,
    ordinalByCode,
    classesByCode,
    mapsById,
    sheetsByCategory,
    defaultSpriteUrl,
    records,
    lowerCodes,
    lowerNames,
    lowerCategories,
    categoryCodes,
    trigramIndex: finalizePostingMap(trigramTemp),
    codePrefix1: finalizePostingMap(codePrefix1Temp),
    codePrefix2: finalizePostingMap(codePrefix2Temp),
    namePrefix1: finalizePostingMap(namePrefix1Temp),
    namePrefix2: finalizePostingMap(namePrefix2Temp),
    categoryBuckets,
  };
}

async function readOptionalFileAsync(filePath: string): Promise<string | null> {
  try {
    return await fs.promises.readFile(filePath, 'utf8');
  } catch {
    return null;
  }
}

function readOptionalFileSync(filePath: string): string | null {
  try {
    if (!fs.existsSync(filePath)) return null;
    return fs.readFileSync(filePath, 'utf8');
  } catch {
    return null;
  }
}

async function loadCatalogStateAsync(catalogDir: string): Promise<CatalogIndexState> {
  const [itemsRaw, classesRaw, mapsRaw, spritesRaw] = await Promise.all([
    readOptionalFileAsync(path.join(catalogDir, 'items.json')),
    readOptionalFileAsync(path.join(catalogDir, 'classes.json')),
    readOptionalFileAsync(path.join(catalogDir, 'maps.json')),
    readOptionalFileAsync(path.join(catalogDir, 'sprites.json')),
  ]);
  return buildCatalogIndexState({ itemsRaw, classesRaw, mapsRaw, spritesRaw });
}

function loadCatalogStateSync(catalogDir: string): CatalogIndexState {
  return buildCatalogIndexState({
    itemsRaw: readOptionalFileSync(path.join(catalogDir, 'items.json')),
    classesRaw: readOptionalFileSync(path.join(catalogDir, 'classes.json')),
    mapsRaw: readOptionalFileSync(path.join(catalogDir, 'maps.json')),
    spritesRaw: readOptionalFileSync(path.join(catalogDir, 'sprites.json')),
  });
}

let defaultCatalogState: CatalogIndexState | null = null;
let defaultCatalogWarmupPromise: Promise<CatalogIndexState> | null = null;

/**
 * Asynchronously warms the pre-lowercased trigram + prefix inverted index for `items.json`
 * using non-blocking `fs.promises.readFile`. Safe to await multiple times; concurrent calls
 * coalesce onto the same in-flight load.
 */
export async function warmCatalogIndexAsync(catalogDir = DEFAULT_CATALOG_DIR): Promise<void> {
  const resolved = path.resolve(catalogDir);
  if (resolved === DEFAULT_CATALOG_DIR) {
    if (defaultCatalogState) return;
    if (!defaultCatalogWarmupPromise) {
      defaultCatalogWarmupPromise = loadCatalogStateAsync(resolved)
        .then((state) => {
          if (!defaultCatalogState) {
            defaultCatalogState = state;
          }
          return defaultCatalogState;
        })
        .finally(() => {
          defaultCatalogWarmupPromise = null;
        });
    }
    await defaultCatalogWarmupPromise;
    return;
  }

  await loadCatalogStateAsync(resolved);
}

/**
 * Returns the exact live count of items in the catalog (e.g. `72,831` for the AoP 4.15 catalog).
 */
export function getCatalogTotalCount(catalogDir = DEFAULT_CATALOG_DIR): number {
  const resolved = path.resolve(catalogDir);
  if (resolved === DEFAULT_CATALOG_DIR) {
    if (!defaultCatalogState) {
      defaultCatalogState = loadCatalogStateSync(resolved);
    }
    return defaultCatalogState.records.length;
  }
  return loadCatalogStateSync(resolved).records.length;
}

// Kick off non-blocking boot warmup for the default catalog on first module load.
if (fs.existsSync(path.join(DEFAULT_CATALOG_DIR, 'items.json'))) {
  void warmCatalogIndexAsync(DEFAULT_CATALOG_DIR).catch(() => {
    // Synchronous fallback will recover if async boot warmup fails.
  });
}

export class ItemCodeDecoder {
  private readonly catalogDir: string;
  private readonly resolvedCatalogDir: string;
  private state: CatalogIndexState | null = null;
  private instanceWarmupPromise: Promise<CatalogIndexState> | null = null;

  constructor(catalogDir: string) {
    this.catalogDir = catalogDir;
    this.resolvedCatalogDir = path.resolve(catalogDir);
    if (this.resolvedCatalogDir === DEFAULT_CATALOG_DIR && defaultCatalogState) {
      this.state = defaultCatalogState;
    }
  }

  public async warmCatalogIndexAsync(): Promise<void> {
    if (this.state) return;
    if (this.resolvedCatalogDir === DEFAULT_CATALOG_DIR) {
      await warmCatalogIndexAsync(DEFAULT_CATALOG_DIR);
      if (defaultCatalogState) {
        this.state = defaultCatalogState;
        return;
      }
    }
    if (!this.instanceWarmupPromise) {
      this.instanceWarmupPromise = loadCatalogStateAsync(this.resolvedCatalogDir)
        .then((loaded) => {
          if (!this.state) {
            this.state = loaded;
          }
          return this.state;
        })
        .finally(() => {
          this.instanceWarmupPromise = null;
        });
    }
    await this.instanceWarmupPromise;
  }

  private ensureLoaded(): CatalogIndexState {
    if (this.state) return this.state;
    if (this.resolvedCatalogDir === DEFAULT_CATALOG_DIR) {
      if (!defaultCatalogState) {
        defaultCatalogState = loadCatalogStateSync(this.resolvedCatalogDir);
      }
      this.state = defaultCatalogState;
      return this.state;
    }
    this.state = loadCatalogStateSync(this.resolvedCatalogDir);
    return this.state;
  }

  private sanitizeOptionalSpriteUrl(url: string | undefined | null): string | undefined {
    if (!url || url.includes('unknown_sprite')) {
      return undefined;
    }
    return url;
  }

  private resolveSpriteSheet(
    state: CatalogIndexState,
    category: number,
    iconIndex?: number,
  ): SpriteSheetEntry | undefined {
    const sheets = state.sheetsByCategory.get(category);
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
    state: CatalogIndexState,
    category: number,
    iconIndex?: number,
    isMount = false,
  ): ItemSpriteDescriptor | undefined {
    const sheet = isMount
      ? MOUNT_SPRITE_SHEET
      : this.resolveSpriteSheet(state, category, iconIndex);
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

  public getCatalogTotalCount(): number {
    return this.ensureLoaded().records.length;
  }

  public getCatalogStats(): { items: number; classes: number; maps: number } {
    const state = this.ensureLoaded();
    return {
      items: state.itemsById.size,
      classes: state.classesByCode.size,
      maps: state.mapsById.size,
    };
  }

  public resolveClassName(classCode: string): string {
    const state = this.ensureLoaded();
    const hit = state.classesByCode.get(classCode.trim().toUpperCase());
    if (hit) return hit.name;
    return classCode || 'Adventurer';
  }

  public resolveMapName(mapId: number): string {
    const state = this.ensureLoaded();
    const hit = state.mapsById.get(mapId);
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
    const state = this.ensureLoaded();

    let record: CatalogItemRecord | undefined;
    if (typeof itemK === 'number' && itemK >= 0) {
      record = state.itemsById.get(itemK);
    }
    if (!record && itemCode) {
      record = state.itemsByCode.get(itemCode.trim().toLowerCase());
    }

    if (record) {
      const category =
        record.category >= 0 && record.category <= 36
          ? (record.category as ItemCategory)
          : ItemCategory.BOOTY;
      const spriteIcon = this.buildSpriteIcon(
        state,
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
    const state = this.ensureLoaded();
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

      const hit = state.itemsById.get(k);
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

      const hit = state.itemsById.get(k);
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
      const hit = state.itemsById.get(source.supplementK6);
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
      const hit = state.itemsById.get(source.mountK);
      const resolved = hit ? this.resolveItem(source.mountK) : null;
      const mountSpriteIcon = hit
        ? this.buildSpriteIcon(state, ItemCategory.CLOAK, hit.iconIndex, true)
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
    const state = this.ensureLoaded();
    return state.itemsByCode.get(code.trim().toLowerCase());
  }

  private toSearchItem(state: CatalogIndexState, record: CatalogItemRecord): CatalogSearchItem {
    const category =
      record.category >= 0 && record.category <= 36
        ? (record.category as ItemCategory)
        : ItemCategory.BOOTY;
    const spriteIcon = this.buildSpriteIcon(
      state,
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
      spriteUrl: spriteIcon?.url ?? state.defaultSpriteUrl,
      ...(spriteIcon ? { spriteIcon } : {}),
      itemGrade,
    };
  }

  public searchCatalogItems(query: string, limit?: number): CatalogSearchItem[];
  public searchCatalogItems(
    query: string,
    category: number | string | null | undefined,
    limit?: number,
  ): CatalogSearchItem[];
  public searchCatalogItems(
    query: string,
    categoryOrLimit?: number | string | null,
    maybeLimit?: number,
  ): CatalogSearchItem[] {
    const state = this.ensureLoaded();

    let categoryFilter: number | null = null;
    let rawLimit: number | undefined;
    if (
      maybeLimit !== undefined ||
      typeof categoryOrLimit === 'string' ||
      categoryOrLimit === null
    ) {
      categoryFilter = parseCategoryFilter(categoryOrLimit);
      rawLimit = maybeLimit;
    } else {
      rawLimit = categoryOrLimit;
    }

    if (categoryFilter === -1) {
      return [];
    }

    const safeLimit = Math.max(1, Math.min(50, Math.trunc(rawLimit ?? 20) || 20));
    const q = query.trim().toLowerCase();

    if (!q) {
      const results: CatalogSearchItem[] = [];
      if (categoryFilter !== null) {
        const bucket = state.categoryBuckets.get(categoryFilter);
        if (!bucket) return results;
        const cap = Math.min(safeLimit, bucket.length);
        for (let i = 0; i < cap; i += 1) {
          results.push(this.toSearchItem(state, state.records[bucket[i]!]!));
        }
        return results;
      }
      const cap = Math.min(safeLimit, state.records.length);
      for (let i = 0; i < cap; i += 1) {
        results.push(this.toSearchItem(state, state.records[i]!));
      }
      return results;
    }

    const tier0: number[] = [];
    const tier1: number[] = [];
    const tier2: number[] = [];
    const tier3: number[] = [];

    const exactOrdinal = state.ordinalByCode.get(q);
    let exactMatchedOrdinal = -1;
    if (
      exactOrdinal !== undefined &&
      (categoryFilter === null || state.categoryCodes[exactOrdinal] === categoryFilter)
    ) {
      tier0.push(exactOrdinal);
      exactMatchedOrdinal = exactOrdinal;
    }

    if (q.length <= 2) {
      const codeBucket = (q.length === 1 ? state.codePrefix1 : state.codePrefix2).get(q);
      if (codeBucket) {
        for (let i = 0; i < codeBucket.length; i += 1) {
          const idx = codeBucket[i]!;
          if (idx === exactMatchedOrdinal) continue;
          if (categoryFilter !== null && state.categoryCodes[idx] !== categoryFilter) continue;
          tier1.push(idx);
          if (tier0.length + tier1.length >= safeLimit) break;
        }
      }

      if (tier0.length + tier1.length < safeLimit) {
        const seen = new Set<number>([...tier0, ...tier1]);
        const nameBucket = (q.length === 1 ? state.namePrefix1 : state.namePrefix2).get(q);
        if (nameBucket) {
          for (let i = 0; i < nameBucket.length; i += 1) {
            const idx = nameBucket[i]!;
            if (seen.has(idx)) continue;
            if (categoryFilter !== null && state.categoryCodes[idx] !== categoryFilter) continue;
            seen.add(idx);
            tier2.push(idx);
            if (tier0.length + tier1.length + tier2.length >= safeLimit) break;
          }
        }

        if (tier0.length + tier1.length + tier2.length < safeLimit) {
          const scanList =
            categoryFilter !== null ? state.categoryBuckets.get(categoryFilter) : undefined;
          if (categoryFilter !== null) {
            if (scanList) {
              for (let i = 0; i < scanList.length; i += 1) {
                const idx = scanList[i]!;
                if (seen.has(idx)) continue;
                if (
                  state.lowerCodes[idx]!.includes(q) ||
                  state.lowerNames[idx]!.includes(q)
                ) {
                  tier3.push(idx);
                  if (tier0.length + tier1.length + tier2.length + tier3.length >= safeLimit) {
                    break;
                  }
                }
              }
            }
          } else {
            for (let idx = 0; idx < state.records.length; idx += 1) {
              if (seen.has(idx)) continue;
              if (
                state.lowerCodes[idx]!.includes(q) ||
                state.lowerNames[idx]!.includes(q)
              ) {
                tier3.push(idx);
                if (tier0.length + tier1.length + tier2.length + tier3.length >= safeLimit) {
                  break;
                }
              }
            }
          }
        }
      }
    } else {
      // 3+ char query: lazily intersect pre-sorted Uint32Array trigram + prefix posting lists
      const baseLists: Uint32Array[] = [];
      const seenTrigrams = new Set<string>();
      const end = q.length - 2;
      for (let i = 0; i < end; i += 1) {
        const tri = q.slice(i, i + 3);
        if (seenTrigrams.has(tri)) continue;
        seenTrigrams.add(tri);
        const list = state.trigramIndex.get(tri);
        if (!list || list.length === 0) {
          return [];
        }
        baseLists.push(list);
      }

      if (categoryFilter !== null) {
        const catBucket = state.categoryBuckets.get(categoryFilter);
        if (!catBucket || catBucket.length === 0) {
          return [];
        }
        baseLists.push(catBucket);
      }

      const prefix2 = q.slice(0, 2);
      const seen = new Set<number>(tier0);

      // Phase 1: code prefix matches (tier1) — skips entirely if no codes start with prefix2
      if (tier0.length < safeLimit) {
        const codeP2 = state.codePrefix2.get(prefix2);
        if (codeP2 && codeP2.length > 0) {
          const lists1 = [...baseLists, codeP2].sort((a, b) => a.length - b.length);
          forEachIntersection(lists1, (idx) => {
            if (seen.has(idx)) return true;
            if (state.lowerCodes[idx]!.startsWith(q)) {
              seen.add(idx);
              tier1.push(idx);
              return tier0.length + tier1.length < safeLimit;
            }
            return true;
          });
        }
      }

      // Phase 2: name prefix matches (tier2) — skips entirely if no names start with prefix2
      if (tier0.length + tier1.length < safeLimit) {
        const nameP2 = state.namePrefix2.get(prefix2);
        if (nameP2 && nameP2.length > 0) {
          const lists2 = [...baseLists, nameP2].sort((a, b) => a.length - b.length);
          forEachIntersection(lists2, (idx) => {
            if (seen.has(idx)) return true;
            if (state.lowerNames[idx]!.startsWith(q)) {
              seen.add(idx);
              tier2.push(idx);
              return tier0.length + tier1.length + tier2.length < safeLimit;
            }
            return true;
          });
        }
      }

      // Phase 3: substring matches (tier3) — stops immediately once safeLimit items are gathered
      if (tier0.length + tier1.length + tier2.length < safeLimit) {
        const lists3 = [...baseLists].sort((a, b) => a.length - b.length);
        forEachIntersection(lists3, (idx) => {
          if (seen.has(idx)) return true;
          if (state.lowerCodes[idx]!.includes(q) || state.lowerNames[idx]!.includes(q)) {
            seen.add(idx);
            tier3.push(idx);
            return tier0.length + tier1.length + tier2.length + tier3.length < safeLimit;
          }
          return true;
        });
      }
    }

    const out: CatalogSearchItem[] = [];
    for (const bucket of [tier0, tier1, tier2, tier3]) {
      for (let i = 0; i < bucket.length && out.length < safeLimit; i += 1) {
        out.push(this.toSearchItem(state, state.records[bucket[i]!]!));
      }
      if (out.length >= safeLimit) break;
    }
    return out;
  }

  private formatFallbackItemName(code: string): string {
    return code
      .replace(/[_-]+/g, ' ')
      .replace(/\b\w/g, (ch) => ch.toUpperCase());
  }
}
