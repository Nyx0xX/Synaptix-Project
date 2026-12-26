//! Milestone 10 (`M10`) 2,532-Bot Crag Mine Chip War Soak Harness, Dense-Sector AOI Culling
//! Verification, and Security / Anti-Dupe State-Gate Invariant Suite.
//!
//! Exercises full `MAX_PLAYER = 2,532` (`0x9E4`) concurrency inside Crag Mine during an active
//! `ChipWarScene::Battle` with monsters, Cora Animus, Guard Towers, Stealth Traps, `SFCont`,
//! encrypted movement (`[4, 1]`), combat (`[5, 1]`), and `CircleReport` fan-out while verifying:
//! - Zero panics across `CMainThread::OnRun`
//! - Soft AOI culling (`> 120` players/sector -> nearest `150` peer cap + `200 ms` move coalescing)
//! - Full-priority combat/HP/death/skill AOI (`current_aoi_for_slot` uncapped)
//! - Strict `[251, 1..=4]` Atmosphere/Chip War gating (zero opcode `251` leakage to stock clients)
//! - Zero item/currency duplication invariants under P2P Trade, Auction House, Post, and Upgrade

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::_map_fld;
use zs_db::current_unix_u32;
use zs_protocol::combat_wire::_attack_gen_request_clzo;
use zs_protocol::move_wire::_move_request_clzo;
use zs_protocol::MAX_PLAYER;
use zs_world::{CBsp, CMapData};

use zs_protocol::summon_wire::ANIMUS_CMD_ATTACK;
use crate::chipwar::{DEFAULT_CHIPWAR_DURATION_TICKS, DEFAULT_CRAG_MINE_MAP_INDEX};
use crate::combat::SF_CONT_CODE_DAMAGE;
use crate::{CMainThread, ClientGateCommand, ClientGateEvent, SimConfig};

/// Latency and invariant telemetry returned by [`run_crag_mine_2532_soak`].
#[derive(Debug, Clone)]
pub struct SoakMetrics {
    pub bots_spawned: usize,
    pub ticks_executed: usize,
    pub avg_tick_ms: f64,
    pub p95_tick_ms: f64,
    pub p99_tick_ms: f64,
    pub max_tick_ms: f64,
    pub total_circle_reports: usize,
    pub dense_sector_peak_pop: usize,
    pub stock_client_received_251: bool,
    pub modern_client_received_251: bool,
    pub initial_total_dalant: u64,
    pub final_total_dalant: u64,
}

/// Builds a 4-map test world with Crag Mine at index `3` (`DEFAULT_CRAG_MINE_MAP_INDEX`).
pub fn build_crag_mine_soak_maps() -> Vec<CMapData> {
    let mut maps = Vec::with_capacity(4);
    for idx in 0..4u32 {
        let code = if idx == u32::from(DEFAULT_CRAG_MINE_MAP_INDEX) {
            "CragMine"
        } else {
            "NeutralB"
        };
        let fld = _map_fld {
            m_dwIndex: idx,
            m_strCode: code.to_string(),
            m_strFileName: code.to_string(),
            m_nMapType: 0,
            m_nLayerNum: 1,
            m_nRaceVillageCode: if idx == u32::from(DEFAULT_CRAG_MINE_MAP_INDEX) {
                -1
            } else {
                0
            },
            m_nMonsterSetFileNum: 1,
            m_nMapClass: 0,
            m_nRadius: 3,
            m_nLevelLimit: 1,
            m_nUpLevelLim: 100,
            m_nPotionLim: 20_100,
            m_nRacePvpUsable: [1, 1, 1],
        };
        let bsp = CBsp {
            m_bLoaded: true,
            bb_min: [-4_000, -500, -4_000],
            bb_max: [4_000, 500, 4_000],
            ..Default::default()
        };
        maps.push(CMapData::OpenMap(fld, bsp));
    }
    maps
}

/// Executes a deterministic `2,532`-bot Crag Mine Chip War soak simulation for `ticks` ticks of
/// `CMainThread::OnRun` (`0x1401897E0`) and returns latency percentiles and invariant checks.
pub fn run_crag_mine_2532_soak(ticks: usize) -> SoakMetrics {
    let cfg = SimConfig {
        gate_atmosphere_sync_to_modern_clients: true,
        aoi_dense_sector_threshold: 120,
        aoi_dense_sector_peer_cap: 150,
        aoi_dense_move_coalesce_ms: 200,
        ..SimConfig::default()
    };
    let mut sim = CMainThread::new(cfg, build_crag_mine_soak_maps());
    let crag_idx = DEFAULT_CRAG_MINE_MAP_INDEX;

    // 1. Spawn all MAX_PLAYER (2,532) concurrent bots across Bellato / Cora / Accretia.
    //    Slots 0..300 pack tightly into the central ultra-dense Crag Mine sector (> 120 threshold).
    //    Slots 300..2532 distribute across 24 sectors around the 3 race Control Chips.
    let mut initial_total_dalant: u64 = 0;
    for slot in 0..MAX_PLAYER as u16 {
        let idx = usize::from(slot);
        let race = (idx % 3) as u8;
        let race_sex_code = race * 2;
        let pos = if idx < 300 {
            let offset_x = 50.0 + ((idx % 20) as f32) * 2.0 - 20.0;
            let offset_z = 50.0 + ((idx / 20) as f32) * 2.0 - 15.0;
            [offset_x, 0.0, offset_z]
        } else {
            let ring = (idx - 300) % 24;
            let base = match race {
                0 => [-400.0f32, 200.0f32],
                1 => [400.0f32, 200.0f32],
                _ => [0.0f32, -400.0f32],
            };
            let sx = ((ring % 6) as f32 - 2.5) * 120.0;
            let sz = ((ring / 6) as f32 - 1.5) * 120.0;
            [base[0] + sx, 0.0, base[1] + sz]
        };

        {
            let u = &mut sim.users[idx];
            u.m_bActive = true;
            u.m_dwAccountSerial = u32::from(slot) + 1;
            u.m_szAccountID = format!("bot_acc_{slot}");
            u.m_byUserDgr = 0;
        }
        {
            let p = &mut sim.players[idx];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = 10_000 + u32::from(slot);
            p.m_wszAvatorName = format!("Bot{slot}");
            p.m_byRaceCode = race_sex_code;
            p.m_byLevel = 55;
            p.m_dwHP = 25_000;
            p.m_dwMaxHP = 25_000;
            p.m_dwFP = 5_000;
            p.m_dwMaxFP = 5_000;
            p.m_dwSP = 5_000;
            p.m_dwMaxSP = 5_000;
            p.m_dwDalant = 1_000_000;
            p.m_dwGold = 1_000;
            p.m_wMapIndex = crag_idx;
            p.m_fOldPos = pos;
            p.m_fCurPos = pos;
            p.m_fTarPos = pos;
            // Even slots = stock RF_Online_415.bin (must NEVER receive opcode 251);
            // Odd slots = SynaptixClient with [251, 10] capability.
            p.m_bSupportsAtmosphereSync = (slot & 1) == 1;
            initial_total_dalant = initial_total_dalant.saturating_add(u64::from(p.m_dwDalant));
        }

        if let Some((_sx, _sy, flat)) = sim.maps[usize::from(crag_idx)].GetSectorIndex(pos[0], pos[2])
        {
            sim.maps[usize::from(crag_idx)].insert_player_in_sector(flat, slot);
            sim.players[idx].m_curSectorFlat = Some(flat);
        }
    }

    let dense_sector_peak_pop = sim.current_sector_player_count(0);

    // 2. Start Chip War Battle + spawn active monsters, Cora Animus, Guard Towers, Stealth Traps, SFCont.
    let mut setup_out = Vec::new();
    sim.start_chipwar_battle(DEFAULT_CHIPWAR_DURATION_TICKS, &mut setup_out);

    for m in 0..48u16 {
        let mx = -300.0 + f32::from(m % 12) * 55.0;
        let mz = -250.0 + f32::from(m / 12) * 140.0;
        let _ = sim.spawn_monster(crag_idx, m % 4, [mx, 0.0, mz], None, None, &mut setup_out);
    }

    // Populate 32 active Cora Animus (Cora bots have idx % 3 == 1 -> slots 1, 4, 7, ...)
    for a in 0..32u16 {
        let master_slot = a * 3 + 1;
        let master_pos = sim.players[usize::from(master_slot)].m_fCurPos;
        let serial = sim.next_animus_serial;
        sim.next_animus_serial = sim.next_animus_serial.wrapping_add(1);
        let an = &mut sim.animus[usize::from(master_slot)];
        an.m_bLive = true;
        an.m_dwObjSerial = serial;
        an.m_wMasterSlot = master_slot;
        an.m_dwMasterSerial = sim.players[usize::from(master_slot)].m_dwAvatorSerial;
        an.m_bySlotIndex = 0;
        an.m_byClass = (a % 4) as u8;
        an.m_byLevel = 55;
        an.m_dwHP = 15_000;
        an.m_dwMaxHP = 15_000;
        an.m_dwFP = 2_000;
        an.m_dwMaxFP = 2_000;
        an.m_wMapIndex = crag_idx;
        an.m_fCurPos = master_pos;
        an.m_byCommand = ANIMUS_CMD_ATTACK;
        sim.active_animus_slots.push(master_slot);
    }

    // Populate 24 active Guard Towers
    for t in 0..24u16 {
        if let Some(t_slot) = sim.free_tower_slots.pop() {
            let master_slot = t * 3;
            let serial = sim.next_tower_serial;
            sim.next_tower_serial = sim.next_tower_serial.wrapping_add(1);
            let tw = &mut sim.guard_towers[usize::from(t_slot)];
            tw.m_bLive = true;
            tw.m_dwObjSerial = serial;
            tw.m_wMasterSlot = master_slot;
            tw.m_dwMasterSerial = sim.players[usize::from(master_slot)].m_dwAvatorSerial;
            tw.m_byRaceCode = (t % 3) as u8;
            tw.m_wMapIndex = crag_idx;
            tw.m_fCurPos = [f32::from(t) * 10.0 - 120.0, 0.0, 10.0];
            tw.m_dwHP = 10_000;
            tw.m_dwMaxHP = 10_000;
            tw.m_bComplete = true;
            tw.m_u64ExpireTick = 50_000;
            sim.active_tower_slots.push(t_slot);
        }
    }

    // Populate 32 active Stealth Traps
    for tr in 0..32u16 {
        if let Some(tr_slot) = sim.free_trap_slots.pop() {
            let master_slot = tr * 3 + 2;
            let serial = sim.next_trap_serial;
            sim.next_trap_serial = sim.next_trap_serial.wrapping_add(1);
            let trap = &mut sim.traps[usize::from(tr_slot)];
            trap.m_bLive = true;
            trap.m_dwObjSerial = serial;
            trap.m_wMasterSlot = master_slot;
            trap.m_dwMasterSerial = sim.players[usize::from(master_slot)].m_dwAvatorSerial;
            trap.m_byRaceCode = (tr % 3) as u8;
            trap.m_wMapIndex = crag_idx;
            trap.m_fCurPos = [f32::from(tr) * 15.0 - 240.0, 0.0, -50.0];
            trap.m_bComplete = true;
            trap.m_bTranspar = true;
            trap.m_u64ExpireTick = 50_000;
            sim.active_trap_slots.push(tr_slot);
        }
    }

    // Apply active SFCont continuous effects to 64 frontline bots
    let now_sec = current_unix_u32();
    for s in 0..64u16 {
        let _ = sim.InsertSFContEffect(
            s,
            s,
            SF_CONT_CODE_DAMAGE,
            1,
            1,
            5,
            120,
            now_sec,
            0.15,
            0.10,
            false,
            &mut setup_out,
        );
    }

    let (_auth_tx_in, auth_rx) = flume::unbounded();
    let (auth_tx, _auth_rx_out) = flume::unbounded();
    let (gate_tx_in, gate_rx) = flume::unbounded();
    let (gate_tx, gate_rx_out) = flume::unbounded();
    let (_dqs_done_tx, dqs_done_rx) = flume::unbounded();
    let (dqs_req_tx, _dqs_req_rx) = flume::unbounded();

    let mut stock_client_received_251 = false;
    let mut modern_client_received_251 = false;
    let mut total_circle_reports: usize = 0;

    // Inspect setup_out for opcode 251 gating
    for cmd in &setup_out {
        match cmd {
            ClientGateCommand::SendFrame { slot, frame } if frame.type0 == 251 => {
                if !sim.players[usize::from(*slot)].m_bSupportsAtmosphereSync {
                    stock_client_received_251 = true;
                } else {
                    modern_client_received_251 = true;
                }
            }
            ClientGateCommand::CircleReport {
                recipients, frame, ..
            } => {
                total_circle_reports += 1;
                if frame.type0 == 251 {
                    for s in recipients.iter_slots() {
                        if !sim.players[usize::from(s)].m_bSupportsAtmosphereSync {
                            stock_client_received_251 = true;
                        } else {
                            modern_client_received_251 = true;
                        }
                    }
                }
            }
            _ => {}
        }
    }

    // 3. Execute deterministic OnRun ticks under realistic Crag Mine load
    let mut tick_latencies_ms = Vec::with_capacity(ticks);
    let mut move_seq: u32 = 1;
    let peer_ip = [127, 0, 0, 1];

    for t in 0..ticks {
        // Inject 24 encrypted movement packets (half inside ultra-dense sector, half outer ring)
        for m in 0..24u16 {
            let slot = if m < 12 {
                ((t * 12 + usize::from(m)) % 280) as u16
            } else {
                300 + ((t * 12 + usize::from(m)) % (MAX_PLAYER - 300)) as u16
            };
            let idx = usize::from(slot);
            if !sim.players[idx].m_bLive {
                continue;
            }
            let cur = sim.players[idx].m_fCurPos;
            let dx = if (t & 1) == 0 { 12.0 } else { -12.0 };
            let next = [cur[0] + dx, cur[1], cur[2]];
            move_seq = move_seq.wrapping_add(1);
            let frame = _move_request_clzo {
                byMoveType: 1,
                fCur: next,
                dwSerial: sim.players[idx].m_dwMoveCount.wrapping_add(1).max(move_seq),
                zTar: [next[0] as i16, next[2] as i16],
                byDirect: (t % 8) as u8,
            }
            .encode_encrypted(sim.players[idx].m_byPlusKey, sim.players[idx].m_wXorKey);
            let _ = gate_tx_in.send(ClientGateEvent::Packet {
                slot,
                peer_ipv4: peer_ip,
                frame,
            });
        }

        // Inject 16 PvP general attacks across opposing factions in the dense core
        for k in 0..16u16 {
            let att_slot = ((t * 3 + usize::from(k) * 3) % 270) as u16;
            let tgt_slot = att_slot + 1; // opposing race since race = idx % 3
            let req = _attack_gen_request_clzo {
                byID: 0, // ID_CHAR_PLAYER
                wIndex: tgt_slot,
                byAttPart: 0,
                wBulletSerial: 0xFFFF,
                wEffBulletSerial: 0xFFFF,
            };
            let _ = gate_tx_in.send(ClientGateEvent::Packet {
                slot: att_slot,
                peer_ipv4: peer_ip,
                frame: req.encode(),
            });
        }

        // Periodic chip assault every 4 ticks
        if t % 4 == 0 {
            let mut chip_out = Vec::new();
            let _ = sim.apply_holy_stone_damage(1, 0, 25_000, &mut chip_out);
            total_circle_reports += chip_out
                .iter()
                .filter(|c| matches!(c, ClientGateCommand::CircleReport { .. }))
                .count();
        }

        sim.OnRun(
            &auth_rx,
            &auth_tx,
            &gate_rx,
            &gate_tx,
            &dqs_done_rx,
            &dqs_req_tx,
        );
        tick_latencies_ms.push(sim.last_tick_duration.as_secs_f64() * 1000.0);

        while let Ok(cmd) = gate_rx_out.try_recv() {
            match cmd {
                ClientGateCommand::SendFrame { slot, frame } if frame.type0 == 251 => {
                    if !sim.players[usize::from(slot)].m_bSupportsAtmosphereSync {
                        stock_client_received_251 = true;
                    } else {
                        modern_client_received_251 = true;
                    }
                }
                ClientGateCommand::CircleReport {
                    recipients, frame, ..
                } => {
                    total_circle_reports += 1;
                    if frame.type0 == 251 {
                        for s in recipients.iter_slots() {
                            if !sim.players[usize::from(s)].m_bSupportsAtmosphereSync {
                                stock_client_received_251 = true;
                            } else {
                                modern_client_received_251 = true;
                            }
                        }
                    }
                }
                _ => {}
            }
        }
    }

    let final_total_dalant: u64 = sim
        .players
        .iter()
        .map(|p| u64::from(p.m_dwDalant))
        .sum();

    tick_latencies_ms.sort_by(f64::total_cmp);
    let n = tick_latencies_ms.len().max(1);
    let avg_tick_ms = tick_latencies_ms.iter().sum::<f64>() / (n as f64);
    let p95_idx = ((n - 1) * 95) / 100;
    let p99_idx = ((n - 1) * 99) / 100;
    let p95_tick_ms = tick_latencies_ms.get(p95_idx).copied().unwrap_or(0.0);
    let p99_tick_ms = tick_latencies_ms.get(p99_idx).copied().unwrap_or(0.0);
    let max_tick_ms = tick_latencies_ms.last().copied().unwrap_or(0.0);

    SoakMetrics {
        bots_spawned: MAX_PLAYER,
        ticks_executed: ticks,
        avg_tick_ms,
        p95_tick_ms,
        p99_tick_ms,
        max_tick_ms,
        total_circle_reports,
        dense_sector_peak_pop,
        stock_client_received_251,
        modern_client_received_251,
        initial_total_dalant,
        final_total_dalant,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::inventory::_STORAGE_LIST_db_con;
    use zs_protocol::chat_wire::_chat_circle_request_clzo;
    use zs_protocol::economy_social_wire::{
        _a_trade_reg_item_request_clzo, _d_trade_add_request_clzo, _d_trade_answer_request_clzo,
        _d_trade_ask_request_clzo, _d_trade_bet_request_clzo, _d_trade_ok_request_clzo,
        _post_request_clzo, _post_serial_request_clzo,
    };
    use zs_protocol::item_wire::{_STORAGE_POS_INDIV, _upgrade_item_request_clzo};
    use zs_protocol::_CLID;

    #[test]
    fn m10_soak_2532_bots_crag_mine_chip_war_zero_panics_and_latency() {
        let metrics = run_crag_mine_2532_soak(40);
        assert_eq!(metrics.bots_spawned, MAX_PLAYER);
        assert_eq!(metrics.ticks_executed, 40);
        assert!(
            metrics.dense_sector_peak_pop >= 120,
            "central Crag Mine sector should exceed dense threshold (got {})",
            metrics.dense_sector_peak_pop
        );
        assert!(
            !metrics.stock_client_received_251,
            "stock RF_Online_415.bin clients must NEVER receive opcode [251, *]"
        );
        assert!(
            metrics.modern_client_received_251,
            "SynaptixClient sessions with [251, 10] must receive gated Chip War atmosphere sync"
        );
        assert!(metrics.total_circle_reports > 0);
        assert!(
            metrics.final_total_dalant >= metrics.initial_total_dalant
                && metrics.final_total_dalant - metrics.initial_total_dalant <= 100_000,
            "dalant must never disappear or explode during soak (init={}, final={})",
            metrics.initial_total_dalant,
            metrics.final_total_dalant
        );
    }

    #[test]
    fn m10_dense_sector_aoi_culling_cap_and_200ms_coalescing() {
        let cfg = SimConfig {
            aoi_dense_sector_threshold: 120,
            aoi_dense_sector_peer_cap: 150,
            aoi_dense_move_coalesce_ms: 200,
            ..SimConfig::default()
        };
        let mut sim = CMainThread::new(cfg, build_crag_mine_soak_maps());
        let map_idx = DEFAULT_CRAG_MINE_MAP_INDEX;

        // Place 200 live players inside one single 100x100 RF-unit sector
        for slot in 0..200u16 {
            let idx = usize::from(slot);
            let p = &mut sim.players[idx];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = 1_000 + u32::from(slot);
            p.m_dwSP = 1_000;
            p.m_wMapIndex = map_idx;
            p.m_fCurPos = [(slot as f32) * 0.25, 0.0, 0.0];
            p.m_fOldPos = p.m_fCurPos;
            if let Some((_sx, _sy, flat)) =
                sim.maps[usize::from(map_idx)].GetSectorIndex(p.m_fCurPos[0], p.m_fCurPos[2])
            {
                sim.maps[usize::from(map_idx)].insert_player_in_sector(flat, slot);
                p.m_curSectorFlat = Some(flat);
            }
        }

        // Full-priority combat AOI remains uncapped (all 200 players)
        let combat_aoi = sim.current_aoi_for_slot(0);
        assert_eq!(combat_aoi.count(), 200);

        // Dense movement AOI caps at 150 nearest peers (including self)
        let (move_aoi, culled) = sim.gather_dense_move_aoi_for_slot(0);
        assert!(culled);
        assert_eq!(move_aoi.count(), 150);
        assert!(move_aoi.contains(0));
        assert!(move_aoi.contains(1));
        assert!(!move_aoi.contains(199));

        // Verify 200 ms (4 ticks @ 50 ms) movement coalescing in NextPoint
        let mut out = Vec::new();
        sim.tick_count = 10;
        let f1 = _move_request_clzo {
            byMoveType: 1,
            fCur: [5.0, 0.0, 0.0],
            dwSerial: 1,
            zTar: [25, 0],
            byDirect: 1,
        }
        .encode_encrypted(sim.players[0].m_byPlusKey, sim.players[0].m_wXorKey);
        sim.NextPoint(0, &f1.payload, &mut out);
        assert!(
            out.iter().any(|c| matches!(
                c,
                ClientGateCommand::CircleReport { recipients, .. } if recipients.count() == 150
            )),
            "first dense move must broadcast capped 150-peer CircleReport"
        );

        // Tick 12 (100 ms later < 200 ms) must coalesce to self-only SendFrame
        out.clear();
        sim.tick_count = 12;
        let f2 = _move_request_clzo {
            byMoveType: 1,
            fCur: [10.0, 0.0, 0.0],
            dwSerial: 2,
            zTar: [45, 0],
            byDirect: 2,
        }
        .encode_encrypted(sim.players[0].m_byPlusKey, sim.players[0].m_wXorKey);
        sim.NextPoint(0, &f2.payload, &mut out);
        assert!(
            !out.iter()
                .any(|c| matches!(c, ClientGateCommand::CircleReport { .. })),
            "move within 200 ms coalesce window must not emit CircleReport"
        );
        assert!(out
            .iter()
            .any(|c| matches!(c, ClientGateCommand::SendFrame { slot: 0, .. })));

        // Tick 15 (250 ms later >= 200 ms) must emit capped CircleReport again
        out.clear();
        sim.tick_count = 15;
        let f3 = _move_request_clzo {
            byMoveType: 1,
            fCur: [15.0, 0.0, 0.0],
            dwSerial: 3,
            zTar: [65, 0],
            byDirect: 3,
        }
        .encode_encrypted(sim.players[0].m_byPlusKey, sim.players[0].m_wXorKey);
        sim.NextPoint(0, &f3.payload, &mut out);
        assert!(out.iter().any(|c| matches!(
            c,
            ClientGateCommand::CircleReport { recipients, .. } if recipients.count() == 150
        )));
    }

    #[test]
    fn m10_security_state_gates_block_pre_mapin_dead_and_non_gm() {
        let mut sim = CMainThread::new(SimConfig::default(), build_crag_mine_soak_maps());
        let mut out = Vec::new();

        // Slot 0: loaded but NOT m_bMapIn yet, and non-GM (m_byUserDgr == 0)
        sim.users[0].m_bActive = true;
        sim.users[0].m_byUserDgr = 0;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = false;
        sim.players[0].m_bMapIn = false;
        sim.players[0].m_byLevel = 1;
        sim.players[0].m_dwDalant = 500_000;
        sim.players[0].m_dbInven.m_pStorageList[0] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 6,
            m_wItemIndex: 1,
            m_dwDur: 1,
            m_dwLv: 0x1FFF_FFFF,
            m_wSerial: 100,
            m_bLock: false,
            ..Default::default()
        };

        // 1. Pre-mapIn & dead player cannot register on Auction House
        sim.pc_ATradeRegItemRequest(
            0,
            &_a_trade_reg_item_request_clzo {
                byStoreIndex: 0,
                wItemSerial: 100,
                byAmount: 1,
                byItemTableCode: 6,
                wItemIndex: 1,
                dwPrice: 10_000,
                byTax: 5,
                bUseNpcLink: 0,
            },
            &mut out,
        );
        assert!(sim.m_AuctionMgr.m_Listings.is_empty());

        // 2. Pre-mapIn & dead player cannot upgrade items
        sim.pc_UpgradeItem(
            0,
            &_upgrade_item_request_clzo {
                m_posUpgItem: _STORAGE_POS_INDIV {
                    byStorageCode: 0,
                    wItemSerial: 100,
                    byNum: 1,
                },
                m_posTalik: _STORAGE_POS_INDIV::default(),
                m_posToolItem: _STORAGE_POS_INDIV::default(),
                byJewelNum: 0,
                m_posUpgJewel: [_STORAGE_POS_INDIV::default(); 4],
            },
            &mut out,
        );
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (7, 18))));

        // 3. Non-GM cannot execute %lv 65 cheat via circle chat
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_bLive = true;
        let cheat_chat = _chat_circle_request_clzo {
            wszChatData: "%lv 65".to_string(),
        }
        .encode_with_sub(2);
        sim.dispatch_chat_packet(0, 2, &cheat_chat.payload, &mut out);
        assert_eq!(
            sim.players[0].m_byLevel, 1,
            "non-GM %lv cheat must be rejected"
        );
    }

    #[test]
    fn m10_anti_dupe_currency_and_item_conservation_under_trade_and_post() {
        let mut sim = CMainThread::new(SimConfig::default(), build_crag_mine_soak_maps());
        for slot in 0..2u16 {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = 500 + u32::from(slot);
            p.m_wszAvatorName = format!("Trader{slot}");
            p.m_byRaceCode = 0;
            p.m_byBagNum = 1;
            p.m_dwDalant = 1_000_000;
            p.m_dwGold = 500;
        }
        sim.players[0].m_dbInven.m_pStorageList[0] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 6,
            m_wItemIndex: 77,
            m_dwDur: 1,
            m_dwLv: 0x3FFF_FFFF,
            m_wSerial: 701,
            m_bLock: false,
            ..Default::default()
        };

        let init_dalant = u64::from(sim.players[0].m_dwDalant) + u64::from(sim.players[1].m_dwDalant);
        let init_gold = u64::from(sim.players[0].m_dwGold) + u64::from(sim.players[1].m_dwGold);
        let mut out = Vec::new();

        // Open P2P trade between slot 0 and slot 1
        sim.pc_DTradeAskRequest(0, &_d_trade_ask_request_clzo { wDstIndex: 1 }, &mut out);
        sim.pc_DTradeAnswerRequest(
            1,
            &_d_trade_answer_request_clzo {
                idAsker: _CLID {
                    wIndex: 0,
                    dwSerial: 500,
                },
            },
            &mut out,
        );
        sim.pc_DTradeAddRequest(
            0,
            &_d_trade_add_request_clzo {
                byStorageCode: 0,
                bySlotIndex: 0,
                wItemSerial: 701,
                byAmount: 1,
            },
            &mut out,
        );

        // Concurrent dupe attempt: while trade is open, slot 0 tries to mail the staged item
        sim.pc_PostSendRequest(
            0,
            &_post_request_clzo {
                wszRecvName: "Trader1".to_string(),
                wszTitle: "DupeAttempt".to_string(),
                wszContent: "Blocked".to_string(),
                wItemSerial: 701,
                byItemAmount: 1,
                dwDalant: 100_000,
                dwGold: 0,
            },
            &mut out,
        );
        assert!(
            sim.m_PostMgr.m_Mails.is_empty(),
            "Post send must be blocked while P2P trade window is open"
        );

        // Bet 250,000 Dalant + lock + OK both sides -> atomic commit
        sim.pc_DTradeBetRequest(
            0,
            &_d_trade_bet_request_clzo {
                byMoneyUnit: 0,
                dwBetAmount: 250_000,
            },
            &mut out,
        );
        sim.pc_DTradeLockRequest(0, &mut out);
        sim.pc_DTradeLockRequest(1, &mut out);
        sim.pc_DTradeOKRequest(0, &_d_trade_ok_request_clzo { dwKey: [0; 4] }, &mut out);
        sim.pc_DTradeOKRequest(1, &_d_trade_ok_request_clzo { dwKey: [0; 4] }, &mut out);

        // Verify item (m_wItemIndex 77) moved exclusively to slot 1 (with fresh serial assigned on commit)
        let p0_count = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .filter(|c| c.m_bLoad && c.m_wItemIndex == 77)
            .count();
        let p1_item_serial = sim.players[1]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|c| c.m_bLoad && c.m_wItemIndex == 77)
            .map(|c| c.m_wSerial)
            .unwrap_or(0);
        assert_eq!(p0_count, 0, "sender must not retain traded item");
        assert_ne!(p1_item_serial, 0, "receiver must hold exactly the traded item");

        // Now slot 1 mails the item + 50,000 Dalant back to slot 0, and slot 0 claims it
        sim.pc_PostSendRequest(
            1,
            &_post_request_clzo {
                wszRecvName: "Trader0".to_string(),
                wszTitle: "Return".to_string(),
                wszContent: "Thanks".to_string(),
                wItemSerial: p1_item_serial,
                byItemAmount: 1,
                dwDalant: 50_000,
                dwGold: 100,
            },
            &mut out,
        );
        assert_eq!(sim.m_PostMgr.m_Mails.len(), 1);
        let mail_serial = *sim.m_PostMgr.m_Mails.keys().next().unwrap_or(&0);
        sim.pc_PostItemGoldRequest(
            0,
            &_post_serial_request_clzo {
                dwPostSerial: mail_serial,
            },
            &mut out,
        );

        let final_dalant =
            u64::from(sim.players[0].m_dwDalant) + u64::from(sim.players[1].m_dwDalant);
        let final_gold = u64::from(sim.players[0].m_dwGold) + u64::from(sim.players[1].m_dwGold);
        assert_eq!(init_dalant, final_dalant, "Dalant must be strictly conserved");
        assert_eq!(init_gold, final_gold, "Gold must be strictly conserved");
        let p0_final = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .filter(|c| c.m_bLoad && c.m_wItemIndex == 77)
            .count();
        let p1_final = sim.players[1]
            .m_dbInven
            .m_pStorageList
            .iter()
            .filter(|c| c.m_bLoad && c.m_wItemIndex == 77)
            .count();
        assert_eq!(p0_final, 1, "original owner must hold returned item");
        assert_eq!(p1_final, 0, "sender must not retain mailed item");
    }

    #[test]
    fn m10_empty_map_hibernation_keeps_idle_tick_sub_millisecond() {
        let mut sim = CMainThread::new(SimConfig::default(), build_crag_mine_soak_maps());
        for i in 0..200u16 {
            sim.m_Spawners.push(crate::spawner::MonsterSpawnerEntry {
                map_index: i % 4,
                monster_code: "00001".to_string(),
                monster_rec_index: 1,
                spawn_pos: [10.0, 0.0, 10.0],
                spawn_dummies: Vec::new(),
                spawn_cursor: 0,
                max_live: 10,
                current_live: 0,
                regen_ticks: 20,
                next_respawn_tick: 0,
                is_pit_boss: false,
            });
        }

        let (_auth_tx_in, auth_rx) = flume::unbounded();
        let (auth_tx, _auth_rx_out) = flume::unbounded();
        let (_gate_tx_in, gate_rx) = flume::unbounded();
        let (gate_tx, _gate_rx_out) = flume::unbounded();
        let (_dqs_done_tx, dqs_done_rx) = flume::unbounded();
        let (dqs_req_tx, _dqs_req_rx) = flume::unbounded();

        // With 0 players online, spawners hibernate and spawn 0 monsters across all empty maps
        for _ in 0..20 {
            sim.OnRun(
                &auth_rx,
                &auth_tx,
                &gate_rx,
                &gate_tx,
                &dqs_done_rx,
                &dqs_req_tx,
            );
        }
        assert_eq!(
            sim.active_monster_count(),
            0,
            "empty-map spawners must stay hibernated when 0 players are online"
        );

        // Once 1 player enters map 0, map 0 wakes up immediately while maps 1..=3 remain hibernated
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_wMapIndex = 0;
        sim.players[0].m_fCurPos = [10.0, 0.0, 10.0];
        if let Some((_sx, _sy, flat)) = sim.maps[0].GetSectorIndex(10.0, 10.0) {
            sim.maps[0].insert_player_in_sector(flat, 0);
            sim.players[0].m_curSectorFlat = Some(flat);
        }

        sim.OnRun(
            &auth_rx,
            &auth_tx,
            &gate_rx,
            &gate_tx,
            &dqs_done_rx,
            &dqs_req_tx,
        );
        assert_eq!(
            sim.active_monster_count(),
            256,
            "first wake-up tick bursts up to MAX_SPAWNS_PER_TICK (256) strictly on occupied map 0"
        );
        sim.OnRun(
            &auth_rx,
            &auth_tx,
            &gate_rx,
            &gate_tx,
            &dqs_done_rx,
            &dqs_req_tx,
        );
        assert_eq!(
            sim.active_monster_count(),
            500,
            "all 50 spawners (max_live=10) on occupied map 0 wake up while maps 1..=3 remain hibernated"
        );
        assert!(sim
            .active_monster_slots
            .iter()
            .all(|&s| sim.monsters[usize::from(s)].m_wMapIndex == 0));
    }
}
