//! Map companion script & binary table loaders:
//! - `CExtDummy::LoadExtDummy` @ `0x140424040` (`.c:554767-554932`, `<map>.spt` & `<map>EXT.spt`)
//! - `CDummyPosTable::LoadDummyPosition` @ `0x14012C070` (`.c:170932-171024`)
//! - `_portal_fld` (`376 B`, `0x178`, `.h:21831-21842`)
//! - `_mon_block_fld` (`1444 B`, `0x5A4`, `.h:21821-21828`)
//! - `_mon_active_fld` (`92 B`, `0x5C`, `.h:21789-21797`)

use zs_protocol::read_fixed_cstr;

use crate::{DataError, _base_fld};

pub const IDENTITY_MAT4: [[f32; 4]; 4] = [
    [1.0, 0.0, 0.0, 0.0],
    [0.0, 1.0, 0.0, 0.0],
    [0.0, 0.0, 1.0, 0.0],
    [0.0, 0.0, 0.0, 1.0],
];

/// Native: `Vector3fTransform` @ `0x140430490` (`.c:562620-562636`).
/// Row-vector affine transform `[x, y, z, 1] * M`.
#[inline]
pub fn Vector3fTransform(pt: [f32; 3], mat: &[[f32; 4]; 4]) -> [f32; 3] {
    let [x, y, z] = pt;
    [
        x * mat[0][0] + y * mat[1][0] + z * mat[2][0] + mat[3][0],
        x * mat[0][1] + y * mat[1][1] + z * mat[2][1] + mat[3][1],
        x * mat[0][2] + y * mat[1][2] + z * mat[2][2] + mat[3][2],
    ]
}

/// Native: `MatrixInvert` @ `0x14042F680` (`.c:562098-562186`) for affine 4x4 `[*, *, *, 0/1]` matrices.
pub fn MatrixInvert(src: &[[f32; 4]; 4]) -> Option<[[f32; 4]; 4]> {
    if (src[3][3] - 1.0).abs() > 0.001
        || src[0][3].abs() > 0.001
        || src[1][3].abs() > 0.001
        || src[2][3].abs() > 0.001
    {
        return None;
    }

    let c00 = src[1][1] * src[2][2] - src[1][2] * src[2][1];
    let c10 = src[1][0] * src[2][2] - src[2][0] * src[1][2];
    let c20 = src[1][0] * src[2][1] - src[2][0] * src[1][1];
    let det = c00 * src[0][0] - c10 * src[0][1] + c20 * src[0][2];
    if det.abs() <= f32::EPSILON {
        return None;
    }
    let inv_det = 1.0 / det;

    let mut dst = [[0.0f32; 4]; 4];
    dst[0][0] = c00 * inv_det;
    dst[0][1] = -(src[0][1] * src[2][2] - src[0][2] * src[2][1]) * inv_det;
    dst[0][2] = (src[0][1] * src[1][2] - src[0][2] * src[1][1]) * inv_det;
    dst[0][3] = 0.0;

    dst[1][0] = -(src[2][2] * src[1][0] - src[1][2] * src[2][0]) * inv_det;
    dst[1][1] = (src[2][2] * src[0][0] - src[0][2] * src[2][0]) * inv_det;
    dst[1][2] = -(src[1][2] * src[0][0] - src[0][2] * src[1][0]) * inv_det;
    dst[1][3] = 0.0;

    dst[2][0] = c20 * inv_det;
    dst[2][1] = -(src[0][0] * src[2][1] - src[0][1] * src[2][0]) * inv_det;
    dst[2][2] = (src[1][1] * src[0][0] - src[0][1] * src[1][0]) * inv_det;
    dst[2][3] = 0.0;

    dst[3][0] = -(dst[1][0] * src[3][1] + src[3][0] * dst[0][0] + dst[2][0] * src[3][2]);
    dst[3][1] = -(src[3][0] * dst[0][1] + src[3][1] * dst[1][1] + dst[2][1] * src[3][2]);
    dst[3][2] = -(src[3][0] * dst[0][2] + src[3][1] * dst[1][2] + dst[2][2] * src[3][2]);
    dst[3][3] = 1.0;

    Some(dst)
}

/// Native: `struct _EXT_DUMMY` (`sizeof == 208`) @ `.c:554823-554903`
#[derive(Debug, Clone, PartialEq)]
pub struct _EXT_DUMMY {
    pub mName: String,
    pub mID: i32,
    pub mFlag: u32,
    pub mdwArgv: [u32; 3],
    pub mBBmin: [f32; 3],
    pub mBBmax: [f32; 3],
    pub mMat: [[f32; 4]; 4],
    pub mInvMat: [[f32; 4]; 4],
}

impl Default for _EXT_DUMMY {
    fn default() -> Self {
        Self {
            mName: String::new(),
            mID: 0,
            mFlag: 0,
            mdwArgv: [0; 3],
            mBBmin: [0.0; 3],
            mBBmax: [0.0; 3],
            mMat: IDENTITY_MAT4,
            mInvMat: IDENTITY_MAT4,
        }
    }
}

/// Native: `class CExtDummy` (`LoadExtDummy` @ `0x140424040`, `.c:554767-554932`)
#[derive(Debug, Clone, Default, PartialEq)]
pub struct CExtDummy {
    pub mDummy: Vec<_EXT_DUMMY>,
}

impl CExtDummy {
    /// Parses `<map>.spt` or `<map>EXT.spt` text matching `CExtDummy::LoadExtDummy` (`0x140424040`).
    pub fn LoadExtDummy_FromStr(text: &str) -> Self {
        let mut cleaned_lines = Vec::new();
        for line in text.lines() {
            let line = match line.find(';') {
                Some(idx) => &line[..idx],
                None => line,
            };
            cleaned_lines.push(line);
        }
        let joined = cleaned_lines.join("\n");
        let mut tokens = joined.split_whitespace().peekable();

        // Advance until `script_begin` (`.c:554808`)
        let mut found_begin = false;
        for tok in tokens.by_ref() {
            if tok.eq_ignore_ascii_case("script_begin") {
                found_begin = true;
                break;
            }
        }
        if !found_begin {
            return Self::default();
        }

        let mut dummies = Vec::new();
        while let Some(tok) = tokens.next() {
            if tok.eq_ignore_ascii_case("script_end") {
                break;
            }
            let Some(raw_name) = tok.strip_prefix('*') else {
                continue;
            };

            let mut d = _EXT_DUMMY {
                mName: raw_name.to_ascii_lowercase(),
                ..Default::default()
            };

            for slot in &mut d.mBBmin {
                if let Some(t) = tokens.next() {
                    *slot = t.parse::<f32>().unwrap_or(0.0);
                }
            }
            for slot in &mut d.mBBmax {
                if let Some(t) = tokens.next() {
                    *slot = t.parse::<f32>().unwrap_or(0.0);
                }
            }

            while let Some(&peek) = tokens.peek() {
                if peek.starts_with('*') || peek.eq_ignore_ascii_case("script_end") {
                    break;
                }
                let attr = tokens.next().unwrap_or_default();
                if attr.eq_ignore_ascii_case("-node_tm") {
                    for row in &mut d.mMat {
                        for cell in row {
                            if let Some(t) = tokens.next() {
                                *cell = t.parse::<f32>().unwrap_or(0.0);
                            }
                        }
                    }
                    d.mInvMat = MatrixInvert(&d.mMat).unwrap_or(IDENTITY_MAT4);
                } else if attr.eq_ignore_ascii_case("-id") {
                    if let Some(t) = tokens.next() {
                        d.mID = t.parse::<i32>().unwrap_or(0);
                    }
                } else if attr.eq_ignore_ascii_case("-music") {
                    d.mFlag |= 1;
                } else if attr.eq_ignore_ascii_case("-interior") {
                    d.mFlag |= 4;
                } else if attr.eq_ignore_ascii_case("-fog_color") {
                    d.mFlag |= 2;
                    let r = tokens
                        .next()
                        .and_then(|t| t.parse::<u32>().ok())
                        .unwrap_or(0)
                        & 0xFF;
                    let g = tokens
                        .next()
                        .and_then(|t| t.parse::<u32>().ok())
                        .unwrap_or(0)
                        & 0xFF;
                    let b = tokens
                        .next()
                        .and_then(|t| t.parse::<u32>().ok())
                        .unwrap_or(0)
                        & 0xFF;
                    d.mdwArgv[0] = 0xFF00_0000 | (r << 16) | (g << 8) | b;
                } else if attr.eq_ignore_ascii_case("-fog_start") {
                    if let Some(v) = tokens.next().and_then(|t| t.parse::<f32>().ok()) {
                        d.mdwArgv[1] = v.to_bits();
                    }
                } else if attr.eq_ignore_ascii_case("-fog_end") {
                    if let Some(v) = tokens.next().and_then(|t| t.parse::<f32>().ok()) {
                        d.mdwArgv[2] = v.to_bits();
                    }
                }
            }

            dummies.push(d);
        }

        Self { mDummy: dummies }
    }

    #[inline]
    pub fn mNum(&self) -> usize {
        self.mDummy.len()
    }

    /// Native: `CExtDummy::GetWorldFromLocal` @ `0x140423F50` (`.c:554713-554726`)
    pub fn GetWorldFromLocal(&self, line_index: usize, local_pt: [f32; 3]) -> Option<[f32; 3]> {
        let d = self.mDummy.get(line_index)?;
        Some(Vector3fTransform(local_pt, &d.mMat))
    }

    /// Native: `CExtDummy::GetLocalFromWorld` @ `0x140423FA0` (`.c:554729-554742`)
    pub fn GetLocalFromWorld(&self, line_index: usize, world_pt: [f32; 3]) -> Option<[f32; 3]> {
        let d = self.mDummy.get(line_index)?;
        Some(Vector3fTransform(world_pt, &d.mInvMat))
    }

    /// Native: `CExtDummy::IsInBBox` @ `0x140423ED0` (`.c:554694-554710`)
    pub fn IsInBBox(&self, line_index: usize, world_pt: [f32; 3]) -> bool {
        let Some(d) = self.mDummy.get(line_index) else {
            return false;
        };
        let local = Vector3fTransform(world_pt, &d.mInvMat);
        local[0] >= d.mBBmin[0]
            && local[0] <= d.mBBmax[0]
            && local[1] >= d.mBBmin[1]
            && local[1] <= d.mBBmax[1]
            && local[2] >= d.mBBmin[2]
            && local[2] <= d.mBBmax[2]
    }
}

/// Native: `struct _dummy_position` (`sizeof == 0x9C == 156`) @ `.c:170978-171014`, `169621-169726`
#[derive(Debug, Clone, Default, PartialEq)]
pub struct _dummy_position {
    pub m_szCode: String,
    pub m_wLineIndex: u16,
    pub m_zLocalMin: [i32; 3],
    pub m_zLocalMax: [i32; 3],
    pub m_fMin: [f32; 3],
    pub m_fMax: [f32; 3],
    pub m_fRT: [f32; 3],
    pub m_fLB: [f32; 3],
    pub m_fCenterPos: [f32; 3],
    pub m_fDirection: [f32; 3],
    pub m_bPosAble: bool,
}

/// Native: `class CDummyPosTable` (`LoadDummyPosition` @ `0x14012C070`, `.c:170932-171024`)
#[derive(Debug, Clone, Default, PartialEq)]
pub struct CDummyPosTable {
    pub m_pDumPos: Vec<_dummy_position>,
}

impl CDummyPosTable {
    /// Parses `<map>.spt` dummy tokens matching `prefix` (e.g., `"*dp"`, `"*dm"`, `"*ds"`, `"*0dr"`, `"*db"`, `"*dq"`, `"*sa"`),
    /// tracking `m_wLineIndex` across all `*` helper tokens up to `[HelperObjectEnd]` (`.c:170996-171020`).
    pub fn LoadDummyPosition_FromStr(text: &str, prefix: &str) -> Self {
        let mut out = Vec::new();
        let mut line_index: u16 = 0;
        let mut tokens = text.split_whitespace();

        while let Some(tok) = tokens.next() {
            if tok == "[HelperObjectEnd]" {
                break;
            }
            if let Some(code_rest) = tok.strip_prefix('*') {
                if tok.starts_with(prefix) {
                    let mut z_min = [0i32; 3];
                    let mut z_max = [0i32; 3];
                    for v in &mut z_min {
                        if let Some(t) = tokens.next() {
                            *v = t.parse::<i32>().unwrap_or(0);
                        }
                    }
                    for v in &mut z_max {
                        if let Some(t) = tokens.next() {
                            *v = t.parse::<i32>().unwrap_or(0);
                        }
                    }
                    out.push(_dummy_position {
                        m_szCode: code_rest.to_ascii_lowercase(),
                        m_wLineIndex: line_index,
                        m_zLocalMin: z_min,
                        m_zLocalMax: z_max,
                        ..Default::default()
                    });
                }
                line_index = line_index.saturating_add(1);
            }
        }

        Self { m_pDumPos: out }
    }

    pub fn GetRecordByCode(&self, code: &str) -> Option<&_dummy_position> {
        let needle = code.trim().to_ascii_lowercase();
        self.m_pDumPos.iter().find(|d| d.m_szCode == needle)
    }
}

/// Native: `struct _consume_item_list` (`sizeof == 12`, `char m_itmCode[8]` + `int m_nCount`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _consume_item_list {
    pub m_strItemCode: String,
    pub m_nConsumeCount: i32,
}

/// Native: `struct _portal_fld : _base_fld` (`sizeof == 376`, `0x178`) @ `.h:21831-21842`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _portal_fld {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strLinkMapCode: String,
    pub m_strLinkPortalCode: String,
    pub m_szMenu: String,
    pub m_bNeedConCheck: i32,
    pub m_nNeedChrLevel: i32,
    pub m_nUpLevelLim: i32,
    pub m_ConsumeItemList: [_consume_item_list; 3],
    pub m_nKind: i32,
    pub m_strUseRace: String,
}

impl _portal_fld {
    pub const SIZE: usize = 376;

    pub fn from_bytes(row: &[u8]) -> Result<Self, DataError> {
        if row.len() < Self::SIZE {
            return Err(DataError::RecordStrideMismatch {
                file: "-[PORTAL].dat".into(),
                expected: Self::SIZE,
                actual: row.len(),
            });
        }
        let base = _base_fld::from_row_prefix(row).unwrap_or_default();
        let mut consume = std::array::from_fn(|_| _consume_item_list::default());
        for (i, slot) in consume.iter_mut().enumerate() {
            let off = 272 + i * 12;
            slot.m_strItemCode = read_fixed_cstr(&row[off..off + 8]);
            slot.m_nConsumeCount =
                i32::from_le_bytes([row[off + 8], row[off + 9], row[off + 10], row[off + 11]]);
        }
        Ok(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_strLinkMapCode: read_fixed_cstr(&row[68..132]),
            m_strLinkPortalCode: read_fixed_cstr(&row[132..196]),
            m_szMenu: read_fixed_cstr(&row[196..260]),
            m_bNeedConCheck: i32::from_le_bytes([row[260], row[261], row[262], row[263]]),
            m_nNeedChrLevel: i32::from_le_bytes([row[264], row[265], row[266], row[267]]),
            m_nUpLevelLim: i32::from_le_bytes([row[268], row[269], row[270], row[271]]),
            m_ConsumeItemList: consume,
            m_nKind: i32::from_le_bytes([row[308], row[309], row[310], row[311]]),
            m_strUseRace: read_fixed_cstr(&row[312..376]),
        })
    }
}

/// Native: `struct _mon_block_fld::_dummy_info` (`sizeof == 68`) @ `.h:21814-21818`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_mon_block_fld_dummy_info`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _mon_block_fld_dummy_info {
    pub m_strDummyCode: String,
    pub m_dwSelectProp: u32,
}

/// Native: `struct _mon_block_fld : _base_fld` (`sizeof == 1444`, `0x5A4`) @ `.h:21821-21828`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _mon_block_fld {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_dwDummyNum: u32,
    pub m_DummyInfo: Vec<_mon_block_fld_dummy_info>,
    pub m_nMin: i32,
    pub m_nMob: i32,
    pub m_nMax: i32,
}

impl _mon_block_fld {
    pub const SIZE: usize = 1444;

    pub fn from_bytes(row: &[u8]) -> Result<Self, DataError> {
        if row.len() < Self::SIZE {
            return Err(DataError::RecordStrideMismatch {
                file: "-[BLOCK].dat".into(),
                expected: Self::SIZE,
                actual: row.len(),
            });
        }
        let base = _base_fld::from_row_prefix(row).unwrap_or_default();
        let raw_dummy_num = u32::from_le_bytes([row[68], row[69], row[70], row[71]]);
        let mut dummy_info = Vec::with_capacity(20);
        let mut effective_dummy_num = raw_dummy_num.min(20);

        for i in 0..20usize {
            let off = 72 + i * 68;
            let code = read_fixed_cstr(&row[off..off + 64]);
            let prop =
                u32::from_le_bytes([row[off + 64], row[off + 65], row[off + 66], row[off + 67]]);
            // Native `.c:168213-168224`: `"0"` sentinel truncates `m_dwDummyNum` cleanly!
            if (i as u32) < effective_dummy_num && (code == "0" || code.is_empty()) {
                effective_dummy_num = i as u32;
            }
            dummy_info.push(_mon_block_fld_dummy_info {
                m_strDummyCode: code,
                m_dwSelectProp: prop,
            });
        }

        Ok(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_dwDummyNum: effective_dummy_num,
            m_DummyInfo: dummy_info,
            m_nMin: i32::from_le_bytes([row[1432], row[1433], row[1434], row[1435]]),
            m_nMob: i32::from_le_bytes([row[1436], row[1437], row[1438], row[1439]]),
            m_nMax: i32::from_le_bytes([row[1440], row[1441], row[1442], row[1443]]),
        })
    }
}

/// Native: `struct _mon_active_fld : _base_fld` (`sizeof == 92`, `0x5C`) @ `.h:21789-21797`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _mon_active_fld {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_dwRegenTime: u32,
    pub m_dwRegenLimNum: u32,
    pub m_dwRegenProp: u32,
    pub m_dwRegenMinNum: u32,
    pub m_dwStdKill: u32,
    pub m_dwRegenMaxNum: u32,
}

impl _mon_active_fld {
    pub const SIZE: usize = 92;

    pub fn from_bytes(row: &[u8]) -> Result<Self, DataError> {
        if row.len() < Self::SIZE {
            return Err(DataError::RecordStrideMismatch {
                file: "<block>.dat".into(),
                expected: Self::SIZE,
                actual: row.len(),
            });
        }
        let base = _base_fld::from_row_prefix(row).unwrap_or_default();
        Ok(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_dwRegenTime: u32::from_le_bytes([row[68], row[69], row[70], row[71]]),
            m_dwRegenLimNum: u32::from_le_bytes([row[72], row[73], row[74], row[75]]),
            m_dwRegenProp: u32::from_le_bytes([row[76], row[77], row[78], row[79]]),
            m_dwRegenMinNum: u32::from_le_bytes([row[80], row[81], row[82], row[83]]),
            m_dwStdKill: u32::from_le_bytes([row[84], row[85], row[86], row[87]]),
            m_dwRegenMaxNum: u32::from_le_bytes([row[88], row[89], row[90], row[91]]),
        })
    }
}
