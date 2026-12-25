import type { DatabaseSync } from 'node:sqlite';
import { ItemCategory, RaceCode, TalicType } from '@reforged-faith/shared-contracts';
import { encodeTalicBitmask, NO_UPGRADE_BITMASK } from '../game-integration/itemCodeDecoder.js';
import { hashPasswordSync } from './passwordHashing.js';

const MIN_SEED_PASSWORD_LENGTH = 8;

function requireSeedPassword(...passwords: string[]): void {
  if (passwords.some((password) => password.length < MIN_SEED_PASSWORD_LENGTH)) {
    throw new Error(
      'SEED_DEV_DATA=true requires SEED_DEV_STAFF_PASSWORD and SEED_DEV_PLAYER_PASSWORD (min 8 chars).',
    );
  }
}

export function upsertAuthenticVer1News(platformDb: DatabaseSync): void {
  const now = new Date().toISOString();
  const upsertNews = platformDb.prepare(`
    INSERT INTO news_dispatches (
      id, slug, title, category, summary, content_markdown, author_name,
      published_at, featured, cover_image_url, created_at
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    ON CONFLICT(slug) DO UPDATE SET
      title = excluded.title,
      category = excluded.category,
      summary = excluded.summary,
      content_markdown = excluded.content_markdown,
      author_name = excluded.author_name,
      featured = excluded.featured,
      cover_image_url = excluded.cover_image_url
  `);

  const dispatches: Array<{
    id: string;
    slug: string;
    title: string;
    category: string;
    summary: string;
    contentMarkdown: string;
    authorName: string;
    publishedAt: string;
    featured: number;
    coverImageUrl: string;
  }> = [
    {
      id: 'news_ver1_06',
      slug: 'ether-of-heaven',
      title: 'Ether of Heaven, seen again',
      category: 'Development',
      summary:
        'A closer look at the fortress, its frozen approaches, and the view from the summoning platform.',
      contentMarkdown: [
        '## A familiar horizon',
        'The silhouette of Ether carries its own history. For this website experience, the original fortress provides the ground beneath the Grazier and her Animus. Its transit rings, distant structures, and deep approaches frame a place that many players will remember.',
        '## At the edge of the stratosphere',
        'The presentation brings that environment into an arctic atmosphere: drifting snow, distance fog, and cold light soften the map without losing its shape. The two camera views let you move between the summoning platform and the scale of the fortress above Novus.',
        '## The work continues',
        'This sample development dispatch shows how a weekly article will be presented. Release dates and live game updates will be published separately once confirmed.',
      ].join('\n\n'),
      authorName: 'Reforged Faith Online Team',
      publishedAt: '2026-11-26T00:06:00.000Z',
      featured: 1,
      coverImageUrl: '/assets/media/ether-panorama.png',
    },
    {
      id: 'news_ver1_05',
      slug: 'grade-ani-covenant',
      title: 'Four Animus. One covenant.',
      category: 'Development',
      summary:
        'Paimon, Hecate, Inanna, and Isis in their Grade Ani forms, with their own scale and visual signatures.',
      contentMarkdown: [
        '## Faith given form',
        'An Animus should be recognizable before its name appears. Paimon occupies the scene as its largest guardian; Inanna keeps a smaller, more delicate presence. Hecate and Isis complete the covenant with their own silhouettes.',
        '## Keeping the source in view',
        'The website uses the supplied character data for the level 81 archive and relative scale. The Grade Ani presentation draws on the original client effect resources, adapted for the browser.',
        '## Beside the Grazier',
        'Switching spirits keeps the focus on the bond between summoner and Animus. Use the archive in Ether to examine each spirit. This article is an editorial preview, not a balance announcement.',
      ].join('\n\n'),
      authorName: 'Reforged Faith Online Team',
      publishedAt: '2026-11-25T00:05:00.000Z',
      featured: 1,
      coverImageUrl: '/assets/media/paimon-covenant.png',
    },
    {
      id: 'news_ver1_04',
      slug: 'inheritance-of-novus',
      title: 'The inheritance of Novus',
      category: 'Lore',
      summary:
        'On the frozen heights of Ether, a Grazier and her loyal Animus refuse to let a world disappear.',
      contentMarkdown: [
        '## When the signals faded',
        'For a time, the battlefields of Novus seemed to have fallen silent for the last time. Above them, Ether endured, carrying the memory of a world that had once been alive with conflict and companionship.',
        '## Those who remained',
        'A Cora Grazier began searching for a way to preserve that inheritance. The spirits she had cared for remained beside her: Paimon, Hecate, Inanna, and Isis. Their covenant with Decem became the heart of her work.',
        '## A name for the next chapter',
        'Through the ritual of inheritance, the legacy was carried forward. Reforged Faith Online begins with that act of faith. Read the complete origin story in About the Game.',
      ].join('\n\n'),
      authorName: 'Reforged Faith Online Team',
      publishedAt: '2026-11-24T00:04:00.000Z',
      featured: 0,
      coverImageUrl: '/assets/media/isis-covenant.png',
    },
    {
      id: 'news_ver1_03',
      slug: 'through-the-blizzard',
      title: 'Through the Ether blizzard',
      category: 'Development',
      summary:
        'Cold light, restrained snowfall, and a clearer view of the world beneath the interface.',
      contentMarkdown: [
        '## A single atmosphere',
        'Ether is presented under one stratospheric blizzard. The light, frost, and distant haze belong to the same cold environment, keeping the fortress at the center of the experience.',
        '## Room for the world',
        'The interface leaves space for the scene. A transparent masthead and a full-screen canvas keep the horizon visible while the archive and camera controls remain close at hand.',
        '## An ongoing study',
        'This sample dispatch is a place for future notes about the visual experience. It does not announce weather systems or features for the game client.',
      ].join('\n\n'),
      authorName: 'Reforged Faith Online Team',
      publishedAt: '2026-11-23T00:03:00.000Z',
      featured: 0,
      coverImageUrl: '/assets/media/ether-panorama.png',
    },
    {
      id: 'news_ver1_02',
      slug: 'store-first-look',
      title: 'A first look at the Web Store',
      category: 'Announcements',
      summary:
        'A focused storefront for Reforged Faith Cash Coin and Premium access.',
      contentMarkdown: [
        '## Two essentials',
        'The planned catalog is focused on Reforged Faith Cash Coin, abbreviated CC, and Premium in 1-day, 7-day, and 30-day durations.',
        '## Review before continuing',
        'The store template lets visitors compare selections and review an order summary before signing in. CC denominations are illustrative until the final package list is confirmed.',
        '## Before sales open',
        'Prices, Premium benefits, payment methods, and delivery details are awaiting confirmation. No purchase is available in this preview. This sample announcement demonstrates the format for a future store notice.',
      ].join('\n\n'),
      authorName: 'Reforged Faith Online Team',
      publishedAt: '2026-11-22T00:02:00.000Z',
      featured: 0,
      coverImageUrl: '/assets/media/inanna-covenant.png',
    },
    {
      id: 'news_ver1_01',
      slug: 'weekly-dispatches',
      title: 'Dispatches from Synaptix Lab',
      category: 'Announcements',
      summary:
        'A home for weekly development notes, announcements, and stories from Novus.',
      contentMarkdown: [
        '## A place to follow the work',
        'The News archive is designed for a new edition each week. Development notes, announcements, events, and lore can each be explored through their own category.',
        '## Find a particular story',
        'Search by title or topic, switch categories, or sort the archive by edition. Each article has its own address so it can be revisited or shared.',
        '## An honest preview',
        'The articles currently shown are sample editorial content for reviewing this design. They are not dated release announcements or a live service schedule. Confirmed news will replace these samples.',
      ].join('\n\n'),
      authorName: 'Reforged Faith Online Team',
      publishedAt: '2026-11-21T00:01:00.000Z',
      featured: 0,
      coverImageUrl: '/assets/media/ether-panorama.png',
    },
  ];

  for (const item of dispatches) {
    upsertNews.run(
      item.id,
      item.slug,
      item.title,
      item.category,
      item.summary,
      item.contentMarkdown,
      item.authorName,
      item.publishedAt,
      item.featured,
      item.coverImageUrl,
      now,
    );
  }
}

export function ensureDevelopmentPlatformStaffAndCatalog(
  platformDb: DatabaseSync,
  staffPassword: string,
): void {
  requireSeedPassword(staffPassword);
  upsertAuthenticVer1News(platformDb);

  const now = new Date().toISOString();
  const thirtyDaysLater = new Date(Date.now() + 30 * 24 * 60 * 60 * 1000).toISOString();
  const ninetyDaysLater = new Date(Date.now() + 90 * 24 * 60 * 60 * 1000).toISOString();
  const staffPassHash = hashPasswordSync(staffPassword);

  const staffAccounts: Array<{
    id: string;
    username: string;
    email: string;
    serial: number;
    role: string;
  }> = [
    {
      id: 'usr_admin_synaptix',
      username: 'admin_synaptix',
      email: 'admin@reforgedfaith.id',
      serial: 9001,
      role: 'administrator',
    },
    {
      id: 'usr_dev_synaptix',
      username: 'dev_synaptix',
      email: 'dev@reforgedfaith.id',
      serial: 9002,
      role: 'developer',
    },
    {
      id: 'usr_gm_novus',
      username: 'gm_novus',
      email: 'gm@reforgedfaith.id',
      serial: 9003,
      role: 'game_master',
    },
    {
      id: 'usr_support_desk',
      username: 'support_desk',
      email: 'support@reforgedfaith.id',
      serial: 9004,
      role: 'customer_support',
    },
    {
      id: 'usr_editor_ether',
      username: 'editor_ether',
      email: 'editor@reforgedfaith.id',
      serial: 9005,
      role: 'content_manager',
    },
  ];

  const insertStaffUser = platformDb.prepare(`
    INSERT OR IGNORE INTO platform_users (
      id, username, email, password_hash, account_serial, cash_points, vote_points,
      premium_active_until, account_status, ban_reason, discord_id, last_login_at,
      created_at, updated_at
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'ACTIVE', NULL, ?, ?, ?, ?)
  `);
  const insertRole = platformDb.prepare(`
    INSERT OR IGNORE INTO staff_role_assignments (account_id, role, assigned_by, assigned_at)
    VALUES (?, ?, 'system_seed', ?)
  `);

  for (const staff of staffAccounts) {
    insertStaffUser.run(
      staff.id,
      staff.username,
      staff.email,
      staffPassHash,
      staff.serial,
      50000,
      1000,
      thirtyDaysLater,
      `${staff.username}#staff`,
      now,
      now,
      now,
    );
    const actualUser = platformDb
      .prepare('SELECT id FROM platform_users WHERE username = ?')
      .get(staff.username) as { id: string } | undefined;
    if (actualUser) {
      insertRole.run(actualUser.id, staff.role, now);
    }
  }

  const insertProduct = platformDb.prepare(`
    INSERT INTO store_products (
      id, item_code, name, description, category, price_cash_points, stack_quantity,
      sprite_url, featured, race_restriction, active, product_kind, duration_days,
      cash_grant_amount, created_at
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?, ?, ?, ?)
    ON CONFLICT(id) DO UPDATE SET
      item_code = excluded.item_code,
      name = excluded.name,
      description = excluded.description,
      category = excluded.category,
      price_cash_points = excluded.price_cash_points,
      stack_quantity = excluded.stack_quantity,
      featured = excluded.featured,
      active = 1,
      product_kind = excluded.product_kind
  `);

  platformDb
    .prepare("UPDATE store_products SET active = 0 WHERE id = 'prod_potion_bundle'")
    .run();

  const products = [
    ['prod_cc_1000', 'cc_pack_1000', '1,000 Cash Coins', 'Standard Ether Supply Bundle (+1,000 CC).', ItemCategory.COUPON, 100, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'CASH_PACK', null, 1000],
    ['prod_cc_2500', 'cc_pack_2500', '2,500 Cash Coins', 'Vanguard Supply Bundle (+2,500 CC).', ItemCategory.COUPON, 250, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'CASH_PACK', null, 2500],
    ['prod_cc_5000', 'cc_pack_5000', '5,000 Cash Coins', 'Archon Treasury Bundle (+5,000 CC).', ItemCategory.COUPON, 500, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'CASH_PACK', null, 5000],
    ['prod_cc_10000', 'cc_pack_10000', '10,000 Cash Coins', 'Sovereign Warchest (+10,000 CC).', ItemCategory.COUPON, 1000, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'CASH_PACK', null, 10000],
    ['prod_prem_1d', 'prem_service_1d', '1-Day Premium Service', '24-hour +50% EXP, Drop, and Animus blessing.', ItemCategory.TICKET, 250, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'PREMIUM', 1, null],
    ['prod_prem_7d', 'prem_service_7d', '7-Day Premium Service', '7-day +50% EXP, Drop, and Animus blessing.', ItemCategory.TICKET, 1400, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'PREMIUM', 7, null],
    ['prod_prem_30d', 'prem_service_30d', '30-Day Premium Service', '30-day +50% EXP, Drop, and Animus blessing.', ItemCategory.TICKET, 4500, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'PREMIUM', 30, null],
    ['prod_skin_ether_cloak', 'sk_ether_clk', 'Ether Seraphim Cloak Skin', 'Cosmetic stratospheric cloak appearance. Pure visual prestige (Zero stats).', ItemCategory.CLOAK, 1200, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'ITEM', null, null],
    ['prod_skin_frost_blade', 'sk_frost_wpn', 'Stratosphere Frost Weapon Skin', 'Arctic steel weapon glamour overlay. Pure cosmetic appearance (Zero stats).', ItemCategory.WEAPON, 1500, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'ITEM', null, null],
    ['prod_skin_covenant_armor', 'sk_cov_arm', 'Covenant Guard Armor Skin', 'Ceremonial Novus armor skin set. Pure cosmetic appearance (Zero stats).', ItemCategory.UPPER_ARMOR, 2200, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'ITEM', null, null],
    ['prod_skin_arctic_coat', 'sk_arctic_coat', 'Arctic Chrome Warframe Coating', 'Brushed frost-gold metallic coating for racial warframes. Pure cosmetic (Zero stats).', ItemCategory.BOX, 1800, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'ITEM', null, null],
  ] as const;

  for (const p of products) {
    insertProduct.run(...p, now);
  }

  const insertCoupon = platformDb.prepare(`
    INSERT OR IGNORE INTO coupons (
      id, code, title, description, reward_cash_points, reward_item_code,
      reward_item_quantity, reward_premium_days, max_redemptions, redemption_count,
      expires_at, active, created_at
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 0, ?, 1, ?)
  `);

  insertCoupon.run(
    'cpn_welcome_2026',
    'ETHER-WELCOME-2026',
    'Ether of Heaven Welcome Gift',
    'Grants 1,000 Cash Points and 10 Keen Talics to your selected character.',
    1000,
    'tlkeen01',
    10,
    0,
    5000,
    ninetyDaysLater,
    now,
  );
  insertCoupon.run(
    'cpn_booster_7d',
    'NOVUS-BOOSTER-7D',
    'Novus 7-Day Booster',
    'Grants 7 days of Premium Service and 500 Cash Points.',
    500,
    null,
    1,
    7,
    5000,
    ninetyDaysLater,
    now,
  );
  insertCoupon.run(
    'cpn_launch',
    'SYNAPTIX-LAUNCH',
    'Synaptix 64-Bit Launch Crate',
    'Grants 1,500 Cash Points and 25 HP Restoration Potions.',
    1500,
    'ipcs01',
    25,
    0,
    5000,
    ninetyDaysLater,
    now,
  );
}

export function seedDevelopmentDataIfEmpty(
  platformDb: DatabaseSync,
  gameDb: DatabaseSync,
  passwords: { staff: string; player: string },
): void {
  upsertAuthenticVer1News(platformDb);

  const userCountRow = platformDb
    .prepare('SELECT COUNT(*) AS cnt FROM platform_users')
    .get() as { cnt: number };

  if (userCountRow.cnt > 0) {
    return;
  }

  requireSeedPassword(passwords.staff, passwords.player);

  const now = new Date().toISOString();
  const thirtyDaysLater = new Date(Date.now() + 30 * 24 * 60 * 60 * 1000).toISOString();
  const ninetyDaysLater = new Date(Date.now() + 90 * 24 * 60 * 60 * 1000).toISOString();

  const playerPassHash = hashPasswordSync(passwords.player);
  const staffPassHash = hashPasswordSync(passwords.staff);

  // 1. Platform Users (Player + 5 Staff Roles)
  const insertUser = platformDb.prepare(`
    INSERT INTO platform_users (
      id, username, email, password_hash, account_serial, cash_points, vote_points,
      premium_active_until, account_status, ban_reason, discord_id, last_login_at,
      created_at, updated_at
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'ACTIVE', NULL, ?, ?, ?, ?)
  `);

  insertUser.run(
    'usr_vanguard01',
    'vanguard01',
    'vanguard01@reforgedfaith.id',
    playerPassHash,
    1001,
    12500,
    450,
    thirtyDaysLater,
    'vanguard01#2026',
    now,
    now,
    now,
  );

  const staffAccounts: Array<{
    id: string;
    username: string;
    email: string;
    serial: number;
    role: string;
  }> = [
    {
      id: 'usr_admin_synaptix',
      username: 'admin_synaptix',
      email: 'admin@reforgedfaith.id',
      serial: 9001,
      role: 'administrator',
    },
    {
      id: 'usr_dev_synaptix',
      username: 'dev_synaptix',
      email: 'dev@reforgedfaith.id',
      serial: 9002,
      role: 'developer',
    },
    {
      id: 'usr_gm_novus',
      username: 'gm_novus',
      email: 'gm@reforgedfaith.id',
      serial: 9003,
      role: 'game_master',
    },
    {
      id: 'usr_support_desk',
      username: 'support_desk',
      email: 'support@reforgedfaith.id',
      serial: 9004,
      role: 'customer_support',
    },
    {
      id: 'usr_editor_ether',
      username: 'editor_ether',
      email: 'editor@reforgedfaith.id',
      serial: 9005,
      role: 'content_manager',
    },
  ];

  const insertRole = platformDb.prepare(`
    INSERT INTO staff_role_assignments (account_id, role, assigned_by, assigned_at)
    VALUES (?, ?, 'system_seed', ?)
  `);

  for (const staff of staffAccounts) {
    insertUser.run(
      staff.id,
      staff.username,
      staff.email,
      staffPassHash,
      staff.serial,
      50000,
      1000,
      thirtyDaysLater,
      `${staff.username}#staff`,
      now,
      now,
      now,
    );
    insertRole.run(staff.id, staff.role, now);
  }

  // 2. Sandbox Game Account & 5 Archetype Characters
  const insertGameAccount = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_rfaccount (serial, id, Email, accounttype, Cash, DTEndPrem, ban_status)
    VALUES (?, ?, ?, 1, ?, ?, 'ACTIVE')
  `);
  insertGameAccount.run(
    1001,
    'vanguard01',
    'vanguard01@reforgedfaith.id',
    12500,
    thirtyDaysLater,
  );

  for (const staff of staffAccounts) {
    insertGameAccount.run(staff.serial, staff.username, staff.email, 50000, thirtyDaysLater);
  }

  const plus7Keen = encodeTalicBitmask(7, Array(7).fill(TalicType.KEEN));
  const plus7Favor = encodeTalicBitmask(7, Array(7).fill(TalicType.FAVOR));
  const plus6Mercy = encodeTalicBitmask(6, Array(6).fill(TalicType.MERCY));
  const plus5Grace = encodeTalicBitmask(5, Array(5).fill(TalicType.GRACE));
  const plus4Favor = encodeTalicBitmask(4, Array(4).fill(TalicType.FAVOR));

  const insertBase = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_base (
      Serial, AccountSerial, Name, Race, Class, Lv, Dalant, Gold, LastConnTime, TotalPlayMin, Map, Online,
      EK0, EU0, EK1, EU1, EK2, EU2, EK3, EU3, EK4, EU4, EK5, EU5, EK6, EU6, EK7, EU7
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
  `);

  const insertGeneral = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_general (
      Serial, PvPPoint, CptPoint, KillCnt, DeathCnt, GuildSerial, GuildName, ExpPercent,
      EK0, EU0, EK1, EU1, EK2, EU2, EK3, EU3, EK4, EU4, EK5, EU5
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
  `);

  const insertSupplement = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_supplement (Serial, EK6, EU6)
    VALUES (?, ?, ?)
  `);

  // Character 1: Aurelia (CORFEMALE, CFT3 Grazier, Lv 65, +7 Relic Staff & Dimensional Gear)
  insertBase.run(
    2001, 1001, 'Aurelia', RaceCode.CORFEMALE, 'CFT3', 65, 18500000, 42000, now, 18420, 4, 1,
    101, plus7Favor, 102, plus7Favor, 103, plus6Mercy, 104, plus5Grace,
    105, plus7Favor, 106, plus5Grace, 107, plus7Keen, 108, NO_UPGRADE_BITMASK,
  );
  insertGeneral.run(
    2001, 48250, 129400, 412, 38, 3001, 'Ether Covenant', 84.6,
    201, NO_UPGRADE_BITMASK, 202, NO_UPGRADE_BITMASK, 203, NO_UPGRADE_BITMASK,
    204, NO_UPGRADE_BITMASK, 205, NO_UPGRADE_BITMASK, 206, NO_UPGRADE_BITMASK,
  );
  insertSupplement.run(2001, 301, plus5Grace);

  // Character 2: Kaelen (CORMALE, CWS3 Templar, Lv 62)
  insertBase.run(
    2002, 1001, 'Kaelen', RaceCode.CORMALE, 'CWS3', 62, 6200000, 14500, now, 9120, 1, 0,
    111, plus5Grace, 112, plus5Grace, 113, plus4Favor, 114, plus4Favor,
    115, plus5Grace, 116, plus5Grace, 117, plus6Mercy, 118, NO_UPGRADE_BITMASK,
  );
  insertGeneral.run(
    2002, 19400, 62100, 175, 44, 3001, 'Ether Covenant', 41.2,
    201, NO_UPGRADE_BITMASK, 202, NO_UPGRADE_BITMASK, 203, NO_UPGRADE_BITMASK,
    204, NO_UPGRADE_BITMASK, -1, NO_UPGRADE_BITMASK, -1, NO_UPGRADE_BITMASK,
  );
  insertSupplement.run(2002, 301, NO_UPGRADE_BITMASK);

  // Character 3: Valerius (BELMALE, BWS1 Berserker, Lv 65)
  insertBase.run(
    2003, 1001, 'Valerius', RaceCode.BELMALE, 'BWS1', 65, 11400000, 29000, now, 14200, 0, 0,
    121, plus6Mercy, 122, plus6Mercy, 123, plus5Grace, 124, plus5Grace,
    125, plus6Mercy, 126, plus5Grace, 127, plus7Keen, 128, NO_UPGRADE_BITMASK,
  );
  insertGeneral.run(
    2003, 39100, 98500, 329, 51, 3002, 'Bellato Vanguard', 91.0,
    201, NO_UPGRADE_BITMASK, 202, NO_UPGRADE_BITMASK, 203, NO_UPGRADE_BITMASK,
    204, NO_UPGRADE_BITMASK, -1, NO_UPGRADE_BITMASK, -1, NO_UPGRADE_BITMASK,
  );
  insertSupplement.run(2003, 301, NO_UPGRADE_BITMASK);

  // Character 4: Lyra (BELFEMALE, BRS2 Infiltrator, Lv 63)
  insertBase.run(
    2004, 1001, 'Lyra', RaceCode.BELFEMALE, 'BRS2', 63, 7300000, 18200, now, 7650, 2, 0,
    131, plus5Grace, 132, plus5Grace, 133, plus5Grace, 134, plus5Grace,
    135, plus5Grace, -1, NO_UPGRADE_BITMASK, 137, plus6Mercy, 138, NO_UPGRADE_BITMASK,
  );
  insertGeneral.run(
    2004, 27800, 71200, 244, 29, 3002, 'Bellato Vanguard', 63.8,
    201, NO_UPGRADE_BITMASK, 202, NO_UPGRADE_BITMASK, 203, NO_UPGRADE_BITMASK,
    204, NO_UPGRADE_BITMASK, 205, NO_UPGRADE_BITMASK, -1, NO_UPGRADE_BITMASK,
  );
  insertSupplement.run(2004, 301, NO_UPGRADE_BITMASK);

  // Character 5: UnitX99 (ACCRETIA, ASS2 Annihilator, Lv 65, +7 Launcher)
  insertBase.run(
    2005, 1001, 'UnitX99', RaceCode.ACCRETIA, 'ASS2', 65, 22900000, 51000, now, 16500, 3, 0,
    141, plus7Favor, 142, plus7Favor, 143, plus6Mercy, 144, plus5Grace,
    145, plus7Favor, -1, NO_UPGRADE_BITMASK, 147, plus7Keen, 148, NO_UPGRADE_BITMASK,
  );
  insertGeneral.run(
    2005, 52100, 141000, 488, 31, 3003, 'Accretian Legion', 96.4,
    201, NO_UPGRADE_BITMASK, 202, NO_UPGRADE_BITMASK, 203, NO_UPGRADE_BITMASK,
    204, NO_UPGRADE_BITMASK, 205, NO_UPGRADE_BITMASK, 206, NO_UPGRADE_BITMASK,
  );
  insertSupplement.run(2005, 301, plus5Grace);

  // 5-bag inventory items for each character
  const insertInven = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_inven (Serial, SlotIndex, ItemK, ItemCode, Quantity, UpgradeBitmask, ItemSerial)
    VALUES (?, ?, ?, ?, ?, ?, ?)
  `);

  const charSerials = [2001, 2002, 2003, 2004, 2005];
  for (const charSerial of charSerials) {
    insertInven.run(charSerial, 0, -1, 'ipcs01', 99, NO_UPGRADE_BITMASK, `INV-${charSerial}-0`);
    insertInven.run(charSerial, 1, -1, 'ipfp01', 99, NO_UPGRADE_BITMASK, `INV-${charSerial}-1`);
    insertInven.run(charSerial, 2, -1, 'tlkeen01', 15, NO_UPGRADE_BITMASK, `INV-${charSerial}-2`);
    insertInven.run(charSerial, 3, -1, 'tlfavor01', 12, NO_UPGRADE_BITMASK, `INV-${charSerial}-3`);
    insertInven.run(charSerial, 4, -1, 'relic_shard_01', 5, plus4Favor, `INV-${charSerial}-4`);
  }

  // Account Trunk items for AccountSerial 1001
  const insertTrunk = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_AccountTrunk (AccountSerial, SlotIndex, ItemK, ItemCode, Quantity, UpgradeBitmask, ItemSerial)
    VALUES (?, ?, ?, ?, ?, ?, ?)
  `);
  insertTrunk.run(1001, 0, -1, 'dimensional_core_01', 10, NO_UPGRADE_BITMASK, 'TRK-1001-0');
  insertTrunk.run(1001, 1, -1, 'relic_staff_ether', 1, plus7Keen, 'TRK-1001-1');
  insertTrunk.run(1001, 2, -1, 'keen_talic_pack', 25, NO_UPGRADE_BITMASK, 'TRK-1001-2');
  insertTrunk.run(1001, 3, -1, 'favor_talic_pack', 25, NO_UPGRADE_BITMASK, 'TRK-1001-3');
  insertTrunk.run(1001, 4, -1, 'premium_ether_box', 3, NO_UPGRADE_BITMASK, 'TRK-1001-4');

  // Guilds & Patriarchs
  const insertGuild = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_Guild (Serial, id, Grade, MasterSerial, Race, MemberCount, GuildPoints)
    VALUES (?, ?, ?, ?, ?, ?, ?)
  `);
  insertGuild.run(3001, 'Ether Covenant', 5, 2001, RaceCode.CORFEMALE, 48, 284500);
  insertGuild.run(3002, 'Bellato Vanguard', 5, 2003, RaceCode.BELMALE, 44, 261200);
  insertGuild.run(3003, 'Accretian Legion', 5, 2005, RaceCode.ACCRETIA, 52, 295800);

  const insertPatriarch = gameDb.prepare(`
    INSERT OR IGNORE INTO tbl_Patriarch (Race, CharacterSerial, CharacterName, Title, TermEndAt)
    VALUES (?, ?, ?, ?, ?)
  `);
  insertPatriarch.run(RaceCode.BELMALE, 2003, 'Valerius', 'Bellato Union Archon', thirtyDaysLater);
  insertPatriarch.run(RaceCode.CORFEMALE, 2001, 'Aurelia', 'Holy Alliance Archon', thirtyDaysLater);
  insertPatriarch.run(RaceCode.ACCRETIA, 2005, 'UnitX99', 'Accretia Empire Archon', thirtyDaysLater);

  // 3. Store Products (Cash Coin Packages + Premium 1D/7D/30D + Cosmetic Skins)
  const insertProduct = platformDb.prepare(`
    INSERT INTO store_products (
      id, item_code, name, description, category, price_cash_points, stack_quantity,
      sprite_url, featured, race_restriction, active, product_kind, duration_days,
      cash_grant_amount, created_at
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?, ?, ?, ?)
  `);

  const products = [
    ['prod_cc_1000', 'cc_pack_1000', '1,000 Cash Coins', 'Standard Ether Supply Bundle (+1,000 CC).', ItemCategory.COUPON, 100, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'CASH_PACK', null, 1000],
    ['prod_cc_2500', 'cc_pack_2500', '2,500 Cash Coins', 'Vanguard Supply Bundle (+2,500 CC).', ItemCategory.COUPON, 250, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'CASH_PACK', null, 2500],
    ['prod_cc_5000', 'cc_pack_5000', '5,000 Cash Coins', 'Archon Treasury Bundle (+5,000 CC).', ItemCategory.COUPON, 500, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'CASH_PACK', null, 5000],
    ['prod_cc_10000', 'cc_pack_10000', '10,000 Cash Coins', 'Sovereign Warchest (+10,000 CC).', ItemCategory.COUPON, 1000, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'CASH_PACK', null, 10000],
    ['prod_prem_1d', 'prem_service_1d', '1-Day Premium Service', '24-hour +50% EXP, Drop, and Animus blessing.', ItemCategory.TICKET, 250, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'PREMIUM', 1, null],
    ['prod_prem_7d', 'prem_service_7d', '7-Day Premium Service', '7-day +50% EXP, Drop, and Animus blessing.', ItemCategory.TICKET, 1400, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'PREMIUM', 7, null],
    ['prod_prem_30d', 'prem_service_30d', '30-Day Premium Service', '30-day +50% EXP, Drop, and Animus blessing.', ItemCategory.TICKET, 4500, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'PREMIUM', 30, null],
    ['prod_skin_ether_cloak', 'sk_ether_clk', 'Ether Seraphim Cloak Skin', 'Cosmetic stratospheric cloak appearance. Pure visual prestige (Zero stats).', ItemCategory.CLOAK, 1200, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'ITEM', null, null],
    ['prod_skin_frost_blade', 'sk_frost_wpn', 'Stratosphere Frost Weapon Skin', 'Arctic steel weapon glamour overlay. Pure cosmetic appearance (Zero stats).', ItemCategory.WEAPON, 1500, 1, '/assets/item-sprites/unknown_sprite.png', 1, null, 'ITEM', null, null],
    ['prod_skin_covenant_armor', 'sk_cov_arm', 'Covenant Guard Armor Skin', 'Ceremonial Novus armor skin set. Pure cosmetic appearance (Zero stats).', ItemCategory.UPPER_ARMOR, 2200, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'ITEM', null, null],
    ['prod_skin_arctic_coat', 'sk_arctic_coat', 'Arctic Chrome Warframe Coating', 'Brushed frost-gold metallic coating for racial warframes. Pure cosmetic (Zero stats).', ItemCategory.BOX, 1800, 1, '/assets/item-sprites/unknown_sprite.png', 0, null, 'ITEM', null, null],
  ] as const;

  for (const p of products) {
    insertProduct.run(...p, now);
  }

  // 4. Sample Coupons
  const insertCoupon = platformDb.prepare(`
    INSERT INTO coupons (
      id, code, title, description, reward_cash_points, reward_item_code,
      reward_item_quantity, reward_premium_days, max_redemptions, redemption_count,
      expires_at, active, created_at
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 0, ?, 1, ?)
  `);

  insertCoupon.run(
    'cpn_welcome_2026',
    'ETHER-WELCOME-2026',
    'Ether of Heaven Welcome Gift',
    'Grants 1,000 Cash Points and 10 Keen Talics to your selected character.',
    1000,
    'tlkeen01',
    10,
    0,
    5000,
    ninetyDaysLater,
    now,
  );
  insertCoupon.run(
    'cpn_booster_7d',
    'NOVUS-BOOSTER-7D',
    'Novus 7-Day Booster',
    'Grants 7 days of Premium Service and 500 Cash Points.',
    500,
    null,
    1,
    7,
    5000,
    ninetyDaysLater,
    now,
  );
  insertCoupon.run(
    'cpn_launch',
    'SYNAPTIX-LAUNCH',
    'Synaptix 64-Bit Launch Crate',
    'Grants 1,500 Cash Points and 25 HP Restoration Potions.',
    1500,
    'ipcs01',
    25,
    0,
    5000,
    ninetyDaysLater,
    now,
  );

  // 5. Authentic Ver 1 News Dispatches are upserted above via upsertAuthenticVer1News()

  // 6. Support Tickets & Notifications for vanguard01
  platformDb
    .prepare(
      `INSERT INTO support_tickets (
        id, account_id, username, category, subject, description, status, priority,
        assigned_staff_name, created_at, updated_at
      ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
    )
    .run(
      'tkt_seed_01',
      'usr_vanguard01',
      'vanguard01',
      'TECHNICAL',
      '3D Armory Talic Aura Verification',
      'Confirming that Aurelia +7 Relic Staff displays Void Amethyst aura in the Game CP.',
      'RESOLVED',
      'NORMAL',
      'support_desk',
      now,
      now,
    );

  platformDb
    .prepare(
      `INSERT INTO support_messages (
        id, ticket_id, sender_account_id, sender_username, sender_role, body, created_at
      ) VALUES (?, ?, ?, ?, ?, ?, ?)`,
    )
    .run(
      'msg_seed_01',
      'tkt_seed_01',
      'usr_support_desk',
      'support_desk',
      'customer_support',
      'Verified! +7 Keen Talic resonance is active on Aurelia and synced with your character sheet.',
      now,
    );

  platformDb
    .prepare(
      `INSERT INTO notifications (id, account_id, title, message, category, is_read, created_at)
       VALUES (?, ?, ?, ?, ?, 0, ?)`,
    )
    .run(
      'ntf_seed_01',
      'usr_vanguard01',
      '30-Day Premium Blessing Active',
      'Your Ether of Heaven 30-Day Premium blessing is active on Account #1001.',
      'ACCOUNT',
      now,
    );
}
