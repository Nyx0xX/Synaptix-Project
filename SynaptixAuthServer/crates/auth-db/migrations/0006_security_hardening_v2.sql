-- ============================================================================
-- 0006: Security hardening v2 (encrypted TOTP, persistent replay step,
--       single active token per (account_serial, purpose))
-- ============================================================================

ALTER TABLE accounts ALTER COLUMN totp_secret TYPE TEXT;
ALTER TABLE accounts ALTER COLUMN totp_pending_secret TYPE TEXT;
ALTER TABLE accounts ADD COLUMN IF NOT EXISTS totp_last_step BIGINT;

CREATE UNIQUE INDEX IF NOT EXISTS uq_account_tokens_active
    ON account_tokens (account_serial, purpose)
    WHERE consumed_at IS NULL;
