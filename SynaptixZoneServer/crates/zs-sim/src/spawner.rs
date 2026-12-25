//! Milestone 6 (`M6`) `_mon_block` Spawner (`Map_Data.spt` / `m_pMonBlock`) and
//! Pit Boss Schedule (`CBossSchedule` / `BossSchedule_Map` @ `0x14035EFB0..0x14035F380`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::monster_wire::MONSTER_DESTROY_RESPAWN;

use crate::{CMainThread, ClientGateCommand};

/// Active monster spawn rule derived from `CMapData::m_pMonBlock` (`_mon_block_fld` + `_mon_active_fld`).
#[derive(Debug, Clone)]
pub struct MonsterSpawnerEntry {
    pub map_index: u16,
    pub monster_code: String,
    pub monster_rec_index: u16,
    pub spawn_pos: [f32; 3],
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

impl CMainThread {
    /// Hydrates `m_Spawners` from `CMapData::m_pMonBlock` across all loaded maps using
    /// `GameDataTables::find_monster_record_by_code`.
    pub fn hydrate_spawners_from_maps(&mut self) {
        self.m_Spawners.clear();
        let Some(tables) = self.data_tables.as_deref() else {
            return;
        };

        for (map_idx, map) in self.maps.iter().enumerate() {
            for block in &map.m_pMonBlock {
                let default_pos = block
                    .dummies
                    .first()
                    .map(|d| d.m_fCenterPos)
                    .unwrap_or([0.0, 0.0, 0.0]);
                for (set_idx, active_set) in block.active_sets.iter().enumerate() {
                    let pos = block
                        .dummies
                        .get(set_idx)
                        .map(|d| d.m_fCenterPos)
                        .unwrap_or(default_pos);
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
        }
    }

    /// Registers a Pit Boss schedule entry into `m_BossSchedule`.
    pub fn register_boss_schedule(&mut self, entry: CBossScheduleEntry) -> usize {
        let idx = self.m_BossSchedule.len();
        self.m_BossSchedule.push(entry);
        idx
    }

    /// Advances `_mon_block` spawners and `CBossSchedule` timers without blocking `OnRun`.
    pub fn tick_spawners_and_bosses(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let cur_tick = self.tick_count;

        // 1. Standard _mon_block spawners
        let spawner_count = self.m_Spawners.len();
        for sp_idx in 0..spawner_count {
            let (should_spawn, map_idx, rec_idx, pos, regen_ticks) = {
                let sp = &self.m_Spawners[sp_idx];
                (
                    sp.current_live < sp.max_live && cur_tick >= sp.next_respawn_tick,
                    sp.map_index,
                    sp.monster_rec_index,
                    sp.spawn_pos,
                    sp.regen_ticks,
                )
            };
            if should_spawn
                && self
                    .spawn_monster(map_idx, rec_idx, pos, Some(sp_idx), None, gate_out)
                    .is_some()
            {
                let sp = &mut self.m_Spawners[sp_idx];
                sp.current_live = sp.current_live.saturating_add(1);
                sp.next_respawn_tick = cur_tick.saturating_add(regen_ticks);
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
