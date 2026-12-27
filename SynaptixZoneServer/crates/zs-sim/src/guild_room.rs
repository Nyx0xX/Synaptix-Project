//! Guild rooms: 20 small and 10 large ones for each race, each a layer of its map.
//!
//! Native: `CGuildRoomSystem` / `CGuildRoomInfo` (`.c:314800-317110`),
//! `CPlayer::pc_GuildRoom*Request` (`.c:86385-86740`).

#![allow(non_snake_case)]

use zs_protocol::frame::RfFrame;
use zs_protocol::guild_wire::*;
use zs_world::CMapData;

use crate::guild::{CLASS_COMMITTEE, CLASS_MASTER};
use crate::{CMainThread, ClientGateCommand};

/// `CGuildRoomInfo::sm_RoomInfo`: price, seconds, smallest guild grade and number of rooms.
const ROOM_KINDS: [(u32, u32, u8, u16); 2] =
    [(5_000_000, 604_800, 2, 20), (20_000_000, 2_592_000, 3, 10)];
const ROOM_MAPS: [[&str; 2]; 3] =
    [["BellaGSD", "BellaGSP"], ["CoraGSD", "CoraGSP"], ["AccGSD", "AccGSP"]];
const MAX_ROOM_GUESTS: usize = 100;
/// Where a guest comes out: map and portal.
const ROOM_EXIT: [(&str, &str); 3] = [
    ("NeutralB", "dpfrom_bellato_camp"),
    ("NeutralC", "dpfrom_cora_camp"),
    ("NeutralA", "dpfrom_accretia_camp"),
];
/// Type byte of `[27, 110]` when the rent is over.
const ROOM_TIME_OVER: u8 = 100;
/// `byMapOutType` of a move by the server.
pub(crate) const MAP_OUT_RECALL: u8 = 3;

const OK: u8 = 10;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct GuildRoom {
    pub guild: u32,
    pub race: u8,
    pub room_type: u8,
    pub layer: u16,
    /// Unix second at which the rent ends.
    pub until: u32,
    /// Serials of the characters inside.
    guests: Vec<u32>,
}

impl GuildRoom {
    pub fn new(guild: u32, race: u8, room_type: u8, layer: u16, until: u32) -> Self {
        Self { guild, race, room_type, layer, until, guests: Vec::new() }
    }
}

#[derive(Debug, Clone, Default)]
pub struct GuildRooms {
    pub m_Rooms: Vec<GuildRoom>,
}

impl GuildRooms {
    pub fn room_of(&self, race: u8, guild: u32) -> Option<&GuildRoom> {
        self.m_Rooms.iter().find(|r| r.guild == guild && r.race == race)
    }

    fn free_layer(&self, race: u8, room_type: u8) -> Option<u16> {
        let used = |layer: &u16| {
            self.m_Rooms
                .iter()
                .any(|r| (r.race, r.room_type, r.layer) == (race, room_type, *layer))
        };
        (0..ROOM_KINDS[usize::from(room_type)].3).find(|layer| !used(layer))
    }
}

impl CMainThread {
    pub(crate) fn map_by_code(&self, code: &str) -> Option<(u16, &CMapData)> {
        let same = |m: &CMapData| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(code);
        self.maps.iter().position(same).map(|i| (i as u16, &self.maps[i]))
    }

    /// `[27, 102]` (`.c:86385`).
    pub fn pc_GuildRoomRentRequest(
        &mut self,
        slot: u16,
        req: &_guildroom_rent_request_clzo,
        now: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad && p.m_bMapIn) {
            return;
        }
        let (ret, sub) = match self.rent_guild_room(slot, req, now, out) {
            Ok(()) => (OK, 0),
            Err(codes) => codes,
        };
        let result = _guildroom_rent_result_zocl {
            byRetCode: ret,
            bySubRetCode: sub,
            byRoomType: req.byRoomType,
        };
        out.push(ClientGateCommand::SendFrame { slot, frame: result.encode() });
        if ret == OK {
            if let Some((g, _)) = self.guild_of(slot) {
                g.send_all(&guild_byte(110, req.byRoomType), out);
            }
        }
    }

    fn rent_guild_room(
        &mut self,
        slot: u16,
        req: &_guildroom_rent_request_clzo,
        now: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), (u8, u8)> {
        let kind = req.byRoomType;
        let (cost, seconds, grade, _) =
            *ROOM_KINDS.get(usize::from(kind)).ok_or((7, 0))?;
        let (g, me) = self
            .guild_of(slot)
            .filter(|(g, _)| g.m_dwSerial == req.dwGuildSerial)
            .ok_or((6, 0))?;
        if !matches!(me.m_byClassInGuild, CLASS_COMMITTEE | CLASS_MASTER) {
            return Err((2, 0));
        }
        if g.m_dTotalDalant < f64::from(cost) {
            return Err((8, 0));
        }
        if g.m_byGrade < grade {
            return Err((9, 0));
        }
        let (guild, race) = (g.m_dwSerial, g.m_byRace);
        if self.m_GuildRooms.room_of(race, guild).is_some() {
            return Err((3, 0));
        }
        let layer = self.m_GuildRooms.free_layer(race, kind).ok_or((5, 2))?;
        let until = now.saturating_add(seconds);
        self.m_GuildRooms.m_Rooms.push(GuildRoom::new(guild, race, kind, layer, until));
        if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) {
            g.io_money((0, "GuildRoom Rent"), GUILD_IO_NORMAL, [-f64::from(cost), 0.0], out);
        }
        Ok(())
    }

    /// `[27, 104]` (`.c:86512`).
    pub fn pc_GuildRoomEnterRequest(
        &mut self,
        slot: u16,
        req: &_guildroom_enter_request_clzo,
        now: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players.get(usize::from(slot)).is_some_and(|p| p.m_bLoad) {
            return;
        }
        let frame = match self.enter_guild_room(slot, req.dwGuildSerial, now, out) {
            Ok(result) => result,
            Err((ret, sub)) => _guildroom_enter_result_zocl {
                byRetCode: ret,
                byRetSubCode: sub,
                byMapIndex: 0,
                wMapLayerIndex: 0,
                sNewPos: [0; 3],
                restTime: 0,
            },
        };
        out.push(ClientGateCommand::SendFrame { slot, frame: frame.encode() });
    }

    fn enter_guild_room(
        &mut self,
        slot: u16,
        guild: u32,
        now: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<_guildroom_enter_result_zocl, (u8, u8)> {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn {
            return Err((5, 3));
        }
        if p.is_riding() {
            return Err((6, 3));
        }
        if p.m_byStandType == 1 {
            return Err((7, 3));
        }
        let serial = p.m_dwAvatorSerial;
        let mine = self.guild_of(slot).is_some_and(|(g, _)| g.m_dwSerial == guild);
        if !mine {
            return Err((1, 3));
        }
        let rooms = &self.m_GuildRooms.m_Rooms;
        let at = rooms.iter().position(|r| r.guild == guild).ok_or((2, 3))?;
        let room = &rooms[at];
        if room.guests.contains(&serial) {
            return Err((3, 2));
        }
        if room.guests.len() >= MAX_ROOM_GUESTS {
            return Err((3, 3));
        }
        let code = ROOM_MAPS[usize::from(room.race.min(2))][usize::from(room.room_type.min(1))];
        let (layer, until) = (room.layer, room.until);
        let map = self.map_by_code(code).map(|(i, _)| i).ok_or((4, 0))?;
        let pos = self.random_portal_pos(map, None).ok_or((4, 0))?;
        self.m_GuildRooms.m_Rooms[at].guests.push(serial);
        self.change_map(slot, map, layer, pos, MAP_OUT_RECALL, out);
        Ok(_guildroom_enter_result_zocl {
            byRetCode: OK,
            byRetSubCode: 0,
            byMapIndex: map as u8,
            wMapLayerIndex: layer,
            sNewPos: pos.map(|v| v as i16),
            restTime: until.saturating_sub(now) as i32,
        })
    }

    /// A random place in a portal; without a code the first portal of the map.
    pub(crate) fn random_portal_pos(&mut self, map: u16, code: Option<&str>) -> Option<[f32; 3]> {
        let (a, b) = (self.m_CombatRng.next_f32(), self.m_CombatRng.next_f32());
        let map = self.maps.get(usize::from(map))?;
        let portal = match code {
            Some(code) => map.GetPortal(code)?,
            None => map.m_pPortal.first()?,
        };
        Some(map.rand_pos_in(portal.dummy.as_ref()?, a, b))
    }

    /// `[27, 106]` (`.c:86660`).
    pub fn pc_GuildRoomOutRequest(
        &mut self,
        slot: u16,
        req: &_guildroom_enter_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(p) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else {
            return;
        };
        let ret = if !p.m_bMapIn {
            4
        } else if p.is_riding() {
            5
        } else if p.m_byStandType == 1 {
            6
        } else if p.m_dwGuildSerial == 0 || p.m_dwGuildSerial != req.dwGuildSerial {
            1
        } else if !self.put_out_of_guild_room(slot, out) {
            2
        } else {
            return;
        };
        let fail = _guildroom_out_result_zocl {
            byRetCode: ret,
            byMapIndex: 0,
            wMapLayerIndex: 0,
            sNewPos: [0; 3],
        };
        out.push(ClientGateCommand::SendFrame { slot, frame: fail.encode() });
    }

    /// Moves a guest back to the camp of the race. Returns `false` when not in a room.
    pub(crate) fn put_out_of_guild_room(
        &mut self,
        slot: u16,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        if !self.forget_guild_room_guest(slot) {
            return false;
        }
        let race = usize::from(self.players[usize::from(slot)].race_index()).min(2);
        let (code, portal) = ROOM_EXIT[race];
        let Some(map) = self.map_by_code(code).map(|(i, _)| i) else {
            return false;
        };
        let Some(pos) = self.random_portal_pos(map, Some(portal)) else {
            tracing::warn!(code, portal, "exit of the guild room is not on the map");
            return false;
        };
        self.change_map(slot, map, 0, pos, MAP_OUT_RECALL, out);
        let result = _guildroom_out_result_zocl {
            byRetCode: OK,
            byMapIndex: map as u8,
            wMapLayerIndex: 0,
            sNewPos: pos.map(|v| v as i16),
        };
        out.push(ClientGateCommand::SendFrame { slot, frame: result.encode() });
        true
    }

    /// Removes a character from the guest list, for example when it leaves the world.
    pub(crate) fn forget_guild_room_guest(&mut self, slot: u16) -> bool {
        let serial = self.players[usize::from(slot)].m_dwAvatorSerial;
        let mut found = false;
        for room in &mut self.m_GuildRooms.m_Rooms {
            let before = room.guests.len();
            room.guests.retain(|s| *s != serial);
            found |= room.guests.len() != before;
        }
        found
    }

    /// Ends the rent and puts everybody out (`.c:314950`).
    pub(crate) fn release_guild_room(&mut self, guild: u32, out: &mut Vec<ClientGateCommand>) {
        let rooms = &self.m_GuildRooms.m_Rooms;
        let Some(at) = rooms.iter().position(|r| r.guild == guild) else {
            return;
        };
        for serial in rooms[at].guests.clone() {
            let slot = self.players.iter().position(|p| p.m_bLoad && p.m_dwAvatorSerial == serial);
            if let Some(slot) = slot {
                self.put_out_of_guild_room(slot as u16, out);
            }
        }
        self.m_GuildRooms.m_Rooms.remove(at);
        if let Some(g) = self.m_GuildMgr.m_Guilds.get(&guild) {
            let over: RfFrame = guild_byte(110, ROOM_TIME_OVER);
            g.send_all(&over, out);
        }
    }

    pub(crate) fn is_guild_room_map(&self, map: u16) -> bool {
        self.maps
            .get(usize::from(map))
            .is_some_and(|m| ROOM_MAPS.iter().flatten().any(|c| *c == m.m_pMapSet.m_strCode))
    }

    pub(crate) fn tick_guild_rooms(&mut self, now: u32, out: &mut Vec<ClientGateCommand>) {
        let over = |r: &GuildRoom| (now >= r.until).then_some(r.guild);
        let ended: Vec<u32> = self.m_GuildRooms.m_Rooms.iter().filter_map(over).collect();
        for guild in ended {
            self.release_guild_room(guild, out);
        }
    }
}
