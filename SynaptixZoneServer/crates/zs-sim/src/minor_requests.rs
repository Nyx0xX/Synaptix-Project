//! Small client requests that belong to no larger system: detector items, NPC call items, talic
//! exchange, map marks of a group, war cries of a race leader and the class change question.
//! `N` numbers point into the decompiled AoP 4.15 server.

#![allow(non_snake_case)]

use zs_data::m4_tables::IsOverLapItem;
use zs_data::GameDataTables;
use zs_protocol::frame::RfFrame;

use crate::chipwar::HolyScene;
use crate::effect_param::state;
use crate::inventory::MAX_OVERLAP_STACK;
use crate::potion::unix_ms;
use crate::{CMainThread, CPlayer, ClientGateCommand, STORAGE_POS_INVEN};

const TABLE_RESOURCE: u8 = 18;
const TABLE_RADAR: u8 = 34;
const TABLE_NPC_LINK: u8 = 35;
/// `_radar_char_list_result_zocl::CharInfo`.
const RADAR_PAGE: usize = 50;
const CRY_SLOTS: usize = 10;
/// `wszCryMsg[65]` with its end.
const CRY_LEN: usize = 64;
const CRYSTAL_PLACES: usize = 24;
/// How long a map mark stays on the screen, in seconds.
const MARK_SEC: u8 = 60;
/// Waiting time between two marks of a party leader, guild master and patriarch.
const MARK_WAIT_MS: [u64; 3] = [60_000, 360_000, 180_000];

/// Native: `CRadarItemMgr` (N 314427-314800).
#[derive(Debug, Clone, Default)]
pub struct Radar {
    /// Record of the detector in use.
    m_wItem: Option<u16>,
    /// Unix time in ms.
    m_u64Ready: u64,
    m_wMap: u16,
    /// Next player and monster to look at; `None` when all were told.
    m_NextPlayer: Option<usize>,
    m_NextMonster: Option<usize>,
}

/// The last mark that a leader set for one kind of group.
#[derive(Debug, Clone, Copy)]
pub struct MapMark {
    m_u64Time: u64,
    m_wMap: u16,
    m_wLayer: u16,
    m_Pos: [f32; 2],
}

fn u16_at(p: &[u8], at: usize) -> Option<u16> {
    Some(u16::from_le_bytes([*p.get(at)?, *p.get(at + 1)?]))
}

fn f32_at(p: &[u8], at: usize) -> Option<f32> {
    Some(f32::from_le_bytes(p.get(at..at + 4)?.try_into().ok()?))
}

fn table_i32(tables: &GameDataTables, table: u8, index: u16, at: usize) -> Option<i32> {
    let row = tables.m_tblItemData.get(usize::from(table))?.GetRecord(usize::from(index))?;
    Some(i32::from_le_bytes(row.get(at..at + 4)?.try_into().ok()?))
}

fn table_text(tables: &GameDataTables, table: u8, index: u16, at: usize) -> Option<String> {
    let row = tables.m_tblItemData.get(usize::from(table))?.GetRecord(usize::from(index))?;
    let cell = row.get(at..at + 64)?;
    let end = cell.iter().position(|b| *b == 0).unwrap_or(cell.len());
    Some(String::from_utf8_lossy(&cell[..end]).into_owned())
}

/// `[7, 52]` `_radar_char_list_result_zocl`: end flag, count, then kind u8, x f32, z f32.
fn radar_list(end: bool, found: &[(u8, [f32; 3])]) -> RfFrame {
    let mut b = vec![u8::from(end), found.len() as u8];
    for (kind, pos) in found {
        b.push(*kind);
        b.extend_from_slice(&pos[0].to_le_bytes());
        b.extend_from_slice(&pos[2].to_le_bytes());
    }
    RfFrame::new(7, 52, b)
}

/// `[13, 114]` `_set_group_map_point_result_zocl`, 12 B (N 110361).
fn map_mark(ret: u8, kind: u8, map: u16, pos: [f32; 2], remain: u8) -> RfFrame {
    let mut b = vec![ret, kind, map as u8];
    b.extend_from_slice(&pos[0].to_le_bytes());
    b.extend_from_slice(&pos[1].to_le_bytes());
    b.push(remain);
    RfFrame::new(13, 114, b)
}

impl CPlayer {
    /// Seconds until the detector can be used again (`CUserDB::CalcRadarDelay`, N 129190). The
    /// time does not pass while the character is offline.
    pub(crate) fn radar_wait_sec(&self) -> u32 {
        ((self.m_Radar.m_u64Ready.saturating_sub(unix_ms()) + 500) / 1000) as u32
    }

    pub(crate) fn set_radar_wait(&mut self, sec: u32) {
        self.m_Radar = Radar { m_u64Ready: if sec == 0 { 0 } else { unix_ms() + u64::from(sec) * 1000 }, ..Radar::default() };
    }
}

impl CMainThread {
    /// Routes the requests of this file; `false` when the packet is not one of them.
    pub(crate) fn minor_request(
        &mut self,
        slot: u16,
        kind: (u8, u8),
        payload: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        let p = &self.players[idx];
        if !(p.m_bLoad && (p.m_bMapIn || kind == (13, 104))) {
            return matches!(
                kind,
                (7, 49 | 51 | 59 | 75) | (11, 28) | (13, 103 | 104 | 113) | (20, 1) | (29, 4)
            );
        }
        match kind {
            (7, 49) => self.pc_UseRadarItem(slot, payload, out),
            (7, 51) => self.pc_RadarCharInfo(slot, out),
            (7, 59) => self.pc_NPCLinkCheckItemRequest(slot, payload, out),
            (7, 75) => self.pc_TalikCrystalExchange(slot, payload, out),
            (11, 28) => self.pc_CanSelectClassRequest(slot, out),
            (13, 103) => self.pc_SetRaceBossCryMsg(slot, payload),
            (13, 104) => {
                let wszCryMsg = self.players[idx].m_CryMsg.clone();
                let frame = zs_protocol::init_wire::_notify_raceboss_cry_msg_request_zocl { wszCryMsg };
                out.push(Self::frame_for_slot(slot, frame.encode()));
            }
            (13, 113) => self.pc_SetGroupMapPointRequest(slot, payload, out),
            (20, 1) => self.object_server_pos(slot, payload, out),
            (29, 4) => self.billing_info(slot, out),
            _ => return false,
        }
        true
    }

    /// Native: `CPlayer::pc_UseRadarItem` (N 90197), `[7, 49]` -> `[7, 50]` and `[7, 52]`. The
    /// materials of the detector are not read: every shipped detector needs none.
    fn pc_UseRadarItem(&mut self, slot: u16, payload: &[u8], out: &mut Vec<ClientGateCommand>) {
        let (Some(&storage), Some(serial)) = (payload.first(), u16_at(payload, 1)) else { return };
        let Some(tables) = self.data_tables.clone() else { return };
        let (idx, now) = (usize::from(slot), unix_ms());
        let p = &self.players[idx];
        let item = p.m_dbInven.GetPtrFromSerial(serial).filter(|_| storage == STORAGE_POS_INVEN);
        let value = |at| item.and_then(|i| table_i32(&tables, TABLE_RADAR, i.m_wItemIndex, at));
        let delay = value(276).map_or(0, |bits| f32::from_bits(bits as u32) as i32);
        let duration = value(428).unwrap_or(0);
        let mut err = match item {
            _ if !p.m_bLive => 3,
            _ if p.is_riding() => 6,
            _ if p.m_bSiegeMode => 7,
            None => 1,
            Some(i) if i.m_byTableCode != TABLE_RADAR || value(276).is_none() => 2,
            Some(_) if duration > delay => 10,
            Some(i) if i.m_bLock => 4,
            Some(_) if p.m_Radar.m_u64Ready > now => 8,
            Some(_) => 0,
        };
        let used = item.map(|i| (i.m_byStorageIndex, i.m_wItemIndex)).filter(|_| err == 0);
        if let Some((at, index)) = used {
            if (self.m_CombatRng.next_u32() % 100) as i32 >= value(424).unwrap_or(0) {
                err = 9;
            }
            self.spend_from_bag(slot, at, 1, out);
            if err == 0 {
                let p = &mut self.players[idx];
                p.set_radar_wait(delay.max(0) as u32);
                p.m_Radar.m_wItem = Some(index);
                p.m_Radar.m_wMap = p.m_wMapIndex;
                (p.m_Radar.m_NextPlayer, p.m_Radar.m_NextMonster) = (Some(0), Some(0));
            }
        }
        let mut b = vec![err];
        b.extend_from_slice(&serial.to_le_bytes());
        b.extend_from_slice(&(delay.max(0) as u32).to_le_bytes());
        out.push(Self::frame_for_slot(slot, RfFrame::new(7, 50, b)));
        if err == 0 {
            self.pc_RadarCharInfo(slot, out);
        }
    }

    /// Native: `CPlayer::pc_RadarCharInfo` (N 90341) and `CRadarItemMgr::RadarProc` (N 314604),
    /// `[7, 51]` -> `[7, 52]`: the next 50 places. Kinds: 0 own race, 1 own patriarch, 2 other
    /// race, 3 patriarch of another race, 4 elite monster. No answer without a detector in use.
    fn pc_RadarCharInfo(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let (idx, now) = (usize::from(slot), unix_ms());
        let me = &self.players[idx];
        let mut radar = me.m_Radar.clone();
        let (Some(index), true, Some(tables)) =
            (radar.m_wItem, radar.m_u64Ready > now, self.data_tables.as_deref())
        else {
            return;
        };
        let sorts = table_text(tables, TABLE_RADAR, index, 360).unwrap_or_default();
        let shows = |at: usize| sorts.as_bytes().get(at) == Some(&b'1');
        let party = self.party_members(slot);
        let mut found = Vec::new();
        if let Some(from) = radar.m_NextPlayer.take() {
            for (i, p) in self.players.iter().enumerate().skip(from) {
                if found.len() >= RADAR_PAGE {
                    radar.m_NextPlayer = Some(i);
                    break;
                }
                if !(p.m_bLoad && p.m_bLive && p.m_bMapIn && p.m_wMapIndex == radar.m_wMap) {
                    continue;
                }
                let same_race = p.race_index() == me.race_index();
                let kind = if !same_race && shows(2) && self.is_race_boss(p) {
                    3
                } else if !same_race && shows(1) {
                    2
                } else if same_race && shows(0) && i != idx {
                    if self.is_race_boss(p) {
                        1
                    } else if party.contains(&(i as u16)) {
                        continue;
                    } else {
                        0
                    }
                } else {
                    continue;
                };
                found.push((kind, p.m_fCurPos));
            }
        }
        if let Some(from) = radar.m_NextMonster.take().filter(|_| shows(3)) {
            for (i, m) in self.monsters.iter().enumerate().skip(from) {
                if found.len() >= RADAR_PAGE {
                    radar.m_NextMonster = Some(i);
                    break;
                }
                if m.m_bLive && m.m_wMapIndex == radar.m_wMap && m.m_nMobGrade == 2 {
                    found.push((4, m.m_fCurPos));
                }
            }
        }
        let end = radar.m_NextPlayer.is_none() && radar.m_NextMonster.is_none();
        self.players[idx].m_Radar = radar;
        out.push(Self::frame_for_slot(slot, radar_list(end, &found)));
    }

    /// `[7, 53]` after login: the detector is not ready yet (N 50538).
    pub(crate) fn send_radar_delay(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let left = self.players[usize::from(slot)].m_Radar.m_u64Ready.saturating_sub(unix_ms());
        if left > 0 {
            let frame = RfFrame::new(7, 53, (left as u32).to_le_bytes().to_vec());
            out.push(Self::frame_for_slot(slot, frame));
        }
    }

    /// Native: `CPlayer::pc_NPCLinkCheckItemRequest` (N 90370-90500), `[7, 59]` -> `[7, 60]`: an
    /// item that opens the window of an NPC from anywhere. The answer names the item by its
    /// record when it is used.
    fn pc_NPCLinkCheckItemRequest(&mut self, slot: u16, payload: &[u8], out: &mut Vec<ClientGateCommand>) {
        let (Some(&storage), Some(serial)) = (payload.first(), u16_at(payload, 1)) else { return };
        let Some(tables) = self.data_tables.clone() else { return };
        let p = &self.players[usize::from(slot)];
        let item = p.m_dbInven.GetPtrFromSerial(serial).filter(|_| storage == STORAGE_POS_INVEN);
        let map_type = self.maps.get(usize::from(p.m_wMapIndex)).map_or(0, |m| m.m_pMapSet.m_nMapType);
        let part = item.and_then(|i| table_i32(&tables, TABLE_NPC_LINK, i.m_wItemIndex, 400));
        let err = match item {
            _ if self.played_too_long(slot) => 13,
            None => 1,
            _ if p.m_bInGuildBattle => 5,
            _ if p.m_byStandType == 1 => 6,
            _ if p.m_bSiegeMode => 7,
            _ if p.is_riding() => 8,
            _ if map_type == 2 => 9,
            _ if p.m_curSectorFlat.is_none() => 10,
            _ if !p.m_bLive => 11,
            _ if p.m_EP.state(state::STUN) || p.m_EP.state(state::SLEEP) => 12,
            Some(i) if i.m_byTableCode != TABLE_NPC_LINK => 2,
            Some(_) if part.is_none() => 3,
            Some(i) if i.m_dwDur == 0 => 4,
            Some(_) => 0,
        };
        let mut answer = (serial, payload.get(3).copied().unwrap_or(0));
        // `m_nStoragePart` other than 0: the item stays.
        if let Some(item) = item.filter(|_| err == 0 && part == Some(0)) {
            let (at, index, left) = (item.m_byStorageIndex, item.m_wItemIndex, item.m_dwDur - 1);
            answer = (index, left as u8);
            self.spend_from_bag(slot, at, 1, out);
        }
        let mut b = vec![err, storage];
        b.extend_from_slice(&answer.0.to_le_bytes());
        b.push(answer.1);
        out.push(Self::frame_for_slot(slot, RfFrame::new(7, 60, b)));
    }

    /// Native: `CTalkCrystalCombineManager::Doit` (N 473934-474250), `[7, 75]` -> `[7, 76]`:
    /// `m_fNeedNum` talics of one `m_nMixNum` group become one `m_strLastItem`.
    fn pc_TalikCrystalExchange(&mut self, slot: u16, payload: &[u8], out: &mut Vec<ClientGateCommand>) {
        let Some(list) = payload.get(1..1 + CRYSTAL_PLACES * 3) else { return };
        let mut left = [0u8; CRYSTAL_PLACES];
        let err = self.crystal_exchange(slot, list, &mut left, out).err().unwrap_or(0);
        let mut b = vec![err];
        b.extend_from_slice(&left);
        out.push(Self::frame_for_slot(slot, RfFrame::new(7, 76, b)));
    }

    fn crystal_exchange(
        &mut self,
        slot: u16,
        list: &[u8],
        left: &mut [u8; CRYSTAL_PLACES],
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        struct Group {
            mix: i32,
            need: u32,
            make: (u8, u16),
            /// Place in the request, place in the bag, amount.
            parts: Vec<(usize, u8, u8)>,
        }
        let tables = self.data_tables.clone().ok_or(4)?;
        let p = &self.players[usize::from(slot)];
        if !p.is_free_to_act() {
            return Err(4);
        }
        let mut groups: Vec<Group> = Vec::new();
        let mut seen = Vec::new();
        for (place, cell) in list.chunks_exact(3).enumerate() {
            let (serial, amount) = (u16::from_le_bytes([cell[0], cell[1]]), cell[2]);
            if amount == 0 {
                continue;
            }
            if seen.contains(&serial) {
                return Err(5);
            }
            seen.push(serial);
            let item = p.m_dbInven.GetPtrFromSerial(serial).ok_or(4)?;
            if item.m_byTableCode != TABLE_RESOURCE || item.m_bLock {
                return Err(4);
            }
            if item.m_dwDur < u64::from(amount) {
                return Err(5);
            }
            let value = |at| table_i32(&tables, TABLE_RESOURCE, item.m_wItemIndex, at).ok_or(4);
            let mix = value(280)?;
            if mix < 0 {
                return Err(16);
            }
            let part = (place, item.m_byStorageIndex, amount);
            if let Some(group) = groups.iter_mut().find(|g| g.mix == mix) {
                group.parts.push(part);
                continue;
            }
            let code = table_text(&tables, TABLE_RESOURCE, item.m_wItemIndex, 288).ok_or(4)?;
            let make = tables.get_item_proto_by_code(&code).ok_or(8)?;
            let make = (make.table_code, make.item_index);
            // A recipe for 0 pieces would divide by zero in the original.
            let need = f32::from_bits(value(284)? as u32) as i32;
            let need = u32::try_from(need).ok().filter(|n| *n > 0).ok_or(16)?;
            groups.push(Group { mix, need, make, parts: vec![part] });
        }
        let made = |g: &Group| g.parts.iter().map(|x| u32::from(x.2)).sum::<u32>() / g.need;
        let places: u64 = groups
            .iter()
            .map(|g| match u64::from(made(g)) {
                n if IsOverLapItem(g.make.0) => n.div_ceil(MAX_OVERLAP_STACK),
                n => n,
            })
            .sum();
        // The original compares with the index of the first free place; free places are meant.
        if places > p.m_dbInven.GetNumEmptyCon(p.active_inven_capacity()) as u64 {
            return Err(3);
        }
        // Without a full group the original still answers 0.
        if groups.is_empty() {
            return Err(17);
        }
        for group in &groups {
            let count = made(group);
            let mut consume = count * group.need;
            for &(place, at, amount) in &group.parts {
                let used = consume.min(u32::from(amount));
                consume -= used;
                left[place] = amount - used as u8;
                if used > 0 {
                    self.spend_from_bag(slot, at, used, out);
                }
            }
            let mut count = u64::from(count);
            while count > 0 {
                let stack = if IsOverLapItem(group.make.0) { count.min(MAX_OVERLAP_STACK) } else { 1 };
                self.give_full_item(slot, (group.make.0, group.make.1, stack), 0, 0, out);
                count -= stack;
            }
        }
        Ok(())
    }

    /// Native: `CPlayer::pc_SetRaceBossCryMsg` (N 118758), `[13, 103]`, no answer.
    fn pc_SetRaceBossCryMsg(&mut self, slot: u16, payload: &[u8]) {
        let (Some(&at), Some(text)) = (payload.first(), payload.get(1..)) else { return };
        let text = &text[..text.len().min(CRY_LEN)];
        let end = text.iter().position(|b| *b == 0).unwrap_or(text.len());
        let text = String::from_utf8_lossy(&text[..end]).into_owned();
        if usize::from(at) < CRY_SLOTS && !text.chars().any(char::is_control) {
            self.players[usize::from(slot)].m_CryMsg[usize::from(at)] = text;
        }
    }

    /// Native: `CPlayer::pc_SetGroupMapPointRequest` (N 118881), `[13, 113]` -> `[13, 114]`:
    /// 0 party, 1 guild, 2 race (only in the mine during the war). Answers: 1 not the leader,
    /// 2 too early (x is the rest in seconds), 3 wrong map, 4 no war, 5 no ground there.
    fn pc_SetGroupMapPointRequest(&mut self, slot: u16, payload: &[u8], out: &mut Vec<ClientGateCommand>) {
        let (Some(&kind @ 0..=2), Some(x), Some(z)) =
            (payload.first(), f32_at(payload, 1), f32_at(payload, 5))
        else {
            return;
        };
        let (idx, now) = (usize::from(slot), self.now_ms());
        let p = &self.players[idx];
        let (map, layer) = (p.m_wMapIndex, p.m_wMapLayer);
        let Some(data) = self.maps.get(usize::from(map)) else { return };
        let is_leader = match kind {
            0 => self.party_boss_of(slot).is_some(),
            1 => self.guild_of(slot).is_some_and(|(g, me)| {
                g.master().is_some_and(|m| m.m_dwCharSerial == me.m_dwCharSerial)
            }),
            _ => self.is_race_boss(p),
        };
        let wait = MARK_WAIT_MS[usize::from(kind)];
        let rest = p.m_MapMarks[usize::from(kind)]
            .map_or(0, |m| (m.m_u64Time + wait).saturating_sub(now) / 1000);
        let refusal = if !(x.is_finite() && z.is_finite())
            || data.m_Bsp.GetFirstYpos([x, 0.0, z], -1) == 65_535.0
        {
            Some((5, x))
        } else if !is_leader {
            Some((1, x))
        } else if kind == 2 && data.m_pMapSet.m_strCode != "resources" {
            Some((3, x))
        } else if kind == 2 && self.m_HolySys.m_Scene != HolyScene::Battle {
            Some((4, x))
        } else if rest > 0 {
            Some((2, rest as f32))
        } else {
            None
        };
        if let Some((ret, x)) = refusal {
            out.push(Self::frame_for_slot(slot, map_mark(ret, kind, map, [x, z], 0)));
            return;
        }
        let frame = map_mark(0, kind, map, [x, z], MARK_SEC);
        let (party, guild, race) = (self.party_members(slot), p.m_dwGuildSerial, p.race_index());
        for (i, other) in self.players.iter().enumerate() {
            let is_member = match kind {
                0 => party.contains(&(i as u16)),
                1 => other.m_dwGuildSerial == guild,
                _ => other.race_index() == race,
            };
            let is_here = other.m_bLoad
                && other.m_bMapIn
                && other.m_wMapIndex == map
                && (kind == 2 || other.m_wMapLayer == layer);
            if is_member && is_here {
                out.push(Self::frame_for_slot(i as u16, frame.clone()));
            }
        }
        self.players[idx].m_MapMarks[usize::from(kind)] =
            Some(MapMark { m_u64Time: now, m_wMap: map, m_wLayer: layer, m_Pos: [x, z] });
    }

    /// Native: `CPlayer::CheckGroupMapPoint` (N 118800): marks younger than a minute are shown to
    /// a character who enters the map.
    pub(crate) fn check_group_map_points(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let me = &self.players[usize::from(slot)];
        let by_serial = |serial: Option<u32>| {
            let serial = serial?;
            self.players.iter().find(|p| p.m_bLoad && p.m_dwAvatorSerial == serial)
        };
        let leaders = [
            self.party_members(slot).first().map(|boss| &self.players[usize::from(*boss)]),
            by_serial(self.guild_of(slot).and_then(|(g, _)| Some(g.master()?.m_dwCharSerial))),
            by_serial(self.m_Patriarch.boss_serial(me.race_index(), 0)),
        ];
        for (kind, leader) in leaders.iter().enumerate() {
            let Some(mark) = leader.and_then(|l| l.m_MapMarks[kind]) else { continue };
            let left = (mark.m_u64Time + 60_000).saturating_sub(self.now_ms()) / 1000;
            if left > 0 && (mark.m_wMap, mark.m_wLayer) == (me.m_wMapIndex, me.m_wMapLayer) {
                let frame = map_mark(0, kind as u8, mark.m_wMap, mark.m_Pos, left as u8);
                out.push(Self::frame_for_slot(slot, frame));
            }
        }
    }

    /// Native: `CNetworkEX::ObjectServerPosRequest` (N 196124), `[20, 1]` -> `[20, 2]`, 21 B: the
    /// place of an object as the server knows it. Operators only.
    fn object_server_pos(&self, slot: u16, payload: &[u8], out: &mut Vec<ClientGateCommand>) {
        let (Some(wanted), true) =
            (payload.get(..8), self.users[usize::from(slot)].m_byUserDgr > 0)
        else {
            return;
        };
        let at = usize::from(u16::from_le_bytes([wanted[2], wanted[3]]));
        let serial = u32::from_le_bytes([wanted[4], wanted[5], wanted[6], wanted[7]]);
        let object = match (wanted[0], wanted[1]) {
            (0, 0) => self.players.get(at).map(|p| (p.m_bLive, p.m_dwAvatorSerial, p.m_fCurPos)),
            (0, 1) => self.monsters.get(at).map(|m| (m.m_bLive, m.m_dwObjSerial, m.m_fCurPos)),
            _ => None,
        };
        let (err, pos) = match object {
            None => (1, [0.0; 3]),
            Some((false, ..)) => (2, [0.0; 3]),
            Some((_, s, _)) if s != serial => (3, [0.0; 3]),
            Some((_, _, pos)) => (0, pos),
        };
        let mut b = vec![err];
        b.extend_from_slice(wanted);
        for v in pos {
            b.extend_from_slice(&v.to_le_bytes());
        }
        out.push(Self::frame_for_slot(slot, RfFrame::new(20, 2, b)));
    }

    /// Native: `CNetworkEX::BillingInfoRequest` (N 191168), `[29, 4]` -> `[29, 2]`. Accounts
    /// without an end date get no answer: the client would show the date 0-0-0.
    fn billing_info(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let u = &self.users[usize::from(slot)];
        if Self::should_emit_billing_inform(u.m_iBillingType, u.m_lRemainTime, &u.m_stEndDate) {
            let frame = zs_protocol::gate_wire::_billing_inform_zocl {
                iType: u.m_iBillingType,
                byPaymentType: u.m_byPaymentType,
                lRemainMin: u.m_lRemainTime,
                stEndDate: u.m_stEndDate,
            };
            out.push(Self::frame_for_slot(slot, frame.encode()));
        }
    }
}
