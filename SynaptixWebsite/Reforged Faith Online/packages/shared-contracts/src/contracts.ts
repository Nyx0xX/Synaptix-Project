import { z } from 'zod';
import {
  CharacterArchetype,
  ItemCategory,
  RaceCode,
  TalicType,
} from './enumerations.js';
import type { StaffRole } from './permissions.js';

// ---------------------------------------------------------------------------
// Validation Patterns (Synaptix-AuthServer & AoP 4.15)
// ---------------------------------------------------------------------------

export const PLAYER_ACCOUNT_ID_REGEX = /^[a-zA-Z0-9]{3,12}$/;
export const STAFF_OR_PLAYER_LOGIN_REGEX = /^!?[a-zA-Z0-9_@.-]{2,64}$/;
export const PRINTABLE_ASCII_PASSWORD_REGEX = /^[\x21-\x7E]{8,64}$/;

// ---------------------------------------------------------------------------
// Generic API v1 Response Envelope
// ---------------------------------------------------------------------------

export interface ApiErrorDetail {
  code: string;
  message: string;
  field?: string;
}

export interface ApiResponse<T> {
  success: boolean;
  data: T | null;
  error: ApiErrorDetail | null;
  timestamp: string;
  requestId?: string;
}

// ---------------------------------------------------------------------------
// Public Server Status, News & Leaderboards
// ---------------------------------------------------------------------------

export const PublicServerStatusSchema = z.object({
  realmName: z.string(),
  episode: z.string(),
  online: z.boolean(),
  populationCount: z.number().int().nonnegative(),
  maxPopulation: z.number().int().positive(),
  chipWarPhase: z.enum(['PEACE', 'ACTIVE_WAR', 'COOLDOWN', 'MAINTENANCE']),
  chipHolderFaction: z.enum(['Bellato', 'Cora', 'Accretia', 'None']),
  nextChipWarAt: z.string(),
  rates: z.object({
    experience: z.string(),
    drop: z.string(),
    animus: z.string(),
    mining: z.string(),
  }),
  updatedAt: z.string(),
});

export type PublicServerStatus = z.infer<typeof PublicServerStatusSchema>;

export const SAFE_LOCAL_MEDIA_IMAGE_REGEX =
  /^\/assets\/media\/[a-zA-Z0-9/_-]+\.(?:webp|png|jpg|jpeg|avif)$/i;
export const SAFE_REMOTE_IMAGE_PATH_REGEX =
  /^\/[a-zA-Z0-9/._-]+\.(?:webp|png|jpg|jpeg|avif)$/i;

/**
 * Validates a news dispatch coverImageUrl against MED-05 requirements:
 * - Allows empty string '' (to clear cover image)
 * - Allows safe relative local media paths matching /assets/media/<path>.(webp|png|jpg|jpeg|avif) without traversal
 * - Allows clean https:// image URLs ending in .(webp|png|jpg|jpeg|avif) with no credentials, query string, or fragment
 * - Rejects javascript:, data:, http://, file://, protocol-relative //, path traversal (..), and tracking-pixel URLs
 */
export function isSafeNewsCoverImageUrl(
  raw: string,
  allowedHosts?: readonly string[],
): boolean {
  const value = raw.trim();
  if (value.length === 0) {
    return true;
  }
  if (value.length > 512) {
    return false;
  }
  if (/[\s\x00-\x1F\x7F]/.test(value) || value.includes('..') || value.includes('\\')) {
    return false;
  }
  if (value.startsWith('/')) {
    if (value.startsWith('//') || value.includes('//')) {
      return false;
    }
    return SAFE_LOCAL_MEDIA_IMAGE_REGEX.test(value);
  }
  let parsed: URL;
  try {
    parsed = new URL(value);
  } catch {
    return false;
  }
  if (parsed.protocol !== 'https:') {
    return false;
  }
  if (parsed.username !== '' || parsed.password !== '') {
    return false;
  }
  if (parsed.search !== '' || parsed.hash !== '') {
    return false;
  }
  if (!parsed.hostname || parsed.hostname.includes('..')) {
    return false;
  }
  if (allowedHosts && allowedHosts.length > 0) {
    const normalizedHost = parsed.hostname.toLowerCase();
    const matched = allowedHosts.some((host) => host.trim().toLowerCase() === normalizedHost);
    if (!matched) {
      return false;
    }
  }
  if (parsed.pathname.includes('..') || parsed.pathname.includes('//')) {
    return false;
  }
  return SAFE_REMOTE_IMAGE_PATH_REGEX.test(parsed.pathname);
}

export const NewsCoverImageUrlSchema = z
  .string()
  .trim()
  .refine((val) => isSafeNewsCoverImageUrl(val), {
    message:
      'coverImageUrl must be empty, a safe /assets/media/*.{webp,png,jpg,jpeg,avif} path, or an https:// image URL without credentials or query parameters.',
  });

export const NewsCategorySchema = z.enum(['PATCH_NOTES', 'EVENT', 'ANNOUNCEMENT', 'DEV_BLOG']);
export const NewsStatusSchema = z.enum(['DRAFT', 'PUBLISHED', 'ARCHIVED']);

export const NewsArticleSchema = z.object({
  id: z.string(),
  slug: z.string(),
  title: z.string(),
  category: NewsCategorySchema,
  summary: z.string(),
  contentMarkdown: z.string(),
  authorName: z.string(),
  publishedAt: z.string(),
  featured: z.boolean(),
  coverImageUrl: NewsCoverImageUrlSchema.optional(),
  status: NewsStatusSchema.optional(),
  pinned: z.boolean().optional(),
  tags: z.array(z.string()).optional(),
  viewCount: z.number().int().nonnegative().optional(),
  updatedAt: z.string().optional(),
});

export type NewsArticle = z.infer<typeof NewsArticleSchema>;

export const CreateNewsDispatchSchema = z.object({
  title: z.string().trim().min(5).max(160),
  slug: z.string().trim().max(120).optional(),
  category: NewsCategorySchema,
  summary: z.string().trim().min(10).max(500),
  contentMarkdown: z.string().trim().min(20),
  featured: z.boolean().default(false),
  pinned: z.boolean().default(false),
  status: NewsStatusSchema.default('PUBLISHED'),
  coverImageUrl: NewsCoverImageUrlSchema.optional(),
  tags: z.array(z.string().trim().min(1).max(40)).max(12).default([]),
});

export type CreateNewsDispatchRequest = z.infer<typeof CreateNewsDispatchSchema>;

export const UpdateNewsDispatchSchema = z.object({
  title: z.string().trim().min(5).max(160).optional(),
  slug: z
    .string()
    .trim()
    .min(3)
    .max(120)
    .regex(/^[a-z0-9-]+$/)
    .optional(),
  category: NewsCategorySchema.optional(),
  summary: z.string().trim().min(10).max(500).optional(),
  contentMarkdown: z.string().trim().min(20).optional(),
  featured: z.boolean().optional(),
  pinned: z.boolean().optional(),
  status: NewsStatusSchema.optional(),
  coverImageUrl: NewsCoverImageUrlSchema.nullable().optional(),
  tags: z.array(z.string().trim().min(1).max(40)).max(12).optional(),
});

export type UpdateNewsDispatchRequest = z.infer<typeof UpdateNewsDispatchSchema>;

export const LeaderboardEntrySchema = z.object({
  rank: z.number().int().positive(),
  characterSerial: z.number().int().nonnegative(),
  characterName: z.string(),
  race: z.nativeEnum(RaceCode),
  archetype: z.nativeEnum(CharacterArchetype),
  level: z.number().int().min(1).max(75),
  guildName: z.string().nullable(),
  pvpPoints: z.number().nonnegative(),
  contributionPoints: z.number().nonnegative(),
  killCount: z.number().int().nonnegative(),
  online: z.boolean(),
});

export type LeaderboardEntry = z.infer<typeof LeaderboardEntrySchema>;

// ---------------------------------------------------------------------------
// Store Catalog & Orders
// ---------------------------------------------------------------------------

export const StoreProductSchema = z.object({
  id: z.string(),
  itemCode: z.string(),
  name: z.string(),
  description: z.string(),
  category: z.nativeEnum(ItemCategory),
  priceCashPoints: z.number().int().positive(),
  stackQuantity: z.number().int().positive(),
  spriteUrl: z.string().optional(),
  featured: z.boolean(),
  raceRestriction: z.nativeEnum(RaceCode).nullable(),
  active: z.boolean(),
  productKind: z.enum(['ITEM', 'PREMIUM', 'CASH_PACK']).optional(),
  upgradeSlots: z.number().int().min(0).max(7).optional(),
  talics: z.array(z.nativeEnum(TalicType)).max(7).optional(),
});

export type StoreProduct = z.infer<typeof StoreProductSchema>;

export const AdminStoreProductCreateSchema = z
  .object({
    itemCode: z.string().trim().min(2).max(40),
    name: z.string().trim().min(3).max(120),
    description: z.string().trim().min(5).max(500),
    category: z.nativeEnum(ItemCategory).default(ItemCategory.BOX),
    priceCashPoints: z.number().int().positive(),
    stackQuantity: z.number().int().positive().default(1),
    featured: z.boolean().default(false),
    upgradeSlots: z.number().int().min(0).max(7).default(0),
    talics: z.array(z.nativeEnum(TalicType)).max(7).default([]),
  })
  .superRefine((data, ctx) => {
    if (data.talics.length > data.upgradeSlots) {
      ctx.addIssue({
        code: z.ZodIssueCode.custom,
        path: ['talics'],
        message: `Cannot socket ${data.talics.length} talics into ${data.upgradeSlots} upgrade slot(s).`,
      });
    }
  });

export type AdminStoreProductCreateRequest = z.infer<typeof AdminStoreProductCreateSchema>;

export const StoreOrderSchema = z.object({
  id: z.string(),
  accountId: z.string(),
  characterSerial: z.number().int().nonnegative(),
  characterName: z.string(),
  productId: z.string(),
  productName: z.string(),
  quantity: z.number().int().positive(),
  totalCashPoints: z.number().int().positive(),
  status: z.enum(['PENDING', 'DELIVERED', 'FAILED', 'REFUNDED', 'REFUND_FAILED']),
  createdAt: z.string(),
  deliveredAt: z.string().nullable(),
});

export type StoreOrder = z.infer<typeof StoreOrderSchema>;

export const CouponRedeemRequestSchema = z.object({
  code: z.string().trim().min(4).max(32),
  characterSerial: z.number().int().nonnegative(),
});

export type CouponRedeemRequest = z.infer<typeof CouponRedeemRequestSchema>;

// ---------------------------------------------------------------------------
// Auth & Account Overview
// ---------------------------------------------------------------------------

export const StaffRoleSchema = z.enum([
  'administrator',
  'developer',
  'game_master',
  'customer_support',
  'content_manager',
]);

export const AuthSessionSchema = z.object({
  accountId: z.string(),
  username: z.string(),
  email: z.string().email(),
  staffRole: StaffRoleSchema.nullable(),
  expiresAt: z.string(),
  csrfToken: z.string().min(16).optional(),
});

export type AuthSession = Omit<z.infer<typeof AuthSessionSchema>, 'staffRole'> & {
  staffRole: StaffRole | null;
};

export const AccountOverviewSchema = z.object({
  accountId: z.string(),
  username: z.string(),
  email: z.string().email(),
  cashPoints: z.number().int().nonnegative(),
  votePoints: z.number().int().nonnegative(),
  premiumActiveUntil: z.string().nullable(),
  accountStatus: z.enum(['ACTIVE', 'SUSPENDED', 'BANNED']),
  banReason: z.string().nullable(),
  lastLoginAt: z.string().nullable(),
  createdAt: z.string(),
  characterCount: z.number().int().nonnegative(),
});

export type AccountOverview = z.infer<typeof AccountOverviewSchema>;

// ---------------------------------------------------------------------------
// Character, Equipment, Inventory & Trunk
// ---------------------------------------------------------------------------

export const ItemSpriteDescriptorSchema = z.object({
  url: z.string(),
  iconIndex: z.number().int().nonnegative(),
  columns: z.number().int().positive(),
  iconSize: z.number().int().positive(),
  rangeStart: z.number().int().nonnegative(),
});

export type ItemSpriteDescriptor = z.infer<typeof ItemSpriteDescriptorSchema>;

export const EquippedSlotSchema = z.object({
  slotIndex: z.number().int().nonnegative(),
  slotName: z.string(),
  itemCode: z.string(),
  itemName: z.string(),
  category: z.nativeEnum(ItemCategory),
  upgradeSlots: z.number().int().min(0).max(7),
  talics: z.array(z.nativeEnum(TalicType)),
  durability: z.number().int().nonnegative().optional(),
  spriteUrl: z.string().optional(),
  spriteIcon: ItemSpriteDescriptorSchema.optional(),
  itemGrade: z.number().int().min(0).max(11).optional(),
});

export type EquippedSlot = z.infer<typeof EquippedSlotSchema>;

export const InventoryItemSchema = z.object({
  bagIndex: z.number().int().nonnegative(),
  itemSerial: z.string(),
  itemCode: z.string(),
  itemName: z.string(),
  category: z.nativeEnum(ItemCategory),
  quantity: z.number().int().positive(),
  upgradeSlots: z.number().int().min(0).max(7),
  talics: z.array(z.nativeEnum(TalicType)),
  spriteUrl: z.string().optional(),
  spriteIcon: ItemSpriteDescriptorSchema.optional(),
  itemGrade: z.number().int().min(0).max(11).optional(),
});

export type InventoryItem = z.infer<typeof InventoryItemSchema>;

export const TrunkItemSchema = z.object({
  trunkIndex: z.number().int().nonnegative(),
  itemSerial: z.string(),
  itemCode: z.string(),
  itemName: z.string(),
  category: z.nativeEnum(ItemCategory),
  quantity: z.number().int().positive(),
  upgradeSlots: z.number().int().min(0).max(7),
  talics: z.array(z.nativeEnum(TalicType)),
  spriteUrl: z.string().optional(),
  spriteIcon: ItemSpriteDescriptorSchema.optional(),
  itemGrade: z.number().int().min(0).max(11).optional(),
});

export type TrunkItem = z.infer<typeof TrunkItemSchema>;

export const BaseAppearanceSchema = z.object({
  faceIndex: z.number().int().min(0).max(4).default(0),
  hairIndex: z.number().int().min(0).max(4).default(0),
  upperIndex: z.number().int().min(0).max(4).default(0),
  lowerIndex: z.number().int().min(0).max(4).default(0),
  glovesIndex: z.number().int().min(0).max(4).default(0),
  shoesIndex: z.number().int().min(0).max(4).default(0),
});

export type BaseAppearance = z.infer<typeof BaseAppearanceSchema>;

export const CharacterSummarySchema = z.object({
  serial: z.number().int().nonnegative(),
  name: z.string(),
  race: z.nativeEnum(RaceCode),
  archetype: z.nativeEnum(CharacterArchetype),
  className: z.string(),
  level: z.number().int().min(1).max(75),
  guildName: z.string().nullable(),
  dalant: z.number().nonnegative(),
  gold: z.number().nonnegative(),
  pvpPoints: z.number().nonnegative(),
  online: z.boolean(),
  lastMapName: z.string(),
  baseAppearance: BaseAppearanceSchema.optional(),
});

export type CharacterSummary = z.infer<typeof CharacterSummarySchema>;

export const CharacterFullDetailsSchema = CharacterSummarySchema.extend({
  experiencePercent: z.number().min(0).max(100),
  contributionPoints: z.number().nonnegative(),
  killCount: z.number().int().nonnegative(),
  deathCount: z.number().int().nonnegative(),
  playTimeMinutes: z.number().int().nonnegative(),
  equipped: z.array(EquippedSlotSchema),
  inventory: z.array(InventoryItemSchema),
  trunk: z.array(TrunkItemSchema),
  trunkDalant: z.number().nonnegative().optional(),
  trunkGold: z.number().nonnegative().optional(),
  trunkSlotCount: z.number().int().nonnegative().optional(),
  bagCount: z.number().int().min(1).max(5).optional(),
});

export type CharacterFullDetails = z.infer<typeof CharacterFullDetailsSchema>;

// ---------------------------------------------------------------------------
// Support Tickets
// ---------------------------------------------------------------------------

export const SupportTicketSchema = z.object({
  id: z.string(),
  accountId: z.string(),
  username: z.string(),
  characterName: z.string().nullable().optional(),
  category: z.enum(['BILLING', 'TECHNICAL', 'BUG_REPORT', 'PLAYER_REPORT', 'APPEAL']),
  subject: z.string(),
  description: z.string(),
  status: z.enum(['OPEN', 'IN_PROGRESS', 'RESOLVED', 'CLOSED']),
  priority: z.enum(['LOW', 'NORMAL', 'HIGH', 'URGENT']),
  assignedStaffName: z.string().nullable(),
  discordChannelId: z.string().nullable().optional(),
  discordChannelName: z.string().nullable().optional(),
  linkedDiscordUserId: z.string().nullable().optional(),
  createdAt: z.string(),
  updatedAt: z.string(),
});

export type SupportTicket = z.infer<typeof SupportTicketSchema>;

// ---------------------------------------------------------------------------
// Audit Log & Admin Mutation Requests
// ---------------------------------------------------------------------------

export const AuditLogEntrySchema = z.object({
  id: z.string(),
  actorAccountId: z.string(),
  actorUsername: z.string(),
  actorRole: StaffRoleSchema,
  action: z.string(),
  targetType: z.enum(['ACCOUNT', 'CHARACTER', 'STORE', 'SERVER', 'TICKET']),
  targetId: z.string(),
  reason: z.string(),
  metadata: z.record(z.unknown()),
  createdAt: z.string(),
});

export type AuditLogEntry = z.infer<typeof AuditLogEntrySchema>;

export const AdminCurrencyAdjustRequestSchema = z.object({
  accountId: z.string().min(1),
  currencyType: z.enum(['CASH_POINTS', 'VOTE_POINTS']),
  delta: z
    .number()
    .int()
    .min(-10_000_000)
    .max(10_000_000)
    .refine((value) => value !== 0, {
      message: 'Delta must be non-zero.',
    }),
  reason: z.string().trim().min(5).max(300),
});

export type AdminCurrencyAdjustRequest = z.infer<typeof AdminCurrencyAdjustRequestSchema>;

export const CharacterLookupItemSchema = z.object({
  serial: z.number().int().nonnegative(),
  name: z.string(),
  race: z.nativeEnum(RaceCode),
  level: z.number().int().min(1).max(99),
  classCode: z.string(),
});

export type CharacterLookupItem = z.infer<typeof CharacterLookupItemSchema>;

export const AdminItemDistributeRequestSchema = z
  .object({
    characterSerial: z.number().int().nonnegative(),
    itemCode: z.string().trim().min(2).max(32),
    quantity: z.number().int().min(1).max(999),
    upgradeSlots: z.number().int().min(0).max(7).default(0),
    talics: z.array(z.nativeEnum(TalicType)).max(7).default([]),
    reason: z.string().trim().min(5).max(300),
  })
  .superRefine((data, ctx) => {
    if (data.talics.length > data.upgradeSlots) {
      ctx.addIssue({
        code: z.ZodIssueCode.custom,
        path: ['talics'],
        message: `Cannot socket ${data.talics.length} talics into ${data.upgradeSlots} upgrade slot(s).`,
      });
    }
  });

export type AdminItemDistributeRequest = z.infer<typeof AdminItemDistributeRequestSchema>;

export const AdminModerationRequestSchema = z.object({
  accountId: z.string().min(1),
  action: z.enum(['SUSPEND', 'BAN', 'UNBAN', 'MUTE', 'UNMUTE']),
  durationHours: z.number().int().positive().nullable(),
  reason: z.string().trim().min(5).max(300),
});

export type AdminModerationRequest = z.infer<typeof AdminModerationRequestSchema>;

// ---------------------------------------------------------------------------
// Wave 2: Public Armory, World Atlas, Session Security & Staff Studio DTOs
// ---------------------------------------------------------------------------

/**
 * Strictly public-safe character armory projection.
 * NEVER includes inventory, trunk, dalant, gold, or accountSerial.
 */
export const PublicArmoryProfileSchema = z.object({
  serial: z.number().int().nonnegative(),
  name: z.string(),
  race: z.nativeEnum(RaceCode),
  archetype: z.nativeEnum(CharacterArchetype),
  className: z.string(),
  level: z.number().int().min(1).max(75),
  guildName: z.string().nullable(),
  pvpPoints: z.number().nonnegative(),
  contributionPoints: z.number().nonnegative(),
  killCount: z.number().int().nonnegative(),
  deathCount: z.number().int().nonnegative(),
  online: z.boolean(),
  lastMapName: z.string(),
  baseAppearance: BaseAppearanceSchema.optional(),
  equipped: z.array(EquippedSlotSchema),
});

export type PublicArmoryProfile = z.infer<typeof PublicArmoryProfileSchema>;

export const WebSessionInfoSchema = z.object({
  id: z.string(),
  ipAddress: z.string().nullable(),
  userAgent: z.string().nullable(),
  createdAt: z.string(),
  expiresAt: z.string(),
  isCurrent: z.boolean(),
});

export type WebSessionInfo = z.infer<typeof WebSessionInfoSchema>;

export const CharacterUnstuckResultSchema = z.object({
  serial: z.number().int().nonnegative(),
  name: z.string(),
  relocatedMapName: z.string(),
  cooldownSeconds: z.number().int().nonnegative(),
});

export type CharacterUnstuckResult = z.infer<typeof CharacterUnstuckResultSchema>;

export const AdminCouponSchema = z.object({
  id: z.string(),
  code: z.string(),
  title: z.string(),
  rewardCashPoints: z.number().int().nonnegative(),
  rewardPremiumDays: z.number().int().nonnegative(),
  rewardItemCode: z.string().nullable(),
  rewardItemQuantity: z.number().int().nonnegative(),
  rewardUpgradeSlots: z.number().int().min(0).max(7).optional(),
  rewardTalics: z.array(z.nativeEnum(TalicType)).max(7).optional(),
  maxRedemptions: z.number().int().positive(),
  redemptionCount: z.number().int().nonnegative(),
  expiresAt: z.string().nullable(),
  active: z.boolean(),
  createdAt: z.string(),
});

export type AdminCoupon = z.infer<typeof AdminCouponSchema>;

export const AdminCouponCreateRequestSchema = z
  .object({
    code: z.string().trim().min(4).max(32),
    title: z.string().trim().min(2).max(120),
    description: z.string().trim().max(500).optional(),
    rewardCashPoints: z.number().int().min(0).max(100_000).default(0),
    rewardPremiumDays: z.number().int().min(0).max(365).default(0),
    rewardItemCode: z.string().trim().nullable().optional().default(null),
    rewardItemQuantity: z.number().int().min(1).max(999).default(1),
    rewardUpgradeSlots: z.number().int().min(0).max(7).default(0),
    rewardTalics: z.array(z.nativeEnum(TalicType)).max(7).default([]),
    maxRedemptions: z.number().int().min(1).max(100_000).default(100),
    expiresAt: z.string().nullable().optional().default(null),
  })
  .superRefine((data, ctx) => {
    if (data.rewardTalics.length > data.rewardUpgradeSlots) {
      ctx.addIssue({
        code: z.ZodIssueCode.custom,
        path: ['rewardTalics'],
        message: `Cannot socket ${data.rewardTalics.length} talics into ${data.rewardUpgradeSlots} upgrade slot(s).`,
      });
    }
  });

export type AdminCouponCreateRequest = z.infer<typeof AdminCouponCreateRequestSchema>;

export const CatalogSearchItemSchema = z.object({
  id: z.number().int().nonnegative(),
  code: z.string(),
  name: z.string(),
  category: z.nativeEnum(ItemCategory),
  level: z.number().int().nonnegative(),
  raceCode: z.string().nullable(),
  spriteUrl: z.string(),
  spriteIcon: ItemSpriteDescriptorSchema.optional(),
  itemGrade: z.number().int().min(0).max(11).optional(),
});

export type CatalogSearchItem = z.infer<typeof CatalogSearchItemSchema>;

export const CatalogItemSearchResponseSchema = z.object({
  items: z.array(CatalogSearchItemSchema),
  totalCatalogCount: z.number().int().nonnegative().optional(),
});

export type CatalogItemSearchResponse = z.infer<typeof CatalogItemSearchResponseSchema>;

export const WorldZonePitBossSchema = z.object({
  name: z.string(),
  window: z.string(),
  drops: z.array(z.string()),
});

export type WorldZonePitBoss = z.infer<typeof WorldZonePitBossSchema>;

export const WorldZoneAtlasEntrySchema = z.object({
  id: z.string(),
  mapId: z.number().int().nonnegative(),
  slug: z.string(),
  name: z.string(),
  subtitle: z.string(),
  imageUrl: z.string(),
  recommendedLevel: z.string(),
  factionControl: z.enum(['Bellato', 'Cora', 'Accretia', 'Contested']),
  onlinePlayers: z.number().int().nonnegative(),
  pitBosses: z.array(WorldZonePitBossSchema),
  lore: z.string(),
});

export type WorldZoneAtlasEntry = z.infer<typeof WorldZoneAtlasEntrySchema>;

export const AuditVerifyResultSchema = z.object({
  valid: z.boolean(),
  checkedCount: z.number().int().nonnegative(),
  headHash: z.string().nullable(),
  brokenAtId: z.string().nullable(),
});

export type AuditVerifyResult = z.infer<typeof AuditVerifyResultSchema>;

export const AdminActiveSessionSchema = z.object({
  accountId: z.string(),
  accountSerial: z.number().int().nonnegative(),
  characterName: z.string().nullable(),
  level: z.number().int().nonnegative(),
  phase: z.string(),
  clientIp: z.string(),
  connectedSeconds: z.number().int().nonnegative(),
  chatLock: z.boolean(),
  worldCode: z.number().int().nullable().optional(),
});

export type AdminActiveSession = z.infer<typeof AdminActiveSessionSchema>;

// ---------------------------------------------------------------------------
// Wave 3: Fireguard PIN Reset, Population History, GM Broadcast & IP Firewall
// ---------------------------------------------------------------------------

export const ResetGamePinRequestSchema = z.object({
  password: z.string().min(1, 'Current account password is required.').max(64),
  totpCode: z.string().trim().min(6).max(32).optional(),
});

export type ResetGamePinRequest = z.infer<typeof ResetGamePinRequestSchema>;

export const ResetGamePinResultSchema = z.object({
  reset: z.boolean(),
  accountSerial: z.number().int().nonnegative(),
  resetAt: z.string(),
  message: z.string(),
});

export type ResetGamePinResult = z.infer<typeof ResetGamePinResultSchema>;

export const PopulationHistoryPointSchema = z.object({
  id: z.number().int().nonnegative(),
  recordedAt: z.string(),
  worldName: z.string(),
  avgUsers: z.number().int().nonnegative(),
  maxUsers: z.number().int().nonnegative(),
  bellato: z.number().int().nonnegative(),
  cora: z.number().int().nonnegative(),
  accretia: z.number().int().nonnegative(),
});

export type PopulationHistoryPoint = z.infer<typeof PopulationHistoryPointSchema>;

export const AdminWorldAnnounceRequestSchema = z.object({
  message: z
    .string()
    .trim()
    .min(2, 'Broadcast message must be at least 2 characters.')
    .max(200, 'Broadcast message cannot exceed 200 characters.'),
});

export type AdminWorldAnnounceRequest = z.infer<typeof AdminWorldAnnounceRequestSchema>;

export const AdminWorldAnnounceResultSchema = z.object({
  worldCode: z.number().int().nonnegative(),
  message: z.string(),
  sentTo: z.number().int().nonnegative(),
  auditId: z.string(),
});

export type AdminWorldAnnounceResult = z.infer<typeof AdminWorldAnnounceResultSchema>;

export const IPV4_OR_CIDR_REGEX =
  /^(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)(?:\.(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)){3}(?:\/(?:3[0-2]|[12]?\d))?$/;

export const AdminIpBlockEntrySchema = z.object({
  id: z.number().int().nonnegative(),
  ipCidr: z.string(),
  reason: z.string(),
  expiresAt: z.string().nullable(),
  createdAt: z.string(),
});

export type AdminIpBlockEntry = z.infer<typeof AdminIpBlockEntrySchema>;

export const AdminIpBlockCreateRequestSchema = z.object({
  ipCidr: z
    .string()
    .trim()
    .regex(
      IPV4_OR_CIDR_REGEX,
      'Enter a valid IPv4 address or CIDR block (e.g. 203.0.113.5/32).',
    ),
  reason: z.string().trim().max(128).optional().default('Blocked by Staff Admin'),
  expiresHours: z.number().int().min(1).max(87600).nullable().optional().default(null),
});

export type AdminIpBlockCreateRequest = z.infer<typeof AdminIpBlockCreateRequestSchema>;

export const PopulationDisplayConfigSchema = z.object({
  enabled: z.boolean().default(false),
  dummyBase: z.number().int().min(0).max(50000).default(0),
  liveMultiplier: z.number().min(1).max(100).default(1),
  bellatoShare: z.number().int().min(0).max(100).default(34),
  coraShare: z.number().int().min(0).max(100).default(35),
  accretiaShare: z.number().int().min(0).max(100).default(31),
});

export type PopulationDisplayConfig = z.infer<typeof PopulationDisplayConfigSchema>;

// ---------------------------------------------------------------------------
// Midtrans Snap Top-Up Payments (IDR -> Cash Coin)
// ---------------------------------------------------------------------------

export const PaymentOrderStatusSchema = z.enum([
  'pending',
  'challenge',
  'paid',
  'credited',
  'expired',
  'failed',
]);

export type PaymentOrderStatus = z.infer<typeof PaymentOrderStatusSchema>;

export const MidtransPackageSchema = z.object({
  id: z.string(),
  name: z.string(),
  idrAmount: z.number().int().positive(),
  cashCoinAmount: z.number().int().positive(),
  bonusCashCoin: z.number().int().nonnegative(),
  badge: z.string().nullable(),
});

export type MidtransPackage = z.infer<typeof MidtransPackageSchema>;

export const MidtransConfigResponseSchema = z.object({
  enabled: z.boolean(),
  isProduction: z.boolean(),
  clientKey: z.string(),
  snapJsUrl: z.string().url(),
  packages: z.array(MidtransPackageSchema),
});

export type MidtransConfigResponse = z.infer<typeof MidtransConfigResponseSchema>;

export const MidtransCheckoutRequestSchema = z.object({
  packageId: z.string().trim().min(1).max(64),
});

export type MidtransCheckoutRequest = z.infer<typeof MidtransCheckoutRequestSchema>;

export const MidtransCheckoutResponseSchema = z.object({
  orderId: z.string(),
  snapToken: z.string(),
  redirectUrl: z.string(),
  packageId: z.string(),
  idrAmount: z.number().int().positive(),
  cashCoinAmount: z.number().int().positive(),
  status: PaymentOrderStatusSchema,
});

export type MidtransCheckoutResponse = z.infer<typeof MidtransCheckoutResponseSchema>;

export const PaymentOrderSchema = z.object({
  orderId: z.string(),
  packageId: z.string(),
  packageName: z.string(),
  idrAmount: z.number().int().positive(),
  cashCoinAmount: z.number().int().positive(),
  provider: z.string(),
  status: PaymentOrderStatusSchema,
  snapToken: z.string().nullable(),
  redirectUrl: z.string().nullable(),
  paymentType: z.string().nullable(),
  providerTransactionId: z.string().nullable(),
  creditedAt: z.string().nullable(),
  createdAt: z.string(),
  updatedAt: z.string(),
});

export type PaymentOrder = z.infer<typeof PaymentOrderSchema>;
