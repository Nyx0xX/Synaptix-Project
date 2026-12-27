//! The return gate that force effect 29 opens (`CReturnGateController`, `.c:249509-250100`, and
//! `CReturnGate`, `.c:159010-159310`): a door that takes the owner and the party home.

use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::world_special_wire::{
    _enter_return_gate_request_clzo, _enter_return_gate_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::{CMainThread, ClientGateCommand};

/// `CReturnGateController::Init(.., 0x7E)` (`.c:209201`).
const MAX_GATES: usize = 126;
/// `.c:159086`.
const OPEN_MS: u64 = 50_000;
/// `CReturnGate::IsValidPosition` (`.c:159229`).
const REACH: f32 = 100.0;

/// `byResult` of `[8, 10]` (`.c:249990`, `.c:159126`).
mod error {
    pub const NO_GATE: u8 = 1;
    pub const OWNER_GONE: u8 = 2;
    pub const TOO_FAR: u8 = 3;
    pub const NOT_IN_PARTY: u8 = 4;
    pub const GUILD_BATTLE: u8 = 6;
}

/// Native: `class CReturnGate`.
#[derive(Debug, Clone)]
pub struct CReturnGate {
    m_dwObjSerial: u32,
    m_wOwner: u16,
    m_dwOwnerSerial: u32,
    m_wszOwner: String,
    m_wMapIndex: u16,
    m_wMapLayer: u16,
    m_fCurPos: [f32; 3],
    m_Destination: (u16, [f32; 3]),
    m_u64CloseMs: u64,
}

impl CReturnGate {
    /// `_return_gate_create_zocl` / `_return_gate_fix_position_zocl` (33B).
    fn body(&self, index: usize) -> Vec<u8> {
        let mut body = (index as u16).to_le_bytes().to_vec();
        body.extend(self.m_dwObjSerial.to_le_bytes());
        body.extend(self.m_dwOwnerSerial.to_le_bytes());
        let mut name = [0u8; 17];
        name.iter_mut().zip(self.m_wszOwner.bytes().take(16)).for_each(|(to, from)| *to = from);
        body.extend(name);
        body.extend(float_to_short3(self.m_fCurPos).iter().flat_map(|v| v.to_le_bytes()));
        body
    }
}

/// Native: `CReturnGateController`.
#[derive(Debug, Default)]
pub struct CReturnGateController {
    m_Gates: Vec<Option<CReturnGate>>,
    m_dwSerials: u32,
}

impl CMainThread {
    /// Native: `CPlayer::GetBindMap(.., bIgnoreMapClass = 1)` (`.c:82665`).
    pub(crate) fn bind_place(&self, slot: u16) -> (u16, [f32; 3]) {
        let p = &self.players[usize::from(slot)];
        if p.m_fBindPos != [0.0; 3] {
            return (p.m_wBindMapIndex, p.m_fBindPos);
        }
        zs_world::CMapOperation::GetPosStartMap(&self.maps, p.race_index(), p.m_dwAvatorSerial)
            .unwrap_or((p.m_wMapIndex, p.m_fCurPos))
    }

    /// Native: `CReturnGateController::Open` (`.c:249720`): one gate per player.
    pub(crate) fn open_return_gate(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let p = &self.players[usize::from(slot)];
        let owns = |g: &CReturnGate| g.m_dwOwnerSerial == p.m_dwAvatorSerial;
        if p.m_bInGuildBattle
            || !p.m_bMapIn
            || self.m_ReturnGates.m_Gates.iter().flatten().any(owns)
        {
            return false;
        }
        let gate = CReturnGate {
            m_dwObjSerial: self.m_ReturnGates.m_dwSerials.wrapping_add(1),
            m_wOwner: slot,
            m_dwOwnerSerial: p.m_dwAvatorSerial,
            m_wszOwner: p.m_wszAvatorName.clone(),
            m_wMapIndex: p.m_wMapIndex,
            m_wMapLayer: p.m_wMapLayer,
            m_fCurPos: p.m_fCurPos,
            m_Destination: self.bind_place(slot),
            m_u64CloseMs: self.now_ms() + OPEN_MS,
        };
        let gates = &mut self.m_ReturnGates.m_Gates;
        let index = gates.iter().position(Option::is_none).unwrap_or(gates.len());
        if index >= MAX_GATES {
            return false;
        }
        let frame = RfFrame::new(8, 7, gate.body(index));
        let place = (gate.m_wMapIndex, gate.m_wMapLayer, gate.m_fCurPos);
        self.m_ReturnGates.m_dwSerials = gate.m_dwObjSerial;
        if index == gates.len() {
            gates.push(Some(gate));
        } else {
            gates[index] = Some(gate);
        }
        gate_out.extend(self.circle_report_for_map_pos(place.0, place.1, place.2, None, frame));
        true
    }

    fn close_return_gate(&mut self, index: usize, gate_out: &mut Vec<ClientGateCommand>) {
        if let Some(g) = self.m_ReturnGates.m_Gates.get_mut(index).and_then(Option::take) {
            let frame = RfFrame::new(8, 8, g.m_dwObjSerial.to_le_bytes().to_vec());
            let (map, layer, pos) = (g.m_wMapIndex, g.m_wMapLayer, g.m_fCurPos);
            gate_out.extend(self.circle_report_for_map_pos(map, layer, pos, None, frame));
        }
    }

    /// Native: `CReturnGateController::UpdateClose` (`.c:250018`).
    pub(crate) fn tick_return_gates(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        for index in 0..self.m_ReturnGates.m_Gates.len() {
            let over = self.m_ReturnGates.m_Gates[index].as_ref().is_some_and(|g| {
                now > g.m_u64CloseMs || self.online_master(g.m_wOwner, g.m_dwOwnerSerial).is_none()
            });
            if over {
                self.close_return_gate(index, gate_out);
            }
        }
    }

    /// `[4, 170]` for a player who arrives on the map of an open gate (`.c:159202`).
    pub(crate) fn send_return_gates_to(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        for (i, g) in self.m_ReturnGates.m_Gates.iter().enumerate() {
            let Some(g) = g else { continue };
            if (g.m_wMapIndex, g.m_wMapLayer) == (p.m_wMapIndex, p.m_wMapLayer) {
                let frame = RfFrame::new(4, 170, g.body(i));
                gate_out.push(ClientGateCommand::SendFrame { slot, frame });
            }
        }
    }

    /// Native: `CNetworkEX::EnterReturnGateRequest` (`.c:195412`) and
    /// `CReturnGateController::ProcessEnter` (`.c:249990`): `[8, 9]` -> `[8, 2]`, or `[8, 10]` with
    /// the reason.
    pub fn pc_EnterReturnGateRequest(
        &mut self,
        slot: u16,
        req: &_enter_return_gate_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bMapIn {
            return;
        }
        match self.check_return_gate(slot, usize::from(req.wGateInx)) {
            Ok((map, pos)) => {
                self.change_map(slot, map, 0, pos, 3, gate_out);
                let frame = zs_protocol::move_wire::_move_potal_result_zocl {
                    byRet: 0,
                    byMapIndex: (map & 0xFF) as u8,
                    fStartPos: pos,
                    byZoneCode: 2,
                }
                .encode();
                gate_out.push(ClientGateCommand::SendFrame { slot, frame });
            }
            Err(byResult) => {
                if byResult == error::OWNER_GONE {
                    self.close_return_gate(usize::from(req.wGateInx), gate_out);
                }
                let frame = _enter_return_gate_result_zocl { byResult }.encode();
                gate_out.push(ClientGateCommand::SendFrame { slot, frame });
            }
        }
    }

    fn check_return_gate(&self, slot: u16, index: usize) -> Result<(u16, [f32; 3]), u8> {
        let p = &self.players[usize::from(slot)];
        if p.m_bInGuildBattle {
            return Err(error::GUILD_BATTLE);
        }
        let gate = self.m_ReturnGates.m_Gates.get(index).and_then(Option::as_ref);
        let g = gate.ok_or(error::NO_GATE)?;
        self.online_master(g.m_wOwner, g.m_dwOwnerSerial).ok_or(error::OWNER_GONE)?;
        let away: f32 = (0..3).map(|i| (g.m_fCurPos[i] - p.m_fCurPos[i]).powi(2)).sum();
        // The native check looks at the position only; the map is an addition here.
        if (g.m_wMapIndex, g.m_wMapLayer) != (p.m_wMapIndex, p.m_wMapLayer) || away > REACH * REACH {
            return Err(error::TOO_FAR);
        }
        if g.m_wOwner != slot && !self.party_members(g.m_wOwner).contains(&slot) {
            return Err(error::NOT_IN_PARTY);
        }
        Ok(g.m_Destination)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::test_support::{bodies, fighter, flat_world};
    use zs_protocol::WireMode;

    #[test]
    fn a_return_gate_takes_only_the_owner_and_the_party_home() {
        let mut sim = flat_world(WireMode::Vanilla415, None);
        fighter(&mut sim, 0, 0, 1001, [10.0, 0.0, 20.0]);
        fighter(&mut sim, 1, 0, 1002, [20.0, 0.0, 20.0]);
        sim.players[0].m_fBindPos = [77.0, 0.0, 88.0];
        let mut out = Vec::new();
        assert!(sim.open_return_gate(0, &mut out));
        assert!(!sim.open_return_gate(0, &mut out), "one gate per player");
        let created = &bodies(&out, 1, (8, 7))[0];
        assert_eq!(created.len(), 33);
        assert_eq!(created[27..29], 10i16.to_le_bytes());

        let enter = |sim: &mut CMainThread, slot, gate| {
            let mut out = Vec::new();
            let req = _enter_return_gate_request_clzo { wGateInx: gate };
            sim.pc_EnterReturnGateRequest(slot, &req, &mut out);
            out
        };
        let out = enter(&mut sim, 1, 0);
        assert_eq!(bodies(&out, 1, (8, 10))[0][..], [error::NOT_IN_PARTY]);
        let out = enter(&mut sim, 1, 5);
        assert_eq!(bodies(&out, 1, (8, 10))[0][..], [error::NO_GATE]);
        sim.players[0].m_fCurPos = [300.0, 0.0, 20.0];
        let out = enter(&mut sim, 0, 0);
        assert_eq!(bodies(&out, 0, (8, 10))[0][..], [error::TOO_FAR]);
        sim.players[0].m_fCurPos = [12.0, 0.0, 20.0];
        let out = enter(&mut sim, 0, 0);
        let moved = &bodies(&out, 0, (8, 2))[0];
        assert_eq!((moved[0], moved[14]), (0, 2));
        assert_eq!(sim.players[0].m_fCurPos, [77.0, 0.0, 88.0]);

        let mut out = Vec::new();
        sim.tick_return_gates(&mut out);
        assert!(out.is_empty(), "still open");
        sim.players[0].m_bLoad = false;
        sim.tick_return_gates(&mut out);
        assert_eq!(bodies(&out, 1, (8, 8))[0][..], 1u32.to_le_bytes(), "the owner left");
    }
}
