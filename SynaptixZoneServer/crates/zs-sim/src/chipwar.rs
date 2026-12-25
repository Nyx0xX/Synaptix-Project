//! Milestone 8 (`M8`) Chip War (`CHolyStoneSystem`), 3 Race Control Chips (`CHolyStone`),
//! and Holystone Keeper (`CHolyKeeper`) state machine, damage/kill/winner resolution,
//! Crag Mine core access control, and AOI / broadcast synchronization.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe`, `ImageBase = 0x140000000`):
//! - `CHolyStoneSystem::SendMsg_EnterStone` @ `0x1401F7E10` (`[25, 1]`),
//!   `SendMsg_ExitStone` @ `0x1401F6FE0` (`[25, 2]`),
//!   `SendMsg_EnterKeeper` @ `0x1401F7980` (`[25, 3]`),
//!   `SendMsg_CreateHolyMaster` @ `0x1401F76F0` (`[25, 11]`),
//!   `SendMsg_EndBattle` @ `0x1401F70A0` (`[25, 19]`),
//!   `GetHolyMasterRace` @ `0x1400AD5C0`, `GetSceneCode` @ `0x14004D4B0`
//! - `CHolyStone::Create` @ `0x1400E8C50`, `Destroy` @ `0x1400E8DF0`, `Loop` @ `0x1400E9020`,
//!   `SetDamage` @ `0x1400E9240`, `SendMsg_Create` @ `0x1400E9680` (`[3, 211]`),
//!   `SendMsg_Destroy` @ `0x1400E9780` (`[3, 209]`), `SendMsg_FixPosition` @ `0x1400E9830` (`[4, 166]`),
//!   `SendMsg_StoneAlterOper` @ `0x1400E9980` (`[25, 14]`)
//! - `CHolyKeeper::Create` @ `0x1400E57C0`, `Destroy` @ `0x1400E5C80`, `Loop` @ `0x1400E72C0`,
//!   `SetDamage` @ `0x1400E7350`, `SendMsg_Create` @ `0x1400E7710` (`[3, 212]`),
//!   `SendMsg_Destroy` @ `0x1400E7800` (`[3, 210]`), `SendMsg_FixPosition` @ `0x1400E7B70` (`[4, 167]`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::atmosphere_wire::{
    WAR_PHASE_AFTERMATH, WAR_PHASE_CLIMAX, WAR_PHASE_NONE, WAR_PHASE_OMEN, WAR_PHASE_WAR,
};
use zs_protocol::chipwar_wire::{
    _create_holy_master_zocl, _holystone_alter_oper_circle_inform_zocl, _keeper_create_zocl,
    _keeper_destroy_zocl, _keeper_enter_inform_zocl, _keeper_fixpositon_zocl,
    _notice_end_quest_inform_zocl, _stone_create_zocl, _stone_destroy_zocl,
    _stone_enter_inform_zocl, _stone_exit_inform_zocl, _stone_fixpositon_zocl,
};
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::MAX_PLAYER;

use crate::{CMainThread, ClientGateCommand};

/// Default Crag Mine map index (`Sette/CragMine`, overridden if loaded from `Map_Data.spt`).
pub const DEFAULT_CRAG_MINE_MAP_INDEX: u16 = 3;
/// Default Chip War duration (`7200 s` = 2 hours = `144_000` ticks @ 20 Hz).
pub const DEFAULT_CHIPWAR_DURATION_TICKS: u64 = 144_000;
/// Default Keeper duration (`3600 s` = 1 hour = `72_000` ticks @ 20 Hz).
pub const DEFAULT_KEEPER_DURATION_TICKS: u64 = 72_000;
/// Default max HP for each race Control Chip (`CHolyStone`).
pub const DEFAULT_HOLY_STONE_MAX_HP: u32 = 5_000_000;
/// Default max HP for the Holystone Keeper (`CHolyKeeper`).
pub const DEFAULT_HOLY_KEEPER_MAX_HP: u32 = 8_000_000;

/// Native 3x daily Chip War schedule hours (UTC+7 / server local: `06:00`, `14:00`, `22:00`).
pub const DEFAULT_CHIPWAR_HOURS: [u8; 3] = [6, 14, 22];

/// Scene state machine of `CHolyStoneSystem` (`GetSceneCode` @ `0x14004D4B0`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
pub enum ChipWarScene {
    Idle = 0,
    Omen = 1,
    Battle = 2,
    KeeperActive = 3,
    Aftermath = 4,
}

impl ChipWarScene {
    /// Maps internal Chip War scene to Track 7 `[251, 3]` / `[251, 4]` `war_phase`.
    #[inline]
    pub fn to_atmosphere_phase(self) -> u8 {
        match self {
            Self::Idle => WAR_PHASE_NONE,
            Self::Omen => WAR_PHASE_OMEN,
            Self::Battle => WAR_PHASE_WAR,
            Self::KeeperActive => WAR_PHASE_CLIMAX,
            Self::Aftermath => WAR_PHASE_AFTERMATH,
        }
    }
}

/// Native: `class CHolyStone` (`Create` @ `0x1400E8C50`, `SetDamage` @ `0x1400E9240`).
#[derive(Debug, Clone)]
pub struct CHolyStone {
    /// `0` = Bellato, `1` = Cora, `2` = Accretia.
    pub m_byRaceCode: u8,
    pub m_wIndex: u16,
    pub m_wRecIndex: u16,
    pub m_dwObjSerial: u32,
    pub m_bLive: bool,
    pub m_bOper: bool,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_fCurPos: [f32; 3],
    pub m_wLastBroadcastHpRate: u16,
}

impl CHolyStone {
    pub fn new(race_code: u8) -> Self {
        let pos = match race_code {
            0 => [-400.0, 0.0, 200.0],
            1 => [400.0, 0.0, 200.0],
            _ => [0.0, 0.0, -400.0],
        };
        Self {
            m_byRaceCode: race_code,
            m_wIndex: u16::from(race_code),
            m_wRecIndex: u16::from(race_code),
            m_dwObjSerial: 0x7000_0001 + u32::from(race_code),
            m_bLive: false,
            m_bOper: false,
            m_dwHP: DEFAULT_HOLY_STONE_MAX_HP,
            m_dwMaxHP: DEFAULT_HOLY_STONE_MAX_HP,
            m_fCurPos: pos,
            m_wLastBroadcastHpRate: 100,
        }
    }

    #[inline]
    pub fn hp_rate_percent(&self) -> u16 {
        if self.m_dwMaxHP == 0 {
            return 0;
        }
        ((u64::from(self.m_dwHP) * 100) / u64::from(self.m_dwMaxHP)).min(100) as u16
    }
}

/// Native: `class CHolyKeeper` (`Create` @ `0x1400E57C0`, `SetDamage` @ `0x1400E7350`).
#[derive(Debug, Clone)]
pub struct CHolyKeeper {
    pub m_wIndex: u16,
    pub m_wRecIndex: u16,
    pub m_dwObjSerial: u32,
    pub m_bLive: bool,
    pub m_bChaos: bool,
    pub m_byMasterRace: u8,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_fCurPos: [f32; 3],
}

impl Default for CHolyKeeper {
    fn default() -> Self {
        Self {
            m_wIndex: 0,
            m_wRecIndex: 0,
            m_dwObjSerial: 0x7100_0001,
            m_bLive: false,
            m_bChaos: false,
            m_byMasterRace: 0xFF,
            m_dwHP: DEFAULT_HOLY_KEEPER_MAX_HP,
            m_dwMaxHP: DEFAULT_HOLY_KEEPER_MAX_HP,
            m_fCurPos: [0.0, 0.0, 0.0],
        }
    }
}

/// Native: `class CHolyStoneSystem` (`g_HolySys`).
#[derive(Debug, Clone)]
pub struct CHolyStoneSystem {
    pub m_wMapIndex: u16,
    pub m_ScheduleHours: [u8; 3],
    pub m_Scene: ChipWarScene,
    pub m_u64WarSequence: u64,
    pub m_u64SceneStartTick: u64,
    pub m_u64SceneEndTick: u64,
    pub m_byMasterRace: u8,
    pub m_byLoseRace: u8,
    pub m_dwDestroyerSerial: u32,
    pub m_wszDestroyerName: String,
    pub m_Stones: [CHolyStone; 3],
    pub m_Keeper: CHolyKeeper,
}

impl Default for CHolyStoneSystem {
    fn default() -> Self {
        Self {
            m_wMapIndex: DEFAULT_CRAG_MINE_MAP_INDEX,
            m_ScheduleHours: DEFAULT_CHIPWAR_HOURS,
            m_Scene: ChipWarScene::Idle,
            m_u64WarSequence: 1,
            m_u64SceneStartTick: 0,
            m_u64SceneEndTick: 0,
            m_byMasterRace: 0xFF,
            m_byLoseRace: 0xFF,
            m_dwDestroyerSerial: 0,
            m_wszDestroyerName: String::new(),
            m_Stones: [CHolyStone::new(0), CHolyStone::new(1), CHolyStone::new(2)],
            m_Keeper: CHolyKeeper::default(),
        }
    }
}

impl CHolyStoneSystem {
    /// Returns normalized `0.0..=1.0` progress within the current active scene.
    pub fn scene_progress(&self, now_tick: u64) -> f32 {
        if self.m_u64SceneEndTick <= self.m_u64SceneStartTick {
            return 0.0;
        }
        let elapsed = now_tick.saturating_sub(self.m_u64SceneStartTick) as f32;
        let total = (self.m_u64SceneEndTick - self.m_u64SceneStartTick) as f32;
        (elapsed / total).clamp(0.0, 1.0)
    }

    /// Returns winner faction for Track 7 `[251, 3]` (`-1` = none, `0` = Bellato, `1` = Cora, `2` = Accretia).
    #[inline]
    pub fn winner_faction_i8(&self) -> i8 {
        if self.m_byMasterRace <= 2 {
            self.m_byMasterRace as i8
        } else {
            -1
        }
    }
}

impl CMainThread {
    /// Broadcasts a Chip War frame to all active `m_bMapIn` players across the world.
    pub(crate) fn broadcast_all_online(
        &self,
        frame: zs_protocol::frame::RfFrame,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mut all = zs_world::PlayerBitset::EMPTY;
        for slot in 0..MAX_PLAYER as u16 {
            if self.players[usize::from(slot)].m_bMapIn {
                all.insert(slot);
            }
        }
        if all.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: all,
                except_slot: None,
                frame,
            });
        }
    }

    /// Starts a Chip War battle (`CHolyStoneSystem`: spawns 3 race `CHolyStone` chips,
    /// broadcasts `[25, 1]` `_stone_enter_inform_zocl`, `[3, 211]` `_stone_create_zocl`,
    /// and gated `[251, 3]` `ChipWarPhaseSync`).
    pub fn start_chipwar_battle(
        &mut self,
        duration_ticks: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let now = self.tick_count;
        self.m_HolySys.m_Scene = ChipWarScene::Battle;
        self.m_HolySys.m_u64SceneStartTick = now;
        self.m_HolySys.m_u64SceneEndTick = now.saturating_add(duration_ticks.max(1));
        self.m_HolySys.m_byMasterRace = 0xFF;
        self.m_HolySys.m_byLoseRace = 0xFF;
        self.m_HolySys.m_dwDestroyerSerial = 0;
        self.m_HolySys.m_wszDestroyerName.clear();
        self.m_HolySys.m_Keeper.m_bLive = false;

        for race in 0..3usize {
            let st = &mut self.m_HolySys.m_Stones[race];
            st.m_bLive = true;
            st.m_bOper = true;
            st.m_dwHP = st.m_dwMaxHP;
            st.m_wLastBroadcastHpRate = 100;
        }

        let total_sec = (duration_ticks / 20).min(u64::from(u16::MAX)) as u16;
        self.broadcast_all_online(
            _stone_enter_inform_zocl {
                bNow: true,
                wTotalSecTime: total_sec,
                zHurrySecTime: 600,
                zExitSecTime: 0,
                wElapseTime: 0,
            }
            .encode(),
            gate_out,
        );

        let create_frames: Vec<_> = self
            .m_HolySys
            .m_Stones
            .iter()
            .map(|st| {
                _stone_create_zocl {
                    wRecIndex: st.m_wRecIndex,
                    wIndex: st.m_wIndex,
                    dwSerial: st.m_dwObjSerial,
                    zPos: float_to_short3(st.m_fCurPos),
                    byMasterRace: st.m_byRaceCode,
                }
                .encode()
            })
            .collect();
        for f in create_frames {
            self.broadcast_all_online(f, gate_out);
        }
        self.broadcast_chipwar_phase_sync(gate_out);
    }

    /// Native: `CHolyStone::SetDamage` @ `0x1400E9240`.
    /// Applies attacker damage to `stone_idx` (`0..=2`). If HP reaches `0`, crowns attacker's race
    /// as `m_byMasterRace`, marks the destroyed chip's race as `m_byLoseRace`, broadcasts `[3, 209]`,
    /// `[25, 11]` `_create_holy_master_zocl`, `[25, 2]` `_stone_exit_inform_zocl`, spawns `CHolyKeeper`
    /// (`[25, 3]` + `[3, 212]`), and pushes gated `[251, 3]` `ChipWarPhaseSync` (`Climax`).
    pub fn apply_holy_stone_damage(
        &mut self,
        stone_idx: u16,
        attacker_slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let s_idx = usize::from(stone_idx);
        let a_idx = usize::from(attacker_slot);
        if s_idx >= 3 || a_idx >= MAX_PLAYER || self.m_HolySys.m_Scene != ChipWarScene::Battle {
            return false;
        }
        if !self.m_HolySys.m_Stones[s_idx].m_bLive {
            return false;
        }
        // Players cannot damage their own race's Control Chip.
        let att_race = self.players[a_idx].race_index();
        if att_race == self.m_HolySys.m_Stones[s_idx].m_byRaceCode {
            return false;
        }

        let new_hp = self.m_HolySys.m_Stones[s_idx].m_dwHP.saturating_sub(damage);
        self.m_HolySys.m_Stones[s_idx].m_dwHP = new_hp;
        let hp_rate = self.m_HolySys.m_Stones[s_idx].hp_rate_percent();
        let stone_serial = self.m_HolySys.m_Stones[s_idx].m_dwObjSerial;

        if hp_rate != self.m_HolySys.m_Stones[s_idx].m_wLastBroadcastHpRate {
            self.m_HolySys.m_Stones[s_idx].m_wLastBroadcastHpRate = hp_rate;
            self.broadcast_all_online(
                _holystone_alter_oper_circle_inform_zocl {
                    dwSerial: stone_serial,
                    bOper: new_hp > 0,
                    wCurHPRate: hp_rate,
                }
                .encode(),
                gate_out,
            );
        }

        if new_hp == 0 {
            let att_serial = self.players[a_idx].m_dwAvatorSerial;
            let att_name = self.players[a_idx].m_wszAvatorName.clone();
            let lose_race = self.m_HolySys.m_Stones[s_idx].m_byRaceCode;

            for st in &mut self.m_HolySys.m_Stones {
                st.m_bLive = false;
                st.m_bOper = false;
            }
            self.m_HolySys.m_byMasterRace = att_race;
            self.m_HolySys.m_byLoseRace = lose_race;
            self.m_HolySys.m_dwDestroyerSerial = att_serial;
            self.m_HolySys.m_wszDestroyerName = att_name.clone();
            self.m_HolySys.m_Scene = ChipWarScene::KeeperActive;
            self.m_HolySys.m_u64SceneStartTick = self.tick_count;
            self.m_HolySys.m_u64SceneEndTick =
                self.tick_count.saturating_add(DEFAULT_KEEPER_DURATION_TICKS);

            // Spawn Holystone Keeper (`CHolyKeeper::Create` @ `0x1400E57C0`)
            self.m_HolySys.m_Keeper.m_bLive = true;
            self.m_HolySys.m_Keeper.m_bChaos = false;
            self.m_HolySys.m_Keeper.m_byMasterRace = att_race;
            self.m_HolySys.m_Keeper.m_dwHP = self.m_HolySys.m_Keeper.m_dwMaxHP;

            self.broadcast_all_online(
                _stone_destroy_zocl {
                    dwSerial: stone_serial,
                    byDestroyCode: 1,
                    dwDestroyerSerial: att_serial,
                }
                .encode(),
                gate_out,
            );
            self.broadcast_all_online(
                _create_holy_master_zocl {
                    byHolyStoneRaceCode: lose_race,
                    byPlayerRaceCode: att_race,
                    wszName: att_name,
                    nControlSec: (DEFAULT_KEEPER_DURATION_TICKS / 20) as i32,
                    dwObjSerial: att_serial,
                }
                .encode(),
                gate_out,
            );
            self.broadcast_all_online(
                _stone_exit_inform_zocl {
                    byMasterRace: att_race,
                }
                .encode(),
                gate_out,
            );
            self.broadcast_all_online(
                _keeper_enter_inform_zocl {
                    bNow: true,
                    wTotalSecTime: (DEFAULT_KEEPER_DURATION_TICKS / 20) as u16,
                    zHurrySecTime: 300,
                    zExitSecTime: 0,
                    byMasterRace: att_race,
                    bChaos: false,
                    byAttackAbleType: 1,
                }
                .encode(),
                gate_out,
            );
            self.broadcast_all_online(
                _keeper_create_zocl {
                    wRecIndex: self.m_HolySys.m_Keeper.m_wRecIndex,
                    wIndex: self.m_HolySys.m_Keeper.m_wIndex,
                    dwSerial: self.m_HolySys.m_Keeper.m_dwObjSerial,
                    zPos: float_to_short3(self.m_HolySys.m_Keeper.m_fCurPos),
                }
                .encode(),
                gate_out,
            );
            self.broadcast_all_online(
                _notice_end_quest_inform_zocl {
                    byWinRace: att_race,
                    byLoseRace: lose_race,
                }
                .encode(),
                gate_out,
            );
            self.broadcast_chipwar_phase_sync(gate_out);
            return true;
        }
        false
    }

    /// Native: `CHolyKeeper::SetDamage` @ `0x1400E7350`.
    pub fn apply_holy_keeper_damage(
        &mut self,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        if !self.m_HolySys.m_Keeper.m_bLive {
            return false;
        }
        let new_hp = self.m_HolySys.m_Keeper.m_dwHP.saturating_sub(damage);
        self.m_HolySys.m_Keeper.m_dwHP = new_hp;
        if new_hp == 0 {
            let serial = self.m_HolySys.m_Keeper.m_dwObjSerial;
            self.m_HolySys.m_Keeper.m_bLive = false;
            self.m_HolySys.m_Scene = ChipWarScene::Aftermath;
            self.m_HolySys.m_u64SceneStartTick = self.tick_count;
            self.m_HolySys.m_u64SceneEndTick = self.tick_count.saturating_add(12_000);
            self.broadcast_all_online(
                _keeper_destroy_zocl {
                    dwSerial: serial,
                    byDestroyCode: 1,
                }
                .encode(),
                gate_out,
            );
            self.broadcast_chipwar_phase_sync(gate_out);
            return true;
        }
        false
    }

    /// Checks whether `race_index` (`0..=2`) has Crag Mine core mining access.
    /// During `Battle`, all races may enter; after a winner is crowned (`KeeperActive` / `Aftermath`),
    /// only `m_byMasterRace` has uncontested core access (`CHolyStoneSystem::IsMinigeTicketCheck` @ `0x140094550`).
    #[inline]
    pub fn can_enter_core_mine(&self, race_index: u8) -> bool {
        match self.m_HolySys.m_Scene {
            ChipWarScene::Idle | ChipWarScene::Omen | ChipWarScene::Battle => true,
            ChipWarScene::KeeperActive | ChipWarScene::Aftermath => {
                self.m_HolySys.m_byMasterRace == 0xFF || self.m_HolySys.m_byMasterRace == race_index
            }
        }
    }

    /// Non-blocking per-tick `CHolyStoneSystem` timeout/scene advancement.
    pub fn tick_holy_stone_system(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.tick_count;
        match self.m_HolySys.m_Scene {
            ChipWarScene::Battle if now >= self.m_HolySys.m_u64SceneEndTick => {
                // Draw / timeout: despawn chips and enter Aftermath with no winner.
                for st in &mut self.m_HolySys.m_Stones {
                    st.m_bLive = false;
                    st.m_bOper = false;
                }
                self.m_HolySys.m_byMasterRace = 0xFF;
                self.m_HolySys.m_Scene = ChipWarScene::Aftermath;
                self.m_HolySys.m_u64SceneStartTick = now;
                self.m_HolySys.m_u64SceneEndTick = now.saturating_add(6_000);
                self.broadcast_all_online(
                    _stone_exit_inform_zocl { byMasterRace: 0xFF }.encode(),
                    gate_out,
                );
                self.broadcast_chipwar_phase_sync(gate_out);
            }
            ChipWarScene::KeeperActive if now >= self.m_HolySys.m_u64SceneEndTick => {
                let serial = self.m_HolySys.m_Keeper.m_dwObjSerial;
                self.m_HolySys.m_Keeper.m_bLive = false;
                self.m_HolySys.m_Scene = ChipWarScene::Aftermath;
                self.m_HolySys.m_u64SceneStartTick = now;
                self.m_HolySys.m_u64SceneEndTick = now.saturating_add(6_000);
                self.broadcast_all_online(
                    _keeper_destroy_zocl {
                        dwSerial: serial,
                        byDestroyCode: 0,
                    }
                    .encode(),
                    gate_out,
                );
                self.broadcast_chipwar_phase_sync(gate_out);
            }
            ChipWarScene::Aftermath if now >= self.m_HolySys.m_u64SceneEndTick => {
                self.m_HolySys.m_Scene = ChipWarScene::Idle;
                self.m_HolySys.m_u64WarSequence = self.m_HolySys.m_u64WarSequence.saturating_add(1);
                self.broadcast_chipwar_phase_sync(gate_out);
            }
            _ => {}
        }
    }

    /// Sends active `CHolyStone` (`[4, 166]`) and `CHolyKeeper` (`[4, 167]`) snapshots to a newly
    /// spawned player on Crag Mine.
    pub fn send_aoi_chipwar_to_player(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        if self.players[idx].m_wMapIndex != self.m_HolySys.m_wMapIndex {
            return;
        }
        let left_sec = self
            .m_HolySys
            .m_u64SceneEndTick
            .saturating_sub(self.tick_count)
            / 20;
        for st in &self.m_HolySys.m_Stones {
            if st.m_bLive {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _stone_fixpositon_zocl {
                        wRecIndex: st.m_wRecIndex,
                        wIndex: st.m_wIndex,
                        dwSerial: st.m_dwObjSerial,
                        zCur: float_to_short3(st.m_fCurPos),
                        byMasterRace: st.m_byRaceCode,
                        bOper: st.m_bOper,
                        bChip: true,
                        nControlLeftSec: left_sec as i32,
                    }
                    .encode(),
                });
            }
        }
        if self.m_HolySys.m_Keeper.m_bLive {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _keeper_fixpositon_zocl {
                    wRecIndex: self.m_HolySys.m_Keeper.m_wRecIndex,
                    wIndex: self.m_HolySys.m_Keeper.m_wIndex,
                    dwSerial: self.m_HolySys.m_Keeper.m_dwObjSerial,
                    zCur: float_to_short3(self.m_HolySys.m_Keeper.m_fCurPos),
                }
                .encode(),
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn chipwar_battle_stone_kill_crowns_winner_spawns_keeper_and_gates_mine() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        // Slot 0: Cora player (`race_code = 2` -> `race_index = 1`)
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_byRaceCode = 2;
        sim.players[0].m_dwAvatorSerial = 1001;
        sim.players[0].m_wszAvatorName = "CoraBreaker".to_string();
        sim.players[0].m_wMapIndex = DEFAULT_CRAG_MINE_MAP_INDEX;

        let mut out = Vec::new();
        sim.start_chipwar_battle(1000, &mut out);
        assert_eq!(sim.m_HolySys.m_Scene, ChipWarScene::Battle);
        assert!(sim.m_HolySys.m_Stones.iter().all(|s| s.m_bLive));
        assert!(sim.can_enter_core_mine(0));
        assert!(sim.can_enter_core_mine(1));

        // Cora cannot damage Cora's own stone (index 1)
        out.clear();
        assert!(!sim.apply_holy_stone_damage(1, 0, 100_000, &mut out));

        // Cora destroys Bellato's stone (index 0)
        assert!(sim.apply_holy_stone_damage(0, 0, DEFAULT_HOLY_STONE_MAX_HP, &mut out));
        assert_eq!(sim.m_HolySys.m_Scene, ChipWarScene::KeeperActive);
        assert_eq!(sim.m_HolySys.m_byMasterRace, 1);
        assert_eq!(sim.m_HolySys.m_byLoseRace, 0);
        assert!(sim.m_HolySys.m_Keeper.m_bLive);
        assert!(sim.can_enter_core_mine(1));
        assert!(!sim.can_enter_core_mine(0));
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (25, 11)));
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (3, 212)));

        // Kill Holy Keeper -> transitions to Aftermath
        out.clear();
        assert!(sim.apply_holy_keeper_damage(DEFAULT_HOLY_KEEPER_MAX_HP, &mut out));
        assert_eq!(sim.m_HolySys.m_Scene, ChipWarScene::Aftermath);
        assert!(!sim.m_HolySys.m_Keeper.m_bLive);
    }
}
