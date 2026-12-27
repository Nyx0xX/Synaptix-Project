import type { DatabaseSync } from 'node:sqlite';
import { sha256Hex } from './passwordHashing.js';

export function runPlatformMigrations(db: DatabaseSync): void {
  db.exec(`
    CREATE TABLE IF NOT EXISTS platform_users (
      id TEXT PRIMARY KEY,
      username TEXT NOT NULL UNIQUE COLLATE NOCASE,
      email TEXT NOT NULL UNIQUE COLLATE NOCASE,
      password_hash TEXT NOT NULL,
      account_serial INTEGER NOT NULL UNIQUE,
      cash_points INTEGER NOT NULL DEFAULT 0,
      vote_points INTEGER NOT NULL DEFAULT 0,
      premium_active_until TEXT,
      account_status TEXT NOT NULL DEFAULT 'ACTIVE',
      ban_reason TEXT,
      discord_id TEXT,
      last_login_at TEXT,
      created_at TEXT NOT NULL,
      updated_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS auth_sessions (
      id TEXT PRIMARY KEY,
      account_id TEXT NOT NULL,
      token_hash TEXT NOT NULL UNIQUE,
      expires_at TEXT NOT NULL,
      revoked_at TEXT,
      ip_address TEXT,
      user_agent TEXT,
      created_at TEXT NOT NULL,
      FOREIGN KEY (account_id) REFERENCES platform_users(id) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS password_recovery_tokens (
      id TEXT PRIMARY KEY,
      account_id TEXT NOT NULL,
      token_hash TEXT NOT NULL UNIQUE,
      expires_at TEXT NOT NULL,
      used_at TEXT,
      created_at TEXT NOT NULL,
      FOREIGN KEY (account_id) REFERENCES platform_users(id) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS staff_role_assignments (
      account_id TEXT PRIMARY KEY,
      role TEXT NOT NULL,
      assigned_by TEXT,
      assigned_at TEXT NOT NULL,
      FOREIGN KEY (account_id) REFERENCES platform_users(id) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS news_dispatches (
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
      status TEXT NOT NULL DEFAULT 'PUBLISHED',
      pinned INTEGER NOT NULL DEFAULT 0,
      tags_json TEXT NOT NULL DEFAULT '[]',
      view_count INTEGER NOT NULL DEFAULT 0,
      updated_at TEXT,
      created_by TEXT,
      created_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS store_products (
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
      upgrade_slots INTEGER NOT NULL DEFAULT 0,
      talics_json TEXT NOT NULL DEFAULT '[]',
      created_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS store_orders (
      id TEXT PRIMARY KEY,
      account_id TEXT NOT NULL,
      character_serial INTEGER NOT NULL,
      character_name TEXT NOT NULL,
      product_id TEXT NOT NULL,
      product_name TEXT NOT NULL,
      quantity INTEGER NOT NULL,
      total_cash_points INTEGER NOT NULL,
      status TEXT NOT NULL,
      created_at TEXT NOT NULL,
      delivered_at TEXT,
      updated_at TEXT,
      failure_reason TEXT,
      FOREIGN KEY (account_id) REFERENCES platform_users(id) ON DELETE CASCADE,
      FOREIGN KEY (product_id) REFERENCES store_products(id)
    );

    CREATE TABLE IF NOT EXISTS coupons (
      id TEXT PRIMARY KEY,
      code TEXT NOT NULL UNIQUE COLLATE NOCASE,
      title TEXT NOT NULL,
      description TEXT NOT NULL,
      reward_cash_points INTEGER NOT NULL DEFAULT 0,
      reward_item_code TEXT,
      reward_item_quantity INTEGER NOT NULL DEFAULT 1,
      reward_upgrade_slots INTEGER NOT NULL DEFAULT 0,
      reward_talics_json TEXT NOT NULL DEFAULT '[]',
      reward_premium_days INTEGER NOT NULL DEFAULT 0,
      max_redemptions INTEGER NOT NULL DEFAULT 1000,
      redemption_count INTEGER NOT NULL DEFAULT 0,
      expires_at TEXT,
      active INTEGER NOT NULL DEFAULT 1,
      created_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS coupon_redemptions (
      id TEXT PRIMARY KEY,
      coupon_id TEXT NOT NULL,
      account_serial INTEGER NOT NULL,
      account_id TEXT NOT NULL,
      character_serial INTEGER NOT NULL,
      redeemed_at TEXT NOT NULL,
      UNIQUE (coupon_id, account_serial),
      FOREIGN KEY (coupon_id) REFERENCES coupons(id) ON DELETE CASCADE,
      FOREIGN KEY (account_id) REFERENCES platform_users(id) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS item_distributions (
      id TEXT PRIMARY KEY,
      account_id TEXT,
      character_serial INTEGER NOT NULL,
      item_code TEXT NOT NULL,
      quantity INTEGER NOT NULL,
      upgrade_slots INTEGER NOT NULL DEFAULT 0,
      talics_json TEXT NOT NULL DEFAULT '[]',
      reason TEXT NOT NULL,
      distributed_by TEXT NOT NULL,
      status TEXT NOT NULL,
      created_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS support_tickets (
      id TEXT PRIMARY KEY,
      account_id TEXT NOT NULL,
      username TEXT NOT NULL,
      category TEXT NOT NULL,
      subject TEXT NOT NULL,
      description TEXT NOT NULL,
      status TEXT NOT NULL,
      priority TEXT NOT NULL,
      assigned_staff_name TEXT,
      created_at TEXT NOT NULL,
      updated_at TEXT NOT NULL,
      FOREIGN KEY (account_id) REFERENCES platform_users(id) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS support_messages (
      id TEXT PRIMARY KEY,
      ticket_id TEXT NOT NULL,
      sender_account_id TEXT NOT NULL,
      sender_username TEXT NOT NULL,
      sender_role TEXT,
      body TEXT NOT NULL,
      created_at TEXT NOT NULL,
      FOREIGN KEY (ticket_id) REFERENCES support_tickets(id) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS notifications (
      id TEXT PRIMARY KEY,
      account_id TEXT NOT NULL,
      title TEXT NOT NULL,
      message TEXT NOT NULL,
      category TEXT NOT NULL DEFAULT 'SYSTEM',
      is_read INTEGER NOT NULL DEFAULT 0,
      created_at TEXT NOT NULL,
      FOREIGN KEY (account_id) REFERENCES platform_users(id) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS audit_logs (
      id TEXT PRIMARY KEY,
      actor_account_id TEXT NOT NULL,
      actor_username TEXT NOT NULL,
      actor_role TEXT NOT NULL,
      action TEXT NOT NULL,
      target_type TEXT NOT NULL,
      target_id TEXT NOT NULL,
      reason TEXT NOT NULL,
      metadata_json TEXT NOT NULL DEFAULT '{}',
      created_at TEXT NOT NULL,
      prev_hash TEXT,
      entry_hash TEXT,
      hash_version INTEGER NOT NULL DEFAULT 1
    );

    CREATE TABLE IF NOT EXISTS idempotency_keys (
      key TEXT PRIMARY KEY,
      method TEXT NOT NULL,
      path TEXT NOT NULL,
      actor_id TEXT NOT NULL,
      request_hash TEXT NOT NULL,
      status_code INTEGER NOT NULL,
      response_json TEXT NOT NULL,
      created_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS firewall_ip_blocks (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      ip_cidr TEXT NOT NULL UNIQUE,
      reason TEXT NOT NULL DEFAULT '',
      expires_at TEXT,
      created_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS platform_settings (
      key TEXT PRIMARY KEY,
      value_json TEXT NOT NULL,
      updated_at TEXT NOT NULL
    );

    CREATE TABLE IF NOT EXISTS payment_orders (
      order_id TEXT PRIMARY KEY,
      user_id TEXT NOT NULL,
      game_account_serial INTEGER NOT NULL,
      package_id TEXT NOT NULL,
      idr_amount INTEGER NOT NULL,
      cash_coin_amount INTEGER NOT NULL,
      provider TEXT NOT NULL DEFAULT 'midtrans',
      status TEXT NOT NULL DEFAULT 'pending',
      snap_token TEXT,
      redirect_url TEXT,
      payment_type TEXT,
      provider_transaction_id TEXT,
      idempotency_key TEXT,
      credited_at TEXT,
      raw_status_json TEXT,
      created_at TEXT NOT NULL,
      updated_at TEXT NOT NULL,
      FOREIGN KEY (user_id) REFERENCES platform_users(id) ON DELETE CASCADE
    );

    CREATE UNIQUE INDEX IF NOT EXISTS idx_payment_orders_user_idempotency
      ON payment_orders(user_id, idempotency_key)
      WHERE idempotency_key IS NOT NULL;
    CREATE INDEX IF NOT EXISTS idx_payment_orders_user_created
      ON payment_orders(user_id, created_at DESC, order_id DESC);
    CREATE INDEX IF NOT EXISTS idx_payment_orders_status_updated
      ON payment_orders(status, updated_at DESC, order_id DESC);

    CREATE INDEX IF NOT EXISTS idx_auth_sessions_account_id ON auth_sessions(account_id);
    CREATE INDEX IF NOT EXISTS idx_auth_sessions_account_created ON auth_sessions(account_id, created_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_store_orders_account_id ON store_orders(account_id);
    CREATE INDEX IF NOT EXISTS idx_store_orders_account_created ON store_orders(account_id, created_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_store_orders_created_at ON store_orders(created_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_support_tickets_account_id ON support_tickets(account_id);
    CREATE INDEX IF NOT EXISTS idx_support_tickets_account_updated ON support_tickets(account_id, updated_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_support_tickets_status_updated ON support_tickets(status, updated_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_support_tickets_updated ON support_tickets(updated_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_notifications_account_id ON notifications(account_id);
    CREATE INDEX IF NOT EXISTS idx_notifications_account_created ON notifications(account_id, created_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_item_distributions_created_at ON item_distributions(created_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_firewall_ip_blocks_expires ON firewall_ip_blocks(expires_at);
    CREATE INDEX IF NOT EXISTS idx_coupons_created_at ON coupons(created_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_store_products_created_at ON store_products(created_at DESC, id DESC);
    CREATE INDEX IF NOT EXISTS idx_audit_logs_created_at ON audit_logs(created_at);
    CREATE INDEX IF NOT EXISTS idx_audit_logs_created_at_desc ON audit_logs(created_at DESC, id DESC);
  `);

  const newsColumns = db.prepare('PRAGMA table_info(news_dispatches)').all() as Array<{
    name: string;
  }>;
  const newsColSet = new Set(newsColumns.map((c) => c.name));
  if (!newsColSet.has('status')) {
    db.exec("ALTER TABLE news_dispatches ADD COLUMN status TEXT NOT NULL DEFAULT 'PUBLISHED'");
  }
  if (!newsColSet.has('pinned')) {
    db.exec('ALTER TABLE news_dispatches ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0');
  }
  if (!newsColSet.has('tags_json')) {
    db.exec("ALTER TABLE news_dispatches ADD COLUMN tags_json TEXT NOT NULL DEFAULT '[]'");
  }
  if (!newsColSet.has('view_count')) {
    db.exec('ALTER TABLE news_dispatches ADD COLUMN view_count INTEGER NOT NULL DEFAULT 0');
  }
  if (!newsColSet.has('updated_at')) {
    db.exec('ALTER TABLE news_dispatches ADD COLUMN updated_at TEXT');
  }
  if (!newsColSet.has('created_by')) {
    db.exec('ALTER TABLE news_dispatches ADD COLUMN created_by TEXT');
  }
  db.exec(`
    CREATE INDEX IF NOT EXISTS idx_news_pub ON news_dispatches(status, pinned DESC, published_at DESC);
    CREATE INDEX IF NOT EXISTS idx_news_pub_order ON news_dispatches(status, pinned DESC, featured DESC, published_at DESC, created_at DESC);
    CREATE INDEX IF NOT EXISTS idx_news_cat ON news_dispatches(category, published_at DESC);
  `);

  const ticketColumns = db.prepare('PRAGMA table_info(support_tickets)').all() as Array<{
    name: string;
  }>;
  const ticketColSet = new Set(ticketColumns.map((c) => c.name));
  if (!ticketColSet.has('character_name')) {
    db.exec('ALTER TABLE support_tickets ADD COLUMN character_name TEXT');
  }
  if (!ticketColSet.has('discord_channel_id')) {
    db.exec('ALTER TABLE support_tickets ADD COLUMN discord_channel_id TEXT');
  }
  if (!ticketColSet.has('discord_channel_name')) {
    db.exec('ALTER TABLE support_tickets ADD COLUMN discord_channel_name TEXT');
  }
  if (!ticketColSet.has('linked_discord_user_id')) {
    db.exec('ALTER TABLE support_tickets ADD COLUMN linked_discord_user_id TEXT');
  }
  db.exec(`
    CREATE UNIQUE INDEX IF NOT EXISTS idx_support_tickets_discord_channel
    ON support_tickets(discord_channel_id);
  `);

  const msgColumns = db.prepare('PRAGMA table_info(support_messages)').all() as Array<{
    name: string;
  }>;
  const msgColSet = new Set(msgColumns.map((c) => c.name));
  if (!msgColSet.has('discord_message_id')) {
    db.exec('ALTER TABLE support_messages ADD COLUMN discord_message_id TEXT');
  }
  if (!msgColSet.has('source')) {
    db.exec("ALTER TABLE support_messages ADD COLUMN source TEXT NOT NULL DEFAULT 'web'");
  }
  db.exec(`
    CREATE INDEX IF NOT EXISTS idx_support_messages_ticket_created
    ON support_messages(ticket_id, created_at ASC, id ASC);
    CREATE UNIQUE INDEX IF NOT EXISTS idx_support_messages_discord_msg_id
    ON support_messages(ticket_id, discord_message_id)
    WHERE discord_message_id IS NOT NULL;
  `);

  const storeProductColumns = db.prepare('PRAGMA table_info(store_products)').all() as Array<{
    name: string;
  }>;
  const storeProductColSet = new Set(storeProductColumns.map((c) => c.name));
  if (!storeProductColSet.has('upgrade_slots')) {
    db.exec('ALTER TABLE store_products ADD COLUMN upgrade_slots INTEGER NOT NULL DEFAULT 0');
  }
  if (!storeProductColSet.has('talics_json')) {
    db.exec("ALTER TABLE store_products ADD COLUMN talics_json TEXT NOT NULL DEFAULT '[]'");
  }

  const couponColumns = db.prepare('PRAGMA table_info(coupons)').all() as Array<{
    name: string;
  }>;
  const couponColSet = new Set(couponColumns.map((c) => c.name));
  if (!couponColSet.has('reward_upgrade_slots')) {
    db.exec('ALTER TABLE coupons ADD COLUMN reward_upgrade_slots INTEGER NOT NULL DEFAULT 0');
  }
  if (!couponColSet.has('reward_talics_json')) {
    db.exec("ALTER TABLE coupons ADD COLUMN reward_talics_json TEXT NOT NULL DEFAULT '[]'");
  }

  const storeOrderColumns = db.prepare('PRAGMA table_info(store_orders)').all() as Array<{
    name: string;
  }>;
  const storeOrderColSet = new Set(storeOrderColumns.map((c) => c.name));
  if (!storeOrderColSet.has('updated_at')) {
    db.exec('ALTER TABLE store_orders ADD COLUMN updated_at TEXT');
  }
  if (!storeOrderColSet.has('failure_reason')) {
    db.exec('ALTER TABLE store_orders ADD COLUMN failure_reason TEXT');
  }
  db.exec(`
    CREATE UNIQUE INDEX IF NOT EXISTS idx_store_orders_active_account
    ON store_orders(account_id)
    WHERE status IN ('INITIATED', 'DEBITED');
    CREATE INDEX IF NOT EXISTS idx_store_orders_status_created_at
    ON store_orders(status, created_at);
  `);

  const auditColumns = db.prepare('PRAGMA table_info(audit_logs)').all() as Array<{
    name: string;
  }>;
  const auditColSet = new Set(auditColumns.map((c) => c.name));
  if (!auditColSet.has('prev_hash')) {
    db.exec('ALTER TABLE audit_logs ADD COLUMN prev_hash TEXT');
  }
  if (!auditColSet.has('entry_hash')) {
    db.exec('ALTER TABLE audit_logs ADD COLUMN entry_hash TEXT');
  }
  if (!auditColSet.has('hash_version')) {
    db.exec('ALTER TABLE audit_logs ADD COLUMN hash_version INTEGER NOT NULL DEFAULT 1');
  }

  // Seal any pre-existing legacy rows lacking entry_hash into the Genesis SHA-256 chain
  const unsealedCount = (
    db
      .prepare('SELECT COUNT(*) AS cnt FROM audit_logs WHERE entry_hash IS NULL')
      .get() as { cnt: number }
  ).cnt;

  if (unsealedCount > 0) {
    const allRows = db
      .prepare(
        `SELECT rowid, id, actor_account_id, action, target_type, target_id,
                reason, metadata_json, created_at, prev_hash, entry_hash
         FROM audit_logs ORDER BY rowid ASC`,
      )
      .all() as Array<{
      rowid: number;
      id: string;
      actor_account_id: string;
      action: string;
      target_type: string;
      target_id: string;
      reason: string;
      metadata_json: string;
      created_at: string;
      prev_hash: string | null;
      entry_hash: string | null;
    }>;

    const updateStmt = db.prepare(
      'UPDATE audit_logs SET prev_hash = ?, entry_hash = ? WHERE rowid = ?',
    );
    let runningPrev = 'GENESIS';
    for (const row of allRows) {
      if (row.entry_hash && row.prev_hash === runningPrev) {
        runningPrev = row.entry_hash;
        continue;
      }
      const computed = sha256Hex(
        `${runningPrev}|${row.id}|${row.actor_account_id}|${row.action}|${row.target_type}|${row.target_id}|${row.reason}|${row.metadata_json}|${row.created_at}`,
      );
      updateStmt.run(runningPrev, computed, row.rowid);
      runningPrev = computed;
    }
  }

  db.exec(`
    CREATE UNIQUE INDEX IF NOT EXISTS idx_audit_logs_prev_hash_unique
    ON audit_logs(prev_hash);
  `);
}

export function runSandboxGameMigrations(db: DatabaseSync): void {
  db.exec(`
    CREATE TABLE IF NOT EXISTS tbl_rfaccount (
      serial INTEGER PRIMARY KEY,
      id TEXT NOT NULL UNIQUE COLLATE NOCASE,
      Email TEXT NOT NULL,
      accounttype INTEGER NOT NULL DEFAULT 0,
      Cash INTEGER NOT NULL DEFAULT 0,
      DTEndPrem TEXT,
      ban_status TEXT NOT NULL DEFAULT 'ACTIVE',
      ban_reason TEXT
    );

    CREATE TABLE IF NOT EXISTS tbl_base (
      Serial INTEGER PRIMARY KEY,
      AccountSerial INTEGER NOT NULL,
      Name TEXT NOT NULL UNIQUE COLLATE NOCASE,
      Race INTEGER NOT NULL,
      Class TEXT NOT NULL,
      Lv INTEGER NOT NULL,
      Dalant INTEGER NOT NULL DEFAULT 0,
      Gold INTEGER NOT NULL DEFAULT 0,
      LastConnTime TEXT,
      TotalPlayMin INTEGER NOT NULL DEFAULT 0,
      Map INTEGER NOT NULL DEFAULT 0,
      Online INTEGER NOT NULL DEFAULT 0,
      EK0 INTEGER NOT NULL DEFAULT -1,
      EU0 INTEGER NOT NULL DEFAULT 268435455,
      EK1 INTEGER NOT NULL DEFAULT -1,
      EU1 INTEGER NOT NULL DEFAULT 268435455,
      EK2 INTEGER NOT NULL DEFAULT -1,
      EU2 INTEGER NOT NULL DEFAULT 268435455,
      EK3 INTEGER NOT NULL DEFAULT -1,
      EU3 INTEGER NOT NULL DEFAULT 268435455,
      EK4 INTEGER NOT NULL DEFAULT -1,
      EU4 INTEGER NOT NULL DEFAULT 268435455,
      EK5 INTEGER NOT NULL DEFAULT -1,
      EU5 INTEGER NOT NULL DEFAULT 268435455,
      EK6 INTEGER NOT NULL DEFAULT -1,
      EU6 INTEGER NOT NULL DEFAULT 268435455,
      EK7 INTEGER NOT NULL DEFAULT -1,
      EU7 INTEGER NOT NULL DEFAULT 268435455
    );

    CREATE TABLE IF NOT EXISTS tbl_general (
      Serial INTEGER PRIMARY KEY,
      PvPPoint REAL NOT NULL DEFAULT 0,
      CptPoint REAL NOT NULL DEFAULT 0,
      KillCnt INTEGER NOT NULL DEFAULT 0,
      DeathCnt INTEGER NOT NULL DEFAULT 0,
      GuildSerial INTEGER,
      GuildName TEXT,
      ExpPercent REAL NOT NULL DEFAULT 0,
      EK0 INTEGER NOT NULL DEFAULT -1,
      EU0 INTEGER NOT NULL DEFAULT 268435455,
      EK1 INTEGER NOT NULL DEFAULT -1,
      EU1 INTEGER NOT NULL DEFAULT 268435455,
      EK2 INTEGER NOT NULL DEFAULT -1,
      EU2 INTEGER NOT NULL DEFAULT 268435455,
      EK3 INTEGER NOT NULL DEFAULT -1,
      EU3 INTEGER NOT NULL DEFAULT 268435455,
      EK4 INTEGER NOT NULL DEFAULT -1,
      EU4 INTEGER NOT NULL DEFAULT 268435455,
      EK5 INTEGER NOT NULL DEFAULT -1,
      EU5 INTEGER NOT NULL DEFAULT 268435455,
      FOREIGN KEY (Serial) REFERENCES tbl_base(Serial) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS tbl_supplement (
      Serial INTEGER PRIMARY KEY,
      EK6 INTEGER NOT NULL DEFAULT -1,
      EU6 INTEGER NOT NULL DEFAULT 268435455,
      FOREIGN KEY (Serial) REFERENCES tbl_base(Serial) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS tbl_inven (
      Serial INTEGER NOT NULL,
      SlotIndex INTEGER NOT NULL,
      ItemK INTEGER NOT NULL DEFAULT -1,
      ItemCode TEXT,
      Quantity INTEGER NOT NULL DEFAULT 1,
      UpgradeBitmask INTEGER NOT NULL DEFAULT 268435455,
      ItemSerial TEXT NOT NULL,
      PRIMARY KEY (Serial, SlotIndex),
      FOREIGN KEY (Serial) REFERENCES tbl_base(Serial) ON DELETE CASCADE
    );

    CREATE TABLE IF NOT EXISTS tbl_AccountTrunk (
      AccountSerial INTEGER NOT NULL,
      SlotIndex INTEGER NOT NULL,
      ItemK INTEGER NOT NULL DEFAULT -1,
      ItemCode TEXT,
      Quantity INTEGER NOT NULL DEFAULT 1,
      UpgradeBitmask INTEGER NOT NULL DEFAULT 268435455,
      ItemSerial TEXT NOT NULL,
      PRIMARY KEY (AccountSerial, SlotIndex)
    );

    CREATE TABLE IF NOT EXISTS tbl_Guild (
      Serial INTEGER PRIMARY KEY,
      id TEXT NOT NULL UNIQUE,
      Grade INTEGER NOT NULL DEFAULT 1,
      MasterSerial INTEGER NOT NULL,
      Race INTEGER NOT NULL,
      MemberCount INTEGER NOT NULL DEFAULT 1,
      GuildPoints INTEGER NOT NULL DEFAULT 0
    );

    CREATE TABLE IF NOT EXISTS tbl_Patriarch (
      Race INTEGER PRIMARY KEY,
      CharacterSerial INTEGER NOT NULL,
      CharacterName TEXT NOT NULL,
      Title TEXT NOT NULL,
      TermEndAt TEXT NOT NULL
    );

    CREATE INDEX IF NOT EXISTS idx_tbl_base_account ON tbl_base(AccountSerial);
  `);
}
