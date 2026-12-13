//! Pure-Rust PostgreSQL (`sqlx`) persistence layer + `InMemoryAuthRepository` for `--mock-db` tests/dev.

pub mod mock_repo;
pub mod pg_repo;
pub mod repo;

pub use mock_repo::InMemoryAuthRepository;
pub use pg_repo::PgAuthRepository;
pub use repo::{
    AccountRecordSummary, AuthOutcome, AuthRepository, AuthenticatedAccount, BanRecordSummary,
    BillingProfile, CashTransactionSummary, DbError, DbHealth, DbIpBlockRecord,
    LegacyAccountImport, PopulationLogRecord, UILockUpdateOutcome,
};
