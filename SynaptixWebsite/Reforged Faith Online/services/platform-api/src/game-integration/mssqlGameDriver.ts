import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import sql from 'mssql';
import {
  ItemCategory,
  type CharacterFullDetails,
  type CharacterSummary,
  type CharacterUnstuckResult,
  type LeaderboardEntry,
  type PublicArmoryProfile,
} from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../configuration/environment.js';
import { AppError } from '../middlewares/responseEnvelope.js';
import {
  resolveRacialHqMapId,
  type AdjustCashPointsOptions,
  type DistributeItemInput,
  type DistributeItemResult,
  type GameAccountBalance,
  type GameTelemetrySummary,
  type IGameWorldGateway,
  type LeaderboardCategory,
} from './gameWorldGateway.js';
import {
  decodeBaseShape,
  decodeUnsignedDword,
  encodeTalicBitmask,
  isStackableItemCategory,
  ItemCodeDecoder,
  NO_UPGRADE_BITMASK,
  normalizeRaceCode,
  packBaseEquipCatalogId,
  packItemChargeKey,
  type RawInventoryRow,
  resolveArchetypeFromClassCode,
  unpackEmbellKeyToCatalogId,
  unpackInvenKeyToCatalogId,
} from './itemCodeDecoder.js';
import type { ServerDisplayReader } from './serverDisplayReader.js';
import {
  SynaptixAuthClient,
  SynaptixAuthError,
  type SynaptixSessionSnapshot,
} from './synaptixAuthClient.js';

const execFileAsync = promisify(execFile);

const SAFE_SQL_IDENTIFIER_REGEX = /^[A-Za-z0-9_]+$/;

export class LiveWritesDisabledError extends Error {
  public readonly code = 'LIVE_WRITES_DISABLED';

  constructor(operation: string) {
    super(
      `Refusing live SQL Server write '${operation}' because RF_ALLOW_LIVE_WRITES is false.`,
    );
    this.name = 'LiveWritesDisabledError';
  }
}

export interface ItemChargeInsertRow {
  avatorSerial: number;
  itemK: number;
  itemD: number;
  itemU: number;
}

/**
 * Builds `tbl_ItemCharge` insert rows according to RF Online AoP 4.15 ZoneServer rules:
 * - Stackable categories (potions, ammo, ores/talics/booty, boxes, etc.): 1 row with `nItemCode_D = quantity`.
 * - Non-stackable equipment/jewelry categories (`0..9`): `quantity` separate rows, each with `nItemCode_D = 0`.
 */
export function buildItemChargeRows(
  catalogItem: { id: number; category: number },
  input: DistributeItemInput,
): ItemChargeInsertRow[] {
  const tableCode = (catalogItem.id >>> 16) & 0xff;
  const itemIndex = catalogItem.id & 0xffff;
  const itemK = packItemChargeKey(tableCode, itemIndex);
  const itemU = encodeTalicBitmask(input.upgradeSlots, input.talics);
  const category =
    catalogItem.category >= 0 && catalogItem.category <= 36
      ? (catalogItem.category as ItemCategory)
      : ItemCategory.BOOTY;
  const qty = Math.max(1, Math.trunc(input.quantity));

  if (isStackableItemCategory(category)) {
    return [
      {
        avatorSerial: Math.trunc(input.characterSerial),
        itemK,
        itemD: qty,
        itemU,
      },
    ];
  }

  return Array.from({ length: qty }, () => ({
    avatorSerial: Math.trunc(input.characterSerial),
    itemK,
    itemD: 0,
    itemU,
  }));
}

/**
 * Builds a valid T-SQL batch for `sqlcmd` that inserts `tbl_ItemCharge` rows
 * into a table variable before serializing `nSerial` as JSON (SQL Server forbids
 * `FOR JSON PATH` directly on `INSERT ... OUTPUT`).
 */
export function buildSqlcmdItemChargeInsertSql(
  worldDb: string,
  chargeRows: ReadonlyArray<ItemChargeInsertRow>,
): string {
  if (!SAFE_SQL_IDENTIFIER_REGEX.test(worldDb)) {
    throw new Error(`Invalid RF_DB_WORLD identifier '${worldDb}'.`);
  }
  if (chargeRows.length === 0) {
    throw new Error('chargeRows must not be empty.');
  }
  const valuesClause = chargeRows
    .map(
      (row) =>
        `(${Math.trunc(row.avatorSerial)}, ${Math.trunc(row.itemK)}, ${Math.trunc(row.itemD)}, ${Math.trunc(row.itemU)}, -1)`,
    )
    .join(', ');
  return (
    `SET NOCOUNT ON; ` +
    `DECLARE @out TABLE (nSerial INT); ` +
    `INSERT INTO [${worldDb}].[dbo].[tbl_ItemCharge] ` +
    `([nAvatorSerial], [nItemCode_K], [nItemCode_D], [nItemCode_U], [T]) ` +
    `OUTPUT INSERTED.[nSerial] INTO @out ` +
    `VALUES ${valuesClause}; ` +
    `SELECT nSerial FROM @out FOR JSON PATH;`
  );
}

interface CachedValue<T> {
  value: T;
  expiresAt: number;
}

/**
 * Live RF Online AoP 4.15 Gateway (v2).
 * - Accounts, billing, sessions, and bans are routed exclusively through Synaptix-AuthServer REST API.
 * - RF_WORLD SQL Server is used only for character, equipment, inventory, trunk, leaderboard, and tbl_ItemCharge queries.
 * - Enforces strict read-only safety unless RF_ALLOW_LIVE_WRITES=true.
 */
export class MssqlAoP415GameDriver implements IGameWorldGateway {
  public readonly driverName: 'mssql' | 'synaptix';
  private readonly env: PlatformEnvironment;
  private readonly decoder: ItemCodeDecoder;
  private readonly serverDisplayReader: ServerDisplayReader;
  private readonly authClient: SynaptixAuthClient;
  private readonly customItemChargeExecutor?: (
    worldDb: string,
    rows: ItemChargeInsertRow[],
  ) => Promise<number[]>;
  private poolPromise: Promise<sql.ConnectionPool> | null = null;
  private telemetryCache: CachedValue<GameTelemetrySummary> | null = null;
  private sessionsCache: CachedValue<SynaptixSessionSnapshot[]> | null = null;
  private readonly unstuckCooldowns = new Map<number, number>();

  constructor(
    env: PlatformEnvironment,
    decoder: ItemCodeDecoder,
    serverDisplayReader: ServerDisplayReader,
    authClient?: SynaptixAuthClient,
    customItemChargeExecutor?: (
      worldDb: string,
      rows: ItemChargeInsertRow[],
    ) => Promise<number[]>,
  ) {
    this.env = env;
    this.driverName = env.RF_GAME_DRIVER === 'synaptix' ? 'synaptix' : 'mssql';
    this.decoder = decoder;
    this.serverDisplayReader = serverDisplayReader;
    this.authClient = authClient ?? new SynaptixAuthClient(env);
    this.customItemChargeExecutor = customItemChargeExecutor;
    if (!env.RF_MSSQL_PASSWORD && env.NODE_ENV !== 'test') {
      console.warn(
        '[platform-api] RF_MSSQL_PASSWORD is empty: falling back to sqlcmd (one process per query). Configure a least-privilege SQL login for pooled connections.',
      );
    }
  }

  public async close(): Promise<void> {
    const pending = this.poolPromise;
    this.poolPromise = null;
    if (!pending) return;
    try {
      const pool = await pending;
      await pool.close();
    } catch {
      // Pool already failed or closed
    }
  }

  public isReadOnly(): boolean {
    return !this.env.RF_ALLOW_LIVE_WRITES;
  }

  private assertLiveWritesAllowed(operation: string): void {
    if (!this.env.RF_ALLOW_LIVE_WRITES) {
      throw new LiveWritesDisabledError(operation);
    }
  }

  private getValidatedWorldDbName(): string {
    const worldDb = this.env.RF_DB_WORLD;
    if (!SAFE_SQL_IDENTIFIER_REGEX.test(worldDb)) {
      throw new Error(`Invalid RF_DB_WORLD identifier '${worldDb}'.`);
    }
    return worldDb;
  }

  private getPool(): Promise<sql.ConnectionPool> {
    if (this.poolPromise) {
      return this.poolPromise;
    }

    const connecting: Promise<sql.ConnectionPool> = (async () => {
      const worldDb = this.getValidatedWorldDbName();
      const pool = new sql.ConnectionPool({
        server: this.env.RF_MSSQL_HOST,
        port: this.env.RF_MSSQL_PORT,
        user: this.env.RF_MSSQL_USER,
        password: this.env.RF_MSSQL_PASSWORD,
        database: worldDb,
        options: {
          encrypt: this.env.RF_MSSQL_ENCRYPT,
          trustServerCertificate: this.env.RF_MSSQL_TRUST_SERVER_CERTIFICATE,
        },
      });
      pool.on('error', (err: Error) => {
        console.error(`[platform-api] MSSQL pool error: ${err.message}`);
        if (this.poolPromise === connecting) {
          this.poolPromise = null;
        }
      });
      return pool.connect();
    })();

    this.poolPromise = connecting;
    connecting.catch(() => {
      if (this.poolPromise === connecting) {
        this.poolPromise = null;
      }
    });
    return connecting;
  }

  private isWindowsAuth(): boolean {
    return !this.env.RF_MSSQL_PASSWORD;
  }

  /**
   * Executes a parameterized RF_WORLD query using `mssql` (SQL auth) or
   * `sqlcmd -E` (Windows Integrated Auth when RF_MSSQL_PASSWORD is empty).
   * All parameters are strictly validated finite integers.
   */
  private async queryWorldRows(
    querySql: string,
    intParams: Record<string, number> = {},
  ): Promise<Array<Record<string, unknown>>> {
    const worldDb = this.getValidatedWorldDbName();

    for (const [key, val] of Object.entries(intParams)) {
      if (!Number.isInteger(val)) {
        throw new Error(`Invalid integer parameter '${key}' for RF_WORLD query.`);
      }
    }

    if (!this.isWindowsAuth()) {
      const pool = await this.getPool();
      const req = pool.request();
      for (const [key, val] of Object.entries(intParams)) {
        req.input(key, sql.Int, val);
      }
      const result = await req.query(querySql);
      return result.recordset as Array<Record<string, unknown>>;
    }

    let renderedSql = querySql;
    for (const [key, val] of Object.entries(intParams)) {
      renderedSql = renderedSql.replace(new RegExp(`@${key}\\b`, 'g'), String(val));
    }

    const wrappedSql = `SET NOCOUNT ON; SELECT q.* FROM (${renderedSql}) AS q FOR JSON PATH`;
    const serverTarget =
      this.env.RF_MSSQL_HOST === '127.0.0.1' ? 'localhost' : this.env.RF_MSSQL_HOST;
    const { stdout } = await execFileAsync(
      'sqlcmd',
      ['-S', serverTarget, '-E', '-d', worldDb, '-y', '0', '-Q', wrappedSql],
      { maxBuffer: 16 * 1024 * 1024 },
    );

    const trimmed = stdout.replace(/\r?\n/g, '').trim();
    if (!trimmed) return [];
    return JSON.parse(trimmed) as Array<Record<string, unknown>>;
  }

  private async getCachedSessions(): Promise<SynaptixSessionSnapshot[]> {
    const now = Date.now();
    if (this.sessionsCache && this.sessionsCache.expiresAt > now) {
      return this.sessionsCache.value;
    }
    try {
      const sessions = await this.authClient.getSessions();
      this.sessionsCache = { value: sessions, expiresAt: now + 3_000 };
      return sessions;
    } catch {
      return this.sessionsCache?.value ?? [];
    }
  }

  public async getTelemetry(): Promise<GameTelemetrySummary> {
    const now = Date.now();
    if (this.telemetryCache && this.telemetryCache.expiresAt > now) {
      return this.telemetryCache.value;
    }

    try {
      const [overview, worlds] = await Promise.all([
        this.authClient.getOverview(),
        this.authClient.getWorlds(),
      ]);
      const activeWorlds = worlds.filter((w) => w.open);
      const totalOnline =
        activeWorlds.length > 0
          ? activeWorlds.reduce((acc, w) => acc + Number(w.online_users ?? 0), 0)
          : overview.in_world_sessions;
      const maxPop =
        activeWorlds.length > 0
          ? activeWorlds.reduce((acc, w) => acc + Number(w.max_users ?? 0), 0)
          : 2532;

      const summary: GameTelemetrySummary = {
        online:
          !overview.maintenance_mode &&
          (overview.connected_worlds > 0 || overview.external_login_open),
        populationCount: totalOnline,
        maxPopulation: maxPop || 2532,
        raceCounts: {
          bellato: Number(overview.race_counts?.bellato ?? 0),
          cora: Number(overview.race_counts?.cora ?? 0),
          accretia: Number(overview.race_counts?.accretia ?? 0),
        },
      };
      this.telemetryCache = { value: summary, expiresAt: now + 5_000 };
      return summary;
    } catch {
      const ini = this.serverDisplayReader.read();
      return {
        online: ini.service.open && ini.service.service,
        populationCount: ini.user.total,
        maxPopulation: ini.service.maxUser,
        raceCounts: {
          bellato: ini.user.bellato,
          cora: ini.user.cora,
          accretia: ini.user.accretia,
        },
      };
    }
  }

  public async getAccountBalance(accountSerial: number): Promise<GameAccountBalance | null> {
    try {
      const billing = await this.authClient.getBilling(accountSerial);
      return {
        accountSerial: billing.profile.account_serial,
        cashPoints: Number(billing.profile.cash_balance ?? 0),
        premiumActiveUntil: billing.profile.premium_end_at ?? null,
      };
    } catch (err) {
      if (err instanceof SynaptixAuthError && err.status === 404) {
        return null;
      }
      throw err;
    }
  }

  public async getCharactersByAccount(accountSerial: number): Promise<CharacterSummary[]> {
    const worldDb = this.getValidatedWorldDbName();
    const [rows, sessions] = await Promise.all([
      this.queryWorldRows(
        `SELECT b.Serial, b.Name, b.Race, b.Class, b.Lv, b.Dalant, b.Gold, b.BaseShape,
                g.Map, g.PvpPoint AS PvPPoint, gd.id AS GuildName
         FROM [${worldDb}].[dbo].[tbl_base] b
         LEFT JOIN [${worldDb}].[dbo].[tbl_general] g ON g.Serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_Guild] gd ON gd.Serial = g.GuildSerial
         WHERE b.AccountSerial = @accountSerial AND b.DCK = 0`,
        { accountSerial },
      ),
      this.getCachedSessions(),
    ]);

    const onlineCharNames = new Set(
      sessions
        .filter((s) => s.account_serial === accountSerial && s.phase === 'InWorld' && s.char_name)
        .map((s) => s.char_name!.trim().toLowerCase()),
    );

    return rows
      .sort((a, b) => Number(b['Lv'] ?? 1) - Number(a['Lv'] ?? 1))
      .map((row) => {
        const classCode = String(row['Class'] ?? '');
        const charName = String(row['Name'] ?? '');
        return {
          serial: Number(row['Serial']),
          name: charName,
          race: normalizeRaceCode(Number(row['Race'] ?? 0)),
          archetype: resolveArchetypeFromClassCode(classCode),
          className: this.decoder.resolveClassName(classCode),
          level: Math.max(1, Math.min(75, Number(row['Lv'] ?? 1))),
          guildName: row['GuildName'] ? String(row['GuildName']) : null,
          dalant: decodeUnsignedDword(row['Dalant']),
          gold: decodeUnsignedDword(row['Gold']),
          pvpPoints: Number(row['PvPPoint'] ?? 0),
          online: onlineCharNames.has(charName.trim().toLowerCase()),
          lastMapName: this.decoder.resolveMapName(Number(row['Map'] ?? 0)),
          baseAppearance: decodeBaseShape(Number(row['BaseShape'] ?? 0)),
        };
      });
  }

  private extractMountEquipment(
    mountRows: ReadonlyArray<Record<string, unknown>>,
  ): { mountK?: number; mountU?: number } {
    const mRow = mountRows[0];
    if (!mRow) return {};
    const rawTable = mRow['TableCode'];
    const rawIndex = mRow['ItemIndex'];
    if (
      rawTable === null ||
      rawTable === undefined ||
      rawIndex === null ||
      rawIndex === undefined
    ) {
      return {};
    }
    const tableCode = Number(rawTable);
    const itemIndex = Number(rawIndex);
    if (!Number.isFinite(tableCode) || tableCode < 0 || !Number.isFinite(itemIndex) || itemIndex < 0) {
      return {};
    }
    return {
      mountK: ((tableCode & 0xff) << 16) | (itemIndex & 0xffff),
      mountU: Number(mRow['Upgrade'] ?? NO_UPGRADE_BITMASK),
    };
  }

  public async getCharacterDetails(
    accountSerial: number,
    characterSerial: number,
  ): Promise<CharacterFullDetails | null> {
    const worldDb = this.getValidatedWorldDbName();
    const [baseRows, sessions] = await Promise.all([
      this.queryWorldRows(
        `SELECT TOP 1 b.*,
                g.Map, g.BagNum, g.PvpPoint AS PvPPoint, g.TotalPlayMin, g.Exp,
                g.EK0 AS GEK0, g.EK1 AS GEK1, g.EK2 AS GEK2,
                g.EK3 AS GEK3, g.EK4 AS GEK4, g.EK5 AS GEK5,
                s.EK6 AS SEK6,
                pv.PvpPoint AS CptPoint, pv.[Kill] AS KillCnt, pv.[Death] AS DeathCnt,
                gd.id AS GuildName
         FROM [${worldDb}].[dbo].[tbl_base] b
         LEFT JOIN [${worldDb}].[dbo].[tbl_general] g ON g.Serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_supplement] s ON s.Serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_pvporderview] pv ON pv.serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_Guild] gd ON gd.Serial = g.GuildSerial
         WHERE b.Serial = @serial AND b.AccountSerial = @accountSerial AND b.DCK = 0`,
        { serial: characterSerial, accountSerial },
      ),
      this.getCachedSessions(),
    ]);

    const row = baseRows[0];
    if (!row) return null;

    const [invenRows, trunkRows, mountRows] = await Promise.all([
      this.queryWorldRows(
        `SELECT TOP 1 * FROM [${worldDb}].[dbo].[tbl_inven] WHERE Serial = @serial`,
        { serial: characterSerial },
      ),
      this.queryWorldRows(
        `SELECT TOP 1 * FROM [${worldDb}].[dbo].[tbl_AccountTrunk] WHERE AccountSerial = @accountSerial`,
        { accountSerial },
      ),
      this.queryWorldRows(
        `SELECT TOP 1 TableCode, ItemIndex, Upgrade FROM [${worldDb}].[dbo].[tbl_Synaptix_DB_ModMountSystem] WHERE Serial = @serial`,
        { serial: characterSerial },
      ).catch(() => []),
    ]);

    const classCode = String(row['Class'] ?? '');
    const charName = String(row['Name'] ?? '');
    const isOnline = sessions.some(
      (s) =>
        s.account_serial === accountSerial &&
        s.phase === 'InWorld' &&
        s.char_name?.trim().toLowerCase() === charName.trim().toLowerCase(),
    );

    const sek6Raw = row['SEK6'] !== undefined && row['SEK6'] !== null ? Number(row['SEK6']) : -1;
    const { mountK, mountU } = this.extractMountEquipment(mountRows);
    const equipped = this.decoder.decodeEquipment({
      baseK: Array.from({ length: 8 }, (_, i) =>
        packBaseEquipCatalogId(i, Number(row[`EK${i}`] ?? -1)),
      ),
      baseU: Array.from({ length: 8 }, (_, i) => Number(row[`EU${i}`] ?? NO_UPGRADE_BITMASK)),
      generalK: Array.from({ length: 6 }, (_, i) =>
        unpackEmbellKeyToCatalogId(Number(row[`GEK${i}`] ?? -1)),
      ),
      generalU: Array.from({ length: 6 }, () => NO_UPGRADE_BITMASK),
      supplementK6: sek6Raw >= 0 ? unpackEmbellKeyToCatalogId(sek6Raw) : undefined,
      supplementU6: NO_UPGRADE_BITMASK,
      mountK,
      mountU,
    });

    const bagCount = Math.min(5, Math.max(1, Math.trunc(Number(row['BagNum']) || 5)));
    const invenRow = invenRows[0];
    const rawInventory: RawInventoryRow[] = [];
    if (invenRow) {
      const bagLimit = bagCount * 20;
      for (let i = 0; i < bagLimit; i += 1) {
        const k = Number(invenRow[`K${i}`] ?? -1);
        const catalogId = unpackInvenKeyToCatalogId(k);
        if (catalogId < 0) continue;
        const d = Number(invenRow[`D${i}`] ?? 1);
        const u = Number(invenRow[`U${i}`] ?? NO_UPGRADE_BITMASK);
        const s = invenRow[`S${i}`];
        rawInventory.push({
          bagIndex: i,
          itemK: catalogId,
          quantity: Math.max(1, d),
          upgradeBitmask: u,
          itemSerial: s !== undefined && s !== null ? String(s) : `${characterSerial}_bag_${i}`,
        });
      }
    }

    const raceCode = normalizeRaceCode(Number(row['Race'] ?? 0));
    const factionIndex = raceCode <= 1 ? 0 : raceCode <= 3 ? 1 : 2;
    const decodeTrunkCurrency = (raw: unknown): number => {
      if (raw === undefined || raw === null) return 0;
      const num = Number(raw);
      if (!Number.isFinite(num)) return 0;
      if (num < 0 && Number.isInteger(num)) {
        return decodeUnsignedDword(num);
      }
      return Math.max(0, Math.trunc(num));
    };

    const trunkRow = trunkRows[0];
    const trunkSlotCount = Math.min(
      100,
      Math.max(20, Math.trunc(Number(trunkRow?.['EstSlot']) || 100)),
    );
    const trunkDalant = decodeTrunkCurrency(
      trunkRow?.[`Dalant${factionIndex}`] ?? trunkRow?.['Dalant'],
    );
    const trunkGold = decodeTrunkCurrency(
      trunkRow?.[`Gold${factionIndex}`] ?? trunkRow?.['Gold'],
    );
    const rawTrunk: RawInventoryRow[] = [];
    if (trunkRow) {
      for (let i = 0; i < trunkSlotCount; i += 1) {
        const k = Number(trunkRow[`K${i}`] ?? -1);
        const catalogId = unpackInvenKeyToCatalogId(k);
        if (catalogId < 0) continue;
        const d = Number(trunkRow[`D${i}`] ?? 1);
        const u = Number(trunkRow[`U${i}`] ?? NO_UPGRADE_BITMASK);
        const s = trunkRow[`S${i}`];
        rawTrunk.push({
          bagIndex: i,
          itemK: catalogId,
          quantity: Math.max(1, d),
          upgradeBitmask: u,
          itemSerial: s !== undefined && s !== null ? String(s) : `${accountSerial}_trunk_${i}`,
        });
      }
    }

    return {
      serial: Number(row['Serial']),
      name: charName,
      race: raceCode,
      archetype: resolveArchetypeFromClassCode(classCode),
      className: this.decoder.resolveClassName(classCode),
      level: Math.max(1, Math.min(75, Number(row['Lv'] ?? 1))),
      guildName: row['GuildName'] ? String(row['GuildName']) : null,
      dalant: decodeUnsignedDword(row['Dalant']),
      gold: decodeUnsignedDword(row['Gold']),
      pvpPoints: Number(row['PvPPoint'] ?? 0),
      online: isOnline,
      lastMapName: this.decoder.resolveMapName(Number(row['Map'] ?? 0)),
      baseAppearance: decodeBaseShape(Number(row['BaseShape'] ?? 0)),
      experiencePercent: Math.max(0, Math.min(100, Number(row['Exp'] ?? 0))),
      contributionPoints: Number(row['CptPoint'] ?? row['PvPPoint'] ?? 0),
      killCount: Math.max(0, Number(row['KillCnt'] ?? 0)),
      deathCount: Math.max(0, Number(row['DeathCnt'] ?? 0)),
      playTimeMinutes: Math.max(0, Number(row['TotalPlayMin'] ?? 0)),
      equipped,
      inventory: this.decoder.decodeInventory(rawInventory),
      trunk: this.decoder.decodeTrunk(rawTrunk),
      trunkDalant,
      trunkGold,
      trunkSlotCount,
      bagCount,
    };
  }

  public async getPublicCharacterArmory(
    characterName: string,
  ): Promise<PublicArmoryProfile | null> {
    const trimmed = characterName.trim();
    if (!trimmed || trimmed.length > 32) {
      return null;
    }

    const worldDb = this.getValidatedWorldDbName();
    // Hex-encode name bytes (`[0-9a-f]+`) so `CONVERT(varchar(64), 0x...)` is 100% SQL-injection safe
    // and compares literal `[` / `]` brackets cleanly in SQL Server.
    const nameHex = Buffer.from(trimmed, 'utf8').toString('hex');

    const [rows, sessions] = await Promise.all([
      this.queryWorldRows(
        `SELECT TOP 1 b.Serial, b.Name, b.Race, b.Class, b.Lv, b.BaseShape,
                b.EK0, b.EK1, b.EK2, b.EK3, b.EK4, b.EK5, b.EK6, b.EK7,
                b.EU0, b.EU1, b.EU2, b.EU3, b.EU4, b.EU5, b.EU6, b.EU7,
                g.Map, g.PvpPoint AS PvPPoint,
                g.EK0 AS GEK0, g.EK1 AS GEK1, g.EK2 AS GEK2,
                g.EK3 AS GEK3, g.EK4 AS GEK4, g.EK5 AS GEK5,
                s.EK6 AS SEK6,
                pv.PvpPoint AS CptPoint, pv.[Kill] AS KillCnt, pv.[Death] AS DeathCnt,
                gd.id AS GuildName
         FROM [${worldDb}].[dbo].[tbl_base] b
         LEFT JOIN [${worldDb}].[dbo].[tbl_general] g ON g.Serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_supplement] s ON s.Serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_pvporderview] pv ON pv.serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_Guild] gd ON gd.Serial = g.GuildSerial
         WHERE b.DCK = 0
           AND LOWER(LTRIM(RTRIM(b.Name))) = LOWER(CONVERT(varchar(64), 0x${nameHex}))`,
      ),
      this.getCachedSessions(),
    ]);

    const row = rows[0];
    if (!row) return null;

    const charSerial = Number(row['Serial']);
    const [mountRows] = await Promise.all([
      Number.isInteger(charSerial)
        ? this.queryWorldRows(
            `SELECT TOP 1 TableCode, ItemIndex, Upgrade FROM [${worldDb}].[dbo].[tbl_Synaptix_DB_ModMountSystem] WHERE Serial = @serial`,
            { serial: charSerial },
          ).catch(() => [])
        : Promise.resolve([]),
    ]);

    const classCode = String(row['Class'] ?? '');
    const charName = String(row['Name'] ?? '');
    const isOnline = sessions.some(
      (s) =>
        s.phase === 'InWorld' &&
        s.char_name?.trim().toLowerCase() === charName.trim().toLowerCase(),
    );

    const sek6Raw = row['SEK6'] !== undefined && row['SEK6'] !== null ? Number(row['SEK6']) : -1;
    const { mountK, mountU } = this.extractMountEquipment(mountRows);
    const equipped = this.decoder.decodeEquipment({
      baseK: Array.from({ length: 8 }, (_, i) =>
        packBaseEquipCatalogId(i, Number(row[`EK${i}`] ?? -1)),
      ),
      baseU: Array.from({ length: 8 }, (_, i) => Number(row[`EU${i}`] ?? NO_UPGRADE_BITMASK)),
      generalK: Array.from({ length: 6 }, (_, i) =>
        unpackEmbellKeyToCatalogId(Number(row[`GEK${i}`] ?? -1)),
      ),
      generalU: Array.from({ length: 6 }, () => NO_UPGRADE_BITMASK),
      supplementK6: sek6Raw >= 0 ? unpackEmbellKeyToCatalogId(sek6Raw) : undefined,
      supplementU6: NO_UPGRADE_BITMASK,
      mountK,
      mountU,
    });

    return {
      serial: Number(row['Serial']),
      name: charName,
      race: normalizeRaceCode(Number(row['Race'] ?? 0)),
      archetype: resolveArchetypeFromClassCode(classCode),
      className: this.decoder.resolveClassName(classCode),
      level: Math.max(1, Math.min(75, Number(row['Lv'] ?? 1))),
      guildName: row['GuildName'] ? String(row['GuildName']) : null,
      pvpPoints: Math.max(0, Number(row['PvPPoint'] ?? 0)),
      contributionPoints: Math.max(0, Number(row['CptPoint'] ?? row['PvPPoint'] ?? 0)),
      killCount: Math.max(0, Number(row['KillCnt'] ?? 0)),
      deathCount: Math.max(0, Number(row['DeathCnt'] ?? 0)),
      online: isOnline,
      lastMapName: this.decoder.resolveMapName(Number(row['Map'] ?? 0)),
      baseAppearance: decodeBaseShape(Number(row['BaseShape'] ?? 0)),
      equipped,
    };
  }

  public async unstuckCharacterToHq(
    accountSerial: number,
    characterSerial: number,
  ): Promise<CharacterUnstuckResult> {
    this.assertLiveWritesAllowed('unstuckCharacterToHq');
    const worldDb = this.getValidatedWorldDbName();

    const rows = await this.queryWorldRows(
      `SELECT TOP 1 b.Serial, b.Name, b.Race
       FROM [${worldDb}].[dbo].[tbl_base] b
       WHERE b.Serial = @serial AND b.AccountSerial = @accountSerial AND b.DCK = 0`,
      { serial: characterSerial, accountSerial },
    );

    const row = rows[0];
    if (!row) {
      throw new AppError(
        404,
        'CHARACTER_NOT_FOUND',
        `Character #${characterSerial} not found on your account.`,
      );
    }

    const charName = String(row['Name'] ?? '');
    let liveSessions: SynaptixSessionSnapshot[];
    try {
      liveSessions = await this.authClient.getSessions();
    } catch {
      throw new AppError(
        503,
        'SESSION_CHECK_UNAVAILABLE',
        'Could not verify that the character is offline. Try again shortly.',
      );
    }

    const isOnline = liveSessions.some(
      (s) =>
        s.account_serial === accountSerial &&
        (s.phase === 'InWorld' || s.phase === 'Handover') &&
        (!s.char_name || s.char_name.trim().toLowerCase() === charName.trim().toLowerCase()),
    );

    if (isOnline) {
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

    const hqMap = resolveRacialHqMapId(normalizeRaceCode(Number(row['Race'] ?? 0)));

    if (!this.isWindowsAuth()) {
      const pool = await this.getPool();
      await pool
        .request()
        .input('hqMap', sql.Int, hqMap)
        .input('serial', sql.Int, characterSerial)
        .query(`UPDATE [${worldDb}].[dbo].[tbl_general] SET [Map] = @hqMap WHERE [Serial] = @serial`);
    } else {
      const safeMap = Math.trunc(hqMap);
      const safeSerial = Math.trunc(characterSerial);
      const updateSql = `SET NOCOUNT ON; UPDATE [${worldDb}].[dbo].[tbl_general] SET [Map] = ${safeMap} WHERE [Serial] = ${safeSerial}`;
      const serverTarget =
        this.env.RF_MSSQL_HOST === '127.0.0.1' ? 'localhost' : this.env.RF_MSSQL_HOST;
      await execFileAsync('sqlcmd', ['-S', serverTarget, '-E', '-d', worldDb, '-Q', updateSql]);
    }

    this.unstuckCooldowns.set(characterSerial, now + 30 * 60_000);

    return {
      serial: characterSerial,
      name: charName,
      relocatedMapName: this.decoder.resolveMapName(hqMap),
      cooldownSeconds: 1800,
    };
  }

  public async getLeaderboards(
    category: LeaderboardCategory,
    limit: number,
  ): Promise<LeaderboardEntry[]> {
    const worldDb = this.getValidatedWorldDbName();
    const safeLimit = Math.max(1, Math.min(100, Math.trunc(Number(limit) || 25)));

    let orderBy = 'b.Lv DESC, COALESCE(g.PvPPoint, 0) DESC';
    let extraWhere = '';
    switch (category) {
      case 'pvp':
        orderBy = 'COALESCE(g.PvPPoint, 0) DESC, b.Lv DESC';
        break;
      case 'cpt':
        orderBy = 'COALESCE(pv.PvpPoint, g.PvPPoint, 0) DESC, b.Lv DESC';
        break;
      case 'guild':
        extraWhere = 'AND gd.id IS NOT NULL';
        orderBy = 'COALESCE(gd.Grade, 0) DESC, COALESCE(g.PvPPoint, 0) DESC, b.Lv DESC';
        break;
      case 'patriarch':
        orderBy =
          'COALESCE(pv.PvpPoint, g.PvPPoint, 0) DESC, COALESCE(pv.[Kill], 0) DESC, b.Lv DESC';
        break;
      case 'level':
      default:
        orderBy = 'b.Lv DESC, COALESCE(g.PvPPoint, 0) DESC';
        break;
    }

    const [rows, sessions] = await Promise.all([
      this.queryWorldRows(
        `SELECT TOP (@limit) b.Serial, b.Name, b.Race, b.Class, b.Lv,
                g.PvPPoint, pv.PvpPoint AS CptPoint, pv.[Kill] AS KillCnt,
                gd.id AS GuildName
         FROM [${worldDb}].[dbo].[tbl_base] b
         LEFT JOIN [${worldDb}].[dbo].[tbl_general] g ON g.Serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_pvporderview] pv ON pv.serial = b.Serial
         LEFT JOIN [${worldDb}].[dbo].[tbl_Guild] gd ON gd.Serial = g.GuildSerial
         WHERE b.DCK = 0 ${extraWhere}
         ORDER BY ${orderBy}`,
        { limit: safeLimit },
      ),
      this.getCachedSessions(),
    ]);

    const onlineNames = new Set(
      sessions
        .filter((s) => s.phase === 'InWorld' && s.char_name)
        .map((s) => s.char_name!.trim().toLowerCase()),
    );

    return rows.map((row, idx) => {
      const classCode = String(row['Class'] ?? '');
      const charName = String(row['Name'] ?? '');
      return {
        rank: idx + 1,
        characterSerial: Number(row['Serial']),
        characterName: charName,
        race: normalizeRaceCode(Number(row['Race'] ?? 0)),
        archetype: resolveArchetypeFromClassCode(classCode),
        level: Math.max(1, Math.min(75, Number(row['Lv'] ?? 1))),
        guildName: row['GuildName'] ? String(row['GuildName']) : null,
        pvpPoints: Math.max(0, Number(row['PvPPoint'] ?? 0)),
        contributionPoints: Math.max(0, Number(row['CptPoint'] ?? row['PvPPoint'] ?? 0)),
        killCount: Math.max(0, Number(row['KillCnt'] ?? 0)),
        online: onlineNames.has(charName.trim().toLowerCase()),
      };
    });
  }

  public async adjustCashPoints(
    accountSerial: number,
    delta: number,
    options?: AdjustCashPointsOptions,
  ): Promise<number> {
    this.assertLiveWritesAllowed('adjustCashPoints');
    const result = await this.authClient.adjustWallet(accountSerial, {
      tx_type: options?.txType ?? (delta >= 0 ? 'TOPUP' : 'PURCHASE'),
      delta,
      reference_id: options?.referenceId,
      character_name: options?.characterName,
      item_code: options?.itemCode,
      world_name: options?.worldName,
    });
    return result.cash_balance;
  }

  public async grantPremiumDays(accountSerial: number, days: number): Promise<string> {
    this.assertLiveWritesAllowed('grantPremiumDays');
    const profile = await this.authClient.activatePremium(accountSerial, days);
    return (
      profile.premium_end_at ?? new Date(Date.now() + days * 24 * 60 * 60 * 1000).toISOString()
    );
  }

  public async distributeItem(input: DistributeItemInput): Promise<DistributeItemResult> {
    this.assertLiveWritesAllowed('distributeItem');
    const worldDb = this.getValidatedWorldDbName();

    const catalogItem = this.decoder.findCatalogItemByCode(input.itemCode);
    if (!catalogItem) {
      throw new AppError(400, 'UNKNOWN_ITEM_CODE', `Unknown item code '${input.itemCode}' in item catalog.`);
    }

    const chargeRows = buildItemChargeRows(catalogItem, input);
    const serials: number[] = [];

    if (this.customItemChargeExecutor) {
      const inserted = await this.customItemChargeExecutor(worldDb, chargeRows);
      serials.push(...inserted);
    } else if (!this.isWindowsAuth()) {
      const pool = await this.getPool();
      for (const row of chargeRows) {
        const result = await pool
          .request()
          .input('avatorSerial', sql.Int, row.avatorSerial)
          .input('k', sql.Int, row.itemK)
          .input('d', sql.Int, row.itemD)
          .input('u', sql.Int, row.itemU)
          .query(
            `INSERT INTO [${worldDb}].[dbo].[tbl_ItemCharge]
               ([nAvatorSerial], [nItemCode_K], [nItemCode_D], [nItemCode_U], [T])
             OUTPUT INSERTED.[nSerial]
             VALUES (@avatorSerial, @k, @d, @u, -1)`,
          );
        const insertedRow = result.recordset[0] as { nSerial?: number } | undefined;
        serials.push(insertedRow?.nSerial ?? 0);
      }
    } else {
      const insertSql = buildSqlcmdItemChargeInsertSql(worldDb, chargeRows);
      const serverTarget =
        this.env.RF_MSSQL_HOST === '127.0.0.1' ? 'localhost' : this.env.RF_MSSQL_HOST;
      const { stdout } = await execFileAsync('sqlcmd', [
        '-S',
        serverTarget,
        '-E',
        '-d',
        worldDb,
        '-y',
        '0',
        '-Q',
        insertSql,
      ]);
      const parsed = JSON.parse(stdout.replace(/\r?\n/g, '').trim() || '[]') as Array<{
        nSerial?: number;
      }>;
      for (const p of parsed) {
        serials.push(p.nSerial ?? 0);
      }
    }

    const itemSerialSummary = serials.length > 0 ? serials.join(',') : '0';
    return {
      delivered: true,
      itemSerial: itemSerialSummary,
      slotIndex: 0,
      message: `Queued ${input.quantity}x ${catalogItem.name} (${catalogItem.code}) via tbl_ItemCharge #${itemSerialSummary}.`,
    };
  }

  public async setAccountStatus(
    accountSerial: number,
    status: 'ACTIVE' | 'SUSPENDED' | 'BANNED',
    reason: string | null,
  ): Promise<void> {
    this.assertLiveWritesAllowed('setAccountStatus');
    if (status === 'ACTIVE') {
      await this.authClient.removeBan(accountSerial);
      return;
    }

    await this.authClient.addBan({
      account_serial: accountSerial,
      period_hours: status === 'BANNED' ? 99999 : 24,
      kind: 0,
      reason: reason ?? 'Account moderated via Platform Administration',
      writer: 'WebAdmin',
      kick_if_online: true,
    });
  }
}
