//! Greetings, the soccer ball, the region of the map, the shine of upgraded weapons, chat that an
//! operator listens to, and other small informs of `CPlayer`.

#![allow(non_snake_case)]

use std::collections::HashMap;

use zs_data::regions::NO_REGION;
use zs_db::PersistedGreetings;
use zs_protocol::frame::RfFrame;
use zs_protocol::notice_wire::{
    _alter_region_inform_zocl, _attack_test_inform_zocl, _attack_test_request_clzo,
    _state_inform_ex_zocl, _unit_booster_inform_zocl, _use_soccer_ball_inform_zocl,
    _use_soccer_ball_result_zocl, StolenChat,
};
use zs_protocol::penalty_wire::_tl_logout_time_zocl;
use zs_protocol::chat_wire::_announ_message_receipt_udp;

use crate::combat::GetSFLevel;
use crate::effect_param::{have, state};
use crate::player_attack::{join_unit_bullet, split_unit_bullet};
use crate::upgrade_and_loot::GetItemUpgedLv;
use crate::{CMainThread, CPlayer, ClientGateCommand};

const GREETING_GM: u8 = 15;
const GREETING_RACE: u8 = 16;
const GREETING_GUILD: u8 = 17;
const REGION_CHECK_MS: u64 = 5_000;
const GROUP_TARGET_MS: u64 = 10_000;
const PREMIUM_POINT_INFORM_MS: u64 = 1_800_000;
const TABLE_BALL: u8 = 27;
const TABLE_BULLET: u8 = 10;
const NO_ITEM: u16 = u16::MAX;
/// Resource items that make a MAU shine (`.c:56177`).
const GENERATOR_ATTACK: u16 = 328;
const GENERATOR_DEFENSE: u16 = 329;

/// `m_wszMainGreetingMsg`, `m_wszRaceGreetingMsg` and those of the guilds: name and text.
#[derive(Debug, Clone, PartialEq)]
pub struct Greetings {
    pub gm: (String, String),
    pub race: [(String, String); 3],
    pub guild: HashMap<u32, String>,
}

impl Default for Greetings {
    fn default() -> Self {
        let mut new = Self { gm: Default::default(), race: Default::default(), guild: HashMap::new() };
        new.load(&PersistedGreetings::default());
        new
    }
}

impl Greetings {
    pub(crate) fn for_db(&self) -> PersistedGreetings {
        let mut guild: Vec<_> = self.guild.iter().map(|(g, t)| (*g, t.clone())).collect();
        guild.sort_unstable();
        PersistedGreetings { gm: self.gm.clone(), race: self.race.clone(), guild }
    }

    pub(crate) fn load(&mut self, saved: &PersistedGreetings) {
        self.gm = saved.gm.clone();
        self.race = saved.race.clone();
        self.guild = saved.guild.iter().cloned().collect();
    }
}

/// `IsSQLValidString` (`.c:47849`). Our database takes the text as a value, but the same lines stay
/// refused.
pub(crate) fn sql_valid(text: &str) -> bool {
    ![";", "'", "--", "/*", "*/", "xp_"].iter().any(|bad| text.contains(bad))
}

impl CPlayer {
    /// `SetStateFlagEx` (`.c:60642`).
    fn state_flag_ex(&self, animus_out: bool, communion_bullet: bool) -> u64 {
        // One of four bits by how high the sum of the upgrades is.
        let step = |on: bool, level: u32, limits: [u32; 3], first: u32| match level {
            _ if !on => 0,
            0 => 1 << first,
            l => limits.iter().position(|m| l <= *m).map_or(0, |i| 1u64 << (first + 1 + i as u32)),
        };
        let level = |place: usize| {
            let item = self.m_dbEquip.m_pStorageList.get(place).filter(|i| i.m_bLoad);
            item.map_or(0, |i| u32::from(GetItemUpgedLv(i.m_dwLv)))
        };
        let weapon = Some(level(6)).filter(|l| *l <= 7).unwrap_or(0);
        let armour = Some((0..4).map(level).sum::<u32>()).filter(|l| *l <= 35).unwrap_or(0);
        let carried = |index: u16| {
            let bag = usize::from(self.m_byBagNum) * 20;
            self.is_riding()
                && self.m_dbInven.m_pStorageList.iter().take(bag).any(|i| i.m_bLoad && i.m_wItemIndex == index)
        };
        step(carried(GENERATOR_ATTACK), weapon, [3, 6, 7], 0)
            | step(carried(GENERATOR_DEFENSE), armour, [15, 30, 35], 4)
            | step(animus_out && communion_bullet, weapon, [3, 6, 7], 8)
    }

    /// The region of the last check for the packets with one byte.
    pub(crate) fn region_code(&self) -> u8 {
        self.m_Region.filter(|(map, _)| *map == self.m_wMapIndex).map_or(u8::MAX, |(_, region)| region as u8)
    }

    /// `bySpecialPart`, `byFrameIndex` and the MAU parts of `[3, 31]` and `[3, 32]` (`.c:60960`).
    pub(crate) fn special_part(&self) -> (u8, u8, [u8; 6]) {
        let bag = |serial: u16| self.m_dbInven.GetPtrFromSerial(serial).map_or(u8::MAX, |i| i.m_wItemIndex as u8);
        if let Some(unit) = self.using_unit() {
            return (0, unit.m_byFrame, unit.m_byPart);
        }
        let (kind, frame) = match self.m_wSoccerBall {
            _ if self.m_bSiegeMode => (1, bag(self.m_wSiegeKitSerial)),
            Some(serial) => (2, bag(serial)),
            None if self.m_byMoveType == 2 => (3, u8::MAX),
            None => (u8::MAX, u8::MAX),
        };
        (kind, frame, [u8::MAX; 6])
    }
}

impl CMainThread {
    // --------------------------------------------------------- greetings

    /// `[2, 17]` operator, `[2, 18]` race leader, `[2, 19]` guild master (`.c:192330`, `.c:253394`).
    pub(crate) fn set_greeting(&mut self, slot: u16, minor: u8, text: &str) {
        let at = usize::from(slot);
        if text.len() >= 255 || !sql_valid(text) {
            return;
        }
        let me = &self.players[at];
        let (name, race) = (me.m_wszAvatorName.clone(), usize::from(me.race_index()));
        match minor {
            17 if self.users[at].m_byUserDgr >= 2 && !text.is_empty() => {
                self.m_Greetings.gm = (name, text.to_string());
            }
            18 if self.is_race_boss(me) && !text.is_empty() && race < 3 => {
                self.m_Greetings.race[race] = (name, text.to_string());
            }
            19 if self.is_guild_master(slot) => {
                let guild = me.m_dwGuildSerial;
                if text.is_empty() {
                    self.m_Greetings.guild.remove(&guild);
                } else {
                    self.m_Greetings.guild.insert(guild, text.to_string());
                }
            }
            _ => {}
        }
    }

    /// `.c:50764`.
    pub(crate) fn greet(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if self.users[usize::from(slot)].m_bChatLock {
            return;
        }
        let me = &self.players[usize::from(slot)];
        let mut say = |byMessageType: u8, name: &str, text: &str| {
            let line = _announ_message_receipt_udp {
                byMessageType,
                bySenderRace: me.race_index(),
                dwSenderSerial: me.m_dwAvatorSerial,
                wszSenderName: name.to_string(),
                byPvpGrade: 0,
                bySubType: 0,
                wszChatData: text.to_string(),
            };
            Self::send_to(out, slot, line.encode());
        };
        let all = &self.m_Greetings;
        say(GREETING_GM, &all.gm.0, &all.gm.1);
        if let Some((name, text)) = all.race.get(usize::from(me.race_index())) {
            say(GREETING_RACE, name, text);
        }
        if let (Some((g, _)), Some(text)) = (self.guild_of(slot), all.guild.get(&me.m_dwGuildSerial)) {
            let name = g.master().map_or(&g.m_wszName, |m| &m.m_wszName);
            say(GREETING_GUILD, name, text);
        }
    }

    /// `StealChatMsg` (`.c:448456`): one operator reads every line of one character.
    pub(crate) fn steal_chat(&self, slot: u16, kind: u8, text: &str, out: &mut Vec<ClientGateCommand>) {
        let Some((listener, serial)) = self.m_ChatSteal else { return };
        let me = &self.players[usize::from(slot)];
        let reader = &self.players[usize::from(listener)];
        if me.m_dwAvatorSerial == serial && reader.m_bLoad && reader.m_bLive {
            let line = StolenChat {
                kind,
                serial,
                name: &me.m_wszAvatorName,
                race: me.race_index(),
                grade: reader.m_byPvpGrade,
                text,
            };
            Self::send_to(out, listener, line.encode());
        }
    }

    /// `%steal <name>|off` (`.c:282850`). The kinds "race" and "boss" never worked in the original.
    pub(crate) fn gm_steal_chat(&mut self, slot: u16, name: &str) -> bool {
        if name.eq_ignore_ascii_case("off") {
            self.m_ChatSteal = None;
            return true;
        }
        let found = self.players.iter().find(|p| p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(name));
        let Some(serial) = found.map(|p| p.m_dwAvatorSerial) else { return false };
        // Who listens first keeps the line until he leaves or gives it up.
        if self.m_ChatSteal.is_some_and(|(who, _)| who != slot && self.players[usize::from(who)].m_bLoad) {
            return false;
        }
        self.m_ChatSteal = Some((slot, serial));
        true
    }

    // --------------------------------------------------------- places

    /// `CheckPos_Region` (`.c:96941`): `[8, 6]`, and the friends and the guild learn it too.
    pub(crate) fn check_region(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let at = usize::from(slot);
        let p = &self.players[at];
        let Some(map) = self.maps.get(usize::from(p.m_wMapIndex)).filter(|_| p.m_bLoad && p.m_bMapIn) else {
            return;
        };
        let (min, max) = (map.m_Bsp.bb_min, map.m_Bsp.bb_max);
        let size = [0, 2].map(|i| f32::from(max[i]) - f32::from(min[i]));
        let region = self
            .data_tables
            .as_deref()
            .and_then(|t| t.regions.iter().find(|r| map.m_pMapSet.m_strCode.eq_ignore_ascii_case(&r.map)))
            .map_or(NO_REGION, |r| {
                r.index_at(p.m_fCurPos[0] - f32::from(min[0]), f32::from(max[2]) - p.m_fCurPos[2], size)
            });
        let now = Some((p.m_wMapIndex, region));
        if self.players[at].m_Region == now {
            return;
        }
        self.players[at].m_Region = now;
        Self::send_to(out, slot, _alter_region_inform_zocl { wRegionIndex: region }.encode());
        self.buddy_pos_inform(slot, out);
        if self.players[at].m_EP.have(have::STATE_44) <= 0.0 {
            self.guild_pos_inform(slot, out);
        }
    }

    pub(crate) fn tick_notices(&mut self, out: &mut Vec<ClientGateCommand>) {
        let (now, step) = (self.now_ms(), self.cfg.tick_interval_ms.max(1));
        if now % REGION_CHECK_MS < step {
            for slot in 0..self.players.len() as u16 {
                self.check_region(slot, out);
            }
        }
        // `m_tmrGroupTargeting` (`.c:49706`).
        if now % GROUP_TARGET_MS < step {
            self.tick_group_targets(out);
        }
        // `.c:53977`: how many PvP points a player of a PC room can win at most.
        if now % PREMIUM_POINT_INFORM_MS < step && now >= step {
            let Some(tables) = self.data_tables.clone() else { return };
            for slot in 0..self.players.len() as u16 {
                let p = &self.players[usize::from(slot)];
                if p.m_bLoad && p.m_bMapIn && self.in_pc_room(slot) {
                    let most = tables.pvp_cash_ini.most(p.m_byLevel, true) as i32;
                    Self::send_to(out, slot, RfFrame::new(59, 15, most.to_le_bytes().to_vec()));
                }
            }
        }
    }

    // --------------------------------------------------------- shine

    /// The second half of `SenseState` (`.c:54982`): `[4, 41]`.
    pub(crate) fn sense_state_ex(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let next = self.player_state_flag_ex(&self.players[usize::from(slot)]);
        let p = &mut self.players[usize::from(slot)];
        if std::mem::replace(&mut p.m_dwLastStateEx, next) != next {
            let dwSerial = p.m_dwAvatorSerial;
            let dwStateFlagEx = [next as u32, (next >> 32) as u32];
            out.push(ClientGateCommand::CircleReport {
                recipients: self.current_aoi_for_slot(slot),
                except_slot: None,
                frame: _state_inform_ex_zocl { dwSerial, dwStateFlagEx }.encode(),
            });
        }
    }

    pub(crate) fn player_state_flag_ex(&self, p: &CPlayer) -> u64 {
        let animus = self.animus.get(usize::from(p.m_wSlotIndex)).is_some_and(|a| a.m_bLive);
        let bullet = animus
            && p.m_dbEmbellish.m_pStorageList.iter().filter(|i| i.m_bLoad && i.m_byTableCode == TABLE_BULLET).any(|i| {
                let row = self.data_tables.as_deref().and_then(|t| t.bullet_row(i.m_wItemIndex));
                row.is_some_and(|r| r.m_strBulletType.trim_end_matches('\0') == "Q")
            });
        p.state_flag_ex(animus, bullet)
    }

    /// `AutoCharge_Booster` (`.c:54735`), every two seconds: a running MAU burns its booster.
    pub(crate) fn charge_booster(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let parked = Some(&self.parking_units[usize::from(slot)]).filter(|u| u.m_bLive);
        let p = &self.players[usize::from(slot)];
        let Some(at) = parked.map(|u| u.m_byUnitSlotIndex).or(p.m_MountedUnitSlot) else { return };
        let unit = p.m_UnitSlots[usize::from(at)];
        let most = self.data_tables.as_deref().and_then(|t| t.unit_part_row(5, unit.m_byPart[5]));
        let most = most.map_or(0, |row| row.m_nBstCha);
        let change = match p.m_bMove && parked.is_none() {
            true if p.m_byMoveType == 1 => -2,
            true => 0,
            false => 2,
        };
        if most == 0 || change == 0 {
            return;
        }
        let new = (i32::from(unit.m_wBooster) + change).min(most).max(0) as u16;
        if new != unit.m_wBooster {
            self.players[usize::from(slot)].m_UnitSlots[usize::from(at)].m_wBooster = new;
            let told = _unit_booster_inform_zocl { bySlotIndex: at, wBoosterGauge: new };
            Self::send_to(out, slot, told.encode());
        }
    }

    // --------------------------------------------------------- requests

    /// `[7, 46]` -> `[7, 47]` and `[7, 48]` (`.c:90118`, `.c:194996`).
    pub(crate) fn soccer_ball(&mut self, slot: u16, payload: &[u8], out: &mut Vec<ClientGateCommand>) {
        let Some(serial) = payload.first_chunk().map(|b| u16::from_le_bytes(*b)) else { return };
        if !self.players[usize::from(slot)].m_bLoad {
            return;
        }
        let taken = self.take_soccer_ball(slot, serial, out);
        let byRet = taken.err().unwrap_or(0);
        Self::send_to(out, slot, _use_soccer_ball_result_zocl { byRet, wSerial: serial }.encode());
        if let Ok(wItemIndex) = taken {
            let p = &self.players[usize::from(slot)];
            let told = _use_soccer_ball_inform_zocl {
                dwObjSerial: p.m_dwAvatorSerial,
                wItemIndex,
                bTake: p.m_wSoccerBall.is_some(),
            };
            out.push(ClientGateCommand::CircleReport {
                recipients: self.current_aoi_for_slot(slot),
                except_slot: Some(slot),
                frame: told.encode(),
            });
            self.SenseState(slot, out);
        }
    }

    fn take_soccer_ball(&mut self, slot: u16, serial: u16, out: &mut Vec<ClientGateCommand>) -> Result<u16, u8> {
        let p = &mut self.players[usize::from(slot)];
        let refused = [
            (1, !p.m_bMapIn),
            (2, !p.m_bLive),
            (3, p.m_byStandType == 1),
            (4, p.m_bSiegeMode),
            (5, p.is_riding()),
            (6, p.m_EP.state(state::STUN) || p.m_EP.state(state::SLEEP)),
        ];
        if let Some((code, _)) = refused.iter().find(|r| r.1) {
            return Err(*code);
        }
        let Some(item) = p.m_dbInven.GetPtrFromSerial(serial) else {
            Self::send_adjust_amount(slot, serial, 0, out);
            return Err(7);
        };
        if item.m_byTableCode != TABLE_BALL {
            return Err(7);
        }
        if item.m_bLock {
            return Err(8);
        }
        let index = item.m_wItemIndex;
        p.m_wSoccerBall = if p.m_wSoccerBall.is_some() { None } else { Some(serial) };
        p.m_wEquipVer = p.m_wEquipVer.wrapping_add(1).max(1);
        Ok(index)
    }

    /// `[13, 145]` -> `[13, 146]` (`.c:212490`).
    pub(crate) fn logout_time(&self, slot: u16, now: u32, out: &mut Vec<ClientGateCommand>) {
        let last = self.players[usize::from(slot)].m_dwLastConnUnix;
        let away = if last == 0 { 0 } else { now.saturating_sub(last) };
        let answer = _tl_logout_time_zocl {
            bEnable: i32::from(away >= 60 * u32::from(self.m_TimeLimit.ini.end_minutes())),
            dwAccumLogoutTime: away,
        };
        Self::send_to(out, slot, answer.encode());
    }

    /// `[52, 1]`: without a web agent the original answers that the message was not sent
    /// (`.c:286599`).
    pub(crate) fn boss_message(&self, slot: u16, payload: &[u8], out: &mut Vec<ClientGateCommand>) {
        let known = payload.first().is_some_and(|len| *len <= 48);
        if self.players[usize::from(slot)].m_bLoad && known {
            Self::send_to(out, slot, RfFrame::new(52, 2, vec![1]));
        }
    }

    /// `pc_PlayAttack_Test` (`.c:72670`), `[5, 5]` -> `[5, 12]`: a shot at nothing costs a bullet.
    pub(crate) fn attack_test(
        &mut self,
        slot: u16,
        req: &_attack_test_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let at = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else { return };
        let effect = (req.byEffectCode != u8::MAX).then_some(usize::from(req.byEffectCode));
        let part_ok = req.byWeaponPart == u8::MAX || req.byWeaponPart < 2;
        let known = effect.is_none_or(|c| {
            tables.m_tblEffectData.get(c).is_some_and(|t| t.GetRecord(usize::from(req.byEffectIndex)).is_some())
        });
        if !self.players[at].m_bMapIn || !part_ok || !known {
            return;
        }
        let mut told = _attack_test_inform_zocl {
            dwAtterSerial: self.players[at].m_dwAvatorSerial,
            wBulletIndex: NO_ITEM,
            byEffectCode: req.byEffectCode,
            byEffectIndex: req.byEffectIndex,
            byEffectLv: 1,
            byWeaponPart: req.byWeaponPart,
            zTar: req.zTar,
        };
        if let Some(unit_slot) = self.players[at].m_MountedUnitSlot {
            let arm = usize::from(req.byWeaponPart.min(1));
            let unit = &mut self.players[at].m_UnitSlots[usize::from(unit_slot)];
            let (index, left) = split_unit_bullet(unit.m_dwBullet[arm]);
            let gun = tables.unit_part_row(3 + arm, unit.m_byPart[3 + arm]);
            let Some(gun) = gun.filter(|_| left != 0 && left != u16::MAX) else { return };
            let left = left.saturating_sub(gun.m_nNeedBt.clamp(0, i32::from(u16::MAX)) as u16);
            unit.m_dwBullet[arm] = if left == 0 { u32::MAX } else { join_unit_bullet(index, left) };
            let mut body = vec![req.byWeaponPart];
            body.extend(left.to_le_bytes());
            Self::send_to(out, slot, RfFrame::new(5, 22, body));
            told.wBulletIndex = index;
        } else {
            if let Some(weapon) = self.players[at].weapon_param(Some(&tables)).into() {
                if let Ok(Some(ammo)) = self.find_ammo(slot, req.wBulletSerial, &weapon, false, out) {
                    self.use_ammo(slot, &ammo, 1, out);
                }
            }
            let p = &self.players[at];
            let index = usize::from(req.byEffectIndex);
            told.byEffectLv = match effect {
                Some(0) => p.m_pmMst.m_lvSkill.get(index).copied().unwrap_or(1),
                Some(1) => {
                    let row = tables.decode_force_effect(index);
                    let known = p.m_dbForce.m_pStorageList.iter().find(|i| {
                        i.m_bLoad && tables.resolve_force_effect_index_from_item(i.m_wItemIndex).map(usize::from) == Some(index)
                    });
                    row.zip(known).map_or(1, |(r, i)| GetSFLevel(r.m_nLv, i.m_dwDur as u32))
                }
                _ => 1,
            };
        }
        self.break_stealth(slot);
        out.push(ClientGateCommand::CircleReport {
            recipients: self.current_aoi_for_slot(slot),
            except_slot: None,
            frame: told.encode(),
        });
    }
}

#[cfg(test)]
#[path = "notices_tests.rs"]
mod tests;
