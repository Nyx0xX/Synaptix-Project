//! The selected target of a player: `[13, 26]` and what the client is told about it afterwards
//! (`_check_target_object`, N 118447).

#![allow(non_snake_case)]

use zs_protocol::combat_wire::CalcEffectBit;
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::{_set_target_object_request_clzo, _set_target_object_result_zocl};

use crate::combat::_sf_continous;
use crate::effect_param::state;
use crate::{CMainThread, ClientGateCommand};

/// `CPlayer::__target`.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct Target {
    kind: (u8, u8),
    index: u16,
    serial: u32,
    /// Last health the client was told, in 1/10,000.
    rate: u16,
    /// Last effect list the client was told.
    effects: Option<Vec<u8>>,
}

/// `m_GroupTargetObject`: the mark of a leader.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct GroupTarget {
    pub id: u8,
    pub index: u16,
    pub serial: u32,
}

/// Where an object is.
pub(crate) struct Place {
    pub live: bool,
    pub serial: u32,
    pub map: u16,
    pub layer: u16,
    pub pos: [f32; 3],
}

/// What the server knows about an object that can be selected.
struct Seen {
    rate: u16,
    /// PvP grade of a player.
    grade: u8,
}

/// Answer codes of `[13, 27]`.
const NO_OBJECT: u8 = 1;
const DEAD: u8 = 2;
const OTHER_SERIAL: u8 = 3;
const HIDDEN: u8 = 4;

fn rate(hp: u32, max: u32) -> u16 {
    (u64::from(hp) * 10_000 / u64::from(max.max(1))).min(10_000) as u16
}

impl crate::CPlayer {
    pub(crate) fn selected_monster(&self) -> Option<(u16, u32)> {
        let monster = (0, zs_protocol::monster_wire::OBJ_ID_MONSTER);
        self.m_Target.as_ref().filter(|t| t.kind == monster).map(|t| (t.index, t.serial))
    }

    pub(crate) fn targets_monster(&self, index: u16, serial: u32) -> bool {
        self.selected_monster() == Some((index, serial))
    }
}

fn running(list: &[_sf_continous]) -> impl Iterator<Item = &_sf_continous> {
    list.iter().filter(|e| e.m_bExist)
}

impl CMainThread {
    /// The object with this kind, id, index and serial on the map of the player.
    fn see_object(&self, slot: u16, kind: (u8, u8), index: u16, serial: u32) -> Result<Seen, u8> {
        let map = self.players[usize::from(slot)].m_wMapIndex;
        let at = usize::from(index);
        let seen = |live: bool, own: u32, at_map: u16, rate: u16| match (live, own == serial) {
            (false, _) => Err(DEAD),
            (_, false) => Err(OTHER_SERIAL),
            _ if at_map != map => Err(NO_OBJECT),
            _ => Ok(Seen { rate, grade: 0 }),
        };
        let holy_map = self.m_HolySys.m_wMapIndex;
        match kind {
            (0, 0) => {
                let p = self.players.get(at).filter(|p| p.m_bLoad).ok_or(NO_OBJECT)?;
                let found = seen(p.m_bLive, p.m_dwAvatorSerial, p.m_wMapIndex, rate(p.m_dwHP, p.m_dwMaxHP))?;
                if p.m_EP.state(state::TRANSPARENT) {
                    return Err(HIDDEN);
                }
                Ok(Seen { grade: p.m_byPvpGrade, ..found })
            }
            (0, 1) => {
                let m = self.monsters.get(at).ok_or(NO_OBJECT)?;
                seen(m.m_bLive, m.m_dwObjSerial, m.m_wMapIndex, rate(m.m_dwHP, m.m_dwMaxHP))
            }
            // Clients know a shop by its store number instead of its object serial.
            (0, 2) => {
                let is_npc = self.m_Npcs.iter().any(|n| {
                    n.m_bLive && n.m_wMapIndex == map && (n.m_dwSerial == serial || n.m_dwStoreIndex == serial)
                });
                let is_store = self
                    .m_Stores
                    .iter()
                    .any(|s| s.m_dwStoreIndex == serial && s.m_wMapIndex == map);
                (is_npc || is_store).then_some(Seen { rate: 10_000, grade: 0 }).ok_or(NO_OBJECT)
            }
            (0, 3) => {
                let a = self.animus.get(at).ok_or(NO_OBJECT)?;
                seen(a.m_bLive, a.m_dwObjSerial, a.m_wMapIndex, rate(a.m_dwHP, a.m_dwMaxHP))
            }
            (0, 4) => {
                let t = self.guard_towers.get(at).ok_or(NO_OBJECT)?;
                seen(t.m_bLive, t.m_dwObjSerial, t.m_wMapIndex, rate(t.m_dwHP, t.m_dwMaxHP))
            }
            (0, 5) => {
                let s = self.m_HolySys.m_Stones.get(at).ok_or(NO_OBJECT)?;
                seen(s.m_bLive, s.m_dwObjSerial, holy_map, s.hp_rate())
            }
            (0, 6) => {
                let k = &self.m_HolySys.m_Keeper;
                seen(k.m_bLive, k.m_dwObjSerial, holy_map, rate(k.m_dwHP, k.m_dwMaxHP))
            }
            (0, 7) => {
                let t = self.traps.get(at).ok_or(NO_OBJECT)?;
                let max = t.m_Row.m_fMaxHP as u32;
                seen(t.m_bLive, t.m_dwObjSerial, t.m_wMapIndex, rate(t.m_dwHP, max))
            }
            _ => Err(NO_OBJECT),
        }
    }

    /// The place of an object of kind 0.
    pub(crate) fn object_place(&self, id: u8, index: u16) -> Option<Place> {
        let at = usize::from(index);
        let place = |live, serial, map, layer, pos| Some(Place { live, serial, map, layer, pos });
        let holy = self.m_HolySys.m_wMapIndex;
        match id {
            0 => {
                let p = self.players.get(at).filter(|p| p.m_bLoad)?;
                place(p.m_bLive, p.m_dwAvatorSerial, p.m_wMapIndex, p.m_wMapLayer, p.m_fCurPos)
            }
            1 => {
                let m = self.monsters.get(at)?;
                place(m.m_bLive, m.m_dwObjSerial, m.m_wMapIndex, m.m_wMapLayer, m.m_fCurPos)
            }
            2 => {
                let n = self.m_Npcs.get(at)?;
                place(n.m_bLive, n.m_dwSerial, n.m_wMapIndex, 0, n.m_fCurPos)
            }
            3 => {
                let a = self.animus.get(at)?;
                let layer = self.players.get(at).map_or(0, |p| p.m_wMapLayer);
                place(a.m_bLive, a.m_dwObjSerial, a.m_wMapIndex, layer, a.m_fCurPos)
            }
            4 => {
                let t = self.guard_towers.get(at)?;
                place(t.m_bLive, t.m_dwObjSerial, t.m_wMapIndex, t.m_wMapLayer, t.m_fCurPos)
            }
            5 => {
                let s = self.m_HolySys.m_Stones.get(at)?;
                place(s.m_bLive, s.m_dwObjSerial, holy, 0, s.m_fCurPos)
            }
            6 => {
                let k = &self.m_HolySys.m_Keeper;
                place(k.m_bLive, k.m_dwObjSerial, holy, 0, k.m_fCurPos)
            }
            7 => {
                let t = self.traps.get(at)?;
                place(t.m_bLive, t.m_dwObjSerial, t.m_wMapIndex, t.m_wMapLayer, t.m_fCurPos)
            }
            _ => None,
        }
    }

    /// Native: `CPlayer::pc_SetTargetObjectRequest` (N 117860), `[13, 26]` -> `[13, 27]`.
    pub fn pc_SetTargetObjectRequest(
        &mut self,
        slot: u16,
        req: &_set_target_object_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if !self.players.get(idx).is_some_and(|p| p.m_bLoad) {
            return;
        }
        let kind = (req.byKind, req.byID);
        let seen = self.see_object(slot, kind, req.wIndex, req.dwSerial);
        let (byRetCode, found) = match &seen {
            Ok(found) => (0, Some(found)),
            Err(code) => (*code, None),
        };
        let frame = _set_target_object_result_zocl {
            byRetCode,
            byKind: req.byKind,
            byID: req.byID,
            dwSerial: req.dwSerial,
            wHPRate: found.map_or(0, |f| f.rate),
            byGrade: found.map_or(0, |f| f.grade),
            bForce: false,
        };
        out.push(Self::frame_for_slot(slot, frame.encode()));
        if let Some(found) = found {
            self.players[idx].m_Target = Some(Target {
                kind,
                index: req.wIndex,
                serial: req.dwSerial,
                rate: found.rate,
                effects: None,
            });
            self.send_target_effects(slot, out);
        }
    }

    /// Every loop: `[13, 29]` when the health of the target moved by more than 1 %, and the
    /// effects on it when they changed.
    pub(crate) fn tick_targets(&mut self, out: &mut Vec<ClientGateCommand>) {
        for slot in 0..self.players.len() as u16 {
            let idx = usize::from(slot);
            let Some(target) = self.players[idx].m_Target.as_ref() else { continue };
            if !self.players[idx].m_bMapIn {
                continue;
            }
            let (kind, serial, told) = (target.kind, target.serial, target.rate);
            let now = match self.see_object(slot, kind, target.index, serial) {
                Ok(seen) => seen.rate,
                Err(HIDDEN) => continue,
                Err(_) => {
                    self.players[idx].m_Target = None;
                    continue;
                }
            };
            if now.abs_diff(told) > 100 {
                if let Some(target) = self.players[idx].m_Target.as_mut() {
                    target.rate = now;
                }
                let mut b = vec![kind.0, kind.1];
                b.extend_from_slice(&serial.to_le_bytes());
                b.extend_from_slice(&now.to_le_bytes());
                out.push(Self::frame_for_slot(slot, RfFrame::new(13, 29, b)));
            }
            self.send_target_effects(slot, out);
        }
    }

    /// `[13, 100]` for a monster (N 109495): serial u32, count u8, effect codes u16. `[13, 112]`
    /// for a player (N 109563): the harmful effects as {code u16, stacks u8}.
    fn send_target_effects(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(target) = &self.players[usize::from(slot)].m_Target else { return };
        let mut cells = Vec::new();
        let code = |e: &_sf_continous| CalcEffectBit(u16::from(e.m_byEffectCode), e.m_wEffectIndex);
        let sub = match target.kind {
            (0, 0) => {
                let Some(p) = self.players.get(usize::from(target.index)) else { return };
                for e in running(&p.m_SFCont[0]) {
                    cells.extend_from_slice(&code(e).to_le_bytes());
                    cells.push(e.m_nCumulCounter.clamp(0, 255) as u8);
                }
                112
            }
            (0, 1) => {
                let Some(m) = self.monsters.get(usize::from(target.index)) else { return };
                let lists = m.m_SFCont.iter().flat_map(|c| c.iter());
                let row = self.data_tables.as_ref();
                let row = row.and_then(|t| t.monster_combat_row(usize::from(m.m_wRecIndex)));
                let most = row.map_or(0, |r| r.m_nInjuryLimit.clamp(0, 8)) as usize;
                for e in lists.flat_map(|l| running(l)).take(most) {
                    cells.extend_from_slice(&code(e).to_le_bytes());
                }
                100
            }
            _ => return,
        };
        if target.effects.as_ref() == Some(&cells) {
            return;
        }
        let cell = if sub == 112 { 3 } else { 2 };
        let mut b = target.serial.to_le_bytes().to_vec();
        b.push((cells.len() / cell) as u8);
        b.extend_from_slice(&cells);
        if let Some(target) = self.players[usize::from(slot)].m_Target.as_mut() {
            target.effects = Some(cells);
        }
        out.push(Self::frame_for_slot(slot, RfFrame::new(13, sub, b)));
    }
}
