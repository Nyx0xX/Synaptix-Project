import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import type {
  CharacterFullDetails,
  CharacterSummary,
  CharacterUnstuckResult,
  LeaderboardEntry,
  PublicArmoryProfile,
} from '@reforged-faith/shared-contracts';
import { AppError } from '../middlewares/responseEnvelope.js';
import {
  resolveRacialHqMapId,
  type CharacterLookupResult,
  type DistributeItemInput,
  type DistributeItemResult,
  type GameAccountBalance,
  type GameTelemetrySummary,
  type IGameWorldGateway,
  type LeaderboardCategory,
} from './gameWorldGateway.js';
import {
  decodeBaseShape,
  encodeTalicBitmask,
  ItemCodeDecoder,
  normalizeRaceCode,
  resolveArchetypeFromClassCode,
} from './itemCodeDecoder.js';
import type { ServerDisplayReader } from './serverDisplayReader.js';

interface SandboxBaseRow {
  Serial: number;
  AccountSerial: number;
  Name: string;
  Race: number;
  Class: string;
  Lv: number;
  Dalant: number;
  Gold: number;
  TotalPlayMin: number;
  Map: number;
  Online: number;
  EK0: number;
  EU0: number;
  EK1: number;
  EU1: number;
  EK2: number;
  EU2: number;
  EK3: number;
  EU3: number;
  EK4: number;
  EU4: number;
  EK5: number;
  EU5: number;
  EK6: number;
  EU6: number;
  EK7: number;
  EU7: number;
  PvPPoint: number | null;
  CptPoint: number | null;
  KillCnt: number | null;
  DeathCnt: number | null;
  GuildName: string | null;
  ExpPercent: number | null;
  GEK0: number | null;
  GEU0: number | null;
  GEK1: number | null;
  GEU1: number | null;
  GEK2: number | null;
  GEU2: number | null;
  GEK3: number | null;
  GEU3: number | null;
  GEK4: number | null;
  GEU4: number | null;
  GEK5: number | null;
  GEU5: number | null;
  SEK6: number | null;
  SEU6: number | null;
}

export class SandboxGameDriver implements IGameWorldGateway {
  public readonly driverName = 'sandbox' as const;
  private readonly gameDb: DatabaseSync;
  private readonly decoder: ItemCodeDecoder;
  private readonly serverDisplayReader: ServerDisplayReader;
  private readonly unstuckCooldowns = new Map<number, number>();

  constructor(
    gameDb: DatabaseSync,
    decoder: ItemCodeDecoder,
    serverDisplayReader: ServerDisplayReader,
  ) {
    this.gameDb = gameDb;
    this.decoder = decoder;
    this.serverDisplayReader = serverDisplayReader;
  }

  public isReadOnly(): boolean {
    return false;
  }

  public async getTelemetry(): Promise<GameTelemetrySummary> {
    const ini = this.serverDisplayReader.read();
    const row = this.gameDb
      .prepare('SELECT COUNT(*) AS online_count FROM tbl_base WHERE Online = 1')
      .get() as { online_count: number } | undefined;

    const dbOnline = row?.online_count ?? 0;
    const populationCount = ini.user.total > 0 ? ini.user.total : Math.max(dbOnline, 142);

    return {
      online: ini.service.open && ini.service.service,
      populationCount,
      maxPopulation: ini.service.maxUser || 2532,
      raceCounts: {
        bellato: ini.user.bellato || 46,
        cora: ini.user.cora || 54,
        accretia: ini.user.accretia || 42,
      },
    };
  }

  public async getAccountBalance(accountSerial: number): Promise<GameAccountBalance | null> {
    const row = this.gameDb
      .prepare('SELECT serial, Cash, DTEndPrem FROM tbl_rfaccount WHERE serial = ?')
      .get(accountSerial) as
      | { serial: number; Cash: number; DTEndPrem: string | null }
      | undefined;

    if (!row) return null;
    return {
      accountSerial: row.serial,
      cashPoints: row.Cash,
      premiumActiveUntil: row.DTEndPrem,
    };
  }

  public async getCharactersByAccount(accountSerial: number): Promise<CharacterSummary[]> {
    const rows = this.gameDb
      .prepare(
        `SELECT b.Serial, b.AccountSerial, b.Name, b.Race, b.Class, b.Lv, b.Dalant, b.Gold,
                b.Map, b.Online, g.PvPPoint, g.GuildName
         FROM tbl_base b
         LEFT JOIN tbl_general g ON g.Serial = b.Serial
         WHERE b.AccountSerial = ?
         ORDER BY b.Lv DESC, b.Serial ASC`,
      )
      .all(accountSerial) as unknown as Array<{
      Serial: number;
      AccountSerial: number;
      Name: string;
      Race: number;
      Class: string;
      Lv: number;
      Dalant: number;
      Gold: number;
      Map: number;
      Online: number;
      PvPPoint: number | null;
      GuildName: string | null;
    }>;

    return rows.map((row) => ({
      serial: row.Serial,
      name: row.Name,
      race: normalizeRaceCode(row.Race),
      archetype: resolveArchetypeFromClassCode(row.Class),
      className: this.decoder.resolveClassName(row.Class),
      level: Math.max(1, Math.min(75, row.Lv)),
      guildName: row.GuildName ?? null,
      dalant: row.Dalant,
      gold: row.Gold,
      pvpPoints: row.PvPPoint ?? 0,
      online: row.Online === 1,
      lastMapName: this.decoder.resolveMapName(row.Map),
    }));
  }

  public async getCharacterDetails(
    accountSerial: number,
    characterSerial: number,
  ): Promise<CharacterFullDetails | null> {
    const row = this.gameDb
      .prepare(
        `SELECT b.*,
                g.PvPPoint, g.CptPoint, g.KillCnt, g.DeathCnt, g.GuildName, g.ExpPercent,
                g.EK0 AS GEK0, g.EU0 AS GEU0, g.EK1 AS GEK1, g.EU1 AS GEU1,
                g.EK2 AS GEK2, g.EU2 AS GEU2, g.EK3 AS GEK3, g.EU3 AS GEU3,
                g.EK4 AS GEK4, g.EU4 AS GEU4, g.EK5 AS GEK5, g.EU5 AS GEU5,
                s.EK6 AS SEK6, s.EU6 AS SEU6
         FROM tbl_base b
         LEFT JOIN tbl_general g ON g.Serial = b.Serial
         LEFT JOIN tbl_supplement s ON s.Serial = b.Serial
         WHERE b.Serial = ? AND b.AccountSerial = ?`,
      )
      .get(characterSerial, accountSerial) as SandboxBaseRow | undefined;

    if (!row) return null;

    const equipped = this.decoder.decodeEquipment({
      baseK: [row.EK0, row.EK1, row.EK2, row.EK3, row.EK4, row.EK5, row.EK6, row.EK7],
      baseU: [row.EU0, row.EU1, row.EU2, row.EU3, row.EU4, row.EU5, row.EU6, row.EU7],
      generalK: [
        row.GEK0 ?? -1,
        row.GEK1 ?? -1,
        row.GEK2 ?? -1,
        row.GEK3 ?? -1,
        row.GEK4 ?? -1,
        row.GEK5 ?? -1,
      ],
      generalU: [
        row.GEU0 ?? 0x0fffffff,
        row.GEU1 ?? 0x0fffffff,
        row.GEU2 ?? 0x0fffffff,
        row.GEU3 ?? 0x0fffffff,
        row.GEU4 ?? 0x0fffffff,
        row.GEU5 ?? 0x0fffffff,
      ],
      supplementK6: row.SEK6 ?? undefined,
      supplementU6: row.SEU6 ?? undefined,
    });

    const invenRows = this.gameDb
      .prepare(
        `SELECT SlotIndex AS bagIndex, ItemK AS itemK, ItemCode AS itemCode,
                Quantity AS quantity, UpgradeBitmask AS upgradeBitmask, ItemSerial AS itemSerial
         FROM tbl_inven
         WHERE Serial = ?
         ORDER BY SlotIndex ASC`,
      )
      .all(characterSerial) as Array<{
      bagIndex: number;
      itemK: number;
      itemCode: string | null;
      quantity: number;
      upgradeBitmask: number;
      itemSerial: string;
    }>;

    const trunkRows = this.gameDb
      .prepare(
        `SELECT SlotIndex AS bagIndex, ItemK AS itemK, ItemCode AS itemCode,
                Quantity AS quantity, UpgradeBitmask AS upgradeBitmask, ItemSerial AS itemSerial
         FROM tbl_AccountTrunk
         WHERE AccountSerial = ?
         ORDER BY SlotIndex ASC`,
      )
      .all(accountSerial) as Array<{
      bagIndex: number;
      itemK: number;
      itemCode: string | null;
      quantity: number;
      upgradeBitmask: number;
      itemSerial: string;
    }>;

    return {
      serial: row.Serial,
      name: row.Name,
      race: normalizeRaceCode(row.Race),
      archetype: resolveArchetypeFromClassCode(row.Class),
      className: this.decoder.resolveClassName(row.Class),
      level: Math.max(1, Math.min(75, row.Lv)),
      guildName: row.GuildName ?? null,
      dalant: row.Dalant,
      gold: row.Gold,
      pvpPoints: row.PvPPoint ?? 0,
      online: row.Online === 1,
      lastMapName: this.decoder.resolveMapName(row.Map),
      experiencePercent: row.ExpPercent ?? 0,
      contributionPoints: row.CptPoint ?? 0,
      killCount: row.KillCnt ?? 0,
      deathCount: row.DeathCnt ?? 0,
      playTimeMinutes: row.TotalPlayMin,
      equipped,
      inventory: this.decoder.decodeInventory(invenRows),
      trunk: this.decoder.decodeTrunk(trunkRows),
      trunkDalant: trunkRows.length > 0 ? 4_500_000 : 0,
      trunkGold: trunkRows.length > 0 ? 12_500 : 0,
      trunkSlotCount: 100,
      bagCount: 5,
    };
  }

  public async getPublicCharacterArmory(characterName: string): Promise<PublicArmoryProfile | null> {
    const trimmed = characterName.trim();
    if (!trimmed || trimmed.length > 32) {
      return null;
    }

    const row = this.gameDb
      .prepare(
        `SELECT b.Serial, b.Name, b.Race, b.Class, b.Lv, b.Map, b.Online,
                b.EK0, b.EU0, b.EK1, b.EU1, b.EK2, b.EU2, b.EK3, b.EU3,
                b.EK4, b.EU4, b.EK5, b.EU5, b.EK6, b.EU6, b.EK7, b.EU7,
                g.PvPPoint, g.CptPoint, g.KillCnt, g.DeathCnt, g.GuildName,
                g.EK0 AS GEK0, g.EU0 AS GEU0, g.EK1 AS GEK1, g.EU1 AS GEU1,
                g.EK2 AS GEK2, g.EU2 AS GEU2, g.EK3 AS GEK3, g.EU3 AS GEU3,
                g.EK4 AS GEK4, g.EU4 AS GEU4, g.EK5 AS GEK5, g.EU5 AS GEU5,
                s.EK6 AS SEK6, s.EU6 AS SEU6
         FROM tbl_base b
         LEFT JOIN tbl_general g ON g.Serial = b.Serial
         LEFT JOIN tbl_supplement s ON s.Serial = b.Serial
         WHERE LOWER(b.Name) = LOWER(?)`,
      )
      .get(trimmed) as Omit<SandboxBaseRow, 'AccountSerial' | 'Dalant' | 'Gold' | 'TotalPlayMin' | 'ExpPercent'> | undefined;

    if (!row) return null;

    const equipped = this.decoder.decodeEquipment({
      baseK: [row.EK0, row.EK1, row.EK2, row.EK3, row.EK4, row.EK5, row.EK6, row.EK7],
      baseU: [row.EU0, row.EU1, row.EU2, row.EU3, row.EU4, row.EU5, row.EU6, row.EU7],
      generalK: [
        row.GEK0 ?? -1,
        row.GEK1 ?? -1,
        row.GEK2 ?? -1,
        row.GEK3 ?? -1,
        row.GEK4 ?? -1,
        row.GEK5 ?? -1,
      ],
      generalU: [
        row.GEU0 ?? 0x0fffffff,
        row.GEU1 ?? 0x0fffffff,
        row.GEU2 ?? 0x0fffffff,
        row.GEU3 ?? 0x0fffffff,
        row.GEU4 ?? 0x0fffffff,
        row.GEU5 ?? 0x0fffffff,
      ],
      supplementK6: row.SEK6 ?? undefined,
      supplementU6: row.SEU6 ?? undefined,
    });

    return {
      serial: row.Serial,
      name: row.Name,
      race: normalizeRaceCode(row.Race),
      archetype: resolveArchetypeFromClassCode(row.Class),
      className: this.decoder.resolveClassName(row.Class),
      level: Math.max(1, Math.min(75, row.Lv)),
      guildName: row.GuildName ?? null,
      pvpPoints: row.PvPPoint ?? 0,
      contributionPoints: row.CptPoint ?? 0,
      killCount: row.KillCnt ?? 0,
      deathCount: row.DeathCnt ?? 0,
      online: row.Online === 1,
      lastMapName: this.decoder.resolveMapName(row.Map),
      baseAppearance: decodeBaseShape(0),
      equipped,
    };
  }

  public async lookupCharacters(
    query: string,
    limit = 10,
  ): Promise<CharacterLookupResult[]> {
    const trimmed = query.trim();
    if (!trimmed || trimmed.length > 32) {
      return [];
    }

    const safeLimit = Math.max(1, Math.min(10, Math.trunc(Number(limit) || 10)));
    const escapedLike = `%${trimmed.replace(/[\\%_]/g, '\\$&')}%`;
    const isNumeric = /^\d+$/.test(trimmed);

    let rows: Array<{
      Serial: number;
      Name: string;
      Race: number;
      Lv: number;
      Class: string;
    }>;

    if (isNumeric) {
      const serial = Number(trimmed);
      if (!Number.isSafeInteger(serial) || serial < 0) {
        return [];
      }
      rows = this.gameDb
        .prepare(
          `SELECT Serial, Name, Race, Lv, Class
           FROM tbl_base
           WHERE Serial = ? OR Name LIKE ? ESCAPE '\\' COLLATE NOCASE
           ORDER BY CASE WHEN Serial = ? THEN 0 ELSE 1 END, Lv DESC, Serial ASC
           LIMIT ?`,
        )
        .all(serial, escapedLike, serial, safeLimit) as Array<{
        Serial: number;
        Name: string;
        Race: number;
        Lv: number;
        Class: string;
      }>;
    } else {
      rows = this.gameDb
        .prepare(
          `SELECT Serial, Name, Race, Lv, Class
           FROM tbl_base
           WHERE Name LIKE ? ESCAPE '\\' COLLATE NOCASE
           ORDER BY CASE WHEN LOWER(Name) = LOWER(?) THEN 0 ELSE 1 END, Lv DESC, Serial ASC
           LIMIT ?`,
        )
        .all(escapedLike, trimmed, safeLimit) as Array<{
        Serial: number;
        Name: string;
        Race: number;
        Lv: number;
        Class: string;
      }>;
    }

    return rows.map((row) => ({
      serial: row.Serial,
      name: row.Name,
      race: normalizeRaceCode(row.Race),
      level: Math.max(1, Math.min(75, row.Lv)),
      classCode: row.Class,
    }));
  }

  public async unstuckCharacterToHq(
    accountSerial: number,
    characterSerial: number,
  ): Promise<CharacterUnstuckResult> {
    const row = this.gameDb
      .prepare('SELECT Serial, Name, Race, Online FROM tbl_base WHERE Serial = ? AND AccountSerial = ?')
      .get(characterSerial, accountSerial) as
      | { Serial: number; Name: string; Race: number; Online: number }
      | undefined;

    if (!row) {
      throw new AppError(
        404,
        'CHARACTER_NOT_FOUND',
        `Character #${characterSerial} not found on your account.`,
      );
    }

    if (row.Online === 1) {
      throw new AppError(
        409,
        'CHARACTER_ONLINE',
        'Log out of the game first to use Emergency HQ Rescue.',
      );
    }

    const now = Date.now();
    const cooldownUntil = this.unstuckCooldowns.get(characterSerial) ?? 0;
    if (cooldownUntil > now) {
      throw new AppError(
        429,
        'UNSTUCK_COOLDOWN',
        'Emergency HQ Unstuck can only be used once every 30 minutes per character.',
      );
    }

    const hqMap = resolveRacialHqMapId(normalizeRaceCode(row.Race));
    this.gameDb
      .prepare('UPDATE tbl_base SET Map = ? WHERE Serial = ? AND AccountSerial = ?')
      .run(hqMap, characterSerial, accountSerial);

    this.unstuckCooldowns.set(characterSerial, now + 30 * 60_000);

    return {
      serial: row.Serial,
      name: row.Name,
      relocatedMapName: this.decoder.resolveMapName(hqMap),
      cooldownSeconds: 1800,
    };
  }

  public async getLeaderboards(
    category: LeaderboardCategory,
    limit: number,
  ): Promise<LeaderboardEntry[]> {
    const safeLimit = Math.max(1, Math.min(100, limit));

    if (category === 'patriarch') {
      const rows = this.gameDb
        .prepare(
          `SELECT p.CharacterSerial, p.CharacterName, b.Race, b.Class, b.Lv,
                  g.GuildName, g.PvPPoint, g.CptPoint, g.KillCnt, b.Online
           FROM tbl_Patriarch p
           JOIN tbl_base b ON b.Serial = p.CharacterSerial
           LEFT JOIN tbl_general g ON g.Serial = b.Serial
           ORDER BY p.Race ASC
           LIMIT ?`,
        )
        .all(safeLimit) as Array<{
        CharacterSerial: number;
        CharacterName: string;
        Race: number;
        Class: string;
        Lv: number;
        GuildName: string | null;
        PvPPoint: number | null;
        CptPoint: number | null;
        KillCnt: number | null;
        Online: number;
      }>;

      return rows.map((row, idx) => ({
        rank: idx + 1,
        characterSerial: row.CharacterSerial,
        characterName: row.CharacterName,
        race: normalizeRaceCode(row.Race),
        archetype: resolveArchetypeFromClassCode(row.Class),
        level: Math.max(1, Math.min(75, row.Lv)),
        guildName: row.GuildName ?? null,
        pvpPoints: row.PvPPoint ?? 0,
        contributionPoints: row.CptPoint ?? 0,
        killCount: row.KillCnt ?? 0,
        online: row.Online === 1,
      }));
    }

    if (category === 'guild') {
      const rows = this.gameDb
        .prepare(
          `SELECT gd.MasterSerial, b.Name, gd.Race, b.Class, b.Lv, gd.id AS GuildName,
                  g.PvPPoint, gd.GuildPoints AS CptPoint, g.KillCnt, b.Online
           FROM tbl_Guild gd
           JOIN tbl_base b ON b.Serial = gd.MasterSerial
           LEFT JOIN tbl_general g ON g.Serial = b.Serial
           ORDER BY gd.GuildPoints DESC, gd.Grade DESC
           LIMIT ?`,
        )
        .all(safeLimit) as Array<{
        MasterSerial: number;
        Name: string;
        Race: number;
        Class: string;
        Lv: number;
        GuildName: string;
        PvPPoint: number | null;
        CptPoint: number;
        KillCnt: number | null;
        Online: number;
      }>;

      return rows.map((row, idx) => ({
        rank: idx + 1,
        characterSerial: row.MasterSerial,
        characterName: row.Name,
        race: normalizeRaceCode(row.Race),
        archetype: resolveArchetypeFromClassCode(row.Class),
        level: Math.max(1, Math.min(75, row.Lv)),
        guildName: row.GuildName,
        pvpPoints: row.PvPPoint ?? 0,
        contributionPoints: row.CptPoint ?? 0,
        killCount: row.KillCnt ?? 0,
        online: row.Online === 1,
      }));
    }

    const orderBy =
      category === 'pvp'
        ? 'COALESCE(g.PvPPoint, 0) DESC, b.Lv DESC'
        : category === 'cpt'
          ? 'COALESCE(g.CptPoint, 0) DESC, b.Lv DESC'
          : 'b.Lv DESC, COALESCE(g.PvPPoint, 0) DESC';

    const rows = this.gameDb
      .prepare(
        `SELECT b.Serial, b.Name, b.Race, b.Class, b.Lv, g.GuildName,
                g.PvPPoint, g.CptPoint, g.KillCnt, b.Online
         FROM tbl_base b
         LEFT JOIN tbl_general g ON g.Serial = b.Serial
         ORDER BY ${orderBy}
         LIMIT ?`,
      )
      .all(safeLimit) as Array<{
      Serial: number;
      Name: string;
      Race: number;
      Class: string;
      Lv: number;
      GuildName: string | null;
      PvPPoint: number | null;
      CptPoint: number | null;
      KillCnt: number | null;
      Online: number;
    }>;

    return rows.map((row, idx) => ({
      rank: idx + 1,
      characterSerial: row.Serial,
      characterName: row.Name,
      race: normalizeRaceCode(row.Race),
      archetype: resolveArchetypeFromClassCode(row.Class),
      level: Math.max(1, Math.min(75, row.Lv)),
      guildName: row.GuildName ?? null,
      pvpPoints: row.PvPPoint ?? 0,
      contributionPoints: row.CptPoint ?? 0,
      killCount: row.KillCnt ?? 0,
      online: row.Online === 1,
    }));
  }

  public async adjustCashPoints(accountSerial: number, delta: number): Promise<number> {
    const existing = this.gameDb
      .prepare('SELECT Cash FROM tbl_rfaccount WHERE serial = ?')
      .get(accountSerial) as { Cash: number } | undefined;

    if (!existing) {
      return 0;
    }

    const nextBalance = Math.max(0, existing.Cash + delta);
    this.gameDb
      .prepare('UPDATE tbl_rfaccount SET Cash = ? WHERE serial = ?')
      .run(nextBalance, accountSerial);
    return nextBalance;
  }

  public async grantPremiumDays(accountSerial: number, days: number): Promise<string> {
    const existing = this.gameDb
      .prepare('SELECT DTEndPrem FROM tbl_rfaccount WHERE serial = ?')
      .get(accountSerial) as { DTEndPrem: string | null } | undefined;

    const now = Date.now();
    const currentExpiry = existing?.DTEndPrem ? Date.parse(existing.DTEndPrem) : 0;
    const baseMs = Number.isFinite(currentExpiry) && currentExpiry > now ? currentExpiry : now;
    const nextExpiry = new Date(baseMs + days * 24 * 60 * 60 * 1000).toISOString();

    this.gameDb
      .prepare('UPDATE tbl_rfaccount SET DTEndPrem = ?, accounttype = 1 WHERE serial = ?')
      .run(nextExpiry, accountSerial);

    return nextExpiry;
  }

  public async distributeItem(input: DistributeItemInput): Promise<DistributeItemResult> {
    const charRow = this.gameDb
      .prepare('SELECT Serial FROM tbl_base WHERE Serial = ?')
      .get(input.characterSerial) as { Serial: number } | undefined;

    if (!charRow) {
      throw new AppError(404, 'CHARACTER_NOT_FOUND', `Character serial ${input.characterSerial} not found in sandbox.`);
    }

    const usedSlots = this.gameDb
      .prepare('SELECT SlotIndex FROM tbl_inven WHERE Serial = ? ORDER BY SlotIndex ASC')
      .all(input.characterSerial) as Array<{ SlotIndex: number }>;

    const occupied = new Set(usedSlots.map((s) => s.SlotIndex));
    let targetSlot = 0;
    while (occupied.has(targetSlot) && targetSlot < 100) {
      targetSlot += 1;
    }
    if (targetSlot >= 100) {
      throw new AppError(409, 'INVENTORY_FULL', `Inventory full for character serial ${input.characterSerial}.`);
    }

    const catalogItem = this.decoder.findCatalogItemByCode(input.itemCode);
    const itemK = catalogItem?.id ?? -1;
    const upgradeBitmask = encodeTalicBitmask(input.upgradeSlots, input.talics);
    const itemSerial = `SBX-${crypto.randomBytes(6).toString('hex').toUpperCase()}`;

    this.gameDb
      .prepare(
        `INSERT INTO tbl_inven (Serial, SlotIndex, ItemK, ItemCode, Quantity, UpgradeBitmask, ItemSerial)
         VALUES (?, ?, ?, ?, ?, ?, ?)`,
      )
      .run(
        input.characterSerial,
        targetSlot,
        itemK,
        input.itemCode,
        input.quantity,
        upgradeBitmask,
        itemSerial,
      );

    return {
      delivered: true,
      itemSerial,
      slotIndex: targetSlot,
      message: `Delivered ${input.quantity}x ${input.itemCode} to bag slot ${targetSlot}.`,
    };
  }

  public async setAccountStatus(
    accountSerial: number,
    status: 'ACTIVE' | 'SUSPENDED' | 'BANNED',
    reason: string | null,
  ): Promise<void> {
    this.gameDb
      .prepare('UPDATE tbl_rfaccount SET ban_status = ?, ban_reason = ? WHERE serial = ?')
      .run(status, reason, accountSerial);
  }
}
