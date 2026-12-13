-- ============================================================================
-- Wave 3: Birthday, Email Verification, Password Reset OTPs & TOTP 2FA
-- ============================================================================

ALTER TABLE accounts ADD COLUMN IF NOT EXISTS birth_date DATE;
ALTER TABLE accounts ADD COLUMN IF NOT EXISTS email_verified_at TIMESTAMPTZ;
ALTER TABLE accounts ADD COLUMN IF NOT EXISTS totp_secret VARCHAR(128);
ALTER TABLE accounts ADD COLUMN IF NOT EXISTS totp_pending_secret VARCHAR(128);
ALTER TABLE accounts ADD COLUMN IF NOT EXISTS totp_enabled BOOLEAN NOT NULL DEFAULT FALSE;

CREATE TABLE IF NOT EXISTS account_tokens (
    id              BIGSERIAL PRIMARY KEY,
    account_serial  BIGINT NOT NULL REFERENCES accounts(serial) ON DELETE CASCADE,
    purpose         VARCHAR(24) NOT NULL,
    token_hash      VARCHAR(64) NOT NULL,
    target_email    VARCHAR(120),
    expires_at      TIMESTAMPTZ NOT NULL,
    consumed_at     TIMESTAMPTZ,
    created_ip      INET,
    created_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_account_tokens_lookup
    ON account_tokens (account_serial, purpose, expires_at DESC);
CREATE INDEX IF NOT EXISTS idx_account_tokens_hash
    ON account_tokens (token_hash);

CREATE TABLE IF NOT EXISTS account_2fa_backup_codes (
    id              BIGSERIAL PRIMARY KEY,
    account_serial  BIGINT NOT NULL REFERENCES accounts(serial) ON DELETE CASCADE,
    code_hash       VARCHAR(64) NOT NULL,
    used_at         TIMESTAMPTZ,
    created_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_backup_codes_acc
    ON account_2fa_backup_codes (account_serial);
