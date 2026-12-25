import assert from 'node:assert/strict';
import type { AddressInfo } from 'node:net';
import { DatabaseSync } from 'node:sqlite';
import test from 'node:test';
import {
  AdminCouponCreateRequestSchema,
  AdminItemDistributeRequestSchema,
  AdminStoreProductCreateSchema,
  ItemCategory,
  TalicType,
} from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import { loadEnvironment } from '../configuration/environment.js';
import { runPlatformMigrations } from '../database/migrations.js';
import {
  decodeTalicBitmask,
  encodeTalicBitmask,
  ItemCodeDecoder,
  packItemChargeKey,
} from '../game-integration/itemCodeDecoder.js';
import {
  buildCharacterLookupSql,
  buildItemChargeRows,
  type ItemChargeInsertRow,
  MssqlAoP415GameDriver,
} from '../game-integration/mssqlGameDriver.js';
import { ServerDisplayReader } from '../game-integration/serverDisplayReader.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const TEST_ORIGIN = 'http://localhost:5173';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

async function startTestServer() {
  const ctx = createPlatformApp({
    NODE_ENV: 'test',
    PLATFORM_SQLITE_PATH: ':memory:',
    SANDBOX_SQLITE_PATH: ':memory:',
    RF_GAME_DRIVER: 'sandbox',
    RF_ALLOW_LIVE_WRITES: 'false',
    DISCORD_BRIDGE_TOKEN: '',
    SYNAPTIX_AUTH_API_TOKEN: '',
    DISCORD_BRIDGE_URL: 'http://127.0.0.1:9',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:9',
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
    JWT_SECRET: TEST_JWT_SECRET,
  });

  const server = await new Promise<ReturnType<typeof ctx.app.listen>>((resolve) => {
    const s = ctx.app.listen(0, '127.0.0.1', () => resolve(s));
  });
  const port = (server.address() as AddressInfo).port;
  const baseUrl = `http://127.0.0.1:${port}/api/v1`;

  return {
    baseUrl,
    ctx,
    close: async () => {
      await new Promise<void>((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
      });
      await ctx.close();
    },
  };
}

async function loginAs(baseUrl: string, username: string, password: string) {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify({ username, password }),
  });
  assert.equal(res.status, 200);
  const body = (await res.json()) as JsonEnvelope<{ csrfToken: string }>;
  assert.equal(body.success, true);
  const setCookie = res.headers.get('set-cookie') ?? '';
  const cookie = setCookie.split(';')[0] ?? '';
  const csrfToken = body.data.csrfToken;
  return {
    headers: () => ({ Cookie: cookie }),
    mutatingHeaders: (extra: Record<string, string> = {}) => ({
      Cookie: cookie,
      Origin: TEST_ORIGIN,
      'X-CSRF-Token': csrfToken,
      ...extra,
    }),
  };
}

test('ikcm001 (Infernal Dragon Cloak [Rare M]) encodes ItemCharge rows and Talic bitmasks accurately', async () => {
  const env = loadEnvironment({
    NODE_ENV: 'test',
    RF_GAME_DRIVER: 'mssql',
    RF_ALLOW_LIVE_WRITES: 'true',
    JWT_SECRET: TEST_JWT_SECRET,
  });
  const decoder = new ItemCodeDecoder(env.CATALOG_DIR);
  const cloak = decoder.findCatalogItemByCode('ikcm001');
  assert.ok(cloak, 'ikcm001 must exist in catalog');
  assert.equal(cloak.name, 'Infernal Dragon Cloak [Rare M]');
  assert.equal(cloak.category, ItemCategory.CLOAK);

  const expectedTableCode = (cloak.id >>> 16) & 0xff;
  const expectedIndex = cloak.id & 0xffff;
  assert.equal(expectedTableCode, 7);
  const expectedItemK = packItemChargeKey(7, expectedIndex);

  // +7 Chaos -> itemD === 0, itemU === 0x73333333 (1932735283)
  const chaos7Rows = buildItemChargeRows(cloak, {
    characterSerial: 2001,
    itemCode: 'ikcm001',
    quantity: 1,
    upgradeSlots: 7,
    talics: Array(7).fill(TalicType.CHAOS),
  });
  assert.equal(chaos7Rows.length, 1);
  assert.equal(chaos7Rows[0]!.avatorSerial, 2001);
  assert.equal(chaos7Rows[0]!.itemK, expectedItemK);
  assert.equal(chaos7Rows[0]!.itemD, 0);
  assert.equal(chaos7Rows[0]!.itemU, 0x73333333);
  assert.equal(chaos7Rows[0]!.itemU, 1932735283);

  // +7 Favor -> 0x75555555
  const favor7Rows = buildItemChargeRows(cloak, {
    characterSerial: 2001,
    itemCode: 'ikcm001',
    quantity: 1,
    upgradeSlots: 7,
    talics: Array(7).fill(TalicType.FAVOR),
  });
  assert.equal(favor7Rows[0]!.itemD, 0);
  assert.equal(favor7Rows[0]!.itemU, 0x75555555);

  // Mixed 4 Keen + 3 Destruction -> 0x71110000
  const mixedTalics = [
    TalicType.KEEN,
    TalicType.KEEN,
    TalicType.KEEN,
    TalicType.KEEN,
    TalicType.DESTRUCTION,
    TalicType.DESTRUCTION,
    TalicType.DESTRUCTION,
  ];
  assert.equal(encodeTalicBitmask(7, mixedTalics), 0x71110000);
  const mixedRows = buildItemChargeRows(cloak, {
    characterSerial: 2001,
    itemCode: 'ikcm001',
    quantity: 1,
    upgradeSlots: 7,
    talics: mixedTalics,
  });
  assert.equal(mixedRows[0]!.itemU, 0x71110000);

  // Partial 7 slots, +5 Chaos + 2 empty -> 0x7ff33333
  const partialTalics = Array(5).fill(TalicType.CHAOS) as TalicType[];
  assert.equal(encodeTalicBitmask(7, partialTalics), 0x7ff33333);
  const partialRows = buildItemChargeRows(cloak, {
    characterSerial: 2001,
    itemCode: 'ikcm001',
    quantity: 1,
    upgradeSlots: 7,
    talics: partialTalics,
  });
  assert.equal(partialRows[0]!.itemU, 0x7ff33333);
  const decodedPartial = decodeTalicBitmask(partialRows[0]!.itemU);
  assert.equal(decodedPartial.upgradeSlots, 7);
  assert.deepEqual(decodedPartial.talics, partialTalics);

  // Clean 7 slots, +0 -> 0x7fffffff
  assert.equal(encodeTalicBitmask(7, []), 0x7fffffff);
  const clean7Rows = buildItemChargeRows(cloak, {
    characterSerial: 2001,
    itemCode: 'ikcm001',
    quantity: 1,
    upgradeSlots: 7,
    talics: [],
  });
  assert.equal(clean7Rows[0]!.itemU, 0x7fffffff);

  // Unslotted +0 -> 0x0fffffff
  assert.equal(encodeTalicBitmask(0, []), 0x0fffffff);
  const unslottedRows = buildItemChargeRows(cloak, {
    characterSerial: 2001,
    itemCode: 'ikcm001',
    quantity: 1,
    upgradeSlots: 0,
    talics: [],
  });
  assert.equal(unslottedRows[0]!.itemU, 0x0fffffff);

  // Verify MssqlAoP415GameDriver.distributeItem sends exact ItemCharge insert rows
  const captured: ItemChargeInsertRow[] = [];
  const driver = new MssqlAoP415GameDriver(
    env,
    decoder,
    new ServerDisplayReader(env.SERVER_DISPLAY_INI_PATH),
    undefined,
    async (_worldDb, rows) => {
      captured.push(...rows);
      return rows.map((_, idx) => 7000 + idx);
    },
  );
  const res = await driver.distributeItem({
    characterSerial: 2001,
    itemCode: 'ikcm001',
    quantity: 2,
    upgradeSlots: 7,
    talics: Array(7).fill(TalicType.CHAOS),
  });
  assert.equal(res.delivered, true);
  assert.equal(res.itemSerial, '7000,7001');
  assert.equal(captured.length, 2);
  for (const row of captured) {
    assert.equal(row.itemK, expectedItemK);
    assert.equal(row.itemD, 0);
    assert.equal(row.itemU, 0x73333333);
  }
});

test('Shared contract schemas enforce talics.length <= upgradeSlots', () => {
  assert.equal(
    AdminItemDistributeRequestSchema.safeParse({
      characterSerial: 2001,
      itemCode: 'ikcm001',
      quantity: 1,
      upgradeSlots: 3,
      talics: [TalicType.CHAOS, TalicType.CHAOS, TalicType.CHAOS, TalicType.CHAOS],
      reason: 'Exceeds socket count',
    }).success,
    false,
  );

  assert.equal(
    AdminStoreProductCreateSchema.safeParse({
      itemCode: 'ikcm001',
      name: 'Invalid Upgraded Cloak',
      description: 'Has more talics than slots',
      category: ItemCategory.CLOAK,
      priceCashPoints: 1000,
      upgradeSlots: 2,
      talics: [TalicType.CHAOS, TalicType.CHAOS, TalicType.CHAOS],
    }).success,
    false,
  );

  assert.equal(
    AdminCouponCreateRequestSchema.safeParse({
      code: 'BAD-SLOTS-2026',
      title: 'Invalid Coupon',
      rewardItemCode: 'ikcm001',
      rewardUpgradeSlots: 4,
      rewardTalics: [
        TalicType.FAVOR,
        TalicType.FAVOR,
        TalicType.FAVOR,
        TalicType.FAVOR,
        TalicType.FAVOR,
      ],
    }).success,
    false,
  );
});

test('SQLite migrations idempotently add upgrade columns to legacy store_products and coupons tables', () => {
  const db = new DatabaseSync(':memory:');
  try {
    // Seed legacy tables missing upgrade_slots/talics_json and reward_upgrade_slots/reward_talics_json
    db.exec(`
      CREATE TABLE store_products (
        id TEXT PRIMARY KEY,
        item_code TEXT NOT NULL,
        name TEXT NOT NULL,
        description TEXT NOT NULL,
        category INTEGER NOT NULL,
        price_cash_points INTEGER NOT NULL,
        stack_quantity INTEGER NOT NULL DEFAULT 1,
        sprite_url TEXT,
        featured INTEGER NOT NULL DEFAULT 0,
        race_restriction INTEGER,
        active INTEGER NOT NULL DEFAULT 1,
        product_kind TEXT NOT NULL DEFAULT 'ITEM',
        duration_days INTEGER,
        cash_grant_amount INTEGER,
        created_at TEXT NOT NULL
      );

      CREATE TABLE coupons (
        id TEXT PRIMARY KEY,
        code TEXT NOT NULL UNIQUE COLLATE NOCASE,
        title TEXT NOT NULL,
        description TEXT NOT NULL,
        reward_cash_points INTEGER NOT NULL DEFAULT 0,
        reward_item_code TEXT,
        reward_item_quantity INTEGER NOT NULL DEFAULT 1,
        reward_premium_days INTEGER NOT NULL DEFAULT 0,
        max_redemptions INTEGER NOT NULL DEFAULT 1000,
        redemption_count INTEGER NOT NULL DEFAULT 0,
        expires_at TEXT,
        active INTEGER NOT NULL DEFAULT 1,
        created_at TEXT NOT NULL
      );
    `);

    runPlatformMigrations(db);
    // Run a second time to assert full idempotency
    runPlatformMigrations(db);

    const storeCols = new Set(
      (db.prepare('PRAGMA table_info(store_products)').all() as Array<{ name: string }>).map(
        (c) => c.name,
      ),
    );
    assert.ok(storeCols.has('upgrade_slots'));
    assert.ok(storeCols.has('talics_json'));

    const couponCols = new Set(
      (db.prepare('PRAGMA table_info(coupons)').all() as Array<{ name: string }>).map(
        (c) => c.name,
      ),
    );
    assert.ok(couponCols.has('reward_upgrade_slots'));
    assert.ok(couponCols.has('reward_talics_json'));
  } finally {
    db.close();
  }
});

test('MSSQL buildCharacterLookupSql uses safe parameterized serial or hex-encoded LIKE pattern', () => {
  const bySerial = buildCharacterLookupSql('RF_WORLD', '2001', 15);
  assert.ok(bySerial);
  assert.match(bySerial.sql, /WHERE b\.DCK = 0 AND b\.Serial = @serial/);
  assert.equal(bySerial.intParams['serial'], 2001);
  assert.equal(bySerial.intParams['limit'], 10);

  const injectionAttempt = "Aurel'; DROP TABLE x; --";
  const byName = buildCharacterLookupSql('RF_WORLD', injectionAttempt, 5);
  assert.ok(byName);
  assert.match(byName.sql, /AND b\.Name LIKE CAST\(0x[0-9a-f]+ AS VARCHAR\(68\)\) ESCAPE '\\'/);
  assert.equal(byName.sql.includes('DROP TABLE'), false);
  assert.equal(byName.intParams['limit'], 5);

  // Overly long (>32 char) queries are safely rejected
  assert.equal(buildCharacterLookupSql('RF_WORLD', 'A'.repeat(33), 5), null);
});

test('HTTP Staff ItemCharge distributes ikcm001 +7 Chaos with upgradeMaskHex and rejects over-socketed requests', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);

    // Reject talics.length > upgradeSlots with 400
    const badRes = await fetch(`${srv.baseUrl}/administration/characters/items`, {
      method: 'POST',
      headers: admin.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'ikcm001-invalid-1',
      }),
      body: JSON.stringify({
        characterSerial: 2001,
        itemCode: 'ikcm001',
        quantity: 1,
        upgradeSlots: 4,
        talics: [
          TalicType.CHAOS,
          TalicType.CHAOS,
          TalicType.CHAOS,
          TalicType.CHAOS,
          TalicType.CHAOS,
        ],
        reason: 'Invalid socket count test',
        confirmationPhrase: 'CONFIRM_ITEM_DISTRIBUTE',
      }),
    });
    assert.equal(badRes.status, 400);

    // Distribute ikcm001 +7 Chaos -> 201 + upgradeMaskHex === '0x73333333'
    const chaosTalics = Array(7).fill(TalicType.CHAOS);
    const okRes = await fetch(`${srv.baseUrl}/administration/characters/items`, {
      method: 'POST',
      headers: admin.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'ikcm001-chaos7-1',
      }),
      body: JSON.stringify({
        characterSerial: 2001,
        itemCode: 'ikcm001',
        quantity: 1,
        upgradeSlots: 7,
        talics: chaosTalics,
        reason: 'Tournament winner Infernal Dragon Cloak +7 Chaos',
        confirmationPhrase: 'CONFIRM_ITEM_DISTRIBUTE',
      }),
    });
    assert.equal(okRes.status, 201);
    const body = (await okRes.json()) as JsonEnvelope<{
      distributionId: string;
      auditId: string;
      upgradeSlots: number;
      talics: TalicType[];
      upgradeMask: number;
      upgradeMaskHex: string;
      delivery: { delivered: boolean; itemSerial: string; slotIndex: number };
    }>;
    assert.equal(body.success, true);
    assert.equal(body.data.upgradeSlots, 7);
    assert.deepEqual(body.data.talics, chaosTalics);
    assert.equal(body.data.upgradeMask, 0x73333333);
    assert.equal(body.data.upgradeMaskHex, '0x73333333');
    assert.equal(body.data.delivery.delivered, true);

    // Verify sandbox inventory row stored exact bitmask 0x73333333
    const invRow = srv.ctx.gameDb!
      .prepare('SELECT ItemCode, UpgradeBitmask FROM tbl_inven WHERE Serial = ? AND ItemSerial = ?')
      .get(2001, body.data.delivery.itemSerial) as
      | { ItemCode: string; UpgradeBitmask: number }
      | undefined;
    assert.ok(invRow);
    assert.equal(invRow.ItemCode, 'ikcm001');
    assert.equal(invRow.UpgradeBitmask, 0x73333333);

    // Verify audit log metadata includes upgradeMask & upgradeMaskHex
    const auditRow = srv.ctx.platformDb
      .prepare('SELECT metadata_json FROM audit_logs WHERE id = ?')
      .get(body.data.auditId) as { metadata_json: string } | undefined;
    assert.ok(auditRow);
    const meta = JSON.parse(auditRow.metadata_json) as Record<string, unknown>;
    assert.equal(meta['upgradeMask'], 0x73333333);
    assert.equal(meta['upgradeMaskHex'], '0x73333333');
  } finally {
    await srv.close();
  }
});

test('HTTP GET /api/v1/administration/characters/lookup finds characters by name and serial', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);
    const editor = await loginAs(srv.baseUrl, 'editor_ether', TEST_STAFF_PASSWORD);

    // Unauthorized staff role blocked
    const forbiddenRes = await fetch(`${srv.baseUrl}/administration/characters/lookup?q=Aurelia`, {
      headers: editor.headers(),
    });
    assert.equal(forbiddenRes.status, 403);

    // Empty query rejected with 400
    const emptyRes = await fetch(`${srv.baseUrl}/administration/characters/lookup?q=`, {
      headers: admin.headers(),
    });
    assert.equal(emptyRes.status, 400);

    // Lookup by partial name (case-insensitive)
    const byNameRes = await fetch(`${srv.baseUrl}/administration/characters/lookup?q=aurel`, {
      headers: admin.headers(),
    });
    assert.equal(byNameRes.status, 200);
    const byNameBody = (await byNameRes.json()) as JsonEnvelope<
      Array<{ serial: number; name: string; race: number; level: number; classCode: string }>
    >;
    assert.equal(byNameBody.success, true);
    assert.ok(byNameBody.data.length >= 1);
    assert.equal(byNameBody.data[0]!.serial, 2001);
    assert.equal(byNameBody.data[0]!.name, 'Aurelia');
    assert.equal(byNameBody.data[0]!.level, 65);
    assert.equal(byNameBody.data[0]!.classCode, 'CFT3');

    // Lookup by numeric serial using `query` alias
    const bySerialRes = await fetch(`${srv.baseUrl}/administration/characters/lookup?query=2002`, {
      headers: admin.headers(),
    });
    assert.equal(bySerialRes.status, 200);
    const bySerialBody = (await bySerialRes.json()) as JsonEnvelope<
      Array<{ serial: number; name: string; race: number; level: number; classCode: string }>
    >;
    assert.equal(bySerialBody.success, true);
    assert.equal(bySerialBody.data.length, 1);
    assert.equal(bySerialBody.data[0]!.serial, 2002);
    assert.equal(bySerialBody.data[0]!.name, 'Kaelen');
    assert.equal(bySerialBody.data[0]!.classCode, 'CWS3');
  } finally {
    await srv.close();
  }
});

test('Web Store product (ikcm001 +7 Chaos) and Promo Coupon (ikcm001 +7 Favor) deliver exact upgrade bitmasks', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);
    const player = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);

    const chaosTalics = Array(7).fill(TalicType.CHAOS);
    const favorTalics = Array(7).fill(TalicType.FAVOR);

    // 1. Create upgraded Web Store product (ikcm001 +7 Chaos)
    const createProdRes = await fetch(`${srv.baseUrl}/administration/store/products`, {
      method: 'POST',
      headers: admin.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        itemCode: 'ikcm001',
        name: 'Infernal Dragon Cloak +7 Chaos',
        description: 'Pre-upgraded Infernal Dragon Cloak socketed with 7 Chaos Talics.',
        category: ItemCategory.CLOAK,
        priceCashPoints: 2500,
        stackQuantity: 1,
        featured: true,
        upgradeSlots: 7,
        talics: chaosTalics,
      }),
    });
    assert.equal(createProdRes.status, 201);
    const createdProd = (await createProdRes.json()) as JsonEnvelope<{
      id: string;
      upgradeSlots: number;
      talics: TalicType[];
      upgrade_slots: number;
      talics_json: string;
    }>;
    assert.equal(createdProd.data.upgradeSlots, 7);
    assert.deepEqual(createdProd.data.talics, chaosTalics);
    assert.equal(createdProd.data.upgrade_slots, 7);
    assert.equal(createdProd.data.talics_json, JSON.stringify(chaosTalics));

    // Verify public catalog exposes upgradeSlots and talics
    const catalogRes = await fetch(`${srv.baseUrl}/public/store/catalog`);
    assert.equal(catalogRes.status, 200);
    const catalogBody = (await catalogRes.json()) as JsonEnvelope<
      Array<{ id: string; itemCode: string; upgradeSlots?: number; talics?: TalicType[] }>
    >;
    const catalogItem = catalogBody.data.find((p) => p.id === createdProd.data.id);
    assert.ok(catalogItem);
    assert.equal(catalogItem.upgradeSlots, 7);
    assert.deepEqual(catalogItem.talics, chaosTalics);

    // Player purchases the upgraded store product
    const orderRes = await fetch(`${srv.baseUrl}/account/store/orders`, {
      method: 'POST',
      headers: player.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'order-ikcm001-chaos7',
      }),
      body: JSON.stringify({
        productId: createdProd.data.id,
        characterSerial: 2001,
        quantity: 1,
      }),
    });
    assert.equal(orderRes.status, 201);

    // 2. Create upgraded Promo Coupon (ikcm001 +7 Favor)
    const createCouponRes = await fetch(`${srv.baseUrl}/administration/coupons`, {
      method: 'POST',
      headers: admin.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'create-coupon-ikcm001-favor7',
      }),
      body: JSON.stringify({
        code: 'CLOAK-FAVOR-7',
        title: 'Infernal Cloak +7 Favor Promo',
        rewardCashPoints: 0,
        rewardPremiumDays: 0,
        rewardItemCode: 'ikcm001',
        rewardItemQuantity: 1,
        rewardUpgradeSlots: 7,
        rewardTalics: favorTalics,
        maxRedemptions: 10,
        confirmationPhrase: 'CONFIRM_COUPON_CREATE',
      }),
    });
    assert.equal(createCouponRes.status, 201);
    const createdCoupon = (await createCouponRes.json()) as JsonEnvelope<{
      id: string;
      code: string;
      rewardUpgradeSlots: number;
      rewardTalics: TalicType[];
    }>;
    assert.equal(createdCoupon.data.rewardUpgradeSlots, 7);
    assert.deepEqual(createdCoupon.data.rewardTalics, favorTalics);

    // Verify admin coupon listing returns rewardUpgradeSlots & rewardTalics
    const listCouponsRes = await fetch(`${srv.baseUrl}/administration/coupons`, {
      headers: admin.headers(),
    });
    assert.equal(listCouponsRes.status, 200);
    const listCouponsBody = (await listCouponsRes.json()) as JsonEnvelope<
      Array<{ code: string; rewardUpgradeSlots?: number; rewardTalics?: TalicType[] }>
    >;
    const listedCoupon = listCouponsBody.data.find((c) => c.code === 'CLOAK-FAVOR-7');
    assert.ok(listedCoupon);
    assert.equal(listedCoupon.rewardUpgradeSlots, 7);
    assert.deepEqual(listedCoupon.rewardTalics, favorTalics);

    // Player redeems the upgraded promo coupon
    const redeemRes = await fetch(`${srv.baseUrl}/account/coupons/redeem`, {
      method: 'POST',
      headers: player.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'redeem-cloak-favor-7',
      }),
      body: JSON.stringify({
        code: 'CLOAK-FAVOR-7',
        characterSerial: 2001,
      }),
    });
    assert.equal(redeemRes.status, 200);

    // Verify both delivered ikcm001 cloaks in character 2001 inventory have exact upgrade bitmasks
    const invRows = srv.ctx.gameDb!
      .prepare(
        `SELECT ItemCode, UpgradeBitmask
         FROM tbl_inven
         WHERE Serial = 2001 AND ItemCode = 'ikcm001'
         ORDER BY SlotIndex ASC`,
      )
      .all() as Array<{ ItemCode: string; UpgradeBitmask: number }>;

    assert.equal(invRows.length, 2);
    assert.equal(invRows[0]!.UpgradeBitmask, 0x73333333);
    assert.equal(invRows[1]!.UpgradeBitmask, 0x75555555);

    // Also verify decoded character inventory endpoint reflects both upgraded cloaks
    const charRes = await fetch(`${srv.baseUrl}/account/characters/2001`, {
      headers: player.headers(),
    });
    assert.equal(charRes.status, 200);
    const charBody = (await charRes.json()) as JsonEnvelope<{
      inventory: Array<{ itemCode: string; upgradeSlots: number; talics: TalicType[] }>;
    }>;
    const deliveredCloaks = charBody.data.inventory.filter((i) => i.itemCode === 'ikcm001');
    assert.equal(deliveredCloaks.length, 2);
    assert.equal(deliveredCloaks[0]!.upgradeSlots, 7);
    assert.deepEqual(deliveredCloaks[0]!.talics, chaosTalics);
    assert.equal(deliveredCloaks[1]!.upgradeSlots, 7);
    assert.deepEqual(deliveredCloaks[1]!.talics, favorTalics);
  } finally {
    await srv.close();
  }
});
