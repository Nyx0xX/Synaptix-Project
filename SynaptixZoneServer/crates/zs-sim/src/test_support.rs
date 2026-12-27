//! Shared helpers for tests that run against the real `RF_Bin` tables.

use std::path::Path;
use std::sync::{Arc, OnceLock};

use zs_data::{CaseSafeFs, GameDataTables};

/// Loads the shipped `RF_Bin` tables once per test binary, or `None` when the folder is absent.
pub(crate) fn live_tables() -> Option<Arc<GameDataTables>> {
    static TABLES: OnceLock<Option<Arc<GameDataTables>>> = OnceLock::new();
    TABLES
        .get_or_init(|| {
            let rf_bin = Path::new(env!("CARGO_MANIFEST_DIR"))
                .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
            if !rf_bin.exists() {
                eprintln!("RF_Bin not found, live data test skipped");
                return None;
            }
            let vfs = CaseSafeFs::build(&rf_bin).expect("RF_Bin index");
            Some(Arc::new(
                GameDataTables::DataFileInit(&vfs).expect("RF_Bin tables"),
            ))
        })
        .clone()
}
