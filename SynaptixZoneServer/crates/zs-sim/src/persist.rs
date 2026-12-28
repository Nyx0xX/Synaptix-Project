//! Keeps the world in the database: guilds, auction house, mailboxes and the state that belongs to
//! nobody (guild rooms, booked battles, ore stock, holy stone war, council).
//!
//! Once per second the rows of the world are compared with the ones that were stored last. What
//! changed goes out in one transaction, together with the characters that took part, so that an item
//! or money can neither get lost nor be doubled when the server dies in between. Every online
//! character is also stored every five minutes, as in the original (`CUserDB::UpdateContUserSave`,
//! `.c:125579`), and everybody at the end of the server.

use std::collections::{BTreeSet, HashMap};
use std::time::Duration;

use serde::{Deserialize, Serialize};
use zs_db::{
    CharacterName, CharacterRecord, DqsRequest, PersistedAuctionListing, PersistedCharExtra,
    PersistedGuild, PersistedGuildMember, PersistedGuildRoom, PersistedHeroResult, PersistedMail,
    PersistedMailItem, PersistedMauUnit, PersistedWorldState, WorldChanges, WorldKey, WorldRow,
    WorldRows,
};
use zs_protocol::craft_wire::CombineExItem;
use zs_protocol::guild_wire::GuildMoneyLine;

use crate::auction::{AuctionListing, ListingState};
use crate::crafting::PendingCombine;
use crate::guild::{CGuild, GuildMember, HonorGuild};
use crate::guild_room::GuildRoom;
use crate::inventory::{INVALID_ITEM_SERIAL, _STORAGE_LIST_db_con};
use crate::mau_unit::UnitKeySlot;
use crate::post::{CPostData, CPostStorage, MAX_POST_STORAGE};
use crate::{CMainThread, CPlayer};

const AUTOSAVE_MS: u64 = 300_000;
/// Wait after a failed request, and the time after which an answer counts as lost.
const RETRY_MS: u64 = 10_000;
const ANSWER_LOST_MS: u64 = 60_000;
/// Characters of one request that are only stored because their time is up.
const AUTOSAVES_PER_REQUEST: usize = 25;

#[derive(Debug)]
struct Pending {
    changes: WorldChanges,
    characters: Vec<u32>,
    since_ms: u64,
}

/// What the database holds, as far as this server knows.
#[derive(Debug, Default)]
pub struct WorldStore {
    loaded: bool,
    /// No request before this time.
    wait_until_ms: u64,
    saved: WorldRows,
    pending: Option<Pending>,
    /// All characters by lower-case name.
    names: HashMap<String, CharacterName>,
}

impl WorldStore {
    pub(crate) fn add_character(&mut self, c: CharacterName) {
        self.names.insert(c.name.to_ascii_lowercase(), c);
    }

    pub(crate) fn rename_character(&mut self, serial: u32, name: &str) {
        let old = self.names.iter().find(|(_, c)| c.serial == serial).map(|(key, _)| key.clone());
        if let Some(mut c) = old.and_then(|key| self.names.remove(&key)) {
            c.name = name.to_string();
            self.add_character(c);
        }
    }

    pub(crate) fn characters(&self) -> impl Iterator<Item = &CharacterName> {
        self.names.values()
    }

    pub(crate) fn forget_name(&mut self, name: &str) {
        self.names.remove(&name.to_ascii_lowercase());
    }

    /// Serial and race of a character, online or not.
    pub(crate) fn find_character(&self, name: &str) -> Option<(u32, u8)> {
        self.names.get(&name.to_ascii_lowercase()).map(|c| (c.serial, c.race_sex_code >> 1))
    }

    pub fn is_loaded(&self) -> bool {
        self.loaded
    }
}

fn whole(value: f64) -> u64 {
    value.max(0.0) as u64
}

#[derive(Serialize, Deserialize)]
struct MoneyLine {
    name: String,
    money: [f64; 4],
    date: [u8; 4],
}

fn guild_row(g: &CGuild) -> PersistedGuild {
    let lines: Vec<MoneyLine> = g
        .m_MoneyHistory
        .iter()
        .map(|l| MoneyLine {
            name: l.name.clone(),
            money: [l.dalant, l.gold, l.left_dalant, l.left_gold],
            date: l.date,
        })
        .collect();
    PersistedGuild {
        guild_serial: g.m_dwSerial,
        guild_name: g.m_wszName.clone(),
        race_code: g.m_byRace,
        grade: g.m_byGrade,
        emblem_back: g.m_dwEmblemBack,
        emblem_mark: g.m_dwEmblemMark,
        bank_dalant: whole(g.m_dTotalDalant),
        bank_gold: whole(g.m_dTotalGold),
        battles: g.m_dwBattle,
        weekly_point: g.m_dWeeklyPoint.to_bits(),
        can_elect: g.m_bPossibleElectMaster,
        members: g
            .m_Members
            .iter()
            .map(|m| PersistedGuildMember {
                char_serial: m.m_dwCharSerial,
                char_name: m.m_wszName.clone(),
                class_in_guild: m.m_byClassInGuild,
                level: m.m_byLv,
                pvp_point: m.m_dwPvpPoint,
                pvp_grade: m.m_byPvpGrade,
                rank: m.m_byRank,
                last_conn_unix: m.m_dwLastConnSec,
            })
            .collect(),
        money_history: serde_json::to_string(&lines).unwrap_or_default(),
    }
}

fn guild_from(row: &PersistedGuild) -> CGuild {
    let lines: Vec<MoneyLine> = serde_json::from_str(&row.money_history).unwrap_or_default();
    CGuild {
        m_dwSerial: row.guild_serial,
        m_wszName: row.guild_name.clone(),
        m_byRace: row.race_code,
        m_byGrade: row.grade,
        m_dwEmblemBack: row.emblem_back,
        m_dwEmblemMark: row.emblem_mark,
        m_dTotalDalant: row.bank_dalant as f64,
        m_dTotalGold: row.bank_gold as f64,
        m_dwBattle: row.battles,
        m_dWeeklyPoint: f64::from_bits(row.weekly_point),
        m_bPossibleElectMaster: row.can_elect,
        m_Members: row
            .members
            .iter()
            .map(|m| GuildMember {
                m_dwCharSerial: m.char_serial,
                m_wszName: m.char_name.clone(),
                m_byClassInGuild: m.class_in_guild,
                m_byLv: m.level,
                m_dwPvpPoint: m.pvp_point,
                m_byPvpGrade: m.pvp_grade,
                m_byRank: m.rank,
                m_dwLastConnSec: m.last_conn_unix,
                ..GuildMember::default()
            })
            .collect(),
        m_MoneyHistory: lines
            .into_iter()
            .map(|l| GuildMoneyLine {
                name: l.name,
                dalant: l.money[0],
                gold: l.money[1],
                left_dalant: l.money[2],
                left_gold: l.money[3],
                date: l.date,
            })
            .collect(),
        ..CGuild::default()
    }
}

fn auction_row(l: &AuctionListing) -> PersistedAuctionListing {
    PersistedAuctionListing {
        regist_serial: l.m_dwRegistSerial,
        seller_serial: l.m_dwOwner,
        seller_name: l.m_wszOwnerName.clone(),
        race_code: l.m_byRace,
        bag_place: l.m_byInvenIndex,
        item_table_code: l.m_byTableCode,
        item_index: l.m_wItemIndex,
        item_dur: l.m_dwD,
        item_upgrade_lv: l.m_dwU,
        item_until: l.m_dwT,
        item_level: l.m_byLv,
        price_dalant: l.m_dwPrice,
        tax_dalant: l.m_dwTax,
        start_unix: l.m_tStartTime,
        sell_hours: l.m_bySellTurm,
        seller_dalant: l.m_dwOwnerDalant,
        buyer_serial: l.m_dwBuyer,
        buyer_name: l.m_wszBuyerName.clone(),
        status: match l.m_eState {
            // Nobody is online after a start, so the item waits for the next login.
            ListingState::ClosedOnline => ListingState::ClosedAway,
            state => state,
        } as u8,
    }
}

fn mail_row(receiver: u32, place: usize, m: &CPostData) -> PersistedMail {
    PersistedMail {
        receiver_serial: receiver,
        place: place as u8,
        number: m.m_nNumber,
        sender_serial: m.m_dwSenderSerial,
        sender_name: m.m_wszSendName.clone(),
        title: m.m_wszTitle.clone(),
        content: m.m_wszContent.clone(),
        item: m.m_Item.as_ref().map(|i| PersistedMailItem {
            table_code: i.m_byTableCode,
            item_index: i.m_wItemIndex,
            dur: i.m_dwDur,
            lv: i.m_dwLv,
            cs_method: i.m_byCsMethod,
            until: i.m_dwT,
        }),
        gold: m.m_dwGold,
        state: m.m_byState,
    }
}

fn mail_from(row: &PersistedMail) -> CPostData {
    CPostData {
        m_nNumber: row.number,
        m_dwSenderSerial: row.sender_serial,
        m_wszSendName: row.sender_name.clone(),
        m_wszTitle: row.title.clone(),
        m_wszContent: row.content.clone(),
        m_Item: row.item.as_ref().map(|i| _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: i.table_code,
            m_wItemIndex: i.item_index,
            m_dwDur: i.dur,
            m_dwLv: i.lv,
            m_wSerial: INVALID_ITEM_SERIAL,
            m_byCsMethod: i.cs_method,
            m_dwT: i.until,
            ..Default::default()
        }),
        m_dwGold: row.gold,
        m_byState: row.state,
    }
}

/// The characters whose own data changed together with a row.
fn took_part(old: Option<&WorldRow>, new: Option<&WorldRow>, who: &mut BTreeSet<u32>) {
    if let (Some(WorldRow::Guild(a)), Some(WorldRow::Guild(b))) = (old, new) {
        let list = |g: &PersistedGuild| g.members.iter().map(|m| m.char_serial).collect::<Vec<_>>();
        if (a.bank_dalant, a.bank_gold) == (b.bank_dalant, b.bank_gold) && list(a) == list(b) {
            return;
        }
    }
    for row in [old, new].into_iter().flatten() {
        match row {
            WorldRow::State(_) => {}
            WorldRow::Guild(g) => who.extend(g.members.iter().map(|m| m.char_serial)),
            WorldRow::Auction(l) => who.extend([l.seller_serial, l.buyer_serial]),
            WorldRow::Mail(m) => who.extend([m.receiver_serial, m.sender_serial]),
        }
    }
}

impl CPlayer {
    pub(crate) fn extra_for_db(&self) -> PersistedCharExtra {
        let (skill_delays, mastery_delays) = match &self.m_SavedDelays {
            Some(saved) => saved.clone(),
            None => self.m_AttDelay.remaining(self.m_AttDelay.clock),
        };
        PersistedCharExtra {
            skill_delays,
            mastery_delays,
            pvp_point: self.m_dPvpPoint,
            pvp_grade: self.m_byPvpGrade,
            pvp_cash: self.m_dPvpCash,
            action_points: self.m_dwActionPoint,
            started: self.m_bStarted,
            automine_bag: self.m_APM.has_bag,
            fatigue: self.m_Fatigue.fatigue,
            pvp_day: Some(self.pvp_day_for_db()),
            cut_ore: self.m_Mining.m_wCuttingResBuffer.iter().map(|(i, n)| (*i, *n)).collect(),
            hero_result: self.m_PendingCombine.as_ref().map(|r| PersistedHeroResult {
                dialog: r.byDlgType,
                dalant: r.dwDalant,
                check_key: r.dwCheckKey,
                select_count: r.bySelectItemCount,
                items: r
                    .RewardItemList
                    .iter()
                    .map(|i| (i.byRewardIndex, i.byTableCode, i.wItemIndex, i.dwDur, i.dwUpt))
                    .collect(),
                effect: (r.dwResultEffectType, r.dwResultEffectMsgCode),
            }),
            mental_ticket: self.m_War.m_MentalTicket,
            mining_ticket: self.m_War.m_MiningTicket,
            pvp_leak: self.m_War.m_dPvpPointLeak,
            play_time: (self.m_dwPlayMinutes, self.m_dwPlayElection),
            potion_ready: self.m_dwNextUseTime.to_vec(),
            ext_potion_until: self.m_dwExtBufUntil,
            radar_wait: self.radar_wait_sec(),
            cry_msg: self.m_CryMsg.to_vec(),
            race_buff_cleared: self.m_War.m_BuffCleared,
            units: self
                .m_UnitSlots
                .iter()
                .filter(|u| u.is_occupied() || u.m_bDestroyed)
                .map(|u| PersistedMauUnit {
                    slot: u.m_bySlotIndex,
                    frame: u.m_byFrame,
                    key_serial: u.m_wKeySerial,
                    gauge: (u.m_dwGauge, u.m_dwMaxGauge),
                    parts: u.m_byPart.to_vec(),
                    bullets: u.m_dwBullet,
                    spare: u.m_dwSpare.to_vec(),
                    pulling_fee: u.m_nPullingFee,
                    cut_time: u.m_dwCutTime,
                    booster: u.m_wBooster,
                    destroyed: u.m_bDestroyed,
                })
                .collect(),
        }
    }

    pub(crate) fn load_extra(&mut self, extra: &PersistedCharExtra) {
        self.m_dPvpPoint = extra.pvp_point;
        self.m_byPvpGrade = extra.pvp_grade;
        self.m_dPvpCash = extra.pvp_cash;
        self.m_dwActionPoint = extra.action_points;
        self.m_bStarted = extra.started;
        self.m_APM.has_bag = extra.automine_bag;
        self.m_Fatigue.fatigue = extra.fatigue;
        self.pvp_login(extra.pvp_day.as_ref());
        self.m_Mining.m_wCuttingResBuffer = extra.cut_ore.iter().copied().collect();
        self.m_PendingCombine = extra.hero_result.as_ref().map(|r| PendingCombine {
            byErrCode: 0,
            byDlgType: r.dialog,
            dwDalant: r.dalant,
            dwCheckKey: r.check_key,
            bySelectItemCount: r.select_count,
            RewardItemList: r
                .items
                .iter()
                .map(|&(byRewardIndex, byTableCode, wItemIndex, dwDur, dwUpt)| CombineExItem {
                    byRewardIndex,
                    byTableCode,
                    wItemIndex,
                    dwDur,
                    dwUpt,
                })
                .collect(),
            dwResultEffectType: r.effect.0,
            dwResultEffectMsgCode: r.effect.1,
        });
        self.m_War.m_MentalTicket = extra.mental_ticket;
        self.m_War.m_MiningTicket = extra.mining_ticket;
        self.m_War.m_dPvpPointLeak = extra.pvp_leak;
        (self.m_dwPlayMinutes, self.m_dwPlayElection) = extra.play_time;
        self.m_dwNextUseTime =
            std::array::from_fn(|i| extra.potion_ready.get(i).copied().unwrap_or(0));
        self.m_dwExtBufUntil = extra.ext_potion_until;
        self.set_radar_wait(extra.radar_wait);
        self.m_SavedDelays = Some((extra.skill_delays.clone(), extra.mastery_delays.clone()));
        self.m_CryMsg = std::array::from_fn(|i| extra.cry_msg.get(i).cloned().unwrap_or_default());
        self.m_War.m_BuffCleared = extra.race_buff_cleared;
        self.m_UnitSlots = std::array::from_fn(|i| UnitKeySlot {
            m_bySlotIndex: i as u8,
            ..UnitKeySlot::default()
        });
        for u in &extra.units {
            let Some(cell) = self.m_UnitSlots.get_mut(usize::from(u.slot)) else { continue };
            cell.m_byFrame = u.frame;
            cell.m_wKeySerial = u.key_serial;
            (cell.m_dwGauge, cell.m_dwMaxGauge) = u.gauge;
            for (part, saved) in cell.m_byPart.iter_mut().zip(&u.parts) {
                *part = *saved;
            }
            cell.m_dwBullet = u.bullets;
            for (spare, saved) in cell.m_dwSpare.iter_mut().zip(&u.spare) {
                *spare = *saved;
            }
            cell.m_nPullingFee = u.pulling_fee;
            cell.m_dwCutTime = u.cut_time;
            cell.m_wBooster = u.booster;
            cell.m_bDestroyed = u.destroyed;
        }
    }
}

impl CMainThread {
    fn world_state_row(&self) -> PersistedWorldState {
        let honor = |list: &Vec<HonorGuild>| list.iter().map(|h| (h.serial, h.tax)).collect();
        let ore = &self.m_OreAmount;
        PersistedWorldState {
            next_guild_serial: self.m_GuildMgr.m_NextSerial,
            next_auction_serial: self.m_AuctionMgr.m_dwLastRegistSerial,
            honor: self.m_GuildMgr.m_Honor.each_ref().map(honor),
            next_honor: self.m_GuildMgr.m_NextHonor.each_ref().map(|n| n.as_ref().map(honor)),
            guild_rooms: self
                .m_GuildRooms
                .m_Rooms
                .iter()
                .map(|r| PersistedGuildRoom {
                    guild: r.guild,
                    race: r.race,
                    room_type: r.room_type,
                    layer: r.layer,
                    until: r.until,
                })
                .collect(),
            guild_battles: self.m_GuildBattleMgr.booked_for_db(),
            ore: Some((ore.m_dwTotal, ore.m_dwRemain, ore.m_byTransferCount, ore.m_dwTransfer)),
            holy: Some(self.holy_for_db()),
            patriarch: self.m_Patriarch.for_db(),
            cash_limited: (self.m_CashEvents.limited_begin(), self.m_CashEvents.limited.clone()),
            economy: Some(self.m_Economy.for_db(&self.m_EconomyRate)),
            golden_box: Some(self.m_EventPoints.for_db()),
            settlement: self.m_Settlement.for_db(),
            greetings: self.m_Greetings.for_db(),
            boss_record: self.m_BossRecord.for_db(),
            store_limits: self
                .m_Stores
                .iter()
                .filter(|s| !s.m_limits.is_empty())
                .map(|s| (s.m_dwStoreIndex, s.m_tLimitInit, s.m_limits.clone()))
                .collect(),
        }
    }

    pub(crate) fn world_rows(&self) -> WorldRows {
        let mut rows = WorldRows::new();
        rows.insert(WorldKey::State, WorldRow::State(Box::new(self.world_state_row())));
        for g in self.m_GuildMgr.m_Guilds.values() {
            rows.insert(WorldKey::Guild(g.m_dwSerial), WorldRow::Guild(guild_row(g)));
        }
        for l in self.m_AuctionMgr.m_Listings.values() {
            let row = WorldRow::Auction(Box::new(auction_row(l)));
            rows.insert(WorldKey::Auction(l.m_dwRegistSerial), row);
        }
        for (receiver, box_) in &self.m_PostMgr.m_Storage {
            for (place, mail) in box_.m_PostData.iter().enumerate() {
                if let Some(mail) = mail {
                    let row = WorldRow::Mail(Box::new(mail_row(*receiver, place, mail)));
                    rows.insert(WorldKey::Mail(*receiver, place as u8), row);
                }
            }
        }
        rows
    }

    /// The database answered the first request. `None`: ask again later and store nothing before.
    pub(crate) fn world_loaded(&mut self, world: Option<(WorldRows, Vec<CharacterName>)>) {
        let Some((rows, names)) = world else {
            self.m_World.wait_until_ms = self.now_ms() + RETRY_MS;
            return;
        };
        let characters = names.len();
        for c in names {
            self.m_World.add_character(c);
        }
        self.m_GuildMgr.m_Guilds.clear();
        self.m_AuctionMgr.m_Listings.clear();
        self.m_PostMgr.m_Storage.clear();
        let tables = self.data_tables.clone();
        for row in rows.values() {
            match row {
                WorldRow::State(state) => self.load_world_state(state),
                WorldRow::Guild(g) => {
                    let next = &mut self.m_GuildMgr.m_NextSerial;
                    *next = (*next).max(g.guild_serial.saturating_add(1));
                    self.m_GuildMgr.m_Guilds.insert(g.guild_serial, guild_from(g));
                }
                WorldRow::Auction(l) => {
                    let last = &mut self.m_AuctionMgr.m_dwLastRegistSerial;
                    *last = (*last).max(l.regist_serial);
                    let group = tables.as_deref().and_then(|t| {
                        t.trader_groups.group_of(t, l.item_table_code, l.item_index)
                    });
                    let state = match l.status {
                        2 => ListingState::Reprice,
                        4 => ListingState::SellWait,
                        6 | 13 => ListingState::ClosedAway,
                        _ => ListingState::Regist,
                    };
                    let listing = AuctionListing {
                        m_dwRegistSerial: l.regist_serial,
                        m_eState: state,
                        m_dwOwner: l.seller_serial,
                        m_wszOwnerName: l.seller_name.clone(),
                        m_byRace: l.race_code,
                        m_byInvenIndex: l.bag_place,
                        m_wItemSerial: INVALID_ITEM_SERIAL,
                        m_byTableCode: l.item_table_code,
                        m_wItemIndex: l.item_index,
                        m_dwD: l.item_dur,
                        m_dwU: l.item_upgrade_lv,
                        m_dwT: l.item_until,
                        m_byLv: l.item_level,
                        m_Group: group.unwrap_or_default(),
                        m_dwPrice: l.price_dalant,
                        m_dwTax: l.tax_dalant,
                        m_tStartTime: l.start_unix,
                        m_bySellTurm: l.sell_hours,
                        m_dwOwnerDalant: l.seller_dalant,
                        m_dwBuyer: l.buyer_serial,
                        m_wszBuyerName: l.buyer_name.clone(),
                    };
                    self.m_AuctionMgr.m_Listings.insert(l.regist_serial, listing);
                }
                WorldRow::Mail(m) => {
                    let box_: &mut CPostStorage =
                        self.m_PostMgr.m_Storage.entry(m.receiver_serial).or_default();
                    if usize::from(m.place) < MAX_POST_STORAGE {
                        box_.m_PostData[usize::from(m.place)] = Some(mail_from(m));
                    }
                }
            }
        }
        self.restore_booked_guilds();
        tracing::info!(
            guilds = self.m_GuildMgr.m_Guilds.len(),
            listings = self.m_AuctionMgr.m_Listings.len(),
            mailboxes = self.m_PostMgr.m_Storage.len(),
            characters,
            "world state loaded"
        );
        self.m_World.saved = rows;
        self.m_World.pending = None;
        self.m_World.loaded = true;
        self.make_ranking();
    }

    fn load_world_state(&mut self, s: &PersistedWorldState) {
        let honor = |list: &Vec<(u32, u8)>| {
            list.iter().map(|&(serial, tax)| HonorGuild { serial, tax }).collect()
        };
        let guilds = &mut self.m_GuildMgr;
        guilds.m_NextSerial = guilds.m_NextSerial.max(s.next_guild_serial);
        guilds.m_Honor = s.honor.each_ref().map(honor);
        guilds.m_NextHonor = s.next_honor.each_ref().map(|n| n.as_ref().map(honor));
        let last = &mut self.m_AuctionMgr.m_dwLastRegistSerial;
        *last = (*last).max(s.next_auction_serial);
        self.m_GuildRooms.m_Rooms = s
            .guild_rooms
            .iter()
            .map(|r| GuildRoom::new(r.guild, r.race, r.room_type, r.layer, r.until))
            .collect();
        self.m_GuildBattleMgr.load_booked(&s.guild_battles);
        if let Some((total, remain, transfers, carried)) = s.ore {
            self.m_OreAmount.m_dwTotal = total;
            self.m_OreAmount.m_dwRemain = remain;
            self.m_OreAmount.m_byTransferCount = transfers;
            self.m_OreAmount.m_dwTransfer = carried;
        }
        if let Some(holy) = &s.holy {
            self.load_holy(holy);
        }
        self.m_Patriarch.load(&s.patriarch, self.now_ms());
        self.m_Settlement.load(&s.settlement);
        self.m_Greetings.load(&s.greetings);
        self.load_boss_record(&s.boss_record);
        if let Some(economy) = &s.economy {
            self.m_Economy.load(economy);
            self.m_EconomyRate.fPayExgRate = economy.pay_rate;
        }
        if let Some(golden) = &s.golden_box {
            self.m_EventPoints.load(golden);
        }
        for (index, next, left) in &s.store_limits {
            let store = self.m_Stores.iter_mut().find(|s| s.m_dwStoreIndex == *index);
            if let Some(store) = store.filter(|s| s.m_limits.len() == left.len()) {
                (store.m_tLimitInit, store.m_limits) = (*next, left.clone());
            }
        }
        if s.cash_limited.0 == self.m_CashEvents.limited_begin() {
            for &(table, item, left) in &s.cash_limited.1 {
                if let Some(now) = self.m_CashEvents.limited_left(table, item) {
                    *now = left.min(*now);
                }
            }
        }
    }

    /// The answer of a [`DqsRequest::SaveWorld`].
    pub(crate) fn world_saved(&mut self, ok: bool) {
        let Some(done) = self.m_World.pending.take() else { return };
        if ok {
            for (key, row) in done.changes {
                match row {
                    Some(row) => self.m_World.saved.insert(key, row),
                    None => self.m_World.saved.remove(&key),
                };
            }
            return;
        }
        self.m_World.wait_until_ms = self.now_ms() + RETRY_MS;
        for p in self.players.iter_mut().filter(|p| p.m_bLoad) {
            p.m_bSaveSoon |= done.characters.contains(&p.m_dwAvatorSerial);
        }
    }

    fn world_changes(&self, rows: WorldRows) -> (WorldChanges, BTreeSet<u32>) {
        let mut changes = WorldChanges::new();
        let mut who = BTreeSet::new();
        for (key, old) in &self.m_World.saved {
            if !rows.contains_key(key) {
                took_part(Some(old), None, &mut who);
                changes.insert(*key, None);
            }
        }
        for (key, row) in rows {
            let old = self.m_World.saved.get(&key);
            if old != Some(&row) {
                took_part(old, Some(&row), &mut who);
                changes.insert(key, Some(row));
            }
        }
        (changes, who)
    }

    fn record_of(&self, idx: usize) -> CharacterRecord {
        let user = &self.users[idx];
        self.players[idx].to_character_record(user.m_dwAccountSerial, &user.m_szAccountID)
    }

    /// Every second.
    pub(crate) fn tick_world_store(&mut self) {
        let now = self.now_ms();
        if let Some(p) = &self.m_World.pending {
            if now < p.since_ms + ANSWER_LOST_MS {
                return;
            }
            tracing::warn!("no answer to the last request for the world state");
            self.world_saved(false);
        }
        if now < self.m_World.wait_until_ms {
            return;
        }
        if !self.m_World.loaded {
            self.m_World.wait_until_ms = now + ANSWER_LOST_MS;
            self.m_DqsQueue.push(DqsRequest::LoadWorld);
            return;
        }
        let (changes, who) = self.world_changes(self.world_rows());
        let mut characters = Vec::new();
        let mut serials = Vec::new();
        let mut autosaves = 0;
        for idx in 0..self.players.len() {
            let p = &mut self.players[idx];
            if !p.m_bLoad {
                continue;
            }
            let due = now >= p.m_u64NextSaveMs && autosaves < AUTOSAVES_PER_REQUEST;
            if !(due || p.m_bSaveSoon || who.contains(&p.m_dwAvatorSerial)) {
                continue;
            }
            autosaves += usize::from(due);
            p.m_bSaveSoon = false;
            p.m_u64NextSaveMs = now + AUTOSAVE_MS;
            serials.push(p.m_dwAvatorSerial);
            characters.push(self.record_of(idx));
        }
        if changes.is_empty() && characters.is_empty() {
            return;
        }
        self.m_World.pending =
            Some(Pending { changes: changes.clone(), characters: serials, since_ms: now });
        self.m_DqsQueue.push(DqsRequest::SaveWorld { changes, characters });
    }

    /// The server stops: everybody leaves the world and everything is stored. Before, players who
    /// were online at that moment lost their progress since the login.
    pub fn save_everything(&mut self, dqs_req_tx: &flume::Sender<DqsRequest>) {
        let mut unheard = Vec::new();
        let mut characters = Vec::new();
        for slot in 0..self.players.len() as u16 {
            let idx = usize::from(slot);
            if self.players[idx].m_bLoad {
                self.leave_world(slot, &mut unheard);
                characters.push(self.record_of(idx));
                self.players[idx].Reset();
            }
        }
        for req in self.m_DqsQueue.drain(..) {
            let _ = dqs_req_tx.send_timeout(req, Duration::from_secs(5));
        }
        let changes = if self.m_World.loaded {
            self.world_changes(self.world_rows()).0
        } else {
            WorldChanges::new()
        };
        let (rows, count) = (changes.len(), characters.len());
        let req = DqsRequest::SaveWorld { changes, characters };
        match dqs_req_tx.send_timeout(req, Duration::from_secs(5)) {
            Ok(()) => tracing::info!(rows, characters = count, "last save handed to the database"),
            Err(_) => tracing::error!(rows, characters = count, "the last save was refused"),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::guild_tests::{two_guilds, world};

    /// Guilds, listings and mail of a stopped server come back in a new one, and nothing is
    /// written again.
    #[test]
    fn guilds_auctions_and_mail_survive_a_restart() {
        let mut sim = world();
        let [alpha, _] = two_guilds(&mut sim);
        if let Some(g) = sim.m_GuildMgr.m_Guilds.get_mut(&alpha) {
            (g.m_dTotalDalant, g.m_dTotalGold) = (1_234_567.0, 89.0);
        }
        let row = PersistedAuctionListing {
            regist_serial: 41,
            seller_serial: 1_003,
            seller_name: "Fighter3".into(),
            race_code: 2,
            bag_place: 7,
            item_table_code: 6,
            item_index: 12,
            item_dur: 1,
            item_upgrade_lv: 0x0FFF_FFFF,
            price_dalant: 5_000,
            tax_dalant: 250,
            start_unix: 1_700_000_000,
            sell_hours: 24,
            item_until: 0,
            item_level: 1,
            seller_dalant: 900,
            buyer_serial: 0,
            buyer_name: String::new(),
            status: 1,
        };
        let mail = CPostData {
            m_nNumber: 0,
            m_dwSenderSerial: 1_000,
            m_wszSendName: "Fighter0".into(),
            m_wszTitle: "Hi".into(),
            m_wszContent: "Your sword".into(),
            m_Item: Some(_STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byTableCode: 6,
                m_wItemIndex: 3,
                m_dwDur: 1,
                m_dwLv: 0x1FFF_FFFF,
                m_wSerial: INVALID_ITEM_SERIAL,
                ..Default::default()
            }),
            m_dwGold: 77,
            m_byState: 2,
        };
        sim.m_AuctionMgr.m_dwLastRegistSerial = 41;
        let mut rows = sim.world_rows();
        rows.insert(WorldKey::Auction(41), WorldRow::Auction(Box::new(row)));
        rows.insert(WorldKey::Mail(1_002, 5), WorldRow::Mail(Box::new(mail_row(1_002, 5, &mail))));

        let mut next = crate::test_support::flat_world(zs_protocol::WireMode::Vanilla415, None);
        next.world_loaded(Some((rows.clone(), Vec::new())));
        assert_eq!(next.world_rows(), rows);
        assert!(next.world_changes(next.world_rows()).0.is_empty(), "nothing left to store");
        let g = &next.m_GuildMgr.m_Guilds[&alpha];
        assert_eq!((g.m_dTotalDalant, g.m_Members.len()), (1_234_567.0, 8));
        assert!(next.m_GuildMgr.m_NextSerial > alpha);
        assert_eq!(next.m_AuctionMgr.m_dwLastRegistSerial, 41);
        assert_eq!(next.m_PostMgr.m_Storage[&1_002].m_PostData[5].as_ref().unwrap().m_dwGold, 77);
    }

    #[test]
    fn units_and_points_survive_the_text_form_of_the_database() {
        let mut p = world().players.swap_remove(0);
        p.m_dPvpPoint = 1_234.5;
        p.m_dwPlayMinutes = 90;
        p.m_UnitSlots[2] = UnitKeySlot {
            m_bySlotIndex: 2,
            m_byFrame: 1,
            m_wKeySerial: 9,
            m_dwGauge: 100,
            m_dwMaxGauge: 200,
            m_nPullingFee: 10_000,
            ..UnitKeySlot::default()
        };
        let text = serde_json::to_string(&p.extra_for_db()).unwrap();
        let mut q = world().players.swap_remove(1);
        q.load_extra(&serde_json::from_str(&text).unwrap());
        assert_eq!(q.m_UnitSlots, p.m_UnitSlots);
        assert_eq!((q.m_dPvpPoint, q.m_dwPlayMinutes), (1_234.5, 90));
    }
}
