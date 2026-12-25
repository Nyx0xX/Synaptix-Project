import type { DatabaseSync } from 'node:sqlite';
import { Router, type RequestHandler, type Response } from 'express';
import type {
  LeaderboardEntry,
  NewsArticle,
  PopulationHistoryPoint,
  PublicServerStatus,
  StoreProduct,
  TalicType,
  WorldZoneAtlasEntry,
} from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import type {
  IGameWorldGateway,
  LeaderboardCategory,
} from '../../game-integration/gameWorldGateway.js';
import type { ServerDisplayReader } from '../../game-integration/serverDisplayReader.js';
import type { SynaptixAuthClient } from '../../game-integration/synaptixAuthClient.js';
import type { IpFirewall } from '../../middlewares/ipFirewall.js';
import { AppError, sendSuccess } from '../../middlewares/responseEnvelope.js';
import { applyPopulationDisplay, getPopulationDisplayConfig } from './populationDisplay.js';

type NewsCategory = NewsArticle['category'];

const NEWS_CATEGORY_SQL_EXPR = `CASE UPPER(TRIM(category))
  WHEN 'ANNOUNCEMENTS' THEN 'ANNOUNCEMENT'
  WHEN 'ANNOUNCEMENT' THEN 'ANNOUNCEMENT'
  WHEN 'DEVELOPMENT' THEN 'DEV_BLOG'
  WHEN 'LORE' THEN 'DEV_BLOG'
  WHEN 'DEV_BLOG' THEN 'DEV_BLOG'
  WHEN 'PATCH NOTES' THEN 'PATCH_NOTES'
  WHEN 'PATCH_NOTES' THEN 'PATCH_NOTES'
  WHEN 'EVENTS' THEN 'EVENT'
  WHEN 'EVENT' THEN 'EVENT'
  ELSE UPPER(TRIM(category))
END`;

function normalizeNewsCategory(raw: string): NewsCategory {
  const upper = raw.trim().toUpperCase();
  if (upper === 'ANNOUNCEMENTS' || upper === 'ANNOUNCEMENT') return 'ANNOUNCEMENT';
  if (upper === 'DEVELOPMENT' || upper === 'LORE' || upper === 'DEV_BLOG') return 'DEV_BLOG';
  if (upper === 'PATCH NOTES' || upper === 'PATCH_NOTES') return 'PATCH_NOTES';
  if (upper === 'EVENTS' || upper === 'EVENT') return 'EVENT';
  return 'ANNOUNCEMENT';
}

function parseNewsTags(raw: string | null | undefined): string[] {
  if (!raw) return [];
  try {
    const parsed = JSON.parse(raw);
    if (Array.isArray(parsed)) {
      return parsed.filter((v): v is string => typeof v === 'string' && v.trim().length > 0);
    }
  } catch {
    // Ignore malformed tags_json
  }
  return [];
}

interface NewsDispatchDbRow {
  id: string;
  slug: string;
  title: string;
  category: string;
  summary: string;
  content_markdown: string;
  author_name: string;
  published_at: string;
  featured: number;
  cover_image_url: string | null;
  status: string | null;
  pinned: number | null;
  tags_json: string | null;
  view_count: number | null;
  updated_at: string | null;
}

function mapNewsDispatchRow(row: NewsDispatchDbRow): NewsArticle {
  const rawStatus = (row.status ?? 'PUBLISHED').toUpperCase();
  const status: NonNullable<NewsArticle['status']> =
    rawStatus === 'DRAFT' || rawStatus === 'ARCHIVED' ? rawStatus : 'PUBLISHED';

  return {
    id: row.id,
    slug: row.slug,
    title: row.title,
    category: normalizeNewsCategory(row.category),
    summary: row.summary,
    contentMarkdown: row.content_markdown,
    authorName:
      !row.author_name ||
      row.author_name.startsWith('!') ||
      row.author_name.includes('_') ||
      /^(dev|admin|gm|cm|mod|staff|support|synaptix)\b/i.test(row.author_name.trim())
        ? 'Reforged Faith Online Team'
        : row.author_name,
    publishedAt: row.published_at,
    featured: row.featured === 1,
    ...(row.cover_image_url ? { coverImageUrl: row.cover_image_url } : {}),
    status,
    pinned: Number(row.pinned ?? 0) === 1,
    tags: parseNewsTags(row.tags_json),
    viewCount: Math.max(0, Number(row.view_count ?? 0)),
    ...(row.updated_at ? { updatedAt: row.updated_at } : {}),
  };
}

function computeNextChipWarIso(): string {
  const now = new Date();
  const hours = [6, 14, 22];
  const currentUtcHour = now.getUTCHours();

  for (const h of hours) {
    if (currentUtcHour < h) {
      const next = new Date(now);
      next.setUTCHours(h, 0, 0, 0);
      return next.toISOString();
    }
  }

  const tomorrow = new Date(now);
  tomorrow.setUTCDate(tomorrow.getUTCDate() + 1);
  tomorrow.setUTCHours(6, 0, 0, 0);
  return tomorrow.toISOString();
}

function escapeLikePattern(value: string): string {
  return value.replace(/[\\%_]/g, '\\$&');
}

function parseStoredUpgradeSpec(
  rawUpgradeSlots: number | null | undefined,
  rawTalicsJson: string | null | undefined,
): { upgradeSlots: number; talics: TalicType[] } {
  const slots = Number.isFinite(Number(rawUpgradeSlots))
    ? Math.max(0, Math.min(7, Math.trunc(Number(rawUpgradeSlots))))
    : 0;
  if (slots === 0 || !rawTalicsJson) {
    return { upgradeSlots: slots, talics: [] };
  }
  try {
    const parsed = JSON.parse(rawTalicsJson);
    if (!Array.isArray(parsed)) {
      return { upgradeSlots: slots, talics: [] };
    }
    const validTalics: TalicType[] = [];
    for (const entry of parsed) {
      const n = Number(entry);
      if (Number.isInteger(n) && n >= 0 && n <= 13) {
        validTalics.push(n as TalicType);
      }
      if (validTalics.length >= slots) {
        break;
      }
    }
    return { upgradeSlots: slots, talics: validTalics };
  } catch {
    return { upgradeSlots: slots, talics: [] };
  }
}

export type PublicRouter = Router & {
  dispose: () => void;
  stopStreamBroadcaster: () => void;
  flushNewsViewCounts: () => number;
};

export function createPublicRouter(deps: {
  platformDb: DatabaseSync;
  env: PlatformEnvironment;
  gameGateway: IGameWorldGateway;
  serverDisplayReader: ServerDisplayReader;
  authClient?: SynaptixAuthClient;
  sseLimiter?: RequestHandler;
  ipFirewall?: IpFirewall;
}): PublicRouter {
  const router = Router();
  const MAX_LEADERBOARD_CACHE_ENTRIES = 64;
  const leaderboardCache = new Map<string, { data: LeaderboardEntry[]; expiresAt: number }>();
  const isLiveMode = deps.gameGateway.driverName !== 'sandbox' && Boolean(deps.authClient);

  // 15-second batched view_count flusher to prevent synchronous WAL amplification on anonymous GETs
  const NEWS_VIEW_FLUSH_INTERVAL_MS = 15_000;
  const MAX_PENDING_NEWS_VIEW_ENTRIES = 10_000;
  const pendingNewsViewCounts = new Map<string, number>();

  const flushNewsViewCounts = (): number => {
    if (pendingNewsViewCounts.size === 0) return 0;
    const batch = Array.from(pendingNewsViewCounts.entries());
    pendingNewsViewCounts.clear();
    let totalFlushed = 0;
    try {
      deps.platformDb.exec('BEGIN IMMEDIATE');
      try {
        const updateStmt = deps.platformDb.prepare(
          'UPDATE news_dispatches SET view_count = COALESCE(view_count, 0) + ? WHERE id = ?',
        );
        for (const [newsId, delta] of batch) {
          if (delta > 0) {
            updateStmt.run(delta, newsId);
            totalFlushed += delta;
          }
        }
        deps.platformDb.exec('COMMIT');
      } catch (innerErr) {
        try {
          deps.platformDb.exec('ROLLBACK');
        } catch {
          // Ignore rollback failure
        }
        throw innerErr;
      }
    } catch {
      // Re-queue unflushed deltas if DB is transiently busy (dropped only if DB was closed on shutdown)
      for (const [newsId, delta] of batch) {
        if (pendingNewsViewCounts.size < MAX_PENDING_NEWS_VIEW_ENTRIES || pendingNewsViewCounts.has(newsId)) {
          pendingNewsViewCounts.set(newsId, (pendingNewsViewCounts.get(newsId) ?? 0) + delta);
        }
      }
      return 0;
    }
    return totalFlushed;
  };

  let viewCountFlushTimer: ReturnType<typeof setInterval> | null = setInterval(() => {
    flushNewsViewCounts();
  }, NEWS_VIEW_FLUSH_INTERVAL_MS);
  viewCountFlushTimer.unref();

  const buildServerStatusAsync = async (): Promise<{
    status: PublicServerStatus & {
      raceDistribution: {
        bellatoPercent: number;
        coraPercent: number;
        accretiaPercent: number;
        bellatoCount: number;
        coraCount: number;
        accretiaCount: number;
      };
    };
    raceDistribution: { bellato: number; cora: number; accretia: number };
    maps: ReturnType<ServerDisplayReader['read']>['maps'];
    iniAvailable: boolean;
  }> => {
    const [telemetry, ini] = await Promise.all([
      deps.gameGateway.getTelemetry(),
      deps.serverDisplayReader.readAsync(),
    ]);
    const popConfig = getPopulationDisplayConfig(deps.platformDb, deps.env);
    const boosted = applyPopulationDisplay(
      telemetry.raceCounts,
      telemetry.populationCount,
      popConfig,
      Date.now(),
    );

    const bCount = Math.max(0, boosted.raceCounts.bellato);
    const cCount = Math.max(0, boosted.raceCounts.cora);
    const aCount = Math.max(0, boosted.raceCounts.accretia);
    const raceTotal = bCount + cCount + aCount;
    const bellatoPercent = raceTotal > 0 ? Math.round((bCount / raceTotal) * 100) : 34;
    const coraPercent = raceTotal > 0 ? Math.round((cCount / raceTotal) * 100) : 35;
    const accretiaPercent =
      raceTotal > 0 ? Math.max(0, 100 - bellatoPercent - coraPercent) : 31;

    const status = {
      realmName: 'Novus — Ether of Heaven',
      episode: 'Age of Patron 4.15 (64-bit)',
      online: telemetry.online,
      populationCount: boosted.populationCount,
      maxPopulation: Math.max(telemetry.maxPopulation, boosted.populationCount + 250),
      chipWarPhase: 'PEACE' as const,
      chipHolderFaction: 'Cora' as const,
      nextChipWarAt: computeNextChipWarIso(),
      rates: {
        experience: '5x',
        drop: '3x',
        animus: '8x',
        mining: '4x',
      },
      raceDistribution: {
        bellatoPercent,
        coraPercent,
        accretiaPercent,
        bellatoCount: bCount,
        coraCount: cCount,
        accretiaCount: aCount,
      },
      updatedAt: new Date().toISOString(),
    };

    return {
      status,
      raceDistribution: boosted.raceCounts,
      maps: ini.maps,
      iniAvailable: ini.available,
    };
  };

  router.get('/server-status', async (_req, res, next) => {
    try {
      const payload = await buildServerStatusAsync();
      sendSuccess(res, payload.status, 200, {
        raceDistribution: payload.raceDistribution,
        maps: payload.maps,
        iniAvailable: payload.iniAvailable,
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/population-history', async (req, res, next) => {
    try {
      const rawLimit = Number(req.query['limit'] ?? 48);
      const limit = Number.isFinite(rawLimit)
        ? Math.min(Math.max(Math.trunc(rawLimit), 1), 288)
        : 48;
      const popConfig = getPopulationDisplayConfig(deps.platformDb, deps.env);
      const nowMs = Date.now();

      if (isLiveMode && deps.authClient) {
        try {
          const [rows, telemetry] = await Promise.all([
            deps.authClient.getPopulationHistory(limit),
            deps.gameGateway.getTelemetry(),
          ]);

          const sortedRows = [...rows].sort(
            (a, b) => Date.parse(a.recorded_at) - Date.parse(b.recorded_at),
          );

          const mapped: PopulationHistoryPoint[] = sortedRows.map((r) => {
            const tsMs = Date.parse(r.recorded_at);
            const boosted = applyPopulationDisplay(
              {
                bellato: Number(r.bellato ?? 0),
                cora: Number(r.cora ?? 0),
                accretia: Number(r.accretia ?? 0),
              },
              Math.max(Number(r.avg_users ?? 0), Number(r.max_users ?? 0)),
              popConfig,
              Number.isFinite(tsMs) ? tsMs : nowMs,
            );
            return {
              id: Math.max(0, Number(r.id ?? 0)),
              recordedAt: r.recorded_at,
              worldName: r.world_name || 'RF NOVUS',
              avgUsers: boosted.populationCount,
              maxUsers: Math.max(boosted.populationCount, Number(r.max_users ?? 0)),
              bellato: boosted.raceCounts.bellato,
              cora: boosted.raceCounts.cora,
              accretia: boosted.raceCounts.accretia,
            };
          });

          const liveBoosted = applyPopulationDisplay(
            telemetry.raceCounts,
            telemetry.populationCount,
            popConfig,
            nowMs,
          );

          if (mapped.length === 0) {
            mapped.push({
              id: 1,
              recordedAt: new Date(nowMs).toISOString(),
              worldName: 'RF NOVUS',
              avgUsers: liveBoosted.populationCount,
              maxUsers: liveBoosted.populationCount,
              bellato: liveBoosted.raceCounts.bellato,
              cora: liveBoosted.raceCounts.cora,
              accretia: liveBoosted.raceCounts.accretia,
            });
          } else {
            const last = mapped[mapped.length - 1]!;
            mapped[mapped.length - 1] = {
              ...last,
              avgUsers: liveBoosted.populationCount,
              maxUsers: Math.max(last.maxUsers, liveBoosted.populationCount),
              bellato: liveBoosted.raceCounts.bellato,
              cora: liveBoosted.raceCounts.cora,
              accretia: liveBoosted.raceCounts.accretia,
            };
          }

          sendSuccess(res, mapped, 200, { total: mapped.length, source: 'synaptix' });
          return;
        } catch {
          // Fall back cleanly if AuthServer history query fails transiently
        }
      }

      const telemetry = await deps.gameGateway.getTelemetry();
      const baseBellato = Math.max(4, telemetry.raceCounts.bellato || 18);
      const baseCora = Math.max(4, telemetry.raceCounts.cora || 21);
      const baseAccretia = Math.max(4, telemetry.raceCounts.accretia || 16);
      const points: PopulationHistoryPoint[] = [];

      for (let i = limit - 1; i >= 0; i -= 1) {
        const tsMs = nowMs - i * 5 * 60_000;
        const phase = (limit - 1 - i) * 0.34;
        const rawBellato =
          i === 0
            ? telemetry.raceCounts.bellato
            : Math.max(0, Math.round(baseBellato + Math.sin(phase) * 4));
        const rawCora =
          i === 0
            ? telemetry.raceCounts.cora
            : Math.max(0, Math.round(baseCora + Math.cos(phase * 0.85) * 5));
        const rawAccretia =
          i === 0
            ? telemetry.raceCounts.accretia
            : Math.max(0, Math.round(baseAccretia + Math.sin(phase * 1.15 + 1.1) * 3));
        const rawTotal =
          i === 0
            ? Math.max(telemetry.populationCount, rawBellato + rawCora + rawAccretia)
            : rawBellato + rawCora + rawAccretia;

        const boosted = applyPopulationDisplay(
          { bellato: rawBellato, cora: rawCora, accretia: rawAccretia },
          rawTotal,
          popConfig,
          tsMs,
        );

        points.push({
          id: limit - i,
          recordedAt: new Date(tsMs).toISOString(),
          worldName: 'RF NOVUS',
          avgUsers: boosted.populationCount,
          maxUsers: Math.max(boosted.populationCount, boosted.populationCount + (i === 0 ? 0 : (i % 3))),
          bellato: boosted.raceCounts.bellato,
          cora: boosted.raceCounts.cora,
          accretia: boosted.raceCounts.accretia,
        });
      }

      sendSuccess(res, points, 200, { total: points.length, source: 'sandbox' });
    } catch (err) {
      next(err);
    }
  });

  // Singleton shared 5-second async SSE broadcaster (eliminates O(N) per-client timers & disk storms)
  const SSE_BROADCAST_INTERVAL_MS = 5_000;
  const SSE_HEARTBEAT_EVERY_TICKS = 5; // 5 * 5s = 25s
  const SSE_FRAME_CACHE_TTL_MS = 2_000;
  const sseClients = new Set<Response>();
  let broadcastTimer: ReturnType<typeof setInterval> | null = null;
  let broadcastTickCount = 0;
  let broadcastInFlight = false;
  let lastSerializedFrame: string | null = null;
  let lastFrameAtMs = 0;
  let inFlightFramePromise: Promise<string | null> | null = null;

  const buildSerializedStatusFrame = async (forceRefresh = false): Promise<string | null> => {
    const now = Date.now();
    if (
      !forceRefresh &&
      lastSerializedFrame !== null &&
      now - lastFrameAtMs < SSE_FRAME_CACHE_TTL_MS
    ) {
      return lastSerializedFrame;
    }

    if (inFlightFramePromise) {
      return inFlightFramePromise;
    }

    inFlightFramePromise = (async () => {
      try {
        const payload = await buildServerStatusAsync();
        const frame = `event: status\ndata: ${JSON.stringify({
          data: payload.status,
          status: payload.status,
          raceDistribution: payload.raceDistribution,
          maps: payload.maps,
          iniAvailable: payload.iniAvailable,
        })}\n\n`;
        lastSerializedFrame = frame;
        lastFrameAtMs = Date.now();
        return frame;
      } catch {
        return null;
      } finally {
        inFlightFramePromise = null;
      }
    })();

    return inFlightFramePromise;
  };

  const stopStreamBroadcaster = (): void => {
    if (broadcastTimer !== null) {
      clearInterval(broadcastTimer);
      broadcastTimer = null;
    }
    broadcastTickCount = 0;
    broadcastInFlight = false;
  };

  const removeSseClient = (client: Response): void => {
    if (sseClients.delete(client)) {
      deps.ipFirewall?.unregisterSseStream(client);
    }
    if (sseClients.size === 0) {
      stopStreamBroadcaster();
    }
  };

  const writeChunkToClient = (client: Response, chunk: string): boolean => {
    if (client.writableEnded || client.destroyed) {
      removeSseClient(client);
      return false;
    }
    try {
      client.write(chunk);
      return true;
    } catch {
      removeSseClient(client);
      return false;
    }
  };

  const runBroadcastTick = async (): Promise<void> => {
    if (sseClients.size === 0) {
      stopStreamBroadcaster();
      return;
    }
    if (broadcastInFlight) return;
    broadcastInFlight = true;
    broadcastTickCount += 1;

    try {
      const frame = await buildSerializedStatusFrame(true);
      const sendHeartbeat = broadcastTickCount % SSE_HEARTBEAT_EVERY_TICKS === 0;
      const chunk =
        frame !== null
          ? sendHeartbeat
            ? `${frame}: heartbeat\n\n`
            : frame
          : sendHeartbeat
            ? ': heartbeat\n\n'
            : null;

      if (chunk !== null) {
        for (const client of Array.from(sseClients)) {
          writeChunkToClient(client, chunk);
        }
      }
    } finally {
      broadcastInFlight = false;
      if (sseClients.size === 0) {
        stopStreamBroadcaster();
      }
    }
  };

  const ensureBroadcasterStarted = (): void => {
    if (broadcastTimer !== null) return;
    broadcastTimer = setInterval(() => {
      void runBroadcastTick();
    }, SSE_BROADCAST_INTERVAL_MS);
    broadcastTimer.unref();
  };

  const dispose = (): void => {
    if (viewCountFlushTimer !== null) {
      clearInterval(viewCountFlushTimer);
      viewCountFlushTimer = null;
    }
    flushNewsViewCounts();
    stopStreamBroadcaster();
    for (const client of Array.from(sseClients)) {
      sseClients.delete(client);
      deps.ipFirewall?.unregisterSseStream(client);
      try {
        if (!client.writableEnded) {
          client.end();
        }
      } catch {
        // Ignore stream shutdown errors
      }
      try {
        client.socket?.destroy();
      } catch {
        // Ignore socket shutdown errors
      }
    }
  };

  router.get(
    '/stream',
    ...(deps.sseLimiter ? [deps.sseLimiter] : []),
    async (req, res) => {
      res.setHeader('Content-Type', 'text/event-stream');
      res.setHeader('Cache-Control', 'no-cache, no-transform');
      res.setHeader('Connection', 'keep-alive');
      res.setHeader('X-Accel-Buffering', 'no');
      res.flushHeaders?.();

      const clientIp = req.ip || req.socket.remoteAddress || '';
      deps.ipFirewall?.registerSseStream(clientIp, res);
      if (res.writableEnded || res.destroyed) {
        deps.ipFirewall?.unregisterSseStream(res);
        return;
      }

      sseClients.add(res);
      ensureBroadcasterStarted();

      let cleanedUp = false;
      const cleanup = () => {
        if (cleanedUp) return;
        cleanedUp = true;
        removeSseClient(res);
      };

      req.on('close', cleanup);
      res.on('close', cleanup);

      const initialFrame = await buildSerializedStatusFrame(false);
      if (!cleanedUp && initialFrame !== null) {
        writeChunkToClient(res, initialFrame);
      }
    },
  );

  router.get('/armory/:name', async (req, res, next) => {
    try {
      const rawName = String(req.params['name'] ?? '').trim();
      if (!rawName) {
        next(new AppError(400, 'INVALID_CHARACTER_NAME', 'Character name is required.'));
        return;
      }

      const profile = await deps.gameGateway.getPublicCharacterArmory(rawName);
      if (!profile) {
        next(
          new AppError(
            404,
            'CHARACTER_NOT_FOUND',
            `Warrior '${rawName}' was not found in the Planet Novus archive.`,
          ),
        );
        return;
      }

      sendSuccess(res, profile);
    } catch (err) {
      next(err);
    }
  });

  router.get('/world-atlas', async (_req, res, next) => {
    try {
      const ini = await deps.serverDisplayReader.readAsync();
    const mapCount = (...keys: string[]): number =>
      keys.reduce((sum, key) => sum + Math.max(0, Number(ini.maps[key] ?? 0)), 0);

    const zones: WorldZoneAtlasEntry[] = [
      {
        id: 'zone_ether',
        mapId: 10,
        slug: 'ether-of-heaven',
        name: 'Ether of Heaven',
        subtitle: 'Stratospheric Sky-Fortress Above Novus',
        imageUrl: '/assets/media/ether-panorama.png',
        recommendedLevel: 'Lv. 45 – 65',
        factionControl: 'Contested',
        onlinePlayers: mapCount('Platform01'),
        pitBosses: [
          {
            name: 'Caliana Princess',
            window: 'Every 4 Hours',
            drops: ['Queen Wing Shard', 'T4 Upgrade Gem Set', 'Intense Lv.55 Armor'],
          },
          {
            name: 'Belphegor',
            window: '00:00 / 12:00 UTC',
            drops: ['Belphegor Relic Core', 'Elemental Covenant Ring', 'Keen Talic Crystal'],
          },
        ],
        lore: 'Suspended in the frozen stratosphere above Planet Novus, Ether of Heaven links orbital transit decks through blizzard-swept bridges guarded by Caliana matriarchs.',
      },
      {
        id: 'zone_crag_mine',
        mapId: 2,
        slug: 'crag-mine',
        name: 'Crag Mine Core',
        subtitle: 'Tri-Faction Chip War & Holystone Vein',
        imageUrl: '/assets/media/TRANSPORT01.png',
        recommendedLevel: 'Lv. 35 – 65',
        factionControl: 'Contested',
        onlinePlayers: mapCount('resources'),
        pitBosses: [
          {
            name: 'Holystone Keeper',
            window: 'Chip War Victory (06:00 / 14:00 / 22:00 UTC)',
            drops: ['Shining Halostone', 'High-Purity Talic Ore +4', 'Ancient Relic Fragment'],
          },
        ],
        lore: 'The strategic industrial heart of Planet Novus. Three times daily, Bellato, Cora, and Accretia clash over the Control Terminals to claim exclusive mining rights around the Holystone Keeper.',
      },
      {
        id: 'zone_elan',
        mapId: 13,
        slug: 'elan-plateau',
        name: 'Elan Plateau',
        subtitle: 'Ancient Sovereign Sanctuary & Relic Hunting Grounds',
        imageUrl: '/assets/media/elan.png',
        recommendedLevel: 'Lv. 50 – 65',
        factionControl: 'Contested',
        onlinePlayers: mapCount('Elan'),
        pitBosses: [
          {
            name: 'Rock Jaw & Taraven',
            window: 'Every 12 Hours',
            drops: ['Elan Elemental Amulet', 'T4 Gem Array', 'Favor Talic Pack'],
          },
          {
            name: 'Blink & Soul Sinder',
            window: 'Every 12 Hours',
            drops: ['Leon Weapon Blueprint', 'Intense Lv.55 Shield', 'Mercy Talic'],
          },
          {
            name: 'Dagan, Dagon & Dagnu',
            window: 'Every 24 Hours (Sequential)',
            drops: ['DDD Sovereign Elemental Set', 'Lv.60 Relic Weapon', 'Keen & Grace Talics'],
          },
        ],
        lore: 'Mist-shrouded waterfalls and sunken temples conceal the oldest bio-weapons on Novus, culminating at the high altars of the Three Brothers.',
      },
      {
        id: 'zone_sette',
        mapId: 11,
        slug: 'sette-desert',
        name: 'Sette Desert',
        subtitle: 'Crossroads Wasteland & Orbital Lift Nexus',
        imageUrl: '/assets/media/ether-stratosphere.png',
        recommendedLevel: 'Lv. 30 – 55',
        factionControl: 'Contested',
        onlinePlayers: mapCount('Sette'),
        pitBosses: [
          {
            name: 'Strayer',
            window: 'Every 8 Hours',
            drops: ['Strayer Wind Cloak', 'Intense Lv.50 Weapon', 'Ignorant Talic'],
          },
        ],
        lore: 'A sun-bleached neutral wasteland where all three empires converge en route to Cauldron Volcanic and the Ether sky-lift.',
      },
      {
        id: 'zone_bellato_hq',
        mapId: 0,
        slug: 'bellato-hq',
        name: 'Bellato Solus HQ',
        subtitle: 'Bellato Union Command & MAU Hangar',
        imageUrl: '/assets/media/NEUTRALB.png',
        recommendedLevel: 'Lv. 1 – 35',
        factionControl: 'Bellato',
        onlinePlayers: mapCount('NeutralB', 'NeutralBS1', 'NeutralBS2'),
        pitBosses: [
          {
            name: 'Brutal Rex (Solus Outskirts)',
            window: 'Every 4 Hours',
            drops: ['Vanguard Federation Seal', 'Intense Lv.35 Frame', 'Keen Talic'],
          },
        ],
        lore: 'The fortified industrial capital of the Bellato Union, housing Massive Armor Unit engineering bays and Solus frontier relays.',
      },
      {
        id: 'zone_cora_hq',
        mapId: 1,
        slug: 'cora-hq',
        name: 'Cora Disce HQ',
        subtitle: 'Holy Alliance of Cora & Animus Sanctum',
        imageUrl: '/assets/media/NEUTRALC.png',
        recommendedLevel: 'Lv. 1 – 35',
        factionControl: 'Cora',
        onlinePlayers: mapCount('NeutralC', 'NeutralCS1', 'NeutralCS2'),
        pitBosses: [
          {
            name: 'Vafer Warlord (Haram Approach)',
            window: 'Every 4 Hours',
            drops: ['Decem Covenant Emblem', 'Intense Lv.35 Force Staff', 'Sacred Fire Talic'],
          },
        ],
        lore: 'Cathedral bastion of the Holy Alliance of Cora, where Graziers forge their sacred covenant with Paimon, Hecate, Inanna, and Isis.',
      },
      {
        id: 'zone_accretia_hq',
        mapId: 3,
        slug: 'accretia-hq',
        name: 'Accretia Armistice HQ',
        subtitle: 'Accretia Empire Citadel & Siege Foundry',
        imageUrl: '/assets/media/NEUTRALA.png',
        recommendedLevel: 'Lv. 1 – 35',
        factionControl: 'Accretia',
        onlinePlayers: mapCount('NeutralA', 'NeutralAS1', 'NeutralAS2'),
        pitBosses: [
          {
            name: 'Armored Crawler Alpha',
            window: 'Every 4 Hours',
            drops: ['Imperial Siege Stabilizer', 'Intense Lv.35 Launcher', 'Destruction Talic'],
          },
        ],
        lore: 'Monolithic steel citadel of the mechanized Accretia Empire, calibrating Siege Kits and orbital artillery for planetary conquest.',
      },
    ];

      sendSuccess(res, zones, 200, { total: zones.length, iniAvailable: ini.available });
    } catch (err) {
      next(err);
    }
  });

  router.get('/news', (req, res) => {
    const rawCategory =
      typeof req.query['category'] === 'string' ? req.query['category'].trim() : '';
    const categoryFilter =
      rawCategory && rawCategory.toUpperCase() !== 'ALL'
        ? normalizeNewsCategory(rawCategory)
        : null;
    const search =
      typeof req.query['search'] === 'string' ? req.query['search'].trim().toLowerCase() : '';
    const featuredOnly = req.query['featured'] === 'true';
    const sort = req.query['sort'] === 'oldest' ? 'ASC' : 'DESC';

    const rawPage = Number(req.query['page'] ?? 1);
    const page = Number.isFinite(rawPage) ? Math.max(1, Math.trunc(rawPage)) : 1;
    const rawLimit = Number(req.query['limit'] ?? 9);
    const limit = Number.isFinite(rawLimit)
      ? Math.min(50, Math.max(1, Math.trunc(rawLimit)))
      : 9;
    const offset = (page - 1) * limit;

    const whereClauses: string[] = ["status = 'PUBLISHED'"];
    const whereParams: Array<string | number> = [];

    if (categoryFilter) {
      whereClauses.push(`(${NEWS_CATEGORY_SQL_EXPR}) = ?`);
      whereParams.push(categoryFilter);
    }
    if (featuredOnly) {
      whereClauses.push('featured = 1');
    }
    if (search) {
      const likePattern = `%${escapeLikePattern(search)}%`;
      whereClauses.push(
        "(LOWER(title) LIKE ? ESCAPE '\\' OR LOWER(summary) LIKE ? ESCAPE '\\' OR LOWER(COALESCE(tags_json, '')) LIKE ? ESCAPE '\\' OR LOWER(author_name) LIKE ? ESCAPE '\\')",
      );
      whereParams.push(likePattern, likePattern, likePattern, likePattern);
    }

    const whereSql = whereClauses.join(' AND ');

    const countRow = deps.platformDb
      .prepare(`SELECT COUNT(*) AS cnt FROM news_dispatches WHERE ${whereSql}`)
      .get(...whereParams) as { cnt: number } | undefined;
    const total = Number(countRow?.cnt ?? 0);

    const rows = deps.platformDb
      .prepare(
        `SELECT id, slug, title, category, summary, content_markdown, author_name,
                published_at, featured, cover_image_url, status, pinned, tags_json,
                view_count, updated_at
         FROM news_dispatches
         WHERE ${whereSql}
         ORDER BY pinned DESC, featured DESC, published_at ${sort}, created_at ${sort}
         LIMIT ? OFFSET ?`,
      )
      .all(...whereParams, limit, offset) as unknown as NewsDispatchDbRow[];

    const catCountRows = deps.platformDb
      .prepare(
        `SELECT (${NEWS_CATEGORY_SQL_EXPR}) AS norm_cat, COUNT(*) AS cnt
         FROM news_dispatches
         WHERE status = 'PUBLISHED'
         GROUP BY norm_cat`,
      )
      .all() as Array<{ norm_cat: string; cnt: number }>;

    const categoryCounts: Record<'ALL' | NewsCategory, number> = {
      ALL: 0,
      ANNOUNCEMENT: 0,
      DEV_BLOG: 0,
      PATCH_NOTES: 0,
      EVENT: 0,
    };

    for (const cRow of catCountRows) {
      const cnt = Number(cRow.cnt ?? 0);
      const norm = normalizeNewsCategory(cRow.norm_cat);
      categoryCounts[norm] += cnt;
      categoryCounts.ALL += cnt;
    }

    const articles: NewsArticle[] = rows.map((r) => {
      const pending = pendingNewsViewCounts.get(r.id) ?? 0;
      return mapNewsDispatchRow(
        pending > 0 ? { ...r, view_count: Number(r.view_count ?? 0) + pending } : r,
      );
    });
    const totalPages = Math.max(1, Math.ceil(total / limit));
    const hasMore = page * limit < total;

    sendSuccess(res, articles, 200, {
      total,
      page,
      limit,
      totalPages,
      hasMore,
      categoryCounts,
    });
  });

  router.get('/news/:slug', (req, res, next) => {
    const slug = String(req.params['slug'] ?? '').trim();
    const row = deps.platformDb
      .prepare(
        `SELECT id, slug, title, category, summary, content_markdown, author_name,
                published_at, featured, cover_image_url, status, pinned, tags_json,
                view_count, updated_at
         FROM news_dispatches
         WHERE slug = ? AND status = 'PUBLISHED'`,
      )
      .get(slug) as NewsDispatchDbRow | undefined;

    if (!row) {
      next(new AppError(404, 'NEWS_NOT_FOUND', `News dispatch '${slug}' not found.`));
      return;
    }

    if (
      !pendingNewsViewCounts.has(row.id) &&
      pendingNewsViewCounts.size >= MAX_PENDING_NEWS_VIEW_ENTRIES
    ) {
      flushNewsViewCounts();
    }
    const nextPendingViews = (pendingNewsViewCounts.get(row.id) ?? 0) + 1;
    pendingNewsViewCounts.set(row.id, nextPendingViews);

    const updatedRow: NewsDispatchDbRow = {
      ...row,
      view_count: Number(row.view_count ?? 0) + nextPendingViews,
    };
    const article = mapNewsDispatchRow(updatedRow);

    const relatedRows = deps.platformDb
      .prepare(
        `SELECT id, slug, title, category, summary, content_markdown, author_name,
                published_at, featured, cover_image_url, status, pinned, tags_json,
                view_count, updated_at
         FROM news_dispatches
         WHERE status = 'PUBLISHED'
           AND id != ?
           AND (${NEWS_CATEGORY_SQL_EXPR}) = ?
         ORDER BY pinned DESC, featured DESC, published_at DESC, created_at DESC
         LIMIT 3`,
      )
      .all(row.id, article.category) as unknown as NewsDispatchDbRow[];

    const relatedArticles: NewsArticle[] = relatedRows.map((r) => {
      const pending = pendingNewsViewCounts.get(r.id) ?? 0;
      return mapNewsDispatchRow(
        pending > 0 ? { ...r, view_count: Number(r.view_count ?? 0) + pending } : r,
      );
    });

    sendSuccess(res, article, 200, { relatedArticles });
  });

  router.get('/leaderboards/:category', async (req, res, next) => {
    try {
      const rawCategory = (req.params['category'] ?? 'level').toLowerCase();
      const valid: readonly LeaderboardCategory[] = [
        'level',
        'pvp',
        'cpt',
        'guild',
        'patriarch',
      ];
      if (!valid.includes(rawCategory as LeaderboardCategory)) {
        next(
          new AppError(
            400,
            'INVALID_LEADERBOARD_CATEGORY',
            `Unsupported leaderboard category '${rawCategory}'.`,
          ),
        );
        return;
      }

      const rawLimit = Number(req.query['limit'] ?? 25);
      const limit = Number.isFinite(rawLimit)
        ? Math.max(1, Math.min(100, Math.trunc(rawLimit)))
        : 25;
      const cacheKey = `${rawCategory}:${limit}`;
      const now = Date.now();
      const cached = leaderboardCache.get(cacheKey);
      const entries =
        cached && cached.expiresAt > now
          ? cached.data
          : await deps.gameGateway.getLeaderboards(rawCategory as LeaderboardCategory, limit);

      if (!cached || cached.expiresAt <= now) {
        if (leaderboardCache.size >= MAX_LEADERBOARD_CACHE_ENTRIES && !leaderboardCache.has(cacheKey)) {
          for (const [k, v] of leaderboardCache.entries()) {
            if (v.expiresAt <= now) {
              leaderboardCache.delete(k);
            }
          }
          while (leaderboardCache.size >= MAX_LEADERBOARD_CACHE_ENTRIES) {
            const oldestKey = leaderboardCache.keys().next().value;
            if (oldestKey === undefined) break;
            leaderboardCache.delete(oldestKey);
          }
        }
        leaderboardCache.set(cacheKey, { data: entries, expiresAt: now + 30_000 });
      }
      sendSuccess(res, entries, 200, { category: rawCategory, total: entries.length });
    } catch (err) {
      next(err);
    }
  });

  router.get('/store/catalog', (req, res) => {
    const kind =
      typeof req.query['kind'] === 'string' && req.query['kind'].trim().length > 0
        ? req.query['kind'].trim().toUpperCase()
        : null;

    const rows = (
      kind
        ? deps.platformDb
            .prepare(
              `SELECT id, item_code, name, description, category, price_cash_points,
                      stack_quantity, sprite_url, featured, race_restriction, active, product_kind,
                      upgrade_slots, talics_json
               FROM store_products
               WHERE active = 1 AND product_kind = ?
               ORDER BY featured DESC, price_cash_points ASC`,
            )
            .all(kind)
        : deps.platformDb
            .prepare(
              `SELECT id, item_code, name, description, category, price_cash_points,
                      stack_quantity, sprite_url, featured, race_restriction, active, product_kind,
                      upgrade_slots, talics_json
               FROM store_products
               WHERE active = 1
               ORDER BY featured DESC, price_cash_points ASC`,
            )
            .all()
    ) as Array<{
      id: string;
      item_code: string;
      name: string;
      description: string;
      category: number;
      price_cash_points: number;
      stack_quantity: number;
      sprite_url: string | null;
      featured: number;
      race_restriction: number | null;
      active: number;
      product_kind: StoreProduct['productKind'];
      upgrade_slots: number | null;
      talics_json: string | null;
    }>;

    const products: StoreProduct[] = rows.map((r) => {
      const upgrade = parseStoredUpgradeSpec(r.upgrade_slots, r.talics_json);
      return {
        id: r.id,
        itemCode: r.item_code,
        name: r.name,
        description: r.description,
        category: r.category,
        priceCashPoints: r.price_cash_points,
        stackQuantity: r.stack_quantity,
        ...(r.sprite_url && !r.sprite_url.includes('unknown_sprite')
          ? { spriteUrl: r.sprite_url }
          : {}),
        featured: r.featured === 1,
        raceRestriction: r.race_restriction,
        active: r.active === 1,
        productKind: r.product_kind,
        upgradeSlots: upgrade.upgradeSlots,
        talics: upgrade.talics,
      };
    });

    sendSuccess(res, products, 200, { total: products.length });
  });

  return Object.assign(router, {
    dispose,
    stopStreamBroadcaster,
    flushNewsViewCounts,
  });
}
