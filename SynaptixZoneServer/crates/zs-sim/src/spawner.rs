//! Milestone 6 (`M6`) `_mon_block` Spawner (`Map_Data.spt` / `m_pMonBlock`) and
//! Pit Boss Schedule (`CBossSchedule` / `BossSchedule_Map` @ `0x14035EFB0..0x14035F380`).

#![allow(non_snake_case, non_camel_case_types)]

use std::sync::Arc;

use zs_data::_dummy_position;
use zs_protocol::monster_wire::MONSTER_DESTROY_RESPAWN;

use crate::{CMainThread, ClientGateCommand};

/// Active monster spawn rule derived from `CMapData::m_pMonBlock` (`_mon_block_fld` + `_mon_active_fld`).
#[derive(Debug, Clone)]
pub struct MonsterSpawnerEntry {
    pub map_index: u16,
    pub monster_code: String,
    pub monster_rec_index: u16,
    pub spawn_pos: [f32; 3],
    /// The dummies of the block; a monster appears somewhere inside one of them.
    pub home: Vec<Arc<_dummy_position>>,
    /// Index of the first of them in `m_SpawnPlaceLive`.
    pub first_place: usize,
    /// `[MonsRotBlk]`: guards that stand still.
    pub rotates: bool,
    /// `m_dwRegenProp`: chance in percent that a dead one comes back this time.
    pub regen_prop: u32,
    pub spawn_cursor: usize,
    pub max_live: u32,
    pub current_live: u32,
    pub regen_ticks: u64,
    pub next_respawn_tick: u64,
    pub is_pit_boss: bool,
}

/// Pit Boss schedule entry (`BossSchedule` @ `0x14035F1F0..0x14035F380`).
#[derive(Debug, Clone)]
pub struct CBossScheduleEntry {
    pub map_index: u16,
    pub monster_rec_index: u16,
    pub boss_name: String,
    pub spawn_pos: [f32; 3],
    pub interval_ticks: u64,
    pub next_spawn_tick: u64,
    pub max_lifetime_ticks: Option<u64>,
    pub active_monster_slot: Option<u16>,
    pub despawn_at_tick: Option<u64>,
}

/// Per-tick cap on initial wake-up monster spawns so entering a dense map never stalls `OnRun`.
const MAX_SPAWNS_PER_TICK: usize = 256;

impl CMainThread {
    /// Hydrates `m_Spawners` from `CMapData::m_pMonBlock` across all loaded maps using
    /// `GameDataTables::find_monster_record_by_code`.
    pub fn hydrate_spawners_from_maps(&mut self) {
        self.m_Spawners.clear();
        self.m_woken_maps = [false; 256];
        let Some(tables) = self.data_tables.as_deref() else {
            return;
        };

        let mut unique_maps_with_spawners: usize = 0;
        let mut places = 0;
        for (map_idx, map) in self.maps.iter().enumerate() {
            // A dungeon gets its monsters when it opens (`.c:177009`).
            if map.m_pMapSet.m_nMapType != 0 {
                continue;
            }
            let before = self.m_Spawners.len();
            for block in &map.m_pMonBlock {
                let home: Vec<_> = block.dummies.iter().cloned().map(Arc::new).collect();
                let first_place = places;
                places += home.len();
                let default_pos = home.first().map_or([0.0; 3], |d| d.m_fCenterPos);
                for (set_idx, active_set) in block.active_sets.iter().enumerate() {
                    let pos = home.get(set_idx).map_or(default_pos, |d| d.m_fCenterPos);
                    for active in active_set {
                        let code = active.m_strCode.trim();
                        if code.is_empty() || code == "0" {
                            continue;
                        }
                        if let Some(mon_rec) = tables.find_monster_record_by_code(code) {
                            let max_live = active.m_dwRegenLimNum.max(active.m_dwRegenMinNum).max(1);
                            // Native m_dwRegenTime is in seconds; 20 ticks/sec.
                            let regen_ticks = u64::from(active.m_dwRegenTime.max(5)) * 20;
                            self.m_Spawners.push(MonsterSpawnerEntry {
                                map_index: map_idx as u16,
                                monster_code: mon_rec.m_strCode.clone(),
                                monster_rec_index: mon_rec.m_dwIndex as u16,
                                spawn_pos: pos,
                                home: home.clone(),
                                first_place,
                                rotates: block.is_rotate_block,
                                regen_prop: active.m_dwRegenProp,
                                spawn_cursor: set_idx,
                                max_live,
                                current_live: 0,
                                regen_ticks,
                                next_respawn_tick: 0,
                                is_pit_boss: mon_rec.is_pit_boss(),
                            });
                        }
                    }
                }
            }
            if self.m_Spawners.len() > before {
                unique_maps_with_spawners += 1;
            }
        }

        tracing::info!(
            hydrated_spawners = self.m_Spawners.len(),
            unique_maps_with_spawners,
            "Hydrated monster spawners from map blocks"
        );
    }

    /// The dummy for the next monster (`RespawnMonster`, `.c:174100` area): the first fill spreads
    /// them evenly, later the first empty dummy is used, or the one with the fewest.
    fn spawn_place(&self, at: usize, first_fill: bool) -> Option<(Arc<_dummy_position>, usize)> {
        let sp = &self.m_Spawners[at];
        let live = |i: usize| self.m_SpawnPlaceLive.get(sp.first_place + i).copied().unwrap_or(0);
        let i = if first_fill {
            sp.spawn_cursor.checked_rem(sp.home.len())?
        } else {
            (0..sp.home.len()).min_by_key(|&i| live(i))?
        };
        Some((sp.home[i].clone(), sp.first_place + i))
    }

    /// Registers a Pit Boss schedule entry into `m_BossSchedule`.
    pub fn register_boss_schedule(&mut self, entry: CBossScheduleEntry) -> usize {
        let idx = self.m_BossSchedule.len();
        self.m_BossSchedule.push(entry);
        idx
    }

    /// Advances `_mon_block` spawners and `CBossSchedule` timers without blocking `OnRun`.
    ///
    /// Hibernates standard `_mon_block` spawners on maps with `0` occupied player sectors
    /// (`occupied_sector_count() == 0`) so idle worlds stay sub-millisecond even after 65k+ ticks.
    pub fn tick_spawners_and_bosses(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let cur_tick = self.tick_count;

        let mut map_has_players = [false; 256];
        let mut any_map_active = false;
        for (m_idx, map) in self.maps.iter().enumerate() {
            if m_idx < map_has_players.len() && map.occupied_sector_count() > 0 {
                map_has_players[m_idx] = true;
                any_map_active = true;
            }
        }

        // 1. Standard _mon_block spawners (only on maps with >= 1 active player)
        if any_map_active {
            let mut spawned_this_tick: usize = 0;
            let mut map_spawned = [0u32; 256];
            let spawner_count = self.m_Spawners.len();
            for sp_idx in 0..spawner_count {
                if spawned_this_tick >= MAX_SPAWNS_PER_TICK {
                    break;
                }
                loop {
                    if spawned_this_tick >= MAX_SPAWNS_PER_TICK {
                        break;
                    }
                    let (should_spawn, initial_burst, map_idx, rec_idx, regen_ticks, prop) = {
                        let sp = &self.m_Spawners[sp_idx];
                        let m_u = usize::from(sp.map_index);
                        let active_map = m_u < map_has_players.len() && map_has_players[m_u];
                        let is_initial_burst = sp.next_respawn_tick == 0;
                        (
                            active_map
                                && sp.current_live < sp.max_live
                                && (is_initial_burst || cur_tick >= sp.next_respawn_tick),
                            is_initial_burst,
                            sp.map_index,
                            sp.monster_rec_index,
                            sp.regen_ticks,
                            sp.regen_prop,
                        )
                    };
                    if !should_spawn {
                        break;
                    }
                    if !initial_burst && prop <= self.m_CombatRng.next_range_u32(100) {
                        self.m_Spawners[sp_idx].next_respawn_tick =
                            cur_tick.saturating_add(regen_ticks);
                        break;
                    }
                    let place = self.spawn_place(sp_idx, initial_burst);
                    let pos = match &place {
                        Some((dummy, _)) => {
                            let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
                            self.maps
                                .get(usize::from(map_idx))
                                .map_or(dummy.m_fCenterPos, |m| m.rand_pos_in(dummy, a, b))
                        }
                        None => self.m_Spawners[sp_idx].spawn_pos,
                    };
                    if let Some(slot) =
                        self.spawn_monster(map_idx, rec_idx, pos, Some(sp_idx), None, gate_out)
                    {
                        if let Some((dummy, at)) = place {
                            let rotates = self.m_Spawners[sp_idx].rotates;
                            self.settle_monster(slot, &dummy, at, rotates);
                        }
                        spawned_this_tick += 1;
                        let m_u = usize::from(map_idx);
                        if m_u < map_spawned.len() {
                            map_spawned[m_u] = map_spawned[m_u].saturating_add(1);
                        }
                        let sp = &mut self.m_Spawners[sp_idx];
                        sp.current_live = sp.current_live.saturating_add(1);
                        sp.spawn_cursor = sp.spawn_cursor.wrapping_add(1);
                        if !initial_burst || sp.current_live >= sp.max_live {
                            sp.next_respawn_tick = cur_tick.saturating_add(regen_ticks);
                            break;
                        }
                    } else {
                        break;
                    }
                }
            }

            for (m_idx, &count) in map_spawned.iter().enumerate() {
                if count > 0 && !self.m_woken_maps[m_idx] {
                    self.m_woken_maps[m_idx] = true;
                    let map_code = self
                        .maps
                        .get(m_idx)
                        .map(|m| m.m_pMapSet.m_strCode.as_str())
                        .unwrap_or("unknown");
                    tracing::info!(
                        map_index = m_idx,
                        map_code,
                        initial_spawned = count,
                        active_monsters = self.active_monster_slots.len(),
                        "Woke hibernating map monster spawners"
                    );
                }
            }
        }

        // 2. Pit Boss schedule (`CBossSchedule`)
        let boss_count = self.m_BossSchedule.len();
        for bs_idx in 0..boss_count {
            let (active_slot, despawn_at, next_spawn, map_idx, rec_idx, pos, lifetime, boss_name) = {
                let bs = &self.m_BossSchedule[bs_idx];
                (
                    bs.active_monster_slot,
                    bs.despawn_at_tick,
                    bs.next_spawn_tick,
                    bs.map_index,
                    bs.monster_rec_index,
                    bs.spawn_pos,
                    bs.max_lifetime_ticks,
                    bs.boss_name.clone(),
                )
            };

            if let Some(slot) = active_slot {
                if despawn_at.is_some_and(|t| cur_tick >= t) {
                    self.despawn_monster(slot, MONSTER_DESTROY_RESPAWN, gate_out);
                    self.broadcast_pit_boss_announcement(
                        format!("[Pit Boss] {boss_name} has vanished."),
                        gate_out,
                    );
                }
            } else if cur_tick >= next_spawn {
                if let Some(slot) =
                    self.spawn_monster(map_idx, rec_idx, pos, None, Some(bs_idx), gate_out)
                {
                    let bs = &mut self.m_BossSchedule[bs_idx];
                    bs.active_monster_slot = Some(slot);
                    bs.despawn_at_tick = lifetime.map(|lt| cur_tick.saturating_add(lt));
                }
            }
        }
    }
}
