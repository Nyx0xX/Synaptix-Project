//! What a monster does (`DfAIMgr`, `.c:149900-151850`, and `CMonsterHelper`, `.c:152970-154000`):
//! it looks for prey, hunts, calls for help, gets angry, tires, and goes home. The state table is
//! in `monster_ai.rs`, the skills in `monster_skill.rs`, parents and children in
//! `monster_family.rs`.

use std::collections::HashMap;

use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::monster_wire::{_monster_move_zocl, OBJ_ID_MONSTER};
use zs_protocol::summon_wire::OBJ_ID_ANIMUS;

use crate::battle::{dist_3d, dist_flat, Unit, OBJ_ID_PLAYER};
use crate::effect_param::state;
use crate::monster::CMonster;
use crate::monster_ai::{mood, msg, next_state, node, AggroKey, Provocation, Rival};
use crate::{CMainThread, ClientGateCommand};

/// Radius of `GetBonusInAreaAggro`.
const NEAR_AGGRO: f32 = 80.0;
/// `SearchNearPlayer` never looks further (`.c:153385`).
const MAX_SIGHT: f32 = 300.0;
/// Most monsters that `SearchNearMonster` returns to its callers.
const HELPERS: usize = 20;
/// Depth of a way around walls (`SearchPathA`, `.c:152080`).
const PATH_DEPTH: usize = 16;
/// `Have` 28: the character angers monsters more.
const HAVE_ANGER: usize = 28;
/// Every monster of an open world block goes home after ten to twelve minutes alone.
const LIFE_MS: u64 = 600_000;
/// Side of one cell of [`MonsterGrid`].
const CELL: f32 = 200.0;
/// How old the grid may be; a monster walks less than [`GRID_SLACK`] in that time.
const GRID_MS: u64 = 500;
const GRID_SLACK: f32 = 60.0;

/// `EmotionType` (`.c:150950` area): chance in percent to get angrier, per emotion type and mood.
const ANGER_CHANCE: [[u32; 5]; 10] = [
    [99, 75, 75, 75, 50],
    [99, 75, 50, 25, 50],
    [99, 50, 50, 50, 50],
    [99, 25, 50, 75, 50],
    [99, 25, 25, 25, 50],
    [100, 75, 75, 75, 50],
    [100, 75, 50, 25, 50],
    [100, 50, 50, 50, 50],
    [100, 25, 50, 75, 50],
    [100, 25, 25, 25, 50],
];

/// What makes a monster say something (`CheckEventEmotionPresentation`).
pub(crate) mod say {
    pub const FOUND: u8 = 1;
    pub const CALLS: u8 = 2;
    pub const HELPS: u8 = 3;
    pub const SICK: u8 = 4;
    pub const CURSED: u8 = 5;
    pub const CASTS: u8 = 6;
    pub const NEW_TARGET: u8 = 7;
    pub const DIES: u8 = 8;
    pub const HIT_FIRST: u8 = 9;
    pub const NEW_TOP: u8 = 10;
}

/// Monsters by place, so that nobody has to look through all of them.
#[derive(Debug, Clone, Default)]
pub(crate) struct MonsterGrid {
    built_ms: Option<u64>,
    cells: HashMap<(u16, u16, i32, i32), Vec<u16>>,
}

fn cell(v: f32) -> i32 {
    (v / CELL).floor() as i32
}

/// `GetYAngle` in radians: sine and cosine point from `to` back to `from`.
fn y_angle(from: [f32; 3], to: [f32; 3]) -> f32 {
    (from[0] - to[0]).atan2(from[2] - to[2])
}

/// `len` further in the direction of [`y_angle`].
fn step_along(from: [f32; 3], angle: f32, len: f32) -> [f32; 3] {
    [from[0] - angle.sin() * len, from[1], from[2] - angle.cos() * len]
}

/// `CMonster::GetYAngleByte` (`.c:146950` area).
pub(crate) fn y_angle_byte(from: [f32; 3], to: [f32; 3]) -> u8 {
    let turn = y_angle(from, to) / std::f32::consts::TAU;
    (turn.rem_euclid(1.0) * 255.0) as u8
}

impl CMonster {
    pub(crate) fn looks_to(&mut self, at: [f32; 3]) {
        let d: [f32; 3] = std::array::from_fn(|i| at[i] - self.m_fCurPos[i]);
        let len = (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]).sqrt();
        if len > 0.0 {
            let sight = self.m_Row.m_fViewExt;
            self.m_fLookAtPos = std::array::from_fn(|i| self.m_fCurPos[i] + d[i] / len * sight);
            self.m_byYAngle = y_angle_byte(self.m_fCurPos, self.m_fLookAtPos);
        }
    }

    /// Native: `CMonsterHelper::IsInSector` (`.c:153296`): the distance when `point` is in sight,
    /// seen from `eye`.
    fn in_sight(&self, eye: [f32; 3], point: [f32; 3], radius: f32) -> Option<f32> {
        let mut look = self.m_fLookAtPos;
        if (eye[0], eye[2]) == (look[0], look[2]) {
            look[2] = eye[2] + 1.0;
        }
        let a: [f32; 3] = std::array::from_fn(|i| point[i] - eye[i]);
        let b: [f32; 3] = std::array::from_fn(|i| look[i] - eye[i]);
        let len = |v: [f32; 3]| (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]).sqrt();
        let (la, lb) = (len(a), len(b));
        if la > radius {
            return None;
        }
        let cos = if la * lb > 0.0 {
            (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (la * lb)
        } else {
            1.0
        };
        (self.m_Row.m_nViewAngle as f32 / 2.0 > cos.clamp(-1.0, 1.0).acos().to_degrees())
            .then_some(la)
    }

    /// Native: `CMonster::IsViewArea` (`.c:146540`): the eye is three units behind the monster.
    pub(crate) fn sees(&self, point: [f32; 3]) -> bool {
        let d: [f32; 3] = std::array::from_fn(|i| self.m_fLookAtPos[i] - self.m_fCurPos[i]);
        let len = (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]).sqrt().max(f32::EPSILON);
        let eye = std::array::from_fn(|i| self.m_fCurPos[i] - d[i] / len * 3.0);
        self.in_sight(eye, point, self.m_Row.m_fViewExt).is_some()
    }

    pub(crate) fn mood(&self, at: usize) -> u8 {
        self.m_Mind.state[at]
    }

    /// `m_nCommonStateChunk` bit 0: runs instead of walking.
    pub(crate) fn runs(&self) -> bool {
        self.mood(node::EMOTION) > mood::CALM
    }
}

impl CMainThread {
    fn mob(&self, m: u16) -> &CMonster {
        &self.monsters[usize::from(m)]
    }

    fn mob_mut(&mut self, m: u16) -> &mut CMonster {
        &mut self.monsters[usize::from(m)]
    }

    fn now_i64(&self) -> i64 {
        self.now_ms() as i64
    }

    fn percent(&mut self) -> i32 {
        self.m_CombatRng.next_range_u32(100) as i32
    }

    /// The living character behind a key.
    pub(crate) fn alive(&self, key: AggroKey) -> Option<Unit> {
        self.unit(key.0, key.1).filter(|u| u.serial == key.2)
    }

    pub(crate) fn mob_key(&self, m: u16) -> AggroKey {
        (OBJ_ID_MONSTER, m, self.mob(m).m_dwObjSerial)
    }

    /// Whom the monster hunts, if still alive.
    pub(crate) fn prey(&self, m: u16) -> Option<Unit> {
        self.alive(self.mob(m).m_Target?)
    }

    // ---------------------------------------------------------------- aggro

    /// Native: `CMonsterAggroMgr::SetAggro` (`.c:155440`).
    pub(crate) fn anger_monster(
        &mut self,
        m: u16,
        by: &Unit,
        damage: i32,
        what: Provocation,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_MONSTER, m) else { return };
        if !self.can_be_damaged(&me, by) || self.alive((by.id, by.index, by.serial)).is_none() {
            return;
        }
        let role = match by.id {
            OBJ_ID_ANIMUS => self.animus[usize::from(by.index)].m_byRole,
            _ => 0,
        };
        let points = self.m_Anger.points(self.data_tables.as_deref(), by.id, role, what);
        let more = match by.id {
            OBJ_ID_PLAYER => self.players[usize::from(by.index)].m_EP.have(HAVE_ANGER),
            _ => 0.0,
        };
        let first = self.m_Anger.values[crate::monster_ai::anger::FIRST];
        let mut list = std::mem::take(&mut self.mob_mut(m).m_aggro);
        let who = (by.id, by.index, by.serial);
        list.SetAggro(who, damage, points, first, more, |k| self.alive(k).is_none());
        self.mob_mut(m).m_aggro = list;
        self.show_aggro(m, out);
    }

    /// `CMonsterAggroMgr::Process`.
    fn tick_aggro(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_i64();
        let mob = self.mob_mut(m);
        let (short, forget) = (mob.m_Kind.short_rank_ms(), mob.m_Kind.forget_ms());
        if !mob.m_aggro.Process(now, short, forget) {
            return;
        }
        let pos = mob.m_fCurPos;
        let mut list = std::mem::take(&mut mob.m_aggro);
        let values = self.m_Anger.values;
        let new_top = list.rank(&values, |k| {
            self.alive(k).map(|u| Rival {
                near: dist_flat(pos, u.pos) <= NEAR_AGGRO,
                is_player: u.id == OBJ_ID_PLAYER,
            })
        });
        self.mob_mut(m).m_aggro = list;
        if let Some(top) = new_top {
            self.monster_says(m, say::NEW_TOP, Some(top));
            self.monster_provoked(m, top, out);
        }
        self.show_aggro(m, out);
    }

    /// The one on top, if still alive.
    fn top_aggro(&self, m: u16) -> Option<Unit> {
        self.alive(self.mob(m).m_aggro.GetTopAggroCharacter()?)
    }

    /// `[13, 99]` for game masters who select the monster and are on its list
    /// (`SendChangeAggroData`, `.c:155840`, and `.c:109430`).
    fn show_aggro(&self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        let watches = |n: &crate::monster_ai::CAggroNode| {
            n.who.0 == OBJ_ID_PLAYER
                && self.users.get(usize::from(n.who.1)).is_some_and(|u| u.m_byUserDgr >= 3)
                && self.players[usize::from(n.who.1)].targets_monster(m, mob.m_dwObjSerial)
        };
        let watchers: Vec<u16> =
            mob.m_aggro.nodes().iter().filter(|n| watches(n)).map(|n| n.who.1).collect();
        if watchers.is_empty() {
            return;
        }
        let mut body = mob.m_dwObjSerial.to_le_bytes().to_vec();
        for i in 0..crate::monster_ai::MAX_AGGRO_NODES {
            let node = mob.m_aggro.nodes().get(i).filter(|n| self.alive(n.who).is_some());
            let Some(n) = node else {
                body.extend([0; 45]);
                continue;
            };
            let name = match n.who.0 {
                OBJ_ID_PLAYER => self.players[usize::from(n.who.1)].m_wszAvatorName.clone(),
                OBJ_ID_ANIMUS => {
                    format!("[AniMaster:{}]", self.players[usize::from(n.who.1)].m_wszAvatorName)
                }
                _ => String::new(),
            };
            let mut raw = [0u8; 32];
            for (to, from) in raw.iter_mut().take(31).zip(name.bytes()) {
                *to = from;
            }
            body.push(1);
            body.extend(raw);
            [n.aggro, n.damage, n.king_power].iter().for_each(|v| body.extend(v.to_le_bytes()));
        }
        let left = mob.m_aggro.next_rank_in(self.now_i64(), mob.m_Kind.short_rank_ms());
        body.extend((left as f32 / 1000.0).to_le_bytes());
        let frame = RfFrame::new(13, 99, body);
        watchers.into_iter().for_each(|slot| Self::send_to(out, slot, frame.clone()));
    }

    /// `CMonster::ConvertTargetPlayer` (`.c:144613`, 3 seconds) and `FixTargetWhile`
    /// (`.c:146670`, 5 seconds): it hunts this one now, whatever the others did.
    pub(crate) fn turn_monster(
        &mut self,
        m: u16,
        to: &Unit,
        hold_ms: i64,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let key = (to.id, to.index, to.serial);
        self.mob_mut(m).m_Target = None;
        self.anger_monster(m, to, 0, Provocation::None, out);
        self.mob_mut(m).m_aggro.make_top(key);
        self.monster_says(m, say::NEW_TARGET, Some(key));
        self.monster_provoked(m, key, out);
        self.set_attack_target(m, key, out);
        let now = self.now_i64();
        self.mob_mut(m).m_aggro.ShortRankDelay(now, hold_ms);
    }

    // ------------------------------------------------------------- messages

    /// Native: `UsStateTBL::OnMsgProc`: moves one part to its next state and does what belongs to
    /// it.
    pub(crate) fn tell_monster(
        &mut self,
        m: u16,
        at: usize,
        message: u8,
        who: Option<AggroKey>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mind = &mut self.mob_mut(m).m_Mind;
        let Some(next) = next_state(at, mind.state[at], message) else { return };
        mind.state[at] = next;
        match (at, message) {
            (node::SEARCH, msg::FOUND) => self.on_found(m, who, out),
            (node::SEARCH, msg::LOST) => self.on_lost(m, out),
            (node::MOVE, msg::STOP) => self.stop_monster(m, out),
            (node::ACTION, _) => self.on_action(m, next),
            (node::EMOTION, _) => self.on_emotion(m, next, out),
            (node::CONDITION, _) if next == mood::SICK => self.monster_says(m, say::SICK, None),
            (node::ASSIST, _) => self.on_assist(m, next, who, out),
            _ => {}
        }
    }

    /// `Atp_Searched_Handler` (`.c:150060`).
    fn on_found(&mut self, m: u16, who: Option<AggroKey>, out: &mut Vec<ClientGateCommand>) {
        self.tell_monster(m, node::SEARCH, msg::SEARCH_OFF, None, out);
        let Some(who) = who.filter(|w| self.mob(m).m_Target != Some(*w)) else { return };
        self.set_attack_target(m, who, out);
        self.tell_monster(m, node::ACTION, msg::FOUND, None, out);
        if self.mob(m).mood(node::EMOTION) == mood::CALM {
            self.tell_monster(m, node::EMOTION, msg::MORE_UPSET, None, out);
        }
    }

    /// `CMonster::SetAttackTarget` (`.c:144560` area).
    fn set_attack_target(&mut self, m: u16, who: AggroKey, out: &mut Vec<ClientGateCommand>) {
        if self.mob(m).m_Target.is_some_and(|old| old != who) {
            self.monster_says(m, say::NEW_TARGET, Some(who));
        }
        self.set_monster_target(m, Some(who), out);
    }

    /// `Atp_Lost_Handler` (`.c:150120`).
    fn on_lost(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        self.set_monster_target(m, None, out);
        let now = self.now_i64();
        let mob = self.mob_mut(m);
        let short = mob.m_Kind.short_rank_ms();
        mob.m_aggro.ResetAggro(now, short);
        self.tell_monster(m, node::MOVE, msg::STOP, None, out);
        self.tell_monster(m, node::ACTION, msg::LOST, None, out);
        let friend = self.mob(m).m_Mind.helps.and_then(|f| self.alive(f));
        if let Some(target) = friend.and_then(|f| self.mob(f.index).m_Target) {
            self.tell_monster(m, node::SEARCH, msg::FOUND, Some(target), out);
        }
        self.tell_monster(m, node::HELP, msg::NO_HELP, None, out);
    }

    /// `Action_Change_Handler` (`.c:150440`).
    fn on_action(&mut self, m: u16, next: u8) {
        let now = self.now_i64();
        let (a, b) = (self.m_CombatRng.next_range_u32(20), self.m_CombatRng.next_range_u32(40));
        let mob = self.mob_mut(m);
        let wait = mob.m_Kind.row.m_fWaitTime;
        mob.m_Mind.wait_ms[node::ACTION] = match next {
            mood::WAIT => (wait + (50 * a) as f32 + 3000.0) as u32,
            mood::PATROL => (wait + 500.0 + (50 * b) as f32) as u32,
            _ => 500,
        };
        if next == mood::ATTACK {
            mob.m_bCombat = true;
            mob.m_Mind.battle_since = now;
        } else {
            mob.m_bCombat = false;
            mob.m_aggro.Init();
        }
    }

    /// `Emotion_OnChange` (`.c:151480` area).
    fn on_emotion(&mut self, m: u16, next: u8, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob_mut(m);
        let lasts = mob.m_Kind.row.m_fEmoImpStdTime.max(0.0) as u32;
        match next {
            mood::CALM => self.tell_monster(m, node::SEARCH, msg::LOST, None, out),
            mood::UPSET => mob.m_Mind.wait_ms[node::EMOTION] = 30_000,
            _ => mob.m_Mind.wait_ms[node::EMOTION] = lasts,
        }
    }

    /// `Assist_OnChange` (`.c:151620` area).
    fn on_assist(
        &mut self,
        m: u16,
        next: u8,
        who: Option<AggroKey>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mind = &mut self.mob_mut(m).m_Mind;
        mind.helps = who.filter(|_| next == mood::HELPING);
        mind.wait_ms[node::ASSIST] = if next == mood::ALONE { 7000 } else { 30_000 };
        if next != mood::HELPING {
            return;
        }
        let friend = who.and_then(|f| self.alive(f));
        if let Some(target) = friend.and_then(|f| self.mob(f.index).m_Target) {
            self.tell_monster(m, node::SEARCH, msg::FOUND, Some(target), out);
        }
        self.monster_says(m, say::HELPS, None);
    }

    /// `OnDfExternCallFun` with event 0 (`.c:151790`): somebody is worth hunting.
    pub(crate) fn monster_provoked(
        &mut self,
        m: u16,
        who: AggroKey,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let (Some(me), Some(by)) = (self.unit(OBJ_ID_MONSTER, m), self.alive(who)) else { return };
        if !self.can_be_damaged(&me, &by) {
            return;
        }
        self.tell_monster(m, node::ASSIST, msg::FREE, None, out);
        if let Some(target) = self.mob(m).m_Target {
            match self.top_aggro(m).map(|u| (u.id, u.index, u.serial)) {
                Some(top) if top != target => {
                    self.tell_monster(m, node::SEARCH, msg::FOUND, Some(top), out);
                }
                _ => {
                    if self.gets_angrier(m) {
                        self.tell_monster(m, node::EMOTION, msg::MORE_UPSET, None, out);
                    }
                }
            }
        } else {
            self.tell_monster(m, node::SEARCH, msg::FOUND, Some(who), out);
            self.monster_says(m, say::HIT_FIRST, None);
        }
        self.call_family(m, out);
        self.tell_monster(m, node::HELP, msg::CALL_HELP, None, out);
    }

    /// `DfAIMgr::CheckEmotionBad`.
    fn gets_angrier(&mut self, m: u16) -> bool {
        let mob = self.mob(m);
        let row = ANGER_CHANCE.get((mob.m_Kind.row.m_fEmoType as usize).wrapping_sub(1));
        let mood = usize::from(mob.mood(node::EMOTION) - mood::CALM);
        let chance = row.and_then(|r| r.get(mood)).copied().unwrap_or(0);
        self.percent() <= chance as i32
    }

    /// `OnDfExternCallFun` with event 1: another monster asks for help.
    pub(crate) fn monster_asked(&mut self, m: u16, by: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        if !mob.m_bLive || mob.m_Target.is_some() || mob.mood(node::ASSIST) != mood::FREE {
            return;
        }
        let chance = mob.m_Kind.row.m_nAsitAptRate;
        if chance > self.percent() {
            let by = self.mob_key(by);
            self.tell_monster(m, node::ASSIST, msg::HELP, Some(by), out);
        }
    }

    // ---------------------------------------------------------------- loops

    /// `Us_HFSM::OnProcess`: every part acts when its time is over. The seventh part, moving, has
    /// a loop too, but the original only runs through the first six (`.c:156280`).
    fn tick_mind(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_i64();
        let serial = self.mob(m).m_dwObjSerial;
        for at in node::SEARCH..=node::ACTION {
            let mind = &self.mob(m).m_Mind;
            if now - mind.last[at] < i64::from(mind.wait_ms[at]) {
                continue;
            }
            match (at, mind.state[at]) {
                (node::SEARCH, mood::SEARCH_ON) => self.look_for_prey(m, out),
                (node::HELP, 3) => self.call_for_help(m, out),
                (node::EMOTION, _) => self.calm_down(m, out),
                (node::CONDITION, _) => self.check_health(m, out),
                (node::ASSIST, mood::HELPING | mood::ALONE) => {
                    self.tell_monster(m, node::ASSIST, msg::FREE, None, out);
                }
                (node::ACTION, mood::WAIT) => {
                    self.tell_monster(m, node::ACTION, msg::PATROL, None, out);
                }
                (node::ACTION, mood::PATROL) => self.patrol(m, out),
                (node::ACTION, mood::ATTACK) => self.hunt(m, out),
                _ => {}
            }
            let mob = self.mob_mut(m);
            if !mob.m_bLive || mob.m_dwObjSerial != serial {
                return;
            }
            mob.m_Mind.last[at] = now;
        }
    }

    /// `Atp_SearchStart` (`.c:150015`).
    fn look_for_prey(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let kind = &self.mob(m).m_Kind;
        if !kind.attacks_first() {
            return;
        }
        let taste = kind.row.m_nOffensiveType;
        if let Some(u) = self.near_prey(m, taste) {
            let who = (u.id, u.index, u.serial);
            self.monster_says(m, say::FOUND, None);
            self.tell_monster(m, node::SEARCH, msg::FOUND, Some(who), out);
        }
    }

    /// `Mon_SearchStart` (`.c:150190`).
    fn call_for_help(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        if self.prey(m).is_none() || mob.mood(node::ASSIST) != mood::FREE {
            return;
        }
        let (rate, most) = (mob.m_Kind.row.m_nAsitReqRate, mob.m_Kind.row.m_nPincerCnt);
        self.call_family(m, out);
        if rate <= self.percent() {
            return;
        }
        let mut friends = self.near_monsters(m, false);
        friends.truncate(most.max(0) as usize);
        for &f in &friends {
            self.monster_asked(f, m, out);
            self.monster_says(m, say::CALLS, None);
        }
        if !friends.is_empty() {
            self.tell_monster(m, node::HELP, msg::NO_HELP, None, out);
        }
    }

    /// `Emotion_OnLoop` (`.c:151440` area).
    fn calm_down(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        if mob.mood(node::EMOTION) == mood::UPSET {
            let Some(prey) = self.prey(m) else { return };
            if dist_3d(mob.m_fCurPos, prey.pos) < self.lost_distance() {
                let lasts = mob.m_Kind.row.m_fEmoImpStdTime.max(0.0) as u32;
                self.mob_mut(m).m_Mind.wait_ms[node::EMOTION] = lasts;
                return;
            }
        }
        self.tell_monster(m, node::EMOTION, msg::LESS_UPSET, None, out);
    }

    /// `Condition_OnLoop` (`.c:150700`).
    fn check_health(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob_mut(m);
        let row = &mob.m_Kind.row;
        let left = mob.m_dwHP as f32 / mob.m_dwMaxHP.max(1) as f32 * 100.0;
        let (health, wait) = if mob.m_dwHP == mob.m_dwMaxHP {
            (0, 10_000)
        } else if left > row.m_fGoodToOrd {
            (1, 10_000)
        } else if left > row.m_fOrdToBad {
            (2, 10_000)
        } else if left > row.m_fBadToWorse {
            (3, 10_000)
        } else {
            (4, 2000)
        };
        mob.m_Mind.wait_ms[node::CONDITION] = wait;
        self.tell_monster(m, node::CONDITION, msg::HEALTH + health, None, out);
    }

    /// `Action_Patrol_OnLoop` (`.c:150530`).
    fn patrol(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        if self.mob(m).mood(node::SEARCH) == mood::SEARCH_OFF {
            self.tell_monster(m, node::SEARCH, msg::SEARCH_ON, None, out);
        }
        if self.mob(m).m_bMove || self.leaves_area(m, false, out) {
            return;
        }
        if !self.keeps_distance(m, out) {
            if let Some(to) = self.patrol_point(m) {
                self.send_monster_to(m, to, out);
            }
        }
        self.tell_monster(m, node::EMOTION, msg::LESS_UPSET, None, out);
    }

    /// `Action_Attack_OnLoop` (`.c:150600`).
    fn hunt(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        let map = mob.m_wMapIndex;
        let prey = self.prey(m).filter(|p| {
            p.map == map && !(p.id == OBJ_ID_PLAYER && self.is_unseen(p.index))
        });
        let wait = match prey {
            None => {
                self.tell_monster(m, node::SEARCH, msg::LOST, None, out);
                500
            }
            Some(_) if self.leaves_area(m, true, out) => return,
            Some(prey) => {
                let far = dist_3d(self.mob(m).m_fCurPos, prey.pos) > self.lost_distance();
                if far && self.top_aggro(m).is_none() {
                    self.tell_monster(m, node::SEARCH, msg::LOST, None, out);
                    500
                } else if self.monster_strikes(m, out) {
                    self.tell_monster(m, node::MOVE, msg::STOP, None, out);
                    (self.mob(m).m_Kind.row.m_fAttMoTime1 + 500.0).max(0.0) as u32
                } else {
                    self.chase(m, &prey, out);
                    500
                }
            }
        };
        self.mob_mut(m).m_Mind.wait_ms[node::ACTION] = wait;
    }

    /// `MonsterLostTargetDistance`.
    fn lost_distance(&self) -> f32 {
        self.data_tables
            .as_deref()
            .map_or(430.0, |t| t.monster_set_ini.MonsterLostTargetDistance)
    }

    // ------------------------------------------------------------- movement

    /// `CCharacter::SendMsg_BreakStop` (`.c:165331`).
    fn send_break_stop(&self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        let mut body = vec![OBJ_ID_MONSTER];
        body.extend(mob.m_dwObjSerial.to_le_bytes());
        let pos = float_to_short3(mob.m_fCurPos);
        body.extend(pos.iter().flat_map(|v| v.to_le_bytes()));
        self.report_monster(m, RfFrame::new(4, 30, body), out);
    }

    /// `Mv_Stop_Handler` (`.c:150205`).
    fn stop_monster(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let mob = self.mob_mut(m);
        if mob.m_bMove || now < mob.m_u64StunUntilMs {
            mob.stand();
            self.send_break_stop(m, out);
        }
        self.mob_mut(m).m_Mind.path.clear();
    }

    /// `DfAIMgr::ChangeTargetPos` (`.c:150150`) with `CCharacter::SetTarPos` (`.c:162440`): up to
    /// the first wall.
    pub(crate) fn send_monster_to(&mut self, m: u16, to: [f32; 3], out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        let (cur, before) = (mob.m_fCurPos, mob.m_fTarPos);
        let Some(map) = self.maps.get(usize::from(mob.m_wMapIndex)).filter(|map| map.IsMapIn(to))
        else {
            return;
        };
        if mob.effect_state(state::NO_MOVE) {
            return;
        }
        let bsp = &map.m_Bsp;
        let mut reach = to;
        if bsp.m_bLoadedEbp && !bsp.CanYouGoThere(cur, to) {
            reach = bsp.path_cross(cur, to, 0, 0).pos;
            reach[1] = cur[1];
        }
        let key = self.mob_key(m);
        self.m_AroundSlots.remove(&key);
        let mob = self.mob_mut(m);
        mob.m_fTarPos = reach;
        mob.m_bMove = true;
        let turned = (before[0] - to[0]).abs() >= 5.0 || (before[2] - to[2]).abs() >= 5.0;
        if cur != reach && turned {
            let frame = _monster_move_zocl {
                dwSerial: mob.m_dwObjSerial,
                zCur: float_to_short3(cur),
                zTar: [reach[0] as i16, reach[2] as i16],
            }
            .encode();
            self.report_monster(m, frame, out);
        }
        self.tell_monster(m, node::MOVE, msg::GO, None, out);
    }

    /// Native: `CCharacter::Move` (`.c:162334`): `R3GetLoopTime() * 15 * speed` units per frame.
    /// The client moves the monster with the same formula.
    pub(crate) fn walk_monster(&mut self, m: u16) {
        let dt = self.cfg.tick_interval_ms as f32 / 1000.0;
        let mob = &mut self.monsters[usize::from(m)];
        let cur = mob.m_fCurPos;
        let step = mob.move_speed() * 15.0 * dt;
        let left = dist_flat(cur, mob.m_fTarPos).trunc();
        let arrives = step >= left;
        let mut next = if arrives {
            mob.m_fTarPos
        } else {
            step_along(cur, y_angle(cur, mob.m_fTarPos), step)
        };
        next[1] = cur[1];
        if let Some(map) = self.maps.get(usize::from(mob.m_wMapIndex)) {
            if let Some(y) = map.m_Bsp.GetNextYposForServer(cur, next).filter(|_| map.m_Bsp.m_bLoaded)
            {
                next[1] = y;
            }
        }
        mob.m_fOldPos = cur;
        mob.m_fCurPos = next;
        if arrives {
            mob.stand();
        }
        if (cur[0], cur[2]) != (next[0], next[2]) {
            let ahead = std::array::from_fn(|i| next[i] * 2.0 - cur[i]);
            mob.looks_to(ahead);
        }
    }

    /// `DfAIMgr::SearchCharacterPath` (`.c:151350`).
    fn chase(&mut self, m: u16, prey: &Unit, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob(m);
        if !mob.m_Mind.path.is_empty() && mob.m_bMove {
            return;
        }
        let (cur, map) = (mob.m_fCurPos, mob.m_wMapIndex);
        let to = if let Some(goes_to) = self.walks_to(prey) {
            // `SearchTargetMovePos_MovingTarget`: a little ahead of it.
            let near = mob.m_fAttExt * 0.7;
            if near >= dist_flat(prey.pos, cur) && near >= 1.0 {
                return;
            }
            let angle = (goes_to[2] - prey.pos[2]).atan2(goes_to[0] - prey.pos[0]);
            [prey.pos[0] + angle.cos() * 50.0, prey.pos[1], prey.pos[2] + angle.sin() * 50.0]
        } else {
            let Some(to) = self.place_around(m, prey) else {
                self.mob_mut(m).m_Mind.path.clear();
                return;
            };
            to
        };
        if self.line_is_free(map, cur, to) {
            self.send_monster_to(m, to, out);
            self.mob_mut(m).m_Mind.path.clear();
            return;
        }
        let bsp = match self.maps.get(usize::from(map)) {
            Some(map) => &map.m_Bsp,
            None => return,
        };
        let way = |to| {
            if bsp.CanYouGoThere(cur, to) {
                Some(vec![to])
            } else {
                bsp.GetPathFind(cur, to, PATH_DEPTH).ok()
            }
        };
        let found = way(to).filter(|p| p.len() >= 2).or_else(|| way(prey.pos));
        let mut path = found.unwrap_or_default();
        let first = (!path.is_empty()).then(|| path.remove(0));
        self.mob_mut(m).m_Mind.path = path;
        if let Some(first) = first {
            self.send_monster_to(m, first, out);
        }
    }

    /// Where a walking character goes to.
    fn walks_to(&self, u: &Unit) -> Option<[f32; 3]> {
        let i = usize::from(u.index);
        match u.id {
            OBJ_ID_PLAYER => {
                let p = &self.players[i];
                p.m_bMove.then_some(p.m_fTarPos)
            }
            OBJ_ID_MONSTER => {
                let m = &self.monsters[i];
                m.m_bMove.then_some(m.m_fTarPos)
            }
            OBJ_ID_ANIMUS => self.animus[i].walks_to(),
            _ => None,
        }
    }

    pub(crate) fn unit_moves(&self, u: &Unit) -> bool {
        self.walks_to(u).is_some()
    }

    /// `SearchTargetMovePos_StopTarget` (`.c:153860`): five places around a standing character,
    /// so that the hunters do not stand on each other.
    fn place_around(&mut self, m: u16, prey: &Unit) -> Option<[f32; 3]> {
        const PLACES: usize = 5;
        let mob = self.mob(m);
        let (cur, map) = (mob.m_fCurPos, mob.m_wMapIndex);
        let d = mob.m_fAttExt * 0.8;
        if d >= dist_3d(prey.pos, cur) && d >= 1.0 {
            return None;
        }
        let at = |angle: f32| {
            let (x, z) = ((angle.cos() * d).trunc(), (angle.sin() * d).trunc());
            [prey.pos[0] + x, prey.pos[1], prey.pos[2] + z]
        };
        let turn = std::f32::consts::TAU;
        let place = |i: usize| at(turn * (i + 1) as f32 / PLACES as f32);
        let angle = (cur[2] - prey.pos[2]).atan2(cur[0] - prey.pos[0]);
        let first = (angle / turn * 5.0 + 0.5) as i32 - 1;
        let first = usize::try_from(first).unwrap_or(4).min(4);

        let who = (prey.id, prey.index, prey.serial);
        let me = self.mob_key(m);
        let mut around = self.m_AroundSlots.remove(&who).unwrap_or_default();
        for slot in &mut around {
            // Also those who died or found something else.
            if slot.is_some_and(|s| s == me || self.alive(s).is_none()) {
                *slot = None;
            }
        }
        let free = (0..PLACES)
            .flat_map(|i| [(first + i) % PLACES, (first + PLACES - i) % PLACES])
            .find(|&i| around[i].is_none() && self.line_is_free(map, cur, place(i)));
        if let Some(i) = free {
            around[i] = Some(me);
        }
        self.m_AroundSlots.insert(who, around);
        Some(free.map(place).unwrap_or_else(|| at(angle)))
    }

    /// `CMonsterHelper::SearchPatrolMovePos` (`.c:153960`).
    fn patrol_point(&mut self, m: u16) -> Option<[f32; 3]> {
        let mob = self.mob(m);
        if mob.m_Home.rotates || mob.m_bMove {
            return None;
        }
        let (cur, map, width) = (mob.m_fCurPos, mob.m_wMapIndex, mob.m_fWidth);
        let row = &mob.m_Kind.row;
        let (least, more) = (row.m_nMinMoveDistance, row.m_nMaxMoveDistance - row.m_nMinMoveDistance);
        let parent = self.parent_of(m).map(|p| (self.mob(p).m_fCurPos, self.mob(p).m_fWidth));
        let dummy = mob.m_Home.dummy.clone().filter(|_| parent.is_none());
        for tries in 0..5 {
            let to = if let Some(dummy) = &dummy {
                let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
                self.maps.get(usize::from(map))?.rand_pos_in(dummy, a, b)
            } else {
                let angle = self.m_CombatRng.next_f32() * std::f32::consts::TAU;
                let extra = if more > 0 { self.m_CombatRng.next_range_u32(more as u32) } else { 0 };
                let range = least as f32 + extra as f32;
                if range <= 2.0 {
                    return None;
                }
                step_along(cur, angle, range)
            };
            if let Some((home, parent_width)) = parent {
                // A child stays near, or at least does not go further away.
                let next = dist_3d(to, home).trunc();
                if next > width / 2.0 + 100.0 + parent_width / 2.0 && next > dist_3d(cur, home).trunc()
                {
                    continue;
                }
            }
            // The last try ends at the wall, see `send_monster_to`.
            if tries == 4 || self.line_is_free(map, cur, to) {
                return Some(to);
            }
        }
        None
    }

    /// `DfAIMgr::CheckAlienation` (`.c:150399`): steps away from a monster that is too close.
    fn keeps_distance(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) -> bool {
        let mob = self.mob(m);
        if mob.m_Kind.row.m_nMobAlienation == 0 || mob.m_Home.rotates || self.parent_of(m).is_some() {
            return false;
        }
        let gap = (mob.m_fWidth / 2.0 + 20.0).trunc();
        let cur = mob.m_fCurPos;
        let near = self
            .monsters_around(m, gap)
            .into_iter()
            .map(|o| self.mob(o).m_fCurPos)
            .filter(|p| (p[1] - cur[1]).abs() <= 50.0)
            .min_by(|a, b| dist_flat(cur, *a).total_cmp(&dist_flat(cur, *b)));
        let Some(near) = near else { return false };
        let away = y_angle(cur, near) + std::f32::consts::PI;
        self.send_monster_to(m, step_along(cur, away, gap), out);
        true
    }

    /// `DfAIMgr::CheckMonArea_N_ChangeState` (`.c:151450`): too far from home or from its parent.
    /// `true`: it does nothing else now.
    fn leaves_area(&mut self, m: u16, attacks: bool, out: &mut Vec<ClientGateCommand>) -> bool {
        let mob = self.mob(m);
        let (cur, home, map) = (mob.m_fCurPos, mob.m_fSpawnPos, mob.m_wMapIndex);
        let from_home = dist_3d(home, cur).trunc();
        let free = |to| self.line_is_free(map, cur, to);
        if mob.m_Home.rotates && !attacks {
            if from_home > 5.0 {
                if free(home) {
                    self.goes_back(m, home, false, out);
                } else {
                    self.transport_monster(m, home, out);
                }
                return true;
            }
        } else if mob.m_bMonsterCondition == 1 {
            let area = mob.m_Kind.row.m_nMinMoveArea as f32;
            if from_home > 2.0 * area {
                self.transport_monster(m, home, out);
                return true;
            }
            if from_home <= area {
                return false;
            }
            if attacks {
                self.tell_monster(m, node::ASSIST, msg::ALONE, None, out);
                self.transport_monster(m, home, out);
                self.set_monster_target(m, None, out);
                self.tell_monster(m, node::ACTION, msg::PATROL, None, out);
            } else {
                self.goes_back(m, home, true, out);
            }
            return true;
        } else if let Some(parent) = self.parent_of(m) {
            let to = self.mob(parent).m_fCurPos;
            let far = dist_3d(to, cur).trunc();
            if attacks {
                if far > 300.0 {
                    self.leave_parent(m);
                    self.dismiss_monster(m, 15_000);
                    return true;
                }
            } else if far > mob.m_Kind.row.m_nGuardingArea as f32 {
                let noise = 50.0 - self.m_CombatRng.next_range_u32(100) as f32;
                let probe = step_along(cur, y_angle(cur, to), far + noise);
                if self.line_is_free(map, cur, probe) {
                    self.goes_back(m, to, true, out);
                    return true;
                }
            }
        } else if !attacks {
            if from_home > 200.0 {
                if free(home) {
                    self.goes_back(m, home, true, out);
                    return true;
                }
                if from_home > 400.0 {
                    self.transport_monster(m, home, out);
                    return true;
                }
            } else if (150.0..200.0).contains(&from_home) && free(home) {
                self.goes_back(m, home, false, out);
                return true;
            }
        }
        false
    }

    fn goes_back(&mut self, m: u16, to: [f32; 3], runs: bool, out: &mut Vec<ClientGateCommand>) {
        if runs {
            self.tell_monster(m, node::EMOTION, msg::MORE_UPSET, None, out);
            let mob = self.mob_mut(m);
            let lasts = mob.m_Kind.row.m_fEmoImpStdTime.max(0.0) as u32;
            mob.m_Mind.wait_ms[node::EMOTION] = lasts;
        } else {
            self.tell_monster(m, node::EMOTION, msg::LESS_UPSET, None, out);
        }
        self.send_monster_to(m, to, out);
    }

    // -------------------------------------------------------------- senses

    /// Monsters of the same map and layer within `range` (flat), without itself.
    pub(crate) fn monsters_around(&mut self, m: u16, range: f32) -> Vec<u16> {
        let now = self.now_ms();
        if self.m_MonsterGrid.built_ms.is_none_or(|t| now >= t + GRID_MS) {
            let mut cells = std::mem::take(&mut self.m_MonsterGrid.cells);
            cells.retain(|_, list| {
                let used = !list.is_empty();
                list.clear();
                used
            });
            for &s in &self.active_monster_slots {
                let mob = self.mob(s);
                let at = (cell(mob.m_fCurPos[0]), cell(mob.m_fCurPos[2]));
                cells.entry((mob.m_wMapIndex, mob.m_wMapLayer, at.0, at.1)).or_default().push(s);
            }
            self.m_MonsterGrid = MonsterGrid { built_ms: Some(now), cells };
        }
        let mob = self.mob(m);
        let (pos, map, layer) = (mob.m_fCurPos, mob.m_wMapIndex, mob.m_wMapLayer);
        let reach = range + GRID_SLACK;
        let mut found = Vec::new();
        for x in cell(pos[0] - reach)..=cell(pos[0] + reach) {
            for z in cell(pos[2] - reach)..=cell(pos[2] + reach) {
                let list = self.m_MonsterGrid.cells.get(&(map, layer, x, z));
                found.extend(list.into_iter().flatten().copied().filter(|&o| {
                    let other = self.mob(o);
                    o != m
                        && other.m_bLive
                        && (other.m_wMapIndex, other.m_wMapLayer) == (map, layer)
                        && dist_flat(pos, other.m_fCurPos) <= range
                }));
            }
        }
        found
    }

    /// `CMonsterHelper::SearchNearMonster` (`.c:153560`): up to twenty that would help, nearest
    /// first. `busy`: also those that hunt already.
    pub(crate) fn near_monsters(&mut self, m: u16, busy: bool) -> Vec<u16> {
        let mob = self.mob(m);
        if mob.m_Row.m_nRaceCode == 3 {
            return Vec::new();
        }
        let range = mob.m_Kind.row.m_fMRefExt;
        let (pos, map) = (mob.m_fCurPos, mob.m_wMapIndex);
        let (helps, tribe) = (mob.m_Kind.row.m_nAsitType != 0, mob.m_Kind.row.m_nSubRace);
        let enemy_race = self.prey(m).map(|p| i32::from(p.race));
        let gap = |p: [f32; 3]| (p[0] - pos[0]).abs().max((p[2] - pos[2]).abs()).trunc();
        // A square, not a circle.
        let mut near: Vec<(f32, u16)> = self
            .monsters_around(m, range * std::f32::consts::SQRT_2)
            .into_iter()
            .filter_map(|o| {
                let other = self.mob(o);
                let row = &other.m_Kind.row;
                let ok = (busy || other.m_Target.is_none())
                    && (other.m_fCurPos[1] - pos[1]).abs() <= 50.0
                    && enemy_race != Some(other.m_Row.m_nRaceCode)
                    && (helps || row.m_nAsitType != 0 || row.m_nSubRace == tribe)
                    && gap(other.m_fCurPos) <= range;
                ok.then(|| (gap(other.m_fCurPos), o))
            })
            .collect();
        near.sort_by(|a, b| a.0.total_cmp(&b.0));
        near.truncate(HELPERS);
        near.into_iter()
            .map(|(_, o)| o)
            .filter(|&o| self.line_is_free(map, pos, self.mob(o).m_fCurPos))
            .collect()
    }

    /// `CMonsterHelper::SearchNearPlayer` (`.c:153370`). `taste`: `m_nOffensiveType`.
    fn near_prey(&mut self, m: u16, taste: i32) -> Option<Unit> {
        let mob = self.mob(m);
        let pos = mob.m_fCurPos;
        let race = mob.m_Row.m_nRaceCode;
        let radius = mob.m_Row.m_fViewExt.min(MAX_SIGHT);
        let sectors = (radius / 100.0 + 0.5) as usize;
        let (rate, always) = (mob.m_Kind.row.m_fOffensiveRate, mob.m_Kind.row.m_nPreAttRange as f32);
        let near = self.gather_map_aoi(mob.m_wMapIndex, mob.m_wMapLayer, pos);
        if near.count() == 0 {
            return None;
        }
        let map = self.maps.get(usize::from(mob.m_wMapIndex))?;
        let own = map.GetSectorIndex(pos[0], pos[2]);
        let in_rect = |p: [f32; 3]| match (own, map.GetSectorIndex(p[0], p[2])) {
            (Some(a), Some(b)) => a.0.abs_diff(b.0) <= sectors && a.1.abs_diff(b.1) <= sectors,
            _ => false,
        };
        let candidates: Vec<Unit> = near
            .iter_slots()
            .filter_map(|s| self.unit(OBJ_ID_PLAYER, s))
            .filter(|u| {
                in_rect(u.pos)
                    && i32::from(u.race) != race
                    && !self.is_unseen(u.index)
                    && self.can_be_attacked(u, true)
            })
            .collect();
        let mut best: Vec<(f32, Unit)> = Vec::new();
        for u in candidates {
            // `CheckPreAttackRangeTargetAbleCharacter` (`.c:153342`): it may notice somebody
            // behind its back, and always who comes too close.
            let d = dist_3d(pos, u.pos);
            let notice = if always > d { 1.0 } else { (90.0 - d) * 0.001 + rate };
            let roll = self.percent() as f32;
            let seen = if (1.0 - notice) * 100.0 <= roll {
                0.0
            } else {
                match self.mob(m).in_sight(pos, u.pos, radius) {
                    Some(d) => d,
                    None => continue,
                }
            };
            let p = &self.players[usize::from(u.index)];
            let key = match taste {
                1 if p.m_byMoveType != 0 => continue,
                2 if p.m_byModeType != 1 => seen - 100.0,
                2 => continue,
                3 => u.hp as f32,
                4 => -(u.hp as f32),
                5 => -10.0 * p.weapon_param(self.data_tables.as_deref()).ga[1] as f32,
                6 => -(u.level as f32),
                7 => u.level as f32,
                8..=10 if i32::from(u.race) != taste - 8 => continue,
                _ => seen,
            };
            best.push((key, u));
        }
        best.sort_by(|a, b| a.0.total_cmp(&b.0));
        best.truncate(5);
        let map = self.mob(m).m_wMapIndex;
        let found = best.into_iter().map(|b| b.1).find(|u| self.line_is_free(map, pos, u.pos));
        if found.is_some() {
            let now = self.now_ms();
            self.mob_mut(m).m_u64LifeMs = now;
        }
        found
    }

    // -------------------------------------------------------------- speech

    /// `EmotionPresentationChecker::CheckEmotionState` (`.c:155099`): the first text for this
    /// event; nothing new until it was sent.
    pub(crate) fn monster_says(&mut self, m: u16, event: u8, to: Option<AggroKey>) {
        let tick = self.now_ms();
        let mob = self.mob(m);
        if mob.m_Mind.says.is_some() {
            return;
        }
        let Some((_, class, text)) = mob.m_Kind.emotions.iter().find(|e| e.0 == event).copied()
        else {
            return;
        };
        let variant = if class == 0 {
            let messages = self.data_tables.as_deref().map(|t| &t.mob_messages);
            let used = messages.and_then(|l| l.get(usize::from(text))).map_or(1, |l| l.byUsingNum);
            (tick % u64::from(used.max(1))) as u16
        } else {
            0
        };
        let only = to
            .filter(|_| matches!(event, say::NEW_TOP | say::NEW_TARGET))
            .filter(|t| t.0 == OBJ_ID_PLAYER)
            .map(|t| t.1);
        self.mob_mut(m).m_Mind.says = Some((class, text, variant, only));
    }

    /// `CheckEmotionPresentation` (`.c:147140`): `[11, 154]`.
    pub(crate) fn send_monster_text(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob_mut(m);
        let Some((class, text, variant, only)) = mob.m_Mind.says.take() else { return };
        let mut body = mob.m_dwObjSerial.to_le_bytes().to_vec();
        body.push(class);
        body.extend(text.to_le_bytes());
        body.extend(variant.to_le_bytes());
        let frame = RfFrame::new(11, 154, body);
        match only {
            Some(slot) => Self::send_to(out, slot, frame),
            None => self.report_monster(m, frame, out),
        }
    }

    // ---------------------------------------------------------------- tick

    /// `CheckRespawnProcess` (`.c:144875`): who met nobody for ten minutes goes home.
    fn returns_home(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) -> bool {
        let now = self.now_ms();
        let mob = self.mob(m);
        let native = mob.m_spawnerIndex.is_some()
            && mob.m_bMonsterCondition != 1
            && mob.m_Parent.is_none()
            && mob.m_Kind.children.is_empty();
        if !native || now.saturating_sub(mob.m_u64LifeMs) <= mob.m_u64LifeMaxMs {
            return false;
        }
        let (cur, home) = (mob.m_fCurPos, mob.m_fSpawnPos);
        if dist_flat(cur, home) >= 100.0 || (cur[1] - home[1]).abs() >= 50.0 {
            self.transport_monster(m, home, out);
            let mob = self.mob_mut(m);
            mob.m_dwHP = mob.m_dwMaxHP;
            return true;
        }
        self.mob_mut(m).m_u64LifeMs = now;
        false
    }

    pub(crate) fn new_life_ms(&mut self) -> u64 {
        LIFE_MS + 60_000 * u64::from(self.m_CombatRng.next_range_u32(3))
    }

    /// `CheckMonsterRotate` (`.c:147011`): a guard at its place looks the way it should.
    fn turn_back(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        let mob = self.mob_mut(m);
        let looks = mob.m_fStartLookAtPos;
        let home = (mob.m_fSpawnPos[0], mob.m_fSpawnPos[2]) == (mob.m_fCurPos[0], mob.m_fCurPos[2]);
        if !mob.m_Home.rotates
            || !home
            || (looks[0], looks[2]) == (mob.m_fLookAtPos[0], mob.m_fLookAtPos[2])
        {
            return;
        }
        mob.looks_to(looks);
        mob.m_fLookAtPos = looks;
        let mut body = mob.m_dwObjSerial.to_le_bytes().to_vec();
        body.push(mob.m_byYAngle);
        self.report_monster(m, RfFrame::new(11, 152, body), out);
    }

    /// Native: `CMonster::Loop` (`.c:147023`) of one monster.
    pub(crate) fn tick_monster(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) {
        if self.returns_home(m, out) {
            return;
        }
        self.sync_monster_state(m, out);
        let now = self.now_ms();
        let mob = self.mob(m);
        let stunned = now < mob.m_u64StunUntilMs;
        if !(mob.effect_state(state::STUN) || mob.effect_state(state::SLEEP) || stunned) {
            if !mob.m_bMove {
                self.turn_back(m, out);
            } else if mob.effect_state(state::NO_MOVE) {
                self.mob_mut(m).stand();
                self.send_break_stop(m, out);
            } else {
                self.walk_monster(m);
            }
        }
        self.tick_aggro(m, out);
        self.mob_mut(m).tick_curses(now);
        if !stunned {
            self.tick_mind(m, out);
        }
        self.send_monster_text(m, out);
        if !self.mob(m).m_bLive {
            return;
        }
        self.recover_monster(m);
        self.tick_family(m, out);
        if self.mob(m).m_u64VanishMs.is_some_and(|at| now > at) {
            self.despawn_monster(m, 1, out);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::monster_ai::{CMonsterAggroMgr, MonsterKind, UseType};
    use crate::test_support::{bodies, fighter, flat_world, live_tables};
    use zs_protocol::WireMode;

    fn run(sim: &mut CMainThread, ms: u64, out: &mut Vec<ClientGateCommand>) {
        for _ in 0..ms / sim.cfg.tick_interval_ms {
            sim.tick_count += 1;
            sim.tick_active_monsters(out);
        }
    }

    #[test]
    fn the_hardest_hitter_wins_the_next_ranking() {
        let values = zs_data::AggroIni::default().values;
        let mut list = CMonsterAggroMgr::default();
        list.SetAggro((0, 1, 11), 10, 1, 2, 0.0, |_| false);
        list.SetAggro((0, 2, 22), 500, 1, 2, 0.0, |_| false);
        assert_eq!(list.nodes()[0].aggro, 3, "the first one gets the first-attack bonus");
        assert_eq!(list.nodes()[1].aggro, 1);
        assert!(!list.Process(4000, 5000, 35_000));
        assert!(list.Process(5000, 5000, 35_000));
        let all = |_| Some(Rival { near: true, is_player: true });
        assert_eq!(list.rank(&values, all), Some((0, 2, 22)));
        // 1 + 7 + 5 for the damage, 3 for being near, 5 for the lowest-level bonus.
        assert_eq!(list.nodes()[1].aggro, 21);
        assert_eq!(list.rank(&values, all), None, "nothing changed");
        // More anger from equipment counts for the whole sum.
        list.SetAggro((0, 2, 22), 0, 9, 2, 0.5, |_| false);
        assert_eq!(list.nodes()[1].aggro, (21 + 20 + 9) * 3 / 2);
    }

    #[test]
    fn the_yaw_byte_follows_the_client() {
        assert_eq!(y_angle_byte([0.0; 3], [0.0, 0.0, -10.0]), 0);
        assert_eq!(y_angle_byte([0.0; 3], [-10.0, 0.0, 0.0]), 63);
        assert_eq!(y_angle_byte([0.0; 3], [0.0, 0.0, 10.0]), 127);
    }

    #[test]
    fn live_monsters_use_their_special_attacks_and_say_something() {
        let Some(tables) = live_tables() else { return };
        let mut seen = std::collections::HashSet::new();
        let mut texts = 0;
        let casters: Vec<u16> = (0..tables.m_tblMonster.m_Header.m_nRecordNum as u16)
            .filter(|r| {
                MonsterKind::load(&tables, *r).is_some_and(|k| {
                    k.skills.iter().any(|s| {
                        s.motive == 0 && s.dst == 0 && s.use_type.is_some() && s.probability >= 30
                    })
                })
            })
            .collect();
        assert!(casters.len() > 100, "{}", casters.len());
        for record in casters.iter().step_by(casters.len() / 12) {
            let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
            fighter(&mut sim, 0, 0, 1001, [10.0, 0.0, 0.0]);
            let mut out = Vec::new();
            let m = sim.spawn_monster(0, *record, [0.0; 3], None, None, &mut out).unwrap();
            let who = (0, 0, sim.players[0].m_dwAvatorSerial);
            sim.monster_provoked(m, who, &mut out);
            for _ in 0..40 {
                sim.players[0].m_dwHP = sim.players[0].m_dwMaxHP;
                run(&mut sim, 1000, &mut out);
            }
            for t in [(5, 7), (5, 8), (5, 9), (17, 3), (17, 6), (17, 9)] {
                if !bodies(&out, 0, t).is_empty() {
                    seen.insert(t);
                }
            }
            texts += bodies(&out, 0, (11, 154)).len();
        }
        assert!(seen.contains(&(5, 7)), "{seen:?}");
        assert!(seen.contains(&(5, 8)) || seen.contains(&(5, 9)), "{seen:?}");
        assert!([(17, 3), (17, 6), (17, 9)].iter().any(|t| seen.contains(t)), "{seen:?}");
        assert!(texts > 0);
    }

    #[test]
    fn guards_come_with_their_parent_help_it_and_vanish_with_it() {
        let Some(tables) = live_tables() else { return };
        let (record, kind) = (0..tables.m_tblMonster.m_Header.m_nRecordNum as u16)
            .filter_map(|r| MonsterKind::load(&tables, r).map(|k| (r, k)))
            .find(|(_, k)| !k.children.is_empty() && !k.attacks_first())
            .unwrap();
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables));
        fighter(&mut sim, 0, 0, 1001, [30.0, 0.0, 0.0]);
        let mut out = Vec::new();
        let parent = sim.spawn_monster(0, record, [0.0; 3], None, None, &mut out).unwrap();
        run(&mut sim, 100, &mut out);
        let guards: i32 = kind.children.iter().map(|c| c.1).sum();
        assert_eq!(sim.active_monster_count() as i32, 1 + guards);
        for &m in &sim.active_monster_slots {
            assert!(dist_flat(sim.mob(m).m_fCurPos, [0.0; 3]) < 80.0);
            assert!(m == parent || sim.parent_of(m) == Some(parent));
        }
        sim.despawn_monster(parent, 0, &mut out);
        run(&mut sim, 4000, &mut out);
        assert_eq!(sim.active_monster_count() as i32, guards);
        run(&mut sim, 2000, &mut out);
        assert_eq!(sim.active_monster_count(), 0);
    }

    #[test]
    fn a_monster_gets_used_to_curses() {
        let Some(tables) = live_tables() else { return };
        let curse = (0..400u16)
            .find(|i| {
                tables.effect_row(1, *i).is_some_and(|e| {
                    e.m_nContEffectType == 0 && e.m_nTempEffectType == -1 && e.m_nContAreaType == 0
                })
            })
            .unwrap();
        let record = (0..500u16)
            .find(|r| {
                MonsterKind::load(&tables, *r)
                    .is_some_and(|k| k.row.m_nMobGrade == 0 && k.row.m_nInjuryLimit >= 2)
            })
            .unwrap();
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
        fighter(&mut sim, 0, 0, 1001, [30.0, 0.0, 0.0]);
        let mut out = Vec::new();
        let m = sim.spawn_monster(0, record, [0.0; 3], None, None, &mut out).unwrap();
        assert!((sim.mob(m).m_Curses.chance - 0.6).abs() < 1e-6);
        let cast = crate::effects::Cast::load(&tables, 1, curse).unwrap().with_level(1);
        let (me, dst) = (sim.unit(0, 0).unwrap(), sim.unit(1, m).unwrap());
        let mut done = 0;
        for _ in 0..400 {
            sim.mob_mut(m).m_SFCont = None;
            match sim.assist(&me, &dst, &cast, &mut out) {
                Ok(_) => done += 1,
                Err(code) => assert!((29..=31).contains(&code), "{code}"),
            }
        }
        // Each success costs 5 % and nothing gives it back while no time passes.
        assert_eq!(done, 12);
        sim.mob_mut(m).m_SFCont = None;
        run(&mut sim, 10_000, &mut out);
        assert!(sim.mob(m).m_Curses.chance > 0.15);
    }

    #[test]
    fn five_thousand_monsters_think_within_one_tick() {
        let Some(tables) = live_tables() else { return };
        let most = tables.m_tblMonster.m_Header.m_nRecordNum as u32;
        let mut sim = flat_world(WireMode::StatUncap32, Some(tables));
        for s in 0..20u16 {
            let at = f32::from(s) * 40.0 - 400.0;
            fighter(&mut sim, s, 0, 1000 + u32::from(s), [at, 0.0, at]);
        }
        let mut out = Vec::new();
        for i in 0..5000u32 {
            let at = |n: u32| (i * n % 960) as f32 - 480.0;
            sim.spawn_monster(0, (i % most) as u16, [at(37), 0.0, at(91)], None, None, &mut out);
        }
        run(&mut sim, 500, &mut out);
        let start = std::time::Instant::now();
        const TICKS: u64 = 40;
        for _ in 0..TICKS {
            out.clear();
            for p in &mut sim.players[..20] {
                p.m_dwHP = p.m_dwMaxHP;
            }
            let tick = sim.cfg.tick_interval_ms;
            run(&mut sim, tick, &mut out);
        }
        let each = start.elapsed() / TICKS as u32;
        eprintln!("5000 monsters: {each:?} per tick");
        // Unoptimised build; the release build is many times faster.
        assert!(each.as_millis() < 400, "{each:?}");
    }

    #[test]
    fn use_types_follow_the_effect_table() {
        let Some(tables) = live_tables() else { return };
        let all: Vec<_> = (0..tables.m_tblMonster.m_Header.m_nRecordNum as u16)
            .filter_map(|r| MonsterKind::load(&tables, r))
            .flat_map(|k| k.skills)
            .collect();
        for kind in [UseType::Attack, UseType::Lasting] {
            assert!(all.iter().any(|s| s.use_type == Some(kind)), "{kind:?}");
        }
        assert!(all.iter().all(|s| s.level >= 1));
    }
}
