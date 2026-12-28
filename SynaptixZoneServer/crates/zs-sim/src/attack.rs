//! Damage formulas of `CAttack` and `CCharacter`, without any world state.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CAttack::_CalcGenAttPnt` (`.c:159936`), `_CalcForceAttPnt` (`.c:160067`),
//!   `_CalcSkillAttPnt` (`.c:161430`)
//! - `CCharacter::GetAttackDamPoint` (`.c:162226`), `GetTotalTol` (`.c:162511`),
//!   `GetAttackRandomPart` (`.c:162559`)
//! - `CAttack::AreaDamageProc` (`.c:160497`), `FlashDamageProc` (`.c:160227`),
//!   `SectorDamageProc` (`.c:160728`), `IsCharInSector` (`.c:160985`), `CalcAvgDamage` (`.c:161024`)

#![allow(non_snake_case)]

use crate::combat::CombatRng;
use crate::effect_param::{plus, state, EffectParam};

/// `-2`: the shield blocked the hit.
pub const DAMAGE_BLOCK: i32 = -2;
/// `-1`: the target countered the hit.
pub const DAMAGE_COUNTER: i32 = -1;

/// Native `s_fPartGravity` (`.c:31354`), parts 0-4.
pub const PART_GRAVITY: [f32; 5] = [0.2, 0.23, 0.22, 0.18, 0.17];
/// Hit chance factor per part (`.c:59640`): the part gravity in another order.
const PART_HIT: [f32; 5] = [0.23, 0.22, 0.18, 0.17, 0.2];
/// Part number that a shield block and shield defence report.
pub const PART_SHIELD: usize = 5;
/// Native `s_nLimitRadius` and `s_nLimitDist` (`.c:31421-31435`) by `m_nLv`.
pub const AREA_LIMIT_RADIUS: [i32; 4] = [42, 56, 70, 84];
/// Most targets of one attack (`m_DamList[30]`).
pub const MAX_TARGETS: usize = 30;

/// Native `s_nAddMstFc[mastery]` = `(int)sqrt(mastery^3 * 2)` (`.c:61502`).
pub fn mastery_attack_bonus(mastery: u8) -> f32 {
    let m = f64::from(mastery);
    (m * m * m * 2.0).sqrt().trunc() as f32
}

/// Native: `CCharacter::GetAttackRandomPart` (`.c:162559`).
pub fn random_part(rng: &mut CombatRng) -> usize {
    let ran = rng.next_range_u32(100);
    [23, 45, 63, 80].iter().position(|limit| ran < *limit).unwrap_or(4)
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct PartDefence {
    pub def: f32,
    pub gap: f32,
    pub facing: f32,
}

impl Default for PartDefence {
    fn default() -> Self {
        Self {
            def: 0.0,
            gap: 0.5,
            facing: 0.5,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ShieldDefence {
    /// Block chance in percent.
    pub block: i32,
    /// Defence when the shield is up but does not block.
    pub def: f32,
    pub gap: f32,
    pub facing: f32,
}

/// Everything that the formulas ask from the character that is hit.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Defender {
    pub is_player: bool,
    pub level: i32,
    pub def_skill: i32,
    pub avoid: i32,
    pub parts: [PartDefence; 5],
    pub shield: Option<ShieldDefence>,
    /// Bonuses on top of the part or shield defence.
    pub def_rate: f32,
    /// Fire, water, soil and wind tolerance in percent.
    pub tol: [f32; 4],
    pub ep: EffectParam,
    /// Monster row `m_nCriticalTol`.
    pub critical_tol: i32,
    /// The target is walking (monsters hit it half as often).
    pub moving: bool,
}

/// How the attacker's hit chance is found.
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum HitRule {
    /// Player: attack skill and flat bonus (`.c:59580`).
    Player { skill: i32, bonus: f32 },
    /// Monster (`.c:146617`): a quarter of the whole gap; half against a walking target.
    Monster { skill: i32 },
    /// Animus (`.c:134873`, scale 1), tower (`.c:137702`) and trap (`.c:143399`, both scale 10):
    /// only the target's part is divided by four.
    Summon { skill: i32, level_scale: i32 },
    /// Skill and force: a fixed chance before the target's avoidance.
    Effect { base: i32 },
}

impl HitRule {
    pub fn chance(&self, part: usize, dst: &Defender) -> i32 {
        match *self {
            Self::Player { skill, bonus } => {
                let base = (skill - (dst.def_skill + dst.level)) / 4 + 95;
                let rate = base as f32 * 5.0 * PART_HIT[part.min(4)] + bonus;
                (rate as i32 - dst.avoid).clamp(5, 95)
            }
            Self::Monster { skill } => {
                let gap = skill - (dst.level + dst.def_skill);
                let mut rate = gap / 4 + 95 - dst.avoid;
                if dst.moving {
                    rate /= 2;
                }
                rate.clamp(5, 95)
            }
            Self::Summon { skill, level_scale } => {
                let rate = skill - (dst.level * level_scale + dst.def_skill) / 4 + 95;
                (rate - dst.avoid).clamp(5, 95)
            }
            Self::Effect { base } => (base - dst.avoid).clamp(0, 100),
        }
    }
}

/// Native `_attack_param`: one attack before a target is looked at.
#[derive(Debug, Clone, PartialEq)]
pub struct AttackParam {
    /// Requested body part; `None` picks one at random.
    pub part: Option<usize>,
    /// `-1` none, `0` fire, `1` water, `2` soil, `3` wind.
    pub tol: i32,
    pub min_af: i32,
    pub max_af: i32,
    pub min_sel: i32,
    pub max_sel: i32,
    /// `nAddAttPnt`: added after the roll.
    pub add_point: i32,
    /// `nMaxAttackPnt`: `1` always critical, `-1` always the minimum.
    pub force_critical: i32,
    /// Skill and force factor (`fR + ...`). `None` for a normal attack.
    pub effect_scale: Option<f32>,
    /// Final multiplier of the attack points (`EFF_RATE`, race boss, holy master).
    pub rate: f32,
    pub hit: HitRule,
    /// `GetWeaponAdjust`.
    pub weapon_gap: f32,
    pub ep: EffectParam,
    /// Set by `resolve_attack`: only players ignore a shield.
    pub by_player: bool,
}

impl Default for AttackParam {
    fn default() -> Self {
        Self {
            part: None,
            tol: -1,
            min_af: 1,
            max_af: 2,
            min_sel: 35,
            max_sel: 60,
            add_point: 0,
            force_critical: 0,
            effect_scale: None,
            rate: 1.0,
            hit: HitRule::Effect { base: 100 },
            weapon_gap: 0.5,
            ep: EffectParam::default(),
            by_player: false,
        }
    }
}

/// The level, mastery and row constant part of skill and force attack points (`.c:160085`,
/// `.c:161450`); a skill also multiplies by `m_nAttConstant / 788`.
pub fn effect_scale(level: u8, mastery: u8, formula_const: f32) -> f32 {
    let lv = f32::from(level);
    let lv = lv + (7.0 - lv) * 0.5;
    (0.847 + lv / 7.0 * 0.864_72 + f32::from(mastery) / 99.0 * 0.288_24) * formula_const
}

impl AttackParam {
    /// Attack points against `dst`, and whether the roll was critical.
    pub fn roll_attack_point(&self, dst: Option<&Defender>, rng: &mut CombatRng) -> (i32, bool) {
        let (min, max, critical) = match self.effect_scale {
            None => {
                let max = self.max_af as f32;
                let critical = max * (max + 125.0) / (max + 50.0) + 0.5;
                (self.min_af, self.max_af, critical as i32)
            }
            Some(scale) => {
                let min = (self.min_af as f32 * scale + 0.5) as i32;
                let max = (self.max_af as f32 * scale + 0.5) as i32;
                // Whole-number division in the original: the factor is 1 above 25 points.
                (min, max, (max + 125) / (max + 50).max(1) * max)
            }
        };
        if self.force_critical > 0
            || (self.effect_scale.is_none() && self.ep.state(state::ALWAYS_CRITICAL))
        {
            // Native does not set `m_bIsCrtAtt` on this path.
            return (critical, false);
        }
        if self.force_critical < 0 {
            return (min, false);
        }
        let mid = ((max + min) as f32 / 2.0 + 0.5) as i32;
        let resist = dst.map_or(0, |d| {
            d.ep.plus(plus::CRITICAL_RESIST) as i32 + d.critical_tol
        });
        let bonus = self.ep.plus(plus::CRITICAL);
        let limit = |sel: i32| ((sel as f32 - bonus) as i32 + resist).max(0);
        let (p0, p1) = (limit(self.min_sel), limit(self.min_sel + self.max_sel));
        let ran = rng.next_range_u32(100) as i32;
        // The normal attack compares with `<=`, skill and force with `<`.
        let edge = i32::from(self.effect_scale.is_none());
        let mut between = |low: i32, high: i32| match high - low {
            gap if gap <= 0 => low,
            gap => low + rng.next_range_u32(gap as u32) as i32,
        };
        if ran < p0 + edge {
            (between(min, mid), false)
        } else if ran < p1 + edge {
            (between(mid, max), false)
        } else {
            (critical, true)
        }
    }

    /// `true` when the attack does not reach the target at all.
    pub fn misses(&self, part: usize, dst: &Defender, rng: &mut CombatRng) -> bool {
        dst.ep.state(state::MISS_ALL)
            || rng.next_range_u32(100) as i32 >= self.hit.chance(part, dst)
    }

    /// Native: `CCharacter::GetAttackDamPoint` (`.c:162226`). Returns [`DAMAGE_BLOCK`] when the
    /// shield takes the hit.
    pub fn damage_point(
        &self,
        attack_point: i32,
        part: usize,
        dst: &Defender,
        rng: &mut CombatRng,
    ) -> i32 {
        self.damage_point_told(attack_point, part, dst, rng).0
    }

    /// The same, and whether the attacker ignored the shield (`[5, 24]` code 1, `.c:59123`).
    pub fn damage_point_told(
        &self,
        attack_point: i32,
        part: usize,
        dst: &Defender,
        rng: &mut CombatRng,
    ) -> (i32, bool) {
        let part = part.min(4);
        let mut ignored = false;
        let body = dst.parts[part];
        let (mut gap, mut facing) = (body.gap, body.facing);
        let mut def = 0.0;
        // Counted inverted: state 12 of the *target* means that its defence is ignored.
        if !dst.ep.state(state::IGNORE_DEFENCE) {
            def = body.def;
            // `.c:59104-59122`: every player ignores the shield of a player at least once in 100.
            if self.by_player && dst.is_player {
                let ignore = self.ep.plus(plus::IGNORE_SHIELD) + self.ep.plus(plus::IGNORE_SHIELD_2);
                ignored = self.ep.state(state::IGNORE_SHIELD)
                    || rng.next_range_u32(100) as i32 <= ignore as i32;
            }
            if let Some(s) = dst.shield.filter(|_| !ignored) {
                if (rng.next_range_u32(100) as i32) < s.block {
                    return (DAMAGE_BLOCK, ignored);
                }
                def = s.def;
                facing = facing.min(s.facing);
                gap = gap.max(s.gap);
            }
            def = (def * dst.def_rate).trunc();
        }
        let def = def.max(1.0);
        let adjust = def * (self.weapon_gap + gap) / 2.0;
        let std = if facing == 1.0 {
            0.0
        } else {
            (facing * def * gap - def) / (facing - 1.0)
        };
        let factor = if std == adjust {
            0.0
        } else {
            (std - def) / (std - adjust)
        };
        let prop = if self.tol == -1 { 1.0 } else { 1.2 };
        let tol = total_tolerance(self.tol, attack_point, &dst.tol) as f32;
        let damage = ((attack_point as f32 * prop + tol - adjust) * factor) as i32;
        if dst.is_player && dst.level >= 30 && damage <= 300 {
            return (rng.next_range_u32(300) as i32 + 1, ignored);
        }
        (damage.max(1), ignored)
    }

    /// Rolled attack points with the flat addition and the final multiplier.
    pub fn total_attack_point(&self, dst: Option<&Defender>, rng: &mut CombatRng) -> (i32, bool) {
        let (point, critical) = self.roll_attack_point(dst, rng);
        (((point + self.add_point) as f32 * self.rate) as i32, critical)
    }

    /// One complete hit on one target: `(damage, critical)`. A miss is 0.
    pub fn strike(&self, dst: &Defender, rng: &mut CombatRng) -> (i32, bool) {
        let part = self.part.unwrap_or_else(|| random_part(rng));
        if self.misses(part, dst, rng) {
            return (0, false);
        }
        let (point, critical) = self.total_attack_point(Some(dst), rng);
        (self.damage_point(point, part, dst, rng), critical)
    }
}

/// Native: `CCharacter::GetTotalTol` (`.c:162511`): each element is weak against one other.
pub fn total_tolerance(tol_type: i32, attack_point: i32, tol: &[f32; 4]) -> i32 {
    let p = attack_point as f32;
    let [fire, water, soil, wind] = tol.map(|t| t / 100.0);
    let sum = match tol_type {
        0 => -p * fire * 0.1 - p * water * 0.9 + p * soil * 0.9,
        1 => p * fire * 0.9 - p * water * 0.1 - p * wind * 0.9,
        2 => -p * fire * 0.9 - p * soil * 0.1 + p * wind * 0.9,
        3 => p * water * 0.9 - p * soil * 0.9 - p * wind * 0.1,
        _ => 0.0,
    };
    sum as i32
}

/// Shape of the targets around the first one.
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Splash {
    Single,
    /// Circle around the hit point.
    Area { radius: i32 },
    /// Half circle behind the target, seen from the attacker.
    Flash { limit: i32, angle: f32 },
    /// Fan in front of the attacker.
    Sector { range: i32, angle: f32, shots: usize },
}

/// Native: `CAttack::IsCharInSector` (`.c:160985`). `forward` points from the attacker to the
/// first target; all points are on the ground plane.
fn in_sector(point: [f32; 3], center: [f32; 3], forward: [f32; 2], angle: f32, radius: f32) -> bool {
    let len = (forward[0] * forward[0] + forward[1] * forward[1]).sqrt();
    if len == 0.0 {
        return false;
    }
    let d = [point[0] - center[0], point[2] - center[2]];
    let dist = (d[0] * d[0] + d[1] * d[1]).sqrt();
    if dist == 0.0 {
        return true;
    }
    if dist > radius {
        return false;
    }
    let cos = (d[0] * forward[0] + d[1] * forward[1]) / (dist * len);
    cos.clamp(-1.0, 1.0).acos().to_degrees() < angle / 2.0
}

impl Splash {
    /// The part of the full damage that a character at `point` takes, or `None` when the attack
    /// does not reach it. `first` is the hit point and `attacker` the position of the attacker.
    pub fn share(&self, attacker: [f32; 3], first: [f32; 3], point: [f32; 3], width: f32) -> Option<f32> {
        let flat = |a: [f32; 3], b: [f32; 3]| {
            let (dx, dz) = (a[0] - b[0], a[2] - b[2]);
            (dx * dx + dz * dz).sqrt()
        };
        let forward = [first[0] - attacker[0], first[2] - attacker[2]];
        match *self {
            Self::Single => None,
            Self::Area { radius } => {
                let dist = ((flat(first, point) - width / 2.0) as i32).max(0);
                (radius > 0 && dist <= radius).then(|| (radius - dist) as f32 / radius as f32)
            }
            Self::Flash { limit, angle } => {
                let dist = (flat(first, point) - width / 2.0).max(0.0) as i32;
                (dist < limit && in_sector(point, first, forward, angle, limit as f32))
                    .then(|| (limit - dist) as f32 / limit as f32)
            }
            Self::Sector { range, angle, .. } => {
                let dist = ((flat(attacker, point) - width) as i32).max(0);
                let fits = dist >= range / 4 && dist <= range;
                (range > 0 && fits && in_sector(point, attacker, forward, angle, range as f32 + width))
                    .then(|| (range - dist) as f32 / range as f32)
            }
        }
    }

    pub fn max_targets(&self) -> usize {
        match *self {
            Self::Single => 1,
            Self::Sector { shots, .. } => shots.clamp(1, MAX_TARGETS),
            _ => MAX_TARGETS,
        }
    }
}

/// Native: `CAttack::CalcAvgDamage` (`.c:161024`). `None` is a failed attack (`m_bFailure`).
pub fn average_damage(damages: &[i32]) -> Option<i32> {
    let average = match damages {
        [] => 0,
        [DAMAGE_BLOCK] => 2,
        [one] => *one,
        many => {
            let sum: i64 = many.iter().map(|d| i64::from((*d).max(0))).sum();
            (sum / many.len() as i64) as i32
        }
    };
    (average > 1).then_some(average)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target(def: f32) -> Defender {
        Defender {
            level: 20,
            def_rate: 1.0,
            parts: [PartDefence { def, gap: 0.5, facing: 0.5 }; 5],
            ..Defender::default()
        }
    }

    fn sure_hit(min_af: i32, max_af: i32) -> AttackParam {
        AttackParam { min_af, max_af, ..AttackParam::default() }
    }

    #[test]
    fn damage_matches_the_native_formula_by_hand() {
        // def 100, gap .5, facing .5: std = (25 - 100) / -0.5 = 150, adjust = 50,
        // factor = (150 - 100) / (150 - 50) = 0.5, damage = (1000 - 50) * 0.5.
        let mut rng = CombatRng::new(1);
        let p = sure_hit(1000, 1000);
        assert_eq!(p.damage_point(1000, 0, &target(100.0), &mut rng), 475);
        // An element adds a fifth of the attack points.
        let fire = AttackParam { tol: 0, ..p };
        assert_eq!(fire.damage_point(1000, 0, &target(100.0), &mut rng), 575);
    }

    #[test]
    fn critical_uses_the_125_over_50_curve() {
        let mut rng = CombatRng::new(1);
        let p = AttackParam { min_sel: 0, max_sel: -1, ..sure_hit(100, 200) };
        let crits = (0..200).filter(|_| p.roll_attack_point(None, &mut rng) == (260, true)).count();
        assert!(crits > 190, "{crits}");
    }

    #[test]
    fn gen_roll_stays_between_minimum_and_critical() {
        let mut rng = CombatRng::new(9);
        let p = sure_hit(100, 200);
        for _ in 0..2_000 {
            let (point, critical) = p.roll_attack_point(None, &mut rng);
            assert!(if critical { point == 260 } else { (100..200).contains(&point) });
        }
    }

    #[test]
    fn only_players_get_past_a_shield_by_luck() {
        let mut rng = CombatRng::new(5);
        let mut dst = target(100.0);
        dst.is_player = true;
        dst.shield = Some(ShieldDefence { block: 100, def: 200.0, gap: 0.5, facing: 0.5 });
        let mut p = sure_hit(100, 200);
        let mut past = |p: &AttackParam| {
            (0..10_000).filter(|_| p.damage_point_told(500, 0, &dst, &mut rng).1).count()
        };
        assert_eq!(past(&p), 0);
        p.by_player = true;
        assert!((50..=160).contains(&past(&p)), "one in a hundred");
    }

    #[test]
    fn weak_hits_on_grown_players_are_random_up_to_300() {
        let mut rng = CombatRng::new(3);
        let mut dst = target(5_000.0);
        dst.is_player = true;
        dst.level = 40;
        for _ in 0..500 {
            assert!((1..=300).contains(&sure_hit(10, 20).damage_point(15, 0, &dst, &mut rng)));
        }
        dst.level = 29;
        assert_eq!(sure_hit(10, 20).damage_point(15, 0, &dst, &mut rng), 1);
    }

    #[test]
    fn shield_blocks_unless_ignored() {
        let mut rng = CombatRng::new(5);
        let mut dst = target(100.0);
        dst.shield = Some(ShieldDefence { block: 100, def: 200.0, gap: 0.5, facing: 0.5 });
        let mut p = sure_hit(500, 500);
        assert_eq!(p.damage_point(500, 0, &dst, &mut rng), DAMAGE_BLOCK);
        (dst.is_player, p.by_player) = (true, true);
        p.ep.add_state(state::IGNORE_SHIELD);
        assert!(p.damage_point(500, 0, &dst, &mut rng) > 0);
    }

    #[test]
    fn hit_chance_is_clamped_and_avoid_counts() {
        let mut dst = target(1.0);
        let rule = HitRule::Player { skill: 20, bonus: 0.0 };
        // 95 * 5 * 0.23
        assert_eq!(rule.chance(0, &dst), 95);
        assert_eq!(rule.chance(3, &dst), 80);
        dst.avoid = 500;
        assert_eq!(rule.chance(0, &dst), 5);
        assert_eq!(HitRule::Effect { base: 100 }.chance(0, &dst), 0);
        dst.avoid = 0;
        dst.moving = true;
        let mon = HitRule::Monster { skill: 20 };
        assert_eq!(mon.chance(0, &dst), 47);
    }

    #[test]
    fn splash_shapes() {
        let (att, first) = ([0.0; 3], [10.0, 0.0, 0.0]);
        let area = Splash::Area { radius: 40 };
        assert_eq!(area.share(att, first, [30.0, 0.0, 0.0], 0.0), Some(0.5));
        assert_eq!(area.share(att, first, [90.0, 0.0, 0.0], 0.0), None);
        let flash = Splash::Flash { limit: 40, angle: 180.0 };
        assert_eq!(flash.share(att, first, [30.0, 0.0, 0.0], 0.0), Some(0.5));
        assert_eq!(flash.share(att, first, [-10.0, 0.0, 0.0], 0.0), None);
        let fan = Splash::Sector { range: 100, angle: 90.0, shots: 5 };
        assert_eq!(fan.share(att, first, [50.0, 0.0, 10.0], 0.0), Some(0.5));
        assert_eq!(fan.share(att, first, [0.0, 0.0, 50.0], 0.0), None);
        assert_eq!(fan.share(att, first, [5.0, 0.0, 0.0], 0.0), None);
    }

    #[test]
    fn average_ignores_blocks_only_for_several_targets() {
        assert_eq!(average_damage(&[DAMAGE_BLOCK]), Some(2));
        assert_eq!(average_damage(&[1]), None);
        assert_eq!(average_damage(&[0]), None);
        assert_eq!(average_damage(&[100, DAMAGE_BLOCK]), Some(50));
    }
}
