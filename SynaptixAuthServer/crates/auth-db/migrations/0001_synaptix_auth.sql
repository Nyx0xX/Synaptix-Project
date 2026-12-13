-- ============================================================================
-- Synaptix-Auth — Unified PostgreSQL Schema (User + Billing + Logs)
-- Zero date-named tables; ACID-safe cash ledger; Argon2id password hashes.
-- ============================================================================

CREATE SEQUENCE IF NOT EXISTS player_serial_seq START WITH 1 INCREMENT BY 1;
CREATE SEQUENCE IF NOT EXISTS staff_serial_seq START WITH 2000000000 INCREMENT BY 1;

CREATE TABLE IF NOT EXISTS accounts (
    serial            BIGINT PRIMARY KEY,
    account_id        VARCHAR(32) NOT NULL UNIQUE,
    password_hash     TEXT NOT NULL,
    email             VARCHAR(120),
    is_staff          BOOLEAN NOT NULL DEFAULT FALSE,
    grade             SMALLINT NOT NULL DEFAULT 0,
    sub_grade         SMALLINT NOT NULL DEFAULT 0,
    depart            VARCHAR(64) NOT NULL DEFAULT '',
    real_name         VARCHAR(64) NOT NULL DEFAULT '',
    is_adult          BOOLEAN NOT NULL DEFAULT TRUE,
    staff_expires_at  TIMESTAMPTZ,
    online_state      SMALLINT NOT NULL DEFAULT 0,
    total_log_min     INT NOT NULL DEFAULT 0,
    login_failure_cnt SMALLINT NOT NULL DEFAULT 0,
    create_ip         INET,
    last_login_ip     INET,
    last_login_at     TIMESTAMPTZ,
    last_logoff_at    TIMESTAMPTZ,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    CONSTRAINT chk_accounts_staff_serial_invariant CHECK (
        (is_staff = FALSE AND grade = 0 AND serial < 2000000000)
        OR (is_staff = TRUE AND grade > 0 AND serial >= 2000000000)
    )
);

CREATE UNIQUE INDEX IF NOT EXISTS idx_accounts_lower_id ON accounts (LOWER(account_id));
CREATE INDEX IF NOT EXISTS idx_accounts_email_lower ON accounts (LOWER(email)) WHERE email IS NOT NULL;

CREATE TABLE IF NOT EXISTS account_billing (
    account_serial    BIGINT PRIMARY KEY REFERENCES accounts(serial) ON DELETE CASCADE,
    billing_type      SMALLINT NOT NULL DEFAULT 1 CHECK (billing_type IN (1, 2)),
    premium_start_at  TIMESTAMPTZ,
    premium_end_at    TIMESTAMPTZ,
    free_premium      BOOLEAN NOT NULL DEFAULT FALSE,
    free_cash         BOOLEAN NOT NULL DEFAULT FALSE,
    cash_balance      BIGINT NOT NULL DEFAULT 0 CHECK (cash_balance >= 0),
    votes             INT NOT NULL DEFAULT 0,
    updated_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS cash_transactions (
    id                BIGSERIAL PRIMARY KEY,
    account_serial    BIGINT NOT NULL REFERENCES accounts(serial) ON DELETE CASCADE,
    tx_type           VARCHAR(24) NOT NULL,
    amount            BIGINT NOT NULL,
    balance_after     BIGINT NOT NULL CHECK (balance_after >= 0),
    reference_id      VARCHAR(64),
    character_name    VARCHAR(50),
    item_code         VARCHAR(32),
    world_name        VARCHAR(50),
    metadata          JSONB NOT NULL DEFAULT '{}'::jsonb,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE UNIQUE INDEX IF NOT EXISTS idx_cash_tx_ref ON cash_transactions(reference_id) WHERE reference_id IS NOT NULL;
CREATE INDEX IF NOT EXISTS idx_cash_tx_acc ON cash_transactions(account_serial, created_at DESC);

CREATE TABLE IF NOT EXISTS account_bans (
    account_serial    BIGINT PRIMARY KEY REFERENCES accounts(serial) ON DELETE CASCADE,
    started_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    period_hours      INT NOT NULL,
    kind              SMALLINT NOT NULL DEFAULT 0,
    reason            VARCHAR(128) NOT NULL DEFAULT '',
    writer            VARCHAR(64) NOT NULL DEFAULT 'AuthPanel'
);

CREATE TABLE IF NOT EXISTS account_ban_history (
    id                BIGSERIAL PRIMARY KEY,
    account_serial    BIGINT NOT NULL,
    period_hours      INT NOT NULL,
    kind              SMALLINT NOT NULL,
    reason            VARCHAR(128) NOT NULL,
    writer            VARCHAR(64) NOT NULL,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS account_uilock (
    account_serial      BIGINT PRIMARY KEY REFERENCES accounts(serial) ON DELETE CASCADE,
    enabled             BOOLEAN NOT NULL DEFAULT FALSE,
    uilock_pw           VARCHAR(13) NOT NULL DEFAULT '',
    fail_cnt            SMALLINT NOT NULL DEFAULT 0,
    hint_index          SMALLINT NOT NULL DEFAULT 0,
    hint_answer         VARCHAR(17) NOT NULL DEFAULT '',
    find_pass_fail_cnt  SMALLINT NOT NULL DEFAULT 0,
    updated_at          TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS session_logs (
    id                BIGSERIAL PRIMARY KEY,
    account_serial    BIGINT NOT NULL,
    account_id        VARCHAR(32) NOT NULL,
    world_code        SMALLINT NOT NULL,
    billing_type      SMALLINT NOT NULL,
    char_level        SMALLINT NOT NULL DEFAULT 0,
    char_serial       BIGINT NOT NULL DEFAULT 0,
    client_ip         INET NOT NULL,
    logged_in_at      TIMESTAMPTZ,
    logged_out_at     TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_session_logs_logout ON session_logs(logged_out_at DESC);
CREATE INDEX IF NOT EXISTS idx_session_logs_acc ON session_logs(account_serial, logged_out_at DESC);

CREATE TABLE IF NOT EXISTS push_close_logs (
    id                BIGSERIAL PRIMARY KEY,
    account_serial    BIGINT NOT NULL,
    account_id        VARCHAR(32) NOT NULL,
    push_ip           INET NOT NULL,
    close_ip          INET NOT NULL,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS world_servers (
    code              SMALLINT PRIMARY KEY,
    name              VARCHAR(64) NOT NULL,
    is_online         BOOLEAN NOT NULL DEFAULT FALSE,
    last_update       TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS population_logs (
    id                BIGSERIAL PRIMARY KEY,
    recorded_at       TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    world_name        VARCHAR(64) NOT NULL,
    avg_users         INT NOT NULL,
    max_users         INT NOT NULL,
    bellato           INT NOT NULL,
    cora              INT NOT NULL,
    accretia          INT NOT NULL
);

CREATE TABLE IF NOT EXISTS ip_blocklist (
    id                BIGSERIAL PRIMARY KEY,
    network           CIDR NOT NULL UNIQUE,
    reason            VARCHAR(128) NOT NULL DEFAULT '',
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
