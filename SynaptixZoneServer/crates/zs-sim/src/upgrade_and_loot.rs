//! M4 Item Upgrade (`+1..+7` + Talics & Jewels), Downgrade (Restoration Talic),
//! and 5,064-slot `CItemBox` Ground Loot Arena (`CreateItemBox`, Throw, Pickup, TTL).
//!
//! Every bitpacking mask and `11 x 7` probability matrix is decoded 1:1 from
//! `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`, `.c:46534-46632`,
//! `.c:88724-89850`, `.c:158314-158544`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::item_wire::{
    _CHRID, _STORAGE_POS_INDIV, 
    _itembox_create_zocl, _itembox_destroy_zocl,
    _itembox_take_add_result_zocl, _itembox_take_new_result_zocl, _itembox_take_request_clzo,
    _throw_storage_result_zocl,
};

use crate::chipwar::{BOX_OF_KEEPER, BOX_OF_STONE};
use crate::inventory::{
    INVALID_ITEM_SERIAL, MAX_OVERLAP_STACK, STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP,
    STORAGE_POS_INVEN, _STORAGE_LIST_db_con,
};
use crate::{CMainThread, ClientGateCommand};

pub const EMPTY_UPT_INFO: u32 = 0x0FFF_FFFF;
pub const MAX_ITEMBOX: usize = 5064;
pub const ITEMBOX_OWNER_LOCK_TICKS: u64 = 400; // 20s @ 20 Hz
pub const ITEMBOX_EXPIRE_TICKS: u64 = 2400; // 120s @ 20 Hz
pub const MAX_LOOT_PICKUP_DIST: f32 = 100.0;

/// Native `s_dwItemUpgSucRate[11][7]` decoded from x64 QWORD constants in
/// `CPlayer::pc_UpgradeItem` @ `0x14007BA10` (`.c:88955-88999`).
pub const S_DW_ITEM_UPG_SUC_RATE: [[u32; 7]; 11] = [
    [1000, 750, 500, 250, 100, 50, 0], // Grade 0 (Normal / White)
    [1000, 750, 500, 250, 100, 50, 0], // Grade 1 (Intense / Type B)
    [1000, 750, 500, 250, 100, 50, 0], // Grade 2 (Purple / Type A)
    [1000, 750, 500, 250, 100, 50, 0], // Grade 3 (Orange / Type C)
    [328, 246, 164, 82, 49, 16, 0],    // Grade 4 (Relic)
    [640, 480, 320, 160, 96, 32, 0],   // Grade 5 (Set / Rare)
    [512, 384, 256, 128, 77, 26, 0],   // Grade 6
    [410, 307, 205, 102, 61, 20, 0],   // Grade 7
    [800, 600, 400, 200, 120, 40, 0],  // Grade 8 (Leon / Hora)
    [262, 197, 131, 66, 39, 13, 0],    // Grade 9
    [210, 157, 105, 52, 31, 10, 0],    // Grade 10
];

/// Native `s_dwItemMissRate[11][7]` (destruction rate out of `10,000` on upgrade failure)
/// @ `.c:89012-89054`.
pub const S_DW_ITEM_MISS_RATE: [[u32; 7]; 11] = [
    [0, 0, 0, 0, 1600, 3200, 6400],
    [0, 0, 1200, 1600, 3000, 4400, 6800],
    [0, 0, 0, 1000, 2250, 3500, 5750],
    [0, 750, 1125, 1500, 2375, 3250, 4625],
    [2400, 3940, 6170, 6790, 7470, 8220, 9040],
    [7000, 7700, 8470, 9320, 10000, 10000, 10000],
    [4900, 6160, 7620, 8390, 9220, 10000, 10000],
    [3430, 4930, 6860, 7550, 8300, 9130, 10000],
    [10000, 10000, 10000, 10000, 10000, 10000, 10000],
    [1680, 3150, 5560, 6110, 6720, 7400, 8140],
    [1180, 2520, 5000, 5500, 6050, 6660, 7320],
];

/// Native `s_dwTalikMissRate[11][7]` (all-Talic wipe rate out of `10,000` when item survives)
/// @ `.c:89055-89097`.
pub const S_DW_TALIK_MISS_RATE: [[u32; 7]; 11] = [
    [0, 0, 0, 0, 2000, 4000, 8000],
    [0, 0, 2400, 3200, 6000, 8800, 9500],
    [0, 0, 0, 2000, 4500, 7000, 9500],
    [0, 3000, 4500, 6000, 9500, 9500, 9500],
    [0, 7300, 9500, 9500, 9500, 9500, 9500],
    [0, 4300, 6400, 8600, 9500, 9500, 9500],
    [0, 5100, 7600, 9500, 9500, 9500, 9500],
    [0, 6100, 9100, 9500, 9500, 9500, 9500],
    [0, 3600, 5400, 7200, 9500, 9500, 9500],
    [0, 8700, 9500, 9500, 9500, 9500, 9500],
    [0, 9500, 9500, 9500, 9500, 9500, 9500],
];

/// Native: `GetBitAfterSetLimSocket` @ `0x140018F00` (RVA `0x18F00`, `.c:46620-46632`).
#[inline]
pub fn GetBitAfterSetLimSocket(byLimSocketNum: u8) -> u32 {
    (u32::from(byLimSocketNum.min(7)) << 28) | EMPTY_UPT_INFO
}

/// Native: `GetItemUpgLimSocket` @ `0x140018D20` (RVA `0x18D20`, `.c:46562-46577`).
#[inline]
pub fn GetItemUpgLimSocket(dwLvBit: u32) -> u8 {
    if dwLvBit != 0 {
        ((dwLvBit >> 28) & 0x0F).min(7) as u8
    } else {
        0
    }
}

/// Native: `GetItemUpgedLv` @ `0x140018C90` (RVA `0x18C90`, `.c:46534-46561`).
#[inline]
pub fn GetItemUpgedLv(dwLvBit: u32) -> u8 {
    if dwLvBit == 0 {
        return 0;
    }
    let mut lv = 0u8;
    for g in 0..7u32 {
        if ((dwLvBit >> (4 * g)) & 0x0F) == 0x0F {
            break;
        }
        lv += 1;
    }
    lv
}

/// Native: `GetTalikFromSocket` @ `0x140018D70` (RVA `0x18D70`, `.c:46578-46593`).
#[inline]
pub fn GetTalikFromSocket(dwLvBit: u32, bySocketIndex: u8) -> u8 {
    if dwLvBit != 0 && bySocketIndex < 7 {
        ((dwLvBit >> (4 * u32::from(bySocketIndex))) & 0x0F) as u8
    } else {
        0x0F
    }
}

/// Native: `GetBitAfterUpgrade` @ `0x140018DD0` (RVA `0x18DD0`, `.c:46594-46606`).
#[inline]
pub fn GetBitAfterUpgrade(dwCurBit: u32, byTalikCode: u8, byCurLv: u8) -> u32 {
    if byCurLv >= 7 {
        return dwCurBit;
    }
    let shift = 4 * u32::from(byCurLv);
    let cleared = dwCurBit & !(0x0Fu32 << shift);
    cleared | (u32::from(byTalikCode & 0x0F) << shift)
}

/// Native: `GetBitAfterDowngrade` @ `0x140018E90` (RVA `0x18E90`, `.c:46607-46619`).
#[inline]
pub fn GetBitAfterDowngrade(dwCurBit: u32, byCurLv: u8) -> u32 {
    if byCurLv == 0 || byCurLv > 7 {
        return dwCurBit;
    }
    let shift = 4 * u32::from(byCurLv - 1);
    dwCurBit | (0x0Fu32 << shift)
}

/// Deterministic Xorshift64* PRNG for simulation tick upgrade rolls & reproducible unit tests.
#[derive(Debug, Clone)]
pub struct UpgradeRng {
    state: u64,
}

impl UpgradeRng {
    pub fn new(seed: u64) -> Self {
        Self {
            state: if seed == 0 { 0x9E37_79B9_7F4A_7C15 } else { seed },
        }
    }

    #[inline]
    pub fn next_u32(&mut self) -> u32 {
        let mut x = self.state;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        self.state = x;
        ((x.wrapping_mul(0x2545_F491_4F6C_DD1D)) >> 32) as u32
    }
}

/// Native: `class CItemBox` (`g_ItemBox[5064]` @ `.c:158431-158544`).
#[derive(Debug, Clone)]
pub struct CItemBox {
    pub m_wBoxIndex: u16,
    pub m_bLive: bool,
    pub m_Item: _STORAGE_LIST_db_con,
    pub m_wMapIndex: u16,
    pub m_wMapLayer: u16,
    pub m_fCurPos: [f32; 3],
    pub m_dwOwnerSerial: u32,
    pub m_wOwnerIndex: u16,
    pub m_idThrower: _CHRID,
    pub m_byThrowerRaceCode: u8,
    pub m_byCreateCode: u8,
    pub m_byStateCode: u8,
    pub m_bHide: bool,
    pub m_u64OwnerUnlockTick: u64,
    pub m_u64ExpireTick: u64,
}

impl CItemBox {
    pub fn empty(index: u16) -> Self {
        Self {
            m_wBoxIndex: index,
            m_bLive: false,
            m_Item: _STORAGE_LIST_db_con::default(),
            m_wMapIndex: 0,
            m_wMapLayer: 0,
            m_fCurPos: [0.0; 3],
            m_dwOwnerSerial: u32::MAX,
            m_wOwnerIndex: u16::MAX,
            m_idThrower: _CHRID::default(),
            m_byThrowerRaceCode: 0xFF,
            m_byCreateCode: 0,
            m_byStateCode: 0,
            m_bHide: false,
            m_u64OwnerUnlockTick: 0,
            m_u64ExpireTick: 0,
        }
    }

    /// Native: `CItemBox::IsTakeRight`
    #[inline]
    pub fn IsTakeRight(&self, taker_serial: u32, cur_tick: u64) -> bool {
        self.m_byStateCode != 0
            || self.m_dwOwnerSerial == u32::MAX
            || self.m_dwOwnerSerial == taker_serial
            || cur_tick >= self.m_u64OwnerUnlockTick
    }

    pub fn to_create_packet(&self) -> _itembox_create_zocl {
        _itembox_create_zocl {
            byItemTableCode: self.m_Item.m_byTableCode,
            wItemRecIndex: self.m_Item.m_wItemIndex,
            byAmount: self.m_Item.m_dwDur.min(255) as u8,
            wBoxIndex: self.m_wBoxIndex,
            dwOwerSerial: self.m_dwOwnerSerial,
            idDumber: self.m_idThrower,
            byState: self.m_byStateCode,
            zPos: float_to_short3(self.m_fCurPos),
            byThrowerRace: self.m_byThrowerRaceCode,
        }
    }
}

#[inline]
fn dist3(a: [f32; 3], b: [f32; 3]) -> f32 {
    let dx = a[0] - b[0];
    let dy = a[1] - b[1];
    let dz = a[2] - b[2];
    (dx * dx + dy * dy + dz * dz).sqrt()
}

impl CMainThread {
    /// Computes native upgrade success threshold out of `100,000` (`0x186A0`).
    /// Native: `CreateItemBox` @ `0x14010F840` (`CItemBox::SendMsg_Create` @ `0x14010F3D0`, `[3, 20]`).
    #[allow(clippy::too_many_arguments)]
    pub fn CreateItemBox(
        &mut self,
        item: _STORAGE_LIST_db_con,
        owner_slot: Option<u16>,
        owner_serial: Option<u32>,
        thrower: _CHRID,
        thrower_race: u8,
        create_code: u8,
        map_index: u16,
        pos: [f32; 3],
        b_hide: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<u16> {
        // The box lies on the layer of whoever dropped it.
        let at = usize::from(thrower.wIndex);
        let layer = match thrower.byID {
            0 => self.players.get(at).map_or(0, |p| p.m_wMapLayer),
            1 => self.monsters.get(at).map_or(0, |m| m.m_wMapLayer),
            _ => 0,
        };
        self.CreateItemBox_OnLayer(
            item, owner_slot, owner_serial, thrower, thrower_race, create_code, map_index, layer,
            pos, b_hide, out,
        )
    }

    /// [`Self::CreateItemBox`] on a given layer of the map.
    #[allow(clippy::too_many_arguments)]
    pub(crate) fn CreateItemBox_OnLayer(
        &mut self,
        item: _STORAGE_LIST_db_con,
        owner_slot: Option<u16>,
        owner_serial: Option<u32>,
        thrower: _CHRID,
        thrower_race: u8,
        create_code: u8,
        map_index: u16,
        layer: u16,
        pos: [f32; 3],
        b_hide: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<u16> {
        let idx = self.m_ItemBoxes.iter().position(|b| !b.m_bLive)?;
        let box_idx = idx as u16;
        let now = self.tick_count;
        // Items of the war stay 60 s longer with the race that won them (`.c:158045`).
        let of_war = matches!(create_code, BOX_OF_STONE | BOX_OF_KEEPER);
        let longer = if of_war { 60_000 / self.cfg.tick_interval_ms.max(1) } else { 0 };
        let owned = owner_serial.is_some() || of_war;
        let owner_lock = if owned { now + ITEMBOX_OWNER_LOCK_TICKS + longer } else { now };
        let state_code = u8::from(!owned);
        let bx = CItemBox {
            m_wBoxIndex: box_idx,
            m_bLive: true,
            m_Item: item,
            m_wMapIndex: map_index,
            m_wMapLayer: layer,
            m_fCurPos: pos,
            m_dwOwnerSerial: owner_serial.unwrap_or(u32::MAX),
            m_wOwnerIndex: owner_slot.unwrap_or(u16::MAX),
            m_idThrower: thrower,
            m_byThrowerRaceCode: thrower_race,
            m_byCreateCode: create_code,
            m_byStateCode: state_code,
            m_bHide: b_hide,
            m_u64OwnerUnlockTick: owner_lock,
            m_u64ExpireTick: now + ITEMBOX_EXPIRE_TICKS + longer,
        };
        let pkt = bx.to_create_packet();
        self.m_ItemBoxes[idx] = bx;

        if b_hide {
            if let Some(oslot) = owner_slot {
                out.push(Self::frame_for_slot(oslot, pkt.encode()));
            }
        } else if let Some(cmd) = self.circle_report_for_map_pos(map_index, layer, pos, None, pkt.encode())
        {
            out.push(cmd);
        }
        Some(box_idx)
    }

    /// Periodic tick loop for `g_ItemBox[5064]` unlocking owner priority & expiring stale ground loot.
    pub fn OnLoop_ItemBoxes(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.tick_count;
        let mut expired: Vec<(u16, u16, u16, [f32; 3])> = Vec::new();
        let mut open: Vec<(u16, u16, [f32; 3], RfFrame)> = Vec::new();
        for bx in &mut self.m_ItemBoxes {
            if !bx.m_bLive {
                continue;
            }
            if bx.m_byStateCode == 0 && now >= bx.m_u64OwnerUnlockTick {
                bx.m_byStateCode = 1;
                // `[7, 1]`: anybody may take it now (`.c:158406`). The native state 2, ten seconds
                // before the end, only changes how the client draws the box.
                if !bx.m_bHide {
                    let mut body = bx.m_wBoxIndex.to_le_bytes().to_vec();
                    body.extend(bx.m_dwOwnerSerial.to_le_bytes());
                    body.push(bx.m_byStateCode);
                    let frame = RfFrame::new(7, 1, body);
                    open.push((bx.m_wMapIndex, bx.m_wMapLayer, bx.m_fCurPos, frame));
                }
            }
            if now >= bx.m_u64ExpireTick {
                bx.m_bLive = false;
                expired.push((bx.m_wBoxIndex, bx.m_wMapIndex, bx.m_wMapLayer, bx.m_fCurPos));
            }
        }
        for (map, layer, pos, frame) in open {
            out.extend(self.circle_report_for_map_pos(map, layer, pos, None, frame));
        }
        for (wIndex, map_idx, layer, pos) in expired {
            let pkt = _itembox_destroy_zocl { wIndex }.encode();
            if let Some(cmd) = self.circle_report_for_map_pos(map_idx, layer, pos, None, pkt) {
                out.push(cmd);
            }
        }
    }

    /// Native: `CPlayer::pc_ThrowStorageItem` @ `0x14007E500` (`[7, 5]` -> `[7, 6]` + `[3, 20]`).
    pub fn pc_ThrowStorageItem(
        &mut self,
        slot: u16,
        pos_req: _STORAGE_POS_INDIV,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (dropped_opt, map_idx, pos, thrower, race) = {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            let container = match pos_req.byStorageCode {
                STORAGE_POS_INVEN => &player.m_dbInven,
                STORAGE_POS_EQUIP => &player.m_dbEquip,
                STORAGE_POS_EMBELLISH => &player.m_dbEmbellish,
                _ => {
                    out.push(Self::frame_for_slot(
                        slot,
                        _throw_storage_result_zocl { byErrCode: 2 }.encode(),
                    ));
                    return;
                }
            };
            let Some(item) = container.GetPtrFromSerial(pos_req.wItemSerial).cloned() else {
                out.push(Self::frame_for_slot(
                    slot,
                    _throw_storage_result_zocl { byErrCode: 2 }.encode(),
                ));
                return;
            };
            let (_, groundable, _, _, _) = Self::item_proto_flags(
                self.data_tables.as_deref(),
                item.m_byTableCode,
                item.m_wItemIndex,
            );
            if item.m_bLock || !groundable {
                out.push(Self::frame_for_slot(
                    slot,
                    _throw_storage_result_zocl { byErrCode: 4 }.encode(),
                ));
                return;
            }
            let removed = if IsOverLapItem(item.m_byTableCode)
                && pos_req.byNum > 0
                && u64::from(pos_req.byNum) < item.m_dwDur
            {
                let drop_amt = u64::from(pos_req.byNum);
                let _ = player.Emb_AlterDurPoint(
                    pos_req.byStorageCode,
                    item.m_byStorageIndex,
                    -(drop_amt as i64),
                );
                let mut partial = item.clone();
                partial.m_dwDur = drop_amt;
                Some(partial)
            } else {
                player.Emb_DelStorage(pos_req.byStorageCode, item.m_byStorageIndex)
            };
            (
                removed,
                player.m_wMapIndex,
                player.m_fCurPos,
                _CHRID {
                    byID: 0,
                    wIndex: slot,
                    dwSerial: player.m_dwAvatorSerial,
                },
                player.race_index(),
            )
        };

        if let Some(dropped) = dropped_opt {
            out.push(Self::frame_for_slot(
                slot,
                _throw_storage_result_zocl { byErrCode: 0 }.encode(),
            ));
            let _ = self.CreateItemBox(
                dropped,
                None,
                None,
                thrower,
                race,
                1,
                map_idx,
                pos,
                false,
                out,
            );
        }
    }

    /// Native: `CNetworkEX::UseFireCrackerItemRequest` @ `0x140161D50` (`.exe.c:194924-194971`)
    /// + `CPlayer::pc_UseFireCracker` @ `0x14007EC50` (`.exe.c:89944-90008`).
    ///
    /// Consumes 1 firecracker (`table_code == 32`, `FIRECRACKER.dat`), replies with `[7, 38]`
    /// `_use_fire_cracker_item_result_zocl`, and broadcasts `[7, 39]` `_use_fire_cracker_item_inform_zocl`
    /// to surrounding AOI peers via `CircleReport`.
    pub fn pc_UseFireCrackerItem(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_use_fire_cracker_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= zs_protocol::MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let result: Result<(u32, u16), i8> = {
            let player = &mut self.players[idx];
            if !player.m_bLive {
                Err(-2)
            } else if player.m_MountedUnitSlot.is_some() {
                Err(-5)
            } else if player.m_EP.state(crate::effect_param::state::STUN) {
                Err(-6)
            } else if let Some(item) = player.m_dbInven.GetPtrFromSerial(req.wSerial).cloned() {
                if item.m_byTableCode != 32 {
                    Err(-7)
                } else if item.m_bLock {
                    Err(-8)
                } else {
                    let _ = player.Emb_AlterDurPoint(STORAGE_POS_INVEN, item.m_byStorageIndex, -1);
                    Ok((player.m_dwAvatorSerial, item.m_wItemIndex))
                }
            } else {
                Err(-7)
            }
        };

        match result {
            Ok((user_serial, item_index)) => {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_use_fire_cracker_item_result_zocl {
                        cRet: 0,
                        wSerial: req.wSerial,
                    }
                    .encode(),
                ));
                let aoi = self.current_aoi_for_slot(slot);
                out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: None,
                    frame: zs_protocol::item_wire::_use_fire_cracker_item_inform_zocl {
                        dwUserObjSerial: user_serial,
                        wItemIndex: item_index,
                    }
                    .encode(),
                });
            }
            Err(err_code) => {
                out.push(Self::frame_for_slot(
                    slot,
                    zs_protocol::item_wire::_use_fire_cracker_item_result_zocl {
                        cRet: err_code,
                        wSerial: req.wSerial,
                    }
                    .encode(),
                ));
            }
        }
    }

    /// Native: `CPlayer::pc_TakeGroundingItem` @ `0x14007D7E0` (`[7, 2]` -> `[7, 3]` / `[7, 4]` + `[3, 28]`).
    pub fn pc_TakeGroundingItem(
        &mut self,
        slot: u16,
        req: _itembox_take_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let now = self.tick_count;
        let Some(bx) = self.m_ItemBoxes.get(usize::from(req.wItemBoxIndex)).cloned() else {
            out.push(Self::frame_for_slot(
                slot,
                _itembox_take_new_result_zocl {
                    sErrorCode: 4,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        };
        if !bx.m_bLive {
            out.push(Self::frame_for_slot(
                slot,
                _itembox_take_new_result_zocl {
                    sErrorCode: 4,
                    ..Default::default()
                }
                .encode(),
            ));
            return;
        }

        if self.played_too_long(slot) {
            let tired = _itembox_take_new_result_zocl { sErrorCode: 16, ..Default::default() };
            return Self::send_to(out, slot, tired.encode());
        }
        let of_war = matches!(bx.m_byCreateCode, BOX_OF_STONE | BOX_OF_KEEPER);
        let forbidden =
            of_war && bx.m_byStateCode == 0 && !self.may_take_war_item(slot, bx.m_byCreateCode);
        let mut destroy_broadcast: Option<(u16, u16, [f32; 3])> = None;
        {
            let Some(player) = self.players.get_mut(usize::from(slot)) else {
                return;
            };
            if now.saturating_sub(player.m_u64LastTakeItemTick) < 8 {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 9,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }
            if forbidden || !bx.IsTakeRight(player.m_dwAvatorSerial, now) {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 5,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }
            if (bx.m_wMapIndex, bx.m_wMapLayer) != (player.m_wMapIndex, player.m_wMapLayer)
                || dist3(bx.m_fCurPos, player.m_fCurPos) > MAX_LOOT_PICKUP_DIST
            {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 6,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }
            if bx.m_Item.m_byTableCode == 19 {
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 8,
                        ..Default::default()
                    }
                    .encode(),
                ));
                return;
            }

            // Stack merge path (`wAddSerial != 0xFFFF`)
            if req.wAddSerial != INVALID_ITEM_SERIAL && IsOverLapItem(bx.m_Item.m_byTableCode) {
                if let Some(existing) = player.m_dbInven.GetPtrFromSerial(req.wAddSerial).cloned() {
                    if existing.m_byTableCode == bx.m_Item.m_byTableCode
                        && existing.m_wItemIndex == bx.m_Item.m_wItemIndex
                        && existing.m_dwDur + bx.m_Item.m_dwDur <= MAX_OVERLAP_STACK
                    {
                        let (_, new_amt) = player
                            .Emb_AlterDurPoint(
                                STORAGE_POS_INVEN,
                                existing.m_byStorageIndex,
                                bx.m_Item.m_dwDur as i64,
                            )
                            .unwrap_or((existing.m_wSerial, existing.m_dwDur));
                        player.m_u64LastTakeItemTick = now;
                        self.m_ItemBoxes[usize::from(req.wItemBoxIndex)].m_bLive = false;
                        destroy_broadcast = Some((bx.m_wMapIndex, bx.m_wMapLayer, bx.m_fCurPos));
                        out.push(Self::frame_for_slot(
                            slot,
                            _itembox_take_add_result_zocl {
                                sErrorCode: 0,
                                wItemSerial: existing.m_wSerial,
                                byAmount: new_amt as u8,
                            }
                            .encode(),
                        ));
                    }
                }
            }

            if destroy_broadcast.is_none() {
                let mut new_item = bx.m_Item.clone();
                new_item.m_wSerial = player.GetNewItemSerial();
                let Some(idx) = player.Emb_AddInven(new_item) else {
                    out.push(Self::frame_for_slot(
                        slot,
                        _itembox_take_new_result_zocl {
                            sErrorCode: 11,
                            ..Default::default()
                        }
                        .encode(),
                    ));
                    return;
                };
                player.m_u64LastTakeItemTick = now;
                self.m_ItemBoxes[usize::from(req.wItemBoxIndex)].m_bLive = false;
                destroy_broadcast = Some((bx.m_wMapIndex, bx.m_wMapLayer, bx.m_fCurPos));
                let stored = player.m_dbInven.m_pStorageList[usize::from(idx)].clone();
                out.push(Self::frame_for_slot(
                    slot,
                    _itembox_take_new_result_zocl {
                        sErrorCode: 0,
                        byItemTableCode: stored.m_byTableCode,
                        wItemIndex: stored.m_wItemIndex,
                        dwCurDurPoint: stored.m_dwDur,
                        dwUptInfo: stored.m_dwLv,
                        wItemSerial: stored.m_wSerial,
                        byCsMethod: stored.m_byCsMethod,
                        dwT: stored.m_dwT,
                    }
                    .encode(),
                ));
                // Loot of a monster (`.c:89585`).
                if bx.m_idThrower.byID == 1 {
                    let monster = Some(bx.m_idThrower.wIndex);
                    self.send_fanfare(slot, crate::crafting::FANFARE_PICK_UP, &stored, monster, out);
                }
                // `.c:89600`: everybody hears of a golden box that no player dropped.
                if self.m_EventPoints.golden_runs()
                    && bx.m_idThrower.byID != 0
                    && self.data_tables.as_deref().is_some_and(|t| {
                        t.item_code(stored.m_byTableCode, stored.m_wItemIndex).as_deref()
                            == Some("bxgol03")
                    })
                {
                    self.tell_golden_box(slot, crate::event_points::BOX_PICKED_UP, &stored, out);
                }
            }
        }

        if let Some((map_idx, layer, pos)) = destroy_broadcast {
            self.party_loot_inform(slot, bx.m_dwOwnerSerial, &bx.m_Item, out);
            // A dungeon counts its own boxes (`.c:89662`).
            let item = &bx.m_Item;
            let taken = crate::dungeon::DungeonEvent::Take(
                item.m_byTableCode, item.m_wItemIndex, item.m_dwDur, bx.m_fCurPos,
            );
            let counted = bx.m_byCreateCode == crate::dungeon::BOX_OF_DUNGEON
                && self.dungeon_event(slot, &taken, out);
            // Only what a monster dropped counts for quests (`.c:89673`).
            if bx.m_idThrower.byID == 1 && !counted {
                let code = self
                    .data_tables
                    .as_deref()
                    .and_then(|t| t.item_code(bx.m_Item.m_byTableCode, bx.m_Item.m_wItemIndex));
                if let Some(code) = code {
                    self.quest_act_with_party(slot, crate::quest::ACT_GET_ITEM, &code, out);
                    self.took_war_item(slot, &code, out);
                }
            }
            let pkt = _itembox_destroy_zocl {
                wIndex: req.wItemBoxIndex,
            }
            .encode();
            if let Some(cmd) = self.circle_report_for_map_pos(map_idx, layer, pos, None, pkt) {
                out.push(cmd);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn talic_bitpacking_0_to_7_and_downgrade_parity() {
        let mut upt = GetBitAfterSetLimSocket(7);
        assert_eq!(upt, 0x7FFF_FFFF);
        assert_eq!(GetItemUpgLimSocket(upt), 7);
        assert_eq!(GetItemUpgedLv(upt), 0);

        for lv in 0..7u8 {
            upt = GetBitAfterUpgrade(upt, lv * 2 % 13, lv);
            assert_eq!(GetItemUpgedLv(upt), lv + 1);
            assert_eq!(GetTalikFromSocket(upt, lv), lv * 2 % 13);
        }
        assert_eq!(GetItemUpgLimSocket(upt), 7);

        upt = GetBitAfterDowngrade(upt, 7);
        assert_eq!(GetItemUpgedLv(upt), 6);
        assert_eq!(GetTalikFromSocket(upt, 6), 0x0F);
    }

    #[test]
    fn live_bug6_cora_partial_stack_drop_uses_race_index_and_can_be_picked_up() {
        let mut sim = CMainThread::new(crate::SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_dwAvatorSerial = 3001;
        sim.players[0].m_byRaceCode = 2; // Cora Male -> race_index() == 1
        sim.players[0].m_wMapIndex = 0;
        sim.players[0].m_fCurPos = [100.0, 0.0, 100.0];

        // Add stack of 50 potions (table 13 = overlap item)
        let pot = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 13,
            m_wItemIndex: 1,
            m_dwDur: 50,
            ..Default::default()
        };
        let idx = sim.players[0].Emb_AddInven(pot).expect("add potion stack");
        let serial = sim.players[0].m_dbInven.m_pStorageList[usize::from(idx)].m_wSerial;

        // Drop 10 of 50
        let mut out = Vec::new();
        sim.pc_ThrowStorageItem(
            0,
            _STORAGE_POS_INDIV {
                byStorageCode: STORAGE_POS_INVEN,
                wItemSerial: serial,
                byNum: 10,
            },
            &mut out,
        );
        // 40 must remain in inventory; 10 on ground with thrower race == 1 (Cora), NOT 2 (Accretia)!
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[usize::from(idx)].m_dwDur, 40);
        let bx = sim.m_ItemBoxes.iter().find(|b| b.m_bLive).expect("live itembox");
        let box_idx = bx.m_wBoxIndex;
        assert_eq!(bx.m_byThrowerRaceCode, 1);
        assert_eq!(bx.m_Item.m_dwDur, 10);

        // Pick back up into existing stack (after cooldown tick advance)
        sim.tick_count += 20;
        out.clear();
        sim.pc_TakeGroundingItem(
            0,
            _itembox_take_request_clzo {
                wItemBoxIndex: box_idx,
                wAddSerial: serial,
            },
            &mut out,
        );
        assert!(!sim.m_ItemBoxes[usize::from(box_idx)].m_bLive);
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[usize::from(idx)].m_dwDur, 50);
    }
}
