import type { DatabaseSync } from 'node:sqlite';
import {
  PopulationDisplayConfigSchema,
  type PopulationDisplayConfig,
} from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../../configuration/environment.js';

const SETTINGS_KEY = 'population_display';

export interface RaceCountsInput {
  bellato: number;
  cora: number;
  accretia: number;
}

export function normalizePopulationDisplayConfig(
  input: Partial<PopulationDisplayConfig>,
): PopulationDisplayConfig {
  const parsed = PopulationDisplayConfigSchema.parse(input);
  const b = Math.max(0, parsed.bellatoShare);
  const c = Math.max(0, parsed.coraShare);
  const a = Math.max(0, parsed.accretiaShare);
  const sum = b + c + a;

  if (sum <= 0) {
    return {
      ...parsed,
      bellatoShare: 34,
      coraShare: 35,
      accretiaShare: 31,
    };
  }

  const bellatoShare = Math.round((b / sum) * 100);
  const coraShare = Math.round((c / sum) * 100);
  const accretiaShare = Math.max(0, 100 - bellatoShare - coraShare);

  return {
    ...parsed,
    bellatoShare,
    coraShare,
    accretiaShare,
  };
}

export function getPopulationDisplayConfig(
  platformDb: DatabaseSync,
  env: PlatformEnvironment,
): PopulationDisplayConfig {
  try {
    const row = platformDb
      .prepare('SELECT value_json FROM platform_settings WHERE key = ?')
      .get(SETTINGS_KEY) as { value_json: string } | undefined;

    if (row?.value_json) {
      const decoded = JSON.parse(row.value_json) as Partial<PopulationDisplayConfig>;
      return normalizePopulationDisplayConfig(decoded);
    }
  } catch {
    // Fall back to environment defaults if settings table is not yet populated
  }

  if (env.NODE_ENV === 'test') {
    return normalizePopulationDisplayConfig({
      enabled: env.POPULATION_DISPLAY_ENABLED,
      dummyBase: env.POPULATION_DUMMY_BASE,
      liveMultiplier: env.POPULATION_LIVE_MULTIPLIER,
    });
  }

  return normalizePopulationDisplayConfig({
    enabled: env.POPULATION_DISPLAY_ENABLED,
    dummyBase: env.POPULATION_DUMMY_BASE,
    liveMultiplier: env.POPULATION_LIVE_MULTIPLIER,
  });
}

export function savePopulationDisplayConfig(
  platformDb: DatabaseSync,
  config: Partial<PopulationDisplayConfig>,
): PopulationDisplayConfig {
  const normalized = normalizePopulationDisplayConfig(config);
  const nowIso = new Date().toISOString();

  platformDb
    .prepare(
      `INSERT INTO platform_settings (key, value_json, updated_at)
       VALUES (?, ?, ?)
       ON CONFLICT(key) DO UPDATE SET
         value_json = excluded.value_json,
         updated_at = excluded.updated_at`,
    )
    .run(SETTINGS_KEY, JSON.stringify(normalized), nowIso);

  return normalized;
}

export function applyPopulationDisplay(
  realRaceCounts: RaceCountsInput,
  realTotal: number,
  config: PopulationDisplayConfig,
  bucketTimestampMs = Date.now(),
): {
  populationCount: number;
  raceCounts: RaceCountsInput;
} {
  const safeBellato = Math.max(0, Math.round(realRaceCounts.bellato));
  const safeCora = Math.max(0, Math.round(realRaceCounts.cora));
  const safeAccretia = Math.max(0, Math.round(realRaceCounts.accretia));
  const safeTotal = Math.max(0, Math.round(realTotal), safeBellato + safeCora + safeAccretia);

  if (!config.enabled || (config.dummyBase === 0 && config.liveMultiplier === 1)) {
    return {
      populationCount: safeTotal,
      raceCounts: {
        bellato: safeBellato,
        cora: safeCora,
        accretia: safeAccretia,
      },
    };
  }

  const bucket = Math.floor(
    (Number.isFinite(bucketTimestampMs) ? bucketTimestampMs : Date.now()) / 300_000,
  );
  const wave =
    config.dummyBase >= 20
      ? Math.round(Math.sin(bucket * 0.65) * 9 + Math.cos(bucket * 0.27) * 5)
      : 0;
  const effectiveBase = Math.max(0, config.dummyBase + wave);

  const dummyBellato = Math.round((effectiveBase * config.bellatoShare) / 100);
  const dummyCora = Math.round((effectiveBase * config.coraShare) / 100);
  const dummyAccretia = Math.max(0, effectiveBase - dummyBellato - dummyCora);

  const bellato = dummyBellato + Math.round(safeBellato * config.liveMultiplier);
  const cora = dummyCora + Math.round(safeCora * config.liveMultiplier);
  const accretia = dummyAccretia + Math.round(safeAccretia * config.liveMultiplier);

  const populationCount = Math.max(
    bellato + cora + accretia,
    effectiveBase + Math.round(safeTotal * config.liveMultiplier),
  );

  return {
    populationCount,
    raceCounts: {
      bellato,
      cora,
      accretia,
    },
  };
}
