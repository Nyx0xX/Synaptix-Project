//! Gifts for the players of a PC room: `script/PcRoom.dat` and two sections of `WorldSystem.ini`.

use crate::ini::IniDocument;
use crate::{CRecordData, CaseSafeFs};

/// `_PcRoom_fld` (`.h:32270`).
#[derive(Debug, Clone, PartialEq, Default)]
pub struct PcRoomRow {
    /// The class (two letters) and the level (two digits).
    pub code: String,
    /// Up to ten item codes of which one may be taken, and how many of it.
    pub choice: Vec<(Vec<String>, i32)>,
    /// Always given.
    pub fixed: Vec<(String, i32)>,
}

#[derive(Debug, Clone, PartialEq, Default)]
pub struct PcRoomGifts {
    /// `[PcBang Favor] USE` (`.c:458680`).
    pub favor: bool,
    pub rows: Vec<PcRoomRow>,
    /// `[Buddha Event]` (`.c:346942`): switched on, take the goods back, and the goods: given,
    /// for the exchange, and two that are only taken back.
    pub event: bool,
    pub event_delete: bool,
    pub event_items: [String; 4],
}

const ROW_LEN: usize = 676;

impl PcRoomRow {
    fn decode(row: &[u8]) -> Option<Self> {
        let text = |at: usize, len: usize| {
            let raw = row.get(at..at + len)?;
            let end = raw.iter().position(|b| *b == 0).unwrap_or(len);
            Some(String::from_utf8_lossy(&raw[..end]).to_ascii_lowercase())
        };
        let number = |at: usize| Some(i32::from_le_bytes(row.get(at..at + 4)?.try_into().ok()?));
        let choice = |k: usize| {
            let at = 136 + 84 * k;
            Some(((0..10).map(|j| text(at + 8 * j, 8)).collect::<Option<_>>()?, number(at + 80)?))
        };
        Some(Self {
            code: text(4, 64)?,
            choice: (0..5).map(choice).collect::<Option<_>>()?,
            fixed: (0..10)
                .map(|k| Some((text(556 + 12 * k, 8)?, number(564 + 12 * k)?)))
                .collect::<Option<_>>()?,
        })
    }
}

impl PcRoomGifts {
    pub fn load(vfs: &CaseSafeFs) -> Self {
        let doc = IniDocument::from_vfs(vfs, "Initialize/WorldSystem.ini").unwrap_or_default();
        let table = vfs
            .read_bytes("script/PcRoom.dat")
            .ok()
            .and_then(|raw| CRecordData::LoadRecordData_FromBytes("PcRoom.dat", &raw, Some(ROW_LEN)).ok());
        let rows = table.map_or_else(Vec::new, |t| {
            (0..t.record_count()).filter_map(|i| PcRoomRow::decode(t.GetRecord(i)?)).collect()
        });
        const EVENT: &str = "Buddha Event";
        let item = |key| doc.get_str(EVENT, key).unwrap_or_default().trim().to_ascii_lowercase();
        Self {
            favor: doc.get_str("PcBang Favor", "USE").is_some_and(|v| v != "FALSE"),
            rows,
            event: doc.get_str(EVENT, "Enable") == Some("TRUE"),
            event_delete: doc.get_str(EVENT, "Delete").is_none_or(|v| v == "TRUE"),
            event_items: ["GiveItem", "ExchangeItem", "DeleteItem1", "DeleteItem2"].map(item),
        }
    }
}
