import type { MidtransPackage } from '@reforged-faith/shared-contracts';

/**
 * Server-authoritative IDR -> Cash Coin top-up catalog.
 * Clients submit `packageId` only; IDR price and Cash Coin amounts are always resolved server-side.
 */
export const MIDTRANS_TOPUP_PACKAGES: readonly MidtransPackage[] = [
  {
    id: 'cc_10k',
    name: '1,000 Cash Coin',
    idrAmount: 10_000,
    cashCoinAmount: 1_000,
    bonusCashCoin: 0,
    badge: 'Starter',
  },
  {
    id: 'cc_25k',
    name: '2,600 Cash Coin',
    idrAmount: 25_000,
    cashCoinAmount: 2_600,
    bonusCashCoin: 100,
    badge: '+100 Bonus',
  },
  {
    id: 'cc_50k',
    name: '5,400 Cash Coin',
    idrAmount: 50_000,
    cashCoinAmount: 5_400,
    bonusCashCoin: 400,
    badge: '+400 Bonus',
  },
  {
    id: 'cc_100k',
    name: '11,200 Cash Coin',
    idrAmount: 100_000,
    cashCoinAmount: 11_200,
    bonusCashCoin: 1_200,
    badge: 'Popular · +1,200',
  },
  {
    id: 'cc_250k',
    name: '29,000 Cash Coin',
    idrAmount: 250_000,
    cashCoinAmount: 29_000,
    bonusCashCoin: 4_000,
    badge: '+4,000 Bonus',
  },
  {
    id: 'cc_500k',
    name: '60,000 Cash Coin',
    idrAmount: 500_000,
    cashCoinAmount: 60_000,
    bonusCashCoin: 10_000,
    badge: 'Best Value · +10,000',
  },
] as const;

const PACKAGE_BY_ID = new Map<string, MidtransPackage>(
  MIDTRANS_TOPUP_PACKAGES.map((pkg) => [pkg.id, pkg]),
);

export function findMidtransPackage(packageId: string): MidtransPackage | undefined {
  return PACKAGE_BY_ID.get(packageId);
}
