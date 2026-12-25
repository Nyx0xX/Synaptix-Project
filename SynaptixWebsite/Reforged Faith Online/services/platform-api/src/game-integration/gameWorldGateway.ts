import {
  RaceCode,
  type CharacterFullDetails,
  type CharacterLookupItem,
  type CharacterSummary,
  type CharacterUnstuckResult,
  type LeaderboardEntry,
  type PublicArmoryProfile,
  type TalicType,
} from '@reforged-faith/shared-contracts';

export type CharacterLookupResult = CharacterLookupItem;

export type LeaderboardCategory = 'level' | 'pvp' | 'cpt' | 'guild' | 'patriarch';

/**
 * Resolves the canonical AoP 4.15 Racial HQ map index (`0` Bellato HQ, `1` Cora HQ, `3` Accretia HQ).
 */
export function resolveRacialHqMapId(race: RaceCode): number {
  if (race === RaceCode.ACCRETIA) return 3;
  if (race === RaceCode.CORMALE || race === RaceCode.CORFEMALE) return 1;
  return 0;
}

export interface GameAccountBalance {
  accountSerial: number;
  cashPoints: number;
  premiumActiveUntil: string | null;
}

export interface GameTelemetrySummary {
  online: boolean;
  populationCount: number;
  maxPopulation: number;
  raceCounts: {
    bellato: number;
    cora: number;
    accretia: number;
  };
}

export interface DistributeItemInput {
  characterSerial: number;
  itemCode: string;
  quantity: number;
  upgradeSlots: number;
  talics: TalicType[];
}

export interface DistributeItemResult {
  delivered: boolean;
  itemSerial: string;
  slotIndex: number;
  message: string;
}

export interface AdjustCashPointsOptions {
  referenceId?: string;
  txType?: string;
  characterName?: string;
  itemCode?: string;
  worldName?: string;
}

export interface IGameWorldGateway {
  readonly driverName: 'sandbox' | 'mssql' | 'synaptix';
  isReadOnly(): boolean;
  getTelemetry(): Promise<GameTelemetrySummary>;
  getAccountBalance(accountSerial: number): Promise<GameAccountBalance | null>;
  getCharactersByAccount(accountSerial: number): Promise<CharacterSummary[]>;
  getCharacterDetails(
    accountSerial: number,
    characterSerial: number,
  ): Promise<CharacterFullDetails | null>;
  getPublicCharacterArmory(characterName: string): Promise<PublicArmoryProfile | null>;
  lookupCharacters(query: string, limit?: number): Promise<CharacterLookupResult[]>;
  unstuckCharacterToHq(
    accountSerial: number,
    characterSerial: number,
  ): Promise<CharacterUnstuckResult>;
  getLeaderboards(
    category: LeaderboardCategory,
    limit: number,
  ): Promise<LeaderboardEntry[]>;
  adjustCashPoints(
    accountSerial: number,
    delta: number,
    options?: AdjustCashPointsOptions,
  ): Promise<number>;
  grantPremiumDays(accountSerial: number, days: number): Promise<string>;
  distributeItem(input: DistributeItemInput): Promise<DistributeItemResult>;
  setAccountStatus(
    accountSerial: number,
    status: 'ACTIVE' | 'SUSPENDED' | 'BANNED',
    reason: string | null,
  ): Promise<void>;
  close?(): Promise<void>;
}
