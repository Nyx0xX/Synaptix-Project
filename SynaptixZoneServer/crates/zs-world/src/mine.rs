//! Ore veins of a map: `_res_dummy` (`.c:170543`, `.c:170690`) and `CMapData::_LoadResource`
//! (`.c:168808`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::{CDummyPosTable, _dummy_position};

use crate::CMapData;

/// `GetResDummySector` for veins without rings.
pub const SECTOR_WHOLE: u8 = 100;
/// Shortest and longest dig of the three ring grades, in milliseconds (`.c:170712`).
const DELAY: [[u32; 2]; 3] = [[10_000, 16_000], [18_000, 24_000], [26_000, 30_000]];

/// One ore vein. The number in the packets is its place in [`CMapData::m_pResDummy`].
#[derive(Debug, Clone)]
pub struct _res_dummy {
    pub dummy: _dummy_position,
    /// 0 rich vein (`*0dr`), 1 middle (`*1dr`), 2 poor (`*2dr`, cannot be dug by hand).
    pub m_byQualityGrade: u8,
    /// Which delay grade each of the three rings has at the moment.
    pub m_byGrade: [u8; 3],
}

impl _res_dummy {
    /// Native: `SetRangeGrade`: deals the three delay grades over the rings. Every 30 minutes.
    pub fn SetRangeGrade(&mut self, start: u32, swap: bool) {
        if self.m_byQualityGrade == 0 {
            let start = (start % 3) as usize;
            self.m_byGrade[start] = 0;
            self.m_byGrade[(start + 1) % 3] = 1 + u8::from(swap);
            self.m_byGrade[(start + 2) % 3] = 1 + u8::from(!swap);
        }
    }

    /// Native: `GetDelay` (`.c:101225`) at the normal mining rate.
    pub fn GetDelay(&self, sector: u8, random: u32) -> u32 {
        match (self.m_byQualityGrade, self.m_byGrade.get(usize::from(sector))) {
            (0, Some(grade)) => {
                let [least, most] = DELAY[usize::from(*grade).min(2)];
                least + random % (most - least)
            }
            (1, _) => 30_000,
            _ => 300_000,
        }
    }
}

impl CMapData {
    /// The veins of the map script: all rich ones first, then middle, then poor.
    pub(crate) fn load_resource_dummies(
        spt: &str,
        to_world: impl Fn(&CMapData, &mut _dummy_position),
        map: &mut CMapData,
    ) {
        for (quality, prefix) in (0..).zip(["*0dr", "*1dr", "*2dr"]) {
            for mut dummy in CDummyPosTable::LoadDummyPosition_FromStr(spt, prefix).m_pDumPos {
                to_world(map, &mut dummy);
                map.m_pResDummy.push(_res_dummy {
                    dummy,
                    m_byQualityGrade: quality,
                    m_byGrade: [0, 1, 2],
                });
            }
        }
    }

    /// Native: `GetResDummySector` (`.c:169340`): the innermost ring around the vein that holds
    /// the place, or `None` outside.
    pub fn GetResDummySector(&self, vein: usize, pos: [f32; 3]) -> Option<u8> {
        let vein = self.m_pResDummy.get(vein)?;
        let line = usize::from(vein.dummy.m_wLineIndex);
        if !self.m_Dummy.IsInBBox(line, pos) {
            return None;
        }
        if vein.m_byQualityGrade != 0 {
            return Some(SECTOR_WHOLE);
        }
        let local = self.m_Dummy.GetLocalFromWorld(line, pos)?;
        // Rings of a third, two thirds and all of the area.
        [(1.0f32 / 3.0).sqrt(), (2.0f32 / 3.0).sqrt(), 1.0]
            .iter()
            .position(|scale| {
                [0, 2].iter().all(|&i| {
                    let (min, max) =
                        (vein.dummy.m_zLocalMin[i] as f32, vein.dummy.m_zLocalMax[i] as f32);
                    let half = (max - min) / 2.0;
                    (local[i] - (min + half)).abs() <= half * scale
                })
            })
            .map(|ring| ring as u8)
    }
}
