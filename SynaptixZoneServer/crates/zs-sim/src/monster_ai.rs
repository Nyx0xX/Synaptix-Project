//! Milestone 6 (`M6`) Monster AI FSM (`CMonsterAI` @ `0x1400FCA10`), Threat/Aggro Manager
//! (`CMonsterAggroMgr` @ `0x140109AD0..0x14010A730`), and Looting Contribution Manager
//! (`CLootingMgr` @ `0x1400F9AC0..0x1400FA320`).

#![allow(non_snake_case, non_camel_case_types)]

/// Maximum tracked threat entries per monster (`CMonsterAggroMgr`).
pub const MAX_AGGRO_ENTRIES: usize = 16;

/// Default threat expiry window in simulation ticks (`600` ticks = `30s` at `20 Hz`).
pub const DEFAULT_AGGRO_EXPIRE_TICKS: u64 = 600;

/// High-level monster AI state machine mirroring native `RF_DEFALUT_MON_AI_TBL`
/// (`DF_ACTION_WAIT`, `DF_ACTION_PATROL`, `DF_ACTION_ATTACK`, `DF_ACTION_RUNAWAY`)
/// and `CMonsterAI` (`0x1400FCA10`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum MonsterAiState {
    #[default]
    Idle,
    Patrol,
    Chase,
    Attack,
    Return,
    Evade,
}

impl MonsterAiState {
    /// Encodes the AI state into a compact wire `wStateInfo` bitfield for
    /// `_monster_create_zocl` / `_monster_change_state_zocl`.
    #[inline]
    pub fn to_wire_state_info(self) -> u16 {
        match self {
            Self::Idle => 0,
            Self::Patrol => 1,
            Self::Chase => 2,
            Self::Attack => 3,
            Self::Return => 4,
            Self::Evade => 5,
        }
    }
}

/// Single threat record tracked by [`CMonsterAggroMgr`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct AggroEntry {
    pub player_slot: u16,
    pub player_serial: u32,
    pub threat: f32,
    pub total_damage: u32,
    pub last_hit_tick: u64,
}

/// Native: `class CMonsterAggroMgr` (`Init` @ `0x140109AD0`, `SetAggro` @ `0x140109BD0`,
/// `GetTopAggroCharacter` @ `0x140109DD0`, `GetTopDamageCharacter` @ `0x140109E30`,
/// `Process` @ `0x140109F50`, `_ShortRank` @ `0x14010A1A0`, `ResetAggro` @ `0x14010A730`).
#[derive(Debug, Clone, Default)]
pub struct CMonsterAggroMgr {
    entries: Vec<AggroEntry>,
}

impl CMonsterAggroMgr {
    /// Native: `CMonsterAggroMgr::Init` @ `0x140109AD0`.
    pub fn Init(&mut self) {
        self.entries.clear();
    }

    /// Native: `CMonsterAggroMgr::ResetAggro` @ `0x14010A730`.
    pub fn ResetAggro(&mut self) {
        self.entries.clear();
    }

    #[inline]
    pub fn is_empty(&self) -> bool {
        self.entries.is_empty()
    }

    #[inline]
    pub fn len(&self) -> usize {
        self.entries.len()
    }

    /// Native: `CMonsterAggroMgr::SetAggro` @ `0x140109BD0`.
    /// Records threat and damage from `player_slot`, maintaining descending threat order.
    pub fn SetAggro(
        &mut self,
        player_slot: u16,
        player_serial: u32,
        damage: u32,
        threat_mul: f32,
        cur_tick: u64,
    ) {
        let added_threat = (damage as f32).max(1.0) * threat_mul.max(0.1);
        if let Some(existing) = self
            .entries
            .iter_mut()
            .find(|e| e.player_slot == player_slot && e.player_serial == player_serial)
        {
            existing.threat += added_threat;
            existing.total_damage = existing.total_damage.saturating_add(damage);
            existing.last_hit_tick = cur_tick;
        } else {
            if self.entries.len() >= MAX_AGGRO_ENTRIES {
                // Evict lowest-threat entry if new threat exceeds it.
                self._ShortRank();
                if let Some(last) = self.entries.last_mut() {
                    if added_threat > last.threat {
                        *last = AggroEntry {
                            player_slot,
                            player_serial,
                            threat: added_threat,
                            total_damage: damage,
                            last_hit_tick: cur_tick,
                        };
                    }
                }
            } else {
                self.entries.push(AggroEntry {
                    player_slot,
                    player_serial,
                    threat: added_threat,
                    total_damage: damage,
                    last_hit_tick: cur_tick,
                });
            }
        }
        self._ShortRank();
    }

    /// Removes a specific player (e.g. on death, logout, or map change).
    pub fn remove_player(&mut self, player_slot: u16) {
        self.entries.retain(|e| e.player_slot != player_slot);
    }

    /// Native: `CMonsterAggroMgr::_ShortRank` @ `0x14010A1A0` (descending threat sort).
    pub fn _ShortRank(&mut self) {
        self.entries.sort_by(|a, b| {
            b.threat
                .total_cmp(&a.threat)
                .then_with(|| b.total_damage.cmp(&a.total_damage))
        });
    }

    /// Native: `CMonsterAggroMgr::GetTopAggroCharacter` @ `0x140109DD0`.
    #[inline]
    pub fn GetTopAggroCharacter(&self) -> Option<(u16, u32)> {
        self.entries
            .first()
            .map(|e| (e.player_slot, e.player_serial))
    }

    /// Native: `CMonsterAggroMgr::GetTopDamageCharacter` @ `0x140109E30`.
    pub fn GetTopDamageCharacter(&self) -> Option<(u16, u32)> {
        self.entries
            .iter()
            .max_by_key(|e| e.total_damage)
            .map(|e| (e.player_slot, e.player_serial))
    }

    /// Native: `CMonsterAggroMgr::Process` @ `0x140109F50`.
    /// Decays threat over time and expires stale entries beyond `expire_ticks`.
    pub fn Process(&mut self, cur_tick: u64, decay_per_tick: f32, expire_ticks: u64) {
        if self.entries.is_empty() {
            return;
        }
        for e in &mut self.entries {
            e.threat = (e.threat - decay_per_tick).max(0.0);
        }
        self.entries.retain(|e| {
            cur_tick.saturating_sub(e.last_hit_tick) <= expire_ticks && e.threat > 0.0
        });
        self._ShortRank();
    }
}

/// Damage contribution entry tracked by [`CLootingMgr`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct LootDamageEntry {
    pub player_slot: u16,
    pub player_serial: u32,
    pub total_damage: u32,
}

/// Native: `class CLootingMgr` (`Init` @ `0x1400F9AC0`, `PushDamage` @ `0x1400FA020`,
/// `GetLooter` @ `0x1400FA320`).
#[derive(Debug, Clone, Default)]
pub struct CLootingMgr {
    contributions: Vec<LootDamageEntry>,
}

impl CLootingMgr {
    /// Native: `CLootingMgr::Init` @ `0x1400F9AC0`.
    pub fn Init(&mut self) {
        self.contributions.clear();
    }

    /// Native: `CLootingMgr::PushDamage` @ `0x1400FA020`.
    pub fn PushDamage(&mut self, player_slot: u16, player_serial: u32, damage: u32) {
        if damage == 0 {
            return;
        }
        if let Some(entry) = self
            .contributions
            .iter_mut()
            .find(|c| c.player_slot == player_slot && c.player_serial == player_serial)
        {
            entry.total_damage = entry.total_damage.saturating_add(damage);
        } else if self.contributions.len() < 32 {
            self.contributions.push(LootDamageEntry {
                player_slot,
                player_serial,
                total_damage: damage,
            });
        }
    }

    /// Native: `CLootingMgr::GetLooter` @ `0x1400FA320`.
    /// Returns `(player_slot, player_serial)` of the highest total damage contributor.
    pub fn GetLooter(&self) -> Option<(u16, u32)> {
        self.contributions
            .iter()
            .max_by_key(|c| c.total_damage)
            .map(|c| (c.player_slot, c.player_serial))
    }

    #[inline]
    pub fn entries(&self) -> &[LootDamageEntry] {
        &self.contributions
    }
}
