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

export const SQLCMD_TIMEOUT_MS = 5_000;
export const SQLCMD_MAX_BUFFER_BYTES = 2 * 1024 * 1024;
export const SQLCMD_MAX_CONCURRENT = 6;
export const SQLCMD_MAX_QUEUE = 32;
export const MSSQL_POOL_MAX = 24;
export const MSSQL_REQUEST_TIMEOUT_MS = 5_000;
export const MSSQL_CONNECTION_TIMEOUT_MS = 5_000;

/**
 * Bounded FIFO async concurrency semaphore used to cap simultaneous `sqlcmd.exe`
 * subprocess spawns and shed excess load cleanly with HTTP 503 (`GAME_DB_BUSY`).
 */
export class BoundedAsyncSemaphore {
  private active = 0;
  private readonly queue: Array<() => void> = [];

  constructor(
    private readonly maxConcurrent: number = SQLCMD_MAX_CONCURRENT,
    private readonly maxQueue: number = SQLCMD_MAX_QUEUE,
  ) {}

  public getActiveCount(): number {
    return this.active;
  }

  public getQueuedCount(): number {
    return this.queue.length;
  }

  public async run<T>(fn: () => Promise<T>): Promise<T> {
    await this.acquire();
    try {
      return await fn();
    } finally {
      this.release();
    }
  }

  private acquire(): Promise<void> {
    if (this.active < this.maxConcurrent) {
      this.active += 1;
      return Promise.resolve();
    }
    if (this.queue.length >= this.maxQueue) {
      return Promise.reject(
        new AppError(
          503,
          'GAME_DB_BUSY',
          'Game database query queue is temporarily saturated. Please retry shortly.',
        ),
      );
    }
    return new Promise<void>((resolve) => {
      this.queue.push(resolve);
    });
  }

  private release(): void {
    const next = this.queue.shift();
    if (next) {
      next();
    } else {
      this.active = Math.max(0, this.active - 1);
    }
  }
}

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

/**
 * Builds a single consolidated T-SQL query that retrieves base/general/equipment/PvP,
 * inventory bags, account trunk, and optional mount equipment in ONE round-trip using
 * `FOR JSON PATH, WITHOUT_ARRAY_WRAPPER` (strictly parameterized with `@serial` and
 * `@accountSerial` finite integers).
 */
export function buildCharacterDetailsConsolidatedSql(
  worldDb: string,
  includeMountTable = true,
): string {
  if (!SAFE_SQL_IDENTIFIER_REGEX.test(worldDb)) {
    throw new Error(`Invalid RF_DB_WORLD identifier '${worldDb}'.`);
  }
  const mountSubquery = includeMountTable
    ? `,
      JSON_QUERY((
        SELECT TOP 1 TableCode, ItemIndex, Upgrade
        FROM [${worldDb}].[dbo].[tbl_Synaptix_DB_ModMountSystem]
        WHERE Serial = @serial
        FOR JSON PATH, WITHOUT_ARRAY_WRAPPER
      )) AS mount`
    : '';

  return `SELECT (
    SELECT
      JSON_QUERY((
        SELECT TOP 1 b.*,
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
        WHERE b.Serial = @serial AND b.AccountSerial = @accountSerial AND b.DCK = 0
        FOR JSON PATH, WITHOUT_ARRAY_WRAPPER
      )) AS base,
      JSON_QUERY((
        SELECT TOP 1 *
        FROM [${worldDb}].[dbo].[tbl_inven]
        WHERE Serial = @serial
        FOR JSON PATH, WITHOUT_ARRAY_WRAPPER
      )) AS inven,
      JSON_QUERY((
        SELECT TOP 1 *
        FROM [${worldDb}].[dbo].[tbl_AccountTrunk]
        WHERE AccountSerial = @accountSerial
        FOR JSON PATH, WITHOUT_ARRAY_WRAPPER
      )) AS trunk${mountSubquery}
    FOR JSON PATH, WITHOUT_ARRAY_WRAPPER
  ) AS result`;
}

/**
 * Builds a SARGable Armory lookup query against `tbl_base` using `CAST(0x<hex> AS VARCHAR(64))`
 * so SQL Server can seek on `b.Name` under its default case-insensitive collation
 * (`SQL_Latin1_General_CP1_CI_AS`) without non-SARGable `LOWER(LTRIM(RTRIM(...)))` wrappers.
 */
export function buildPublicArmoryLookupSql(worldDb: string, characterName: string): string {
  if (!SAFE_SQL_IDENTIFIER_REGEX.test(worldDb)) {
    throw new Error(`Invalid RF_DB_WORLD identifier '${worldDb}'.`);
  }
  const trimmed = characterName.trim();
  if (!trimmed || trimmed.length > 32) {
    throw new Error('Invalid character name for Armory lookup.');
  }
  // Hex-encode name bytes (`[0-9a-f]+`) so `CAST(0x... AS VARCHAR(64))` is 100% SQL-injection safe
  // and compares literal `[` / `]` brackets cleanly in SQL Server.
  const nameHex = Buffer.from(trimmed, 'utf8').toString('hex');
  return `SELECT TOP 1 b.Serial, b.Name, b.Race, b.Class, b.Lv, b.BaseShape,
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
            AND b.Name = CAST(0x${nameHex} AS VARCHAR(64))`;
}

/**
 * Builds a bounded, SQL-injection-safe character lookup query against `tbl_base`:
 * - Purely numeric queries match exact `b.Serial = @serial`.
 * - Name queries use a hex-encoded `LIKE CAST(0x<hex> AS VARCHAR(68)) ESCAPE '\'` pattern
 *   so wildcard metacharacters (`%`, `_`, `[`, `\`) and quotes are never interpolated raw.
 */
export function buildCharacterLookupSql(
  worldDb: string,
  query: string,
  limit = 10,
): { sql: string; intParams: Record<string, number> } | null {
  if (!SAFE_SQL_IDENTIFIER_REGEX.test(worldDb)) {
    throw new Error(`Invalid RF_DB_WORLD identifier '${worldDb}'.`);
  }
  const trimmed = query.trim();
  if (!trimmed || trimmed.length > 32) {
    return null;
  }
  const safeLimit = Math.max(1, Math.min(10, Math.trunc(Number(limit) || 10)));

  if (/^\d+$/.test(trimmed)) {
    const serial = Number(trimmed);
    if (!Number.isSafeInteger(serial) || serial < 0 || serial > 2_147_483_647) {
      return null;
    }
    return {
      sql: `SELECT TOP (@limit) b.Serial, b.Name, b.Race, b.Lv, b.Class
            FROM [${worldDb}].[dbo].[tbl_base] b
            WHERE b.DCK = 0 AND b.Serial = @serial
            ORDER BY b.Lv DESC, b.Serial ASC`,
      intParams: { limit: safeLimit, serial },
    };
  }

  const escapedPattern = `%${trimmed.replace(/[\\_%[]/g, '\\$&')}%`;
  const patternBuf = Buffer.from(escapedPattern, 'utf8');
  if (patternBuf.length > 68) {
    return null;
  }
  const patternHex = patternBuf.toString('hex');
  return {
    sql: `SELECT TOP (@limit) b.Serial, b.Name, b.Race, b.Lv, b.Class
          FROM [${worldDb}].[dbo].[tbl_base] b
          WHERE b.DCK = 0
            AND b.Name LIKE CAST(0x${patternHex} AS VARCHAR(68)) ESCAPE '\\'
          ORDER BY b.Lv DESC, b.Serial ASC`,
    intParams: { limit: safeLimit },
  };
}

interface ConsolidatedCharacterDetailsPayload {
  base?: Record<string, unknown> | Array<Record<string, unknown>> | null;
  inven?: Record<string, unknown> | Array<Record<string, unknown>> | null;
  trunk?: Record<string, unknown> | Array<Record<string, unknown>> | null;
  mount?: Record<string, unknown> | Array<Record<string, unknown>> | null;
}

function unwrapSingleJsonRecord(
  value: Record<string, unknown> | Array<Record<string, unknown>> | null | undefined,
): Record<string, unknown> | undefined {
  if (!value) return undefined;
  if (Array.isArray(value)) {
    return value[0];
  }
  return value;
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
  private readonly sqlcmdSemaphore = new BoundedAsyncSemaphore(
    SQLCMD_MAX_CONCURRENT,
    SQLCMD_MAX_QUEUE,
  );
  private readonly sqlcmdPath = 'sqlcmd';
  private readonly platform: NodeJS.Platform;

  constructor(
    env: PlatformEnvironment,
    decoder: ItemCodeDecoder,
    serverDisplayReader: ServerDisplayReader,
    authClient?: SynaptixAuthClient,
    customItemChargeExecutor?: (
      worldDb: string,
      rows: ItemChargeInsertRow[],
    ) => Promise<number[]>,
    platform: NodeJS.Platform = process.platform,
  ) {
    this.env = env;
    this.driverName = env.RF_GAME_DRIVER === 'synaptix' ? 'synaptix' : 'mssql';
    this.decoder = decoder;
    this.serverDisplayReader = serverDisplayReader;
    this.authClient = authClient ?? new SynaptixAuthClient(env);
    this.customItemChargeExecutor = customItemChargeExecutor;
    this.platform = platform;
    if (!env.RF_MSSQL_PASSWORD && env.NODE_ENV !== 'test') {
      if (this.driverName === 'synaptix' && this.platform !== 'win32') {
        console.warn(
          '[platform-api] RF_MSSQL_PASSWORD is empty on non-Windows host: world character queries (characters/armory/leaderboards) return empty results instead of spawning sqlcmd. Configure a least-privilege SQL login to enable live world DB access.',
        );
      } else {
        console.warn(
          '[platform-api] RF_MSSQL_PASSWORD is empty: falling back to sqlcmd (one process per query). Configure a least-privilege SQL login for pooled connections.',
        );
      }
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
        connectionTimeout: MSSQL_CONNECTION_TIMEOUT_MS,
        requestTimeout: MSSQL_REQUEST_TIMEOUT_MS,
        pool: {
          max: MSSQL_POOL_MAX,
          min: 0,
          idleTimeoutMillis: 30_000,
        },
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
   * Returns true when running in `synaptix` mode on a non-Windows host without
   * SQL Server credentials. Windows Integrated Auth (`sqlcmd -E`) is unavailable
   * on Linux, so world-DB reads gracefully return empty results instead of
   * crashing with `spawn sqlcmd ENOENT`.
   */
  private isWorldMssqlUnavailable(): boolean {
    return (
      this.driverName === 'synaptix' &&
      !this.env.RF_MSSQL_PASSWORD &&
      this.platform !== 'win32'
    );
  }

  private async execSqlcmd(args: string[]): Promise<string> {
    return this.sqlcmdSemaphore.run(async () => {
      try {
        const { stdout } = await execFileAsync(this.sqlcmdPath, args, {
          timeout: SQLCMD_TIMEOUT_MS,
          maxBuffer: SQLCMD_MAX_BUFFER_BYTES,
          windowsHide: true,
        });
        return stdout;
      } catch (err) {
        if ((err as NodeJS.ErrnoException | undefined)?.code === 'ENOENT') {
          throw new AppError(
            503,
            'GAME_DB_UNAVAILABLE',
            'Game character database is not configured on this server.',
          );
        }
        throw err;
      }
    });
  }

  private renderValidatedIntParams(
    querySql: string,
    intParams: Record<string, number>,
  ): string {
    for (const [key, val] of Object.entries(intParams)) {
      if (!Number.isInteger(val)) {
        throw new Error(`Invalid integer parameter '${key}' for RF_WORLD query.`);
      }
    }
    let renderedSql = querySql;
    for (const [key, val] of Object.entries(intParams)) {
      renderedSql = renderedSql.replace(new RegExp(`@${key}\\b`, 'g'), String(val));
    }
    return renderedSql;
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

    const renderedSql = this.renderValidatedIntParams(querySql, intParams);
    const wrappedSql = `SET NOCOUNT ON; SELECT q.* FROM (${renderedSql}) AS q FOR JSON PATH`;
    const serverTarget =
      this.env.RF_MSSQL_HOST === '127.0.0.1' ? 'localhost' : this.env.RF_MSSQL_HOST;
    const stdout = await this.execSqlcmd([
      '-S',
      serverTarget,
      '-E',
      '-d',
      worldDb,
      '-y',
      '0',
      '-Q',
      wrappedSql,
    ]);

    const trimmed = stdout.replace(/\r?\n/g, '').trim();
    if (!trimmed) return [];
    return JSON.parse(trimmed) as Array<Record<string, unknown>>;
  }

  /**
   * Executes a single consolidated `SELECT (...) AS result` JSON query in one round-trip
   * (1 pooled `mssql` request or 1 bounded `sqlcmd.exe` spawn).
   */
  private async queryWorldJsonResult<T>(
    querySql: string,
    intParams: Record<string, number> = {},
  ): Promise<T | null> {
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
      const firstRow = result.recordset[0] as Record<string, unknown> | undefined;
      if (!firstRow) return null;
      const rawJson =
        typeof firstRow['result'] === 'string'
          ? firstRow['result']
          : result.recordset
              .map((r) => {
                const firstVal = Object.values(r as Record<string, unknown>)[0];
                return typeof firstVal === 'string' ? firstVal : '';
              })
              .join('');
      const trimmed = rawJson.trim();
      if (!trimmed) return null;
      return JSON.parse(trimmed) as T;
    }

    const renderedSql = this.renderValidatedIntParams(querySql, intParams);
    const batchSql = `SET NOCOUNT ON; ${renderedSql}`;
    const serverTarget =
      this.env.RF_MSSQL_HOST === '127.0.0.1' ? 'localhost' : this.env.RF_MSSQL_HOST;
    const stdout = await this.execSqlcmd([
      '-S',
      serverTarget,
      '-E',
      '-d',
      worldDb,
      '-y',
      '0',
      '-Q',
      batchSql,
    ]);

    const trimmed = stdout.replace(/\r?\n/g, '').trim();
    if (!trimmed || trimmed.toUpperCase() === 'NULL') return null;
    return JSON.parse(trimmed) as T;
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
    if (this.isWorldMssqlUnavailable()) {
      return [];
    }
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
          level: Math.max(1, Math.min(99, Number(row['Lv'] ?? 1))),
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
    if (this.isWorldMssqlUnavailable()) {
      return null;
    }
    const worldDb = this.getValidatedWorldDbName();
    const fetchConsolidated = async (): Promise<ConsolidatedCharacterDetailsPayload | null> => {
      const params = { serial: characterSerial, accountSerial };
      try {
        return await this.queryWorldJsonResult<ConsolidatedCharacterDetailsPayload>(
          buildCharacterDetailsConsolidatedSql(worldDb, true),
          params,
        );
      } catch (err) {
        const message = err instanceof Error ? err.message : String(err);
        if (message.includes('tbl_Synaptix_DB_ModMountSystem')) {
          return await this.queryWorldJsonResult<ConsolidatedCharacterDetailsPayload>(
            buildCharacterDetailsConsolidatedSql(worldDb, false),
            params,
          );
        }
        throw err;
      }
    };

    const [payload, sessions] = await Promise.all([
      fetchConsolidated(),
      this.getCachedSessions(),
    ]);

    const row = unwrapSingleJsonRecord(payload?.base);
    if (!row) return null;

    const invenRow = unwrapSingleJsonRecord(payload?.inven);
    const trunkRow = unwrapSingleJsonRecord(payload?.trunk);
    const mountRow = unwrapSingleJsonRecord(payload?.mount);
    const mountRows = mountRow ? [mountRow] : [];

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
      level: Math.max(1, Math.min(99, Number(row['Lv'] ?? 1))),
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
    if (this.isWorldMssqlUnavailable()) {
      return null;
    }
    const trimmed = characterName.trim();
    if (!trimmed || trimmed.length > 32) {
      return null;
    }

    const worldDb = this.getValidatedWorldDbName();

    const [rows, sessions] = await Promise.all([
      this.queryWorldRows(buildPublicArmoryLookupSql(worldDb, trimmed)),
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
      level: Math.max(1, Math.min(99, Number(row['Lv'] ?? 1))),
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

  public async lookupCharacters(
    query: string,
    limit = 10,
  ): Promise<CharacterLookupResult[]> {
    if (this.isWorldMssqlUnavailable()) {
      return [];
    }
    const worldDb = this.getValidatedWorldDbName();
    const built = buildCharacterLookupSql(worldDb, query, limit);
    if (!built) {
      return [];
    }

    const rows = await this.queryWorldRows(built.sql, built.intParams);
    return rows.map((row) => ({
      serial: Number(row['Serial']),
      name: String(row['Name'] ?? ''),
      race: normalizeRaceCode(Number(row['Race'] ?? 0)),
      level: Math.max(1, Math.min(99, Number(row['Lv'] ?? 1))),
      classCode: String(row['Class'] ?? ''),
    }));
  }

  public async unstuckCharacterToHq(
    accountSerial: number,
    characterSerial: number,
  ): Promise<CharacterUnstuckResult> {
    this.assertLiveWritesAllowed('unstuckCharacterToHq');
    if (this.isWorldMssqlUnavailable()) {
      throw new AppError(
        503,
        'GAME_DB_UNAVAILABLE',
        'Game character database is not configured on this server.',
      );
    }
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
      await this.execSqlcmd(['-S', serverTarget, '-E', '-d', worldDb, '-Q', updateSql]);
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
    if (this.isWorldMssqlUnavailable()) {
      return [];
    }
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
        level: Math.max(1, Math.min(99, Number(row['Lv'] ?? 1))),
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
    } else if (this.isWorldMssqlUnavailable()) {
      throw new AppError(
        503,
        'GAME_DB_UNAVAILABLE',
        'Game character database is not configured on this server.',
      );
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
      const stdout = await this.execSqlcmd([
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
