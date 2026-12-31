//! Cross-platform case-safe `RF_Bin/` virtual filesystem (`CaseSafeFs`), native 12-byte
//! `CRecordData` (`_record_bin_header` + `_base_fld`) `.dat` binary table reader,
//! `Initialize/*.ini` loaders (`WorldSystem.ini`, `ServerRate.ini`, `MonsterSet.ini`),
//! `CMainThread::DataFileInit` (`0x140178260`) 66-table loader, and `Map/Map_Data.spt` +
//! companion `<map>.spt` / `-[PORTAL].dat` / `-[BLOCK].dat` parsers.
//!
//! Solves Linux (`ext4`/`xfs`) case-sensitivity failures caused by mixed-case shipped AoP 4.15
//! files (`baTteryItem.dat`, `cloaKItem.dat`, `shielDItem_str.dat`, `MAPDATA.DAT`, `Map_Data.spt`).

#![allow(non_snake_case, non_camel_case_types, non_upper_case_globals)]

pub mod dungeon_tables;
pub mod holy_tables;
pub mod ini;
pub mod m4_tables;
pub mod m5_tables;
pub mod m6_tables;
pub mod map_scripts;
pub mod native_rows;
pub mod tables;
pub mod craft_tables;
pub mod quest_tables;
pub mod pc_room;
pub mod regions;
pub mod trader_groups;

use std::collections::HashMap;
use std::path::{Path, PathBuf};

use thiserror::Error;
use zs_protocol::read_fixed_cstr;

pub use ini::{AggroIni, IniDocument, MonsterSetIni, WorldSystemIni, _server_rate_ini_data};
pub use map_scripts::{
    CDummyPosTable, CExtDummy, MatrixInvert, Vector3fTransform, _EXT_DUMMY, _consume_item_list,
    _dummy_position, _mon_active_fld, _mon_block_fld, _mon_block_fld_dummy_info, _portal_fld,
    IDENTITY_MAT4,
};
pub use tables::{
    ClassRecordSummary, DataLoadSummary, GameDataTables, MobMessageEntry, EFFECT_DATA_FILES,
    ITEM_DATA_FILES, UNIT_PART_FILES,
};

#[derive(Debug, Error)]
pub enum DataError {
    #[error("I/O error accessing `{path}`: {source}")]
    Io {
        path: PathBuf,
        source: std::io::Error,
    },
    #[error("case-safe path `{rel_path}` not found under RF_Bin root `{root}`")]
    FileNotFound { root: PathBuf, rel_path: String },
    #[error("corrupt .dat header in `{file}`: file size {len} < 12 bytes")]
    TruncatedDatHeader { file: String, len: usize },
    #[error(".dat stride mismatch in `{file}`: expected struct size {expected} B, file header has {actual} B")]
    RecordStrideMismatch {
        file: String,
        expected: usize,
        actual: usize,
    },
    #[error(".dat payload truncated in `{file}`: header expects 12 + ({count} * {stride}) = {expected} B, actual {actual} B")]
    TruncatedDatRecords {
        file: String,
        count: usize,
        stride: usize,
        expected: usize,
        actual: usize,
    },
    #[error("malformed Map_Data.spt entry #{row_index}: {reason}")]
    MalformedMapScript { row_index: usize, reason: String },
    #[error("RF_Bin data integrity validation failed: {0}")]
    IntegrityValidationFailed(String),
}

/// Deterministic, zero-syscall-per-lookup case-insensitive virtual directory tree rooted at `RF_Bin/`.
#[derive(Debug, Clone)]
pub struct CaseSafeFs {
    root: PathBuf,
    index: HashMap<String, PathBuf>,
}

impl CaseSafeFs {
    /// Recursively indexes `root` once at startup so any Windows/POSIX mixed-case path
    /// (e.g., `".\\script\\BatteryItem.dat"` or `"Map/mapdata.dat"`) resolves deterministically on Linux.
    pub fn build(root: impl AsRef<Path>) -> Result<Self, DataError> {
        let root = root.as_ref().to_path_buf();
        let mut index = HashMap::new();
        Self::walk_dir(&root, &root, &mut index)?;
        Ok(Self { root, index })
    }

    fn walk_dir(
        root: &Path,
        current: &Path,
        index: &mut HashMap<String, PathBuf>,
    ) -> Result<(), DataError> {
        let entries = std::fs::read_dir(current).map_err(|source| DataError::Io {
            path: current.to_path_buf(),
            source,
        })?;
        for entry in entries {
            let entry = entry.map_err(|source| DataError::Io {
                path: current.to_path_buf(),
                source,
            })?;
            let path = entry.path();
            if let Ok(rel) = path.strip_prefix(root) {
                let key = Self::normalize_rel_key(&rel.to_string_lossy());
                if !key.is_empty() {
                    index.insert(key, path.clone());
                }
            }
            let file_type = entry.file_type().map_err(|source| DataError::Io {
                path: path.clone(),
                source,
            })?;
            if file_type.is_dir() {
                Self::walk_dir(root, &path, index)?;
            }
        }
        Ok(())
    }

    /// Normalizes Windows/POSIX separators, strips leading `./` or `.\`, and lowercases ASCII characters.
    pub fn normalize_rel_key(rel: &str) -> String {
        let mut s = rel.trim().replace('\\', "/");
        while let Some(rest) = s.strip_prefix("./") {
            s = rest.to_string();
        }
        while let Some(rest) = s.strip_prefix('/') {
            s = rest.to_string();
        }
        s.to_ascii_lowercase()
    }

    pub fn root(&self) -> &Path {
        &self.root
    }

    pub fn indexed_count(&self) -> usize {
        self.index.len()
    }

    pub fn contains(&self, rel_path: &str) -> bool {
        let key = Self::normalize_rel_key(rel_path);
        self.index.contains_key(&key)
    }

    pub fn resolve(&self, rel_path: &str) -> Result<&Path, DataError> {
        let key = Self::normalize_rel_key(rel_path);
        self.index
            .get(&key)
            .map(PathBuf::as_path)
            .ok_or_else(|| DataError::FileNotFound {
                root: self.root.clone(),
                rel_path: rel_path.to_string(),
            })
    }

    pub fn read_bytes(&self, rel_path: &str) -> Result<Vec<u8>, DataError> {
        let path = self.resolve(rel_path)?;
        std::fs::read(path).map_err(|source| DataError::Io {
            path: path.to_path_buf(),
            source,
        })
    }
}

/// Native: `struct _record_bin_header` (`sizeof == 12`) @ `.h:17229-17236`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _record_bin_header {
    pub m_nRecordNum: i32,
    pub m_nFieldNum: i32,
    pub m_nRecordSize: i32,
}

impl _record_bin_header {
    pub const SIZE: usize = 12;

    pub fn from_bytes(b: &[u8]) -> Result<Self, DataError> {
        if b.len() < Self::SIZE {
            return Err(DataError::TruncatedDatHeader {
                file: "<memory>".to_string(),
                len: b.len(),
            });
        }
        Ok(Self {
            m_nRecordNum: i32::from_le_bytes([b[0], b[1], b[2], b[3]]),
            m_nFieldNum: i32::from_le_bytes([b[4], b[5], b[6], b[7]]),
            m_nRecordSize: i32::from_le_bytes([b[8], b[9], b[10], b[11]]),
        })
    }
}

/// Native: `struct _base_fld` (`sizeof == 68`, `0x44`) @ `.h:17350-17356`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _base_fld {
    pub m_dwIndex: u32,
    pub m_strCode: String,
}

impl _base_fld {
    pub const SIZE: usize = 68;

    pub fn from_row_prefix(row: &[u8]) -> Option<Self> {
        if row.len() < Self::SIZE {
            return None;
        }
        Some(Self {
            m_dwIndex: u32::from_le_bytes([row[0], row[1], row[2], row[3]]),
            m_strCode: read_fixed_cstr(&row[4..68]),
        })
    }
}

/// Native: `class CRecordData` (`LoadRecordData` @ `0x14001C460`, RVA `0x1C460`, `.c:48413-48461`).
/// Holds a validated binary `.dat` table and provides `O(1)` index & case-insensitive `m_strCode` lookup.
#[derive(Debug, Clone, Default)]
pub struct CRecordData {
    pub m_szFileName: String,
    pub m_Header: _record_bin_header,
    raw_records: Vec<u8>,
    code_to_index: HashMap<String, usize>,
    folded_to_index: HashMap<String, usize>,
}

impl CRecordData {
    /// Parses a `.dat` byte buffer, optionally enforcing an exact `expected_record_size` stride.
    pub fn LoadRecordData_FromBytes(
        file_name: impl Into<String>,
        bytes: &[u8],
        expected_record_size: Option<usize>,
    ) -> Result<Self, DataError> {
        let name = file_name.into();
        if bytes.len() < _record_bin_header::SIZE {
            return Err(DataError::TruncatedDatHeader {
                file: name,
                len: bytes.len(),
            });
        }
        let header = _record_bin_header::from_bytes(&bytes[0..12])?;
        let count = usize::try_from(header.m_nRecordNum.max(0)).unwrap_or(0);
        let stride = usize::try_from(header.m_nRecordSize.max(0)).unwrap_or(0);

        if let Some(exp) = expected_record_size {
            if count > 0 && stride != exp {
                return Err(DataError::RecordStrideMismatch {
                    file: name,
                    expected: exp,
                    actual: stride,
                });
            }
        }

        let expected_total = _record_bin_header::SIZE.saturating_add(count.saturating_mul(stride));
        if bytes.len() < expected_total {
            return Err(DataError::TruncatedDatRecords {
                file: name,
                count,
                stride,
                expected: expected_total,
                actual: bytes.len(),
            });
        }

        let raw_records = bytes[12..expected_total].to_vec();
        // The original takes the first row with the code (`strcmp`, `.c:48479`). Tables repeat
        // codes: `MonsterCharacter.dat` has spare `00000` rows after Young Flym.
        let mut code_to_index = HashMap::with_capacity(count);
        let mut folded_to_index = HashMap::with_capacity(count);
        if stride >= _base_fld::SIZE {
            for i in 0..count {
                let row = &raw_records[i * stride..(i + 1) * stride];
                if let Some(base) = _base_fld::from_row_prefix(row) {
                    if !base.m_strCode.is_empty() {
                        folded_to_index.entry(base.m_strCode.to_ascii_lowercase()).or_insert(i);
                        code_to_index.entry(base.m_strCode).or_insert(i);
                    }
                }
            }
        }

        Ok(Self {
            m_szFileName: name,
            m_Header: header,
            raw_records,
            code_to_index,
            folded_to_index,
        })
    }

    #[inline]
    pub fn record_count(&self) -> usize {
        usize::try_from(self.m_Header.m_nRecordNum.max(0)).unwrap_or(0)
    }

    #[inline]
    pub fn record_stride(&self) -> usize {
        usize::try_from(self.m_Header.m_nRecordSize.max(0)).unwrap_or(0)
    }

    #[inline]
    pub fn GetRecord(&self, index: usize) -> Option<&[u8]> {
        let stride = self.record_stride();
        if index >= self.record_count() || stride == 0 {
            return None;
        }
        Some(&self.raw_records[index * stride..(index + 1) * stride])
    }

    #[inline]
    pub fn GetRecordByCode(&self, code: &str) -> Option<(usize, &[u8])> {
        let exact = self.code_to_index.get(code);
        let idx = *exact.or_else(|| self.folded_to_index.get(&code.to_ascii_lowercase()))?;
        Some((idx, self.GetRecord(idx)?))
    }
}

/// Native: `struct _map_fld : _base_fld` (`sizeof == 180`, `0xB4`) @ `.h:20833-20848`
/// Parsed by `CMapDataTable::ReadScript` @ `.c:177414-177489` (note out-of-order token 4 -> `m_nMapClass`!).
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct _map_fld {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strFileName: String,
    pub m_nMapType: i32,
    pub m_nLayerNum: i32,
    pub m_nRaceVillageCode: i32,
    pub m_nMonsterSetFileNum: i32,
    pub m_nMapClass: i32,
    pub m_nRadius: i32,
    pub m_nLevelLimit: i32,
    pub m_nUpLevelLim: i32,
    pub m_nPotionLim: i32,
    pub m_nRacePvpUsable: [i32; 3],
}

/// Parses `Map/Map_Data.spt` exactly matching `CMapDataTable::ReadScript` (`.c:177414-177489`):
/// scans whitespace tokens for standalone `"*"` markers and reads the 12 following tokens per row.
pub fn parse_map_data_spt(text: &str) -> Result<Vec<_map_fld>, DataError> {
    let mut tokens = text.split_whitespace();
    let mut out = Vec::new();

    while let Some(tok) = tokens.next() {
        if tok != "*" {
            continue;
        }
        let row_index = out.len();
        let mut next_tok = |field_name: &str| -> Result<&str, DataError> {
            tokens.next().ok_or_else(|| DataError::MalformedMapScript {
                row_index,
                reason: format!("unexpected EOF reading `{field_name}`"),
            })
        };
        let parse_i32 = |raw: &str, field_name: &str| -> Result<i32, DataError> {
            raw.parse::<i32>().map_err(|_| DataError::MalformedMapScript {
                row_index,
                reason: format!("invalid integer `{raw}` for `{field_name}`"),
            })
        };

        let m_strCode = next_tok("m_strCode")?.to_string();
        let m_strFileName = next_tok("m_strFileName")?.to_string();
        let m_nMapType = parse_i32(next_tok("m_nMapType")?, "m_nMapType")?;
        // Token 4 writes `+0x094 m_nMapClass` BEFORE `m_nLayerNum` (`.c:177472`)!
        let m_nMapClass = parse_i32(next_tok("m_nMapClass")?, "m_nMapClass")?;
        let m_nLayerNum = parse_i32(next_tok("m_nLayerNum")?, "m_nLayerNum")?;
        let m_nRaceVillageCode =
            parse_i32(next_tok("m_nRaceVillageCode")?, "m_nRaceVillageCode")?;
        let m_nMonsterSetFileNum =
            parse_i32(next_tok("m_nMonsterSetFileNum")?, "m_nMonsterSetFileNum")?;
        let m_nRadius = parse_i32(next_tok("m_nRadius")?, "m_nRadius")?;
        let m_nLevelLimit = parse_i32(next_tok("m_nLevelLimit")?, "m_nLevelLimit")?;
        let m_nUpLevelLim = parse_i32(next_tok("m_nUpLevelLim")?, "m_nUpLevelLim")?;
        let m_nPotionLim = parse_i32(next_tok("m_nPotionLim")?, "m_nPotionLim")?;
        let pvp_mask = next_tok("m_nRacePvpUsable")?.as_bytes();
        if pvp_mask.len() < 3 {
            return Err(DataError::MalformedMapScript {
                row_index,
                reason: "m_nRacePvpUsable mask must be at least 3 ASCII digits".to_string(),
            });
        }
        let m_nRacePvpUsable = [
            i32::from(pvp_mask[0].wrapping_sub(b'0')),
            i32::from(pvp_mask[1].wrapping_sub(b'0')),
            i32::from(pvp_mask[2].wrapping_sub(b'0')),
        ];

        out.push(_map_fld {
            m_dwIndex: row_index as u32,
            m_strCode,
            m_strFileName,
            m_nMapType,
            m_nLayerNum,
            m_nRaceVillageCode,
            m_nMonsterSetFileNum,
            m_nMapClass,
            m_nRadius,
            m_nLevelLimit,
            m_nUpLevelLim,
            m_nPotionLim,
            m_nRacePvpUsable,
        });
    }

    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    use zs_protocol::write_fixed_cstr;

    #[test]
    fn case_safe_key_normalization_handles_windows_and_linux_paths() {
        assert_eq!(
            CaseSafeFs::normalize_rel_key(".\\script\\baTteryItem.dat"),
            "script/batteryitem.dat"
        );
        assert_eq!(
            CaseSafeFs::normalize_rel_key("./Map/MAPDATA.DAT"),
            "map/mapdata.dat"
        );
    }

    #[test]
    fn record_data_parses_12b_header_and_indexes_base_fld_codes() {
        let mut blob = Vec::new();
        blob.extend_from_slice(&2i32.to_le_bytes());
        blob.extend_from_slice(&4i32.to_le_bytes());
        blob.extend_from_slice(&68i32.to_le_bytes());

        for (idx, code) in [(0u32, "iyyyy01"), (1u32, "izbbb00")] {
            blob.extend_from_slice(&idx.to_le_bytes());
            blob.extend_from_slice(&write_fixed_cstr::<64>(code));
        }

        let table = CRecordData::LoadRecordData_FromBytes("TestItem.dat", &blob, Some(68)).unwrap();
        assert_eq!(table.record_count(), 2);
        let (found_idx, _) = table.GetRecordByCode("IZBBB00").unwrap();
        assert_eq!(found_idx, 1);
    }

    #[test]
    fn a_repeated_code_means_its_first_row_and_the_exact_case_comes_first() {
        let codes = ["00000", "0a", "0A", "00000"];
        let mut blob = Vec::new();
        for n in [codes.len() as i32, 2, 68] {
            blob.extend_from_slice(&n.to_le_bytes());
        }
        for (idx, code) in codes.iter().enumerate() {
            blob.extend_from_slice(&(idx as u32).to_le_bytes());
            blob.extend_from_slice(&write_fixed_cstr::<64>(code));
        }
        let table = CRecordData::LoadRecordData_FromBytes("Test.dat", &blob, Some(68)).unwrap();
        let row = |code| table.GetRecordByCode(code).map(|(i, _)| i);
        assert_eq!(row("00000"), Some(0));
        assert_eq!(row("0a"), Some(1));
        assert_eq!(row("0A"), Some(2));
    }

    #[test]
    fn map_data_spt_parser_honors_out_of_order_map_class_token() {
        let spt = "HeaderRow Ignored\n* NeutralB NeutralB 0 0 1 0 1 7 1 -1 20000 100\n* Elan Elan 0 1 1 100 1 7 45 -1 20500 111\n";
        let maps = parse_map_data_spt(spt).unwrap();
        assert_eq!(maps.len(), 2);
        assert_eq!(maps[0].m_strCode, "NeutralB");
        assert_eq!(maps[0].m_nMapClass, 0);
        assert_eq!(maps[0].m_nRacePvpUsable, [1, 0, 0]);
        assert_eq!(maps[1].m_dwIndex, 1);
        assert_eq!(maps[1].m_nMapClass, 1);
        assert_eq!(maps[1].m_nLevelLimit, 45);
        assert_eq!(maps[1].m_nRacePvpUsable, [1, 1, 1]);
    }

    #[test]
    fn ini_and_ext_dummy_parsers_handle_comments_and_transforms() {
        let ini_txt = "[Server Rate]\nPlayerExpRate = 3.5 ; custom\n[Premium PCRoom Rate]\nPvpPointRate  = 1.75\n";
        let doc = IniDocument::parse(ini_txt);
        let rates = _server_rate_ini_data::from_ini(&doc);
        assert!((rates.PlayerExpRate - 3.5).abs() < 1e-5);
        assert!((rates.PremiumPvpPointRate - 1.75).abs() < 1e-5);

        let spt_txt = "script_begin\n[HelperObjectBegin]\n*dpgoto_hq -40 -37 -35 40 37 35\n-node_tm\n1 0 0 0\n0 1 0 0\n0 0 1 0\n-3806 762 -2872 1\n[HelperObjectEnd]\nscript_end\n";
        let ext = CExtDummy::LoadExtDummy_FromStr(spt_txt);
        assert_eq!(ext.mNum(), 1);
        let world_center = ext.GetWorldFromLocal(0, [0.0, 0.0, 0.0]).unwrap();
        assert_eq!(world_center, [-3806.0, 762.0, -2872.0]);
        assert!(ext.IsInBBox(0, [-3800.0, 760.0, -2870.0]));
        assert!(!ext.IsInBBox(0, [0.0, 0.0, 0.0]));

        let dp = CDummyPosTable::LoadDummyPosition_FromStr(spt_txt, "*dp");
        assert_eq!(dp.m_pDumPos.len(), 1);
        assert_eq!(dp.m_pDumPos[0].m_szCode, "dpgoto_hq");
        assert_eq!(dp.m_pDumPos[0].m_wLineIndex, 0);
    }

    #[test]
    fn live_rf_bin_data_file_init_loads_all_66_tables_if_present() {
        let live_rf_bin = Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .unwrap()
            .parent()
            .unwrap()
            .parent()
            .unwrap()
            .join("RFO_AoP_415/Server/Zoneserver/RF_Bin");
        if !live_rf_bin.exists() {
            return;
        }
        let vfs = CaseSafeFs::build(&live_rf_bin).unwrap();
        let tables = GameDataTables::DataFileInit(&vfs).unwrap();
        let summary = tables.summary();
        assert_eq!(tables.m_tblItemData.len(), 37);
        assert_eq!(tables.m_tblEffectData.len(), 4);
        assert!(summary.table_count >= 65);
        assert!(summary.monster_records >= 1900);
        assert!(summary.item_records > 20_000);
    }
}
