//! Party requests that came after the first bridge: apply, take an applicant, answer an invitation by name.

use godot::prelude::*;
use synaptix_protocol::party::{accept_applicant_payload, apply_payload, away_answer_payload};
use synaptix_protocol::ClientCommand;

use super::SynaptixNetworkBridge;

#[godot_api(secondary)]
impl SynaptixNetworkBridge {
    fn party_request(&mut self, request: (u8, Vec<u8>)) -> bool {
        self.ensure_worker().send_command(ClientCommand::PartyRequest {
            sub_type: request.0,
            payload: request.1,
        })
    }

    /// `[16, 4]`
    #[func]
    pub fn party_apply(&mut self, leader_index: i64) -> bool {
        let Ok(index) = u16::try_from(leader_index) else {
            return false;
        };
        self.party_request(apply_payload(index))
    }

    /// `[16, 6]`
    #[func]
    pub fn party_accept_applicant(&mut self, applicant_index: i64, applicant_serial: i64) -> bool {
        let (Ok(index), Ok(serial)) = (u16::try_from(applicant_index), u32::try_from(applicant_serial)) else {
            return false;
        };
        self.party_request(accept_applicant_payload(index, serial))
    }

    /// `[16, 34]`
    #[func]
    pub fn party_away_answer(&mut self, accept: bool, leader_index: i64, leader_serial: i64) -> bool {
        let (Ok(index), Ok(serial)) = (u16::try_from(leader_index), u32::try_from(leader_serial)) else {
            return false;
        };
        self.party_request(away_answer_payload(accept, index, serial))
    }
}
