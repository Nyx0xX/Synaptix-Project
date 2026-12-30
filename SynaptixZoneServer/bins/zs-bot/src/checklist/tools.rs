//! Steps that several sections need: growing a character, wearing things, fighting.

use zs_sim::inventory::_STORAGE_LIST_db_con;

use super::ensure;
use super::world::{b, Body, Bytes, Res, World};

/// `wConsumeItemSerial` without items.
const NO_ITEMS: u16 = 0xFFFF;

impl World {
    /// A character of this level with every mastery high. The character is saved and loaded, so
    /// every value comes from the server's own rules.
    pub fn grow(&mut self, who: usize, level: u8) -> Res<()> {
        let p = self.pm(who);
        p.m_byLevel = level;
        p.m_byMaxLevel = p.m_byMaxLevel.max(level);
        p.m_dExp = 0.0;
        p.m_StatCum = [50_000_000; 80];
        self.relog(who)?;
        self.heal(who);
        Ok(())
    }

    /// Account A with its staff rights or as a normal player: staff and players cannot trade, sell
    /// at the auction or share a party with each other.
    pub fn staff(&mut self, who: usize, on: bool) -> Res<()> {
        let dgr = if on { 4 } else { 0 };
        if self.bots[who].dgr == dgr && !self.bots[who].closed {
            return Ok(());
        }
        self.bots[who].dgr = dgr;
        self.relog(who)
    }

    /// Next to the first store of a map that `fits`. Gives its number.
    pub fn at_store(
        &mut self,
        who: usize,
        map: &str,
        fits: impl Fn(&zs_sim::store_and_trunk::CItemStore) -> bool,
    ) -> Res<u32> {
        let map = self.map_index(map)?;
        let store = self.sim.m_Stores.iter().find(|s| s.m_wMapIndex == map && fits(s));
        let (index, pos) = store.map(|s| (s.m_dwStoreIndex, s.m_fCenterPos)).ok_or("no such store")?;
        self.place(who, map, pos)?;
        Ok(index)
    }

    /// Another class of the same race, as after a promotion.
    pub fn set_class(&mut self, who: usize, code: &str) -> Res<()> {
        let row = self.tables.m_tblClass.GetRecordByCode(code).ok_or_else(|| format!("no class {code}"))?.0;
        // The classes before it: the start class of the same kind and, for the third, the second.
        let row_of = |code: String| self.tables.m_tblClass.GetRecordByCode(&code).map(|r| r.0 as u16);
        let mut history = [u16::MAX; 3];
        let grade = self.tables.class_row(row as u16).map_or(0, |r| r.m_nGrade);
        for (at, kind) in ["B0", "F1"].iter().enumerate().take(grade.clamp(0, 2) as usize) {
            history[at] = row_of(format!("{}{kind}", &code[..2])).unwrap_or(u16::MAX);
        }
        let p = self.pm(who);
        p.m_wClassHistory = history;
        p.m_byLastClassGrade = grade.clamp(0, 2) as u8;
        p.m_szClassCode = code.to_string();
        p.m_wClassRecordIndex = row as u16;
        self.relog(who)
    }

    /// Finds a class of the own race, second or third grade, that `fits`, and takes it.
    pub fn class_where(&mut self, who: usize, mut fits: impl FnMut(&mut Self) -> bool) -> Res<String> {
        let race = i32::from(self.p(who).race_index());
        let table = self.tables.clone();
        for row in 0..table.m_tblClass.record_count() as u16 {
            if table.class_row(row).is_none_or(|c| c.m_nRaceCode != race) {
                continue;
            }
            let Some(code) = table.class_code(row) else { continue };
            self.set_class(who, &code)?;
            if fits(self) {
                return Ok(code);
            }
        }
        Err("no class fits".to_string())
    }

    /// The class skill with this special effect and a class that has it.
    pub fn class_with(&mut self, who: usize, temp_effect: i32) -> Res<u16> {
        let t = self.tables.clone();
        let skills: Vec<(u16, String)> = (0..t.m_tblEffectData[2].record_count() as u16)
            .filter(|s| t.effect_row(2, *s).is_some_and(|e| e.m_nTempEffectType == temp_effect))
            .filter_map(|s| Some((s, t.effect_code_name(2, s)?)))
            .collect();
        let mut found = None;
        self.class_where(who, |w| {
            found = skills.iter().find(|(_, n)| w.p(who).class_skill_grade(&w.tables, n).is_some());
            found.is_some()
        })?;
        found.map(|s| s.0).ok_or("no class skill".to_string())
    }

    pub fn heal(&mut self, who: usize) {
        let p = self.pm(who);
        p.m_bLive = true;
        (p.m_dwHP, p.m_dwFP, p.m_dwSP) = (p.m_dwMaxHP, p.m_dwMaxFP, p.m_dwMaxSP);
    }

    pub fn in_bag(&self, who: usize, serial: u16) -> Option<&_STORAGE_LIST_db_con> {
        self.p(who).m_dbInven.m_pStorageList.iter().find(|i| i.m_bLoad && i.m_wSerial == serial)
    }

    /// Everything of this kind in the bag, in pieces.
    pub fn count(&self, who: usize, code: &str) -> u64 {
        let Some(kind) = self.tables.get_item_proto_by_code(code) else { return 0 };
        let same = |i: &&_STORAGE_LIST_db_con| {
            i.m_bLoad && (i.m_byTableCode, i.m_wItemIndex) == (kind.table_code, kind.item_index)
        };
        self.p(who).m_dbInven.m_pStorageList.iter().filter(same).map(|i| i.m_dwDur).sum()
    }

    /// Frees the bag, except for the things named here.
    pub fn empty_bag(&mut self, who: usize) {
        for item in &mut self.pm(who).m_dbInven.m_pStorageList {
            *item = Default::default();
        }
    }

    /// `[16, 1]` and `[16, 3]`: `boss` invites `other`, who says yes.
    pub fn party(&mut self, boss: usize, other: usize) -> Res<()> {
        let to = self.slot(other);
        self.send(boss, (16, 1), b().u16(to))?;
        let question = self.need(other, (16, 2)).map_err(|_| "the invitation does not arrive")?;
        self.send(other, (16, 3), Body(question))?;
        self.need(boss, (16, 8))?;
        self.need(other, (16, 7))?;
        Ok(())
    }

    /// Lines of the players and of the staff that a bot read since the last request.
    pub fn heard(&self, who: usize, line: &str) -> bool {
        let lines = self.all(who, (2, 10)).into_iter().chain(self.all(who, (2, 11)));
        lines.into_iter().any(|m| super::world::chat_text(&m).contains(line))
    }

    /// Puts an item with a given amount into the bag, without the ground.
    pub fn give(&mut self, who: usize, code: &str, amount: u64) -> Res<u16> {
        let kind = self.tables.get_item_proto_by_code(code).ok_or_else(|| format!("no item {code}"))?;
        let item = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: kind.table_code,
            m_wItemIndex: kind.item_index,
            m_dwDur: amount,
            m_dwLv: 0x0FFF_FFFF,
            m_wSerial: 0xFFFF,
            ..Default::default()
        };
        let p = self.pm(who);
        let at = p.Emb_AddInven(item).ok_or("the bag is full")?;
        Ok(p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial)
    }

    /// `[7, 9]`: gives the item and puts it on.
    pub fn wear(&mut self, who: usize, code: &str) -> Res<u16> {
        let serial = self.item(who, code)?;
        self.ask_code(who, (7, 9), b().pos(0, serial, 1), (7, 10), 0).map_err(|e| format!("{code}: {e}"))?;
        Ok(serial)
    }

    /// `[7, 11]`: ring, amulet or bullets.
    pub fn wear_small(&mut self, who: usize, code: &str) -> Res<u16> {
        let serial = self.item(who, code)?;
        self.ask_code(who, (7, 11), b().pos(0, serial, 1).u16(0xFFFF), (7, 12), 0)
            .map_err(|e| format!("{code}: {e}"))?;
        Ok(serial)
    }

    pub fn me(&self, who: usize) -> Body {
        b().u8(0).u16(self.slot(who)).u32(self.bots[who].serial)
    }

    /// `[17, 4]`, `[17, 7]`: a skill (0) or a class skill (1) on a player. Gives the result code.
    pub fn skill(&mut self, who: usize, class: bool, index: u16, on: usize) -> Res<u8> {
        let mut body = if class { b().u16(index) } else { b().u8(index as u8) };
        body.0.extend(self.me(on).0);
        let (op, answer) = if class { ((17, 7), (17, 8)) } else { ((17, 4), (17, 5)) };
        Ok(self.ask(who, op, body.u8(0).none(3), answer)?.b(0))
    }

    /// Gives a player the item of a force; the serial is needed for each cast.
    pub fn learn(&mut self, who: usize, force: u16) -> Res<u16> {
        let rows = self.tables.m_tblItemData[15].record_count() as u16;
        let item = (0..rows)
            .find(|&i| self.tables.resolve_force_effect_index_from_item(i) == Some(force))
            .ok_or("no item for this force")?;
        let list = &mut self.pm(who).m_dbForce.m_pStorageList;
        if let Some(old) = list.iter().find(|i| i.m_bLoad && i.m_wItemIndex == item) {
            return Ok(old.m_wSerial);
        }
        let place = list.iter().position(|i| !i.m_bLoad).ok_or("the force list is full")?;
        let serial = 9_000 + force;
        list[place] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: place as u8,
            m_byTableCode: 15,
            m_wItemIndex: item,
            m_wSerial: serial,
            // Practised enough for level 7.
            m_dwDur: 10_000_000,
            ..Default::default()
        };
        Ok(serial)
    }

    /// `[17, 1]`: a force on a player. Gives the result code.
    pub fn force(&mut self, who: usize, force: u16, on: usize) -> Res<u8> {
        let serial = self.learn(who, force)?;
        let mut body = b().u16(serial);
        body.0.extend(self.me(on).0);
        Ok(self.ask(who, (17, 1), body.u8(0).none(3), (17, 2))?.b(0))
    }

    /// Running helpful effects as (kind, index, rest in seconds is not needed).
    pub fn buffs(&self, who: usize) -> Vec<(u8, u16)> {
        let list = self.p(who).m_SFCont.iter().flatten().filter(|e| e.m_bExist);
        list.map(|e| (e.m_byEffectCode, e.m_wEffectIndex)).collect()
    }

    /// Puts on a weapon of this type (`m_nType`) that the character may use.
    pub fn arm(&mut self, who: usize, kind: i32) -> Res<u16> {
        let rows = self.tables.m_tblItemData[6].record_count() as u16;
        let (race, level) = (self.p(who).m_byRaceCode, self.p(who).m_byLevel);
        let fits = |i: &u16| {
            self.tables.weapon_row(*i).is_some_and(|r| r.m_nType == kind)
                && self.tables.get_item_proto(6, *i).is_some_and(|p| {
                    p.exist && p.allows_race_sex(race) && p.level_lim <= level && p.item_grade == 0
                })
        };
        // The strongest first.
        let codes: Vec<String> = (0..rows)
            .rev()
            .filter(fits)
            .filter_map(|i| Some(self.tables.get_item_proto(6, i)?.code))
            .collect();
        let old = self.p(who).m_dbEquip.m_pStorageList[6].clone();
        if old.m_bLoad {
            if self.p(who).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count() > 15 {
                self.empty_bag(who);
            }
            self.ask_code(who, (7, 13), b().pos(1, old.m_wSerial, 1), (7, 14), 0)?;
        }
        for code in codes.iter().take(40) {
            if self.wear(who, code).is_ok() {
                return Ok(self.p(who).m_dbEquip.m_pStorageList[6].m_wSerial);
            }
        }
        Err(format!("no weapon of type {kind} fits, {} tried", codes.len().min(40)))
    }

    /// Code of a normal monster of a level.
    pub fn monster_of_level(&self, level: f32) -> Res<String> {
        let table = &self.tables.m_tblMonster;
        let value = |i: usize, at: usize| {
            let row = table.GetRecord(i)?;
            Some(f32::from_le_bytes(row.get(at..at + 4)?.try_into().ok()?))
        };
        let row = (0..table.record_count()).find(|&i| {
            value(i, 268) == Some(level)
        });
        let row = row.and_then(|i| table.GetRecord(i)).ok_or("no monster of this level")?;
        let code = row.get(4..68).unwrap_or(&[]);
        Ok(String::from_utf8_lossy(code).trim_end_matches('\0').split('\0').next().unwrap_or("").to_string())
    }

    /// Row of the monster table.
    pub fn monster_row(&self, code: &str) -> Res<u16> {
        let row = self.tables.m_tblMonster.GetRecordByCode(code);
        row.map(|r| r.0 as u16).ok_or_else(|| format!("no monster {code}"))
    }

    /// A monster next to a player.
    pub fn monster(&mut self, near: usize, code: &str, off: [f32; 2]) -> Res<u16> {
        let row = self.monster_row(code)?;
        let (map, mut pos) = (self.p(near).m_wMapIndex, self.p(near).m_fCurPos);
        (pos[0], pos[2]) = (pos[0] + off[0], pos[2] + off[1]);
        let mut out = Vec::new();
        let slot = self.sim.spawn_monster(map, row, pos, None, None, &mut out).ok_or("no monster came")?;
        self.deliver(out);
        Ok(slot)
    }

    /// `[5, 1]` on a monster (1) or a player (0). Gives 0 or the refusal of `[5, 6]`.
    pub fn hit(&mut self, who: usize, kind: u8, index: u16, bullet: u16) -> Res<i8> {
        let body = b().u8(kind).u16(index).u8(0).u16(bullet).u16(NO_ITEMS);
        self.send(who, (5, 1), body)?;
        if let Some(no) = self.got(who, (5, 6)) {
            return Ok(no.b(0) as i8);
        }
        self.need(who, (5, 7))?;
        Ok(0)
    }

    /// Hits until the monster is dead; the time between two hits is skipped.
    pub fn slay(&mut self, who: usize, monster: u16, bullet: u16) -> Res<usize> {
        let at = usize::from(monster);
        for n in 1..=400 {
            let to = self.sim.monsters[at].m_fCurPos;
            self.stand_at(who, [to[0] + 10.0, to[1], to[2]]);
            self.heal(who);
            let code = self.hit(who, 1, monster, bullet)?;
            if !self.sim.monsters[at].m_bLive {
                return Ok(n);
            }
            ensure(matches!(code, 0 | -1 | -2 | -3 | -17), || format!("attack refused, code {code}"))?;
            self.skip(2_500);
        }
        Err(format!("the monster still has {} HP", self.sim.monsters[at].m_dwHP))
    }

    /// Kills a monster that has one HP left. Its maximum is small too, because a hit teaches
    /// something only when it takes 1 % of the HP.
    pub fn finish(&mut self, who: usize, monster: u16) -> Res<()> {
        let at = usize::from(monster);
        self.sim.monsters[at].m_dwMaxHP = 1_000;
        for _ in 0..60 {
            self.sim.monsters[at].m_dwHP = 1;
            let to = self.sim.monsters[at].m_fCurPos;
            self.stand_at(who, [to[0] + 10.0, to[1], to[2]]);
            self.heal(who);
            self.hit(who, 1, monster, 0xFFFF)?;
            self.skip(2_500);
            if !self.sim.monsters[at].m_bLive {
                return Ok(());
            }
        }
        Err("the monster does not die".to_string())
    }

    /// Moves a player on the same map without a packet.
    pub fn stand_at(&mut self, who: usize, pos: [f32; 3]) {
        let slot = self.slot(who);
        let p = &mut self.sim.players[usize::from(slot)];
        (p.m_fCurPos, p.m_fOldPos, p.m_fTarPos, p.m_bMove) = (pos, pos, pos, false);
    }

    /// Runs to a place in one line, as the client does: a move packet each 40 units, then a stop.
    /// Gives the lowest height on the way.
    pub fn run_to(&mut self, who: usize, to: [f32; 2]) -> Res<f32> {
        let from = self.p(who).m_fCurPos;
        let (dx, dz) = (to[0] - from[0], to[1] - from[2]);
        let steps = (dx.hypot(dz) / 40.0).ceil().max(1.0) as usize;
        let mut low = from[1];
        for step in 0..=steps {
            let part = step as f32 / steps as f32;
            // The client stands on the same floor as the server.
            let at = [from[0] + dx * part, self.p(who).m_fCurPos[1], from[2] + dz * part];
            if step < steps {
                self.walk_from(who, 1, at, to)?;
            } else {
                self.stop_at(who, at)?;
            }
            if let Some(no) = self.got(who, (4, 3)) {
                return Err(format!("the server refused the move at {at:?}, code {}", no.b(0)));
            }
            low = low.min(self.p(who).m_fCurPos[1]);
            self.run(200);
        }
        let at = self.p(who).m_fCurPos;
        ensure((at[0] - to[0]).hypot(at[2] - to[1]) < 2.0, || format!("stopped at {at:?}, wanted {to:?}"))?;
        Ok(low)
    }
}

impl Body {
    /// `_STORAGE_POS_INDIV`: storage, serial and number.
    pub fn pos(self, storage: u8, serial: u16, num: u8) -> Self {
        self.u8(storage).u16(serial).u8(num)
    }
}
