-- ============================================================================
-- 0002_security_hardening.sql — PostgreSQL 17 Integrity & Audit Indexes
-- ============================================================================

DO $$
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM pg_constraint WHERE conname = 'chk_accounts_staff_serial_invariant'
    ) THEN
        ALTER TABLE accounts
            ADD CONSTRAINT chk_accounts_staff_serial_invariant
            CHECK (
                (is_staff = FALSE AND grade = 0 AND serial < 2000000000)
                OR (is_staff = TRUE AND grade > 0 AND serial >= 2000000000)
            );
    END IF;
END $$;

DO $$
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM pg_constraint WHERE conname = 'chk_billing_type_valid'
    ) THEN
        ALTER TABLE account_billing
            ADD CONSTRAINT chk_billing_type_valid
            CHECK (billing_type IN (1, 2));
    END IF;
END $$;

CREATE INDEX IF NOT EXISTS idx_accounts_email_lower
    ON accounts (LOWER(email))
    WHERE email IS NOT NULL;

CREATE INDEX IF NOT EXISTS idx_ban_history_acc
    ON account_ban_history (account_serial, created_at DESC);

CREATE INDEX IF NOT EXISTS idx_push_close_created
    ON push_close_logs (created_at DESC);

CREATE INDEX IF NOT EXISTS idx_population_logs_rec
    ON population_logs (recorded_at DESC);
