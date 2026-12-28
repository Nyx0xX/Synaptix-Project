//! Item upgrade and downgrade, making items, simple and Hero NPC combination, opening boxes and
//! the item fanfare. Line numbers point into the AoP 4.15 server source.
//!
//! The dispatcher ignores all of these without an answer while the player is dead, trading or
//! still loading (`.c:194483`, `.c:194518` and so on).

#![allow(non_snake_case)]

use zs_data::craft_tables::{code_str, same_code, Code, CombineExOutput, CombineExRecipe};
use zs_data::m4_tables::{GetItemTableCode, IsOverLapItem, UpgradeRecordSummary};
use zs_data::GameDataTables;
use zs_protocol::craft_wire::{
    _combine_ex_item_accept_request_clzo, _combine_ex_item_request_clzo,
    _combine_ex_item_result_zocl, _combine_item_request_clzo, _exchange_item_request_clzo,
    _item_fanfare_zocl, _make_item_request_clzo, alter_item_dur_inform, combine_ex_accept_result,
    combine_item_result, combine_lend_item_result, exchange_item_result,
    exchange_lend_item_result, make_item_result, CombineExItem, CraftedItem,
};
use zs_protocol::item_wire::{
    _STORAGE_POS_INDIV, _delete_storage_inform_zocl, _downgrade_item_request_clzo,
    _downgrade_item_result_zocl, _insert_item_inform_zocl,
    _reward_add_item_zocl, _upgrade_item_request_clzo, _upgrade_item_result_zocl, _CHRID,
};
use zs_protocol::move_wire::_exchange_money_result_zocl;

use crate::effect_param::state;
use crate::growth::StatReason;
use crate::inventory::{
    _STORAGE_LIST_db_con, INVALID_ITEM_SERIAL, MAX_OVERLAP_STACK, STORAGE_POS_EQUIP,
    STORAGE_POS_INVEN,
};
use crate::mastery::MASTERY_MAKE;
use crate::event_points::POINT_GOLD;
use crate::upgrade_and_loot::{
    GetBitAfterDowngrade, GetBitAfterSetLimSocket, GetBitAfterUpgrade, GetItemUpgLimSocket,
    GetItemUpgedLv, GetTalikFromSocket, EMPTY_UPT_INFO, S_DW_ITEM_MISS_RATE,
    S_DW_ITEM_UPG_SUC_RATE, S_DW_TALIK_MISS_RATE,
};
use crate::quest::{ACT_MAKE, ACT_UPGRADE};
use crate::{CMainThread, CPlayer, ClientGateCommand};

const TABLE_WEAPON: u8 = 6;
const TABLE_CLOAK: u8 = 7;
const TABLE_BULLET: u8 = 10;
const TABLE_MAKE_TOOL: u8 = 11;
const TABLE_ORE: u8 = 17;
const TABLE_RESOURCE: u8 = 18;
const TABLE_UNIT_KEY: u8 = 19;
const TABLE_ANIMUS: u8 = 24;
const TABLE_BOX: u8 = 31;
/// The restoration talic (`pTalik->m_nDataEffect == 14`).
const EFFECT_RESTORE: i32 = 14;
/// First talic row of the resource table (`FixTalikItemIndex`, `.c:47094`).
const FIRST_TALIK_ITEM: u16 = 20;
const EMPTY_TALIK: u8 = 0x0F;
/// `CreateItemBox` code of a crafting result that did not fit in the bag.
const BOX_CREATE_REWARD: u8 = 3;

/// Reasons of `_item_fanfare_zocl::byTakeType`.
pub const FANFARE_UPGRADE: u8 = 0;
pub const FANFARE_COMBINE: u8 = 1;
pub const FANFARE_BOX: u8 = 2;
pub const FANFARE_PICK_UP: u8 = 3;
pub const FANFARE_QUEST: u8 = 5;
pub const FANFARE_MAKE: u8 = 6;
/// `byReason` of `[11, 9]`.
pub(crate) const REWARD_REASON_QUEST: u8 = 2;

/// Dialog of a Hero NPC result.
const DLG_SELECT: u8 = 0;
const DLG_ALL: u8 = 1;
const DLG_FAILED: u8 = 2;
const DLG_ERROR: u8 = 0xFF;

/// A Hero NPC result the player has not taken yet (`_ITEMCOMBINE_DB_BASE`).
pub type PendingCombine = _combine_ex_item_result_zocl;

/// A material that passed the checks: bag slot and amount.
type Spend = (u8, u8);

fn crafted(item: &_STORAGE_LIST_db_con) -> CraftedItem {
    CraftedItem {
        byTableCode: item.m_byTableCode,
        wItemIndex: item.m_wItemIndex,
        dwDur: item.m_dwDur as u32,
        wSerial: item.m_wSerial,
        dwLv: item.m_dwLv,
        byCsMethod: item.m_byCsMethod,
        dwT: item.m_dwT,
    }
}

/// The empty `_db_con` that goes out with an error.
fn no_item() -> CraftedItem {
    CraftedItem {
        byTableCode: 0xFF,
        wItemIndex: 0xFFFF,
        wSerial: INVALID_ITEM_SERIAL,
        dwLv: EMPTY_UPT_INFO,
        ..Default::default()
    }
}

/// Native: `IsTalikAboutTol` (`.c:45200`), the four element talics.
fn is_element_talik(index: u8) -> bool {
    matches!(index, 7..=10)
}

/// Native: `IsAddAbleTalikToItem` (`.c:46664`).
fn talik_fits(
    tables: &GameDataTables,
    item: &_STORAGE_LIST_db_con,
    talik: &UpgradeRecordSummary,
) -> bool {
    let Ok(index) = u8::try_from(talik.m_dwIndex) else { return false };
    let table = item.m_byTableCode;
    if index >= 13 {
        return false;
    }
    let filled = || (0..GetItemUpgedLv(item.m_dwLv)).map(|i| GetTalikFromSocket(item.m_dwLv, i));
    if table == TABLE_WEAPON && is_element_talik(index) && filled().any(is_element_talik) {
        return false;
    }
    let part = match table {
        0..=5 => usize::from(table),
        TABLE_WEAPON => match tables.weapon_row(item.m_wItemIndex) {
            // Guns, launchers and the like have their own column.
            Some(row) if (5..=8).contains(&row.m_nType) => 7,
            Some(_) => 6,
            None => return false,
        },
        TABLE_CLOAK => {
            let Some(row) = tables.dfn_equip_row(usize::from(TABLE_CLOAK), item.m_wItemIndex)
            else {
                return false;
            };
            // A cloak only takes the talic of its own element.
            let wanted = row.m_fTol.iter().position(|t| *t > 0.0).map_or(3, |i| 7 + i as u8);
            if index != wanted {
                return false;
            }
            9
        }
        _ => return false,
    };
    let limit = talik.m_nPartUp[part];
    limit > 0 && filled().filter(|t| *t == index).count() as i32 <= limit
}

impl CPlayer {
    /// Loaded, alive and not trading: `m_bOper && !bDTradeMode && !m_bCorpse` of the dispatcher.
    pub(crate) fn is_free_to_act(&self) -> bool {
        self.m_bMapIn && self.m_bLive && !self.m_DTrade.m_bTrading
    }

    fn is_dazed(&self) -> bool {
        self.m_EP.state(state::STUN) || self.m_EP.state(state::SLEEP)
    }

    pub(crate) fn bag_full(&self) -> bool {
        self.m_dbInven.GetIndexEmptyCon(self.active_inven_capacity()).is_none()
    }

    /// Items that can be upgraded are in the bag or worn.
    fn upgrade_target(&self, pos: &_STORAGE_POS_INDIV) -> Option<_STORAGE_LIST_db_con> {
        match pos.byStorageCode {
            STORAGE_POS_INVEN => self.m_dbInven.GetPtrFromSerial(pos.wItemSerial).cloned(),
            STORAGE_POS_EQUIP => self.m_dbEquip.GetPtrFromSerial(pos.wItemSerial).cloned(),
            _ => None,
        }
    }

    /// Native: the tool flags of `pc_MakeItem` (`.c:87757-87796`): 0 weapons, 1 armour, 2 bullets.
    fn can_use_make_tool(&self, tables: &GameDataTables, kind: usize) -> bool {
        self.class_chain()
            .filter_map(|c| tables.class_row(c))
            .any(|r| r.m_bMKToolUsable[kind] != 0)
    }

    /// A promoted specialist can get a better item than the recipe names (`.c:87797-87805`).
    fn is_master_maker(&self, tables: &GameDataTables) -> bool {
        let class = |c: u16| tables.class_row(c);
        class(self.m_wClassRecordIndex).is_some_and(|c| c.m_nGrade > 1 && c.m_nClass == 3)
            && class(self.m_wClassHistory[0]).is_some_and(|c| c.m_nClass == 3)
            && self.m_wClassRecordIndex != 49
    }
}

impl CMainThread {
    fn send_result(slot: u16, frame: zs_protocol::frame::RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(Self::frame_for_slot(slot, frame));
    }

    /// Native: `rand() % byMaxLv + 1` free sockets, none for items without.
    fn roll_sockets(&mut self, tables: &GameDataTables, table: u8, index: u16) -> u32 {
        let most = tables.get_item_proto(table, index).map_or(0, |p| p.max_upgrade_sockets);
        GetBitAfterSetLimSocket(match most {
            0 => 0,
            most => (self.m_UpgradeRng.next_u32() % u32::from(most)) as u8 + 1,
        })
    }

    /// A new item with rolled sockets and, for time-limited ones, its end time.
    pub(crate) fn new_item(&mut self, tables: &GameDataTables, table: u8, index: u16) -> _STORAGE_LIST_db_con {
        let (method, until) = Self::time_limit_from_now(tables, table, index);
        _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: table,
            m_wItemIndex: index,
            m_dwDur: u64::from(tables.GetItemDurPoint(table, index)),
            m_dwLv: self.roll_sockets(tables, table, index),
            m_wSerial: INVALID_ITEM_SERIAL,
            m_byCsMethod: method,
            m_dwT: until,
            ..Default::default()
        }
    }

    pub(crate) fn time_limit_from_now(tables: &GameDataTables, table: u8, index: u16) -> (u8, u32) {
        crate::lend_items::new_limit(Some(tables), table, index)
    }

    /// Puts an item in the bag and returns it as stored.
    pub(crate) fn store_item(&mut self, slot: u16, item: _STORAGE_LIST_db_con) -> Option<_STORAGE_LIST_db_con> {
        let p = &mut self.players[usize::from(slot)];
        let at = p.Emb_AddInven(item)?;
        Some(p.m_dbInven.m_pStorageList[usize::from(at)].clone())
    }

    /// `Emb_AlterDurPoint` on a bag item (`.c:55620`): an item that reaches 0 is always deleted
    /// with a `[7, 23]` notice, a rest is only told with `tell`.
    fn spend(&mut self, slot: u16, (at, amount): Spend, tell: bool, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        let Some((serial, left)) = p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at, -i64::from(amount))
        else {
            return;
        };
        if left == 0 {
            p.Emb_DelStorage(STORAGE_POS_INVEN, at);
            let gone = _delete_storage_inform_zocl {
                byStorageCode: STORAGE_POS_INVEN,
                wSerial: serial,
            };
            Self::send_result(slot, gone.encode(), out);
        } else if tell && amount > 0 {
            Self::send_result(slot, alter_item_dur_inform(STORAGE_POS_INVEN, serial, left), out);
        }
    }

    pub(crate) fn spend_from_bag(
        &mut self,
        slot: u16,
        at: u8,
        amount: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        self.spend(slot, (at, amount.min(255) as u8), true, out);
    }

    /// A reward with all its sockets free (`_Reward_Quest`, `.c:98905-98975`): into the bag with
    /// `[11, 9]`, or to the feet of the player when the bag is full.
    pub(crate) fn give_full_item(
        &mut self,
        slot: u16,
        (table, index, amount): (u8, u16, u64),
        reason: u8,
        fanfare: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(tables) = self.data_tables.clone() else { return };
        let (method, until) = Self::time_limit_from_now(&tables, table, index);
        let sockets = tables.get_item_proto(table, index).map_or(0, |p| p.max_upgrade_sockets);
        let item = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: table,
            m_wItemIndex: index,
            m_dwDur: if zs_data::m4_tables::IsOverLapItem(table) {
                amount.min(crate::inventory::MAX_OVERLAP_STACK)
            } else {
                u64::from(tables.GetItemDurPoint(table, index))
            },
            m_dwLv: GetBitAfterSetLimSocket(sockets),
            m_wSerial: INVALID_ITEM_SERIAL,
            m_byCsMethod: method,
            m_dwT: until,
            ..Default::default()
        };
        match self.store_item(slot, item.clone()) {
            Some(stored) => {
                Self::send_reward_item(slot, &stored, reason, out);
                self.send_fanfare(slot, fanfare, &stored, None, out);
            }
            None => self.drop_reward(slot, item, out),
        }
    }

    /// Drops an item that found no bag space at the player's feet.
    fn drop_reward(&mut self, slot: u16, item: _STORAGE_LIST_db_con, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let (map, pos, race) = (p.m_wMapIndex, p.m_fCurPos, p.race_index());
        let thrower = _CHRID { byID: 0, wIndex: slot, dwSerial: p.m_dwAvatorSerial };
        self.CreateItemBox(
            item, Some(slot), None, thrower, race, BOX_CREATE_REWARD, map, pos, false, out,
        );
    }

    pub(crate) fn send_reward_item(
        slot: u16,
        item: &_STORAGE_LIST_db_con,
        reason: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let frame = _reward_add_item_zocl {
            byTableCode: item.m_byTableCode,
            wItemIndex: item.m_wItemIndex,
            dwDur: item.m_dwDur,
            dwLv: item.m_dwLv,
            wItemSerial: item.m_wSerial,
            byReason: reason,
            byCsMethod: item.m_byCsMethod,
            dwT: item.m_dwT,
        };
        Self::send_result(slot, frame.encode(), out);
    }

    /// Native: `CPlayer::SendMsg_FanfareItem` (`.c:110188`). Five filled sockets or item grade 3
    /// are told to the whole race, one to four sockets to the people around. Staff of grade 3
    /// and up only see it themselves.
    pub(crate) fn send_fanfare(
        &self,
        slot: u16,
        reason: u8,
        item: &_STORAGE_LIST_db_con,
        monster: Option<u16>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(tables) = self.data_tables.as_deref() else { return };
        let Some(proto) = tables.get_item_proto(item.m_byTableCode, item.m_wItemIndex) else {
            return;
        };
        let sockets = if reason <= FANFARE_COMBINE && proto.max_upgrade_sockets > 0 {
            GetItemUpgedLv(item.m_dwLv)
        } else {
            0
        };
        let grade = if reason != FANFARE_UPGRADE && item.m_byTableCode <= TABLE_CLOAK {
            proto.item_grade
        } else {
            0
        };
        let (bySubType, all) = match (sockets, grade) {
            (5.., _) => (sockets << 2, true),
            (_, 3..) => (grade << 2 | 1, true),
            (1.., _) => (sockets << 2, false),
            _ => return,
        };
        let idx = usize::from(slot);
        let p = &self.players[idx];
        let frame = _item_fanfare_zocl {
            byTakeType: reason,
            bySubType,
            byTableCode: item.m_byTableCode,
            wItemIndex: item.m_wItemIndex,
            wMonsterIndex: monster.unwrap_or(u16::MAX),
            wMapIndex: p.m_wMapIndex,
            dwCharacterSerial: p.m_dwAvatorSerial,
            strCharacterName: p.m_wszAvatorName.clone(),
            bAllSend: all,
        }
        .encode();
        if self.users[idx].m_byUserDgr >= 3 {
            Self::send_result(slot, frame, out);
        } else if all {
            let race = p.race_index();
            for (i, viewer) in self.players.iter().enumerate() {
                if viewer.m_bLoad && viewer.m_bLive && viewer.race_index() == race {
                    Self::send_result(i as u16, frame.clone(), out);
                }
            }
        } else {
            out.extend(self.circle_report_for_map_pos(p.m_wMapIndex, p.m_wMapLayer, p.m_fCurPos, None, frame));
        }
    }

    /// Success chance out of 100,000 (`.c:88935-89008`).
    pub fn compute_upgrade_total_rate_100k(
        byItemGrade: u8,
        byUgrLv: u8,
        byEquipLv: u8,
        jewel_values: &[Option<f32>; 4],
    ) -> u32 {
        if byUgrLv >= 7 {
            return 0;
        }
        let fRate: f32 = jewel_values.iter().map(|j| j.unwrap_or(0.125)).sum();
        let base = S_DW_ITEM_UPG_SUC_RATE[usize::from(byItemGrade.min(10))][usize::from(byUgrLv)];
        let total = (base as f32 * fRate / 4.0 * 100.0) as u32;
        match byEquipLv {
            0 => total,
            level => (total as f32 * (30.0 / f32::from(level))) as u32,
        }
    }

    /// The checks of `pc_UpgradeItem` (`.c:88770-88915`), in their order. The original never looks
    /// at the tool. Gives the target, the talic and the jewels.
    #[allow(clippy::type_complexity)]
    fn check_upgrade(
        &self,
        tables: &GameDataTables,
        slot: u16,
        req: &_upgrade_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<
        (_STORAGE_LIST_db_con, (u8, UpgradeRecordSummary), Vec<(u8, UpgradeRecordSummary)>),
        u8,
    > {
        let p = &self.players[usize::from(slot)];
        if p.is_dazed() {
            return Err(8);
        }
        let item = p.upgrade_target(&req.m_posUpgItem).ok_or(5)?;
        if item.m_bLock {
            return Err(13);
        }
        let sockets = |table, index| {
            tables.get_item_proto(table, index).map_or(0, |proto| proto.max_upgrade_sockets)
        };
        if item.m_byTableCode > TABLE_CLOAK || sockets(item.m_byTableCode, item.m_wItemIndex) == 0 {
            return Err(9);
        }
        if GetItemUpgedLv(item.m_dwLv) >= GetItemUpgLimSocket(item.m_dwLv) {
            return Err(10);
        }
        let Some(talik) = p.m_dbInven.GetPtrFromSerial(req.m_posTalik.wItemSerial) else {
            Self::send_adjust_amount(slot, req.m_posTalik.wItemSerial, 0, out);
            return Err(1);
        };
        if talik.m_byTableCode != TABLE_RESOURCE {
            return Err(2);
        }
        if talik.m_bLock {
            return Err(13);
        }
        let talik_row = tables
            .get_upgrade_record_by_res_index(talik.m_wItemIndex)
            .filter(|row| row.m_dwIndex < 13)
            .ok_or(2)?;
        let mut jewels: Vec<(u8, UpgradeRecordSummary)> = Vec::new();
        for pos in req.m_posUpgJewel.iter().take(usize::from(req.byJewelNum)) {
            let Some(jewel) = p.m_dbInven.GetPtrFromSerial(pos.wItemSerial) else {
                Self::send_adjust_amount(slot, pos.wItemSerial, 0, out);
                return Err(6);
            };
            if jewel.m_byTableCode != TABLE_RESOURCE {
                return Err(7);
            }
            if jewel.m_bLock {
                return Err(13);
            }
            // The original stops without an answer when the jewel has no upgrade row; an error
            // keeps the client window usable.
            let row = tables.get_upgrade_record_by_res_index(jewel.m_wItemIndex).ok_or(7)?;
            let taken = |other: &UpgradeRecordSummary| other.m_dwIndex == row.m_dwIndex;
            if taken(&talik_row) || jewels.iter().any(|(_, other)| taken(other)) {
                return Err(7);
            }
            jewels.push((jewel.m_byStorageIndex, row));
        }
        if !talik_fits(tables, &item, &talik_row) {
            return Err(11);
        }
        Ok((item.clone(), (talik.m_byStorageIndex, talik_row), jewels))
    }

    /// Native: `CPlayer::Emb_ItemUpgrade` (`.c:55778`).
    fn set_upgrade_bits(
        &mut self,
        slot: u16,
        storage: u8,
        item: &_STORAGE_LIST_db_con,
        bits: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        let worn = storage == STORAGE_POS_EQUIP;
        let list = if worn { &mut p.m_dbEquip } else { &mut p.m_dbInven };
        if let Some(item) = list.GetPtrFromSerialMut(item.m_wSerial) {
            item.m_dwLv = bits;
        }
        if worn {
            self.worn_item_changed(slot, item.m_byTableCode, out);
        }
    }

    fn worn_item_changed(&mut self, slot: u16, part: u8, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        p.m_wEquipVer = p.m_wEquipVer.wrapping_add(1).max(1);
        p.Emb_EquipLink();
        self.SendMsg_EquipPartChange(slot, part, out);
        self.refresh_vitals_after_equip_change(slot, out);
    }

    /// Native: `CPlayer::pc_UpgradeItem` (`.c:88725`), `[7, 17]` -> `[7, 18]`.
    /// Results: 0 done, 100 failed, 101 failed and every talic lost, 102 item destroyed.
    pub fn pc_UpgradeItem(
        &mut self,
        slot: u16,
        req: &_upgrade_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let bag_only = req.m_posTalik.byStorageCode == STORAGE_POS_INVEN
            && req.m_posToolItem.byStorageCode == STORAGE_POS_INVEN
            && req.byJewelNum <= 4;
        let (true, true, Some(tables)) =
            (self.players[usize::from(slot)].is_free_to_act(), bag_only, self.data_tables.clone())
        else {
            return;
        };
        let byErrCode = match self.check_upgrade(&tables, slot, req, out) {
            Ok((item, talik, jewels)) => {
                self.upgrade_item(&tables, slot, req.m_posUpgItem.byStorageCode, &item, talik, jewels, out)
            }
            Err(code) => code,
        };
        Self::send_result(slot, _upgrade_item_result_zocl { byErrCode }.encode(), out);
    }

    #[allow(clippy::too_many_arguments)]
    fn upgrade_item(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        storage: u8,
        item: &_STORAGE_LIST_db_con,
        (talik_at, talik): (u8, UpgradeRecordSummary),
        jewels: Vec<(u8, UpgradeRecordSummary)>,
        out: &mut Vec<ClientGateCommand>,
    ) -> u8 {
        self.spend(slot, (talik_at, 1), false, out);
        let mut values = [None; 4];
        for (value, (at, jewel)) in values.iter_mut().zip(&jewels) {
            *value = Some(jewel.m_fJewelFieldValue);
            self.spend(slot, (*at, 1), false, out);
        }
        let level = GetItemUpgedLv(item.m_dwLv);
        let (grade, equip_level) = tables
            .get_item_proto(item.m_byTableCode, item.m_wItemIndex)
            .map_or((0, 0), |p| (p.item_grade.min(10), p.level_lim));
        let rate = Self::compute_upgrade_total_rate_100k(grade, level, equip_level, &values);
        let cheat = self.players[usize::from(slot)].m_bCheat_100SuccMake;
        if cheat || rate > self.m_UpgradeRng.next_u32() % 100_000 {
            let bits = GetBitAfterUpgrade(item.m_dwLv, talik.m_dwIndex as u8, level);
            self.set_upgrade_bits(slot, storage, item, bits, out);
            let done = _STORAGE_LIST_db_con { m_dwLv: bits, ..item.clone() };
            self.send_fanfare(slot, FANFARE_UPGRADE, &done, None, out);
            if let Some(code) = tables.item_code(item.m_byTableCode, item.m_wItemIndex) {
                self.quest_act(slot, ACT_UPGRADE, &code, 1, false, out);
            }
            return 0;
        }
        let (grade, level) = (usize::from(grade), usize::from(level));
        if self.m_UpgradeRng.next_u32() % 10_000 < S_DW_ITEM_MISS_RATE[grade][level] {
            let p = &mut self.players[usize::from(slot)];
            p.Emb_DelStorage(storage, item.m_byStorageIndex);
            let gone = _delete_storage_inform_zocl { byStorageCode: storage, wSerial: item.m_wSerial };
            Self::send_result(slot, gone.encode(), out);
            if storage == STORAGE_POS_EQUIP {
                self.worn_item_changed(slot, item.m_byTableCode, out);
            }
            return 102;
        }
        if self.m_UpgradeRng.next_u32() % 10_000 < S_DW_TALIK_MISS_RATE[grade][level] {
            let bits = GetBitAfterSetLimSocket(GetItemUpgLimSocket(item.m_dwLv));
            self.set_upgrade_bits(slot, storage, item, bits, out);
            return 101;
        }
        100
    }

    /// Native: `CPlayer::pc_DowngradeItem` (`.c:89211`), `[7, 19]` -> `[7, 20]`. The talic that is
    /// taken out goes back to the bag, or to the ground when the bag is full.
    pub fn pc_DowngradeItem(
        &mut self,
        slot: u16,
        req: &_downgrade_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let bag_only = req.m_posTalik.byStorageCode == STORAGE_POS_INVEN
            && req.m_posToolItem.byStorageCode == STORAGE_POS_INVEN;
        let (true, true, Some(tables)) =
            (self.players[usize::from(slot)].is_free_to_act(), bag_only, self.data_tables.clone())
        else {
            return;
        };
        let byErrCode = match self.check_downgrade(&tables, slot, req, out) {
            Ok((item, stone_at)) => {
                self.spend(slot, (stone_at, 1), false, out);
                let level = GetItemUpgedLv(item.m_dwLv);
                let talik = GetTalikFromSocket(item.m_dwLv, level - 1);
                let bits = GetBitAfterDowngrade(item.m_dwLv, level);
                self.set_upgrade_bits(slot, req.m_posUpgItem.byStorageCode, &item, bits, out);
                if talik < EMPTY_TALIK - 2 {
                    self.give_back_talik(&tables, slot, talik, out);
                }
                0
            }
            Err(code) => code,
        };
        Self::send_result(slot, _downgrade_item_result_zocl { byErrCode }.encode(), out);
    }

    fn give_back_talik(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        talik: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let index = FIRST_TALIK_ITEM + u16::from(talik);
        let item = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: TABLE_RESOURCE,
            m_wItemIndex: index,
            m_dwDur: u64::from(tables.GetItemDurPoint(TABLE_RESOURCE, index)),
            m_dwLv: EMPTY_UPT_INFO,
            m_wSerial: INVALID_ITEM_SERIAL,
            ..Default::default()
        };
        match self.store_item(slot, item.clone()) {
            Some(stored) => Self::send_reward_item(slot, &stored, 0, out),
            None => self.drop_reward(slot, item, out),
        }
    }

    fn check_downgrade(
        &self,
        tables: &GameDataTables,
        slot: u16,
        req: &_downgrade_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(_STORAGE_LIST_db_con, u8), u8> {
        let p = &self.players[usize::from(slot)];
        if p.is_dazed() {
            return Err(7);
        }
        let item = p.upgrade_target(&req.m_posUpgItem).ok_or(5)?;
        if item.m_bLock {
            return Err(13);
        }
        let sockets = tables
            .get_item_proto(item.m_byTableCode, item.m_wItemIndex)
            .map_or(0, |proto| proto.max_upgrade_sockets);
        if item.m_byTableCode > TABLE_CLOAK || sockets == 0 {
            return Err(9);
        }
        if GetItemUpgedLv(item.m_dwLv) == 0 {
            return Err(12);
        }
        let Some(stone) = p.m_dbInven.GetPtrFromSerial(req.m_posTalik.wItemSerial) else {
            Self::send_adjust_amount(slot, req.m_posTalik.wItemSerial, 0, out);
            return Err(1);
        };
        if stone.m_byTableCode != TABLE_RESOURCE {
            return Err(2);
        }
        if stone.m_bLock {
            return Err(13);
        }
        tables
            .get_upgrade_record_by_res_index(stone.m_wItemIndex)
            .filter(|row| row.m_nDataEffect == EFFECT_RESTORE)
            .ok_or(2)?;
        let Some(tool) = p.m_dbInven.GetPtrFromSerial(req.m_posToolItem.wItemSerial) else {
            Self::send_adjust_amount(slot, req.m_posToolItem.wItemSerial, 0, out);
            return Err(3);
        };
        if tool.m_byTableCode != TABLE_MAKE_TOOL {
            return Err(4);
        }
        if tool.m_bLock {
            return Err(13);
        }
        Ok((item, stone.m_byStorageIndex))
    }

    /// The material loop `pc_MakeItem` (`.c:87852-87911`) and `pc_CombineItem` (`.c:88080-88140`)
    /// share: every material must belong to the recipe and together they must cover it.
    fn check_materials(
        &self,
        tables: &GameDataTables,
        slot: u16,
        used: &[_STORAGE_POS_INDIV],
        mut wanted: [(Code, i32); 5],
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<Vec<Spend>, u8> {
        let p = &self.players[usize::from(slot)];
        let mut spend: Vec<Spend> = Vec::with_capacity(used.len());
        for pos in used {
            let Some(item) = p.m_dbInven.GetPtrFromSerial(pos.wItemSerial) else {
                Self::send_adjust_amount(slot, pos.wItemSerial, 0, out);
                return Err(4);
            };
            if item.m_bLock {
                return Err(10);
            }
            if u64::from(pos.byNum) > item.m_dwDur {
                Self::send_adjust_amount(slot, pos.wItemSerial, item.m_dwDur, out);
                return Err(5);
            }
            if spend.iter().any(|(at, _)| *at == item.m_byStorageIndex) {
                return Err(5);
            }
            let code = tables.item_code(item.m_byTableCode, item.m_wItemIndex).ok_or(8)?;
            let cell = wanted.iter_mut().find(|(cell, _)| same_code(cell, &code)).ok_or(8)?;
            cell.1 -= i32::from(pos.byNum);
            spend.push((item.m_byStorageIndex, pos.byNum));
        }
        if wanted.iter().any(|(_, left)| *left > 0) {
            return Err(6);
        }
        Ok(spend)
    }

    /// Native: `CPlayer::pc_MakeItem` (`.c:87640`), `[7, 15]` -> `[7, 16]`. The materials are gone
    /// even when the work fails (100).
    pub fn pc_MakeItem(
        &mut self,
        slot: u16,
        req: &_make_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (true, Some(tables)) =
            (self.players[usize::from(slot)].is_free_to_act(), self.data_tables.clone())
        else {
            return;
        };
        let code = self.make_item(&tables, slot, req, out).err().unwrap_or(0);
        Self::send_result(slot, make_item_result(code), out);
    }

    fn make_item(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        req: &_make_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let recipe = tables.make_recipe(req.wManualIndex).ok_or(12)?;
        let table = GetItemTableCode(&recipe.code).ok_or(9)?;
        let p = &self.players[usize::from(slot)];
        if !recipe.allows(p.m_byRaceCode) {
            return Err(11);
        }
        let kind: usize = match table {
            5 | TABLE_WEAPON => 0,
            TABLE_BULLET => 2,
            _ => 1,
        };
        let mastery = i32::from(p.m_pmMst.level(MASTERY_MAKE, kind));
        if recipe.m_nMakeMastery > mastery {
            return Err(13);
        }
        if matches!(table, TABLE_UNIT_KEY | TABLE_ANIMUS) {
            return Err(9);
        }
        if !p.can_use_make_tool(tables, kind) {
            return Err(7);
        }
        let master = p.is_master_maker(tables);
        let tool = p.m_dbInven.GetPtrFromSerial(req.ipMakeTool.wItemSerial).ok_or(1)?;
        if tool.m_byTableCode != TABLE_MAKE_TOOL {
            return Err(2);
        }
        if tool.m_bLock {
            return Err(10);
        }
        if p.bag_full() {
            return Err(3);
        }
        let own = tables.item_index_by_code(table, &recipe.code);
        let index = if master {
            let roll = self.m_UpgradeRng.next_u32() % 10_000;
            let mut sum = 0;
            let output = recipe.m_listOutput.iter().find(|(_, chance)| {
                sum += chance;
                roll < sum
            });
            let (output, _) = output.ok_or(12)?;
            match GetItemTableCode(code_str(output)) {
                Some(t) if t == table => tables.item_index_by_code(t, code_str(output)).ok_or(12)?,
                // Rows with an output of another item kind make the original build a random item
                // of the recipe's kind (`.c:87951`); here they give what the recipe names.
                _ => own.ok_or(12)?,
            }
        } else {
            own.ok_or(9)?
        };
        // `%freemake` (`.c:87701`): nothing is looked at or used up, and nothing is learned.
        let free = self.players[usize::from(slot)].m_bFreeMake;
        let spend = if free {
            Vec::new()
        } else {
            self.check_materials(tables, slot, &req.ipMaterials, recipe.m_listMaterial, out)?
        };

        let std_level = ((((150 * mastery + 1300) as f32).sqrt() / 2.0 + 0.5) - 18.0) as i32;
        let item_level = tables.GetItemEquipLevel(table, index);
        let rate = if table == TABLE_BULLET {
            (mastery as f32 * 0.5 + 40.0) as i32
        } else {
            ((50.0 - (item_level - std_level) as f32 * 11.25) / 2.0) as i32
        };
        let cheat = self.players[usize::from(slot)].m_bCheat_100SuccMake;
        let rate = if cheat { 100 } else { rate.clamp(0, 95) };
        // `_100_per_random_table` gives every number once per round; the average is the same.
        let failed = rate < (self.m_UpgradeRng.next_u32() % 100) as i32;
        for one in spend {
            self.spend(slot, one, false, out);
        }
        if failed {
            return Err(100);
        }
        let item = self.new_item(tables, table, index);
        let item = self.store_item(slot, item).ok_or(0xFF)?;
        self.send_fanfare(slot, FANFARE_MAKE, &item, None, out);
        let inform = _insert_item_inform_zocl {
            byStorageCode: STORAGE_POS_INVEN,
            byTableCode: item.m_byTableCode,
            wItemIndex: item.m_wItemIndex,
            dwDurPoint: item.m_dwDur as u32,
            wSerial: item.m_wSerial,
            dwLv: item.m_dwLv,
        };
        Self::send_result(slot, inform.encode(), out);
        if free {
            return Ok(());
        }
        if table == TABLE_BULLET || std_level - item_level <= 4 {
            self.alter_stat(slot, MASTERY_MAKE, kind, 1, StatReason::Use, out);
        }
        if let Some(code) = tables.item_code(item.m_byTableCode, item.m_wItemIndex) {
            self.quest_act(slot, ACT_MAKE, &code, 1, false, out);
        }
        Ok(())
    }

    /// Native: `CPlayer::pc_CombineItem` (`.c:88010`), `[7, 28]` -> `[7, 29]`, or `[7, 61]` for a
    /// time-limited item.
    pub fn pc_CombineItem(
        &mut self,
        slot: u16,
        req: &_combine_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (true, Some(tables)) =
            (self.players[usize::from(slot)].is_free_to_act(), self.data_tables.clone())
        else {
            return;
        };
        let (code, fee, item) = match self.combine_item(&tables, slot, req, out) {
            Ok((fee, item)) => (0, fee, crafted(&item)),
            Err(code) => (code, 0, no_item()),
        };
        let left = self.players[usize::from(slot)].m_dwDalant;
        let frame = if item.byCsMethod != 0 {
            combine_lend_item_result(code, fee, left, &item)
        } else {
            combine_item_result(code, fee, left, &item)
        };
        Self::send_result(slot, frame, out);
    }

    fn combine_item(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        req: &_combine_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(u32, _STORAGE_LIST_db_con), u8> {
        let idx = usize::from(slot);
        let recipe = tables.combine_recipe(req.wManualIndex).ok_or(12)?;
        let p = &self.players[idx];
        if !recipe.allows(p.m_byRaceCode) {
            return Err(11);
        }
        if recipe.m_dwFee > p.m_dwDalant {
            return Err(14);
        }
        if p.bag_full() {
            return Err(3);
        }
        let table = GetItemTableCode(&recipe.code).ok_or(12)?;
        let index = tables.item_index_by_code(table, &recipe.code).ok_or(12)?;
        let stack = p
            .m_dbInven
            .GetPtrFromSerial(req.wOverlapItemSerial)
            .filter(|_| req.wOverlapItemSerial != INVALID_ITEM_SERIAL)
            .filter(|s| s.m_byTableCode == table && s.m_wItemIndex == index)
            .filter(|s| s.m_dwDur < MAX_OVERLAP_STACK && !s.m_bLock)
            .map(|s| s.m_byStorageIndex);
        let spend = self.check_materials(tables, slot, &req.ipMaterials, recipe.m_Material, out)?;
        // Paid with golden points, only while the golden box event runs (`.c:88171-88200`).
        let golden = recipe.m_dwTradeMoney != u32::MAX && recipe.m_TradeValue == 6;
        if golden {
            if !self.m_EventPoints.golden_runs() {
                return Err(12);
            }
            let have = self.players[idx].m_dwActionPoint[POINT_GOLD];
            let left = have.checked_sub(recipe.m_dwTradeMoney).ok_or(15)?;
            self.set_action_point(slot, POINT_GOLD, left, out);
        }
        let timed = tables.item_time_limit(table, index).is_some();
        let item = match stack.filter(|_| !timed) {
            Some(at) => {
                let p = &mut self.players[idx];
                p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at, 1);
                let item = p.m_dbInven.m_pStorageList[usize::from(at)].clone();
                let inform = alter_item_dur_inform(STORAGE_POS_INVEN, item.m_wSerial, item.m_dwDur);
                Self::send_result(slot, inform, out);
                item
            }
            None => {
                let item = self.new_item(tables, table, index);
                let item = self.store_item(slot, item).ok_or(0xFF)?;
                self.send_fanfare(slot, FANFARE_COMBINE, &item, None, out);
                if golden && recipe.code == "bxgol04" {
                    self.tell_golden_box(slot, crate::event_points::BOX_COMBINED, &item, out);
                }
                item
            }
        };
        for one in spend {
            self.spend(slot, one, false, out);
        }
        let p = &mut self.players[idx];
        p.m_dwDalant -= recipe.m_dwFee;
        let money = _exchange_money_result_zocl {
            byErrCode: 0,
            dwLeftDalant: p.m_dwDalant,
            dwLeftGold: p.m_dwGold,
        };
        Self::send_result(slot, money.encode(), out);
        Ok((recipe.m_dwFee, item))
    }

    /// Native: `CPlayer::pc_ExchangeItem` (`.c:88385`), `[7, 30]` -> `[7, 31]`, or `[7, 62]` for a
    /// time-limited item: opens a box.
    pub fn pc_ExchangeItem(
        &mut self,
        slot: u16,
        req: &_exchange_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (true, Some(tables)) =
            (self.players[usize::from(slot)].is_free_to_act(), self.data_tables.clone())
        else {
            return;
        };
        let (code, item) = match self.open_box(&tables, slot, req, out) {
            Ok(item) => (0, crafted(&item)),
            Err(code) => (code, no_item()),
        };
        let frame = if item.byCsMethod != 0 {
            exchange_lend_item_result(code, &item)
        } else {
            exchange_item_result(code, &item)
        };
        Self::send_result(slot, frame, out);
    }

    fn open_box(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        req: &_exchange_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<_STORAGE_LIST_db_con, u8> {
        let p = &self.players[usize::from(slot)];
        let used = p.m_dbInven.GetPtrFromSerial(req.wItemSerial).ok_or(4)?;
        if used.m_bLock {
            return Err(10);
        }
        // Golden ore only opens while the golden box event runs (`.c:88483-88545`).
        if used.m_byTableCode == TABLE_ORE {
            let (at, ore) = (used.m_byStorageIndex, used.m_wItemIndex);
            if p.bag_full() {
                return Err(3);
            }
            if tables.ore_probability(ore).unwrap_or(0) == 0 || !self.m_EventPoints.golden_runs() {
                return Err(12);
            }
            let roll = self.m_UpgradeRng.next_u32() % 10_000;
            let good = self.m_EventPoints.open_golden_ore(ore, roll).ok_or(12)?;
            let code = tables.item_code(TABLE_ORE, ore).ok_or(12)?;
            return self.take_out_of_box(tables, slot, (at, &code), (good.0, good.1, 1), out);
        }
        let recipe = tables.box_recipe(req.wManualIndex).ok_or(12)?;
        let code = tables.item_code(used.m_byTableCode, used.m_wItemIndex).ok_or(12)?;
        if used.m_byTableCode != TABLE_BOX || code != recipe.code {
            return Err(12);
        }
        let (from, to) = tables.box_level_limits(used.m_wItemIndex).ok_or(12)?;
        let level = i32::from(p.m_byLevel);
        if level < from || (to != -1 && level > to) {
            return Err(21);
        }
        if p.bag_full() {
            return Err(3);
        }
        let (at, race_sex) = (used.m_byStorageIndex, p.m_byRaceCode);
        let roll = self.m_UpgradeRng.next_u32() % 10_000;
        let mut sum = 0;
        let mut hit = recipe.m_Output.iter().find(|(_, _, chance)| {
            sum += chance;
            roll < sum
        });
        let resolve = |(cell, amount, _): &(Code, u8, u32)| {
            let table = GetItemTableCode(code_str(cell))?;
            Some((table, tables.item_index_by_code(table, code_str(cell))?, *amount))
        };
        let wearable = |(table, index, _): &(u8, u16, u8)| {
            tables.get_item_proto(*table, *index).is_some_and(|p| p.allows_race_sex(race_sex))
        };
        // An item the race cannot wear turns into the first one of the list.
        if hit.and_then(resolve).is_some_and(|found| !wearable(&found)) {
            hit = recipe.m_Output.first();
        }
        let good = hit.and_then(resolve).ok_or(12)?;
        self.take_out_of_box(tables, slot, (at, &code), good, out)
    }

    /// The opened box goes, its item comes (`.c:88610-88735`).
    fn take_out_of_box(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        (at, code): (u8, &str),
        (table, index, amount): (u8, u16, u8),
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<_STORAGE_LIST_db_con, u8> {
        self.spend(slot, (at, 1), true, out);
        let mut item = self.new_item(tables, table, index);
        if IsOverLapItem(table) {
            item.m_dwDur = u64::from(amount);
        }
        let item = self.store_item(slot, item).ok_or(0xFF)?;
        self.send_fanfare(slot, FANFARE_BOX, &item, None, out);
        self.golden_box_opened(slot, code, &item, out);
        Ok(item)
    }

    /// Native: `CPlayer::pc_CombineItemEx` (`.c:88342`) -> `ItemCombineMgr::RequestCombineProcess`
    /// (`.c:290539`), `[7, 32]` -> `[7, 33]`. The result waits until the player takes it.
    pub fn pc_CombineItemEx(
        &mut self,
        slot: u16,
        req: &_combine_ex_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        let (true, Some(tables)) = (p.is_free_to_act(), self.data_tables.clone()) else {
            return;
        };
        if req.clientTimeSerial <= p.m_nCombineTimeSerial {
            return;
        }
        p.m_nCombineTimeSerial = req.clientTimeSerial;
        if req.byCombineSlotNum > 5 {
            return;
        }
        let result = self.combine_ex(&tables, slot, req, out).unwrap_or_else(|byErrCode| {
            _combine_ex_item_result_zocl { byErrCode, byDlgType: DLG_ERROR, ..Default::default() }
        });
        Self::send_result(slot, result.encode(), out);
    }

    fn combine_ex(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        req: &_combine_ex_item_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<_combine_ex_item_result_zocl, u8> {
        let idx = usize::from(slot);
        let p = &self.players[idx];
        // The original compares 24-bit clocks and can overwrite a waiting result after about
        // 4.6 hours, which loses the items (`.c:290583`). Here it always has to be taken first.
        if p.m_PendingCombine.is_some() {
            return Err(17);
        }
        let recipe = usize::try_from(req.wManualIndex)
            .ok()
            .and_then(|i| tables.craft.combine_ex.get(i))
            .filter(|r| r.m_bCombineExist)
            .ok_or(1)?;
        if !recipe.allows(p.m_byRaceCode) {
            return Err(2);
        }
        if recipe.m_dwCommit > p.m_dwDalant {
            return Err(3);
        }
        let used = &req.iCombineSlot[..usize::from(req.byCombineSlotNum)];
        let (spend, link) = self.check_ex_materials(tables, slot, used, recipe, out)?;

        let check_key = req.wManualIndex << 16 | (self.now_ms() as u32) << 8 >> 16;
        let mut result = _combine_ex_item_result_zocl {
            byDlgType: if recipe.m_bSelectItem { DLG_SELECT } else { DLG_ALL },
            bySelectItemCount: if recipe.m_bSelectItem {
                recipe.m_nOperationCount.clamp(0, 24) as u8
            } else {
                0
            },
            dwDalant: recipe.m_dwCommit,
            dwCheckKey: check_key,
            ..Default::default()
        };
        let chosen = if recipe.m_bSelectItem {
            Some(recipe.m_listOutput.to_vec())
        } else {
            self.roll_combine_outputs(recipe)
        };
        let Some(chosen) = chosen else {
            result.byDlgType = DLG_FAILED;
            result.RewardItemList = self.lose_materials(tables, slot, recipe, &spend, out)?;
            self.pay_combine(slot, recipe.m_dwCommit, out);
            return Ok(result);
        };
        for output in &chosen {
            let item = self.combine_output(tables, output, link).ok_or(12)?;
            result.RewardItemList.push(item);
        }
        if let ([one], false) = (chosen.as_slice(), recipe.m_bSelectItem) {
            result.dwResultEffectType = one.m_dwEffectType as u32;
            result.dwResultEffectMsgCode = one.m_dwResultEffectMsgCode;
        } else if !recipe.m_bSelectItem {
            result.dwResultEffectType = u32::MAX;
        }
        for (at, amount) in spend {
            let item = &self.players[idx].m_dbInven.m_pStorageList[usize::from(at)];
            if IsOverLapItem(item.m_byTableCode) {
                self.spend(slot, (at, amount), true, out);
            } else {
                let wSerial = item.m_wSerial;
                self.players[idx].Emb_DelStorage(STORAGE_POS_INVEN, at);
                let gone = _delete_storage_inform_zocl { byStorageCode: STORAGE_POS_INVEN, wSerial };
                Self::send_result(slot, gone.encode(), out);
            }
        }
        self.pay_combine(slot, recipe.m_dwCommit, out);
        self.players[idx].m_PendingCombine = Some(result.clone());
        Ok(result)
    }

    /// The material loop of `RequestCombineProcess` (`.c:290596-290700`). Also gives the place in
    /// the link list of the last linked material, which decides `LR` outputs.
    fn check_ex_materials(
        &self,
        tables: &GameDataTables,
        slot: u16,
        used: &[_STORAGE_POS_INDIV],
        recipe: &CombineExRecipe,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(Vec<Spend>, u8), u8> {
        let p = &self.players[usize::from(slot)];
        let mut wanted = recipe.m_Material;
        let mut link = 0;
        let mut spend: Vec<Spend> = Vec::new();
        for pos in used {
            let Some(item) = p.m_dbInven.GetPtrFromSerial(pos.wItemSerial) else {
                Self::send_adjust_amount(slot, pos.wItemSerial, 0, out);
                return Err(4);
            };
            if item.m_bLock {
                return Err(5);
            }
            if IsOverLapItem(item.m_byTableCode) && u64::from(pos.byNum) > item.m_dwDur {
                Self::send_adjust_amount(slot, pos.wItemSerial, item.m_dwDur, out);
                return Err(6);
            }
            if spend.iter().any(|(at, _)| *at == item.m_byStorageIndex) {
                return Err(6);
            }
            let code = tables.item_code(item.m_byTableCode, item.m_wItemIndex).ok_or(1)?;
            let mut found = false;
            for cell in &mut wanted {
                let Some(at) = tables.craft.material_matches(&cell.code, &code) else { continue };
                link = at.unwrap_or(link);
                if cell.m_nDur > 0 {
                    cell.m_nDur -= i32::from(pos.byNum);
                    if cell.m_dwUpt == item.m_dwLv {
                        cell.m_dwUpt = u32::MAX;
                    }
                    found = true;
                    break;
                }
            }
            if !found {
                return Err(8);
            }
            spend.push((item.m_byStorageIndex, pos.byNum));
        }
        if wanted.iter().any(|cell| cell.m_nDur > 0 || cell.m_dwUpt != u32::MAX) {
            return Err(9);
        }
        Ok((spend, link))
    }

    /// Draws `m_nOperationCount` different outputs; `None` when one draw hits nothing
    /// (`.c:290870-290960`).
    fn roll_combine_outputs(&mut self, recipe: &CombineExRecipe) -> Option<Vec<CombineExOutput>> {
        let mut left = recipe.m_listOutput.to_vec();
        let mut range = 10_000u32;
        let mut chosen = Vec::new();
        for _ in 0..recipe.m_nOperationCount.max(0) {
            let roll = self.m_UpgradeRng.next_u32().checked_rem(range).unwrap_or(0);
            let mut sum = 0;
            let at = left.iter().position(|o| {
                sum += o.m_dwPdProp;
                roll < sum
            })?;
            let output = left.remove(at);
            range = range.saturating_sub(output.m_dwPdProp);
            chosen.push(output);
        }
        Some(chosen)
    }

    /// Native: `__make_item` (`.c:291511`).
    fn combine_output(
        &mut self,
        tables: &GameDataTables,
        output: &CombineExOutput,
        link: u8,
    ) -> Option<CombineExItem> {
        let code = tables.craft.output_code(&output.code, link)?;
        let table = GetItemTableCode(code_str(&code))?;
        let index = tables.item_index_by_code(table, code_str(&code))?;
        let mut item = CombineExItem {
            byRewardIndex: output.index,
            byTableCode: table,
            wItemIndex: index,
            dwDur: output.m_nOutNum.max(0) as u32,
            dwUpt: 0,
        };
        match table {
            TABLE_ANIMUS => {
                // Here the upgrade column is the EXP of the animus.
                let row = tables.animus_row(index, u64::from(output.m_dwUpt)).unwrap_or_default();
                item.dwDur = output.m_dwUpt;
                item.dwUpt = crate::animus::pack_animus_param(
                    row.m_nMaxHP.max(0) as u32,
                    row.m_nMaxFP.max(0) as u32,
                );
            }
            TABLE_UNIT_KEY => {}
            _ if output.m_dwUpt == u32::MAX => item.dwUpt = self.roll_sockets(tables, table, index),
            _ => item.dwUpt = output.m_dwUpt,
        }
        Some(item)
    }

    /// The failure branch of `ConsumeMeterial_And_CalculateNewItems` (`.c:291025-291100`): some
    /// materials survive, the rest is lost and listed in the answer.
    fn lose_materials(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        recipe: &CombineExRecipe,
        spend: &[Spend],
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<Vec<CombineExItem>, u8> {
        let kept = recipe.m_nFailOutItem.unsigned_abs() as usize;
        let lost = spend.len().checked_sub(kept).filter(|_| !spend.is_empty()).ok_or(11)?;
        let order: Vec<Spend> = if recipe.m_nFailOutItem >= 0 {
            let mut order = spend.to_vec();
            for i in (1..order.len()).rev() {
                order.swap(i, self.m_UpgradeRng.next_u32() as usize % (i + 1));
            }
            order
        } else {
            // The first cells of the recipe survive, whatever order the client sent.
            let list = &self.players[usize::from(slot)].m_dbInven.m_pStorageList;
            let mut order = Vec::new();
            for cell in recipe.m_Material.iter().take(spend.len()).rev() {
                let used = spend.iter().find(|(at, _)| {
                    let item = &list[usize::from(*at)];
                    tables
                        .item_code(item.m_byTableCode, item.m_wItemIndex)
                        .is_some_and(|c| tables.craft.material_matches(&cell.code, &c).is_some())
                });
                order.push(*used.ok_or(11)?);
            }
            order
        };
        let mut gone = Vec::with_capacity(lost);
        for (at, amount) in order.into_iter().take(lost) {
            let item = &self.players[usize::from(slot)].m_dbInven.m_pStorageList[usize::from(at)];
            gone.push(CombineExItem {
                byRewardIndex: 0,
                byTableCode: item.m_byTableCode,
                wItemIndex: item.m_wItemIndex,
                dwDur: u32::from(amount),
                dwUpt: item.m_dwLv,
            });
            self.spend(slot, (at, amount), true, out);
        }
        Ok(gone)
    }

    fn pay_combine(&mut self, slot: u16, fee: u32, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        p.m_dwDalant = p.m_dwDalant.saturating_sub(fee);
        let frame = p.SendMsg_AlterMoneyInform(0);
        Self::send_result(slot, frame, out);
    }

    /// Native: `ItemCombineMgr::RequestCombineAcceptProcess` (`.c:291285`), `[7, 35]` ->
    /// `[7, 36]`. The waiting result is gone after any answer, as in the original.
    pub fn pc_CombineItemExAccept(
        &mut self,
        slot: u16,
        req: &_combine_ex_item_accept_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        let (true, Some(tables)) = (p.is_free_to_act(), self.data_tables.clone()) else {
            return;
        };
        if !matches!(req.byDlgType, DLG_SELECT | DLG_ALL | DLG_ERROR) {
            return;
        }
        let code = match p.m_PendingCombine.take() {
            None => 14,
            Some(r) if r.dwCheckKey != req.dwCheckKey || r.byDlgType != req.byDlgType => 15,
            Some(result) => {
                self.take_combine_items(&tables, slot, &result, &req.bySelectIndexList, out);
                0
            }
        };
        Self::send_result(slot, combine_ex_accept_result(code), out);
    }

    /// Native: `ItemCombineMgr::MakeNewItems` (`.c:291327`).
    fn take_combine_items(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        result: &PendingCombine,
        picked: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let picked = &picked[..picked.len().min(usize::from(result.bySelectItemCount))];
        for (i, offer) in result.RewardItemList.iter().enumerate() {
            if result.byDlgType == DLG_SELECT && !picked.contains(&(i as u8)) {
                continue;
            }
            let (table, index) = (offer.byTableCode, offer.wItemIndex);
            let mut item = self.new_item(tables, table, index);
            if IsOverLapItem(table) || table == TABLE_ANIMUS {
                item.m_dwDur = u64::from(offer.dwDur);
            }
            // An offer without sockets keeps the new roll.
            if table == TABLE_ANIMUS || offer.dwUpt != EMPTY_UPT_INFO {
                item.m_dwLv = offer.dwUpt;
            }
            let item = match self.store_item(slot, item.clone()) {
                Some(stored) => {
                    Self::send_reward_item(slot, &stored, 0, out);
                    stored
                }
                None => {
                    self.drop_reward(slot, item.clone(), out);
                    item
                }
            };
            if result.RewardItemList.len() != 1 || result.dwResultEffectType == 1 {
                self.send_fanfare(slot, FANFARE_COMBINE, &item, None, out);
            }
        }
    }

    /// Native: `ItemCombineMgr::OnPlayerCreateCompleteProc` (`.c:290520`): a waiting result is
    /// shown again after login.
    pub(crate) fn resend_pending_combine(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if let Some(result) = &self.players[usize::from(slot)].m_PendingCombine {
            Self::send_result(slot, result.encode(), out);
        }
    }
}
