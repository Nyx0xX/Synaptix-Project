//! Upgrade, making, combination, boxes, money exchange, cash shop and mining on the real tables.

use std::sync::Arc;

use zs_data::craft_tables::{code_str, Code};
use zs_data::m4_tables::GetItemTableCode;
use zs_data::{GameDataTables, _dummy_position, _EXT_DUMMY};
use zs_protocol::chipwar_wire::{
    _cutting_complete_request_clzo, _mine_start_request_clzo, _ore_cutting_request_clzo,
    _ore_into_bag_request_clzo,
};
use zs_protocol::craft_wire::*;
use zs_protocol::item_wire::{
    _STORAGE_POS_INDIV, _downgrade_item_request_clzo, _request_csi_buy_clzo,
    _request_csi_buy_clzo_item, _upgrade_item_request_clzo,
};
use zs_protocol::WireMode;
use zs_world::mine::_res_dummy;

use crate::crafting::*;
use crate::inventory::{_STORAGE_LIST_db_con, STORAGE_POS_EQUIP, STORAGE_POS_INVEN};
use crate::store_and_trunk::CItemStore;
use crate::test_support::{bodies, fighter, flat_world, live_tables};
use crate::upgrade_and_loot::{GetBitAfterSetLimSocket, GetItemUpgedLv};
use crate::{CMainThread, ClientGateCommand};

const ME: u16 = 0;

pub(crate) fn workshop() -> Option<(CMainThread, Arc<GameDataTables>)> {
    let tables = live_tables()?;
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, ME, 0, 900, [0.0; 3]);
    let p = &mut sim.players[0];
    p.m_byBagNum = 5;
    p.m_dwDalant = 100_000_000;
    p.m_dwGold = 1_000;
    p.m_bCheat_100SuccMake = true;
    Some((sim, tables))
}

pub(crate) fn item(tables: &GameDataTables, code: &str, dur: u64, lv: u32) -> _STORAGE_LIST_db_con {
    let table = GetItemTableCode(code).expect("item kind");
    _STORAGE_LIST_db_con {
        m_bLoad: true,
        m_byTableCode: table,
        m_wItemIndex: tables.item_index_by_code(table, code).expect("item row"),
        m_dwDur: dur,
        m_dwLv: lv,
        m_wSerial: 0xFFFF,
        ..Default::default()
    }
}

pub(crate) fn give(sim: &mut CMainThread, item: _STORAGE_LIST_db_con) -> u16 {
    let p = &mut sim.players[0];
    let at = p.Emb_AddInven(item).expect("bag space");
    p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial
}

fn bag(serial: u16, amount: u8) -> _STORAGE_POS_INDIV {
    _STORAGE_POS_INDIV { byStorageCode: STORAGE_POS_INVEN, wItemSerial: serial, byNum: amount }
}

fn amount(sim: &CMainThread, serial: u16) -> u64 {
    sim.players[0].m_dbInven.GetPtrFromSerial(serial).map_or(0, |i| i.m_dwDur)
}

/// Every real material of a recipe, in stacks.
fn give_materials(
    sim: &mut CMainThread,
    tables: &GameDataTables,
    cells: &[(Code, i32)],
) -> Vec<_STORAGE_POS_INDIV> {
    cells
        .iter()
        .filter(|(_, need)| *need > 0)
        .map(|(code, need)| {
            bag(give(sim, item(tables, code_str(code), *need as u64, u32::MAX >> 4)), *need as u8)
        })
        .collect()
}

fn known(tables: &GameDataTables, code: &str) -> bool {
    GetItemTableCode(code).is_some_and(|t| tables.item_index_by_code(t, code).is_some())
}

fn code_of(out: &[ClientGateCommand], kind: (u8, u8)) -> u8 {
    bodies(out, ME, kind).last().expect("answer")[0]
}

#[test]
fn an_upgrade_uses_the_talic_and_a_downgrade_gives_it_back() {
    let Some((mut sim, tables)) = workshop() else { return };
    let row = (0..500)
        .find(|i| {
            tables.get_item_proto(6, *i).is_some_and(|p| p.max_upgrade_sockets >= 3)
                && tables.weapon_row(*i).is_some_and(|w| w.m_nType == 0)
        })
        .expect("a sword");
    let code = tables.item_code(6, row).expect("code");
    let talic = (0..13u32)
        .find_map(|i| {
            let r = tables.get_upgrade_record_by_res_index(20 + i as u16)?;
            (r.m_nPartUp[6] > 0).then_some(20 + i as u16)
        })
        .expect("a weapon talic");
    let talic_code = tables.item_code(18, talic).expect("code");
    let stone = (0..140u16)
        .find(|i| tables.get_upgrade_record_by_res_index(*i).is_some_and(|r| r.m_nDataEffect == 14))
        .expect("restoration talic");
    let sword = give(&mut sim, item(&tables, &code, 100, GetBitAfterSetLimSocket(3)));
    let talics = give(&mut sim, item(&tables, &talic_code, 2, u32::MAX >> 4));

    let mut out = Vec::new();
    let up = _upgrade_item_request_clzo {
        m_posUpgItem: bag(sword, 1),
        m_posTalik: bag(talics, 1),
        m_posToolItem: bag(1, 1),
        byJewelNum: 0,
        m_posUpgJewel: Default::default(),
    };
    sim.pc_UpgradeItem(ME, &up, &mut out);
    assert_eq!(code_of(&out, (7, 18)), 0, "no tool is needed");
    assert_eq!(amount(&sim, talics), 1);
    let level = |sim: &CMainThread| {
        GetItemUpgedLv(sim.players[0].m_dbInven.GetPtrFromSerial(sword).expect("sword").m_dwLv)
    };
    assert_eq!(level(&sim), 1);
    // One filled socket is announced around, also to the player.
    let fanfare = bodies(&out, ME, (7, 58));
    assert_eq!((fanfare.len(), fanfare[0][0], fanfare[0][1]), (1, FANFARE_UPGRADE, 1 << 2));

    let stone = give(&mut sim, item(&tables, &tables.item_code(18, stone).unwrap(), 1, u32::MAX >> 4));
    let tool = give(&mut sim, item(&tables, &tables.item_code(11, 0).unwrap(), 1, 0));
    let down = _downgrade_item_request_clzo {
        m_posUpgItem: bag(sword, 1),
        m_posTalik: bag(stone, 1),
        m_posToolItem: bag(tool, 1),
    };
    out.clear();
    sim.pc_DowngradeItem(ME, &down, &mut out);
    assert_eq!(code_of(&out, (7, 20)), 0);
    assert_eq!((level(&sim), amount(&sim, stone)), (0, 0));
    let back = bodies(&out, ME, (11, 9));
    assert_eq!(back.len(), 1, "the talic comes back");
    assert_eq!(u16::from_le_bytes([back[0][1], back[0][2]]), talic);
}

#[test]
fn a_dead_player_gets_no_answer_and_loses_nothing() {
    let Some((mut sim, _)) = workshop() else { return };
    sim.players[0].m_bLive = false;
    let mut out = Vec::new();
    sim.pc_MakeItem(ME, &Default::default(), &mut out);
    sim.pc_CombineItem(ME, &Default::default(), &mut out);
    sim.pc_ExchangeItem(ME, &Default::default(), &mut out);
    assert!(out.is_empty());
}

#[test]
fn making_an_item_needs_class_tool_and_the_exact_materials() {
    let Some((mut sim, tables)) = workshop() else { return };
    let crafter = (0..200u16)
        .find(|c| tables.class_row(*c).is_some_and(|r| r.m_bMKToolUsable[1] != 0))
        .expect("a class that makes armour");
    let recipe_no = (0..2387u16)
        .find(|i| {
            tables.make_recipe(*i).is_some_and(|r| {
                r.allows(0)
                    && r.m_nMakeMastery <= 1
                    && GetItemTableCode(&r.code).is_some_and(|t| t < 5)
                    && known(&tables, &r.code)
                    && r.m_listMaterial.iter().all(|(c, n)| *n <= 0 || known(&tables, code_str(c)))
            })
        })
        .expect("an easy armour recipe");
    let recipe = tables.make_recipe(recipe_no).unwrap();
    let mut req = _make_item_request_clzo {
        ipMakeTool: bag(give(&mut sim, item(&tables, &tables.item_code(11, 0).unwrap(), 1, 0)), 1),
        wManualIndex: recipe_no,
        ipMaterials: give_materials(&mut sim, &tables, &recipe.m_listMaterial),
    };
    let mut out = Vec::new();
    sim.players[0].m_wClassRecordIndex = (0..200u16)
        .find(|c| tables.class_row(*c).is_some_and(|r| r.m_bMKToolUsable[1] == 0))
        .unwrap();
    sim.pc_MakeItem(ME, &req, &mut out);
    assert_eq!(code_of(&out, (7, 16)), 7, "this class cannot make armour");

    sim.players[0].m_wClassRecordIndex = crafter;
    let last = req.ipMaterials.pop().unwrap();
    sim.pc_MakeItem(ME, &req, &mut out);
    assert_eq!(code_of(&out, (7, 16)), 6, "a material is missing");
    assert_eq!(amount(&sim, last.wItemSerial), u64::from(last.byNum));

    req.ipMaterials.push(last);
    out.clear();
    sim.pc_MakeItem(ME, &req, &mut out);
    assert_eq!(code_of(&out, (7, 16)), 0);
    assert!(req.ipMaterials.iter().all(|m| amount(&sim, m.wItemSerial) == 0));
    let made = bodies(&out, ME, (17, 15));
    assert_eq!(Some(made[0][1]), GetItemTableCode(&recipe.code));
}

#[test]
fn a_simple_combination_takes_the_fee_and_stacks_the_result() {
    let Some((mut sim, tables)) = workshop() else { return };
    let recipe_no = (0..103u16)
        .find(|i| {
            tables.combine_recipe(*i).is_some_and(|r| {
                r.allows(0)
                    && r.m_dwFee > 0
                    && r.m_TradeValue != 6
                    && known(&tables, &r.code)
                    && r.m_Material.iter().all(|(c, n)| *n <= 0 || known(&tables, code_str(c)))
            })
        })
        .expect("a combination");
    let recipe = tables.combine_recipe(recipe_no).unwrap();
    let req = _combine_item_request_clzo {
        wManualIndex: recipe_no,
        wOverlapItemSerial: 0xFFFF,
        ipMaterials: give_materials(&mut sim, &tables, &recipe.m_Material),
    };
    let mut out = Vec::new();
    sim.pc_CombineItem(ME, &req, &mut out);
    let answer = bodies(&out, ME, (7, 29)).pop().expect("answer");
    assert_eq!((answer.len(), answer[0]), (22, 0));
    assert_eq!(answer[1..5], recipe.m_dwFee.to_le_bytes());
    assert_eq!(sim.players[0].m_dwDalant, 100_000_000 - recipe.m_dwFee);
    assert!(req.ipMaterials.iter().all(|m| amount(&sim, m.wItemSerial) == 0));
}

#[test]
fn a_hero_npc_result_waits_until_it_is_taken_and_only_once() {
    let Some((mut sim, tables)) = workshop() else { return };
    let plain = |c: &Code| known(&tables, code_str(c));
    let (number, recipe) = (0u32..)
        .zip(&tables.craft.combine_ex)
        .find(|(_, r)| {
            r.m_bCombineExist
                && r.allows(0)
                && !r.m_bSelectItem
                && r.m_nOperationCount == 1
                && r.m_dwCommit <= 100_000_000
                && r.m_listOutput.iter().map(|o| o.m_dwPdProp).sum::<u32>() == 10_000
                && r.m_listOutput.iter().all(|o| plain(&o.code))
                && r.m_Material.iter().all(|m| m.m_nDur <= 0 || plain(&m.code))
                && r.m_Material.iter().all(|m| m.m_nDur < 100)
        })
        .expect("a sure combination");
    let mut req = _combine_ex_item_request_clzo {
        wManualIndex: number,
        clientTimeSerial: 5,
        ..Default::default()
    };
    for cell in recipe.m_Material.iter().filter(|m| m.m_nDur > 0) {
        let lv = if cell.m_dwUpt == u32::MAX { u32::MAX >> 4 } else { cell.m_dwUpt };
        let serial = give(&mut sim, item(&tables, code_str(&cell.code), cell.m_nDur as u64, lv));
        req.iCombineSlot[usize::from(req.byCombineSlotNum)] = bag(serial, cell.m_nDur as u8);
        req.byCombineSlotNum += 1;
    }
    let mut out = Vec::new();
    sim.pc_CombineItemEx(ME, &req, &mut out);
    let answer = bodies(&out, ME, (7, 33)).pop().expect("answer");
    assert_eq!((answer.len(), answer[0], answer[1]), (308, 0, 1));
    assert_eq!(sim.players[0].m_dwDalant, 100_000_000 - recipe.m_dwCommit);
    let pending = sim.players[0].m_PendingCombine.clone().expect("a waiting result");

    // The same request number is dropped; a newer one is told to take the result first.
    out.clear();
    sim.pc_CombineItemEx(ME, &req, &mut out);
    assert!(out.is_empty());
    req.clientTimeSerial = 6;
    sim.pc_CombineItemEx(ME, &req, &mut out);
    assert_eq!(code_of(&out, (7, 33)), 17);

    let take = _combine_ex_item_accept_request_clzo {
        byDlgType: 1,
        dwCheckKey: pending.dwCheckKey,
        bySelectIndexList: Vec::new(),
    };
    out.clear();
    sim.pc_CombineItemExAccept(ME, &take, &mut out);
    assert_eq!(code_of(&out, (7, 36)), 0);
    assert_eq!(bodies(&out, ME, (11, 9)).len(), pending.RewardItemList.len());
    sim.pc_CombineItemExAccept(ME, &take, &mut out);
    assert_eq!(code_of(&out, (7, 36)), 14, "it can only be taken once");
}

#[test]
fn opening_a_box_uses_it_up_and_gives_one_of_its_items() {
    let Some((mut sim, tables)) = workshop() else { return };
    let number = (0..2686u16)
        .find(|i| {
            tables.box_recipe(*i).is_some_and(|r| {
                r.m_Output.iter().map(|o| o.2).sum::<u32>() == 10_000
                    && GetItemTableCode(&r.code) == Some(31)
                    && known(&tables, &r.code)
                    && r.m_Output.iter().all(|o| known(&tables, code_str(&o.0)))
                    && tables
                        .box_level_limits(tables.item_index_by_code(31, &r.code).unwrap())
                        .is_some_and(|(from, to)| from <= 50 && (to == -1 || to >= 50))
            })
        })
        .expect("a box");
    let recipe = tables.box_recipe(number).unwrap();
    let serial = give(&mut sim, item(&tables, &recipe.code, 1, 0));
    let mut out = Vec::new();
    let req = _exchange_item_request_clzo { wManualIndex: number, wItemSerial: serial };
    sim.pc_ExchangeItem(ME, &req, &mut out);
    let answer = [bodies(&out, ME, (7, 31)), bodies(&out, ME, (7, 62))].concat();
    assert_eq!((answer.len(), answer[0][0]), (1, 0));
    assert_eq!(amount(&sim, serial), 0);
    let got = tables.item_code(answer[0][1], u16::from_le_bytes([answer[0][2], answer[0][3]]));
    assert!(recipe.m_Output.iter().any(|o| Some(code_str(&o.0)) == got.as_deref()));
}

fn bank(trade: i32) -> CItemStore {
    CItemStore {
        m_dwStoreIndex: 9999,
        m_strStoreCode: "bank".to_string(),
        m_wMapIndex: 0,
        m_byNpcRaceCode: 0,
        m_fCenterPos: [0.0; 3],
        m_nStoreTrade: trade,
        m_items: Vec::new(),
        ..Default::default()
    }
}

#[test]
fn money_is_exchanged_at_the_bank_for_2000_with_ten_percent_tax() {
    let Some((mut sim, _)) = workshop() else { return };
    sim.m_Stores.clear();
    let mut out = Vec::new();
    sim.pc_ExchangeDalantForGold(ME, 10_000, &mut out);
    assert_eq!(code_of(&out, (12, 13)), 13, "no bank near");
    sim.m_Stores.push(bank(10));
    sim.pc_ExchangeDalantForGold(ME, 10_500, &mut out);
    assert_eq!(code_of(&out, (12, 13)), 0);
    assert_eq!((sim.players[0].m_dwGold, sim.players[0].m_dwDalant), (1_005, 99_989_000));
    sim.pc_ExchangeGoldForDalant(ME, 5, &mut out);
    assert_eq!((sim.players[0].m_dwGold, sim.players[0].m_dwDalant), (1_000, 99_998_000));
}

#[test]
fn the_cash_shop_only_takes_its_own_price_and_refunds_what_cannot_be_delivered() {
    let Some((mut sim, tables)) = workshop() else { return };
    let (store, good, table, index) = (0..1000u16)
        .find_map(|i| {
            let good = tables.cash_shop_item(i).filter(|g| g.m_bView && g.m_nCsPrice > 1)?;
            let table = GetItemTableCode(&good.m_strCsItemCode)?;
            let index = tables.item_index_by_code(table, &good.m_strCsItemCode)?;
            let fits = tables.get_item_proto(table, index)?.allows_race_sex(0);
            fits.then_some((i, good, table, index))
        })
        .expect("an offer");
    let line = _request_csi_buy_clzo_item {
        nPrice: good.m_nCsPrice,
        byDiscount: good.m_nCsDiscount as u8,
        byTblCode: table,
        wItemIdx: index,
        wStoreIdx: store,
        byOverlapNum: 1,
        nEvent: good.m_nCsEvent,
        byEventType: 0,
    };
    let order = |line| _request_csi_buy_clzo { item: vec![line], ..Default::default() };
    let cheap = _request_csi_buy_clzo_item { nPrice: 1, ..line };
    let refused = sim.prepare_cash_shop_purchase(ME, 77, &order(cheap)).expect("an answer");
    assert_eq!(refused.unwrap_err(), 5);

    let bought = sim.prepare_cash_shop_purchase(ME, 77, &order(line)).unwrap().unwrap();
    assert_eq!(bought.total_cash_cost, i64::from(good.m_nCsPrice));
    let id = sim.users[0].m_idWorld;
    sim.users[0].m_dwAccountSerial = 77;
    let mut out = Vec::new();
    sim.complete_cash_shop_purchase(id, bought.clone(), Ok(12), &mut out);
    let answer = bodies(&out, ME, (57, 4)).pop().expect("answer");
    assert_eq!((answer[0], answer[4]), (12, 1));
    assert!(sim.m_DqsQueue.is_empty());

    // The player left before the database answered.
    sim.users[0].m_bActive = false;
    out.clear();
    sim.complete_cash_shop_purchase(id, bought, Ok(5), &mut out);
    assert!(out.is_empty());
    assert_eq!(sim.m_DqsQueue.len(), 1);
}

#[test]
fn sales_and_coupons_of_the_cash_shop() {
    let Some((mut sim, tables)) = workshop() else { return };
    let (store, good, table, index) = (0..1000u16)
        .find_map(|i| {
            let good = tables.cash_shop_item(i).filter(|g| g.m_bView && g.m_nCsPrice >= 100)?;
            let table = GetItemTableCode(&good.m_strCsItemCode)?;
            let index = tables.item_index_by_code(table, &good.m_strCsItemCode)?;
            let fits = tables.get_item_proto(table, index)?.allows_race_sex(0);
            fits.then_some((i, good, table, index))
        })
        .expect("an offer");
    let price = i64::from(good.m_nCsPrice);
    let line = |event: u8| _request_csi_buy_clzo_item {
        nPrice: good.m_nCsPrice,
        byDiscount: good.m_nCsDiscount as u8,
        byTblCode: table,
        wItemIdx: index,
        wStoreIdx: store,
        byOverlapNum: 1,
        nEvent: good.m_nCsEvent,
        byEventType: event,
    };
    let order = |event| _request_csi_buy_clzo { item: vec![line(event)], ..Default::default() };
    let tens = |percent: i64| 10 * ((price * percent / 100) as f64 * 0.1 + 0.5) as i64;
    let past = zs_db::current_unix_u32() - 100;
    let mut out = Vec::new();
    sim.users[0].m_dwAccountSerial = 77;
    let id = sim.users[0].m_idWorld;
    sim.load_cash_events(past);
    assert_eq!(sim.prepare_cash_shop_purchase(ME, 77, &order(3)).unwrap().unwrap_err(), 18);

    // One plus one: the price of one, two items.
    assert!(sim.gm_cash_event(&["oneone", "600"], past, &mut out));
    sim.tick_cash_events(past + 5, &mut out);
    assert_eq!(bodies(&out, ME, (57, 8)).pop().expect("told")[..2], [1, 2]);
    let two = sim.prepare_cash_shop_purchase(ME, 77, &order(3)).unwrap().unwrap();
    assert_eq!((two.items.len(), two.total_cash_cost), (2, price));

    // Set sale, 10 per cent for set B.
    assert!(sim.gm_cash_event(&["set", "600"], past, &mut out));
    let set = _request_csi_buy_clzo { bySetKind: 2, ..order(2) };
    let set = sim.prepare_cash_shop_purchase(ME, 77, &set).unwrap().unwrap();
    assert_eq!(set.total_cash_cost, price - tens(10));

    // The limited sale runs out, and a failed order gives its piece back.
    assert!(sim.gm_cash_event(&["limited", "600"], past, &mut out));
    sim.m_CashEvents.limited = vec![(table, index, 1)];
    let mut limited = order(5);
    limited.item[0].byDiscount = 10;
    let first = sim.prepare_cash_shop_purchase(ME, 77, &limited).unwrap().unwrap();
    assert_eq!(first.total_cash_cost, price - tens(10));
    assert_eq!(sim.prepare_cash_shop_purchase(ME, 77, &limited).unwrap().unwrap_err(), 21);
    sim.complete_cash_shop_purchase(id, first, Err("off".into()), &mut out);
    let again = sim.prepare_cash_shop_purchase(ME, 77, &limited).unwrap().unwrap();
    out.clear();
    sim.complete_cash_shop_purchase(id, again, Ok(9), &mut out);
    assert_eq!(bodies(&out, ME, (57, 10)).pop().expect("told")[5..], [0, 0]);
    assert!(sim.gm_cash_event(&["stop"], past, &mut out));

    // A coupon of 5 per cent is locked, then used up.
    let coupon = tables.item_index_by_code(36, "cucou02").expect("coupon");
    let at = sim.players[0]
        .Emb_AddInven(_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 36,
            m_wItemIndex: coupon,
            m_dwDur: 1,
            m_wSerial: crate::inventory::INVALID_ITEM_SERIAL,
            ..Default::default()
        })
        .expect("room");
    let serial = sim.players[0].m_dbInven.m_pStorageList[usize::from(at)].m_wSerial;
    let mut with = order(0);
    with.byCouponNum = 1;
    with.CouponItem[0].wItemSerial = serial;
    let bought = sim.prepare_cash_shop_purchase(ME, 77, &with).unwrap().unwrap();
    assert_eq!(bought.total_cash_cost, price - tens(5));
    assert_eq!(sim.prepare_cash_shop_purchase(ME, 77, &with).unwrap().unwrap_err(), 19);
    sim.complete_cash_shop_purchase(id, bought, Ok(9), &mut out);
    assert!(!sim.players[0].m_dbInven.contains_serial(serial));
}

#[test]
fn mining_and_processing_ore_follow_the_vein_and_the_tables() {
    let Some((mut sim, tables)) = workshop() else { return };
    let unit = std::array::from_fn(|i| std::array::from_fn(|j| if i == j { 1.0 } else { 0.0 }));
    sim.maps[0].m_Dummy.mDummy.push(_EXT_DUMMY {
        mBBmin: [-60.0, -100.0, -60.0],
        mBBmax: [60.0, 100.0, 60.0],
        mMat: unit,
        mInvMat: unit,
        ..Default::default()
    });
    sim.maps[0].m_pResDummy.push(_res_dummy {
        dummy: _dummy_position {
            m_zLocalMin: [-60, -100, -60],
            m_zLocalMax: [60, 100, 60],
            ..Default::default()
        },
        m_byQualityGrade: 0,
        m_byGrade: [0, 1, 2],
    });
    let tool = (0..2000u16)
        .find(|i| tables.weapon_row(*i).is_some_and(|w| w.m_nType == 10))
        .expect("a mining tool");
    let battery = give(&mut sim, item(&tables, &tables.item_code(16, 0).unwrap(), 1_000, 0));
    let req = _mine_start_request_clzo { byMineIndex: 0, byOreIndex: 0, wBatterySerial: battery };
    let mut out = Vec::new();
    sim.pc_MineStart(ME, &req, &mut out);
    assert_eq!(code_of(&out, (14, 2)), 4, "no tool in the hand");
    let tool = item(&tables, &tables.item_code(6, tool).unwrap(), 100, 0);
    sim.players[0].m_dbEquip.m_pStorageList[6] = tool;
    assert_eq!(sim.players[0].m_dbEquip.m_pStorageList[6].m_byTableCode, STORAGE_POS_EQUIP + 5);
    sim.players[0].m_fCurPos = [70.0, 0.0, 0.0];
    sim.pc_MineStart(ME, &req, &mut out);
    assert_eq!(code_of(&out, (14, 2)), 2, "beside the vein");
    sim.players[0].m_fCurPos = [0.0; 3];
    sim.pc_MineStart(ME, &req, &mut out);
    assert_eq!(code_of(&out, (14, 2)), 0);

    // The middle ring takes 10 to 16 seconds and as much battery.
    let seconds = u64::from(sim.players[0].m_Mining.m_byDelaySec);
    assert!((10..16).contains(&seconds));
    out.clear();
    sim.tick_count = 16_050 / sim.cfg.tick_interval_ms;
    sim.tick_player_mining(&mut out);
    let done = bodies(&out, ME, (14, 6)).pop().expect("a dig");
    assert_eq!((done.len(), done[0]), (9, 0));
    assert_eq!(amount(&sim, battery), 1_000 - seconds);

    let ore = give(&mut sim, item(&tables, &tables.item_code(17, 0).unwrap(), 10, 0));
    let cut = _ore_cutting_request_clzo { byCuttingHouse: 0, wOreSerial: ore, byProcessNum: 4 };
    out.clear();
    sim.pc_OreCutting(ME, &cut, &mut out);
    let answer = bodies(&out, ME, (14, 10)).pop().expect("answer");
    assert_eq!((answer[0], answer[1], amount(&sim, ore)), (0, 6, 6));
    let fee = u32::from_le_bytes(answer[6..10].try_into().unwrap());
    assert!(fee > 0 && sim.players[0].m_dwDalant == 100_000_000 - fee);
    sim.pc_OreCutting(ME, &cut, &mut out);
    assert_eq!(code_of(&out, (14, 10)), 4, "the window is still full");

    let (&index, &count) = sim.players[0].m_Mining.m_wCuttingResBuffer.iter().next().unwrap();
    let take = _ore_into_bag_request_clzo { wResIndex: index, wSerial: 0xFFFF, byAddAmount: count };
    sim.pc_OreIntoBag(ME, &take, &mut out);
    assert_eq!(code_of(&out, (14, 12)), 0);
    sim.pc_OreIntoBag(ME, &take, &mut out);
    assert_eq!(code_of(&out, (14, 12)), 2, "it was taken already");
    sim.pc_CuttingComplete(ME, &_cutting_complete_request_clzo::default(), &mut out);
    assert!(sim.players[0].m_Mining.m_wCuttingResBuffer.is_empty());
    assert_eq!(bodies(&out, ME, (14, 14)).pop().expect("answer").len(), 5);
}

#[test]
fn stores_take_every_kind_of_money_and_run_out_of_limited_goods() {
    use crate::store_and_trunk::StoreOfferItem;
    use zs_protocol::item_wire::{_buy_store_request_clzo, _buy_store_request_clzo_list};
    let Some((mut sim, tables)) = workshop() else { return };
    let potion = tables.get_item_proto_by_code("ipahp01").or_else(|| tables.get_item_proto(13, 0)).unwrap();
    let good = |money_type: i32| {
        Some(StoreOfferItem {
            table_code: 13,
            item_index: potion.item_index,
            item_code: potion.code.clone(),
            money_type,
            dalant_price: 1_000,
            gold_price: 10,
            point_price: 100,
            default_dur: 1,
            max_sockets: 0,
        })
    };
    let store = CItemStore {
        m_items: vec![good(0), good(5), good(2)],
        m_limits: vec![3],
        m_limits_full: vec![3],
        m_nLimitMinutes: 1440,
        ..bank(0)
    };
    sim.m_Stores = vec![store];
    let mut out = Vec::new();
    let mut buy = |sim: &mut CMainThread, good: u32, amount: u8| {
        out.clear();
        let line = _buy_store_request_clzo_list {
            dwGoodSerial: good,
            byStorageCode: 0,
            byAmount: amount,
        };
        let req = _buy_store_request_clzo {
            dwStoreIndex: 9999,
            bUseNPCLinkIntem: 1,
            OfferList: vec![line],
        };
        sim.pc_BuyItemStore(ME, &req, &mut out);
        let failed = bodies(&out, ME, (12, 3)).pop().map(|b| b[28]);
        (failed.unwrap_or(0), bodies(&out, ME, (12, 18)).pop())
    };
    let dalant = sim.players[0].m_dwDalant;
    let (code, left) = buy(&mut sim, 0, 2);
    assert_eq!((code, left.expect("limits")[9]), (0, 1));
    assert_eq!(dalant - sim.players[0].m_dwDalant, 2_200, "ten per cent tax");
    assert_eq!(buy(&mut sim, 0, 2).0, 19);
    // 100 points and the tax.
    assert_eq!(buy(&mut sim, 1, 1).0, 26);
    sim.players[0].m_dwActionPoint = [0, 115, 0];
    assert_eq!(buy(&mut sim, 1, 1).0, 0);
    assert_eq!(sim.players[0].m_dwActionPoint[1], 5);
    assert_eq!(buy(&mut sim, 2, 1).0, 21);
    // At midnight the shelf is full again.
    sim.refill_stores(zs_db::current_unix_u32() + 1);
    assert_eq!(sim.m_Stores[0].m_limits, [3]);
    let next = sim.m_Stores[0].m_tLimitInit;
    assert!(next > i64::from(zs_db::current_unix_u32()));
}

#[test]
fn golden_ore_opens_only_while_the_event_runs() {
    let Some((mut sim, tables)) = workshop() else { return };
    let now = zs_db::current_unix_u32();
    sim.load_event_points(now);
    let ore = tables.item_index_by_code(17, "iogld01").expect("golden ore");
    assert!(tables.ore_probability(ore).unwrap() > 0);
    sim.players[0]
        .Emb_AddInven(_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 17,
            m_wItemIndex: ore,
            m_dwDur: 5,
            m_wSerial: 900,
            ..Default::default()
        })
        .expect("room");
    let req = _exchange_item_request_clzo { wManualIndex: 0, wItemSerial: 900 };
    let mut out = Vec::new();
    sim.pc_ExchangeItem(ME, &req, &mut out);
    assert_eq!(code_of(&out, (7, 31)), 12);
    assert!(sim.gm_point_event(&["goldenbox", "start"], now));
    out.clear();
    sim.pc_ExchangeItem(ME, &req, &mut out);
    assert_eq!(code_of(&out, (7, 31)), 0);
    let told = bodies(&out, ME, (13, 149)).pop().expect("told to everybody");
    assert_eq!((told.len(), told[0]), (26, 8));
    // A dig brings golden ore now and then.
    let found = (0..200_000).filter(|_| sim.dig_golden_ore().is_some()).count();
    assert!(found > 0 && found < 20_000, "{found}");
}
