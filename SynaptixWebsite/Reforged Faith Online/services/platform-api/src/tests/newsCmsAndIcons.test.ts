import assert from 'node:assert/strict';
import fs from 'node:fs';
import type { AddressInfo } from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import test from 'node:test';
import {
  CharacterFullDetailsSchema,
  getItemGradeColor,
  ItemCategory,
  ItemSpriteDescriptorSchema,
  NewsArticleSchema,
  TALIC_METADATA,
  TalicType,
  type AuditVerifyResult,
  type CatalogSearchItem,
  type CharacterFullDetails,
  type NewsArticle,
} from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import { loadEnvironment } from '../configuration/environment.js';
import { runPlatformMigrations } from '../database/migrations.js';
import {
  decodeTalicBitmask,
  decodeUnsignedDword,
  encodeTalicBitmask,
  ItemCodeDecoder,
  NO_UPGRADE_BITMASK,
} from '../game-integration/itemCodeDecoder.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';

interface JsonEnvelope<T = unknown, M = Record<string, unknown>> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  meta?: M;
  timestamp: string;
}

interface NewsPaginationMeta {
  total: number;
  page: number;
  limit: number;
  totalPages: number;
  hasMore: boolean;
  categoryCounts: {
    ALL: number;
    ANNOUNCEMENT: number;
    DEV_BLOG: number;
    PATCH_NOTES: number;
    EVENT: number;
  };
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

const TEST_ORIGIN = 'http://localhost:5173';

interface AuthSessionCookies {
  cookie: string;
  csrfToken: string;
  headers: () => Record<string, string>;
  mutatingHeaders: (extra?: Record<string, string>) => Record<string, string>;
}

async function loginAs(
  baseUrl: string,
  username: string,
  password: string,
): Promise<AuthSessionCookies> {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify({ username, password }),
  });
  assert.equal(res.status, 200);
  const body = (await res.json()) as JsonEnvelope<{ csrfToken: string; token?: unknown }>;
  assert.equal(body.success, true);
  assert.equal('token' in body.data, false);
  assert.ok(typeof body.data.csrfToken === 'string' && body.data.csrfToken.length >= 16);
  const setCookie = res.headers.get('set-cookie') ?? '';
  const cookie = setCookie.split(';')[0] ?? '';
  assert.ok(cookie.includes('rfo_session='));
  const csrfToken = body.data.csrfToken;
  return {
    cookie,
    csrfToken,
    headers: () => ({ Cookie: cookie }),
    mutatingHeaders: (extra = {}) => ({
      Cookie: cookie,
      Origin: TEST_ORIGIN,
      'X-CSRF-Token': csrfToken,
      ...extra,
    }),
  };
}

test('ItemCodeDecoder computes exact spriteIcon (col, row), iconSize=64, and multi-sheet category 20 ranges', () => {
  const tempDir = fs.mkdtempSync(path.join(os.tmpdir(), 'rfo-sprite-cat20-'));
  try {
    const sprites = {
      defaultSprite: {
        url: '/assets/item-sprites/unknown_sprite.png',
        columns: 1,
        iconSize: 62,
      },
      sheets: [
        {
          category: 6,
          url: '/assets/item-sprites/item-1-1.png',
          columns: 32,
          iconSize: 32,
        },
        {
          category: 20,
          url: '/assets/item-sprites/item-1-13.png',
          columns: 32,
          iconSize: 62,
          iconIndexRange: { start: 0, end: 1023 },
        },
        {
          category: 20,
          url: '/assets/item-sprites/item-1-38.png',
          columns: 32,
          iconSize: 62,
          iconIndexRange: { start: 1024, end: 2047 },
        },
      ],
    };

    const items = {
      '393221': {
        id: (ItemCategory.WEAPON << 16) | 5,
        code: 'iwswd05',
        name: 'Test Ether Blade',
        category: ItemCategory.WEAPON,
        iconIndex: 35,
        level: 55,
      },
      '1310721': {
        id: (ItemCategory.MAP << 16) | 1,
        code: 'iybooty01',
        name: 'Low-Range Booty',
        category: ItemCategory.MAP,
        iconIndex: 1023,
        level: 1,
      },
      '1310722': {
        id: (ItemCategory.MAP << 16) | 2,
        code: 'iybooty02',
        name: 'High-Range Booty First',
        category: ItemCategory.MAP,
        iconIndex: 1024,
        level: 1,
      },
      '1310723': {
        id: (ItemCategory.MAP << 16) | 3,
        code: 'iybooty03',
        name: 'High-Range Booty Offset',
        category: ItemCategory.MAP,
        iconIndex: 1057,
        level: 1,
      },
    };

    fs.writeFileSync(path.join(tempDir, 'sprites.json'), JSON.stringify(sprites));
    fs.writeFileSync(path.join(tempDir, 'items.json'), JSON.stringify(items));

    const decoder = new ItemCodeDecoder(tempDir);

    // Weapon iconIndex 35 on 32-col sheet -> col = 3, row = 1, normalized iconSize = 64
    const weapon = decoder.resolveItem((ItemCategory.WEAPON << 16) | 5);
    assert.ok(weapon.spriteIcon);
    assert.equal(ItemSpriteDescriptorSchema.safeParse(weapon.spriteIcon).success, true);
    assert.equal(weapon.spriteUrl, '/assets/item-sprites/item-1-1.png');
    assert.equal(weapon.spriteIcon.url, '/assets/item-sprites/item-1-1.png');
    assert.equal(weapon.spriteIcon.columns, 32);
    assert.equal(weapon.spriteIcon.iconSize, 64);
    assert.equal(weapon.spriteIcon.rangeStart, 0);
    assert.equal(weapon.spriteIcon.iconIndex, 35);
    const wLocal = weapon.spriteIcon.iconIndex - weapon.spriteIcon.rangeStart;
    assert.equal(wLocal % weapon.spriteIcon.columns, 3);
    assert.equal(Math.floor(wLocal / weapon.spriteIcon.columns), 1);

    // Category 20 boundary: 1023 -> item-1-13.png (rangeStart=0, col=31, row=31)
    const lowBooty = decoder.resolveItem(undefined, 'iybooty01');
    assert.ok(lowBooty.spriteIcon);
    assert.equal(lowBooty.spriteIcon.url, '/assets/item-sprites/item-1-13.png');
    assert.equal(lowBooty.spriteIcon.rangeStart, 0);
    assert.equal(lowBooty.spriteIcon.iconSize, 64);
    const lowLocal = lowBooty.spriteIcon.iconIndex - lowBooty.spriteIcon.rangeStart;
    assert.equal(lowLocal % lowBooty.spriteIcon.columns, 31);
    assert.equal(Math.floor(lowLocal / lowBooty.spriteIcon.columns), 31);

    // Category 20 boundary: 1024 -> item-1-38.png (rangeStart=1024, col=0, row=0)
    const highFirst = decoder.resolveItem(undefined, 'iybooty02');
    assert.ok(highFirst.spriteIcon);
    assert.equal(highFirst.spriteIcon.url, '/assets/item-sprites/item-1-38.png');
    assert.equal(highFirst.spriteIcon.rangeStart, 1024);
    assert.equal(highFirst.spriteIcon.iconIndex, 1024);
    assert.equal(highFirst.spriteIcon.iconSize, 64);
    assert.equal(highFirst.spriteIcon.iconIndex - highFirst.spriteIcon.rangeStart, 0);

    // Category 20 high sheet offset: 1057 -> localIdx=33 -> col=1, row=1
    const highOffset = decoder.resolveItem(undefined, 'iybooty03');
    assert.ok(highOffset.spriteIcon);
    assert.equal(highOffset.spriteIcon.url, '/assets/item-sprites/item-1-38.png');
    assert.equal(highOffset.spriteIcon.rangeStart, 1024);
    const offsetLocal = highOffset.spriteIcon.iconIndex - highOffset.spriteIcon.rangeStart;
    assert.equal(offsetLocal % highOffset.spriteIcon.columns, 1);
    assert.equal(Math.floor(offsetLocal / highOffset.spriteIcon.columns), 1);

    // Equipment, inventory, trunk, and searchCatalogItems all propagate spriteIcon
    const equipped = decoder.decodeEquipment({
      baseK: [-1, -1, -1, -1, -1, -1, (ItemCategory.WEAPON << 16) | 5, -1],
      baseU: Array(8).fill(NO_UPGRADE_BITMASK),
      generalK: Array(6).fill(-1),
      generalU: Array(6).fill(NO_UPGRADE_BITMASK),
    });
    assert.equal(equipped.length, 1);
    assert.equal(equipped[0]?.spriteIcon?.iconIndex, 35);
    assert.equal(equipped[0]?.spriteIcon?.iconSize, 64);

    const inv = decoder.decodeInventory([
      {
        bagIndex: 0,
        itemCode: 'iybooty03',
        quantity: 10,
        upgradeBitmask: NO_UPGRADE_BITMASK,
        itemSerial: 'S1',
      },
    ]);
    assert.equal(inv[0]?.spriteIcon?.url, '/assets/item-sprites/item-1-38.png');
    assert.equal(inv[0]?.spriteIcon?.rangeStart, 1024);

    const trunk = decoder.decodeTrunk([
      {
        bagIndex: 2,
        itemCode: 'iybooty01',
        quantity: 5,
        upgradeBitmask: NO_UPGRADE_BITMASK,
        itemSerial: 'T1',
      },
    ]);
    assert.equal(trunk[0]?.spriteIcon?.url, '/assets/item-sprites/item-1-13.png');
    assert.equal(trunk[0]?.spriteIcon?.rangeStart, 0);

    const search = decoder.searchCatalogItems('iybooty', 10);
    assert.equal(search.length, 3);
    const searchHigh = search.find((i) => i.code === 'iybooty03');
    assert.equal(searchHigh?.spriteIcon?.url, '/assets/item-sprites/item-1-38.png');
    assert.equal(searchHigh?.spriteIcon?.rangeStart, 1024);
  } finally {
    fs.rmSync(tempDir, { recursive: true, force: true });
  }
});

test('Real 56k catalog searchCatalogItems populates valid spriteIcon across categories including cat 20', () => {
  const env = loadEnvironment({ NODE_ENV: 'test' });
  const decoder = new ItemCodeDecoder(env.CATALOG_DIR);

  const weapons = decoder.searchCatalogItems('iw', 15);
  assert.ok(weapons.length > 0);
  for (const item of weapons) {
    assert.ok(item.spriteIcon, `Expected spriteIcon for ${item.code}`);
    assert.equal(item.spriteIcon.iconSize, 64);
    assert.equal(ItemSpriteDescriptorSchema.safeParse(item.spriteIcon).success, true);
  }

  // Verify real catalog items in category 20 resolve properly to both sheets
  const lowCat20 = decoder.resolveItem(undefined, 'iyyyy01');
  assert.ok(lowCat20.spriteIcon);
  assert.equal(lowCat20.category, 20);
  assert.equal(lowCat20.spriteIcon.url, '/assets/item-sprites/item-1-13.png');
  assert.equal(lowCat20.spriteIcon.rangeStart, 0);
  assert.equal(lowCat20.spriteIcon.iconIndex, 1);
  assert.equal(lowCat20.spriteIcon.iconSize, 64);

  const highCat20 = decoder.resolveItem(undefined, 'iyelf01');
  assert.ok(highCat20.spriteIcon);
  assert.equal(highCat20.category, 20);
  assert.equal(highCat20.spriteIcon.url, '/assets/item-sprites/item-1-38.png');
  assert.equal(highCat20.spriteIcon.rangeStart, 1024);
  assert.equal(highCat20.spriteIcon.iconIndex, 1063);
  assert.equal(highCat20.spriteIcon.iconSize, 64);
  const highLocal = highCat20.spriteIcon.iconIndex - highCat20.spriteIcon.rangeStart;
  assert.equal(highLocal % highCat20.spriteIcon.columns, 7);
  assert.equal(Math.floor(highLocal / highCat20.spriteIcon.columns), 1);

  const bootyResults = decoder.searchCatalogItems('iy', 50);
  const cat20Items = bootyResults.filter((i) => i.category === 20);
  assert.ok(cat20Items.length > 0);
  for (const item of cat20Items) {
    assert.ok(item.spriteIcon);
    assert.equal(item.spriteIcon.iconSize, 64);
    if (item.spriteIcon.iconIndex >= 1024) {
      assert.equal(item.spriteIcon.url, '/assets/item-sprites/item-1-38.png');
      assert.equal(item.spriteIcon.rangeStart, 1024);
    } else {
      assert.equal(item.spriteIcon.url, '/assets/item-sprites/item-1-13.png');
      assert.equal(item.spriteIcon.rangeStart, 0);
    }
  }
});

test('migrations.ts idempotently upgrades legacy news_dispatches table with CMS columns and indexes', () => {
  const db = new DatabaseSync(':memory:');
  try {
    db.exec(`
      CREATE TABLE news_dispatches (
        id TEXT PRIMARY KEY,
        slug TEXT NOT NULL UNIQUE,
        title TEXT NOT NULL,
        category TEXT NOT NULL,
        summary TEXT NOT NULL,
        content_markdown TEXT NOT NULL,
        author_name TEXT NOT NULL,
        published_at TEXT NOT NULL,
        featured INTEGER NOT NULL DEFAULT 0,
        cover_image_url TEXT,
        created_at TEXT NOT NULL
      );
      INSERT INTO news_dispatches (
        id, slug, title, category, summary, content_markdown, author_name,
        published_at, featured, cover_image_url, created_at
      ) VALUES (
        'legacy_1', 'legacy-post', 'Legacy Dispatch', 'ANNOUNCEMENT',
        'Legacy summary text.', 'Legacy markdown content body here.', 'Synaptix',
        '2026-11-01T00:00:00.000Z', 0, NULL, '2026-11-01T00:00:00.000Z'
      );
    `);

    // Run twice to guarantee full idempotency
    runPlatformMigrations(db);
    runPlatformMigrations(db);

    const cols = (db.prepare('PRAGMA table_info(news_dispatches)').all() as Array<{ name: string }>).map(
      (c) => c.name,
    );
    for (const required of ['status', 'pinned', 'tags_json', 'view_count', 'updated_at', 'created_by']) {
      assert.ok(cols.includes(required), `Missing migrated column ${required}`);
    }

    const indexes = (
      db.prepare("SELECT name FROM sqlite_master WHERE type = 'index' AND tbl_name = 'news_dispatches'").all() as Array<{
        name: string;
      }>
    ).map((i) => i.name);
    assert.ok(indexes.includes('idx_news_pub'));
    assert.ok(indexes.includes('idx_news_cat'));

    const legacy = db
      .prepare('SELECT status, pinned, tags_json, view_count FROM news_dispatches WHERE id = ?')
      .get('legacy_1') as { status: string; pinned: number; tags_json: string; view_count: number };
    assert.equal(legacy.status, 'PUBLISHED');
    assert.equal(legacy.pinned, 0);
    assert.equal(legacy.tags_json, '[]');
    assert.equal(legacy.view_count, 0);
  } finally {
    db.close();
  }
});

test('Character details include trunkDalant, trunkGold, trunkSlotCount, bagCount, and spriteIcon', async () => {
  const srv = await startTestServer();
  try {
    const player = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');
    const res = await fetch(`${srv.baseUrl}/account/characters/2001`, {
      headers: player.headers(),
    });
    assert.equal(res.status, 200);
    const json = (await res.json()) as JsonEnvelope<CharacterFullDetails>;
    const parsed = CharacterFullDetailsSchema.safeParse(json.data);
    assert.equal(parsed.success, true);
    assert.equal(typeof json.data.trunkDalant, 'number');
    assert.equal(typeof json.data.trunkGold, 'number');
    assert.equal(json.data.trunkSlotCount, 100);
    assert.equal(json.data.bagCount, 5);

    // Admin catalog items endpoint returns spriteIcon
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', 'StaffEther#2026');
    const catRes = await fetch(`${srv.baseUrl}/administration/catalog/items?q=potion&limit=5`, {
      headers: admin.headers(),
    });
    assert.equal(catRes.status, 200);
    const catJson = (await catRes.json()) as JsonEnvelope<CatalogSearchItem[]>;
    assert.ok(catJson.data.length > 0);
    assert.ok(catJson.data[0]?.spriteIcon);
    assert.equal(catJson.data[0]?.spriteIcon?.iconSize, 64);
  } finally {
    await srv.close();
  }
});

test('News CMS CRUD, RBAC, SHA-256 audit chain, SQL pagination, view_count & relatedArticles', async () => {
  const srv = await startTestServer();
  try {
    const player = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');
    const support = await loginAs(srv.baseUrl, 'support_desk', 'StaffEther#2026');
    const editor = await loginAs(srv.baseUrl, 'editor_ether', 'StaffEther#2026');
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', 'StaffEther#2026');

    // RBAC: player and customer_support denied on /administration/news
    const playerDenied = await fetch(`${srv.baseUrl}/administration/news`, {
      headers: player.headers(),
    });
    assert.equal(playerDenied.status, 403);

    const supportDenied = await fetch(`${srv.baseUrl}/administration/news`, {
      headers: support.headers(),
    });
    assert.equal(supportDenied.status, 403);

    // 1. Create a DRAFT article (content_manager has news:publish)
    const draftRes = await fetch(`${srv.baseUrl}/administration/news`, {
      method: 'POST',
      headers: editor.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        title: 'Upcoming Patch 4.15 Balance Preview',
        category: 'PATCH_NOTES',
        summary: 'Draft preview of upcoming weapon and animus tuning adjustments.',
        contentMarkdown: '## Draft Balance Notes\n\nThis dispatch is still being reviewed by the Synaptix team.',
        status: 'DRAFT',
        pinned: false,
        featured: false,
        tags: ['balance', 'patch-4.15'],
      }),
    });
    assert.equal(draftRes.status, 201);
    const draftJson = (await draftRes.json()) as JsonEnvelope<NewsArticle>;
    assert.equal(NewsArticleSchema.safeParse(draftJson.data).success, true);
    assert.equal(draftJson.data.status, 'DRAFT');
    assert.equal(draftJson.data.slug, 'upcoming-patch-4-15-balance-preview');
    assert.deepEqual(draftJson.data.tags, ['balance', 'patch-4.15']);

    // Draft MUST NOT appear in public list or public detail
    const draftPublicDetail = await fetch(`${srv.baseUrl}/public/news/${draftJson.data.slug}`);
    assert.equal(draftPublicDetail.status, 404);

    // 2. Create a PUBLISHED pinned article with duplicate slug request -> auto-unique slug
    const pub1Res = await fetch(`${srv.baseUrl}/administration/news`, {
      method: 'POST',
      headers: editor.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        title: 'Chip War Championship Season One',
        slug: 'chip-war-season-one',
        category: 'EVENT',
        summary: 'Tri-faction Crag Mine championship schedule and rewards breakdown.',
        contentMarkdown: '## Championship Schedule\n\nAll three empires clash in Crag Mine for double Holystone rewards.',
        status: 'PUBLISHED',
        pinned: true,
        featured: true,
        coverImageUrl: '/assets/media/TRANSPORT01.png',
        tags: ['chip-war', 'event'],
      }),
    });
    assert.equal(pub1Res.status, 201);
    const pub1 = ((await pub1Res.json()) as JsonEnvelope<NewsArticle>).data;
    assert.equal(pub1.slug, 'chip-war-season-one');
    assert.equal(pub1.pinned, true);

    const dupSlugRes = await fetch(`${srv.baseUrl}/administration/news`, {
      method: 'POST',
      headers: editor.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        title: 'Chip War Championship Season One Rules',
        slug: 'chip-war-season-one',
        category: 'EVENT',
        summary: 'Official ruleset and match scoring guidelines for Season One.',
        contentMarkdown: '## Ruleset\n\nFair play rules and archon scoring metrics for the event.',
        status: 'PUBLISHED',
        pinned: false,
        featured: false,
        tags: ['chip-war', 'rules'],
      }),
    });
    assert.equal(dupSlugRes.status, 201);
    const pub2 = ((await dupSlugRes.json()) as JsonEnvelope<NewsArticle>).data;
    assert.equal(pub2.slug, 'chip-war-season-one-2');

    // 3. Create an ARCHIVED article -> hidden from public
    const archRes = await fetch(`${srv.baseUrl}/administration/news`, {
      method: 'POST',
      headers: editor.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        title: 'Archived Alpha Maintenance Notice',
        slug: 'archived-alpha-notice',
        category: 'ANNOUNCEMENT',
        summary: 'Historical maintenance announcement kept only in staff archive.',
        contentMarkdown: '## Completed Maintenance\n\nThis maintenance window has already completed.',
        status: 'ARCHIVED',
      }),
    });
    assert.equal(archRes.status, 201);
    const archived = ((await archRes.json()) as JsonEnvelope<NewsArticle>).data;

    // 4. GET /administration/news sees all statuses & supports filters
    const adminAllRes = await fetch(`${srv.baseUrl}/administration/news`, {
      headers: editor.headers(),
    });
    assert.equal(adminAllRes.status, 200);
    const adminAllJson = (await adminAllRes.json()) as JsonEnvelope<NewsArticle[]>;
    assert.ok(adminAllJson.data.some((a) => a.id === draftJson.data.id));
    assert.ok(adminAllJson.data.some((a) => a.id === archived.id));
    assert.ok(adminAllJson.data.some((a) => a.id === pub1.id));

    const adminDraftsRes = await fetch(`${srv.baseUrl}/administration/news?status=DRAFT`, {
      headers: editor.headers(),
    });
    assert.equal(adminDraftsRes.status, 200);
    const adminDraftsJson = (await adminDraftsRes.json()) as JsonEnvelope<NewsArticle[]>;
    assert.equal(adminDraftsJson.data.length, 1);
    assert.equal(adminDraftsJson.data[0]?.id, draftJson.data.id);

    // 5. Public GET /public/news pagination, pinned-first ordering, and categoryCounts
    const page1Res = await fetch(`${srv.baseUrl}/public/news?page=1&limit=3&sort=newest`);
    assert.equal(page1Res.status, 200);
    const page1Json = (await page1Res.json()) as JsonEnvelope<NewsArticle[], NewsPaginationMeta>;
    assert.equal(page1Json.data.length, 3);
    assert.equal(page1Json.data[0]?.id, pub1.id, 'Pinned published article must be first');
    assert.ok(page1Json.meta);
    assert.equal(page1Json.meta.page, 1);
    assert.equal(page1Json.meta.limit, 3);
    // 6 seeded + 2 newly published = 8 total published (DRAFT & ARCHIVED excluded)
    assert.equal(page1Json.meta.total, 8);
    assert.equal(page1Json.meta.totalPages, 3);
    assert.equal(page1Json.meta.hasMore, true);
    assert.equal(page1Json.meta.categoryCounts.ALL, 8);
    assert.equal(page1Json.meta.categoryCounts.EVENT, 2);
    assert.equal(page1Json.meta.categoryCounts.ANNOUNCEMENT, 2);
    assert.equal(page1Json.meta.categoryCounts.DEV_BLOG, 4);
    assert.equal(page1Json.meta.categoryCounts.PATCH_NOTES, 0);

    // Page 3 has remaining 2 items and hasMore = false
    const page3Res = await fetch(`${srv.baseUrl}/public/news?page=3&limit=3&sort=newest`);
    assert.equal(page3Res.status, 200);
    const page3Json = (await page3Res.json()) as JsonEnvelope<NewsArticle[], NewsPaginationMeta>;
    assert.equal(page3Json.data.length, 2);
    assert.equal(page3Json.meta?.hasMore, false);

    // Category + search filter
    const eventFilterRes = await fetch(
      `${srv.baseUrl}/public/news?category=EVENT&search=ruleset`,
    );
    assert.equal(eventFilterRes.status, 200);
    const eventFilterJson = (await eventFilterRes.json()) as JsonEnvelope<
      NewsArticle[],
      NewsPaginationMeta
    >;
    assert.equal(eventFilterJson.data.length, 1);
    assert.equal(eventFilterJson.data[0]?.id, pub2.id);

    // 6. GET /public/news/:slug increments viewCount and returns relatedArticles
    const slugRes1 = await fetch(`${srv.baseUrl}/public/news/${pub1.slug}`);
    assert.equal(slugRes1.status, 200);
    const slugJson1 = (await slugRes1.json()) as JsonEnvelope<
      NewsArticle,
      { relatedArticles: NewsArticle[] }
    >;
    assert.equal(slugJson1.data.viewCount, 1);
    assert.equal(slugJson1.meta?.relatedArticles.length, 1);
    assert.equal(slugJson1.meta?.relatedArticles[0]?.id, pub2.id);

    const slugRes2 = await fetch(`${srv.baseUrl}/public/news/${pub1.slug}`);
    assert.equal(slugRes2.status, 200);
    const slugJson2 = (await slugRes2.json()) as JsonEnvelope<NewsArticle>;
    assert.equal(slugJson2.data.viewCount, 2);

    // 7. PATCH /administration/news/:id publishes draft & updates title/tags
    const patchRes = await fetch(`${srv.baseUrl}/administration/news/${draftJson.data.id}`, {
      method: 'PATCH',
      headers: editor.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        title: 'Patch 4.15 Balance Notes — Final',
        status: 'PUBLISHED',
        featured: true,
        tags: ['patch-4.15', 'live'],
      }),
    });
    assert.equal(patchRes.status, 200);
    const patched = ((await patchRes.json()) as JsonEnvelope<NewsArticle>).data;
    assert.equal(patched.status, 'PUBLISHED');
    assert.equal(patched.title, 'Patch 4.15 Balance Notes — Final');
    assert.deepEqual(patched.tags, ['patch-4.15', 'live']);

    const nowVisibleRes = await fetch(`${srv.baseUrl}/public/news/${patched.slug}`);
    assert.equal(nowVisibleRes.status, 200);

    // 8. DELETE /administration/news/:id removes article cleanly
    const delRes = await fetch(`${srv.baseUrl}/administration/news/${archived.id}`, {
      method: 'DELETE',
      headers: editor.mutatingHeaders(),
    });
    assert.equal(delRes.status, 200);
    const delJson = (await delRes.json()) as JsonEnvelope<{ id: string; deleted: boolean }>;
    assert.equal(delJson.data.deleted, true);

    const delAgainRes = await fetch(`${srv.baseUrl}/administration/news/${archived.id}`, {
      method: 'DELETE',
      headers: editor.mutatingHeaders(),
    });
    assert.equal(delAgainRes.status, 404);

    // 9. Verify SHA-256 audit log chain includes all News CMS mutations and remains valid
    const verifyRes = await fetch(`${srv.baseUrl}/administration/audit-logs/verify`, {
      headers: admin.headers(),
    });
    assert.equal(verifyRes.status, 200);
    const verifyJson = (await verifyRes.json()) as JsonEnvelope<AuditVerifyResult>;
    assert.equal(verifyJson.data.valid, true);
    assert.equal(verifyJson.data.checkedCount, 6);
    assert.equal(verifyJson.data.brokenAtId, null);
  } finally {
    await srv.close();
  }
});

test('Unsigned DWORD currency, AoP dwLv talic bitmask, and synced EDF custom items decode accurately', () => {
  assert.equal(decodeUnsignedDword(-735993999), 3558973297);
  assert.equal(decodeUnsignedDword(-311312926), 3983654370);
  assert.equal(decodeUnsignedDword(99999999), 99999999);
  assert.equal(decodeUnsignedDword(0), 0);

  assert.deepEqual(decodeTalicBitmask(0x7ffffff0), {
    upgradeSlots: 7,
    talics: [TalicType.KEEN],
  });
  assert.deepEqual(decodeTalicBitmask(0x7fffffff), {
    upgradeSlots: 7,
    talics: [],
  });
  assert.deepEqual(decodeTalicBitmask(0x0fffffff), {
    upgradeSlots: 0,
    talics: [],
  });
  assert.deepEqual(decodeTalicBitmask(-1), {
    upgradeSlots: 0,
    talics: [],
  });
  assert.equal(encodeTalicBitmask(7, [TalicType.KEEN]), 0x7ffffff0);

  const env = loadEnvironment();
  const decoder = new ItemCodeDecoder(env.CATALOG_DIR);

  const upper = decoder.resolveItem((ItemCategory.UPPER_ARMOR << 16) | 7461);
  assert.equal(upper.name, 'Dimensional Armor Cora');
  assert.ok(upper.spriteIcon);
  assert.equal(upper.spriteIcon?.iconSize, 64);

  const weapon = decoder.resolveItem((ItemCategory.WEAPON << 16) | 10426);
  assert.equal(weapon.name, 'Beelzebub Staff [Type D]');
  assert.ok(weapon.spriteIcon);
  assert.equal(weapon.spriteIcon?.url, '/assets/item-sprites/item-1-1.png');

  const cloak = decoder.resolveItem((ItemCategory.CLOAK << 16) | 2038);
  assert.equal(cloak.name, 'Dimensional Wing');
  assert.ok(cloak.spriteIcon);
  assert.equal(cloak.spriteIcon?.url, '/assets/item-sprites/item-1-20.png');

  assert.equal(decoder.resolveClassName('CFT3'), '3rd Class #3');

  // Item grade palette (SynaptixGuard GradeVisuals.cpp 0..11)
  assert.equal(getItemGradeColor(5), '#FFCCFF');
  assert.equal(getItemGradeColor(4), '#0099FF');
  assert.equal(getItemGradeColor(7), '#66FF66');

  // Talic PNG icon URLs (0..13)
  assert.equal(TALIC_METADATA[TalicType.KEEN].iconUrl, '/assets/talics/talic-0.png');
  assert.equal(TALIC_METADATA[TalicType.IGNORANT].iconUrl, '/assets/talics/talic-13.png');

  // Live Ammo 3 (slot 14) + MountSystem (slot 15, Sprite 39) decoding
  const mountEquipped = decoder.decodeEquipment({
    baseK: [],
    baseU: [],
    generalK: [],
    generalU: [],
    supplementK6: (ItemCategory.BULLET << 16) | 0,
    supplementU6: NO_UPGRADE_BITMASK,
    mountK: (ItemCategory.CLOAK << 16) | 2070,
    mountU: 0x7fffffff,
  });
  const ammo3Slot = mountEquipped.find((slot) => slot.slotIndex === 14);
  assert.ok(ammo3Slot, 'Expected Ammo 3 slot 14');
  assert.equal(ammo3Slot.slotName, 'Ammo 3');
  assert.equal(ammo3Slot.itemGrade, 0);

  const mountSlot = mountEquipped.find((slot) => slot.slotIndex === 15);
  assert.ok(mountSlot, 'Expected Mount slot 15');
  assert.equal(mountSlot.slotName, 'Mount');
  assert.equal(mountSlot.itemName, 'Manta');
  assert.equal(mountSlot.upgradeSlots, 7);
  assert.equal(mountSlot.spriteIcon?.url, '/assets/item-sprites/item-1-39.png');
  assert.equal(mountSlot.spriteIcon?.iconIndex, 18);
  assert.equal(mountSlot.spriteIcon?.columns, 32);
});
