-- ============================================================================
-- 0005: One-time token attempt cap and unique account email
-- ============================================================================

ALTER TABLE account_tokens ADD COLUMN IF NOT EXISTS attempts SMALLINT NOT NULL DEFAULT 0;

DO $$
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM accounts
        WHERE email IS NOT NULL AND email <> ''
        GROUP BY LOWER(email)
        HAVING COUNT(*) > 1
    ) THEN
        CREATE UNIQUE INDEX IF NOT EXISTS uq_accounts_email_lower
            ON accounts (LOWER(email))
            WHERE email IS NOT NULL AND email <> '';
    ELSE
        RAISE NOTICE 'uq_accounts_email_lower not created: duplicate account emails exist; resolve them and re-run';
    END IF;
END $$;
