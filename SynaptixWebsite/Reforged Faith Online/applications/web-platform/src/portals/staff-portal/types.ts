import type {
  AdminActiveSession,
  AdminCoupon,
  AdminCouponCreateRequest,
  AdminIpBlockEntry,
  AuditVerifyResult,
  CatalogSearchItem,
  CharacterLookupItem,
  Permission,
  StaffRole,
} from '@reforged-faith/shared-contracts';

export type {
  AdminActiveSession,
  AdminCoupon,
  AdminCouponCreateRequest,
  AdminIpBlockEntry,
  AuditVerifyResult,
  CatalogSearchItem,
  CharacterLookupItem,
};

export type StaffSectionId =
  | 'overview'
  | 'security'
  | 'accounts'
  | 'distribution'
  | 'coupons'
  | 'store'
  | 'news'
  | 'tickets'
  | 'audit';

export interface RaceCounts {
  bellato?: number;
  cora?: number;
  accretia?: number;
}

export interface EngineHealthStatus {
  healthy?: boolean;
  status?: string;
  latencyMs?: number;
  detail?: string;
}

export interface AdminOverviewResponse {
  driver: string;
  liveWritesAllowed: boolean;
  telemetry: {
    online: boolean;
    populationCount: number;
    maxPopulation: number;
    raceCounts?: RaceCounts;
  };
  engines?: {
    authServer?: EngineHealthStatus;
    rfWorld?: EngineHealthStatus;
  };
  raceCounts?: RaceCounts;
  counts: {
    accounts: number;
    openTickets: number;
    orders: number;
  };
}

export interface AdminAccountRow {
  id: string;
  username: string;
  email: string;
  account_serial: number;
  cash_points: number;
  vote_points: number;
  premium_active_until: string | null;
  account_status: 'ACTIVE' | 'SUSPENDED' | 'BANNED' | 'MUTED';
  ban_reason: string | null;
  staff_role: StaffRole | null;
  online?: boolean;
  source?: string;
}

export interface AdminProductRow {
  id: string;
  item_code: string;
  name: string;
  description: string;
  category: number;
  price_cash_points: number;
  stack_quantity: number;
  featured: number;
  active: number;
  upgrade_slots?: number;
  talics_json?: string;
}

export type CharacterLookupMatch = CharacterLookupItem;

export interface StaffNavItem {
  id: StaffSectionId;
  label: string;
  permission: Permission;
}

export const STAFF_NAV_ITEMS: readonly StaffNavItem[] = [
  { id: 'overview', label: 'Overview', permission: 'server:status:read' },
  { id: 'security', label: 'Broadcast & Firewall', permission: 'server:maintenance:manage' },
  { id: 'accounts', label: 'Accounts', permission: 'accounts:read' },
  { id: 'distribution', label: 'Currency & ItemCharge', permission: 'characters:items:distribute' },
  { id: 'coupons', label: 'Coupons & Drops', permission: 'store:coupons:manage' },
  { id: 'store', label: 'Web Store', permission: 'store:catalog:manage' },
  { id: 'news', label: 'News Dispatch', permission: 'news:publish' },
  { id: 'tickets', label: 'Ticket Desk', permission: 'tickets:read' },
  { id: 'audit', label: 'Audit Logs', permission: 'audit:read' },
];

export type PendingConfirmAction =
  | {
      kind: 'CURRENCY';
      phrase: 'CONFIRM_CURRENCY_ADJUST';
      title: string;
      message: string;
      payload: Record<string, unknown>;
    }
  | {
      kind: 'MODERATION';
      phrase: 'CONFIRM_ACCOUNT_MODERATION';
      title: string;
      message: string;
      payload: Record<string, unknown>;
    }
  | {
      kind: 'ITEM_DISTRIBUTE';
      phrase: 'CONFIRM_ITEM_DISTRIBUTE';
      title: string;
      message: string;
      payload: Record<string, unknown>;
    };

export interface StaffFeedback {
  type: 'success' | 'error';
  text: string;
}
