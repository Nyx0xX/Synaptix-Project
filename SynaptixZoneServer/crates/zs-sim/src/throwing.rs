//! Thrown effect bullets: `CPlayer::pc_ThrowSkillRequest` (`.c:80100-80351`, `[17, 99]` ->
//! `[17, 100]` and `[17, 101]`) from a launcher, and `CPlayer::pc_ThrowUnitRequest`
//! (`.c:80360-80552`, `[17, 102]` -> `[17, 103]` and `[17, 104]`) from the second arm of a MAU.
//!
//! They give the effect of the bullet, never damage. None of the 60 rows of
//! `BulletItemEffect.dat` asks for a material, so the materials of the request are not read.

use zs_protocol::combat_wire::_CHRID;
use zs_protocol::frame::RfFrame;
use zs_protocol::world_special_wire::{_thorw_skill_request_clzo, _thorw_unit_request_clzo};

use crate::battle::{Unit, OBJ_ID_PLAYER};
use crate::effect_param::{plus, state};
use crate::effects::{chr_id, error, Cast};
use crate::sf_rules::EFFECT_BULLET;
use crate::player_attack::{join_unit_bullet, split_unit_bullet};
use crate::{CMainThread, ClientGateCommand};

const NO_BULLET: u8 = 19;
const LOCKED_BULLET: u8 = 20;
const NO_GUN: u8 = 21;
const WRONG_WEAPON: u8 = 22;
const NOT_RIDING: u8 = 23;
/// The only thrown weapon that may be used this way (`.c:80140`).
const THROW_WEAPON: u16 = 8518;
/// Places for reached characters in each answer.
const LIST_LEN: usize = 30;

fn id_bytes(id: &_CHRID) -> Vec<u8> {
    let mut b = vec![id.byID];
    b.extend(id.wIndex.to_le_bytes());
    b.extend(id.dwSerial.to_le_bytes());
    b
}

impl CMainThread {
    pub fn pc_ThrowSkillRequest(
        &mut self,
        slot: u16,
        req: &_thorw_skill_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else { return };
        let id = _CHRID { byID: req.byDstID, wIndex: req.wDstIndex, dwSerial: req.dwDstSerial };
        let result = self.throw_skill(&me, req.wBulletSerial, &id, out);
        let result = result.map(|(dst, skill)| (dst, vec![skill as u8]));
        self.send_throw_result(&me, 100, &id, req.byAttackSerial, result, out);
    }

    pub fn pc_ThrowUnitRequest(
        &mut self,
        slot: u16,
        req: &_thorw_unit_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else { return };
        let id = _CHRID { byID: req.byDstID, wIndex: req.wDstIndex, dwSerial: req.dwDstSerial };
        let result = self.throw_unit(&me, &id, out);
        let result = result.map(|(dst, bullet)| (dst, bullet.to_le_bytes().to_vec()));
        self.send_throw_result(&me, 103, &id, req.byAttackSerial, result, out);
    }

    fn throw_skill(
        &mut self,
        me: &Unit,
        serial: u16,
        id: &_CHRID,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(Unit, u16), u8> {
        let slot = me.index;
        let idx = usize::from(slot);
        let tables = self.data_tables.clone().ok_or(NO_BULLET)?;
        let p = &self.players[idx];
        let states = [
            (p.is_riding(), error::RIDING),
            (p.m_byMoveType == 2, error::FLYING),
            (p.m_EP.state(state::STUN) || p.m_EP.state(state::SLEEP), error::STONE_STATE),
            (p.m_EP.state(state::INVISIBLE), error::INVISIBLE),
        ];
        if let Some((_, code)) = states.iter().find(|(wrong, _)| *wrong) {
            return Err(*code);
        }
        let weapon = p.weapon_param(Some(&tables));
        let held = p.m_dbEquip.m_pStorageList[6].m_wItemIndex;
        if weapon.kind != 11 && !(weapon.kind == 6 && held == THROW_WEAPON) {
            return Err(WRONG_WEAPON);
        }
        let ammo = self.find_ammo(slot, serial, &weapon, false, out);
        let ammo = ammo.map_err(|code| {
            if code == crate::player_attack::error::BULLET_LOCKED { LOCKED_BULLET } else { NO_BULLET }
        })?;
        let ammo = ammo.ok_or(NO_BULLET)?;
        let code = &ammo.row.m_strEffectIndex;
        let skill = if code.starts_with("-1") { None } else { tables.bullet_effect_index(code) };
        let skill = skill.ok_or(NO_BULLET)?;
        let dst = self.throw_effect(me, skill, id, out)?;

        self.use_ammo(slot, &ammo, 1, out);
        let p = &self.players[idx];
        let mut delay = 1000.0 + p.equip_attack_delay(Some(&tables)) as f32;
        if weapon.kind == 11 {
            delay += p.m_EP.plus(plus::LAUNCHER_DELAY);
        } else if weapon.class == 0 {
            delay += p.m_EP.plus(plus::GEN_DELAY);
        }
        self.set_attack_delay(slot, delay);
        Ok((dst, skill))
    }

    fn throw_unit(
        &mut self,
        me: &Unit,
        id: &_CHRID,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(Unit, u16), u8> {
        let slot = me.index;
        let idx = usize::from(slot);
        let tables = self.data_tables.clone().ok_or(NO_BULLET)?;
        let unit = *self.players[idx].using_unit().ok_or(NOT_RIDING)?;
        let (bullet, left) = split_unit_bullet(unit.m_dwBullet[1]);
        if left == 0 || left == u16::MAX {
            return Err(NO_BULLET);
        }
        let gun = tables.unit_part_row(4, unit.m_byPart[4]).ok_or(NO_GUN)?;
        let row = tables.unit_bullet_row(bullet).ok_or(NO_GUN)?;
        let code = &row.m_strEffectIndex;
        let skill = if code.starts_with("-1") { None } else { tables.bullet_effect_index(code) };
        let dst = self.throw_effect(me, skill.ok_or(NO_BULLET)?, id, out)?;

        let left = left - 1;
        if let Some(at) = self.players[idx].m_MountedUnitSlot {
            self.players[idx].m_UnitSlots[usize::from(at)].m_dwBullet[1] =
                if left == 0 { u32::MAX } else { join_unit_bullet(bullet, left) };
        }
        let mut body = vec![1];
        body.extend(left.to_le_bytes());
        out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(5, 22, body) });
        self.set_attack_delay(slot, gun.m_nAttackDel as f32);
        Ok((dst, bullet))
    }

    /// The checks and the effect that both have in common.
    fn throw_effect(
        &mut self,
        me: &Unit,
        skill: u16,
        id: &_CHRID,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<Unit, u8> {
        let tables = self.data_tables.clone().ok_or(error::NO_EFFECT)?;
        let cast = Cast::load(&tables, EFFECT_BULLET, skill).ok_or(error::NO_EFFECT)?;
        if !self.normal_delay_ok(me.index) {
            return Err(error::DELAY);
        }
        let dst = self.effect_target(me, &cast, id)?;
        if let Some(code) = self.target_state_error(&cast, &dst) {
            return Err(code);
        }
        if cast.harmful() && self.town_forbids(me, &dst) {
            return Err(error::TOWN);
        }
        self.assist(me, &dst, &cast, out)?;
        self.break_stealth(me.index);
        Ok(dst)
    }

    /// The answer has the main target in its list; native also lists the others around it.
    fn send_throw_result(
        &self,
        me: &Unit,
        sub: u8,
        id: &_CHRID,
        attack_serial: u8,
        result: Result<(Unit, Vec<u8>), u8>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let slot = me.index;
        let id = id_bytes(id);
        let mut list = vec![u8::from(result.is_ok())];
        if let Ok((dst, _)) = &result {
            list.push(dst.id);
            list.extend(dst.serial.to_le_bytes());
            list.extend([0; 3]);
        }
        list.resize(1 + 8 * LIST_LEN, 0);

        let mut body = vec![result.as_ref().err().copied().unwrap_or(0), attack_serial];
        body.extend(&id);
        body.extend(&list);
        out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(17, sub, body) });
        let Ok((_, index)) = result else { return };
        let mut body = vec![0];
        body.extend(id_bytes(&chr_id(me)));
        body.extend(index);
        body.push(attack_serial);
        body.extend(&id);
        body.extend(&list);
        out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, me.pos, Some(slot)),
            except_slot: Some(slot),
            frame: RfFrame::new(17, sub + 1, body),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::test_support::{bodies, fighter, flat_world, live_tables};
    use crate::_STORAGE_LIST_db_con;
    use zs_protocol::WireMode;

    #[test]
    fn an_effect_bullet_weakens_the_enemy_and_is_used_up() {
        let Some(tables) = live_tables() else { return };
        // A launcher and a bullet with an effect that fits it.
        let pair = (0..tables.m_tblItemData[10].record_count() as u16).find_map(|b| {
            let row = tables.bullet_row(b)?;
            let effect = tables.bullet_effect_index(&row.m_strEffectIndex)?;
            Cast::load(&tables, EFFECT_BULLET, effect).filter(Cast::harmful)?;
            let fits = |w: &u16| {
                tables.weapon_row(*w).is_some_and(|w| {
                    w.m_nType == 11
                        && crate::player_attack::bullet_fits(&w.m_strBulletType, &row.m_strBulletType)
                })
            };
            let weapons = 0..tables.m_tblItemData[6].record_count() as u16;
            Some((weapons.into_iter().find(fits)?, b))
        });
        let (weapon, bullet) = pair.expect("a launcher bullet with an effect");
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables));
        fighter(&mut sim, 0, 0, 1001, [10.0, 0.0, 20.0]);
        fighter(&mut sim, 1, 4, 1002, [30.0, 0.0, 20.0]);
        let item = |table, index, serial, dur| _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: table,
            m_wItemIndex: index,
            m_wSerial: serial,
            m_dwDur: dur,
            ..Default::default()
        };
        let req = _thorw_skill_request_clzo {
            wBulletSerial: 9,
            byDstID: 0,
            wDstIndex: 1,
            dwDstSerial: 1002,
            byAttackSerial: 5,
            wConsumeItemSerial: [0xFFFF; 3],
        };
        let mut out = Vec::new();
        sim.pc_ThrowSkillRequest(0, &req, &mut out);
        let body = &bodies(&out, 0, (17, 100))[0];
        assert_eq!((body.len(), body[0], body[1]), (250, WRONG_WEAPON, 5));

        sim.players[0].m_dbEquip.m_pStorageList[6] = item(6, weapon, 8, 0);
        sim.players[0].m_dbEmbellish.m_pStorageList[0] = item(10, bullet, 9, 3);
        out.clear();
        sim.pc_ThrowSkillRequest(0, &req, &mut out);
        let body = &bodies(&out, 0, (17, 100))[0];
        assert_eq!((body[0], body[9], &body[11..15]), (0, 1, &1002u32.to_le_bytes()[..]));
        assert_eq!(bodies(&out, 1, (17, 101))[0].len(), 258);
        assert!(sim.players[1].m_SFCont[0].iter().any(|e| e.m_bExist));
        assert_eq!(sim.players[0].m_dbEmbellish.m_pStorageList[0].m_dwDur, 2);
        out.clear();
        sim.pc_ThrowSkillRequest(0, &req, &mut out);
        assert_eq!(bodies(&out, 0, (17, 100))[0][0], error::DELAY);
        sim.pc_ThrowUnitRequest(
            0,
            &_thorw_unit_request_clzo { byDstID: 0, wDstIndex: 1, dwDstSerial: 1002, ..Default::default() },
            &mut out,
        );
        assert_eq!(bodies(&out, 0, (17, 103))[0][0], NOT_RIDING);
    }

    #[test]
    fn a_held_a_sitting_and_a_tired_player_do_not_move() {
        let mut sim = flat_world(WireMode::Vanilla415, live_tables());
        fighter(&mut sim, 0, 0, 1001, [10.0, 0.0, 20.0]);
        sim.players[0].m_dwSP = 50;
        let (plus, xor) = (sim.players[0].m_byPlusKey, sim.players[0].m_wXorKey);
        let mut serial = 0;
        let mut run = |sim: &mut CMainThread| {
            serial += 1;
            let req = zs_protocol::move_wire::_move_request_clzo {
                byMoveType: 1,
                fCur: sim.players[0].m_fCurPos,
                dwSerial: serial,
                zTar: [60, 20],
                byDirect: 0,
            };
            let mut out = Vec::new();
            sim.NextPoint(0, &req.encode_encrypted(plus, xor).payload, &mut out);
            let error = bodies(&out, 0, (4, 3)).first().map(|b| b[0]);
            (error, bodies(&out, 0, (11, 12)).len())
        };
        sim.players[0].m_byStandType = 1;
        assert_eq!(run(&mut sim), (Some(10), 0));
        sim.players[0].m_byStandType = 0;
        sim.players[0].m_EP.add_state(state::NO_MOVE);
        assert_eq!(run(&mut sim), (Some(2), 0));
        sim.players[0].m_EP = Default::default();
        assert_eq!(run(&mut sim), (None, 1));
        assert!(sim.players[0].m_bMove && sim.players[0].m_dwSP < 50);
        // Already running: no second start cost.
        assert_eq!(run(&mut sim), (None, 0));
        sim.players[0].m_dwSP = 0;
        assert_eq!(run(&mut sim), (Some(5), 0));
    }

    #[test]
    fn hitting_back_is_told_with_its_own_message() {
        let mut sim = flat_world(WireMode::Vanilla415, live_tables());
        fighter(&mut sim, 0, 0, 1001, [10.0, 0.0, 20.0]);
        fighter(&mut sim, 1, 4, 1002, [20.0, 0.0, 20.0]);
        let (me, dst) = (sim.unit(OBJ_ID_PLAYER, 0).unwrap(), sim.unit(OBJ_ID_PLAYER, 1).unwrap());
        let mut out = Vec::new();
        sim.counter_attack(me.index, dst, &mut out);
        let told = bodies(&out, 1, (5, 11));
        assert_eq!(told.len(), 1);
        // Attacker, part, critical, weapon effect, one target, then the target itself.
        assert_eq!((&told[0][..4], told[0][7]), (&1001u32.to_le_bytes()[..], 1));
        assert_eq!(told[0][8..13], [&[0u8][..], &1002u32.to_le_bytes()].concat()[..]);
        assert!(bodies(&out, 1, (5, 7)).is_empty());
    }
}
