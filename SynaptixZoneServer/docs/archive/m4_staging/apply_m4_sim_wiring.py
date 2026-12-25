#!/usr/bin/env python3
"""Idempotent Milestone 4 (M4) zs-sim + docs wiring applicator for SynaptixZoneServer."""

from pathlib import Path
import re
import shutil
import sys

def replace_once(text: str, old: str, new: str, label: str) -> str:
    if new in text:
        return text
    if old not in text:
        raise RuntimeError(f"Missing expected anchor for [{label}]")
    return text.replace(old, new, 1)

def main() -> int:
    repo = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path.cwd().resolve()
    sim_src = repo / "crates" / "zs-sim" / "src"
    if not sim_src.is_dir():
        raise RuntimeError(f"crates/zs-sim/src not found under {repo}")

    # 1. Remove partial crates/zs-sim/src/inventory/ directory if present so inventory.rs has no E0761 conflict
    partial_inv_dir = sim_src / "inventory"
    if partial_inv_dir.is_dir():
        shutil.rmtree(partial_inv_dir)
        print("[M4] Removed partial directory crates/zs-sim/src/inventory/")

    # 2. Verify crates/zs-sim/src/{inventory.rs, upgrade_and_loot.rs, store_and_trunk.rs} exist
    for fname in ("inventory.rs", "upgrade_and_loot.rs", "store_and_trunk.rs"):
        if not (sim_src / fname).is_file():
            raise RuntimeError(f"Missing {sim_src / fname}; extract overlay first.")

    # 3. Inspect crates/zs-db/src/lib.rs for PurchaseCashItems & CashPurchaseCompleted variant layout
    db_lib = (repo / "crates" / "zs-db" / "src" / "lib.rs").read_text(encoding="utf-8")
    has_id_world_in_purchase = bool(re.search(r"PurchaseCashItems\s*\{[^}]*id_world", db_lib, re.S))
    has_char_serial_in_purchase = bool(re.search(r"PurchaseCashItems\s*\{[^}]*char_serial", db_lib, re.S))
    has_avator_serial_in_purchase = bool(re.search(r"PurchaseCashItems\s*\{[^}]*avator_serial", db_lib, re.S))
    has_order_ref_in_purchase = bool(re.search(r"PurchaseCashItems\s*\{[^}]*order_ref", db_lib, re.S))
    has_total_cash_in_purchase = bool(re.search(r"PurchaseCashItems\s*\{[^}]*total_cash", db_lib, re.S))
    m_cost_field = "total_cash" if (has_total_cash_in_purchase and "total_cash_cost" not in db_lib) else "total_cash_cost"
    if "delta_cash" in db_lib and m_cost_field not in db_lib:
        m_cost_field = "delta_cash"

    # Build exact PurchaseCashItems struct literal matching crates/zs-db/src/lib.rs
    m_pur = re.search(r"PurchaseCashItems\s*\{([^}]*)\}", db_lib, re.S)
    purchase_fields = []
    if m_pur:
        for line in m_pur.group(1).splitlines():
            line = line.strip().rstrip(",")
            if ":" in line and not line.startswith("//"):
                fname = line.split(":")[0].strip().lstrip("pub").strip()
                purchase_fields.append(fname)

    m_comp = re.search(r"CashPurchaseCompleted\s*\{([^}]*)\}", db_lib, re.S)
    comp_fields = []
    comp_balance_type = "Result<i64, String>"
    if m_comp:
        for line in m_comp.group(1).splitlines():
            line = line.strip().rstrip(",")
            if ":" in line and not line.startswith("//"):
                parts = line.split(":", 1)
                fname = parts[0].strip().lstrip("pub").strip()
                ftype = parts[1].strip()
                comp_fields.append((fname, ftype))

    # 4. Patch crates/zs-sim/src/lib.rs
    lib_path = sim_src / "lib.rs"
    lib_txt = lib_path.read_text(encoding="utf-8")

    lib_txt = replace_once(
        lib_txt,
        "pub mod chat_and_gm;\npub mod lobby_and_spawn;\npub mod movement;",
        "pub mod chat_and_gm;\npub mod inventory;\npub mod lobby_and_spawn;\npub mod movement;\npub mod store_and_trunk;\npub mod upgrade_and_loot;",
        "lib.rs modules",
    )

    lib_txt = replace_once(
        lib_txt,
        "use zs_db::{current_unix_u32, CharacterRecord, DqsCompletion, DqsRequest};",
        "use zs_db::m4_persistence::{PersistedItemRow, PersistedTrunkRecord};\n"
        "use zs_db::{current_unix_u32, CharacterRecord, DqsCompletion, DqsRequest};\n"
        "use zs_protocol::item_wire::_alter_money_inform_zocl;\n"
        "use crate::inventory::{\n"
        "    MAX_EMBELLISH_SLOTS, MAX_EQUIP_SLOTS, MAX_INVEN_SLOTS, MAX_TRUNK_SLOTS,\n"
        "    STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP, STORAGE_POS_INVEN, _STORAGE_LIST,\n"
        "    _STORAGE_LIST_db_con,\n"
        "};\n"
        "use crate::store_and_trunk::{CItemStore, PendingCashOrder, TrunkState, _economy_rate};\n"
        "use crate::upgrade_and_loot::{CItemBox, MAX_ITEMBOX, UpgradeRng, GetBitAfterSetLimSocket};",
        "lib.rs imports",
    )

    lib_txt = replace_once(
        lib_txt,
        "    pub m_dwDownloadMask: u16,\n    pub m_byPlusKey: u8,\n    pub m_wXorKey: u16,\n}",
        "    pub m_dwDownloadMask: u16,\n    pub m_byPlusKey: u8,\n    pub m_wXorKey: u16,\n"
        "    pub m_dbInven: _STORAGE_LIST,\n"
        "    pub m_dbEquip: _STORAGE_LIST,\n"
        "    pub m_dbEmbellish: _STORAGE_LIST,\n"
        "    pub m_Trunk: TrunkState,\n"
        "    pub m_wNextItemSerial: u16,\n"
        "    pub m_u64LastPotionTick: u64,\n"
        "    pub m_u64LastTakeItemTick: u64,\n"
        "    pub m_bCheat_100SuccMake: bool,\n}",
        "CPlayer fields",
    )

    lib_txt = replace_once(
        lib_txt,
        "            m_dwDownloadMask: 0,\n            m_byPlusKey: (slot & 0x7F) as u8,\n            m_wXorKey: 0x1357u16.wrapping_add(slot),\n        }\n    }",
        "            m_dwDownloadMask: 0,\n            m_byPlusKey: (slot & 0x7F) as u8,\n            m_wXorKey: 0x1357u16.wrapping_add(slot),\n"
        "            m_dbInven: _STORAGE_LIST::new(STORAGE_POS_INVEN, MAX_INVEN_SLOTS),\n"
        "            m_dbEquip: _STORAGE_LIST::new(STORAGE_POS_EQUIP, MAX_EQUIP_SLOTS),\n"
        "            m_dbEmbellish: _STORAGE_LIST::new(STORAGE_POS_EMBELLISH, MAX_EMBELLISH_SLOTS),\n"
        "            m_Trunk: TrunkState::default(),\n"
        "            m_wNextItemSerial: 1,\n"
        "            m_u64LastPotionTick: 0,\n"
        "            m_u64LastTakeItemTick: 0,\n"
        "            m_bCheat_100SuccMake: false,\n        }\n    }",
        "CPlayer::new",
    )

    old_load_tail = """        self.m_curSectorFlat = None;
        self.m_dwDownloadMask = 0;
        self.m_byPlusKey = ((slot.wrapping_add(rec.serial as u16)) & 0x7F) as u8;
        self.m_wXorKey = 0x1357u16
            .wrapping_add(slot)
            .wrapping_add((rec.serial & 0xFFFF) as u16);
    }

    /// Exports current runtime state into a `CharacterRecord` for async PostgreSQL 17 persistence.
    pub fn to_character_record(&self, account_serial: u32, account_id: &str) -> CharacterRecord {
        CharacterRecord {
            serial: self.m_dwAvatorSerial,
            account_serial,
            account_id: account_id.to_string(),
            slot_index: self.m_bySlotIndex,
            char_name: self.m_wszAvatorName.clone(),
            race_sex_code: self.m_byRaceCode,
            class_code: self.m_szClassCode.clone(),
            level: self.m_byLevel.max(1),
            dalant: self.m_dwDalant,
            gold: self.m_dwGold,
            base_shape: self.m_dwBaseShape,
            map_index: self.m_wMapIndex,
            pos: self.m_fCurPos,
            hp: self.m_dwHP,
            fp: self.m_dwFP,
            sp: self.m_dwSP,
            dp: self.m_dwDP,
            exp: self.m_dExp,
            bag_num: self.m_byBagNum.max(1),
            equip_keys: self.m_EquipKey,
            equip_upt: self.m_EquipUpt,
            stat_cum: self.m_StatCum,
            last_conn_unix: current_unix_u32(),
        }
    }

    /// Native: `CPlayer::pc_CanSelectClassRequest` @ `0x1400667D0` (RVA `0x667D0`, `.c:79106-79138`)
    pub fn pc_CanSelectClassRequest(&self) -> (u8, bool) {
        let can_promote = self.m_byLevel >= 30;
        (if can_promote { 0 } else { 1 }, can_promote)
    }

    /// Native: `CPlayer::dev_loot_item` @ `0x140085550` (RVA `0x85550`, `.c:93055-93070`)
    pub fn dev_loot_item(
        &mut self,
        _pszItemCode: &str,
        _nNum: i32,
        _pszUpTalCode: &str,
        _nUpNum: i32,
    ) -> bool {
        // Full inventory & Talic packing implementation lands in M4 (`zs-sim::inventory`).
        self.m_bLoad
    }

    /// Native: `CPlayer::SendMsg_AlterMoneyInform` @ `0x1400A2A00` (RVA `0xA2A00`, `.c:106404-106426`)
    pub fn SendMsg_AlterMoneyInform(&self, byReasonCode: u8) -> RfFrame {
        let mut payload = Vec::with_capacity(9);
        payload.push(byReasonCode);
        payload.extend_from_slice(&self.m_dwDalant.to_le_bytes());
        payload.extend_from_slice(&self.m_dwGold.to_le_bytes());
        RfFrame::new(11, 5, payload)
    }"""

    new_load_tail = """        self.m_curSectorFlat = None;
        self.m_dwDownloadMask = 0;
        self.m_byPlusKey = ((slot.wrapping_add(rec.serial as u16)) & 0x7F) as u8;
        self.m_wXorKey = 0x1357u16
            .wrapping_add(slot)
            .wrapping_add((rec.serial & 0xFFFF) as u16);

        self.m_dbInven = _STORAGE_LIST::new(STORAGE_POS_INVEN, MAX_INVEN_SLOTS);
        self.m_dbEquip = _STORAGE_LIST::new(STORAGE_POS_EQUIP, MAX_EQUIP_SLOTS);
        self.m_dbEmbellish = _STORAGE_LIST::new(STORAGE_POS_EMBELLISH, MAX_EMBELLISH_SLOTS);
        self.m_Trunk = TrunkState::default();
        self.m_wNextItemSerial = 1;
        self.m_u64LastPotionTick = 0;
        self.m_u64LastTakeItemTick = 0;
        self.m_bCheat_100SuccMake = false;

        let mut hydrated_equip = false;
        for row in &rec.items {
            let serial = if row.item_serial != 0 && row.item_serial != 0xFFFF {
                self.m_wNextItemSerial = self.m_wNextItemSerial.max(row.item_serial);
                row.item_serial
            } else {
                self.GetNewItemSerial()
            };
            let con = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: row.slot_index,
                m_byTableCode: row.table_code,
                m_wItemIndex: row.item_index,
                m_dwDur: row.dur_point,
                m_dwLv: row.upt_info,
                m_wSerial: serial,
                m_bLock: row.is_locked,
                m_byClientIndex: row.client_index,
                m_byCsMethod: row.cs_method,
                m_dwT: row.expire_t,
            };
            match row.storage_code {
                STORAGE_POS_INVEN if usize::from(row.slot_index) < MAX_INVEN_SLOTS => {
                    self.m_dbInven.m_pStorageList[usize::from(row.slot_index)] = con;
                }
                STORAGE_POS_EQUIP if usize::from(row.slot_index) < MAX_EQUIP_SLOTS => {
                    self.m_dbEquip.m_pStorageList[usize::from(row.slot_index)] = con;
                    hydrated_equip = true;
                }
                STORAGE_POS_EMBELLISH if usize::from(row.slot_index) < MAX_EMBELLISH_SLOTS => {
                    self.m_dbEmbellish.m_pStorageList[usize::from(row.slot_index)] = con;
                }
                _ => {}
            }
        }
        if hydrated_equip {
            self.Emb_EquipLink();
        } else {
            for i in 0..MAX_EQUIP_SLOTS {
                if rec.equip_keys[i] >= 0 {
                    let ser = self.GetNewItemSerial();
                    let upt = if rec.equip_upt[i] == 0 {
                        GetBitAfterSetLimSocket(7)
                    } else {
                        rec.equip_upt[i]
                    };
                    self.m_dbEquip.m_pStorageList[i] = _STORAGE_LIST_db_con {
                        m_bLoad: true,
                        m_byStorageIndex: i as u8,
                        m_byTableCode: i as u8,
                        m_wItemIndex: rec.equip_keys[i] as u16,
                        m_dwDur: 1,
                        m_dwLv: upt,
                        m_wSerial: ser,
                        m_bLock: false,
                        m_byClientIndex: i as u8,
                        m_byCsMethod: 0,
                        m_dwT: 0,
                    };
                }
            }
        }

        if let Some(ref tr) = rec.trunk {
            self.m_Trunk.m_byTrunkSlotNum = tr.slot_num;
            self.m_Trunk.m_wszTrunkPasswd = tr.password.clone();
            self.m_Trunk.m_byTrunkHintIndex = tr.hint_index;
            self.m_Trunk.m_wszTrunkHintAnswer = tr.hint_answer.clone();
            self.m_Trunk.m_dTrunkDalant = tr.dalant;
            self.m_Trunk.m_dTrunkGold = tr.gold;
            for (row, slot_race) in &tr.items {
                let idx = usize::from(row.slot_index);
                if idx < MAX_TRUNK_SLOTS {
                    let ser = if row.item_serial != 0 && row.item_serial != 0xFFFF {
                        self.m_wNextItemSerial = self.m_wNextItemSerial.max(row.item_serial);
                        row.item_serial
                    } else {
                        self.GetNewItemSerial()
                    };
                    self.m_Trunk.m_byItemSlotRace[idx] = *slot_race;
                    self.m_Trunk.m_dbTrunk.m_pStorageList[idx] = _STORAGE_LIST_db_con {
                        m_bLoad: true,
                        m_byStorageIndex: row.slot_index,
                        m_byTableCode: row.table_code,
                        m_wItemIndex: row.item_index,
                        m_dwDur: row.dur_point,
                        m_dwLv: row.upt_info,
                        m_wSerial: ser,
                        m_bLock: row.is_locked,
                        m_byClientIndex: row.client_index,
                        m_byCsMethod: row.cs_method,
                        m_dwT: row.expire_t,
                    };
                }
            }
        }
    }

    /// Exports current runtime state into a `CharacterRecord` for async PostgreSQL 17 persistence.
    pub fn to_character_record(&self, account_serial: u32, account_id: &str) -> CharacterRecord {
        let mut items = Vec::new();
        for (code, list) in [
            (STORAGE_POS_INVEN, &self.m_dbInven),
            (STORAGE_POS_EQUIP, &self.m_dbEquip),
            (STORAGE_POS_EMBELLISH, &self.m_dbEmbellish),
        ] {
            for slot in &list.m_pStorageList {
                if slot.m_bLoad {
                    items.push(PersistedItemRow {
                        storage_code: code,
                        slot_index: slot.m_byStorageIndex,
                        item_serial: slot.m_wSerial,
                        table_code: slot.m_byTableCode,
                        item_index: slot.m_wItemIndex,
                        dur_point: slot.m_dwDur,
                        upt_info: slot.m_dwLv,
                        client_index: slot.m_byClientIndex,
                        cs_method: slot.m_byCsMethod,
                        expire_t: slot.m_dwT,
                        is_locked: slot.m_bLock,
                    });
                }
            }
        }
        let trunk = if self.m_Trunk.m_byTrunkSlotNum > 0 {
            let mut tr_items = Vec::new();
            for (i, slot) in self.m_Trunk.m_dbTrunk.m_pStorageList.iter().enumerate() {
                if slot.m_bLoad {
                    tr_items.push((
                        PersistedItemRow {
                            storage_code: 5,
                            slot_index: slot.m_byStorageIndex,
                            item_serial: slot.m_wSerial,
                            table_code: slot.m_byTableCode,
                            item_index: slot.m_wItemIndex,
                            dur_point: slot.m_dwDur,
                            upt_info: slot.m_dwLv,
                            client_index: slot.m_byClientIndex,
                            cs_method: slot.m_byCsMethod,
                            expire_t: slot.m_dwT,
                            is_locked: slot.m_bLock,
                        },
                        self.m_Trunk.m_byItemSlotRace[i],
                    ));
                }
            }
            Some(PersistedTrunkRecord {
                account_serial,
                slot_num: self.m_Trunk.m_byTrunkSlotNum,
                password: self.m_Trunk.m_wszTrunkPasswd.clone(),
                hint_index: self.m_Trunk.m_byTrunkHintIndex,
                hint_answer: self.m_Trunk.m_wszTrunkHintAnswer.clone(),
                dalant: self.m_Trunk.m_dTrunkDalant,
                gold: self.m_Trunk.m_dTrunkGold,
                items: tr_items,
            })
        } else {
            None
        };

        CharacterRecord {
            serial: self.m_dwAvatorSerial,
            account_serial,
            account_id: account_id.to_string(),
            slot_index: self.m_bySlotIndex,
            char_name: self.m_wszAvatorName.clone(),
            race_sex_code: self.m_byRaceCode,
            class_code: self.m_szClassCode.clone(),
            level: self.m_byLevel.max(1),
            dalant: self.m_dwDalant,
            gold: self.m_dwGold,
            base_shape: self.m_dwBaseShape,
            map_index: self.m_wMapIndex,
            pos: self.m_fCurPos,
            hp: self.m_dwHP,
            fp: self.m_dwFP,
            sp: self.m_dwSP,
            dp: self.m_dwDP,
            exp: self.m_dExp,
            bag_num: self.m_byBagNum.max(1),
            equip_keys: self.m_EquipKey,
            equip_upt: self.m_EquipUpt,
            stat_cum: self.m_StatCum,
            last_conn_unix: current_unix_u32(),
            items,
            trunk,
        }
    }

    /// Native: `CPlayer::pc_CanSelectClassRequest` @ `0x1400667D0` (RVA `0x667D0`, `.c:79106-79138`)
    pub fn pc_CanSelectClassRequest(&self) -> (u8, bool) {
        let can_promote = self.m_byLevel >= 30;
        (if can_promote { 0 } else { 1 }, can_promote)
    }

    /// Native: `CPlayer::SendMsg_AlterMoneyInform` @ `0x1400A2A00` (`[11, 19]`, `9B`).
    pub fn SendMsg_AlterMoneyInform(&self, byReasonCode: u8) -> RfFrame {
        _alter_money_inform_zocl {
            byReason: byReasonCode,
            dwGold: self.m_dwGold,
            dwDalant: self.m_dwDalant,
        }
        .encode()
    }"""

    lib_txt = replace_once(lib_txt, old_load_tail, new_load_tail, "CPlayer::Load & to_character_record")

    lib_txt = replace_once(
        lib_txt,
        "    pub maps: Vec<CMapData>,\n    pub data_tables: Option<Arc<GameDataTables>>,",
        "    pub maps: Vec<CMapData>,\n    pub data_tables: Option<Arc<GameDataTables>>,\n"
        "    pub m_ItemBoxes: Vec<CItemBox>,\n"
        "    pub m_Stores: Vec<CItemStore>,\n"
        "    pub m_EconomyRate: _economy_rate,\n"
        "    pub m_UpgradeRng: UpgradeRng,\n"
        "    pub m_PendingCashOrders: Vec<PendingCashOrder>,\n"
        "    pub m_u64NextCashOrderId: u64,",
        "CMainThread fields",
    )

    lib_txt = replace_once(
        lib_txt,
        "            maps,\n            data_tables: None,",
        "            maps,\n            data_tables: None,\n"
        "            m_ItemBoxes: (0..MAX_ITEMBOX as u16).map(CItemBox::empty).collect(),\n"
        "            m_Stores: Vec::new(),\n"
        "            m_EconomyRate: _economy_rate::default(),\n"
        "            m_UpgradeRng: UpgradeRng::new(0x5359_4E41_5054_4958),\n"
        "            m_PendingCashOrders: Vec::new(),\n"
        "            m_u64NextCashOrderId: 1,",
        "CMainThread::new",
    )

    lib_txt = replace_once(
        lib_txt,
        "    pub fn with_data_tables(mut self, tables: Option<Arc<GameDataTables>>) -> Self {\n        self.data_tables = tables;\n        self\n    }",
        "    pub fn with_data_tables(mut self, tables: Option<Arc<GameDataTables>>) -> Self {\n        self.data_tables = tables;\n        self.hydrate_stores_from_tables();\n        self\n    }",
        "CMainThread::with_data_tables",
    )

    lib_txt = replace_once(
        lib_txt,
        "        // 4. Periodic `[50, 100]` population report",
        "        // 3b. Periodic CItemBox ground loot owner-unlock & expiration sweep\n        self.OnLoop_ItemBoxes(&mut gate_out);\n\n        // 4. Periodic `[50, 100]` population report",
        "CMainThread::OnRun OnLoop_ItemBoxes",
    )

    lib_path.write_text(lib_txt, encoding="utf-8")
    print("[M4] Patched crates/zs-sim/src/lib.rs")

    # 5. Patch crates/zs-sim/src/lobby_and_spawn.rs
    lob_path = sim_src / "lobby_and_spawn.rs"
    lob_txt = lob_path.read_text(encoding="utf-8")

    lob_txt = replace_once(
        lob_txt,
        "use zs_protocol::MAX_PLAYER;",
        "use zs_protocol::item_wire::{\n"
        "    _add_bag_request_clzo, _alter_item_slot_request_clzo, _buy_store_request_clzo,\n"
        "    _downgrade_item_request_clzo, _embellish_request_clzo, _equip_part_request_clzo,\n"
        "    _exchange_dalant_for_gold_request_clzo, _exchange_gold_for_dalant_request_clzo,\n"
        "    _itembox_take_request_clzo, _off_part_request_clzo, _request_csi_buy_clzo,\n"
        "    _res_division_request_clzo, _res_separation_request_clzo, _sell_store_request_clzo,\n"
        "    _throw_storage_request_clzo, _trunk_download_request_clzo, _trunk_est_request_clzo,\n"
        "    _trunk_io_merge_request_clzo, _trunk_io_money_request_clzo, _trunk_io_move_request_clzo,\n"
        "    _trunk_io_swap_request_clzo, _upgrade_item_request_clzo, _use_potion_request_clzo,\n"
        "};\nuse zs_protocol::MAX_PLAYER;\nuse crate::upgrade_and_loot::GetItemUpgedLv;",
        "lobby_and_spawn imports",
    )

    # Dynamic CashPurchaseCompleted arm matching exact zs-db fields
    comp_field_names = [f[0] for f in comp_fields]
    bal_expr = "Ok(new_balance)"
    for fnm, fty in comp_fields:
        if fnm in ("new_cash_balance", "new_balance", "cash_balance", "result"):
            if "Result" in fty:
                bal_expr = fnm
            elif "Option" in fty:
                bal_expr = f"{fnm}.ok_or_else(|| String::from(\"cash debit failed\"))"
            else:
                bal_expr = f"if ret_code == 0 {{ Ok({fnm}) }} else {{ Err(String::from(\"cash debit failed\")) }}"
            break

    pat_bindings = []
    for fnm, _ in comp_fields:
        if fnm in ("request_id", "account_serial", "ret_code", "new_cash_balance", "new_balance", "cash_balance", "result"):
            pat_bindings.append(fnm)
    pat_str = ", ".join(pat_bindings) + ", .." if len(pat_bindings) < len(comp_fields) else ", ".join(pat_bindings)

    cash_comp_arm = f"""            DqsCompletion::CashBalanceResult {{ .. }} => {{}}
            DqsCompletion::CashPurchaseCompleted {{ {pat_str} }} => {{
                if let Some(pos) = self
                    .m_PendingCashOrders
                    .iter()
                    .position(|o| o.request_id == request_id && o.account_serial == account_serial)
                {{
                    let order = self.m_PendingCashOrders.remove(pos);
                    self.complete_cash_shop_purchase(order, {bal_expr}, gate_out);
                }}
            }}"""

    lob_txt = replace_once(
        lob_txt,
        "            DqsCompletion::CashBalanceResult { .. } => {}",
        cash_comp_arm,
        "DqsCompletion::CashPurchaseCompleted",
    )

    # Build PurchaseCashItems push matching exact zs-db fields
    pur_inits = []
    for fnm in purchase_fields:
        if fnm == "request_id":
            pur_inits.append("request_id: order.request_id")
        elif fnm == "id_world":
            pur_inits.append("id_world: self.users[idx].m_idWorld")
        elif fnm == "account_serial":
            pur_inits.append("account_serial")
        elif fnm in ("char_serial", "avator_serial"):
            pur_inits.append(f"{fnm}: self.players[idx].m_dwAvatorSerial")
        elif fnm in ("total_cash_cost", "total_cash", "delta_cash", "cost"):
            pur_inits.append(f"{fnm}: order.total_cash_cost")
        elif fnm == "order_ref":
            pur_inits.append("order_ref: format!(\"csi:{}:{}\", account_serial, order.request_id)")
    pur_init_str = ",\n                            ".join(pur_inits)

    m4_dispatch = f"""            (7, 2) => {{
                if let Ok(req) = _itembox_take_request_clzo::decode(&frame.payload) {{
                    self.pc_TakeGroundingItem(slot, req, gate_out);
                }}
            }}
            (7, 5) => {{
                if let Ok(req) = _throw_storage_request_clzo::decode(&frame.payload) {{
                    self.pc_ThrowStorageItem(slot, req.Item, gate_out);
                }}
            }}
            (7, 7) => {{
                if let Ok(req) = _use_potion_request_clzo::decode(&frame.payload) {{
                    self.pc_UsePotionItem(slot, req, gate_out);
                }}
            }}
            (7, 9) => {{
                if let Ok(req) = _equip_part_request_clzo::decode(&frame.payload) {{
                    self.pc_EquipPart(slot, req.Item, gate_out);
                }}
            }}
            (7, 11) => {{
                if let Ok(req) = _embellish_request_clzo::decode(&frame.payload) {{
                    self.pc_EmbellishPart(slot, req, gate_out);
                }}
            }}
            (7, 13) => {{
                if let Ok(req) = _off_part_request_clzo::decode(&frame.payload) {{
                    self.pc_OffPart(slot, req.Item, gate_out);
                }}
            }}
            (7, 17) => {{
                if let Ok(req) = _upgrade_item_request_clzo::decode(&frame.payload) {{
                    self.pc_UpgradeItem(slot, &req, gate_out);
                }}
            }}
            (7, 19) => {{
                if let Ok(req) = _downgrade_item_request_clzo::decode(&frame.payload) {{
                    self.pc_DowngradeItem(slot, &req, gate_out);
                }}
            }}
            (7, 21) => {{
                if let Ok(req) = _add_bag_request_clzo::decode(&frame.payload) {{
                    self.pc_AddBag(slot, req.wBagItemSerial, gate_out);
                }}
            }}
            (8, 1) => self.MovePortalRequest(slot, &frame.payload, gate_out),
            (12, 1) => {{
                if let Ok(req) = _buy_store_request_clzo::decode(&frame.payload) {{
                    self.pc_BuyItemStore(slot, &req, gate_out);
                }}
            }}
            (12, 4) => {{
                if let Ok(req) = _sell_store_request_clzo::decode(&frame.payload) {{
                    self.pc_SellItemStore(slot, &req, gate_out);
                }}
            }}
            (12, 8) => self.pc_StoreListRequest(slot, gate_out),
            (12, 10) => {{
                if let Ok(req) = _exchange_dalant_for_gold_request_clzo::decode(&frame.payload) {{
                    self.pc_ExchangeDalantForGold(slot, req.dwDalant, gate_out);
                }}
            }}
            (12, 11) => {{
                if let Ok(req) = _exchange_gold_for_dalant_request_clzo::decode(&frame.payload) {{
                    self.pc_ExchangeGoldForDalant(slot, req.dwGold, gate_out);
                }}
            }}
            (13, 6) => {{
                if let Ok(req) = _res_separation_request_clzo::decode(&frame.payload) {{
                    self.pc_ResSeparation(slot, req, gate_out);
                }}
            }}
            (13, 8) => {{
                if let Ok(req) = _res_division_request_clzo::decode(&frame.payload) {{
                    self.pc_ResDivision(slot, req, gate_out);
                }}
            }}
            (13, 16) => {{
                if let Ok(req) = _alter_item_slot_request_clzo::decode(&frame.payload) {{
                    self.pc_AlterItemSlotRequest(slot, &req);
                }}
            }}
            (34, 1) => {{
                if let Ok(req) = _trunk_est_request_clzo::decode(&frame.payload) {{
                    self.pc_TrunkEstRequest(slot, &req, gate_out);
                }}
            }}
            (34, 3) => {{
                if let Ok(req) = _trunk_download_request_clzo::decode(&frame.payload) {{
                    self.pc_TrunkDownloadRequest(slot, &req, gate_out);
                }}
            }}
            (34, 7) => self.pc_TrunkExtendRequest(slot, gate_out),
            (34, 14) => {{
                if let Ok(req) = _trunk_io_move_request_clzo::decode(&frame.payload) {{
                    self.pc_TrunkIoMoveRequest(slot, &req, gate_out);
                }}
            }}
            (34, 15) => {{
                if let Ok(req) = _trunk_io_swap_request_clzo::decode(&frame.payload) {{
                    self.pc_TrunkIoSwapRequest(slot, &req, gate_out);
                }}
            }}
            (34, 16) => {{
                if let Ok(req) = _trunk_io_merge_request_clzo::decode(&frame.payload) {{
                    self.pc_TrunkIoMergeRequest(slot, &req, gate_out);
                }}
            }}
            (34, 18) => {{
                if let Ok(req) = _trunk_io_money_request_clzo::decode(&frame.payload) {{
                    self.pc_TrunkIoMoneyRequest(slot, &req, gate_out);
                }}
            }}
            (34, 24) => self.pc_TrunkCreateCostIsFreeRequest(slot, gate_out),
            (57, 3) => {{
                if let Ok(req) = _request_csi_buy_clzo::decode(&frame.payload) {{
                    let account_serial = self.users[idx].m_dwAccountSerial;
                    if let Ok(order) = self.prepare_cash_shop_purchase(slot, account_serial, &req) {{
                        dqs_out.push(DqsRequest::PurchaseCashItems {{
                            {pur_init_str}
                        }});
                        self.m_PendingCashOrders.push(order);
                    }}
                }}
            }}"""

    lob_txt = replace_once(
        lob_txt,
        "            (8, 1) => self.MovePortalRequest(slot, &frame.payload, gate_out),",
        m4_dispatch,
        "ClientLineAnalysis M4 opcodes",
    )

    lob_txt = replace_once(
        lob_txt,
        "                EmbellishList: [_base_download_result_zocl_list_embellish::default(); 7],",
        "                EmbellishList: {\n"
        "                    let mut emb = [_base_download_result_zocl_list_embellish::default(); 7];\n"
        "                    for (i, dst) in emb.iter_mut().enumerate() {\n"
        "                        if let Some(src) = p.m_dbEmbellish.m_pStorageList.get(i) {\n"
        "                            if src.m_bLoad {\n"
        "                                dst.sTableCode = src.m_byTableCode as i8;\n"
        "                                dst.wItemIndex = src.m_wItemIndex;\n"
        "                                dst.wNum = src.m_dwDur.min(u64::from(u16::MAX)) as u16;\n"
        "                                dst.sClientIndex = src.m_byClientIndex as i8;\n"
        "                                dst.byCsMethod = src.m_byCsMethod;\n"
        "                                dst.dwT = src.m_dwT;\n"
        "                            }\n"
        "                        }\n"
        "                    }\n"
        "                    emb\n"
        "                },",
        "SendMsg_BaseDownloadResult EmbellishList",
    )

    lob_txt = replace_once(
        lob_txt,
        "                byBagNum: p.m_byBagNum.max(1),\n                ItemSlotInfo: Vec::new(),",
        "                byBagNum: p.m_byBagNum.max(1),\n                ItemSlotInfo: {\n"
        "                    let cap = p.active_inven_capacity();\n"
        "                    p.m_dbInven.m_pStorageList[..cap]\n"
        "                        .iter()\n"
        "                        .filter(|c| c.m_bLoad)\n"
        "                        .map(|c| c.to_inven_wire())\n"
        "                        .collect()\n"
        "                },",
        "SendMsg_InvenDownloadResult ItemSlotInfo",
    )

    lob_txt = replace_once(
        lob_txt,
        "                let talic = ((tgt.m_EquipUpt[i] >> 28) & 0x0F) as u8;\n                m.byLv = if talic <= 7 { talic } else { 0 };",
        "                m.byLv = GetItemUpgedLv(tgt.m_EquipUpt[i]);",
        "handle_other_shape_request GetItemUpgedLv",
    )

    lob_path.write_text(lob_txt, encoding="utf-8")
    print("[M4] Patched crates/zs-sim/src/lobby_and_spawn.rs")

    # 6. Patch crates/zs-sim/src/chat_and_gm.rs
    gm_path = sim_src / "chat_and_gm.rs"
    gm_txt = gm_path.read_text(encoding="utf-8")

    gm_txt = replace_once(
        gm_txt,
        '                | "pos"\n                | "where"\n        );',
        '                | "pos"\n                | "where"\n                | "item"\n                | "loot"\n                | "100succ"\n        );',
        "ProcessCheatCommand known verbs",
    )

    gm_txt = replace_once(
        gm_txt,
        '            "neverdie" => {\n                self.players[idx].m_bNeverDie = !self.players[idx].m_bNeverDie;\n                true\n            }',
        '            "neverdie" => {\n                self.players[idx].m_bNeverDie = !self.players[idx].m_bNeverDie;\n                true\n            }\n'
        '            "100succ" => {\n                self.players[idx].m_bCheat_100SuccMake = !self.players[idx].m_bCheat_100SuccMake;\n                true\n            }\n'
        '            "item" | "loot" => {\n'
        '                let Some(&code) = args.first() else {\n                    return false;\n                };\n'
        '                let count = args.get(1).and_then(|s| s.parse::<usize>().ok()).unwrap_or(1);\n'
        '                let tal_code = args.get(2).copied();\n'
        '                let upg_lv = args.get(3).and_then(|s| s.parse::<u8>().ok()).unwrap_or(0);\n'
        '                self.dev_loot_item(slot, code, count, tal_code, upg_lv, gate_out) > 0\n'
        '            }',
        "execute_gm_cheat_verb M4 cheats",
    )

    gm_path.write_text(gm_txt, encoding="utf-8")
    print("[M4] Patched crates/zs-sim/src/chat_and_gm.rs")

    # 7. Append M4 rows to docs/SYMBOL_CONCORDANCE.md if not yet present
    conc_path = repo / "docs" / "SYMBOL_CONCORDANCE.md"
    if conc_path.is_file():
        conc_txt = conc_path.read_text(encoding="utf-8")
        if "_STORAGE_LIST_db_con" not in conc_txt:
            m4_rows = (
                "| `_STORAGE_LIST::_db_con` | `.h:18530` | `_STORAGE_LIST_db_con` | `crates/zs-sim/src/inventory.rs` | Rust does not allow nested `struct` definitions inside another `struct` namespace. |\n"
                "| `_alter_item_slot_request_clzo::__list` | `.h:38157` | `_alter_item_slot_request_clzo_list` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
                "| `_buy_store_request_clzo::_list` | `.h:35065` | `_buy_store_request_clzo_list` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
                "| `_buy_store_success_zocl::_list` | `.h:36645` | `_buy_store_success_zocl_list` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
                "| `_sell_store_request_clzo::_list` | `.h:36051` | `_sell_store_request_clzo_list` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
                "| `_store_list_result_zocl::_store_pos` | `.h:33540` | `_store_list_result_zocl_store_pos` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
                "| `_trunk_download_result_zocl::_list` | `.h:41646` | `_trunk_download_result_zocl_list` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
                "| `_request_csi_buy_clzo::__item` | `.h:35386` | `_request_csi_buy_clzo_item` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
                "| `_result_csi_buy_clzo::__item` | `.h:35409` | `_result_csi_buy_zocl_item` | `crates/zs-protocol/src/item_wire/` | Flattened C++ nested wire struct identifier. |\n"
            )
            conc_path.write_text(conc_txt.rstrip() + "\n" + m4_rows, encoding="utf-8")
            print("[M4] Updated docs/SYMBOL_CONCORDANCE.md")

    print("[M4] All Milestone 4 zs-sim + docs wiring applied cleanly.")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
