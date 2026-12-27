//! M4 NPC Store (`CItemStore`), Dynamic Currency Exchange (`eGetRate`, `Dalant` <-> `Gold`),
//! Account Bank Trunk Storage (`[34, 1..25]`), and Unified PostgreSQL 17 ACID Cash Shop (`[57, 1..4]`).
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types, non_upper_case_globals)]

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::item_wire::{
    _Exttrunk_extend_result_zocl, _alter_money_inform_zocl, _buy_store_failure_zocl,
    _buy_store_request_clzo, _buy_store_success_zocl, _buy_store_success_zocl_list,
    _delete_storage_inform_zocl, _economy_history_inform_zocl, _economy_rate_inform_zocl,
    _limit_item_num_info_zocl, _request_csi_buy_clzo,
    _result_csi_buy_zocl, _result_csi_buy_zocl_item, _result_csi_goods_list_zocl,
    _sell_store_request_clzo, _sell_store_result_zocl, _store_list_result_zocl,
    _store_list_result_zocl_store_pos, _trunk_create_cost_is_free_result_zocl,
    _trunk_download_request_clzo, _trunk_download_result_zocl, _trunk_download_result_zocl_list,
    _trunk_est_request_clzo, _trunk_est_result_zocl, _trunk_io_merge_request_clzo,
    _trunk_io_money_request_clzo, _trunk_io_money_result_zocl, _trunk_io_move_request_clzo,
    _trunk_io_result_zocl, _trunk_io_swap_request_clzo,
};
use zs_protocol::monster_wire::{_npc_create_zocl, _npc_destroy_zocl, _npc_fixpositon_zocl};
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::move_wire::_exchange_money_result_zocl;
use zs_protocol::read_fixed_cstr;

use crate::inventory::{
    MAX_FORCE_SLOTS, MAX_OVERLAP_STACK, MAX_TRUNK_SLOTS, STORAGE_POS_ANIMUS,
    STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP, STORAGE_POS_FORCE, STORAGE_POS_INVEN,
    STORAGE_POS_TRUNK, _STORAGE_LIST, _STORAGE_LIST_db_con,
};
use crate::upgrade_and_loot::GetBitAfterSetLimSocket;
use crate::{CMainThread, ClientGateCommand};

pub const MAX_DALANT: u32 = 2_000_000_000;
pub const MAX_GOLD: u32 = 500_000;
pub const MAX_STORE_DIST: f32 = 100.0;
pub const TRUNK_EST_DALANT_COST: u32 = 100_000;
pub const TRUNK_EXTEND_DALANT_COST: u32 = 500_000;
/// Base serial for server-managed `CMerchant` NPCs (`obj_id_npc = 2`).
pub const NPC_SERIAL_BASE: u32 = 0x0200_0000;

/// Single catalog slot inside `CItemStore` hydrated from `StoreList.dat` (`14,284B` / row).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StoreOfferItem {
    pub table_code: u8,
    pub item_index: u16,
    pub item_code: String,
    /// Native `m_nMoney` currency code (`0` = Dalant/Disena, `1` = Gold, `2` = Gold Point, `3..=5` = Act/Processing/PvP Points).
    pub money_type: i32,
    pub dalant_price: u32,
    pub gold_price: u32,
    /// Price in non-Dalant/non-Gold point currency (`money_type >= 2`, e.g. Gold Point).
    pub point_price: u32,
    pub default_dur: u64,
    pub max_sockets: u8,
}

/// Native: `class CItemStore` (`.c:112909-113583`).
#[derive(Debug, Clone)]
pub struct CItemStore {
    pub m_dwStoreIndex: u32,
    pub m_strStoreCode: String,
    pub m_wMapIndex: u16,
    /// `0` = Bellato, `1` = Cora, `2` = Accretia, `255` = Neutral.
    pub m_byNpcRaceCode: u8,
    pub m_fCenterPos: [f32; 3],
    pub m_nStoreTrade: i32,
    pub m_items: Vec<Option<StoreOfferItem>>,
}

/// Native: `class CMerchant` (`g_NPC[500]`, `SendMsg_Create` @ `0x1400EAA00`,
/// `SendMsg_FixPosition` @ `0x1400EB0A0`, `SendMsg_Destroy` @ `0x1400EAAF0`).
#[derive(Debug, Clone)]
pub struct CMerchant {
    pub m_wSlotIndex: u16,
    pub m_dwSerial: u32,
    pub m_wRecIndex: u16,
    pub m_dwStoreIndex: u32,
    pub m_wMapIndex: u16,
    pub m_fCurPos: [f32; 3],
    pub m_strNpcCode: String,
    pub m_bLive: bool,
}

impl CMerchant {
    pub fn to_create_packet(&self) -> _npc_create_zocl {
        _npc_create_zocl {
            wRecIndex: self.m_wRecIndex,
            wIndex: self.m_wSlotIndex,
            dwSerial: self.m_dwSerial,
            zPos: float_to_short3(self.m_fCurPos),
        }
    }

    pub fn to_fix_position_packet(&self) -> _npc_fixpositon_zocl {
        _npc_fixpositon_zocl {
            wRecIndex: self.m_wRecIndex,
            wIndex: self.m_wSlotIndex,
            dwSerial: self.m_dwSerial,
            wLastEffectCode: 0xFFFF,
            zCur: float_to_short3(self.m_fCurPos),
        }
    }

    pub fn to_destroy_packet(&self) -> _npc_destroy_zocl {
        _npc_destroy_zocl {
            wIndex: self.m_wSlotIndex,
            dwSerial: self.m_dwSerial,
        }
    }
}

/// Native: `e_EconomySystem.m_CurRate[3]` (`eGetRate` @ `0x14021F710`, `.c:287924-287934`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct _economy_rate {
    pub fPayExgRate: [f32; 3],
    pub gold_to_dalant_fee_pct: u32,
}

impl Default for _economy_rate {
    fn default() -> Self {
        Self {
            fPayExgRate: [1000.0, 1000.0, 1000.0],
            // Native `CPlayer::pc_ExchangeGoldForDalant` @ `0x1400B11D0` (`.c:113766`): 10% tax.
            gold_to_dalant_fee_pct: 10,
        }
    }
}

impl _economy_rate {
    /// Native: `eGetRate` @ `0x14021F710` (`1000.0..=3000.0` Dalant per 1 Gold).
    #[inline]
    pub fn eGetRate(&self, race_index: u8) -> u32 {
        let idx = usize::from(race_index.min(2));
        let r = self.fPayExgRate[idx];
        let clamped = if r.is_finite() {
            r.clamp(1000.0, 3000.0)
        } else {
            1000.0
        };
        clamped as u32
    }
}

/// Account-shared Bank Trunk state (`CPlayerDB::m_dbTrunk` @ `.c:115280-116400`).
#[derive(Debug, Clone)]
pub struct TrunkState {
    pub m_byTrunkSlotNum: u8,
    pub m_wszTrunkPasswd: String,
    pub m_byTrunkHintIndex: u8,
    pub m_wszTrunkHintAnswer: String,
    pub m_dTrunkDalant: f64,
    pub m_dTrunkGold: f64,
    pub m_bTrunkOpen: bool,
    pub m_bCreateTrunkFree: bool,
    pub m_dbTrunk: _STORAGE_LIST,
    pub m_byItemSlotRace: [u8; MAX_TRUNK_SLOTS],
}

impl Default for TrunkState {
    fn default() -> Self {
        Self {
            m_byTrunkSlotNum: 0,
            m_wszTrunkPasswd: String::new(),
            m_byTrunkHintIndex: 0,
            m_wszTrunkHintAnswer: String::new(),
            m_dTrunkDalant: 0.0,
            m_dTrunkGold: 0.0,
            m_bTrunkOpen: false,
            m_bCreateTrunkFree: false,
            m_dbTrunk: _STORAGE_LIST::new(STORAGE_POS_TRUNK, MAX_TRUNK_SLOTS),
            m_byItemSlotRace: [0xFF; MAX_TRUNK_SLOTS],
        }
    }
}

/// Pending ACID `CashCoin` purchase awaiting `zs-db` PostgreSQL 17 confirmation.
#[derive(Debug, Clone)]
pub struct PendingCashOrder {
    pub request_id: u64,
    pub account_serial: u32,
    pub slot: u16,
    pub total_cash_cost: i64,
    pub b_adjust_discount: bool,
    pub items: Vec<_STORAGE_LIST_db_con>,
}

#[inline]
fn dist3(a: [f32; 3], b: [f32; 3]) -> f32 {
    let dx = a[0] - b[0];
    let dy = a[1] - b[1];
    let dz = a[2] - b[2];
    (dx * dx + dy * dy + dz * dz).sqrt()
}

/// Base NPC tax in percent (`.c:31846`). A constant: native never reads `Default_TaxVal`.
const e_nTaxDft: u32 = 10;
/// Base manage value (`.c:31845`). A constant: native never reads `Default_MgrVal`.
const e_nMgrDft: u16 = 1000;

/// Native: `IsAbrItem` (`.c:45352`): items whose price falls with their durability.
fn IsAbrItem(table_code: u8) -> bool {
    matches!(table_code, 10 | 11 | 16 | 19 | 25 | 27)
}

impl CMainThread {
    /// NPC trade tax in 1/10000. Native: `eGetTexRate` (`.c:287915`), limited to 1%..30%.
    ///
    /// Native scales `e_nTaxDft` with the trade volume of each race (`_UpdateNewEconomy`,
    /// `.c:288082`). This server keeps no trade history, and then every race gets the base value.
    pub fn eGetTexRate(&self) -> u32 {
        (e_nTaxDft * 100).clamp(100, 3000)
    }

    /// Native: `SendMsg_EconomyHistoryInform` and `SendMsg_EconomyRateInform` in `CPlayer::Create`
    /// (`.c:50290`). See [`_economy_rate_inform_zocl`] for what the client does without them.
    pub(crate) fn SendMsg_EconomyInform(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        // 100 is the native guide value of a race with average trade.
        const AVERAGE_GUIDE: u16 = 100;
        let race = self.players[usize::from(slot)].race_index();
        out.push(Self::frame_for_slot(
            slot,
            _economy_history_inform_zocl {
                wEconomyGuide: [[AVERAGE_GUIDE; 12]; 3],
            }
            .encode(),
        ));
        out.push(Self::frame_for_slot(
            slot,
            _economy_rate_inform_zocl {
                bStart: true,
                fPayExgRate: self.m_EconomyRate.eGetRate(race) as f32,
                fTexRate: self.eGetTexRate() as f32 / 10_000.0,
                wMgrValue: e_nMgrDft,
                wEconomyGuide: [AVERAGE_GUIDE; 3],
                // Native value while no ore is mined or cut.
                fOreSellRate: 1.0,
            }
            .encode(),
        ));
    }

    /// Hydrates `m_Stores` and `m_Npcs` (`CMerchant`) from `StoreList.dat` (`14,284B` rows),
    /// `NPCharacter.dat` (`488B` rows), and `<map>.spt` `*sd` store dummies (`CMapData::_LoadStoreDummy`).
    pub fn hydrate_stores_from_tables(&mut self) {
        let Some(ref tables) = self.data_tables else {
            return;
        };
        let count = tables.m_tblStore.record_count();
        let mut stores = Vec::with_capacity(count);
        let mut npcs = Vec::with_capacity(count);
        let mut matched_store_dummies: usize = 0;

        for idx in 0..count {
            let Some(row) = tables.m_tblStore.GetRecord(idx) else {
                continue;
            };
            let Some(summary) = zs_data::GameDataTables::decode_store_row(row) else {
                continue;
            };
            let map_index = if self.maps.is_empty() {
                0u16
            } else {
                let Some(pos) = self.maps.iter().position(|m| {
                    m.m_pMapSet
                        .m_strCode
                        .eq_ignore_ascii_case(&summary.m_strStore_MAPcode)
                }) else {
                    continue;
                };
                pos as u16
            };

            let center_pos = if let Some(map) = self.maps.get(usize::from(map_index)) {
                if let Some(dummy) = map
                    .find_store_dummy(&summary.m_strCode)
                    .or_else(|| map.find_store_dummy(&summary.m_strBinding_DummyName))
                {
                    matched_store_dummies += 1;
                    dummy.m_fCenterPos
                } else {
                    continue;
                }
            } else {
                [0.0, 0.0, 0.0]
            };

            // Native `CItemStore::GetNpcRaceCode` (`.exe.c:256435-256453`): read `_npc_fld::m_nRace`
            // from `NPCharacter.dat` (offset `132`), NOT `m_nStore_trade`.
            let npc_race = tables
                .get_npc_race_by_code(&summary.m_strStore_NPCcode)
                .unwrap_or(0xFF);
            // Native `CItemStore::Init` (`.exe.c:255924-256025`): prepend `m_sellLimitList`
            // before `m_strItemlist` so `dwGoodSerial` indices match the client catalog.
            let mut offer_items = Vec::with_capacity(
                summary.m_strLimitItemlist.len() + summary.m_strItemlist.len(),
            );
            for code in summary
                .m_strLimitItemlist
                .iter()
                .chain(summary.m_strItemlist.iter())
            {
                if code.is_empty() || code == "0" {
                    offer_items.push(None);
                    continue;
                }
                if let Some(proto) = tables.get_item_proto_by_code(code) {
                    let (dalant_price, gold_price, point_price) = match proto.money_type {
                        1 => (0, proto.gold_point.max(proto.std_price), 0),
                        mt if mt >= 2 => (0, 0, proto.gold_point.max(proto.std_price)),
                        _ => (proto.std_price, 0, 0),
                    };
                    let default_dur = if IsOverLapItem(proto.table_code) {
                        1
                    } else {
                        u64::from(proto.dur_unit.max(1))
                    };
                    offer_items.push(Some(StoreOfferItem {
                        table_code: proto.table_code,
                        item_index: proto.item_index,
                        item_code: proto.code,
                        money_type: proto.money_type,
                        dalant_price,
                        gold_price,
                        point_price,
                        default_dur,
                        max_sockets: proto.max_upgrade_sockets,
                    }));
                } else {
                    offer_items.push(None);
                }
            }
            let store_index = summary.m_dwIndex;
            stores.push(CItemStore {
                m_dwStoreIndex: store_index,
                m_strStoreCode: summary.m_strCode,
                m_wMapIndex: map_index,
                m_byNpcRaceCode: npc_race,
                m_fCenterPos: center_pos,
                m_nStoreTrade: summary.m_nStore_trade,
                m_items: offer_items,
            });

            // Hydrate matching `CMerchant` (`NPCharacter.dat`, `CItemStore::GetNpcRecord`).
            let npc_code = summary.m_strStore_NPCcode.trim();
            if !npc_code.is_empty() && npc_code != "0" {
                if let Some((npc_rec_idx, _)) = tables.m_tblNPC.GetRecordByCode(npc_code) {
                    let npc_slot = npcs.len() as u16;
                    npcs.push(CMerchant {
                        m_wSlotIndex: npc_slot,
                        m_dwSerial: NPC_SERIAL_BASE.wrapping_add(u32::from(npc_slot)),
                        m_wRecIndex: npc_rec_idx as u16,
                        m_dwStoreIndex: store_index,
                        m_wMapIndex: map_index,
                        m_fCurPos: center_pos,
                        m_strNpcCode: npc_code.to_string(),
                        m_bLive: true,
                    });
                }
            }
        }
        if !stores.is_empty() {
            self.m_Stores = stores;
        }
        self.m_Npcs = npcs;
        tracing::info!(
            hydrated_stores = self.m_Stores.len(),
            matched_store_dummies,
            hydrated_npcs = self.m_Npcs.len(),
            "Hydrated NPC stores and merchants from StoreList/NPCharacter"
        );
    }

    /// Sends `[4, 12]` `_npc_fixpositon_zocl` for all live `CMerchant` NPCs within the player's
    /// native 2D sector AOI rectangle (`pc_NewPosStart`).
    pub fn send_aoi_npcs_to_player(
        &self,
        player_slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p_idx = usize::from(player_slot);
        if p_idx >= crate::MAX_PLAYER || !self.players[p_idx].m_bMapIn || self.m_Npcs.is_empty() {
            return;
        }
        let map_index = self.players[p_idx].m_wMapIndex;
        let p_pos = self.players[p_idx].m_fCurPos;
        let map_opt = self.maps.get(usize::from(map_index));
        let player_sec = map_opt.and_then(|m| m.GetSectorIndex(p_pos[0], p_pos[2]));
        let radius = map_opt
            .map(|m| m.m_pMapSet.m_nRadius.max(1) as usize)
            .unwrap_or(5);

        for npc in &self.m_Npcs {
            if !npc.m_bLive || npc.m_wMapIndex != map_index {
                continue;
            }
            let visible = match (map_opt, player_sec) {
                (Some(map), Some((p_sx, p_sy, _))) => map
                    .GetSectorIndex(npc.m_fCurPos[0], npc.m_fCurPos[2])
                    .is_some_and(|(n_sx, n_sy, _)| {
                        n_sx.abs_diff(p_sx) <= radius && n_sy.abs_diff(p_sy) <= radius
                    }),
                _ => dist3(p_pos, npc.m_fCurPos) <= 500.0,
            };
            if visible {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: player_slot,
                    frame: npc.to_fix_position_packet().encode(),
                });
            }
        }
    }

    /// Streams incremental `CMerchant` AOI enter (`[4, 12]`) and exit (`[3, 25]`) frames
    /// to `player_slot` whenever the player crosses a `100.0` RF-unit sector boundary.
    pub fn stream_npc_aoi_diff_for_player(
        &self,
        player_slot: u16,
        map_idx: usize,
        old_sec: Option<(usize, usize)>,
        new_sec: (usize, usize),
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if self.m_Npcs.is_empty() {
            return;
        }
        let Some(map) = self.maps.get(map_idx) else {
            return;
        };
        let radius = map.m_pMapSet.m_nRadius.max(1) as usize;
        let map_u16 = map_idx as u16;

        for npc in &self.m_Npcs {
            if !npc.m_bLive || npc.m_wMapIndex != map_u16 {
                continue;
            }
            let Some((n_sx, n_sy, _)) = map.GetSectorIndex(npc.m_fCurPos[0], npc.m_fCurPos[2]) else {
                continue;
            };
            let was_vis = old_sec.is_some_and(|(ox, oy)| {
                n_sx.abs_diff(ox) <= radius && n_sy.abs_diff(oy) <= radius
            });
            let now_vis = n_sx.abs_diff(new_sec.0) <= radius && n_sy.abs_diff(new_sec.1) <= radius;
            if !was_vis && now_vis {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: player_slot,
                    frame: npc.to_fix_position_packet().encode(),
                });
            } else if was_vis && !now_vis {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: player_slot,
                    frame: npc.to_destroy_packet().encode(),
                });
            }
        }
    }

    /// Native: `CPlayer::SendMsg_AlterMoneyInform` @ `0x1400A2A00` (`[11, 19]`, `9B`).
    pub fn SendMsg_AlterMoneyInform(
        &self,
        slot: u16,
        byReasonCode: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(p) = self.players.get(usize::from(slot)) else {
            return;
        };
        out.push(Self::frame_for_slot(
            slot,
            _alter_money_inform_zocl {
                byReason: byReasonCode,
                dwGold: p.m_dwGold,
                dwDalant: p.m_dwDalant,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_StoreListRequest` (`[12, 8]` -> `[12, 9]` `_store_list_result_zocl`).
    pub fn pc_StoreListRequest(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        let StorePos: Vec<_store_list_result_zocl_store_pos> = self
            .m_Stores
            .iter()
            .filter(|s| s.m_wMapIndex == player.m_wMapIndex)
            .take(100)
            .map(|s| _store_list_result_zocl_store_pos {
                dwStoreIndex: s.m_dwStoreIndex,
                fPos: s.m_fCenterPos,
            })
            .collect();
        out.push(Self::frame_for_slot(
            slot,
            _store_list_result_zocl { StorePos }.encode(),
        ));
    }

    /// Native: `CPlayer::pc_BuyItemStore` @ `0x1400AEF40` (`[12, 1]` -> `[12, 2]` / `[12, 3]`).
    pub fn pc_BuyItemStore(
        &mut self,
        slot: u16,
        req: &_buy_store_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let tax = u64::from(self.eGetTexRate());
        let fail = |p_dalant: u32, p_gold: u32, err: u8| -> ClientGateCommand {
            tracing::debug!(slot, err, "store buy rejected");
            Self::frame_for_slot(
                slot,
                _buy_store_failure_zocl {
                    dwDalant: p_dalant,
                    dwGold: p_gold,
                    dPvpCash: 0.0,
                    dwActPoint: [0; 3],
                    byErrCode: err,
                }
                .encode(),
            )
        };

        let Some(store) = self
            .m_Stores
            .iter()
            .find(|s| s.m_dwStoreIndex == req.dwStoreIndex)
            .cloned()
        else {
            let (d, g) = self
                .players
                .get(usize::from(slot))
                .map(|p| (p.m_dwDalant, p.m_dwGold))
                .unwrap_or((0, 0));
            out.push(fail(d, g, 1));
            return;
        };

        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if req.OfferList.is_empty() || req.OfferList.len() > 100 {
            out.push(fail(player.m_dwDalant, player.m_dwGold, 5));
            return;
        }
        if req.bUseNPCLinkIntem == 0 {
            if store.m_wMapIndex != player.m_wMapIndex {
                out.push(fail(player.m_dwDalant, player.m_dwGold, 1));
                return;
            }
            if dist3(store.m_fCenterPos, player.m_fCurPos) > MAX_STORE_DIST {
                out.push(fail(player.m_dwDalant, player.m_dwGold, 3));
                return;
            }
        }
        if store.m_byNpcRaceCode != 0xFF && store.m_byNpcRaceCode != player.race_index() {
            out.push(fail(player.m_dwDalant, player.m_dwGold, 2));
            return;
        }
        let mut need_inven = 0usize;
        let mut need_force = 0usize;
        let mut need_equip = 0usize;
        let mut need_embellish = 0usize;
        let mut total_dalant = 0u64;
        let mut total_gold = 0u64;
        let mut total_point = 0u64;
        let mut planned: Vec<(u8, StoreOfferItem, u64)> = Vec::with_capacity(req.OfferList.len());
        for line in &req.OfferList {
            match line.byStorageCode {
                STORAGE_POS_INVEN | STORAGE_POS_ANIMUS => need_inven += 1,
                STORAGE_POS_FORCE => need_force += 1,
                STORAGE_POS_EQUIP => need_equip += 1,
                STORAGE_POS_EMBELLISH => need_embellish += 1,
                _ => {
                    out.push(fail(player.m_dwDalant, player.m_dwGold, 4));
                    return;
                }
            }
            let Some(Some(cat)) = store.m_items.get(line.dwGoodSerial as usize) else {
                out.push(fail(player.m_dwDalant, player.m_dwGold, 5));
                return;
            };
            let amt = if IsOverLapItem(cat.table_code) {
                u64::from(line.byAmount.clamp(1, MAX_OVERLAP_STACK as u8))
            } else {
                1u64
            };
            // Native `CItemStore::IsSell` (`.c:256100` area) adds the tax to each line.
            let with_tax = |price: u32| u64::from(price) * amt * (10_000 + tax) / 10_000;
            total_dalant = total_dalant.saturating_add(with_tax(cat.dalant_price));
            total_gold = total_gold.saturating_add(with_tax(cat.gold_price));
            if cat.money_type >= 2 {
                // Fail-closed on point currencies (Gold Point / Processing / Act / PvP Point):
                // never allow free purchase while player point wallet is 0 or not yet hydrated.
                let unit_pts = u64::from(cat.point_price.max(1));
                total_point = total_point.saturating_add(unit_pts * amt);
            }
            planned.push((line.byStorageCode, cat.clone(), amt));
        }

        if player.m_dbInven.GetNumEmptyCon(player.active_inven_capacity()) < need_inven
            || player.m_dbForce.GetNumEmptyCon(MAX_FORCE_SLOTS) < need_force
            || player.m_dbEquip.GetNumEmptyCon(player.m_dbEquip.m_pStorageList.len()) < need_equip
            || player
                .m_dbEmbellish
                .GetNumEmptyCon(player.m_dbEmbellish.m_pStorageList.len())
                < need_embellish
        {
            out.push(fail(player.m_dwDalant, player.m_dwGold, 4));
            return;
        }

        if total_dalant > u64::from(player.m_dwDalant)
            || total_gold > u64::from(player.m_dwGold)
            || total_point > 0
        {
            out.push(fail(player.m_dwDalant, player.m_dwGold, 10));
            return;
        }

        player.m_dwDalant -= total_dalant as u32;
        player.m_dwGold -= total_gold as u32;
        let mut OfferList = Vec::with_capacity(planned.len());
        for (storage_code, cat, amt) in planned {
            let serial = player.GetNewItemSerial();
            let dur = if IsOverLapItem(cat.table_code) {
                amt
            } else {
                cat.default_dur.max(1)
            };
            let mut item = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: 0,
                m_byTableCode: cat.table_code,
                m_wItemIndex: cat.item_index,
                m_dwDur: dur,
                m_dwLv: GetBitAfterSetLimSocket(cat.max_sockets),
                m_wSerial: serial,
                m_bLock: false,
                m_byClientIndex: 0,
                m_byCsMethod: 0,
                m_dwT: 0,
            };
            match storage_code {
                STORAGE_POS_FORCE => {
                    let _ = player.Emb_AddForce(item);
                }
                STORAGE_POS_EQUIP => {
                    let equip_len = player.m_dbEquip.m_pStorageList.len();
                    if let Some(idx) = player.m_dbEquip.GetIndexEmptyCon(equip_len) {
                        item.m_byStorageIndex = idx;
                        item.m_byClientIndex = idx;
                        player.m_dbEquip.m_pStorageList[usize::from(idx)] = item;
                        player.Emb_EquipLink();
                    }
                }
                STORAGE_POS_EMBELLISH => {
                    let emb_len = player.m_dbEmbellish.m_pStorageList.len();
                    if let Some(idx) = player.m_dbEmbellish.GetIndexEmptyCon(emb_len) {
                        item.m_byStorageIndex = idx;
                        item.m_byClientIndex = idx;
                        player.m_dbEmbellish.m_pStorageList[usize::from(idx)] = item;
                    }
                }
                _ => {
                    let _ = player.Emb_AddInven(item);
                }
            }
            OfferList.push(_buy_store_success_zocl_list {
                wSerial: serial,
                byCsMethod: 0,
                dwT: 0,
            });
        }

        out.push(Self::frame_for_slot(
            slot,
            _buy_store_success_zocl {
                dwLeftDalant: player.m_dwDalant,
                dwLeftGold: player.m_dwGold,
                dwConsumDanlant: total_dalant as u32,
                dwConsumGold: total_gold as u32,
                dwLeftPoint: 0,
                dwConsumPoint: 0,
                dwLeftActPoint: [0; 3],
                dwConsumActPoint: [0; 3],
                byDiscountRate: 0,
                OfferList,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_SellItemStore` @ `0x1400B0390` (`[12, 4]` -> `[12, 5]`).
    pub fn pc_SellItemStore(
        &mut self,
        slot: u16,
        req: &_sell_store_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(store) = self
            .m_Stores
            .iter()
            .find(|s| s.m_dwStoreIndex == req.dwStoreIndex)
            .cloned()
        else {
            return;
        };

        let tax = u64::from(self.eGetTexRate());
        let tables_ref = self.data_tables.clone();
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let send_err = |p_d: u32, p_g: u32, code: u8| -> ClientGateCommand {
            tracing::debug!(slot, code, "store sell rejected");
            Self::frame_for_slot(
                slot,
                _sell_store_result_zocl {
                    bSucc: 0,
                    dwLeftDalant: p_d,
                    dwLeftGold: p_g,
                    dwProfitDanlant: 0,
                    dwProfitGold: 0,
                    byDiscountRate: 0,
                    byRetCode: code,
                }
                .encode(),
            )
        };

        if req.bUseNPCLinkIntem == 0 {
            if store.m_wMapIndex != player.m_wMapIndex {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 1));
                return;
            }
            if dist3(store.m_fCenterPos, player.m_fCurPos) > MAX_STORE_DIST {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 3));
                return;
            }
        }
        if store.m_byNpcRaceCode != 0xFF && store.m_byNpcRaceCode != player.race_index() {
            out.push(send_err(player.m_dwDalant, player.m_dwGold, 2));
            return;
        }

        let mut seen_serials = Vec::with_capacity(req.Item.len());
        let mut profit_dalant = 0u64;
        let mut profit_gold = 0u64;
        let mut mutations: Vec<(u8, u64)> = Vec::with_capacity(req.Item.len());
        for line in &req.Item {
            if line.byStorageCode != STORAGE_POS_INVEN {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 8));
                return;
            }
            if seen_serials.contains(&line.wSerial) {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 11));
                return;
            }
            seen_serials.push(line.wSerial);
            let Some(item) = player.m_dbInven.GetPtrFromSerial(line.wSerial).cloned() else {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 8));
                return;
            };
            if item.m_byTableCode == 19 {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 9));
                return;
            }
            if item.m_bLock {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 10));
                return;
            }
            let (sellable, _, _, std_price, _) = Self::item_proto_flags(
                tables_ref.as_deref(),
                item.m_byTableCode,
                item.m_wItemIndex,
            );
            if !sellable {
                out.push(send_err(player.m_dwDalant, player.m_dwGold, 15));
                return;
            }
            let amt = if IsOverLapItem(item.m_byTableCode) {
                if u64::from(line.byAmount) > item.m_dwDur || line.byAmount == 0 {
                    out.push(send_err(player.m_dwDalant, player.m_dwGold, 12));
                    return;
                }
                u64::from(line.byAmount)
            } else {
                1u64
            };
            // Native `CItemStore::IsBuy` (`.c:256275`): half price, less for worn items, less tax
            // for items of the seller's own race, paid in gold for gold items.
            let mut price = amt * u64::from(std_price) / 2;
            let tables = tables_ref.as_deref();
            let proto = tables.and_then(|t| t.get_item_proto(item.m_byTableCode, item.m_wItemIndex));
            if IsAbrItem(item.m_byTableCode) {
                let full = tables.map_or(0, |t| t.GetItemDurPoint(item.m_byTableCode, item.m_wItemIndex));
                if full > 0 {
                    let rate = (item.m_dwDur as f64 / f64::from(full)).min(1.0);
                    price = price * (rate * 10_000.0) as u64 / 10_000;
                }
            }
            let own_race = proto.as_ref().is_none_or(|p| {
                p.civil.as_bytes().get(usize::from(player.race_index()) * 2) == Some(&b'1')
            });
            if own_race {
                price = price * (10_000 - tax) / 10_000;
            }
            if matches!(proto.map_or(0, |p| p.money_type), 1 | 3) {
                profit_gold = profit_gold.saturating_add(price);
            } else {
                profit_dalant = profit_dalant.saturating_add(price);
            }
            mutations.push((item.m_byStorageIndex, amt));
        }

        if u64::from(player.m_dwDalant).saturating_add(profit_dalant) > u64::from(MAX_DALANT)
            || u64::from(player.m_dwGold).saturating_add(profit_gold) > u64::from(MAX_GOLD)
        {
            out.push(send_err(player.m_dwDalant, player.m_dwGold, 18));
            return;
        }

        for (idx, amt) in mutations {
            let tbl = player.m_dbInven.m_pStorageList[usize::from(idx)].m_byTableCode;
            if IsOverLapItem(tbl) {
                let _ = player.Emb_AlterDurPoint(STORAGE_POS_INVEN, idx, -(amt as i64));
            } else {
                let _ = player.Emb_DelStorage(STORAGE_POS_INVEN, idx);
            }
        }
        player.m_dwDalant += profit_dalant as u32;
        player.m_dwGold += profit_gold as u32;

        out.push(Self::frame_for_slot(
            slot,
            _sell_store_result_zocl {
                bSucc: 1,
                dwLeftDalant: player.m_dwDalant,
                dwLeftGold: player.m_dwGold,
                dwProfitDanlant: profit_dalant as u32,
                dwProfitGold: profit_gold as u32,
                byDiscountRate: 0,
                byRetCode: 0,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_ExchangeDalantForGold` @ `0x1400B0D30` (`[12, 10]` -> `[12, 13]`).
    pub fn pc_ExchangeDalantForGold(
        &mut self,
        slot: u16,
        dwDalant: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let rate_cfg = self.m_EconomyRate;
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if player.m_dwDalant < dwDalant {
            out.push(Self::frame_for_slot(
                slot,
                _exchange_money_result_zocl {
                    byErrCode: 3,
                    dwLeftDalant: player.m_dwDalant,
                    dwLeftGold: player.m_dwGold,
                }
                .encode(),
            ));
            return;
        }
        let nR = rate_cfg.eGetRate(player.race_index());
        let dwDstDalant = dwDalant - (dwDalant % nR);
        let dwTex = ((dwDstDalant as f32) * 0.10) as u32;
        let total_cost = u64::from(dwDstDalant) + u64::from(dwTex);
        let dwExcGold = dwDstDalant / nR;

        let byErrCode = if dwExcGold == 0 || total_cost > u64::from(player.m_dwDalant) {
            1
        } else if u64::from(player.m_dwGold) + u64::from(dwExcGold) > u64::from(MAX_GOLD) {
            2
        } else {
            player.m_dwDalant -= total_cost as u32;
            player.m_dwGold += dwExcGold;
            0
        };

        out.push(Self::frame_for_slot(
            slot,
            _exchange_money_result_zocl {
                byErrCode,
                dwLeftDalant: player.m_dwDalant,
                dwLeftGold: player.m_dwGold,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_ExchangeGoldForDalant` @ `0x1400B11D0` (`[12, 11]` -> `[12, 13]`).
    pub fn pc_ExchangeGoldForDalant(
        &mut self,
        slot: u16,
        dwGold: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let rate_cfg = self.m_EconomyRate;
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if dwGold == 0 || player.m_dwGold < dwGold {
            out.push(Self::frame_for_slot(
                slot,
                _exchange_money_result_zocl {
                    byErrCode: 3,
                    dwLeftDalant: player.m_dwDalant,
                    dwLeftGold: player.m_dwGold,
                }
                .encode(),
            ));
            return;
        }
        let nR = u64::from(rate_cfg.eGetRate(player.race_index()));
        let gross = u64::from(dwGold) * nR;
        let fee_pct = u64::from(rate_cfg.gold_to_dalant_fee_pct.min(50));
        let net = gross.saturating_sub(gross * fee_pct / 100);

        let byErrCode = if u64::from(player.m_dwDalant).saturating_add(net) > u64::from(MAX_DALANT)
        {
            2
        } else {
            player.m_dwGold -= dwGold;
            player.m_dwDalant += net as u32;
            0
        };

        out.push(Self::frame_for_slot(
            slot,
            _exchange_money_result_zocl {
                byErrCode,
                dwLeftDalant: player.m_dwDalant,
                dwLeftGold: player.m_dwGold,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkCreateCostIsFreeRequest` (`[34, 24]` -> `[34, 25]`).
    pub fn pc_TrunkCreateCostIsFreeRequest(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        out.push(Self::frame_for_slot(
            slot,
            _trunk_create_cost_is_free_result_zocl {
                byRet: u8::from(player.m_Trunk.m_bCreateTrunkFree),
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkEstRequest` @ `0x1400B4950` (`[34, 1]` -> `[34, 2]`).
    pub fn pc_TrunkEstRequest(
        &mut self,
        slot: u16,
        req: &_trunk_est_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let pw = read_fixed_cstr(&req.wszPassword);
        let ans = read_fixed_cstr(&req.wszHintAnswer);
        let cost = if player.m_Trunk.m_bCreateTrunkFree {
            0
        } else {
            TRUNK_EST_DALANT_COST
        };

        let byRetCode = if pw.len() < 2 || pw.len() > 12 {
            3
        } else if player.m_Trunk.m_byTrunkSlotNum > 0 {
            5
        } else if player.m_dwDalant < cost {
            6
        } else {
            player.m_dwDalant -= cost;
            player.m_Trunk.m_byTrunkSlotNum = 20;
            player.m_Trunk.m_wszTrunkPasswd = pw;
            player.m_Trunk.m_byTrunkHintIndex = req.byHintIndex;
            player.m_Trunk.m_wszTrunkHintAnswer = ans;
            player.m_Trunk.m_dTrunkDalant = 0.0;
            player.m_Trunk.m_dTrunkGold = 0.0;
            player.m_Trunk.m_bTrunkOpen = true;
            0
        };

        out.push(Self::frame_for_slot(
            slot,
            _trunk_est_result_zocl {
                byRetCode,
                dwLeftDalant: player.m_dwDalant,
                szPW: [0; 16],
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkDownloadRequest` @ `0x1400B4880` (`[34, 3]` -> `[34, 4]`).
    pub fn pc_TrunkDownloadRequest(
        &mut self,
        slot: u16,
        req: &_trunk_download_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let pw = read_fixed_cstr(&req.wszPassword);
        let byRetCode = if player.m_Trunk.m_byTrunkSlotNum == 0 {
            2
        } else if pw != player.m_Trunk.m_wszTrunkPasswd {
            1
        } else {
            player.m_Trunk.m_bTrunkOpen = true;
            0
        };

        let mut List = Vec::new();
        if byRetCode == 0 {
            let lim = usize::from(player.m_Trunk.m_byTrunkSlotNum).min(MAX_TRUNK_SLOTS);
            for i in 0..lim {
                let item = &player.m_Trunk.m_dbTrunk.m_pStorageList[i];
                if item.m_bLoad {
                    List.push(_trunk_download_result_zocl_list {
                        wSerial: item.m_wSerial,
                        byTableCode: item.m_byTableCode,
                        wItemIndex: item.m_wItemIndex,
                        dwDurPoint: item.m_dwDur,
                        byClientIndex: item.m_byClientIndex,
                        dwUptInfo: item.m_dwLv,
                        byRace: player.m_Trunk.m_byItemSlotRace[i],
                        byCsMethod: item.m_byCsMethod,
                        dwT: item.m_dwT,
                    });
                }
            }
        }

        out.push(Self::frame_for_slot(
            slot,
            _trunk_download_result_zocl {
                byRetCode,
                dDalant: player.m_Trunk.m_dTrunkDalant,
                dGold: player.m_Trunk.m_dTrunkGold,
                byPackNum: player.m_Trunk.m_byTrunkSlotNum / 20,
                byExtPackNum: 0,
                ExtList: Vec::new(),
                List,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkExtendRequest` (`[34, 7]` -> `[34, 8]`).
    pub fn pc_TrunkExtendRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let byRetCode = if !player.m_Trunk.m_bTrunkOpen || player.m_Trunk.m_byTrunkSlotNum == 0 {
            2
        } else if usize::from(player.m_Trunk.m_byTrunkSlotNum) >= MAX_TRUNK_SLOTS {
            5
        } else if player.m_dwDalant < TRUNK_EXTEND_DALANT_COST {
            6
        } else {
            player.m_dwDalant -= TRUNK_EXTEND_DALANT_COST;
            player.m_Trunk.m_byTrunkSlotNum = (player.m_Trunk.m_byTrunkSlotNum + 20).min(100);
            0
        };
        let packs = player.m_Trunk.m_byTrunkSlotNum / 20;
        out.push(Self::frame_for_slot(
            slot,
            _Exttrunk_extend_result_zocl {
                byRetCode,
                byPackNum: packs,
                byExtendNum: packs.saturating_sub(1),
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkIoMoveRequest` @ `0x1400B5480` (`[34, 14]` -> `[34, 17]`).
    pub fn pc_TrunkIoMoveRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_move_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let tables_ref = self.data_tables.clone();
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_Trunk.m_bTrunkOpen {
            out.push(Self::frame_for_slot(
                slot,
                _trunk_io_result_zocl {
                    byCase: 0,
                    byRetCode: 2,
                    dwLeftDalant: player.m_dwDalant,
                    dwConsumDanlant: 0,
                }
                .encode(),
            ));
            return;
        }

        let mut fee_spent = 0u32;
        let byRetCode: u8 = if req.byStartStorageIndex == STORAGE_POS_INVEN
            && req.byTarStorageIndex == STORAGE_POS_TRUNK
        {
            let Some(item) = player.m_dbInven.GetPtrFromSerial(req.wItemSerial).cloned() else {
                out.push(Self::frame_for_slot(
                    slot,
                    _trunk_io_result_zocl {
                        byCase: 0,
                        byRetCode: 1,
                        dwLeftDalant: player.m_dwDalant,
                        dwConsumDanlant: 0,
                    }
                    .encode(),
                ));
                return;
            };
            let (_, _, stor_ok, _, fee) = Self::item_proto_flags(
                tables_ref.as_deref(),
                item.m_byTableCode,
                item.m_wItemIndex,
            );
            let trunk_lim = usize::from(player.m_Trunk.m_byTrunkSlotNum).min(MAX_TRUNK_SLOTS);
            if item.m_bLock || !stor_ok {
                4
            } else if player.m_dwDalant < fee {
                6
            } else if let Some(dst_idx) = player.m_Trunk.m_dbTrunk.GetIndexEmptyCon(trunk_lim) {
                let _ = player.Emb_DelStorage(STORAGE_POS_INVEN, item.m_byStorageIndex);
                player.m_dwDalant -= fee;
                fee_spent = fee;
                let mut tr_item = item;
                tr_item.m_bLoad = true;
                tr_item.m_byStorageIndex = dst_idx;
                tr_item.m_byClientIndex = req.byClientSlotIndex.min(99);
                player.m_Trunk.m_byItemSlotRace[usize::from(dst_idx)] = player.race_index();
                player.m_Trunk.m_dbTrunk.m_pStorageList[usize::from(dst_idx)] = tr_item;
                0
            } else {
                5
            }
        } else if req.byStartStorageIndex == STORAGE_POS_TRUNK
            && req.byTarStorageIndex == STORAGE_POS_INVEN
        {
            let Some(item) = player
                .m_Trunk
                .m_dbTrunk
                .GetPtrFromSerial(req.wItemSerial)
                .cloned()
            else {
                out.push(Self::frame_for_slot(
                    slot,
                    _trunk_io_result_zocl {
                        byCase: 0,
                        byRetCode: 1,
                        dwLeftDalant: player.m_dwDalant,
                        dwConsumDanlant: 0,
                    }
                    .encode(),
                ));
                return;
            };
            let slot_race = player.m_Trunk.m_byItemSlotRace[usize::from(item.m_byStorageIndex)];
            if slot_race != 0xFF && slot_race != player.race_index() {
                7
            } else if player
                .m_dbInven
                .GetIndexEmptyCon(player.active_inven_capacity())
                .is_none()
            {
                5
            } else {
                let src_idx = item.m_byStorageIndex;
                let _ = player.Emb_DelStorage(STORAGE_POS_TRUNK, src_idx);
                player.m_Trunk.m_byItemSlotRace[usize::from(src_idx)] = 0xFF;
                let _ = player.Emb_AddInven(item);
                0
            }
        } else {
            3
        };

        out.push(Self::frame_for_slot(
            slot,
            _trunk_io_result_zocl {
                byCase: 0,
                byRetCode,
                dwLeftDalant: player.m_dwDalant,
                dwConsumDanlant: fee_spent,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkIoSwapRequest` (`[34, 15]` -> `[34, 17]`).
    pub fn pc_TrunkIoSwapRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_swap_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_Trunk.m_bTrunkOpen {
            return;
        }
        let byRetCode = if req.byStartStorageIndex == STORAGE_POS_INVEN
            && req.byTarStorageIndex == STORAGE_POS_TRUNK
        {
            let inv_opt = player.m_dbInven.GetPtrFromSerial(req.wStartItemSerial).cloned();
            let trk_opt = player
                .m_Trunk
                .m_dbTrunk
                .GetPtrFromSerial(req.wTarItemSerial)
                .cloned();
            if let (Some(mut inv), Some(mut trk)) = (inv_opt, trk_opt) {
                let s_race = player.m_Trunk.m_byItemSlotRace[usize::from(trk.m_byStorageIndex)];
                if s_race != 0xFF && s_race != player.race_index() {
                    7
                } else {
                    let inv_idx = inv.m_byStorageIndex;
                    let trk_idx = trk.m_byStorageIndex;
                    inv.m_byStorageIndex = trk_idx;
                    trk.m_byStorageIndex = inv_idx;
                    player.m_Trunk.m_byItemSlotRace[usize::from(trk_idx)] = player.race_index();
                    player.m_Trunk.m_dbTrunk.m_pStorageList[usize::from(trk_idx)] = inv;
                    player.m_dbInven.m_pStorageList[usize::from(inv_idx)] = trk;
                    0
                }
            } else {
                1
            }
        } else {
            3
        };
        out.push(Self::frame_for_slot(
            slot,
            _trunk_io_result_zocl {
                byCase: 1,
                byRetCode,
                dwLeftDalant: player.m_dwDalant,
                dwConsumDanlant: 0,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkIoMergeRequest` (`[34, 16]` -> `[34, 17]`).
    pub fn pc_TrunkIoMergeRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_merge_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_Trunk.m_bTrunkOpen || req.wMoveAmount == 0 {
            return;
        }
        let move_amt = u64::from(req.wMoveAmount);
        let byRetCode = if req.byStartStorageIndex == STORAGE_POS_INVEN
            && req.byTarStorageIndex == STORAGE_POS_TRUNK
        {
            let s_opt = player.m_dbInven.GetPtrFromSerial(req.wStartItemSerial).cloned();
            let t_opt = player
                .m_Trunk
                .m_dbTrunk
                .GetPtrFromSerial(req.wTarItemSerial)
                .cloned();
            if let (Some(s), Some(t)) = (s_opt, t_opt) {
                if IsOverLapItem(s.m_byTableCode)
                    && s.m_byTableCode == t.m_byTableCode
                    && s.m_wItemIndex == t.m_wItemIndex
                    && move_amt <= s.m_dwDur
                    && t.m_dwDur + move_amt <= MAX_OVERLAP_STACK
                {
                    let _ = player.Emb_AlterDurPoint(
                        STORAGE_POS_INVEN,
                        s.m_byStorageIndex,
                        -(move_amt as i64),
                    );
                    let _ = player.Emb_AlterDurPoint(
                        STORAGE_POS_TRUNK,
                        t.m_byStorageIndex,
                        move_amt as i64,
                    );
                    0
                } else {
                    4
                }
            } else {
                1
            }
        } else {
            3
        };
        out.push(Self::frame_for_slot(
            slot,
            _trunk_io_result_zocl {
                byCase: 2,
                byRetCode,
                dwLeftDalant: player.m_dwDalant,
                dwConsumDanlant: 0,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkIoMoneyRequest` (`[34, 18]` -> `[34, 19]`).
    pub fn pc_TrunkIoMoneyRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_money_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_Trunk.m_bTrunkOpen {
            return;
        }
        let byRetCode = if req.byCase == 0 {
            // Deposit character -> trunk
            let next_td = player.m_Trunk.m_dTrunkDalant + f64::from(req.dwDalant);
            let next_tg = player.m_Trunk.m_dTrunkGold + f64::from(req.dwGold);
            if player.m_dwDalant < req.dwDalant
                || player.m_dwGold < req.dwGold
                || next_td > f64::from(MAX_DALANT)
                || next_tg > f64::from(MAX_GOLD)
            {
                6
            } else {
                player.m_dwDalant -= req.dwDalant;
                player.m_dwGold -= req.dwGold;
                player.m_Trunk.m_dTrunkDalant = next_td;
                player.m_Trunk.m_dTrunkGold = next_tg;
                0
            }
        } else {
            // Withdraw trunk -> character
            let td = player.m_Trunk.m_dTrunkDalant.trunc() as u64;
            let tg = player.m_Trunk.m_dTrunkGold.trunc() as u64;
            if u64::from(req.dwDalant) > td
                || u64::from(req.dwGold) > tg
                || u64::from(player.m_dwDalant) + u64::from(req.dwDalant) > u64::from(MAX_DALANT)
                || u64::from(player.m_dwGold) + u64::from(req.dwGold) > u64::from(MAX_GOLD)
            {
                6
            } else {
                player.m_Trunk.m_dTrunkDalant -= f64::from(req.dwDalant);
                player.m_Trunk.m_dTrunkGold -= f64::from(req.dwGold);
                player.m_dwDalant += req.dwDalant;
                player.m_dwGold += req.dwGold;
                0
            }
        };

        out.push(Self::frame_for_slot(
            slot,
            _trunk_io_money_result_zocl {
                byRetCode,
                dTrunkDalant: player.m_Trunk.m_dTrunkDalant,
                dTrunkGold: player.m_Trunk.m_dTrunkGold,
                dwCharDalant: player.m_dwDalant,
                dwCharGold: player.m_dwGold,
                dwFeeDalant: 0,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkChangePasswdRequest` (`[34, 5]` -> `[34, 6]`).
    pub fn pc_TrunkChangePasswdRequest(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_trunk_change_passwd_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let old_pw = read_fixed_cstr(&req.wszOldPasswd);
        let new_pw = read_fixed_cstr(&req.wszNewPasswd);
        let byRetCode = if player.m_Trunk.m_byTrunkSlotNum == 0 {
            2
        } else if old_pw != player.m_Trunk.m_wszTrunkPasswd {
            1
        } else if new_pw.len() < 2 || new_pw.len() > 12 {
            3
        } else {
            player.m_Trunk.m_wszTrunkPasswd = new_pw;
            0
        };
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_trunk_change_passwd_result_zocl { byRetCode }.encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkAlterItemSlotRequest` (`[34, 9]`).
    pub fn pc_TrunkAlterItemSlotRequest(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_trunk_alter_item_slot_request_clzo,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_Trunk.m_bTrunkOpen {
            return;
        }
        let max_slots = player.m_Trunk.m_byTrunkSlotNum.min(100);
        for entry in &req.list {
            if entry.byClientSlotIndex < max_slots {
                if let Ok(ser) = u16::try_from(entry.dwItemSerial) {
                    if let Some(item) = player.m_Trunk.m_dbTrunk.GetPtrFromSerialMut(ser) {
                        item.m_byClientIndex = entry.byClientSlotIndex;
                    }
                }
            }
        }
    }

    /// Native: `CPlayer::pc_TrunkResDivisionRequest` (`[34, 10]` -> `[34, 11]`) and
    /// `pc_TrunkPotionDivisionRequest` (`[34, 12]` -> `[34, 13]`).
    pub fn pc_TrunkDivisionRequest(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_trunk_division_request_clzo,
        res_minor: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_Trunk.m_bTrunkOpen || req.byMoveAmount == 0 || req.wStartSerial == req.wTarSerial {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_trunk_division_result_zocl {
                    byErrCode: 1,
                    ..Default::default()
                }
                .encode(res_minor),
            ));
            return;
        }
        let Some(src_idx) = player.m_Trunk.m_dbTrunk.find_by_serial(req.wStartSerial) else {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_trunk_division_result_zocl {
                    byErrCode: 2,
                    ..Default::default()
                }
                .encode(res_minor),
            ));
            return;
        };
        let Some(tar_idx) = player.m_Trunk.m_dbTrunk.find_by_serial(req.wTarSerial) else {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_trunk_division_result_zocl {
                    byErrCode: 2,
                    ..Default::default()
                }
                .encode(res_minor),
            ));
            return;
        };
        let src = player.m_Trunk.m_dbTrunk.m_pStorageList[src_idx].clone();
        let tar = player.m_Trunk.m_dbTrunk.m_pStorageList[tar_idx].clone();
        if !src.m_bLoad
            || !tar.m_bLoad
            || src.m_byTableCode != tar.m_byTableCode
            || src.m_wItemIndex != tar.m_wItemIndex
            || src.m_dwDur < u64::from(req.byMoveAmount)
            || tar.m_dwDur >= crate::inventory::MAX_OVERLAP_STACK
        {
            out.push(Self::frame_for_slot(
                slot,
                zs_protocol::item_wire::_trunk_division_result_zocl {
                    byErrCode: 3,
                    ..Default::default()
                }
                .encode(res_minor),
            ));
            return;
        }
        let room = crate::inventory::MAX_OVERLAP_STACK.saturating_sub(tar.m_dwDur);
        let move_amt = u64::from(req.byMoveAmount).min(room);
        let new_src_dur = src.m_dwDur.saturating_sub(move_amt);
        let new_tar_dur = tar.m_dwDur.saturating_add(move_amt);
        if new_src_dur == 0 {
            player.m_Trunk.m_dbTrunk.m_pStorageList[src_idx].clear_preserving_index();
        } else {
            player.m_Trunk.m_dbTrunk.m_pStorageList[src_idx].m_dwDur = new_src_dur;
        }
        player.m_Trunk.m_dbTrunk.m_pStorageList[tar_idx].m_dwDur = new_tar_dur;
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_trunk_division_result_zocl {
                byErrCode: 0,
                wParentSerial: src.m_wSerial,
                byParentAmount: new_src_dur.min(crate::inventory::MAX_OVERLAP_STACK) as u8,
                wChildSerial: tar.m_wSerial,
                byChildAmount: new_tar_dur.min(crate::inventory::MAX_OVERLAP_STACK) as u8,
            }
            .encode(res_minor),
        ));
    }

    /// Native: `CPlayer::pc_TrunkPwHintIndexRequest` (`[34, 20]` -> `[34, 21]`).
    pub fn pc_TrunkPwHintIndexRequest(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        let (byRetCode, byHintIndex) = if player.m_Trunk.m_byTrunkSlotNum == 0 {
            (2, 0)
        } else {
            (0, player.m_Trunk.m_byTrunkHintIndex)
        };
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_trunk_pw_hint_index_result_zocl {
                byRetCode,
                byHintIndex,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkHintAnswerRequest` (`[34, 22]` -> `[34, 23]`).
    pub fn pc_TrunkHintAnswerRequest(
        &self,
        slot: u16,
        req: &zs_protocol::item_wire::_trunk_hint_answer_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        let answer = read_fixed_cstr(&req.wszHintAnswer);
        let mut pw_buf = [0u8; 13];
        let byRetCode = if player.m_Trunk.m_byTrunkSlotNum == 0 {
            2
        } else if answer != player.m_Trunk.m_wszTrunkHintAnswer {
            1
        } else {
            let bytes = player.m_Trunk.m_wszTrunkPasswd.as_bytes();
            let n = bytes.len().min(12);
            pw_buf[..n].copy_from_slice(&bytes[..n]);
            0
        };
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_trunk_hint_answer_result_zocl {
                byRetCode,
                wszPassword: pw_buf,
            }
            .encode(),
        ));
    }

    /// Native: `CashItemRemoteStore::BuyByCash` @ `0x14026B410` (`[57, 3]` -> async ACID PostgreSQL 17 debit -> `[57, 4]`).
    /// Prepares a validated `PendingCashOrder` ready to be pushed to `zs-db` (`DqsRequest::PurchaseCashItems`).
    pub fn prepare_cash_shop_purchase(
        &mut self,
        slot: u16,
        account_serial: u32,
        req: &_request_csi_buy_clzo,
    ) -> Result<PendingCashOrder, u8> {
        if req.item.is_empty() || req.item.len() > 20 {
            return Err(1);
        }
        let Some(player) = self.players.get(usize::from(slot)) else {
            return Err(2);
        };
        let empty = player
            .m_dbInven
            .GetNumEmptyCon(player.active_inven_capacity());
        if empty < req.item.len() {
            return Err(3);
        }

        let mut total_cost = 0i64;
        let mut adjust_disc = false;
        let mut items = Vec::with_capacity(req.item.len());
        for line in &req.item {
            if line.nPrice <= 0 {
                return Err(4);
            }
            let unit_cost = if line.byDiscount > 0 && line.byDiscount < 100 {
                adjust_disc = true;
                i64::from(line.nPrice) * i64::from(100 - line.byDiscount) / 100
            } else {
                i64::from(line.nPrice)
            };
            if unit_cost <= 0 {
                return Err(4);
            }
            total_cost = total_cost.saturating_add(unit_cost);
            let dur = if IsOverLapItem(line.byTblCode) {
                u64::from(line.byOverlapNum.clamp(1, MAX_OVERLAP_STACK as u8))
            } else {
                1
            };
            let sock = if line.byTblCode <= 7 { 7 } else { 0 };
            items.push(_STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: 0,
                m_byTableCode: line.byTblCode,
                m_wItemIndex: line.wItemIdx,
                m_dwDur: dur,
                m_dwLv: GetBitAfterSetLimSocket(sock),
                m_wSerial: crate::inventory::INVALID_ITEM_SERIAL,
                m_bLock: false,
                m_byClientIndex: 0,
                m_byCsMethod: 0,
                m_dwT: 0,
            });
        }

        self.m_u64NextCashOrderId = self.m_u64NextCashOrderId.wrapping_add(1).max(1);
        Ok(PendingCashOrder {
            request_id: self.m_u64NextCashOrderId,
            account_serial,
            slot,
            total_cash_cost: total_cost,
            b_adjust_discount: adjust_disc,
            items,
        })
    }

    /// Finalizes a `PendingCashOrder` once `zs-db` returns `DqsResponse::CashPurchaseCompleted`.
    pub fn complete_cash_shop_purchase(
        &mut self,
        order: PendingCashOrder,
        new_cash_balance: Result<i64, String>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(rem_cash) = new_cash_balance else {
            return;
        };
        let Some(player) = self.players.get_mut(usize::from(order.slot)) else {
            return;
        };
        let mut minted = Vec::with_capacity(order.items.len());
        for mut item in order.items {
            item.m_wSerial = player.GetNewItemSerial();
            let ser = item.m_wSerial;
            if player.Emb_AddInven(item.clone()).is_some() {
                minted.push(_result_csi_buy_zocl_item {
                    byTblCode: item.m_byTableCode,
                    wItemIdx: item.m_wItemIndex,
                    dwDur: item.m_dwDur as u32,
                    dwUp: item.m_dwLv,
                    dwItemSerial: u32::from(ser),
                    byCsMethod: item.m_byCsMethod,
                    dwT: item.m_dwT,
                });
            }
        }
        let _ = _delete_storage_inform_zocl::SIZE;
        out.push(Self::frame_for_slot(
            order.slot,
            _result_csi_buy_zocl {
                nCashAmount: rem_cash.clamp(0, i64::from(i32::MAX)) as i32,
                bAdjustDiscount: order.b_adjust_discount,
                item: minted,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_LimitItemNumRequest` @ `0x1400B10B0` (`.c:113888-113952`)
    /// -> `CPlayer::SendMsg_StoreLimitItemAmountInfo` @ `0x14009E1C0` (`.c:102744-102775`).
    /// Sent by the 4.15 client when clicking an NPC Item Trade button (`[12, 17]` -> `[12, 18]`).
    pub fn pc_LimitItemNumRequest(
        &self,
        slot: u16,
        dw_store_index: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        if !player.m_bLoad {
            return;
        }
        out.push(Self::frame_for_slot(
            slot,
            _limit_item_num_info_zocl {
                dwStoreIndex: dw_store_index,
                LimitItemInfo: Vec::new(),
            }
            .encode(),
        ));
    }

    /// Native: `CashItemRemoteStore::GoodsList` @ `0x14026A250` (`.c:322617-322636`)
    /// -> `CashItemRemoteStore::Inform_GoodsList` (`.c:327409-327413`, `[57, 1]` -> `[57, 2]`).
    pub fn pc_CashShopGoodsListRequest(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(player) = self.players.get(usize::from(slot)) else {
            return;
        };
        if !player.m_bLoad {
            return;
        }
        out.push(Self::frame_for_slot(
            slot,
            _result_csi_goods_list_zocl::default().encode(),
        ));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use zs_data::_map_fld;
    use zs_protocol::item_wire::{
        _STORAGE_POS_INDIV, _buy_store_request_clzo, _buy_store_request_clzo_list,
        _downgrade_item_request_clzo, _itembox_take_request_clzo, _request_csi_buy_clzo,
        _request_csi_buy_clzo_item, _sell_store_request_clzo, _sell_store_request_clzo_list,
        _trunk_download_request_clzo, _trunk_est_request_clzo, _trunk_io_money_request_clzo,
        _trunk_io_move_request_clzo, _upgrade_item_request_clzo,
    };
    use zs_world::{CBsp, CMapData};

    use crate::inventory::{STORAGE_POS_EQUIP, STORAGE_POS_INVEN, STORAGE_POS_TRUNK};
    use crate::upgrade_and_loot::GetItemUpgedLv;
    use crate::SimConfig;

    fn test_map() -> Vec<CMapData> {
        let fld = _map_fld {
            m_dwIndex: 0,
            m_strCode: "NeutralB".to_string(),
            m_strFileName: "NeutralB".to_string(),
            m_nMapType: 0,
            m_nRaceVillageCode: 0,
            m_nLevelLimit: 1,
            m_nUpLevelLim: 100,
            ..Default::default()
        };
        vec![CMapData::OpenMap(fld, CBsp::default())]
    }

    #[test]
    fn m4_end_to_end_equip_aoi_itembox_upgrade_store_exchange_trunk_and_cashshop() {
        let mut sim = CMainThread::new(SimConfig::default(), test_map());
        // Spawn player 0 in map 0 so AOI & store distance checks operate live
        {
            let p = &mut sim.players[0];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = 101;
            p.m_wszAvatorName = "Nyx".to_string();
            p.m_byRaceCode = 0;
            p.m_byLevel = 55;
            p.m_dwDalant = 10_000_000;
            p.m_dwGold = 5_000;
            p.m_byBagNum = 2;
            p.m_wMapIndex = 0;
            p.m_fCurPos = [10.0, 0.0, 10.0];
        }
        if let Some((_sx, _sy, flat)) = sim.maps[0].GetSectorIndex(10.0, 10.0) {
            sim.maps[0].insert_player_in_sector(flat, 0);
            sim.players[0].m_curSectorFlat = Some(flat);
        }

        let mut out = Vec::new();

        // 1. Mint weapon (iw), talic (ir), upgrade tool (im), and potion (ip) via dev_loot_item
        assert_eq!(sim.dev_loot_item(0, "iwswd01", 1, None, 0, &mut out), 1);
        assert_eq!(sim.dev_loot_item(0, "irtal01", 5, None, 0, &mut out), 5);
        assert_eq!(sim.dev_loot_item(0, "imupg01", 1, None, 0, &mut out), 1);
        let wep_ser = sim.players[0].m_dbInven.m_pStorageList[0].m_wSerial;
        let tal_ser = sim.players[0].m_dbInven.m_pStorageList[1].m_wSerial;
        let tool_ser = sim.players[0].m_dbInven.m_pStorageList[6].m_wSerial;

        // 2. Equip weapon -> broadcasts [3, 34] _other_shape_change_zocl & updates m_EquipKey[6]
        out.clear();
        sim.pc_EquipPart(
            0,
            _STORAGE_POS_INDIV {
                byStorageCode: STORAGE_POS_INVEN,
                wItemSerial: wep_ser,
                byNum: 1,
            },
            &mut out,
        );
        assert!(sim.players[0].m_dbEquip.m_pStorageList[6].m_bLoad);
        assert!(out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 34))));

        // 3. Force 100% upgrade (%100succ) -> +1 Keen Talic on equipped weapon, then downgrade back to +0
        sim.players[0].m_bCheat_100SuccMake = true;
        out.clear();
        sim.pc_UpgradeItem(
            0,
            &_upgrade_item_request_clzo {
                m_posUpgItem: _STORAGE_POS_INDIV {
                    byStorageCode: STORAGE_POS_EQUIP,
                    wItemSerial: wep_ser,
                    byNum: 1,
                },
                m_posTalik: _STORAGE_POS_INDIV {
                    byStorageCode: STORAGE_POS_INVEN,
                    wItemSerial: tal_ser,
                    byNum: 1,
                },
                m_posToolItem: _STORAGE_POS_INDIV {
                    byStorageCode: STORAGE_POS_INVEN,
                    wItemSerial: tool_ser,
                    byNum: 1,
                },
                byJewelNum: 0,
                m_posUpgJewel: [_STORAGE_POS_INDIV::default(); 4],
            },
            &mut out,
        );
        assert_eq!(GetItemUpgedLv(sim.players[0].m_dbEquip.m_pStorageList[6].m_dwLv), 1);

        let tal2_ser = sim.players[0].m_dbInven.m_pStorageList[2].m_wSerial;
        sim.pc_DowngradeItem(
            0,
            &_downgrade_item_request_clzo {
                m_posUpgItem: _STORAGE_POS_INDIV {
                    byStorageCode: STORAGE_POS_EQUIP,
                    wItemSerial: wep_ser,
                    byNum: 1,
                },
                m_posTalik: _STORAGE_POS_INDIV {
                    byStorageCode: STORAGE_POS_INVEN,
                    wItemSerial: tal2_ser,
                    byNum: 1,
                },
                m_posToolItem: _STORAGE_POS_INDIV {
                    byStorageCode: STORAGE_POS_INVEN,
                    wItemSerial: tool_ser,
                    byNum: 1,
                },
            },
            &mut out,
        );
        assert_eq!(GetItemUpgedLv(sim.players[0].m_dbEquip.m_pStorageList[6].m_dwLv), 0);

        // 4. Unequip weapon, throw to CItemBox ground loot [3, 20], and pick back up [7, 2] -> [3, 28]
        sim.pc_OffPart(
            0,
            _STORAGE_POS_INDIV {
                byStorageCode: STORAGE_POS_EQUIP,
                wItemSerial: wep_ser,
                byNum: 1,
            },
            &mut out,
        );
        out.clear();
        sim.pc_ThrowStorageItem(
            0,
            _STORAGE_POS_INDIV {
                byStorageCode: STORAGE_POS_INVEN,
                wItemSerial: wep_ser,
                byNum: 1,
            },
            &mut out,
        );
        assert!(sim.m_ItemBoxes[0].m_bLive);
        assert!(out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 20))));

        sim.tick_count += 20;
        out.clear();
        sim.pc_TakeGroundingItem(
            0,
            _itembox_take_request_clzo {
                wItemBoxIndex: 0,
                wAddSerial: 0xFFFF,
            },
            &mut out,
        );
        assert!(!sim.m_ItemBoxes[0].m_bLive);
        assert!(out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 28))));

        // 5. NPC Store Buy & Sell + Dalant <-> Gold Exchange
        sim.m_Stores.push(CItemStore {
            m_dwStoreIndex: 7,
            m_strStoreCode: "BellatoArmory".to_string(),
            m_wMapIndex: 0,
            m_byNpcRaceCode: 0,
            m_fCenterPos: [12.0, 0.0, 12.0],
            m_nStoreTrade: 1,
            m_items: vec![Some(StoreOfferItem {
                table_code: 0,
                item_index: 3,
                item_code: "iuarm03".to_string(),
                money_type: 0,
                dalant_price: 5_000,
                gold_price: 0,
                point_price: 0,
                default_dur: 1,
                max_sockets: 5,
            })],
        });
        let dalant_before = sim.players[0].m_dwDalant;
        sim.pc_BuyItemStore(
            0,
            &_buy_store_request_clzo {
                dwStoreIndex: 7,
                bUseNPCLinkIntem: 0,
                OfferList: vec![_buy_store_request_clzo_list {
                    byStorageCode: STORAGE_POS_INVEN,
                    dwGoodSerial: 0,
                    byAmount: 1,
                }],
            },
            &mut out,
        );
        // 5,000 plus the 10% trade tax.
        assert_eq!(sim.players[0].m_dwDalant, dalant_before - 5_500);

        let bought_ser = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|c| c.m_bLoad && c.m_byTableCode == 0 && c.m_wItemIndex == 3)
            .map(|c| c.m_wSerial)
            .unwrap_or(0);
        assert_ne!(bought_ser, 0);

        sim.pc_SellItemStore(
            0,
            &_sell_store_request_clzo {
                dwStoreIndex: 7,
                bUseNPCLinkIntem: 0,
                Item: vec![_sell_store_request_clzo_list {
                    byStorageCode: STORAGE_POS_INVEN,
                    byAmount: 1,
                    wSerial: bought_ser,
                }],
            },
            &mut out,
        );
        let gold_before = sim.players[0].m_dwGold;
        sim.pc_ExchangeDalantForGold(0, 10_000, &mut out);
        assert_eq!(sim.players[0].m_dwGold, gold_before + 10);
        sim.pc_ExchangeGoldForDalant(0, 10, &mut out);
        assert_eq!(sim.players[0].m_dwGold, gold_before);

        // 6. Account Bank Trunk Establish -> Download -> Move Item -> Money Deposit
        let mut pw = [0u8; 13];
        pw[..4].copy_from_slice(b"1234");
        let mut ans = [0u8; 17];
        ans[..3].copy_from_slice(b"nyx");
        sim.pc_TrunkEstRequest(
            0,
            &_trunk_est_request_clzo {
                wszPassword: pw,
                byHintIndex: 1,
                wszHintAnswer: ans,
            },
            &mut out,
        );
        assert_eq!(sim.players[0].m_Trunk.m_byTrunkSlotNum, 20);
        sim.pc_TrunkDownloadRequest(0, &_trunk_download_request_clzo { wszPassword: pw }, &mut out);
        let any_inv_ser = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|c| c.m_bLoad)
            .map(|c| c.m_wSerial)
            .unwrap_or(0);
        sim.pc_TrunkIoMoveRequest(
            0,
            &_trunk_io_move_request_clzo {
                byStartStorageIndex: STORAGE_POS_INVEN,
                byTarStorageIndex: STORAGE_POS_TRUNK,
                wItemSerial: any_inv_ser,
                byClientSlotIndex: 0,
            },
            &mut out,
        );
        assert!(sim.players[0].m_Trunk.m_dbTrunk.contains_serial(any_inv_ser));
        sim.pc_TrunkIoMoneyRequest(
            0,
            &_trunk_io_money_request_clzo {
                byCase: 0,
                dwDalant: 50_000,
                dwGold: 100,
            },
            &mut out,
        );
        assert_eq!(sim.players[0].m_Trunk.m_dTrunkDalant, 50_000.0);

        // 7. ACID CashShop Prepare & Complete ([57, 3] -> [57, 4])
        let order = sim
            .prepare_cash_shop_purchase(
                0,
                777,
                &_request_csi_buy_clzo {
                    item: vec![_request_csi_buy_clzo_item {
                        byTblCode: 13,
                        wItemIdx: 2,
                        byOverlapNum: 10,
                        nPrice: 250,
                        byDiscount: 10,
                        ..Default::default()
                    }],
                    ..Default::default()
                },
            )
            .unwrap_or_else(|_| panic!("cash order valid"));
        assert_eq!(order.total_cash_cost, 225);
        out.clear();
        sim.complete_cash_shop_purchase(order, Ok(4_775), &mut out);
        assert!(out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (57, 4))));
    }

    #[test]
    fn exchange_gold_for_dalant_applies_native_10_pct_tax() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.players[0].m_bLive = true;
        sim.players[0].m_dwDalant = 0;
        sim.players[0].m_dwGold = 10;
        let mut out = Vec::new();
        sim.pc_ExchangeGoldForDalant(0, 10, &mut out);
        // 10 Gold * 1000 rate = 10,000 gross; native 10% tax => 9,000 Dalant net.
        assert_eq!(sim.players[0].m_dwGold, 0);
        assert_eq!(sim.players[0].m_dwDalant, 9_000);
    }

    /// The server must pay what the client shows in the Sell tab: half price less 10% tax for an
    /// item of the seller's race, half price for another race, and gold for a gold item.
    #[test]
    fn live_rf_bin_sell_price_follows_tax_race_and_currency_if_present() {
        let Some(tables) = crate::test_support::live_tables() else {
            return;
        };
        let find = |table: u8, race_digit: usize, civil: u8, money: i32| {
            (0..tables.m_tblItemData[usize::from(table)].record_count() as u16)
                .find_map(|i| {
                    let p = tables.get_item_proto(table, i)?;
                    (p.exist
                        && p.is_sellable
                        && p.std_price >= 100
                        && p.money_type == money
                        && p.civil.as_bytes().get(race_digit) == Some(&civil))
                    .then_some((i, u64::from(p.std_price)))
                })
                .unwrap()
        };
        // The fighter is Bellato (race 0).
        let own = find(0, 0, b'1', 0);
        let foreign = find(0, 0, b'0', 0);
        let gold = find(8, 0, b'1', 1);
        for (table, (index, std), taxed, in_gold) in [
            (0u8, own, true, false),
            (0, foreign, false, false),
            (8, gold, true, true),
        ] {
            let mut sim =
                CMainThread::new(SimConfig::default(), vec![]).with_data_tables(Some(tables.clone()));
            sim.players[0].m_bLoad = true;
            sim.players[0].m_bLive = true;
            sim.players[0].m_byRaceCode = 0;
            sim.m_Stores.push(CItemStore {
                m_dwStoreIndex: 7,
                m_strStoreCode: "Test".to_string(),
                m_wMapIndex: 0,
                m_byNpcRaceCode: 0xFF,
                m_fCenterPos: [0.0; 3],
                m_nStoreTrade: 0,
                m_items: Vec::new(),
            });
            sim.players[0].m_dbInven.m_pStorageList[0] = crate::inventory::_STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byTableCode: table,
                m_wItemIndex: index,
                m_dwDur: 1,
                m_wSerial: 77,
                ..Default::default()
            };
            let before = (sim.players[0].m_dwDalant, sim.players[0].m_dwGold);
            let mut out = Vec::new();
            sim.pc_SellItemStore(
                0,
                &_sell_store_request_clzo {
                    dwStoreIndex: 7,
                    bUseNPCLinkIntem: 1,
                    Item: vec![_sell_store_request_clzo_list {
                        byStorageCode: STORAGE_POS_INVEN,
                        byAmount: 1,
                        wSerial: 77,
                    }],
                },
                &mut out,
            );
            let half = std / 2;
            let expected = if taxed { half * 9_000 / 10_000 } else { half } as u32;
            let gained = (
                sim.players[0].m_dwDalant - before.0,
                sim.players[0].m_dwGold - before.1,
            );
            assert!(expected > 0);
            let wanted = if in_gold { (0, expected) } else { (expected, 0) };
            assert_eq!(gained, wanted, "table {table} item {index}");
        }
    }

    #[test]
    fn live_bugs1_and_5_cora_npc_race_lookup_buy_stacked_and_force_and_sell_partial_stack() {
        // Build synthetic NPCharacter.dat (488B/row) with Cora Sundries NPC (m_nRace = 1 at offset 132)
        let mut npc_bytes = Vec::new();
        npc_bytes.extend_from_slice(&1u32.to_le_bytes());
        npc_bytes.extend_from_slice(&1u32.to_le_bytes());
        npc_bytes.extend_from_slice(&488u32.to_le_bytes());
        let mut npc_row = vec![0u8; 488];
        npc_row[0..4].copy_from_slice(&0u32.to_le_bytes());
        npc_row[4..12].copy_from_slice(b"cn_pot01");
        npc_row[132..136].copy_from_slice(&1i32.to_le_bytes()); // m_nRace = 1 (Cora)
        npc_bytes.extend_from_slice(&npc_row);

        let tables = zs_data::tables::GameDataTables {
            m_tblNPC: zs_data::CRecordData::LoadRecordData_FromBytes(
                "NPCharacter.dat",
                &npc_bytes,
                Some(488),
            )
            .expect("valid NPCharacter.dat"),
            ..Default::default()
        };
        assert_eq!(tables.get_npc_race_by_code("cn_pot01"), Some(1));

        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_byRaceCode = 2; // Cora Male -> race_index() == 1
        sim.players[0].m_dwDalant = 100_000;
        sim.players[0].m_wMapIndex = 0;
        sim.players[0].m_fCurPos = [10.0, 0.0, 10.0];

        sim.m_Stores.push(CItemStore {
            m_dwStoreIndex: 11,
            m_strStoreCode: "CoraSundries".to_string(),
            m_wMapIndex: 0,
            m_byNpcRaceCode: tables.get_npc_race_by_code("cn_pot01").unwrap_or(0xFF),
            m_fCenterPos: [10.0, 0.0, 10.0],
            m_nStoreTrade: 3, // previously mis-mapped to Accretia (2)!
            m_items: vec![
                Some(StoreOfferItem {
                    table_code: 13, // Potion (IsOverLapItem = true)
                    item_index: 1,
                    item_code: "ipphp01".to_string(),
                    money_type: 0,
                    dalant_price: 100,
                    gold_price: 0,
                    point_price: 0,
                    default_dur: 1,
                    max_sockets: 0,
                }),
                Some(StoreOfferItem {
                    table_code: 15, // Force reaver -> STORAGE_POS_FORCE (3)
                    item_index: 5,
                    item_code: "icvel01".to_string(),
                    money_type: 0,
                    dalant_price: 2_000,
                    gold_price: 0,
                    point_price: 0,
                    default_dur: 1,
                    max_sockets: 0,
                }),
            ],
        });

        // Buy 50 stacked potions into INVEN + 1 Force reaver into FORCE
        let mut out = Vec::new();
        sim.pc_BuyItemStore(
            0,
            &_buy_store_request_clzo {
                dwStoreIndex: 11,
                bUseNPCLinkIntem: 0,
                OfferList: vec![
                    _buy_store_request_clzo_list {
                        byStorageCode: STORAGE_POS_INVEN,
                        dwGoodSerial: 0,
                        byAmount: 50,
                    },
                    _buy_store_request_clzo_list {
                        byStorageCode: STORAGE_POS_FORCE,
                        dwGoodSerial: 1,
                        byAmount: 1,
                    },
                ],
            },
            &mut out,
        );
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (12, 2))));
        // 7,000 plus the 10% trade tax.
        assert_eq!(sim.players[0].m_dwDalant, 100_000 - 7_700);
        let pot = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|c| c.m_bLoad && c.m_byTableCode == 13)
            .cloned()
            .expect("bought potion stack");
        assert_eq!(pot.m_dwDur, 50);
        assert!(sim.players[0]
            .m_dbForce
            .m_pStorageList
            .iter()
            .any(|c| c.m_bLoad && c.m_byTableCode == 15 && c.m_wItemIndex == 5));

        // Sell 20 of 50 stacked potions back to the same Cora store -> must succeed (byRetCode == 0)
        out.clear();
        sim.pc_SellItemStore(
            0,
            &_sell_store_request_clzo {
                dwStoreIndex: 11,
                bUseNPCLinkIntem: 0,
                Item: vec![_sell_store_request_clzo_list {
                    byStorageCode: STORAGE_POS_INVEN,
                    byAmount: 20,
                    wSerial: pot.m_wSerial,
                }],
            },
            &mut out,
        );
        let sell_resp = out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (12, 5)))
            .expect("expected [12, 5] sell result");
        assert_eq!(sell_resp.payload[0], 1, "bSucc must be 1");
        let rem = sim.players[0]
            .m_dbInven
            .GetPtrFromSerial(pot.m_wSerial)
            .expect("remaining potion stack");
        assert_eq!(rem.m_dwDur, 30);
    }

    #[test]
    fn stack_200_buy_drop_pickup_sell_roundtrip_without_99_truncation() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_dwAvatorSerial = 4001;
        sim.players[0].m_byRaceCode = 2; // Cora Male
        sim.players[0].m_dwDalant = 500_000;
        sim.players[0].m_wMapIndex = 0;
        sim.players[0].m_fCurPos = [10.0, 0.0, 10.0];
        sim.tick_count = 100;

        sim.m_Stores.push(CItemStore {
            m_dwStoreIndex: 21,
            m_strStoreCode: "CoraPotion200".to_string(),
            m_wMapIndex: 0,
            m_byNpcRaceCode: 1,
            m_fCenterPos: [10.0, 0.0, 10.0],
            m_nStoreTrade: 3,
            m_items: vec![Some(StoreOfferItem {
                table_code: 13, // Potion (IsOverLapItem = true)
                item_index: 1,
                item_code: "ipphp01".to_string(),
                money_type: 0,
                dalant_price: 100,
                gold_price: 0,
                point_price: 0,
                default_dur: 1,
                max_sockets: 0,
            })],
        });

        // 1. Buy 200 stacked potions
        let mut out = Vec::new();
        sim.pc_BuyItemStore(
            0,
            &_buy_store_request_clzo {
                dwStoreIndex: 21,
                bUseNPCLinkIntem: 0,
                OfferList: vec![_buy_store_request_clzo_list {
                    byStorageCode: STORAGE_POS_INVEN,
                    dwGoodSerial: 0,
                    byAmount: 200,
                }],
            },
            &mut out,
        );
        let pot = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|c| c.m_bLoad && c.m_byTableCode == 13)
            .cloned()
            .expect("bought 200-stack potion");
        assert_eq!(pot.m_dwDur, 200, "buy must preserve full 200 stack");

        // 2. Drop all 200 on ground
        out.clear();
        sim.pc_ThrowStorageItem(
            0,
            zs_protocol::item_wire::_STORAGE_POS_INDIV {
                byStorageCode: STORAGE_POS_INVEN,
                wItemSerial: pot.m_wSerial,
                byNum: 200,
            },
            &mut out,
        );
        let box_idx = sim
            .m_ItemBoxes
            .iter()
            .position(|b| b.m_bLive && b.m_Item.m_byTableCode == 13)
            .expect("dropped itembox");
        assert_eq!(sim.m_ItemBoxes[box_idx].m_Item.m_dwDur, 200, "ground box must hold 200");

        // 3. Pick up all 200 back into inventory
        out.clear();
        sim.tick_count = 120;
        sim.pc_TakeGroundingItem(
            0,
            zs_protocol::item_wire::_itembox_take_request_clzo {
                wItemBoxIndex: box_idx as u16,
                wAddSerial: crate::inventory::INVALID_ITEM_SERIAL,
            },
            &mut out,
        );
        let picked = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|c| c.m_bLoad && c.m_byTableCode == 13)
            .cloned()
            .expect("picked up 200-stack potion");
        assert_eq!(picked.m_dwDur, 200, "pickup must preserve full 200 stack (no 99 clamp)");

        // 4. Sell all 200 back to NPC store -> must succeed (bSucc == 1, byRetCode == 0)
        out.clear();
        sim.pc_SellItemStore(
            0,
            &_sell_store_request_clzo {
                dwStoreIndex: 21,
                bUseNPCLinkIntem: 0,
                Item: vec![_sell_store_request_clzo_list {
                    byStorageCode: STORAGE_POS_INVEN,
                    byAmount: 200,
                    wSerial: picked.m_wSerial,
                }],
            },
            &mut out,
        );
        let sell_resp = out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (12, 5)))
            .expect("expected [12, 5] sell result");
        assert_eq!(sell_resp.payload[0], 1, "selling 200 stack must succeed (bSucc=1)");
        assert!(
            sim.players[0].m_dbInven.GetPtrFromSerial(picked.m_wSerial).is_none(),
            "sold 200 stack must be removed from inventory"
        );
    }

    #[test]
    fn batch3_gold_point_item_rejected_when_balance_is_zero() {
        let mut sim = crate::CMainThread::new(SimConfig::default(), Vec::new());
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_byRaceCode = 2; // Cora
        sim.players[0].m_wMapIndex = 0;
        sim.players[0].m_fCurPos = [10.0, 0.0, 10.0];
        sim.players[0].m_dwDalant = 100_000;
        sim.players[0].m_dwGold = 100;
        sim.m_Stores.push(CItemStore {
            m_dwStoreIndex: 99,
            m_strStoreCode: "GoldPointShop".to_string(),
            m_wMapIndex: 0,
            m_byNpcRaceCode: 1,
            m_fCenterPos: [10.0, 0.0, 10.0],
            m_nStoreTrade: 1,
            m_items: vec![Some(StoreOfferItem {
                table_code: 0,
                item_index: 5,
                item_code: "iugpt05".to_string(),
                money_type: 2, // Gold Point
                dalant_price: 0,
                gold_price: 0,
                point_price: 500,
                default_dur: 1,
                max_sockets: 5,
            })],
        });
        let mut out = Vec::new();
        sim.pc_BuyItemStore(
            0,
            &_buy_store_request_clzo {
                dwStoreIndex: 99,
                bUseNPCLinkIntem: 0,
                OfferList: vec![zs_protocol::item_wire::_buy_store_request_clzo_list {
                    byStorageCode: STORAGE_POS_INVEN,
                    dwGoodSerial: 0,
                    byAmount: 1,
                }],
            },
            &mut out,
        );
        let fail_frame = out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .find(|f| (f.type0, f.type1) == (12, 3))
            .expect("expected [12, 3] buy_store_failure for 0 Gold Point");
        assert_eq!(fail_frame.payload[28], 10, "byErrCode must be 10 (insufficient funds)");
        assert_eq!(sim.players[0].m_dwDalant, 100_000);
        assert_eq!(sim.players[0].m_dwGold, 100);
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);
    }
}
