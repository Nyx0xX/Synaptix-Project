//! How a monster strikes: the choice of the attack (`DfAIMgr::CheckSPF`, `CheckGen`,
//! `.c:150867-151345`) and the attack itself (`CMonster::Attack`, `AssistSF`,
//! `.c:148694-149440`, `CMonsterAttack`, `.c:154245-154700`).

use zs_protocol::combat_wire::{_attack_force_result_zocl, _attack_skill_result_zocl};
use zs_protocol::frame::RfFrame;
use zs_protocol::monster_wire::{build_monster_attack_gen_frame, OBJ_ID_MONSTER};

use crate::attack::{effect_scale, AttackParam, HitRule, Splash};
use crate::battle::{dist_3d, dist_flat, CounterRule, Swing, Unit};
use crate::effect_param::{plus, rate, state};
use crate::effects::Cast;
use crate::monster_ai::{MonsterSkill, UseType};
use crate::monster_think::say;
use crate::player_attack::{force_splash, skill_splash, SKILL_CONSTANT_BASE};
use crate::{CMainThread, ClientGateCommand};

const SKILL: u8 = 0;
const FORCE: u8 = 1;

/// `SF_Timer`: special attacks are tried every two, normal ones every three seconds.
const SPECIAL_MS: i64 = 2000;
const NORMAL_MS: i64 = 3000;

impl CMainThread {
    /// The attack part of `Action_Attack_OnLoop`: `true` when the monster did something that keeps
    /// it busy. A special attack with a skill does not (`.c:149352`: the result stays 0), so a
    /// normal one may follow at once.
    pub(crate) fn monster_strikes(&mut self, m: u16, out: &mut Vec<ClientGateCommand>) -> bool {
        let now = self.now_ms() as i64;
        let mind = &mut self.monsters[usize::from(m)].m_Mind;
        if now - mind.last_special >= SPECIAL_MS {
            mind.last_special = now;
            if self.try_specials(m, now, out) {
                return true;
            }
        }
        let mind = &mut self.monsters[usize::from(m)].m_Mind;
        if now - mind.last_gen < NORMAL_MS {
            return false;
        }
        mind.last_gen = now;
        self.monster_normal_attack(m, now, out)
    }

    /// Against a moving target a short weapon gets the way of a part of one step on top.
    fn step_bonus(&self, m: u16) -> f32 {
        let dt = self.cfg.tick_interval_ms as f32 / 1000.0;
        dt * 15.0 * self.monsters[usize::from(m)].move_speed() * 0.4
    }

    /// `CheckSPF` (`.c:150867`).
    fn try_specials(&mut self, m: u16, now: i64, out: &mut Vec<ClientGateCommand>) -> bool {
        let kind = self.monsters[usize::from(m)].m_Kind.clone();
        for (i, skill) in kind.skills.iter().enumerate() {
            let roll = self.m_CombatRng.next_range_u32(10_000) as i32;
            let mob = &mut self.monsters[usize::from(m)];
            if !mob.m_bLive {
                return true;
            }
            let Some(used) = mob.m_SkillUse.get_mut(i) else { return false };
            if !(0..4).contains(&skill.motive) || used.count >= skill.limit {
                continue;
            }
            if 100 * skill.probability < roll {
                used.last = now;
                continue;
            }
            let Some(dst) = self.motive(m, i, skill, skill.motive, skill.motive_value, now) else {
                continue;
            };
            if (1..4).contains(&skill.except)
                && self.motive(m, i, skill, skill.except, skill.except_value, now).is_some()
            {
                continue;
            }
            let pos = self.monsters[usize::from(m)].m_fCurPos;
            if skill.range < dist_3d(pos, dst.pos) {
                continue;
            }
            let done = match skill.use_type {
                None => false,
                Some(UseType::Attack) => self.special_attack(m, i, skill, &dst, now, out),
                Some(_) => self.monster_casts(m, i, skill, &dst, now, out),
            };
            if done {
                return true;
            }
        }
        false
    }

    /// `ms_CheckMotiveFunction` (`.c:151000-151277`): the target when the reason applies.
    fn motive(
        &mut self,
        m: u16,
        at: usize,
        skill: &MonsterSkill,
        motive: i32,
        value: i32,
        now: i64,
    ) -> Option<Unit> {
        let mob = &self.monsters[usize::from(m)];
        let slower = match skill.code {
            SKILL => mob.effect_plus(plus::FORCE_DELAY) * 2.0,
            _ => 0.0,
        };
        let ready = (now - mob.m_SkillUse.get(at)?.last) as f32 >= skill.delay_ms + slower;
        let hp = |u: &Unit| u.hp as f32 / u.max_hp.max(1) as f32 * 100.0;
        let me = self.unit(OBJ_ID_MONSTER, m)?;
        let friend = mob.m_Mind.helps.and_then(|f| self.alive(f));
        let chosen = match skill.dst {
            0 => self.prey(m),
            1 => Some(me),
            2 => friend,
            _ => None,
        };
        match motive {
            1 => chosen.filter(|_| ready && hp(&me) < value as f32),
            2 if !ready => None,
            2 => match friend {
                Some(f) => chosen.filter(|_| hp(&f) < value as f32 && skill.dst == 2),
                None => {
                    let near = self.near_monsters(m, true);
                    near.into_iter()
                        .filter_map(|o| self.unit(OBJ_ID_MONSTER, o))
                        .find(|u| hp(u) < value as f32)
                }
            },
            _ => {
                if motive == 3 && now - mob.m_Mind.battle_since <= 1000 * i64::from(value) {
                    return None;
                }
                chosen.filter(|u| {
                    let mut far = dist_3d(me.pos, u.pos);
                    if mob.m_fAttExt < 50.0 && self.unit_moves(u) {
                        far -= self.step_bonus(m);
                    }
                    ready && skill.range >= far
                })
            }
        }
    }

    /// `CheckGen` (`.c:151278`).
    fn monster_normal_attack(&mut self, m: u16, now: i64, out: &mut Vec<ClientGateCommand>) -> bool {
        let (Some(me), Some(dst)) = (self.unit(OBJ_ID_MONSTER, m), self.prey(m)) else {
            return false;
        };
        let mob = &self.monsters[usize::from(m)];
        let mut far = dist_flat(me.pos, dst.pos);
        if (me.pos[1] - dst.pos[1]).abs() > 200.0 {
            return false;
        }
        if far < 50.0 || (mob.m_fAttExt < 50.0 && self.unit_moves(&dst)) {
            far -= self.step_bonus(m);
        }
        let delay = mob.m_Row.m_fAttSpd + mob.effect_plus(plus::SKILL_DELAY) * 2.0;
        if ((now - mob.m_i64LastGenMs) as f32) < delay || mob.m_fAttExt < far {
            return false;
        }
        self.look_at(m, dst.pos);
        let mob = &self.monsters[usize::from(m)];
        let row = &mob.m_Row;
        let param = AttackParam {
            hit: HitRule::Monster { skill: row.m_fAttSklUnit as i32 },
            ..mob.attack_param(mob.m_nGenAF)
        };
        // `make_gen_attack_param` (`.c:149051`).
        let splash =
            if row.m_nAttType > 2 { Splash::Area { radius: 90 } } else { Splash::Single };
        let counter = if row.m_bMonsterCondition == 1 {
            CounterRule::Never
        } else {
            CounterRule::Normal { near: row.m_bAttRangeType == 0 }
        };
        let swing = if mob.m_bApparition {
            Swing::missed(dst)
        } else {
            self.resolve_attack(&me, &param, splash, dst.pos, Some(dst), counter)
        };
        let frame = build_monster_attack_gen_frame(
            me.serial,
            swing.first_part(),
            swing.critical,
            swing.dam_list(),
            self.cfg.wire_mode,
        );
        self.report_monster(m, frame, out);
        let mob = &mut self.monsters[usize::from(m)];
        mob.m_i64LastGenMs = now;
        mob.stand();
        self.apply_swing(&me, &swing, out);
        true
    }

    /// `CMonster::Attack` with a skill or a force.
    fn special_attack(
        &mut self,
        m: u16,
        at: usize,
        skill: &MonsterSkill,
        dst: &Unit,
        now: i64,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        self.look_at(m, dst.pos);
        let Some(me) = self.unit(OBJ_ID_MONSTER, m) else { return false };
        let Some(tables) = self.data_tables.clone() else { return false };
        let mob = &self.monsters[usize::from(m)];
        let Some(af) = mob.m_SkillUse.get(at).map(|u| u.af) else { return false };
        let base = AttackParam { tol: skill.element, ..mob.attack_param(af) };
        let hit_base = [dst.pos[0] as i16, dst.pos[2] as i16];
        let (frame, swing) = if skill.code == FORCE {
            let Some(force) = tables.decode_force_effect(usize::from(skill.index)) else {
                return false;
            };
            if mob.effect_state(state::NO_FORCE) {
                return false;
            }
            let power = tables.monster_set_ini.MonsterForcePowerRate as f32 / 100.0;
            let param = AttackParam {
                effect_scale: Some(effect_scale(skill.level, 1, force.m_fAttFormulaConstant)),
                rate: power * mob.effect_rate(rate::FORCE_ATTACK),
                hit: HitRule::Effect { base: 100 + mob.effect_plus(plus::FORCE_HIT) as i32 },
                ..base
            };
            let Some(splash) = force_splash(force.m_nEffectGroup, force.m_nLv) else {
                return false;
            };
            let swing =
                self.resolve_attack(&me, &param, splash, dst.pos, Some(*dst), CounterRule::Never);
            let frame = _attack_force_result_zocl {
                byAtterID: OBJ_ID_MONSTER,
                dwAtterSerial: me.serial,
                byForceIndex: skill.index as u8,
                byForceLv: skill.level,
                zAreaPos: hit_base,
                byAttackPart: swing.first_part(),
                bCritical: swing.critical,
                bWPActive: false,
                DamList: swing.dam_list(),
            };
            (frame.encode_for_mode(self.cfg.wire_mode), swing)
        } else {
            let row = tables.decode_skill_effect(skill.code, usize::from(skill.index));
            let Some(row) = row else { return false };
            let level = if skill.code == SKILL {
                (i32::from(skill.level) + mob.effect_plus(plus::SKILL_LEVEL) as i32).clamp(1, 7)
            } else {
                1
            } as usize;
            let constant = row.m_nAttConstant[level - 1] as f32 / SKILL_CONSTANT_BASE;
            let scale = effect_scale(level as u8, 99, row.m_fAttFormulaConstant) * constant;
            let param = AttackParam {
                effect_scale: Some(scale),
                hit: HitRule::Effect { base: 150 + mob.effect_plus(plus::SKILL_HIT) as i32 },
                ..base
            };
            // A class skill has only one kind of attack (`.c:154285`).
            let kind = row.m_nAttType[if skill.code == SKILL { level - 1 } else { 0 }];
            let splash = skill_splash(kind, row.m_nLv, 1);
            let counter = match mob.m_Row.m_bAttRangeType {
                0 => CounterRule::Normal { near: true },
                _ => CounterRule::Never,
            };
            let mut swing =
                self.resolve_attack(&me, &param, splash, dst.pos, Some(*dst), counter);
            swing.effect = Some((skill.code, skill.index));
            let frame = _attack_skill_result_zocl {
                byAtterID: OBJ_ID_MONSTER,
                dwAtterSerial: me.serial,
                byEffectCode: skill.code,
                wSkillIndex: skill.index,
                bySkillLv: level as u8,
                byAttackPart: swing.first_part(),
                wBulletIndex: u16::MAX,
                bCritical: swing.critical,
                zAttackPos: hit_base,
                bWPActive: false,
                DamList: swing.dam_list(),
            };
            (frame.encode_for_mode(self.cfg.wire_mode), swing)
        };
        self.report_monster(m, frame, out);
        self.skill_used(m, at, now, true);
        self.apply_swing(&me, &swing, out);
        if skill.code != FORCE {
            return false;
        }
        self.monsters[usize::from(m)].stand();
        true
    }

    fn skill_used(&mut self, m: u16, at: usize, now: i64, counts: bool) {
        if let Some(used) = self.monsters[usize::from(m)].m_SkillUse.get_mut(at) {
            used.last = now;
            used.count += i32::from(counts);
        }
    }

    fn look_at(&mut self, m: u16, at: [f32; 3]) {
        self.monsters[usize::from(m)].looks_to(at);
    }

    /// `CMonster::AssistSF` (`.c:148694`): an effect without damage.
    fn monster_casts(
        &mut self,
        m: u16,
        at: usize,
        skill: &MonsterSkill,
        dst: &Unit,
        now: i64,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        self.look_at(m, dst.pos);
        let (Some(me), Some(tables)) = (self.unit(OBJ_ID_MONSTER, m), self.data_tables.clone())
        else {
            return false;
        };
        if self.monsters[usize::from(m)].effect_state(state::NO_HARMFUL_FORCE) {
            return false;
        }
        let Some(cast) = Cast::load(&tables, skill.code, skill.index) else { return false };
        let cast = cast.with_level(skill.level);
        let done = self.assist(&me, dst, &cast, out).is_ok();
        self.skill_used(m, at, now, done);
        if !done {
            return false;
        }
        if skill.use_type == Some(UseType::Lasting) {
            self.monster_says(m, say::CASTS, None);
        }
        let frame = assist_frame(skill, &me, dst);
        self.report_monster(m, frame, out);
        self.monsters[usize::from(m)].stand();
        true
    }
}

/// `[17, 3]` force, `[17, 6]` skill, `[17, 9]` class skill (`SendMsg_Assist_Force`,
/// `SendMsg_Assist_Skill`).
fn assist_frame(skill: &MonsterSkill, me: &Unit, dst: &Unit) -> RfFrame {
    let mut who = Vec::with_capacity(14);
    for u in [me, dst] {
        who.push(u.id);
        who.extend(u.index.to_le_bytes());
        who.extend(u.serial.to_le_bytes());
    }
    let (index, level) = (skill.index as u8, skill.level);
    let (kind, body) = match skill.code {
        FORCE => (3, [&[0, index, level][..], &who, &[0]].concat()),
        SKILL => (6, [&[0][..], &who, &[index, level, 0]].concat()),
        _ => (9, [&[0][..], &who, &skill.index.to_le_bytes(), &[0]].concat()),
    };
    RfFrame::new(17, kind, body)
}
