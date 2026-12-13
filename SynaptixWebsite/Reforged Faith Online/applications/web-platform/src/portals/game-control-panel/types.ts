import type {
  AccountOverview,
  CharacterFullDetails,
  CharacterSummary,
  StoreOrder,
  StoreProduct,
  SupportTicket,
  WebSessionInfo,
} from '@reforged-faith/shared-contracts';

export type { WebSessionInfo };

export type GameCpTab = 'overview' | 'characters' | 'services' | 'support';

export interface NotificationEntry {
  id: string;
  title: string;
  message: string;
  category: string;
  isRead: boolean;
  createdAt: string;
}

export interface TicketMessage {
  id: string;
  ticket_id: string;
  sender_account_id: string;
  sender_username: string;
  sender_role: string | null;
  body: string;
  discord_message_id?: string | null;
  source?: string;
  created_at: string;
}

export interface CashTransactionEntry {
  id: string;
  txType?: string;
  type?: string;
  delta?: number;
  amount?: number;
  balanceAfter?: number;
  balance_after?: number;
  description?: string;
  reason?: string;
  referenceId?: string;
  characterName?: string | null;
  createdAt?: string;
  created_at?: string;
}

export type AccountOverviewWithLedger = AccountOverview & {
  cashTransactions?: CashTransactionEntry[];
};

export interface PortalFeedback {
  type: 'success' | 'error';
  text: string;
}

export interface GameCpSharedData {
  overview: AccountOverviewWithLedger | null;
  characters: CharacterSummary[];
  selectedSerial: number | null;
  characterDetails: CharacterFullDetails | null;
  orders: StoreOrder[];
  cashTransactions: CashTransactionEntry[];
  storeCatalog: StoreProduct[];
  tickets: SupportTicket[];
  notifications: NotificationEntry[];
}
