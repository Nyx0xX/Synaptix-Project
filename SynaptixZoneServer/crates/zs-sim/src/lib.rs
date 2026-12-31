//! Deterministic world simulation engine (`CMainThread::OnRun` @ `0x1401897E0`), pre-allocated
//! `MAX_PLAYER = 2532` (`0x9E4`) arenas (`CPlayer`, `CUserDB`, `_WAIT_ENTER_ACCOUNT`),
//! `CUserDB::Enter_Account` (`0x1400C89F0`) handover verification, M2 Lobby/UILock/Download/Spawn
//! state machines (`lobby_and_spawn`), `[50, 100]` population telemetry (`CMainThread::CheckConnNumLog`
//! @ `0x14018B2C0`), and `CPartyPlayer` (`0x14001C830`).
//!
//! Zero blocking network, file, or database I/O ever executes on this simulation loop.

#![allow(non_snake_case, non_camel_case_types)]

pub mod animus;
pub mod atmosphere;
pub mod attack;
pub mod auction;
pub mod automine;
pub mod battle;
pub mod buddy;
pub mod cash_shop;
pub mod chat_and_gm;
pub mod chipwar;
pub mod clock;
pub mod combat;
pub mod crafting;
pub mod dark_hole;
pub mod dungeon;
pub mod dtrade;
pub mod effect_param;
pub mod economy;
pub mod effects;
pub mod event_points;
pub mod growth;
pub mod guild;
pub mod guild_battle;
pub mod guild_room;
#[cfg(test)]
mod crafting_tests;
#[cfg(test)]
mod automine_tests;
#[cfg(test)]
mod dungeon_tests;
#[cfg(test)]
mod minor_tests;
#[cfg(test)]
mod guild_tests;
pub mod informs;
pub mod lend_items;
pub mod inventory;
pub mod item_store;
pub mod link_board;
pub mod lobby_and_spawn;
pub mod mastery;
pub mod mau_unit;
pub mod mining;
pub mod minor_requests;
pub mod monster;
pub mod monster_ai;
mod monster_family;
mod monster_skill;
mod monster_think;
pub mod mount;
pub mod movement;
pub mod party;
pub mod persist;
pub mod personal_automine;
pub mod notices;
pub mod observer;
pub mod nuclear;
pub mod patriarch;
pub mod pc_room;
pub mod race_vote;
pub mod ranking;
pub mod player_attack;
pub mod post;
pub mod potion;
pub mod pvp;
pub mod quest;
pub mod recall;
pub mod return_gate;
pub mod settlement;
pub mod sf_rules;
pub mod soak_m10;
pub mod spawner;
pub mod rename;
pub mod store_and_trunk;
pub mod trunk;
#[cfg(test)]
mod test_support;
pub mod target;
pub mod throwing;
pub mod time_limit;
mod transport_ship;
#[cfg(test)]
mod ship_tests;
pub mod tower_trap;
pub mod upgrade_and_loot;
pub mod war_extras;

use std::sync::Arc;
use std::time::{Duration, Instant};

use zs_auth_link::{
    AccountLineEvent, AccountLineOutbound, AuthToZoneMsg, _enter_world_request_wrac,
    _logout_account_request_wrac, _trans_account_inform_acwr, _trans_account_report_wrac,
    _user_num_report_wrac,
};
use zs_data::GameDataTables;
use zs_db::m4_persistence::{PersistedItemRow, PersistedTrunkRecord};
use zs_db::{current_unix_u32, CharacterRecord, DqsCompletion, DqsRequest, PersistedSfContRow, SecurityAuditEvent};
use zs_protocol::item_wire::_alter_money_inform_zocl;
use crate::inventory::{
    MAX_EMBELLISH_SLOTS, MAX_EQUIP_SLOTS, MAX_FORCE_SLOTS, MAX_INVEN_SLOTS, MAX_EXT_TRUNK_SLOTS, MAX_TRUNK_SLOTS,
    STORAGE_POS_ANIMUS, STORAGE_POS_AUTOMINE, STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP, STORAGE_POS_FORCE, STORAGE_POS_INVEN,
    _STORAGE_LIST, _STORAGE_LIST_db_con,
};
use crate::animus::{CAnimus, ANIMUS_SERIAL_BASE, MAX_ANIMUS_PER_PLAYER};
use crate::atmosphere::AtmosphereState;
use crate::auction::CUnmannedTraderController;
use crate::chat_and_gm::GmRegistryConfig;
use crate::chipwar::CHolyStoneSystem;
use crate::combat::{CombatRng, MAX_SF_CONT_SLOTS, _sf_continous};
use crate::dungeon::DungeonManager;
use crate::dtrade::CDTradeState;
use crate::guild::GuildManager;
use crate::guild_battle::CGuildBattleController;
use crate::guild_room::GuildRooms;
use crate::mau_unit::{CParkingUnit, UnitKeySlot, PARKING_UNIT_SERIAL_BASE};
use crate::mining::PlayerMiningState;
use crate::monster::{CMonster, MAX_MONSTER, MONSTER_SERIAL_BASE};
use crate::nuclear::CNuclearBombMgr;
use crate::patriarch::PatriarchElectProcessor;
use crate::race_vote::CVoteSystem;
use crate::ranking::CPvpUserRankingInfo;
use crate::post::CPostSystem;
use crate::quest::CQuestMgr;
use crate::spawner::{CBossScheduleEntry, MonsterSpawnerEntry};
use crate::store_and_trunk::{CItemStore, CMerchant, PendingCashOrder, TrunkState, _economy_rate};
use crate::tower_trap::{
    CGuardTower, CTrap, MAX_GUARD_TOWERS, MAX_TRAPS, TOWER_SERIAL_BASE, TRAP_SERIAL_BASE,
};
use crate::upgrade_and_loot::{CItemBox, MAX_ITEMBOX, UpgradeRng, GetBitAfterSetLimSocket};
use zs_protocol::frame::RfFrame;
use zs_protocol::notice_wire::_server_notify_inform_zone;
use zs_protocol::gate_wire::{
    _REGED_AVATOR_DB, _enter_world_request_zone, _enter_world_result_zone,
    _uilock_init_result_zocl, _uilock_update_info_result_zocl,
};
use zs_protocol::summon_wire::MAX_UNIT_SLOTS;
use zs_protocol::{WireMode, MAX_PLAYER, _CLID, _GLBID, _SYSTEMTIME};
use zs_world::{CMapData, CMapOperation, PlayerBitset};

/// Native `120,000 ms` wait-enter TTL before staged `[1, 8]` `_WAIT_ENTER_ACCOUNT` entries expire.
pub const WAIT_ENTER_TTL: Duration = Duration::from_secs(120);

/// Staged handover entry inside `CMainThread::m_WaitEnterAccount[2532]` (`.c:124327`).
#[derive(Debug, Clone, Default)]
pub struct _WAIT_ENTER_ACCOUNT {
    pub m_bLoad: bool,
    pub staged_at: Option<Instant>,
    pub inform: Option<_trans_account_inform_acwr>,
}

impl _WAIT_ENTER_ACCOUNT {
    pub fn Release(&mut self) {
        self.m_bLoad = false;
        self.staged_at = None;
        self.inform = None;
    }
}

/// Native: `class CUserDB` (`g_UserDB[2532]`, `Init` @ `0x1400C8440`, `Enter_Account` @ `0x1400C89F0`)
#[derive(Debug, Clone)]
pub struct CUserDB {
    pub m_idWorld: _CLID,
    pub m_bActive: bool,
    pub m_dwAccountSerial: u32,
    pub m_szAccountID: String,
    pub m_byUserDgr: u8,
    pub m_bySubDgr: u8,
    pub m_gidGlobal: _GLBID,
    pub m_dwIP: [u8; 4],
    pub m_bChatLock: bool,
    pub m_iBillingType: i16,
    /// `bIsPcBang`: plays in a PC room.
    pub m_bPcBang: bool,
    pub m_bAgeLimit: bool,
    pub m_byPaymentType: u8,
    pub m_lRemainTime: i32,
    pub m_stEndDate: _SYSTEMTIME,
    pub m_byUILock: u8,
    pub m_byUILock_failcnt: u8,
    pub m_szUILock_pw: String,
    pub m_byUILock_HintIndex: u8,
    pub m_uszUILock_HintAnswer: String,
    pub m_byUILock_FindPassFailCount: u8,
    pub m_dwRequestMoveCharacterSerialList: [u32; 3],
    pub m_dwTournamentCharacterSerialList: [u32; 3],
    /// Characters asked for with case 0 of `[1, 22]` since the last list.
    pub m_dwArrangePassCase0: Vec<u32>,
    pub m_u64AliveCharacterCheckMs: Option<u64>,
    pub m_RegedList: [_REGED_AVATOR_DB; 3],
    pub m_bRegedLoaded: bool,
    pub m_bDBWait: bool,
    pub m_bySelSlotIndex: u8,
}

impl CUserDB {
    /// Native: `CUserDB::Init` @ `0x1400C8440` (RVA `0xC8440`, `.c:124100-124117`)
    pub fn Init(w_index: u16) -> Self {
        Self {
            m_idWorld: _CLID {
                wIndex: w_index,
                dwSerial: u32::from(w_index) + 1,
            },
            m_bActive: false,
            m_dwAccountSerial: 0,
            m_szAccountID: String::new(),
            m_byUserDgr: 0,
            m_bySubDgr: 0,
            m_gidGlobal: _GLBID::default(),
            m_dwIP: [0; 4],
            m_bChatLock: false,
            m_iBillingType: 0,
            m_bPcBang: false,
            m_bAgeLimit: false,
            m_byPaymentType: 0,
            m_lRemainTime: 0,
            m_stEndDate: _SYSTEMTIME::default(),
            m_byUILock: 0,
            m_byUILock_failcnt: 0,
            m_szUILock_pw: String::new(),
            m_byUILock_HintIndex: 0,
            m_uszUILock_HintAnswer: String::new(),
            m_byUILock_FindPassFailCount: 0,
            m_dwRequestMoveCharacterSerialList: [0; 3],
            m_dwTournamentCharacterSerialList: [0; 3],
            m_dwArrangePassCase0: Vec::new(),
            m_u64AliveCharacterCheckMs: None,
            m_RegedList: Default::default(),
            m_bRegedLoaded: false,
            m_bDBWait: false,
            m_bySelSlotIndex: 0xFF,
        }
    }

    /// Native: `CUserDB::ParamInit` @ `0x1400C84B0` (RVA `0xC84B0`, `.c:124118-124164`).
    /// Advances `m_idWorld.dwSerial` so late async DQS completions from a closed socket never alias.
    pub fn ParamInit(&mut self) {
        self.m_idWorld.dwSerial = self
            .m_idWorld
            .dwSerial
            .wrapping_add(MAX_PLAYER as u32)
            .max(1);
        self.m_bActive = false;
        self.m_dwAccountSerial = 0;
        self.m_szAccountID.clear();
        self.m_byUserDgr = 0;
        self.m_bySubDgr = 0;
        self.m_gidGlobal = _GLBID::default();
        self.m_dwIP = [0; 4];
        self.m_bChatLock = false;
        self.m_iBillingType = 0;
        self.m_byPaymentType = 0;
        self.m_lRemainTime = 0;
        self.m_stEndDate = _SYSTEMTIME::default();
        self.m_byUILock = 0;
        self.m_byUILock_failcnt = 0;
        self.m_szUILock_pw.clear();
        self.m_byUILock_HintIndex = 0;
        self.m_uszUILock_HintAnswer.clear();
        self.m_byUILock_FindPassFailCount = 0;
        self.m_dwRequestMoveCharacterSerialList = [0; 3];
        self.m_dwTournamentCharacterSerialList = [0; 3];
        self.m_dwArrangePassCase0.clear();
        self.m_u64AliveCharacterCheckMs = None;
        self.m_RegedList = Default::default();
        self.m_bRegedLoaded = false;
        self.m_bDBWait = false;
        self.m_bySelSlotIndex = 0xFF;
    }
}

/// Native: `class CPartyPlayer` (`0x14001C830`, `.c:48502-49160`).
/// Supports both stock 8-member parties and Synaptix 12-member `PartySizeExpansion`.
#[derive(Debug, Clone)]
pub struct CPartyPlayer {
    pub m_wIndex: u16,
    pub m_members: Vec<u16>,
    pub m_bLock: bool,
    pub m_byLootShareMode: u8,
}

impl CPartyPlayer {
    /// Native: `CPartyPlayer::CPartyPlayer` @ `0x14001C830` (`docs/SYMBOL_CONCORDANCE.md`)
    pub fn new(w_index: u16) -> Self {
        Self {
            m_wIndex: w_index,
            m_members: Vec::new(),
            m_bLock: false,
            m_byLootShareMode: 0,
        }
    }

    /// Native: `CPartyPlayer::IsPartyMode` @ `0x14001CA50` (`.c:48582-48587`)
    pub fn IsPartyMode(&self) -> bool {
        !self.m_members.is_empty()
    }

    /// Native: `CPartyPlayer::InsertPartyMember` @ `0x14001CF10` (RVA `0x1CF10`, `.c:48744-48771`)
    pub fn InsertPartyMember(&mut self, joiner_slot: u16, max_party_size: usize) -> bool {
        if self.m_members.len() >= max_party_size || self.m_members.contains(&joiner_slot) {
            return false;
        }
        self.m_members.push(joiner_slot);
        true
    }
}

/// Native: `class CPlayer` (`g_Player[2532]` @ `.c:33432`, `1,038` methods in native binary).
#[derive(Debug, Clone)]
pub struct CPlayer {
    pub m_wSlotIndex: u16,
    pub m_bLoad: bool,
    pub m_bLive: bool,
    pub m_bMapIn: bool,
    pub m_bySlotIndex: u8,
    pub m_dwAvatorSerial: u32,
    pub m_wszAvatorName: String,
    /// Native `m_byRaceSexCode` (`0..=1` Bellato M/F, `2..=3` Cora M/F, `4` Accretia).
    pub m_byRaceCode: u8,
    pub m_szClassCode: String,
    pub m_wClassRecordIndex: u16,
    pub m_byLevel: u8,
    pub m_dwDalant: u32,
    pub m_dwGold: u32,
    pub m_dwBaseShape: u32,
    pub m_wEquipVer: u16,
    pub m_EquipKey: [i16; 8],
    pub m_EquipUpt: [u32; 8],
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_dwFP: u32,
    pub m_dwMaxFP: u32,
    pub m_dwSP: u32,
    pub m_dwMaxSP: u32,
    pub m_dwDP: u32,
    pub m_dwMaxDP: u32,
    pub m_dExp: f64,
    pub m_dLossExp: f64,
    pub m_byBagNum: u8,
    pub m_StatCum: [u32; 80],
    pub m_wMapIndex: u16,
    pub m_wBindMapIndex: u16,
    pub m_fBindPos: [f32; 3],
    pub m_fOldPos: [f32; 3],
    pub m_fCurPos: [f32; 3],
    pub m_fTarPos: [f32; 3],
    pub m_fSendTarPos: [f32; 2],
    pub m_bMove: bool,
    pub m_byMoveType: u8,
    pub m_byMoveDirect: u8,
    pub m_byLastDirect: u8,
    /// `m_byLastRecvMapIndex` and `m_fLastRecvPos`: the place at the last recovery.
    pub m_LastRecv: Option<(u16, [f32; 3])>,
    pub m_dwMoveCount: u32,
    /// Native `CPlayer::m_byModeType`: `0` = Peace Mode, `1` = Combat Mode.
    pub m_byModeType: u8,
    /// Native `CPlayer::m_byStandType`: `0` = Stand, `1` = Sit.
    pub m_byStandType: u8,
    /// Native `CPlayer::m_dwLastState`: cached 64-bit state bitmask for `[4, 25]` `_state_inform_zocl`.
    pub m_dwLastState: u64,
    pub m_bBlockParty: bool,
    pub m_bBlockWhisper: bool,
    pub m_bBlockTrade: bool,
    pub m_bBlockGuildBattleMsg: bool,
    pub m_bRecvMapChat: bool,
    pub m_bRecvAllChat: bool,
    pub m_bBuddyListDownload: bool,
    pub m_Buddies: Vec<(u32, String)>,
    /// Serials asked by `[31, 8]` that did not answer yet (`_BUDDY_LIST::m_LastApply`).
    pub m_BuddyLastApply: Vec<u32>,
    /// The buddies already know that this character is online.
    pub m_bBuddyLogin: bool,
    /// The auction notices of this login were sent, so a sale can be paid at once.
    pub m_bTraderReady: bool,
    pub m_bCarryingGravityStone: bool,
    /// The mailbox list was sent in this login (native `m_bPostLoad`).
    pub m_bPostLoad: bool,
    pub m_byLinkLock: u8,
    /// Packed link keys; see `link_board.rs`.
    pub m_wLinkBoard: [u16; 50],
    /// Item serial of each item link in this login (native `m_QLink`).
    pub m_wQLink: [u16; 50],
    pub m_MacroRaw: Option<Vec<u8>>,
    pub m_WindowInfo: [u32; 14],
    pub m_bNeverDie: bool,
    /// Native `CPlayer::m_bCheat_Matchless` (`.c:90981`): every hit deals the target's current HP.
    pub m_bCheat_Matchless: bool,
    /// A game master that only other game masters see.
    pub m_bObserver: bool,
    pub m_curSectorFlat: Option<usize>,
    pub m_dwDownloadMask: u16,
    pub m_byPlusKey: u8,
    pub m_wXorKey: u16,
    pub m_dbInven: _STORAGE_LIST,
    pub m_dbEquip: _STORAGE_LIST,
    /// The mount slot of SynaptixGuard; see `mount.rs`.
    pub m_Mount: Option<_STORAGE_LIST_db_con>,
    pub m_dbEmbellish: _STORAGE_LIST,
    /// Sets the client has switched on (`CSetItemEffect::m_setCount`).
    pub m_setCount: [Option<combat::SetOnInfo>; 6],
    pub m_dbForce: _STORAGE_LIST,
    /// The storage bag of the own mining machine.
    pub m_dbAutomine: _STORAGE_LIST,
    pub m_APM: personal_automine::PersonalMine,
    pub m_Fatigue: time_limit::Fatigue,
    /// The four animus charms.
    pub m_dbAnimus: _STORAGE_LIST,
    pub m_Trunk: TrunkState,
    pub m_wNextItemSerial: u16,
    /// Server time from which each kind of potion can be used again.
    pub m_dwNextUseTime: [u64; potion::DELAY_TYPES],
    pub m_ContPotion: [Option<potion::ContPotion>; 2],
    /// End of the 30 days with two potion effects (unix time), 0 without.
    pub m_dwExtBufUntil: u32,
    pub m_dwMoveStoneUntil: Option<u32>,
    pub m_u64LastTakeItemTick: u64,
    pub m_bCheat_100SuccMake: bool,
    /// Hero NPC result that waits to be taken.
    pub m_PendingCombine: Option<crafting::PendingCombine>,
    /// Highest `clientTimeSerial` of the Hero NPC requests.
    pub m_nCombineTimeSerial: i64,
    pub m_SFCont: [[_sf_continous; MAX_SF_CONT_SLOTS]; 2],
    /// The effects that aura skills keep alive (`m_SFContAura`).
    pub m_SFContAura: [[_sf_continous; MAX_SF_CONT_SLOTS]; 2],
    /// Packed code of the newest effect, as the players around see it.
    pub m_wLastContEffect: u16,
    pub m_u64NextAuraMs: Option<u64>,
    /// When the self destruction goes off, and its damage part.
    pub m_SelfDestruct: Option<(u64, f32)>,
    /// `m_bBreakTranspar`: until then nothing hides the character.
    pub m_u64RevealedUntilMs: u64,
    /// `m_dwClassInitCnt`: how often the class was reset.
    pub m_dwClassInitCnt: u32,
    /// `m_byMaxLevel`: no EXP at this level. Starts at 50; quests raise it (`.c:98855`).
    pub m_byMaxLevel: u8,
    pub m_bSupportsAtmosphereSync: bool,
    /// The charm that may be recalled again without cost (`m_wTimeFreeRecallSerial`).
    pub m_wTimeFreeRecallSerial: u16,
    /// `m_bFreeRecallWaitTime`: the next recall does not wait.
    pub m_bFreeRecallWaitTime: bool,
    pub m_u64LastRecallMs: Option<u64>,
    pub m_UnitSlots: [UnitKeySlot; MAX_UNIT_SLOTS],
    pub m_MountedUnitSlot: Option<u8>,
    pub m_Mining: PlayerMiningState,
    pub m_wPartyIndex: Option<u16>,
    pub m_PendingPartyInvite: Option<u16>,
    /// Last HP/FP/SP rates the party was told (`m_wPointRate_PartySend`).
    pub m_wPointRate_PartySend: [u16; 3],
    /// Marks of the leader of the party, the guild and the race (`m_GroupTargetObject`).
    pub m_GroupTarget: [Option<target::GroupTarget>; 3],
    /// Map and region of the last check (`m_wRegionMapIndex`, `m_wRegionIndex`).
    pub m_Region: Option<(u16, u16)>,
    /// Serial of the ball in use (`m_bTakeSoccerBall`).
    pub m_wSoccerBall: Option<u16>,
    /// `m_dwLastStateEx`: the shine that the others know of.
    pub m_dwLastStateEx: u64,
    /// The set of the PC room that may still be taken, and what was given.
    pub m_PcRoomOffer: Option<u32>,
    pub m_PcRoomItems: Vec<pc_room::Gift>,
    /// Logged in on Elan without the ticket for it.
    pub m_bElanNoRight: bool,
    /// `m_bCheat_makeitem_no_use_matrial`: `%freemake`.
    pub m_bFreeMake: bool,
    /// 0: no guild.
    pub m_dwGuildSerial: u32,
    /// The guild that this character asked to join; 0: none.
    pub m_dwApplyGuild: u32,
    /// The guild data went to the client (`m_bGuildDownload`).
    pub m_bGuildDownload: bool,
    /// Grade of the guild while this character is its master, else 0.
    pub m_byGuildMasterGrade: u8,
    pub m_dPvpPoint: f64,
    pub m_byPvpGrade: u8,
    /// PvP cash; below zero it is a debt.
    pub m_dPvpCash: f64,
    /// `dwActionPoint`: processing, hunting and golden points.
    pub m_dwActionPoint: [u32; 3],
    pub m_Rename: rename::RenameInfo,
    /// The character was in the world before (`m_bFirstStart` is the opposite).
    pub m_bStarted: bool,
    pub m_PvpDay: pvp::PvpDay,
    /// Goes into the next request to the database.
    pub m_bSaveSoon: bool,
    /// Time of the next save (`m_dwTermContSaveTime`).
    pub m_u64NextSaveMs: u64,
    /// Year, month, day and hour block of the right to dig (`m_MinigTicket`).
    pub m_War: crate::chipwar::PlayerWar,
    /// Chaos potion: may attack its own race until this time (`m_dwChaosModeEndTime`).
    pub m_ChaosUntil: Option<u64>,
    pub m_dwChaosLen: u64,
    /// Seconds since 1970 of the last save before this login (`m_dwLastConnTime`).
    pub m_dwLastConnUnix: u32,
    /// Minutes played since the votes of this election were counted (`dwAccumPlayTime`).
    pub m_dwPlayMinutes: u32,
    pub m_dwPlayElection: u32,
    pub m_bInGuildBattle: bool,
    /// 0 red, 1 blue, 0xFF none.
    pub m_byBattleColor: u8,
    /// Layer of a map with several copies, such as the guild rooms.
    pub m_wMapLayer: u16,
    /// `m_byMapInModeBuffer`: why the character changes the map.
    pub m_byMapInMode: u8,
    /// Where the character is saved while on a special map.
    pub m_SavedPlace: Option<(u16, [f32; 3])>,
    pub m_DTrade: CDTradeState,
    pub m_QuestMgr: CQuestMgr,
    /// Tick timestamp of the last peer-broadcast movement packet emitted while inside an ultra-dense sector.
    pub m_u64LastDenseMoveBroadcastTick: u64,
    /// Active Siege Kit deployment mode (`[28, 1..=5]`).
    pub m_bSiegeMode: bool,
    pub m_wSiegeKitSerial: u16,
    /// Map and place of the last town check, and the town found there (255: none).
    pub m_TownCheck: Option<(u16, [f32; 2], u8)>,
    /// End of the two seconds in which the siege kit opens or closes.
    pub m_u64SiegeActingUntilMs: u64,
    /// Active Dark Hole instance serial (`0` = outside any Dark Hole).
    /// The channel of the dungeon the player is in.
    pub m_pDHChannel: Option<u16>,
    pub m_Target: Option<target::Target>,
    pub m_Radar: minor_requests::Radar,
    /// `m_pmCryMsg`: the ten war cries of a race leader.
    pub m_CryMsg: [String; 10],
    /// The last map mark for the party, the guild and the race.
    pub m_MapMarks: [Option<minor_requests::MapMark>; 3],
    /// `m_EP`: every bonus from items, sets, charms and running effects.
    pub m_EP: effect_param::EffectParam,
    /// `m_pmMst`: mastery levels of [`Self::m_StatCum`].
    pub m_pmMst: mastery::MasteryParam,
    /// Class limits of melee, ranged, special, shield and defence mastery.
    pub m_byEquipMasteryLim: [u8; 5],
    /// `m_zClassHistory`: the classes before the current one, oldest first (`0xFFFF` = none).
    pub m_wClassHistory: [u16; 3],
    /// `m_byLastClassGrade`: the highest number of promotions this character ever had.
    pub m_byLastClassGrade: u8,
    /// `m_AttDelayChker`.
    pub m_AttDelay: player_attack::AttackDelayChecker,
    /// Delays from the database until the player enters the world.
    pub m_SavedDelays: Option<player_attack::SavedDelays>,
    /// `m_zLastTol`, `m_fEquipSpeed` and the council mark as last told to the client.
    pub m_LastInforms: Option<([i16; 4], f32, bool)>,
    /// `m_byDefMatCount`: hits that raised defence or shield mastery in this second.
    pub m_byDefMatCount: u8,
    /// Speed of the worn cloak booster while it flies.
    pub m_fBoosterSpeedBonus: f32,
}

impl CPlayer {
    pub fn new(slot: u16) -> Self {
        Self {
            m_wSlotIndex: slot,
            m_bLoad: false,
            m_bLive: false,
            m_bMapIn: false,
            m_bySlotIndex: 0xFF,
            m_dwAvatorSerial: 0,
            m_wszAvatorName: String::new(),
            m_byRaceCode: 0,
            m_szClassCode: String::new(),
            m_wClassRecordIndex: u16::MAX,
            m_byLevel: 1,
            m_dwDalant: 0,
            m_dwGold: 0,
            m_dwBaseShape: u32::MAX,
            m_wEquipVer: 1,
            m_EquipKey: [-1; 8],
            m_EquipUpt: [0; 8],
            m_dwHP: 100,
            m_dwMaxHP: 100,
            m_dwFP: 100,
            m_dwMaxFP: 100,
            m_dwSP: 160,
            m_dwMaxSP: 160,
            m_dwDP: 0,
            m_dwMaxDP: 0,
            m_dExp: 0.0,
            m_dLossExp: 0.0,
            m_byBagNum: 1,
            m_StatCum: [0; 80],
            m_wMapIndex: 0,
            m_wBindMapIndex: 0,
            m_fBindPos: [0.0; 3],
            m_fOldPos: [0.0; 3],
            m_fCurPos: [0.0; 3],
            m_fTarPos: [0.0; 3],
            m_fSendTarPos: [0.0; 2],
            m_bMove: false,
            m_byMoveType: 1,
            m_byMoveDirect: 0,
            m_byLastDirect: 0xFF,
            m_LastRecv: None,
            m_dwMoveCount: 0,
            m_byModeType: 0,
            m_byStandType: 0,
            m_dwLastState: 0,
            m_bBlockParty: false,
            m_bBlockWhisper: false,
            m_bBlockTrade: false,
            m_bBlockGuildBattleMsg: false,
            m_bRecvMapChat: true,
            m_bRecvAllChat: true,
            m_bBuddyListDownload: false,
            m_Buddies: Vec::new(),
            m_BuddyLastApply: Vec::new(),
            m_bBuddyLogin: false,
            m_bTraderReady: false,
            m_bCarryingGravityStone: false,
            m_bPostLoad: false,
            m_byLinkLock: 0,
            m_wLinkBoard: [u16::MAX; 50],
            m_wQLink: [u16::MAX; 50],
            m_MacroRaw: None,
            m_WindowInfo: [0; 14],
            m_bNeverDie: false,
            m_bCheat_Matchless: false,
            m_bObserver: false,
            m_curSectorFlat: None,
            m_dwDownloadMask: 0,
            m_byPlusKey: (slot & 0x7F) as u8,
            m_wXorKey: 0x1357u16.wrapping_add(slot),
            m_dbInven: _STORAGE_LIST::new(STORAGE_POS_INVEN, MAX_INVEN_SLOTS),
            m_dbEquip: _STORAGE_LIST::new(STORAGE_POS_EQUIP, MAX_EQUIP_SLOTS),
            m_Mount: None,
            m_dbEmbellish: _STORAGE_LIST::new(STORAGE_POS_EMBELLISH, MAX_EMBELLISH_SLOTS),
            m_setCount: [None; 6],
            m_dbForce: _STORAGE_LIST::new(STORAGE_POS_FORCE, MAX_FORCE_SLOTS),
            m_dbAutomine: _STORAGE_LIST::new(STORAGE_POS_AUTOMINE, personal_automine::MAX_AUTOMINE_SLOTS),
            m_APM: Default::default(),
            m_Fatigue: Default::default(),
            m_dbAnimus: _STORAGE_LIST::new(STORAGE_POS_ANIMUS, MAX_ANIMUS_PER_PLAYER),
            m_Trunk: TrunkState::default(),
            m_wNextItemSerial: 0,
            m_dwNextUseTime: [0; potion::DELAY_TYPES],
            m_ContPotion: [None, None],
            m_dwExtBufUntil: 0,
            m_dwMoveStoneUntil: None,
            m_u64LastTakeItemTick: 0,
            m_bCheat_100SuccMake: false,
            m_PendingCombine: None,
            m_nCombineTimeSerial: 0,
            m_SFCont: std::array::from_fn(|_| std::array::from_fn(|_| _sf_continous::default())),
            m_SFContAura: Default::default(),
            m_wLastContEffect: effects::NO_EFFECT,
            m_u64NextAuraMs: None,
            m_SelfDestruct: None,
            m_u64RevealedUntilMs: 0,
            m_dwClassInitCnt: 0,
            m_byMaxLevel: zs_db::DEFAULT_MAX_LEVEL,
            m_bSupportsAtmosphereSync: false,
            m_wTimeFreeRecallSerial: u16::MAX,
            m_bFreeRecallWaitTime: false,
            m_u64LastRecallMs: None,
            m_UnitSlots: std::array::from_fn(|i| UnitKeySlot {
                m_bySlotIndex: i as u8,
                ..UnitKeySlot::default()
            }),
            m_MountedUnitSlot: None,
            m_Mining: PlayerMiningState::default(),
            m_wPartyIndex: None,
            m_PendingPartyInvite: None,
            m_wPointRate_PartySend: [0; 3],
            m_GroupTarget: [None; 3],
            m_Region: None,
            m_wSoccerBall: None,
            m_dwLastStateEx: 0,
            m_PcRoomOffer: None,
            m_PcRoomItems: Vec::new(),
            m_bElanNoRight: false,
            m_bFreeMake: false,
            m_dwGuildSerial: 0,
            m_dwApplyGuild: 0,
            m_bGuildDownload: false,
            m_byGuildMasterGrade: 0,
            m_dPvpPoint: 0.0,
            m_byPvpGrade: 0,
            m_dPvpCash: 0.0,
            m_dwActionPoint: [0; 3],
            m_Rename: Default::default(),
            m_bStarted: false,
            m_PvpDay: pvp::PvpDay::default(),
            m_bSaveSoon: false,
            m_u64NextSaveMs: 0,
            m_War: crate::chipwar::PlayerWar::default(),
            m_ChaosUntil: None,
            m_dwChaosLen: 0,
            m_dwLastConnUnix: 0,
            m_dwPlayMinutes: 0,
            m_dwPlayElection: 0,
            m_bInGuildBattle: false,
            m_byBattleColor: guild_battle::NO_COLOR,
            m_wMapLayer: 0,
            m_byMapInMode: 0,
            m_SavedPlace: None,
            m_DTrade: CDTradeState::default(),
            m_QuestMgr: CQuestMgr::default(),
            m_u64LastDenseMoveBroadcastTick: 0,
            m_bSiegeMode: false,
            m_wSiegeKitSerial: 0,
            m_TownCheck: None,
            m_u64SiegeActingUntilMs: 0,
            m_pDHChannel: None,
            m_Target: None,
            m_Radar: minor_requests::Radar::default(),
            m_CryMsg: Default::default(),
            m_MapMarks: [None; 3],
            m_EP: effect_param::EffectParam::default(),
            m_pmMst: mastery::MasteryParam::default(),
            m_byEquipMasteryLim: [99; 5],
            m_wClassHistory: [u16::MAX; 3],
            m_byLastClassGrade: 0,
            m_AttDelay: player_attack::AttackDelayChecker::default(),
            m_SavedDelays: None,
            m_LastInforms: None,
            m_byDefMatCount: 0,
            m_fBoosterSpeedBonus: 0.0,
        }
    }

    pub fn Reset(&mut self) {
        let slot = self.m_wSlotIndex;
        *self = Self::new(slot);
    }

    /// Computes the native 64-bit `dwStateFlag` (`CPlayer::SetStateFlag` @ `0x14003CF10`, `.c:60496-60638`).
    pub fn compute_state_flag(&self) -> u64 {
        use zs_protocol::move_wire::{
            STATE_FLAG_COMBAT_MODE, STATE_FLAG_CORPSE, STATE_FLAG_DTRADE, STATE_FLAG_FLY,
            STATE_FLAG_GRAVITY_STONE, STATE_FLAG_GUILD_BATTLE, STATE_FLAG_MINE_MODE, STATE_FLAG_PARTY, STATE_FLAG_RUN, STATE_FLAG_SIT,
        };
        let mut flag = 0u64;
        if self.m_byMoveType == 1 {
            flag |= STATE_FLAG_RUN;
        }
        if self.m_byModeType == 1 {
            flag |= STATE_FLAG_COMBAT_MODE;
        }
        if self.m_wPartyIndex.is_some() {
            flag |= STATE_FLAG_PARTY;
        }
        if !self.m_bLive || self.m_dwHP == 0 {
            flag |= STATE_FLAG_CORPSE;
        }
        if self.m_DTrade.m_bTrading {
            flag |= STATE_FLAG_DTRADE;
        }
        if self.m_Mining.m_bMining {
            flag |= STATE_FLAG_MINE_MODE;
        }
        if self.m_byStandType != 0 {
            flag |= STATE_FLAG_SIT;
        }
        if self.m_byMoveType == 2 {
            flag |= STATE_FLAG_FLY;
        }
        if self.m_bCarryingGravityStone {
            flag |= STATE_FLAG_GRAVITY_STONE;
        }
        if self.m_bInGuildBattle {
            flag |= STATE_FLAG_GUILD_BATTLE;
        }
        flag
    }

    /// Index of the running Cloak Booster effect in `m_SFCont[SF_CONT_CODE_ASSIST]`.
    /// Native: `CEquipItemSFAgent::IsUseBooster`.
    pub fn booster_effect_slot(&self) -> Option<usize> {
        self.m_SFCont[combat::SF_CONT_CODE_ASSIST]
            .iter()
            .position(|e| combat::is_booster_effect(e.m_bExist, e.m_byEffectCode, e.m_wEffectIndex))
    }

    /// Returns faction index `0` (Bellato), `1` (Cora), or `2` (Accretia).
    #[inline]
    pub fn race_index(&self) -> u8 {
        self.m_byRaceCode >> 1
    }

    /// Rebuilds the bonus list and the maximum vitals. A lower maximum also lowers the current
    /// value. Native: `CPlayer::ReCalcMaxHFSP` (`.c:60571`) with `GetMaxHP` / `GetMaxFP` /
    /// `GetMaxSP` (`.c:65161`, `.c:68737`, `.c:68761`) and `CalcMaxDP` (`.c:54854`).
    pub fn recalc_max_vitals(&mut self, tables: Option<&GameDataTables>) {
        use effect_param::{plus, rate, EffectParam};
        self.refresh_mastery(tables);
        self.m_EP = EffectParam::build(self, tables);
        self.m_fBoosterSpeedBonus = self
            .worn_items()
            .filter_map(|it| tables?.get_item_proto(it.m_byTableCode, it.m_wItemIndex))
            .map(|proto| proto.booster_speed)
            .filter(|v| v.is_finite())
            .fold(0.0, f32::max);

        let base = self.calc_base_max_vitals(tables);
        let scaled = |v: u32, index: usize| (v as f32 * self.m_EP.rate(index)) as u32;
        let max_hp = scaled(base[0], rate::MAX_HP).max(1);
        let max_fp = scaled(base[1], rate::MAX_FP).max(1);
        let max_sp = scaled(base[2], rate::MAX_SP).max(1);
        let max_dp = self.calc_base_max_dp(tables) + self.m_EP.plus(plus::MAX_DP) as i32;
        self.m_dwMaxHP = max_hp;
        self.m_dwMaxFP = max_fp;
        self.m_dwMaxSP = max_sp;
        self.m_dwMaxDP = max_dp.max(1) as u32;
        self.m_dwHP = self.m_dwHP.min(self.m_dwMaxHP);
        self.m_dwFP = self.m_dwFP.min(self.m_dwMaxFP);
        self.m_dwSP = self.m_dwSP.min(self.m_dwMaxSP);
        self.m_dwDP = self.m_dwDP.min(self.m_dwMaxDP);
    }

    /// Native: `1 + sum(m_nMaxDP)` of the five armour parts; a bare part uses the default item of
    /// the character's shape (`.c:54854`).
    fn calc_base_max_dp(&self, tables: Option<&GameDataTables>) -> i32 {
        (0..5)
            .filter_map(|part| tables?.dfn_equip_row(part, self.armour_index(part)))
            .fold(1, |sum, row| sum.saturating_add(row.m_nMaxDP))
    }

    /// Item index of an armour part: the worn piece, or the default part of the body shape,
    /// `m_byDftPart[i] = 16 * raceSex + shape` (`.c:121872`).
    pub fn armour_index(&self, part: usize) -> u16 {
        match self.m_dbEquip.m_pStorageList.get(part) {
            Some(item) if item.m_bLoad => item.m_wItemIndex,
            _ => self.default_part(part),
        }
    }

    /// `m_byDftPart[part]`.
    pub fn default_part(&self, part: usize) -> u16 {
        let shape = (self.m_dwBaseShape >> (part * 4)) & 0xF;
        u16::from(self.m_byRaceCode) * 16 + shape as u16
    }

    /// Native: `CPlayer::Load` @ `0x14001FD30` (`.c:50788-51190`).
    /// Hydrates a `CPlayer` arena slot from a persisted `CharacterRecord` + `Class.dat` & `CMapData`.
    pub fn Load(
        &mut self,
        rec: &CharacterRecord,
        tables: Option<&GameDataTables>,
        maps: &[CMapData],
    ) {
        let slot = self.m_wSlotIndex;
        let cls_idx = tables
            .and_then(|t| t.get_class_summary(&rec.class_code))
            .and_then(|c| u16::try_from(c.m_dwIndex).ok())
            .unwrap_or(0);
        let level = rec.level.max(1);
        let is_fresh_new = level == 1 && rec.exp == 0.0 && rec.hp == 100 && rec.fp == 100;

        let pos_nonzero = rec.pos[0] != 0.0 || rec.pos[1] != 0.0 || rec.pos[2] != 0.0;
        let pos_valid = maps
            .get(usize::from(rec.map_index))
            .is_some_and(|m| pos_nonzero && m.IsMapIn(rec.pos));
        let (map_index, cur_pos) = if pos_valid || maps.is_empty() {
            (rec.map_index, rec.pos)
        } else {
            CMapOperation::GetPosStartMap(maps, rec.race_sex_code >> 1, rec.serial)
                .unwrap_or((rec.map_index, rec.pos))
        };

        self.m_bLoad = true;
        self.m_bLive = true;
        self.m_TownCheck = None;
        self.m_bMapIn = false;
        self.m_bySlotIndex = rec.slot_index;
        self.m_dwAvatorSerial = rec.serial;
        self.m_wszAvatorName = rec.char_name.clone();
        self.m_byRaceCode = rec.race_sex_code;
        self.m_szClassCode = rec.class_code.clone();
        self.m_wClassRecordIndex = cls_idx;
        self.m_byLevel = level;
        self.m_dwDalant = rec.dalant;
        self.m_dwGold = rec.gold;
        self.m_dwBaseShape = rec.base_shape;
        self.m_wEquipVer = 1;
        self.m_EquipKey = rec.equip_keys;
        self.m_EquipUpt = rec.equip_upt;
        self.m_dExp = rec.exp;
        self.m_dLossExp = rec.loss_exp;
        self.m_wClassHistory = rec.class_history;
        self.m_byLastClassGrade = rec.last_class_grade;
        self.m_dwClassInitCnt = rec.class_init_count;
        // Native refuses to load a character above its limit; ours lifts the limit.
        self.m_byMaxLevel = rec.max_level.max(level);
        self.repair_class_history(tables);
        self.m_AttDelay = player_attack::AttackDelayChecker::default();
        self.m_byBagNum = rec.bag_num.max(1);
        self.m_StatCum = rec.stat_cum;
        self.m_wMapIndex = map_index;
        self.m_fOldPos = cur_pos;
        self.m_fCurPos = cur_pos;
        self.m_fTarPos = cur_pos;
        self.m_fSendTarPos = [cur_pos[0], cur_pos[2]];
        self.m_bMove = false;
        self.m_byMoveType = 1;
        self.m_byMoveDirect = 0;
        self.m_byLastDirect = 0xFF;
        self.m_dwMoveCount = 0;
        self.m_bBlockParty = (rec.block_flags & 0x01) != 0;
        self.m_bBlockWhisper = (rec.block_flags & 0x02) != 0;
        self.m_bBlockTrade = (rec.block_flags & 0x04) != 0;
        self.m_bBlockGuildBattleMsg = (rec.block_flags & 0x08) != 0;
        self.m_bRecvMapChat = true;
        self.m_bRecvAllChat = true;
        self.m_bBuddyListDownload = false;
        self.m_Buddies = rec.buddies.clone();
        self.m_bCarryingGravityStone = false;
        self.m_bPostLoad = false;
        self.m_byLinkLock = rec.link_lock;
        self.m_MacroRaw = rec.macro_raw.clone();
        self.m_WindowInfo = rec.window_info;
        self.m_bNeverDie = false;
        self.m_bCheat_Matchless = false;
        self.m_bObserver = false;
        self.m_curSectorFlat = None;
        self.m_dwDownloadMask = 0;
        self.m_byPlusKey = ((slot.wrapping_add(rec.serial as u16)) & 0x7F) as u8;
        self.m_wXorKey = 0x1357u16
            .wrapping_add(slot)
            .wrapping_add((rec.serial & 0xFFFF) as u16);

        self.m_dbInven = _STORAGE_LIST::new(STORAGE_POS_INVEN, MAX_INVEN_SLOTS);
        self.m_dbEquip = _STORAGE_LIST::new(STORAGE_POS_EQUIP, MAX_EQUIP_SLOTS);
        self.m_dbEmbellish = _STORAGE_LIST::new(STORAGE_POS_EMBELLISH, MAX_EMBELLISH_SLOTS);
        self.m_setCount = [None; 6];
        self.m_dbForce = _STORAGE_LIST::new(STORAGE_POS_FORCE, MAX_FORCE_SLOTS);
        self.m_dbAutomine = _STORAGE_LIST::new(STORAGE_POS_AUTOMINE, personal_automine::MAX_AUTOMINE_SLOTS);
        self.m_dbAnimus = _STORAGE_LIST::new(STORAGE_POS_ANIMUS, MAX_ANIMUS_PER_PLAYER);
        self.m_Trunk = TrunkState::default();
        self.m_wNextItemSerial = 0;
        self.m_ContPotion = [None, None];
        self.m_dwMoveStoneUntil = None;
        self.m_ChaosUntil = None;
        self.m_u64LastTakeItemTick = 0;
        self.m_bCheat_100SuccMake = false;
        self.m_bFreeMake = false;
        self.m_GroupTarget = [None; 3];
        self.m_Region = None;
        self.m_wSoccerBall = None;
        self.m_dwLastStateEx = 0;
        self.m_PcRoomOffer = None;
        self.m_PcRoomItems.clear();
        self.load_extra(&rec.extra);
        self.m_dwLastConnUnix = rec.last_conn_unix;
        self.m_QuestMgr = CQuestMgr::from_log(&rec.quests);
        self.m_nCombineTimeSerial = 0;

        let mut hydrated_equip = false;
        for row in &rec.items {
            let serial = if row.item_serial != 0 && row.item_serial != 0xFFFF {
                self.m_wNextItemSerial = self.m_wNextItemSerial.max(row.item_serial);
                row.item_serial
            } else {
                self.GetNewItemSerial()
            };
            let con = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: row.slot_index,
                m_byTableCode: row.table_code,
                m_wItemIndex: row.item_index,
                m_dwDur: row.dur_point,
                m_dwLv: row.upt_info,
                m_wSerial: serial,
                // A lock never outlives the session; the auction house locks its items again.
                m_bLock: false,
                m_byClientIndex: row.client_index,
                m_byCsMethod: row.cs_method,
                m_dwT: lend_items::loaded_time(row.cs_method, row.expire_t, current_unix_u32()),
            };
            match row.storage_code {
                STORAGE_POS_INVEN if usize::from(row.slot_index) < MAX_INVEN_SLOTS => {
                    self.m_dbInven.m_pStorageList[usize::from(row.slot_index)] = con;
                }
                STORAGE_POS_EQUIP if usize::from(row.slot_index) < MAX_EQUIP_SLOTS => {
                    self.m_dbEquip.m_pStorageList[usize::from(row.slot_index)] = con;
                    hydrated_equip = true;
                }
                STORAGE_POS_EMBELLISH if usize::from(row.slot_index) < MAX_EMBELLISH_SLOTS => {
                    self.m_dbEmbellish.m_pStorageList[usize::from(row.slot_index)] = con;
                }
                STORAGE_POS_FORCE if usize::from(row.slot_index) < MAX_FORCE_SLOTS => {
                    self.m_dbForce.m_pStorageList[usize::from(row.slot_index)] = con;
                }
                STORAGE_POS_ANIMUS if usize::from(row.slot_index) < MAX_ANIMUS_PER_PLAYER => {
                    self.m_dbAnimus.m_pStorageList[usize::from(row.slot_index)] = con;
                }
                STORAGE_POS_AUTOMINE if usize::from(row.slot_index) < personal_automine::MAX_AUTOMINE_SLOTS => {
                    self.m_dbAutomine.m_pStorageList[usize::from(row.slot_index)] = con;
                }
                _ => {}
            }
        }
        if hydrated_equip {
            self.Emb_EquipLink();
        } else {
            for i in 0..MAX_EQUIP_SLOTS {
                if rec.equip_keys[i] >= 0 {
                    let ser = self.GetNewItemSerial();
                    let upt = if rec.equip_upt[i] == 0 {
                        GetBitAfterSetLimSocket(7)
                    } else {
                        rec.equip_upt[i]
                    };
                    self.m_dbEquip.m_pStorageList[i] = _STORAGE_LIST_db_con {
                        m_bLoad: true,
                        m_byStorageIndex: i as u8,
                        m_byTableCode: i as u8,
                        m_wItemIndex: rec.equip_keys[i] as u16,
                        m_dwDur: 1,
                        m_dwLv: upt,
                        m_wSerial: ser,
                        m_bLock: false,
                        m_byClientIndex: i as u8,
                        m_byCsMethod: 0,
                        m_dwT: 0,
                    };
                }
            }
        }
        if !self.m_bStarted && self.m_byLevel == 1 {
            self.first_setting_data(tables);
        }
        self.m_Mount = None;
        if let Some(row) = &rec.mount {
            self.wear_mount(_STORAGE_LIST_db_con {
                m_byTableCode: row.table_code,
                m_wItemIndex: row.item_index,
                m_dwDur: row.dur_point,
                m_dwLv: row.upt_info,
                m_wSerial: inventory::INVALID_ITEM_SERIAL,
                m_bLock: false,
                m_byCsMethod: row.cs_method,
                m_dwT: lend_items::loaded_time(row.cs_method, row.expire_t, current_unix_u32()),
                ..Default::default()
            });
        }
        if let Some(t) = tables {
            self.repair_mount_in_cloak_slot(t);
        }
        // Native: CPlayerDB::AppointSerialStorageItem @ 0x1400C54B0 (.exe.c:122507-122575)
        // Assign 0-based sequential serials in Equip -> Embellish -> Inven -> Force -> Animus order
        // so server serials match RF_Online_415.bin's local download counter 1:1.
        self.AppointSerialStorageItem();
        if let Some(ref tr) = rec.trunk {
            self.apply_persisted_trunk(tr);
        }
        // Last, so the serials the client counts itself during the download do not move.
        if self.m_Mount.is_some() {
            let serial = self.GetNewItemSerial();
            if let Some(m) = self.m_Mount.as_mut() {
                m.m_wSerial = serial;
            }
        }
        self.load_link_board(rec.link_board);

        self.clear_all_sfcont();
        let now_sec = current_unix_u32();
        for row in &rec.sf_cont {
            let cat = usize::from(row.cont_code);
            let si = usize::from(row.slot_index);
            // A ride never resumes by itself.
            let ride = mount::is_ride_effect(row.effect_code, row.effect_index);
            if cat < 2 && si < MAX_SF_CONT_SLOTS && row.rem_sec > 0 && !ride {
                self.m_SFCont[cat][si] = _sf_continous {
                    m_bExist: true,
                    m_byEffectCode: row.effect_code,
                    m_wEffectIndex: row.effect_index,
                    m_byLv: row.lv.max(1),
                    m_dwStartSec: now_sec,
                    m_wDurSec: row.rem_sec,
                    m_dwEffSerial: row.eff_serial,
                    m_nCumulCounter: 1,
                    m_dwPlayerSerial: row.caster_serial,
                    m_wszPlayerName: row.caster_name.clone(),
                    m_Params: effect_param::cont_params_at_level(
                        tables,
                        row.effect_code,
                        row.effect_index,
                        row.lv,
                    ),
                };
            }
        }
        // Bonuses first, then the saved values: a buffed or charmed character keeps its HP.
        self.recalc_max_vitals(tables);
        if is_fresh_new {
            self.m_dwHP = self.m_dwMaxHP;
            self.m_dwFP = self.m_dwMaxFP;
            self.m_dwSP = self.m_dwMaxSP;
            self.m_dwDP = self.m_dwMaxDP;
        } else {
            self.m_dwHP = rec.hp.clamp(1, self.m_dwMaxHP);
            self.m_dwFP = rec.fp.min(self.m_dwMaxFP);
            self.m_dwSP = rec.sp.min(self.m_dwMaxSP);
            self.m_dwDP = rec.dp.min(self.m_dwMaxDP);
        }
    }

    /// Native: `CUserDB::FirstSettingData` (`.c:128705-128847`): a character that enters the world
    /// for the first time gets the items and the mastery points of its starting class
    /// (`Class.dat`). Item `i` of the class goes to bag slot `i`.
    fn first_setting_data(&mut self, tables: Option<&GameDataTables>) {
        let Some(tables) = tables else { return };
        self.first_masteries(tables);
        let class = self.m_wClassRecordIndex;
        for (i, (code, amount)) in tables.class_reward_items(class).iter().enumerate() {
            if code.is_empty() || code.starts_with("-1") {
                continue;
            }
            let Some((table, index)) = tables.resolve_item_code(code) else {
                tracing::warn!(code, class = %self.m_szClassCode, "start item is not in the item tables");
                continue;
            };
            // The original gives no unit keys here.
            if table == 19 || self.m_dbInven.m_pStorageList[i].m_bLoad {
                continue;
            }
            let lv = match table {
                24 => inventory::new_item_lv(Some(tables), table, index, 0),
                _ => 0x0FFF_FFFF,
            };
            self.m_dbInven.m_pStorageList[i] = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: i as u8,
                m_byTableCode: table,
                m_wItemIndex: index,
                m_dwDur: (*amount).max(0) as u64,
                m_dwLv: lv,
                m_byClientIndex: i as u8,
                ..Default::default()
            };
        }
    }

    /// Characters saved before the class history had its own columns get the starting class of
    /// their class type back. Not in the original, which always stored the history.
    fn repair_class_history(&mut self, tables: Option<&GameDataTables>) {
        let Some(tables) = tables else { return };
        if self.m_wClassHistory[0] != u16::MAX {
            return;
        }
        let Some(current) = tables.class_row(self.m_wClassRecordIndex) else {
            return;
        };
        if current.m_nGrade <= 0 {
            return;
        }
        let code = self.m_szClassCode.clone();
        let parent_of = |code: &str| {
            (0..tables.m_tblClass.record_count() as u16).find(|&i| {
                tables.class_branches(i).iter().any(|c| c.eq_ignore_ascii_case(code))
            })
        };
        let mut chain = Vec::new();
        let mut next = parent_of(&code);
        while let Some(index) = next.filter(|_| chain.len() < 3) {
            chain.push(index);
            next = tables
                .m_tblClass
                .GetRecord(usize::from(index))
                .and_then(zs_data::_base_fld::from_row_prefix)
                .and_then(|b| parent_of(&b.m_strCode));
        }
        for (dst, index) in self.m_wClassHistory.iter_mut().zip(chain.iter().rev()) {
            *dst = *index;
        }
        self.m_byLastClassGrade = self.m_byLastClassGrade.max(chain.len() as u8);
    }

    /// Hydrates account-shared bank trunk state from a `PersistedTrunkRecord` loaded via `zs-db`.
    pub fn apply_persisted_trunk(&mut self, tr: &PersistedTrunkRecord) {
        self.m_Trunk = TrunkState::default();
        self.m_Trunk.m_byTrunkSlotNum = tr.slot_num;
        self.m_Trunk.m_byExtTrunkSlotNum = tr.ext_slot_num;
        self.m_Trunk.m_wszTrunkPasswd = tr.password.clone();
        self.m_Trunk.m_byTrunkHintIndex = tr.hint_index;
        self.m_Trunk.m_wszTrunkHintAnswer = tr.hint_answer.clone();
        self.m_Trunk.m_dTrunkDalant = tr.dalant;
        self.m_Trunk.m_dTrunkGold = tr.gold;
        for (row, slot_race) in &tr.items {
            let idx = usize::from(row.slot_index);
            if idx < MAX_TRUNK_SLOTS + MAX_EXT_TRUNK_SLOTS {
                let ser = if row.item_serial != 0 && row.item_serial != 0xFFFF {
                    self.m_wNextItemSerial = self.m_wNextItemSerial.max(row.item_serial);
                    row.item_serial
                } else {
                    self.GetNewItemSerial()
                };
                let (list, races, at) = match idx.checked_sub(MAX_TRUNK_SLOTS) {
                    None => (
                        &mut self.m_Trunk.m_dbTrunk,
                        &mut self.m_Trunk.m_byItemSlotRace[..],
                        idx,
                    ),
                    Some(at) => (
                        &mut self.m_Trunk.m_dbExtTrunk,
                        &mut self.m_Trunk.m_byExtItemSlotRace[..],
                        at,
                    ),
                };
                races[at] = *slot_race;
                list.m_pStorageList[at] = _STORAGE_LIST_db_con {
                    m_bLoad: true,
                    m_byStorageIndex: at as u8,
                    m_byTableCode: row.table_code,
                    m_wItemIndex: row.item_index,
                    m_dwDur: row.dur_point,
                    m_dwLv: row.upt_info,
                    m_wSerial: ser,
                    m_bLock: false,
                    m_byClientIndex: row.client_index,
                    m_byCsMethod: row.cs_method,
                    m_dwT: lend_items::loaded_time(row.cs_method, row.expire_t, current_unix_u32()),
                };
            }
        }
    }

    /// Exports current runtime state into a `CharacterRecord` for async PostgreSQL 17 persistence.
    pub fn to_character_record(&self, account_serial: u32, account_id: &str) -> CharacterRecord {
        let mut items = Vec::new();
        for (code, list) in [
            (STORAGE_POS_INVEN, &self.m_dbInven),
            (STORAGE_POS_EQUIP, &self.m_dbEquip),
            (STORAGE_POS_EMBELLISH, &self.m_dbEmbellish),
            (STORAGE_POS_FORCE, &self.m_dbForce),
            (STORAGE_POS_ANIMUS, &self.m_dbAnimus),
            (STORAGE_POS_AUTOMINE, &self.m_dbAutomine),
        ] {
            for slot in &list.m_pStorageList {
                if slot.m_bLoad {
                    items.push(PersistedItemRow {
                        storage_code: code,
                        slot_index: slot.m_byStorageIndex,
                        item_serial: slot.m_wSerial,
                        table_code: slot.m_byTableCode,
                        item_index: slot.m_wItemIndex,
                        dur_point: slot.m_dwDur,
                        upt_info: slot.m_dwLv,
                        client_index: slot.m_byClientIndex,
                        cs_method: slot.m_byCsMethod,
                        expire_t: lend_items::stored_time(slot.m_byCsMethod, slot.m_dwT, current_unix_u32()),
                        is_locked: slot.m_bLock,
                    });
                }
            }
        }
        let trunk = if self.m_Trunk.m_byTrunkSlotNum > 0 {
            let mut tr_items = Vec::new();
            let main = self.m_Trunk.m_dbTrunk.m_pStorageList.iter().zip(self.m_Trunk.m_byItemSlotRace);
            let ext =
                self.m_Trunk.m_dbExtTrunk.m_pStorageList.iter().zip(self.m_Trunk.m_byExtItemSlotRace);
            for (i, (slot, race)) in main.chain(ext).enumerate() {
                if slot.m_bLoad {
                    tr_items.push((
                        PersistedItemRow {
                            storage_code: 5,
                            slot_index: i as u8,
                            item_serial: slot.m_wSerial,
                            table_code: slot.m_byTableCode,
                            item_index: slot.m_wItemIndex,
                            dur_point: slot.m_dwDur,
                            upt_info: slot.m_dwLv,
                            client_index: slot.m_byClientIndex,
                            cs_method: slot.m_byCsMethod,
                            expire_t: lend_items::stored_time(slot.m_byCsMethod, slot.m_dwT, current_unix_u32()),
                            is_locked: slot.m_bLock,
                        },
                        race,
                    ));
                }
            }
            Some(PersistedTrunkRecord {
                account_serial,
                slot_num: self.m_Trunk.m_byTrunkSlotNum,
                ext_slot_num: self.m_Trunk.m_byExtTrunkSlotNum,
                password: self.m_Trunk.m_wszTrunkPasswd.clone(),
                hint_index: self.m_Trunk.m_byTrunkHintIndex,
                hint_answer: self.m_Trunk.m_wszTrunkHintAnswer.clone(),
                dalant: self.m_Trunk.m_dTrunkDalant,
                gold: self.m_Trunk.m_dTrunkGold,
                items: tr_items,
            })
        } else {
            None
        };
        let now_sec = current_unix_u32();
        let mut sf_cont = Vec::new();
        for (cat_i, cat) in self.m_SFCont.iter().enumerate() {
            for (slot_i, eff) in cat.iter().enumerate() {
                if !eff.m_bExist || mount::is_ride_effect(eff.m_byEffectCode, eff.m_wEffectIndex) {
                    continue;
                }
                let elapsed = now_sec.saturating_sub(eff.m_dwStartSec);
                let rem = u32::from(eff.m_wDurSec).saturating_sub(elapsed);
                if rem > 0 {
                    sf_cont.push(PersistedSfContRow {
                        cont_code: cat_i as u8,
                        slot_index: slot_i as u8,
                        effect_code: eff.m_byEffectCode,
                        effect_index: eff.m_wEffectIndex,
                        lv: eff.m_byLv.max(1),
                        rem_sec: rem.min(u32::from(u16::MAX)) as u16,
                        eff_serial: eff.m_dwEffSerial,
                        caster_serial: eff.m_dwPlayerSerial,
                        caster_name: eff.m_wszPlayerName.clone(),
                    });
                }
            }
        }

        let mount = self.m_Mount.as_ref().map(|m| PersistedItemRow {
            storage_code: STORAGE_POS_EQUIP,
            slot_index: zs_db::MOUNT_SLOT_INDEX,
            item_serial: m.m_wSerial,
            table_code: m.m_byTableCode,
            item_index: m.m_wItemIndex,
            dur_point: m.m_dwDur,
            upt_info: m.m_dwLv,
            client_index: m.m_byClientIndex,
            cs_method: m.m_byCsMethod,
            expire_t: lend_items::stored_time(m.m_byCsMethod, m.m_dwT, current_unix_u32()),
            is_locked: m.m_bLock,
        });
        CharacterRecord {
            mount,
            serial: self.m_dwAvatorSerial,
            account_serial,
            account_id: account_id.to_string(),
            slot_index: self.m_bySlotIndex,
            char_name: self.m_wszAvatorName.clone(),
            race_sex_code: self.m_byRaceCode,
            class_code: self.m_szClassCode.clone(),
            level: self.m_byLevel.max(1),
            dalant: self.m_dwDalant,
            gold: self.m_dwGold,
            base_shape: self.m_dwBaseShape,
            map_index: self.m_SavedPlace.map_or(self.m_wMapIndex, |s| s.0),
            pos: self.m_SavedPlace.map_or(self.m_fCurPos, |s| s.1),
            hp: self.m_dwHP,
            fp: self.m_dwFP,
            sp: self.m_dwSP,
            dp: self.m_dwDP,
            exp: self.m_dExp,
            loss_exp: self.m_dLossExp,
            class_history: self.m_wClassHistory,
            last_class_grade: self.m_byLastClassGrade,
            class_init_count: self.m_dwClassInitCnt,
            max_level: self.m_byMaxLevel,
            bag_num: self.m_byBagNum.max(1),
            equip_keys: self.m_EquipKey,
            equip_upt: self.m_EquipUpt,
            stat_cum: self.m_StatCum,
            macro_raw: self.m_MacroRaw.clone(),
            link_board: self.link_board_for_db(),
            link_lock: self.m_byLinkLock,
            window_info: self.m_WindowInfo,
            block_flags: (u8::from(self.m_bBlockParty))
                | (u8::from(self.m_bBlockWhisper) << 1)
                | (u8::from(self.m_bBlockTrade) << 2)
                | (u8::from(self.m_bBlockGuildBattleMsg) << 3),
            buddies: self.m_Buddies.clone(),
            last_conn_unix: now_sec,
            items,
            trunk,
            sf_cont,
            quests: self.m_QuestMgr.to_log(),
            extra: self.extra_for_db(),
        }
    }

    /// Native: `CPlayer::SendMsg_AlterMoneyInform` @ `0x1400A2A00` (`[11, 19]`, `9B`).
    pub fn SendMsg_AlterMoneyInform(&self, byReasonCode: u8) -> RfFrame {
        _alter_money_inform_zocl {
            byReason: byReasonCode,
            dwGold: self.m_dwGold,
            dwDalant: self.m_dwDalant,
        }
        .encode()
    }
}

/// Inbound events queued from `zs-net` (`:27780` Gate) into `CMainThread::OnRun`.
#[derive(Debug, Clone)]
pub enum ClientGateEvent {
    Connected {
        slot: u16,
        peer_ipv4: [u8; 4],
    },
    Packet {
        slot: u16,
        peer_ipv4: [u8; 4],
        frame: RfFrame,
    },
    Disconnected {
        slot: u16,
    },
}

/// Outbound actions emitted by `CMainThread::OnRun` to `zs-net` (`:27780` Gate).
#[derive(Debug, Clone)]
#[allow(clippy::large_enum_variant)]
pub enum ClientGateCommand {
    SendFrame {
        slot: u16,
        frame: RfFrame,
    },
    /// Encrypt-once `VCAES` AOI fan-out (`CGameObject::CircleReport` @ `0x140120C50` & `0x140120F90`).
    CircleReport {
        recipients: PlayerBitset,
        except_slot: Option<u16>,
        frame: RfFrame,
    },
    CloseSlot {
        slot: u16,
        account_serial: u32,
        opcode: Option<(u8, u8)>,
        reason: &'static str,
    },
}

impl ClientGateCommand {
    #[inline]
    pub fn frame_for_slot(&self, target_slot: u16) -> Option<&RfFrame> {
        match self {
            Self::SendFrame { slot, frame } if *slot == target_slot => Some(frame),
            Self::CircleReport {
                recipients,
                except_slot,
                frame,
            } if *except_slot != Some(target_slot) && recipients.contains(target_slot) => {
                Some(frame)
            }
            _ => None,
        }
    }
}

#[derive(Debug, Clone)]
pub struct SimConfig {
    pub world_name: String,
    pub world_type: u8,
    /// Length of one simulation tick; `.dat` delays and speeds are converted with it.
    pub tick_interval_ms: u64,
    pub wire_mode: WireMode,
    pub accepted_protocol_versions: Vec<u32>,
    pub client_ver_check_key: String,
    pub require_hackshield_handshake: bool,
    /// When `false` (default), accounts without a configured UILock PIN are promoted to `m_byUILock = 2`
    /// so both Track 7 `SynaptixClient` (`AoP415Adapter`) and legacy `RF_Online_415.bin` enter without modal block.
    pub require_uilock: bool,
    /// When `true` (default), `[251, 1..=4]` Atmosphere/Chip War sync frames are emitted only to
    /// `SynaptixClient` / `WireMode::StatUncap32` (or sessions that send `[251, 10]`).
    pub gate_atmosphere_sync_to_modern_clients: bool,
    /// Player count per sector above which soft AOI movement coalescing/culling activates.
    pub aoi_dense_sector_threshold: usize,
    /// Nearest-peer movement broadcast cap in ultra-dense sectors (combat/HP/death stay full priority).
    pub aoi_dense_sector_peer_cap: usize,
    /// Movement coalescing cadence in milliseconds inside ultra-dense sectors.
    pub aoi_dense_move_coalesce_ms: u64,
    /// Bellato MAU 0-HP policy: `false` (default) = AoP 4.15 NPC-repairable, `true` = classic key destruction.
    pub mau_key_destroy_on_zero_hp: bool,
    /// `ReleaseType` of `WorldInfo.ini`: `true` = Release. With `false` staff accounts may found
    /// guilds with two members, and grade 1 is enough for a guild battle.
    pub release_service_mode: bool,
    /// `BuyCashItemByGold` of `WorldInfo.ini`: the cash shop takes gold.
    pub cash_items_by_gold: bool,
    pub gate_public_ipv4: [u8; 4],
    pub gate_public_port: u16,
    pub max_users: u32,
    pub population_report_interval: Duration,
    /// Configurable GM command aliases (`[gm.aliases]`) and min degree overrides (`[gm.min_dgr]`).
    pub gm: GmRegistryConfig,
}

impl Default for SimConfig {
    fn default() -> Self {
        Self {
            world_name: "Novus".to_string(),
            world_type: 0,
            tick_interval_ms: 50,
            wire_mode: WireMode::Vanilla415,
            accepted_protocol_versions: vec![126_455, 100_644],
            client_ver_check_key: "4ec74e3e8d40705eaf389410eb131999".to_string(),
            require_hackshield_handshake: false,
            require_uilock: false,
            gate_atmosphere_sync_to_modern_clients: true,
            aoi_dense_sector_threshold: 120,
            aoi_dense_sector_peer_cap: 150,
            aoi_dense_move_coalesce_ms: 200,
            mau_key_destroy_on_zero_hp: false,
            release_service_mode: true,
            cash_items_by_gold: false,
            gate_public_ipv4: [127, 0, 0, 1],
            gate_public_port: 27780,
            max_users: MAX_PLAYER as u32,
            population_report_interval: Duration::from_secs(60),
            gm: GmRegistryConfig::default(),
        }
    }
}

/// Native: `class CMainThread` (`g_Main` @ `.c:33427`, ctor `0x140173BC0`, `Init` @ `0x140176A30`, `OnRun` @ `0x1401897E0`).
/// Owns all world state (`g_Player[2532]`, `g_UserDB[2532]`, `m_WaitEnterAccount[2532]`, `maps`) without `static mut`.
pub struct CMainThread {
    pub cfg: SimConfig,
    pub m_byWorldCode: u8,
    pub m_bWorldOpen: bool,
    pub m_bWorldService: bool,
    pub tick_count: u64,
    pub last_tick_duration: Duration,
    pub players: Vec<CPlayer>,
    pub users: Vec<CUserDB>,
    pub parties: Vec<CPartyPlayer>,
    pub m_WaitEnterAccount: Vec<_WAIT_ENTER_ACCOUNT>,
    pub maps: Vec<CMapData>,
    pub data_tables: Option<Arc<GameDataTables>>,
    pub m_ItemBoxes: Vec<CItemBox>,
    pub m_Stores: Vec<CItemStore>,
    pub m_Npcs: Vec<CMerchant>,
    pub m_EconomyRate: _economy_rate,
    pub m_Economy: economy::Economy,
    pub m_EventPoints: event_points::EventPoints,
    pub m_OreAmount: mining::OreAmount,
    pub m_Settlement: settlement::Settlement,
    pub m_TimeLimit: time_limit::TimeLimit,
    pub m_Greetings: notices::Greetings,
    /// The operator who listens and the character (`CChatStealSystem`).
    pub m_ChatSteal: Option<(u16, u32)>,
    pub m_BossRecord: war_extras::BossRecord,
    pub m_Evacuation: war_extras::Evacuation,
    m_dwNextMachineSerial: u32,
    m_dwNextVeinGrade: u32,
    m_dwNextQuestTick: u32,
    /// Database work that starts outside a client request.
    m_DqsQueue: Vec<DqsRequest>,
    pub m_World: persist::WorldStore,
    pub m_UpgradeRng: UpgradeRng,
    pub m_CombatRng: CombatRng,
    pub m_PendingCashOrders: Vec<PendingCashOrder>,
    pub m_CashEvents: cash_shop::CashEvents,
    pub m_u64NextCashOrderId: u64,
    pub monsters: Vec<CMonster>,
    pub active_monster_slots: Vec<u16>,
    pub(crate) m_MonsterKinds: std::collections::HashMap<u16, Arc<monster_ai::MonsterKind>>,
    pub(crate) m_Anger: monster_ai::AngerTable,
    /// The five places around each hunted character.
    pub(crate) m_AroundSlots: std::collections::HashMap<monster_ai::AggroKey, [Option<monster_ai::AggroKey>; 5]>,
    pub(crate) m_MonsterGrid: monster_think::MonsterGrid,
    /// Living monsters per spawn dummy.
    pub(crate) m_SpawnPlaceLive: Vec<u16>,
    pub free_monster_slots: Vec<u16>,
    pub next_monster_serial: u32,
    pub m_Spawners: Vec<MonsterSpawnerEntry>,
    pub m_woken_maps: [bool; 256],
    pub m_BossSchedule: Vec<CBossScheduleEntry>,
    pub animus: Vec<CAnimus>,
    pub active_animus_slots: Vec<u16>,
    pub next_animus_serial: u32,
    pub parking_units: Vec<CParkingUnit>,
    pub active_parking_unit_slots: Vec<u16>,
    pub next_parking_unit_serial: u32,
    pub guard_towers: Vec<CGuardTower>,
    pub active_tower_slots: Vec<u16>,
    pub free_tower_slots: Vec<u16>,
    pub next_tower_serial: u32,
    pub traps: Vec<CTrap>,
    pub active_trap_slots: Vec<u16>,
    pub free_trap_slots: Vec<u16>,
    pub next_trap_serial: u32,
    pub m_HolySys: CHolyStoneSystem,
    pub m_Patriarch: PatriarchElectProcessor,
    pub m_NuclearMgr: CNuclearBombMgr,
    pub m_Atmosphere: AtmosphereState,
    pub m_GuildMgr: GuildManager,
    pub m_GuildBattleMgr: CGuildBattleController,
    pub m_GuildRooms: GuildRooms,
    pub m_AuctionMgr: CUnmannedTraderController,
    pub m_PostMgr: CPostSystem,
    pub m_DungeonMgr: DungeonManager,
    pub m_ShipLine: transport_ship::ShipLine,
    pub m_VoteSys: [CVoteSystem; 3],
    pub m_Ranking: CPvpUserRankingInfo,
    pub pending_recalls: Vec<recall::CRecallRequest>,
    pub next_recall_request_id: u16,
    pub pending_audit_events: Vec<SecurityAuditEvent>,
    /// Messages to the account server from code that has no `auth_out`.
    pub pending_auth: Vec<AccountLineOutbound>,
    /// Accounts under `%mute` and the end of it ([`Self::now_ms`]). It survives a new login.
    pub m_ReturnGates: return_gate::CReturnGateController,
    /// `CGuardTower::s_Temp`.
    pub(crate) m_TowersToRestore: Vec<tower_trap::TowerToRestore>,
    pub m_Muted: std::collections::HashMap<u32, u64>,
    last_sfcont_sweep_sec: u32,
    /// The hour the timed charms were last looked at.
    pub(crate) m_byCharmHour: u8,
    last_pop_report_at: Instant,
    pop_sample_sum: u64,
    pop_sample_count: u64,
    pop_peak_hour: u32,
}

impl CMainThread {
    /// Native: `CMainThread::CMainThread` @ `0x140173BC0` + `CMainThread::ObjectInit` @ `0x14017FFB0`.
    pub fn new(cfg: SimConfig, maps: Vec<CMapData>) -> Self {
        let players = (0..MAX_PLAYER as u16).map(CPlayer::new).collect();
        let users = (0..MAX_PLAYER as u16).map(CUserDB::Init).collect();
        let parties = (0..MAX_PLAYER as u16).map(CPartyPlayer::new).collect();
        let m_WaitEnterAccount = (0..MAX_PLAYER)
            .map(|_| _WAIT_ENTER_ACCOUNT::default())
            .collect();
        Self {
            cfg,
            m_byWorldCode: 0,
            m_bWorldOpen: false,
            m_bWorldService: false,
            tick_count: 0,
            last_tick_duration: Duration::ZERO,
            players,
            users,
            parties,
            m_WaitEnterAccount,
            maps,
            data_tables: None,
            m_ItemBoxes: (0..MAX_ITEMBOX as u16).map(CItemBox::empty).collect(),
            m_Stores: Vec::new(),
            m_Npcs: Vec::new(),
            m_EconomyRate: _economy_rate::default(),
            m_Economy: Default::default(),
            m_EventPoints: Default::default(),
            m_OreAmount: mining::OreAmount::default(),
            m_Settlement: Default::default(),
            m_TimeLimit: Default::default(),
            m_Greetings: Default::default(),
            m_ChatSteal: None,
            m_BossRecord: Default::default(),
            m_Evacuation: Default::default(),
            m_dwNextMachineSerial: 0,
            m_dwNextVeinGrade: 0,
            m_dwNextQuestTick: 0,
            m_DqsQueue: Vec::new(),
            m_World: persist::WorldStore::default(),
            m_UpgradeRng: UpgradeRng::new(0x5359_4E41_5054_4958),
            m_CombatRng: CombatRng::from_os_csprng(),
            m_PendingCashOrders: Vec::new(),
            m_CashEvents: Default::default(),
            m_u64NextCashOrderId: 1,
            monsters: (0..MAX_MONSTER as u16).map(CMonster::empty).collect(),
            active_monster_slots: Vec::with_capacity(1024),
            m_MonsterKinds: std::collections::HashMap::new(),
            m_Anger: monster_ai::AngerTable::new(&zs_data::AggroIni::default(), None),
            m_AroundSlots: std::collections::HashMap::new(),
            m_MonsterGrid: monster_think::MonsterGrid::default(),
            m_SpawnPlaceLive: Vec::new(),
            free_monster_slots: (0..MAX_MONSTER as u16).rev().collect(),
            next_monster_serial: MONSTER_SERIAL_BASE,
            m_Spawners: Vec::new(),
            m_woken_maps: [false; 256],
            m_BossSchedule: Vec::new(),
            animus: (0..MAX_PLAYER as u16).map(CAnimus::empty).collect(),
            active_animus_slots: Vec::with_capacity(256),
            next_animus_serial: ANIMUS_SERIAL_BASE,
            parking_units: (0..MAX_PLAYER as u16).map(CParkingUnit::empty).collect(),
            active_parking_unit_slots: Vec::with_capacity(256),
            next_parking_unit_serial: PARKING_UNIT_SERIAL_BASE,
            guard_towers: (0..MAX_GUARD_TOWERS as u16).map(CGuardTower::empty).collect(),
            active_tower_slots: Vec::with_capacity(128),
            free_tower_slots: (0..MAX_GUARD_TOWERS as u16).rev().collect(),
            next_tower_serial: TOWER_SERIAL_BASE,
            traps: (0..MAX_TRAPS as u16).map(CTrap::empty).collect(),
            active_trap_slots: Vec::with_capacity(256),
            free_trap_slots: (0..MAX_TRAPS as u16).rev().collect(),
            next_trap_serial: TRAP_SERIAL_BASE,
            m_HolySys: CHolyStoneSystem::default(),
            m_Patriarch: PatriarchElectProcessor::default(),
            m_NuclearMgr: CNuclearBombMgr::default(),
            m_Atmosphere: AtmosphereState::default(),
            m_GuildMgr: GuildManager::new(),
            m_GuildBattleMgr: CGuildBattleController::new(),
            m_GuildRooms: GuildRooms::default(),
            m_AuctionMgr: CUnmannedTraderController::new(),
            m_PostMgr: CPostSystem::new(),
            m_DungeonMgr: DungeonManager::default(),
            m_ShipLine: Default::default(),
            m_VoteSys: Default::default(),
            m_Ranking: CPvpUserRankingInfo::default(),
            pending_recalls: Vec::new(),
            next_recall_request_id: 1,
            pending_audit_events: Vec::new(),
            pending_auth: Vec::new(),
            m_ReturnGates: Default::default(),
            m_TowersToRestore: Vec::new(),
            m_Muted: std::collections::HashMap::new(),
            last_sfcont_sweep_sec: 0,
            m_byCharmHour: u8::MAX,
            last_pop_report_at: Instant::now(),
            pop_sample_sum: 0,
            pop_sample_count: 0,
            pop_peak_hour: 0,
        }
    }

    pub fn with_data_tables(mut self, tables: Option<Arc<GameDataTables>>) -> Self {
        if let Some(t) = tables.as_deref() {
            self.m_Anger = monster_ai::AngerTable::new(&t.aggro_ini, Some(t));
        }
        self.m_MonsterKinds.clear();
        self.data_tables = tables;
        self.init_holy_system();
        let holy = self.data_tables.as_ref().map(|t| t.holy.clone()).unwrap_or_default();
        self.refill_ore(&holy);
        self.hydrate_stores_from_tables();
        self.load_cash_events(current_unix_u32());
        self.load_ships();
        if let Some(tables) = self.data_tables.as_deref() {
            self.m_TimeLimit = time_limit::TimeLimit::new(&tables.time_limit_ini);
        }
        self.load_event_points(current_unix_u32());
        self.hydrate_spawners_from_maps();
        self
    }

    /// Native: `CMainThread::pc_TransIPKeyInform` @ `0x14018A1F0` (RVA `0x18A1F0`, `.c:213646-213778`).
    /// Stages a `[1, 8]` `_trans_account_inform_acwr` handover token and returns `[1, 9]` `ret_code`.
    pub fn pc_TransIPKeyInform(&mut self, inform: _trans_account_inform_acwr) -> u8 {
        let now = Instant::now();
        let mut free_idx = None;
        for (i, slot) in self.m_WaitEnterAccount.iter_mut().enumerate() {
            if slot.m_bLoad {
                if slot.staged_at.is_some_and(|t| now.duration_since(t) > WAIT_ENTER_TTL) {
                    slot.Release();
                    if free_idx.is_none() {
                        free_idx = Some(i);
                    }
                } else if slot
                    .inform
                    .as_ref()
                    .is_some_and(|inf| inf.dwAccountSerial == inform.dwAccountSerial)
                {
                    free_idx = Some(i);
                    break;
                }
            } else if free_idx.is_none() {
                free_idx = Some(i);
            }
        }

        let Some(idx) = free_idx else {
            return 1;
        };
        self.m_WaitEnterAccount[idx] = _WAIT_ENTER_ACCOUNT {
            m_bLoad: true,
            staged_at: Some(now),
            inform: Some(inform),
        };
        0
    }

    /// Validates C→S `[1, 1]` `_enter_world_request_zone` against `ms_szClientVerCheck` and
    /// `m_WaitEnterAccount[2532]` (`CalcCodeKey(master_key)` + protocol version + billing invariants).
    ///
    /// Native: `CNetworkEX::EnterWorldRequest` @ `0x140166070` (`.c:197337-197427`)
    /// -> `CUserDB::Enter_Account` @ `0x1400C89F0` (`.c:124275-124470`).
    pub fn handle_enter_world_request(
        &mut self,
        slot: u16,
        peer_ipv4: [u8; 4],
        req: &_enter_world_request_zone,
        gate_out: &mut Vec<ClientGateCommand>,
        auth_out: &mut Vec<AccountLineOutbound>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }

        let check_key = self.cfg.client_ver_check_key.as_str();
        let key_invalid = check_key != "X"
            && (req.szClientVerCheckKey.len() != 32 || req.szClientVerCheckKey != check_key);
        if key_invalid {
            let res = _enter_world_result_zone {
                byResult: _enter_world_result_zone::ERR_KEY_CHECK,
                byUserGrade: 0,
                bySvrType: self.cfg.world_type,
            };
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: res.encode(),
            });
            self.close_slot_with_reason(slot, Some((1, 1)), "enter_world_client_ver_key_invalid", gate_out);
            return;
        }

        let active_users = self.users.iter().filter(|u| u.m_bActive).count() as u32;
        if self.users[idx].m_bActive
            || self.players[idx].m_bLoad
            || active_users >= self.cfg.max_users
        {
            self.close_slot_with_reason(slot, Some((1, 1)), "enter_world_slot_busy_or_server_full", gate_out);
            return;
        }

        let now = Instant::now();
        let mut matched_inform: Option<_trans_account_inform_acwr> = None;
        for wait in &mut self.m_WaitEnterAccount {
            if !wait.m_bLoad {
                continue;
            }
            if wait.staged_at.is_some_and(|t| now.duration_since(t) > WAIT_ENTER_TTL) {
                wait.Release();
                continue;
            }
            if let Some(inf) = &wait.inform {
                if inf.dwAccountSerial == req.dwAccountSerial && inf.dwKey == req.dwMasterKey {
                    matched_inform = wait.inform.take();
                    wait.Release();
                    break;
                }
            }
        }

        let Some(inform) = matched_inform else {
            self.close_slot_with_reason(slot, Some((1, 1)), "enter_world_wait_ticket_missing_or_mismatch", gate_out);
            return;
        };

        let proto_ok = inform.byUserDgr > 0
            || self
                .cfg
                .accepted_protocol_versions
                .contains(&req.dwProtocolVer);
        let duplicate_online = self
            .users
            .iter()
            .any(|u| u.m_bActive && u.m_dwAccountSerial == req.dwAccountSerial);
        let billing_ok = inform.byUserDgr > 0
            || (inform.iType != 0
                && !((inform.iType == 2 || inform.iType == 5) && inform.lRemainTime <= 0));

        if !proto_ok || duplicate_online || !billing_ok {
            let reason = if !proto_ok {
                "enter_world_protocol_version_rejected"
            } else if duplicate_online {
                "enter_world_duplicate_account_online"
            } else {
                "enter_world_billing_rejected"
            };
            auth_out.push(AccountLineOutbound::SendFrame(
                _logout_account_request_wrac {
                    gidGlobal: inform.gidGlobal,
                }
                .encode(),
            ));
            self.close_slot_with_reason(slot, Some((1, 1)), reason, gate_out);
            return;
        }

        let effective_uilock = if !self.cfg.require_uilock && inform.szUILock_pw.is_empty() {
            2
        } else {
            inform.byUILock
        };

        let user = &mut self.users[idx];
        user.m_bActive = true;
        user.m_dwAccountSerial = inform.dwAccountSerial;
        user.m_szAccountID = inform.szAccountID;
        user.m_byUserDgr = inform.byUserDgr;
        user.m_bySubDgr = inform.bySubDgr;
        user.m_gidGlobal = inform.gidGlobal;
        user.m_dwIP = peer_ipv4;
        user.m_bChatLock = inform.bChatLock;
        user.m_iBillingType = inform.iType;
        user.m_bPcBang = inform.bIsPcBang;
        user.m_bAgeLimit = inform.bAgeLimit;
        user.m_byPaymentType = inform.byPaymentType;
        user.m_lRemainTime = inform.lRemainTime;
        user.m_stEndDate = inform.stEndDate;
        user.m_byUILock = effective_uilock;
        user.m_byUILock_failcnt = inform.byUILock_failcnt;
        user.m_szUILock_pw = inform.szUILock_pw;
        user.m_byUILock_HintIndex = inform.byUILock_HintIndex;
        user.m_uszUILock_HintAnswer = inform.uszUILock_HintAnswer;
        user.m_byUILock_FindPassFailCount = inform.byUILockFindPassFailCount;
        user.m_dwRequestMoveCharacterSerialList = inform.dwRequestMoveCharacterSerialList;
        user.m_dwTournamentCharacterSerialList = inform.dwTournamentCharacterSerialList;
        user.m_RegedList = Default::default();
        user.m_bRegedLoaded = false;
        user.m_bDBWait = false;
        user.m_bySelSlotIndex = 0xFF;

        auth_out.push(AccountLineOutbound::SendFrame(
            _enter_world_request_wrac {
                gidGlobal: inform.gidGlobal,
                idLocal: user.m_idWorld,
                ulConnectIP: peer_ipv4,
            }
            .encode(),
        ));

        let ok_res = _enter_world_result_zone {
            byResult: 0,
            byUserGrade: user.m_byUserDgr,
            bySvrType: self.cfg.world_type,
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: ok_res.encode(),
        });
    }

    /// P0-2: Structured `WARN` log + `ClientGateCommand::CloseSlot` emission.
    /// Logs slot, account_serial, optional opcode, and explicit reason (never keys or passwords).
    pub(crate) fn close_slot_with_reason(
        &self,
        slot: u16,
        opcode: Option<(u8, u8)>,
        reason: &'static str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let account_serial = self
            .users
            .get(usize::from(slot))
            .map(|u| u.m_dwAccountSerial)
            .unwrap_or(0);
        tracing::warn!(
            slot,
            account_serial,
            opcode = ?opcode,
            reason,
            "Forcing client disconnect (CloseSlot)"
        );
        // `[1, 16]` tells why (`.c:124196`); broken requests get no word in the original either.
        let told = match reason {
            "gm_kick_command" | "gm_ban_command" => Some(0),
            "auth_enter_world_result_rejected" | "auth_force_close_command" => Some(1),
            "auth_world_exit" => Some(2),
            "uilock_max_fail_count_exceeded" => Some(8),
            _ => None,
        };
        if let Some(wMsgCode) = told {
            let frame = _server_notify_inform_zone { wMsgCode, dwPushIP: 0 }.encode();
            gate_out.push(ClientGateCommand::SendFrame { slot, frame });
        }
        gate_out.push(ClientGateCommand::CloseSlot {
            slot,
            account_serial,
            opcode,
            reason,
        });
    }

    /// Native: `CMainThread::CheckConnNumLog` @ `0x14018B2C0` (`.c:214189-214401`).
    /// Builds `[50, 100]` `_user_num_report_wrac` population telemetry per race (`[Bellato, Cora, Accretia]`).
    pub fn build_user_num_report(&mut self) -> _user_num_report_wrac {
        let active = self.active_user_count() as u32;
        self.pop_sample_sum = self.pop_sample_sum.saturating_add(u64::from(active));
        self.pop_sample_count = self.pop_sample_count.saturating_add(1);
        self.pop_peak_hour = self.pop_peak_hour.max(active);

        let avg = (self.pop_sample_sum / self.pop_sample_count.max(1)) as u32;
        let mut per_race = [0u32; 3];
        for p in &self.players {
            if p.m_bLoad {
                let race_idx = usize::from(p.m_byRaceCode / 2);
                if race_idx < 3 {
                    per_race[race_idx] += 1;
                }
            }
        }

        _user_num_report_wrac {
            dwAveragePerHour: avg,
            dwMaxPerHour: self.pop_peak_hour,
            dwPlayerPerRace: per_race,
            szLogDate: String::new(),
        }
    }

    /// Executes one deterministic world simulation tick.
    ///
    /// Native: `CMainThread::OnRun` @ `0x1401897E0` (RVA `0x1897E0`, `.c:213341-213492`).
    pub fn OnRun(
        &mut self,
        auth_rx: &flume::Receiver<AccountLineEvent>,
        auth_tx: &flume::Sender<AccountLineOutbound>,
        gate_rx: &flume::Receiver<ClientGateEvent>,
        gate_tx: &flume::Sender<ClientGateCommand>,
        dqs_done_rx: &flume::Receiver<DqsCompletion>,
        dqs_req_tx: &flume::Sender<DqsRequest>,
    ) {
        let tick_start = Instant::now();
        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        // 1. Drain AccountLine (:29000) S2S events (`CNetworkEX::AccountLineAnalysis` @ `0x14016EB50`)
        while let Ok(ev) = auth_rx.try_recv() {
            match ev {
                AccountLineEvent::WorldRegistered { world_code, .. } => {
                    self.m_byWorldCode = world_code;
                    self.m_bWorldOpen = true;
                    self.m_bWorldService = true;
                }
                AccountLineEvent::Disconnected
                | AccountLineEvent::WorldRegistrationFailed { .. } => {
                    self.m_bWorldOpen = false;
                    self.m_bWorldService = false;
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::TransAccountInform(inf)) => {
                    let gid = inf.gidGlobal;
                    let ret = self.pc_TransIPKeyInform(*inf);
                    auth_out.push(AccountLineOutbound::SendFrame(
                        _trans_account_report_wrac {
                            gidGlobal: gid,
                            byRetCode: ret,
                        }
                        .encode(),
                    ));
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::EnterWorldResult(res)) => {
                    let idx = usize::from(res.idLocal.wIndex);
                    if res.byRetCode != 0
                        && idx < MAX_PLAYER
                        && self.users[idx].m_bActive
                        && self.users[idx].m_idWorld == res.idLocal
                    {
                        self.close_slot_with_reason(
                            res.idLocal.wIndex,
                            None,
                            "auth_enter_world_result_rejected",
                            &mut gate_out,
                        );
                    }
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::ForceCloseCommand(cmd)) => {
                    let slot = cmd.idLocal.wIndex;
                    // The place may belong to somebody else by now (`.c:213810`).
                    let user = self.users.get(usize::from(slot));
                    if user.is_some_and(|u| u.m_bActive && u.m_idWorld == cmd.idLocal) {
                        self.close_slot_with_reason(
                            slot,
                            None,
                            "auth_force_close_command",
                            &mut gate_out,
                        );
                    }
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::UILockInitResult {
                    ret,
                    user_index,
                    uilock_pw,
                    hint_index,
                    hint_answer,
                }) => {
                    let idx = usize::from(user_index);
                    if idx < MAX_PLAYER && self.users[idx].m_bActive {
                        if ret == 0 {
                            let u = &mut self.users[idx];
                            u.m_byUILock = 2;
                            u.m_byUILock_failcnt = 0;
                            u.m_szUILock_pw = uilock_pw;
                            u.m_byUILock_HintIndex = hint_index;
                            u.m_uszUILock_HintAnswer = hint_answer;
                        }
                        gate_out.push(ClientGateCommand::SendFrame {
                            slot: user_index,
                            frame: _uilock_init_result_zocl {
                                byRet: ret,
                                byUILock_HintIndex: hint_index,
                            }
                            .encode(),
                        });
                    }
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::UILockUpdateResult {
                    ret,
                    user_index,
                    uilock_pw,
                    hint_index,
                    hint_answer,
                }) => {
                    let idx = usize::from(user_index);
                    if idx < MAX_PLAYER && self.users[idx].m_bActive {
                        if ret == 0 {
                            let u = &mut self.users[idx];
                            u.m_szUILock_pw = uilock_pw;
                            u.m_byUILock_HintIndex = hint_index;
                            u.m_uszUILock_HintAnswer = hint_answer;
                        }
                        gate_out.push(ClientGateCommand::SendFrame {
                            slot: user_index,
                            frame: _uilock_update_info_result_zocl { byRet: ret }.encode(),
                        });
                    }
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::ChatLockCommand {
                    id_local,
                    block_time_hours,
                }) => {
                    let idx = usize::from(id_local.wIndex);
                    if idx < MAX_PLAYER
                        && self.users[idx].m_bActive
                        && self.users[idx].m_idWorld == id_local
                    {
                        self.users[idx].m_bChatLock = block_time_hours > 0;
                        if block_time_hours > 0 {
                            let frame = RfFrame::new(2, 12, vec![1]);
                            gate_out.push(ClientGateCommand::SendFrame { slot: id_local.wIndex, frame });
                        }
                    }
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::WorldServiceInform { service }) => {
                    self.m_bWorldService = service;
                }
                // `pc_AllUserMsgInform` (`.c:213889`): a line that starts with `$` is a notice.
                // Commands behind `%` are not run without an operator who can be named.
                AccountLineEvent::Inbound(AuthToZoneMsg::WorldMsgInform { message }) => {
                    if let Some(text) = message.strip_prefix('$') {
                        self.pc_AllUserGMNoticeInform(text, &mut gate_out);
                    }
                }
                // `pc_AllUserKickInform` (`.c:213868`): everybody has to leave.
                AccountLineEvent::Inbound(AuthToZoneMsg::WorldExitInform) => {
                    self.m_bWorldService = false;
                    for slot in 0..self.users.len() as u16 {
                        if self.users[usize::from(slot)].m_bActive {
                            self.close_slot_with_reason(slot, None, "auth_world_exit", &mut gate_out);
                        }
                    }
                }
                AccountLineEvent::Inbound(AuthToZoneMsg::UserBlockResult {
                    result,
                    id_gm,
                    account_serial,
                    ..
                }) => self.user_block_result(result, id_gm, account_serial, &mut gate_out),
                _ => {}
            }
        }

        // 2. Drain async PostgreSQL 17 completions (`CMainThread::DQSCompleteProcess` @ `0x140186A80`)
        while let Ok(done) = dqs_done_rx.try_recv() {
            self.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
        }

        // 3. Drain ClientLine (:27780) inbound events (`CNetWorking::OnLoop` @ `0x1403D1410`)
        while let Ok(cev) = gate_rx.try_recv() {
            match cev {
                ClientGateEvent::Connected { .. } => {}
                ClientGateEvent::Packet {
                    slot,
                    peer_ipv4,
                    frame,
                } => {
                    self.ClientLineAnalysis(
                        slot,
                        peer_ipv4,
                        &frame,
                        &mut gate_out,
                        &mut auth_out,
                        &mut dqs_out,
                    );
                }
                ClientGateEvent::Disconnected { slot } => {
                    self.handle_client_disconnect(slot, &mut gate_out, &mut auth_out, &mut dqs_out);
                }
            }
        }

        // 3b. Periodic CItemBox ground loot owner-unlock & expiration sweep
        self.OnLoop_ItemBoxes(&mut gate_out);

        // 3b2. M6 Spawners, Pit Boss schedule & active-index CMonster::Loop (`O(active)`)
        self.tick_spawners_and_bosses(&mut gate_out);
        self.tick_active_monsters(&mut gate_out);

        // 3b3. M7 Cora Animus, Guard Towers & Stealth Traps (`O(active)`)
        self.tick_active_animus(&mut gate_out);
        self.tick_active_towers(&mut gate_out);
        self.tick_active_traps(&mut gate_out);
        self.tick_parked_units(&mut gate_out);

        // 3b4. M8 Chip War / Holy Stone, Mining, Nuclear Bombs & `[251, 1..=4]` Atmosphere Sync
        self.tick_holy_stone_system(&mut gate_out);
        self.tick_player_mining(&mut gate_out);
        self.tick_guild_machines(&mut gate_out);
        self.tick_personal_machines(&mut gate_out);
        self.tick_time_limit(&mut gate_out);
        self.tick_notices(&mut gate_out);
        self.tick_elan(&mut gate_out);
        self.tick_nuclear_bombs(&mut gate_out);
        self.tick_atmosphere_sync(&mut gate_out);
        self.tick_dungeons(&mut gate_out);

        self.tick_effect_timers(&mut gate_out);
        self.tick_player_growth(&mut gate_out);
        self.tick_targets(&mut gate_out);
        self.tick_return_gates(&mut gate_out);

        // 3c. Periodic SFCont buff/debuff expiration sweep (`CCharacter::UpdateSFCont` @ `0x14011B800`)
        let now_sec = current_unix_u32();
        if now_sec > self.last_sfcont_sweep_sec {
            self.last_sfcont_sweep_sec = now_sec;
            self.UpdateSFCont_AllPlayers(now_sec, &mut gate_out);
            self.check_hp_send_party(&mut gate_out);
            self.tick_trader(now_sec, &mut gate_out);
            self.tick_guilds(now_sec, &mut gate_out);
            self.tick_guild_battles(now_sec, &mut gate_out);
            self.regrade_veins(now_sec);
            self.tick_pvp_state(&mut gate_out);
            let local = crate::clock::LocalTime::at(now_sec);
            self.tick_lend_items(now_sec, local.hour, &mut gate_out);
            self.tick_cash_events(now_sec, &mut gate_out);
            self.tick_economy(now_sec, &local, &mut gate_out);
            self.refill_stores(now_sec);
            self.m_EventPoints.step(i64::from(now_sec));
            if local.second_of_day() == 0 {
                self.m_EventPoints.midnight();
            }
            self.tick_ships(local.second_of_day() / 60, &mut gate_out);
            self.tick_ranking(&local, &mut gate_out);
            self.tick_council(&local, &mut gate_out);
            self.tick_race_votes(&mut gate_out);
            self.tick_recalls();
            self.tick_potions((local.hour, local.minute, local.second) == (0, 0, 0), &mut gate_out);
            if now_sec >= self.m_dwNextQuestTick {
                self.m_dwNextQuestTick = now_sec + 10;
                self.tick_quests(&mut gate_out);
            }
            self.tick_world_store();
        }

        // 4. Periodic `[50, 100]` population report to `SynaptixAuthServer` (`CheckConnNumLog` @ `0x14018B2C0`)
        if self.m_bWorldOpen
            && !self.cfg.population_report_interval.is_zero()
            && tick_start.duration_since(self.last_pop_report_at)
                >= self.cfg.population_report_interval
        {
            let report = self.build_user_num_report();
            auth_out.push(AccountLineOutbound::SendFrame(report.encode()));
            self.last_pop_report_at = tick_start;
        }

        for req in dqs_out.into_iter().chain(std::mem::take(&mut self.m_DqsQueue)) {
            // Kept for the next tick when the queue is full.
            if !self.m_DqsQueue.is_empty() {
                self.m_DqsQueue.push(req);
            } else if let Err(flume::TrySendError::Full(req)) = dqs_req_tx.try_send(req) {
                self.m_DqsQueue.push(req);
            }
        }
        let mut lost = 0usize;
        for cmd in auth_out.into_iter().chain(self.pending_auth.drain(..)) {
            lost += usize::from(auth_tx.try_send(cmd).is_err());
        }
        for cmd in gate_out {
            lost += usize::from(gate_tx.try_send(cmd).is_err());
        }
        if lost > 0 {
            tracing::error!(lost, "outgoing messages dropped: a network queue is full or closed");
        }

        self.tick_count = self.tick_count.wrapping_add(1);
        self.last_tick_duration = tick_start.elapsed();
    }

    /// Thin ergonomic alias delegating 1:1 to canonical `CMainThread::OnRun` (`docs/SYMBOL_CONCORDANCE.md`).
    #[inline]
    pub fn OnLoop(
        &mut self,
        auth_rx: &flume::Receiver<AccountLineEvent>,
        auth_tx: &flume::Sender<AccountLineOutbound>,
        gate_rx: &flume::Receiver<ClientGateEvent>,
        gate_tx: &flume::Sender<ClientGateCommand>,
        dqs_done_rx: &flume::Receiver<DqsCompletion>,
        dqs_req_tx: &flume::Sender<DqsRequest>,
    ) {
        self.OnRun(auth_rx, auth_tx, gate_rx, gate_tx, dqs_done_rx, dqs_req_tx);
    }

    #[inline]
    pub fn active_user_count(&self) -> usize {
        self.users.iter().filter(|u| u.m_bActive).count()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use zs_crypto::CalcCodeKey;
    use zs_data::_map_fld;
    use zs_db::{InMemoryCharacterStore, DB_RET_DUPLICATE_NAME};
    use zs_protocol::gate_wire::{
        _add_char_request_zone, _add_char_result_zone, _base_download_result_zocl,
        _del_char_request_zone, _del_char_result_zone, _moveout_user_request_zone,
        _moveout_user_result_zone, _new_pos_start_request_clzo, _new_pos_start_result_zocl,
        _reged_char_request_zone, _reged_char_result_zone, _sel_char_request_zone,
        _sel_char_result_zone, _uilock_init_request_clzo, _uilock_user_certify_request_clzo,
    };
    use zs_protocol::init_wire::{_other_shape_all_zocl, _other_shape_request_clzo, _player_fixpositon_zocl};
    use zs_protocol::DEFAULT_CLIENT_VER_CHECK_KEY;
    use zs_world::CBsp;

    fn sample_inform(serial: u32, id: &str, mixed_key: [u32; 4]) -> _trans_account_inform_acwr {
        _trans_account_inform_acwr {
            gidGlobal: _GLBID {
                dwIndex: serial,
                dwSerial: serial * 10,
            },
            dwKey: mixed_key,
            dwClientIP: [127, 0, 0, 1],
            dwAccountSerial: serial,
            szAccountID: id.to_string(),
            szJpnUSN: String::new(),
            szAccountOldID: String::new(),
            byUserDgr: 0,
            bySubDgr: 0,
            bChatLock: false,
            iType: 1,
            szCMS: String::new(),
            lRemainTime: 3600,
            stEndDate: _SYSTEMTIME::default(),
            byUILock: 0,
            byUILock_failcnt: 0,
            szUILock_pw: String::new(),
            szAccount_pw: String::new(),
            byUILock_HintIndex: 0,
            uszUILock_HintAnswer: String::new(),
            byUILockFindPassFailCount: 0,
            dwRequestMoveCharacterSerialList: [0; 3],
            dwTournamentCharacterSerialList: [0; 3],
            bIsPcBang: false,
            nTrans: 0,
            bAgeLimit: true,
            bBillLogin: true,
            byPaymentType: 1,
        }
    }

    fn synthetic_hq_maps() -> Vec<CMapData> {
        (0..3)
            .map(|race| {
                let fld = _map_fld {
                    m_dwIndex: race,
                    m_strCode: format!("HQ_{race}"),
                    m_strFileName: format!("HQ_{race}"),
                    m_nMapType: 0,
                    m_nLayerNum: 1,
                    m_nRaceVillageCode: race as i32,
                    m_nMonsterSetFileNum: 0,
                    m_nMapClass: 0,
                    m_nRadius: 7,
                    m_nLevelLimit: 1,
                    m_nUpLevelLim: -1,
                    m_nPotionLim: 20100,
                    m_nRacePvpUsable: [0, 0, 0],
                };
                let bsp = CBsp {
                    m_bLoaded: true,
                    bb_min: [-2000, -500, -2000],
                    bb_max: [2000, 500, 2000],
                    ..Default::default()
                };
                CMapData::OpenMap(fld, bsp)
            })
            .collect()
    }

    #[test]
    fn enter_world_handshake_verifies_master_key_and_supports_both_415_and_ph_versions() {
        let mut main = CMainThread::new(SimConfig::default(), Vec::new());
        let raw_master = [0xAA11_2233, 0xBB44_5566, 0xCC77_8899, 0xDD00_EEFF];
        let mixed_key = CalcCodeKey(&raw_master);
        assert_eq!(
            main.pc_TransIPKeyInform(sample_inform(1001, "nyx", mixed_key)),
            0
        );

        let req = _enter_world_request_zone {
            dwAccountSerial: 1001,
            dwMasterKey: mixed_key,
            bFullMode: true,
            dwProtocolVer: 100_644,
            szClientVerCheckKey: DEFAULT_CLIENT_VER_CHECK_KEY.to_string(),
        };

        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        main.handle_enter_world_request(0, [127, 0, 0, 1], &req, &mut gate_out, &mut auth_out);

        assert!(main.users[0].m_bActive);
        assert_eq!(main.users[0].m_szAccountID, "nyx");
        assert_eq!(main.users[0].m_byUILock, 2);
        assert_eq!(auth_out.len(), 1);
        assert_eq!(gate_out.len(), 1);

        main.players[0].m_bLoad = true;
        main.players[0].m_byRaceCode = 4; // Accretia
        let report = main.build_user_num_report();
        assert_eq!(report.dwMaxPerHour, 1);
        assert_eq!(report.dwPlayerPerRace, [0, 0, 1]);
    }

    #[test]
    fn m2_full_lobby_crud_uilock_10_packet_download_and_two_player_aoi_spawn() {
        let mut main = CMainThread::new(SimConfig::default(), synthetic_hq_maps());
        let store = InMemoryCharacterStore::new();

        let (auth_ev_tx, auth_ev_rx) = flume::unbounded();
        let (auth_out_tx, auth_out_rx) = flume::unbounded();
        let (gate_ev_tx, gate_ev_rx) = flume::unbounded();
        let (gate_cmd_tx, gate_cmd_rx) = flume::unbounded();
        let (dqs_done_tx, dqs_done_rx) = flume::unbounded();
        let (dqs_req_tx, dqs_req_rx) = flume::unbounded();

        let pump = |m: &mut CMainThread| {
            m.OnRun(
                &auth_ev_rx,
                &auth_out_tx,
                &gate_ev_rx,
                &gate_cmd_tx,
                &dqs_done_rx,
                &dqs_req_tx,
            );
            while let Ok(req) = dqs_req_rx.try_recv() {
                let _ = dqs_done_tx.send(store.handle_request(req));
            }
            m.OnRun(
                &auth_ev_rx,
                &auth_out_tx,
                &gate_ev_rx,
                &gate_cmd_tx,
                &dqs_done_rx,
                &dqs_req_tx,
            );
        };

        // 1. Handover & [1, 1] enter world for Player 0 (Nyx, Bellato) and Player 1 (Valkyrie, Bellato)
        let key0 = CalcCodeKey(&[1, 2, 3, 4]);
        let key1 = CalcCodeKey(&[5, 6, 7, 8]);
        assert_eq!(main.pc_TransIPKeyInform(sample_inform(101, "nyx", key0)), 0);
        assert_eq!(main.pc_TransIPKeyInform(sample_inform(102, "valk", key1)), 0);

        for (slot, serial, key) in [(0u16, 101u32, key0), (1u16, 102u32, key1)] {
            gate_ev_tx
                .send(ClientGateEvent::Packet {
                    slot,
                    peer_ipv4: [127, 0, 0, 1],
                    frame: _enter_world_request_zone {
                        dwAccountSerial: serial,
                        dwMasterKey: key,
                        bFullMode: true,
                        dwProtocolVer: 126_455,
                        szClientVerCheckKey: DEFAULT_CLIENT_VER_CHECK_KEY.to_string(),
                    }
                    .encode(),
                })
                .unwrap();
        }
        pump(&mut main);
        let _ = gate_cmd_rx.drain().count();

        // 2. Request empty lobby character list [1, 8] -> [1, 9], [1, 21], [13, 133]
        for slot in [0u16, 1u16] {
            gate_ev_tx
                .send(ClientGateEvent::Packet {
                    slot,
                    peer_ipv4: [127, 0, 0, 1],
                    frame: _reged_char_request_zone.encode(),
                })
                .unwrap();
        }
        pump(&mut main);
        let frames: Vec<_> = gate_cmd_rx.drain().collect();
        assert_eq!(frames.len(), 6); // 3 frames per client ([1,9], [1,21], [13,133])

        // 3. Invalid character name ("GM_Admin" for non-GM -> ret 47)
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _add_char_request_zone {
                    bySlotIndex: 0,
                    wszCharName: "GM_Admin".to_string(),
                    byRaceSexCode: 0,
                    szClassCode: "BWB0".to_string(),
                    dwBaseShape: 0x0001_0002,
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        if let ClientGateCommand::SendFrame { frame, .. } = gate_cmd_rx.try_recv().unwrap() {
            let res = _add_char_result_zone::decode(&frame.payload).unwrap();
            assert_eq!(res.byRetCode, lobby_and_spawn::RET_ERR_INVALID_CHAR_NAME);
        } else {
            panic!("expected _add_char_result_zone");
        }

        // 4. Create valid character "Nyx" on slot 0, verify duplicate name "nyx" on Player 1 returns 25, then create "Valkyrie"
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _add_char_request_zone {
                    bySlotIndex: 0,
                    wszCharName: "Nyx".to_string(),
                    byRaceSexCode: 0,
                    szClassCode: "BWB0".to_string(),
                    dwBaseShape: 0x0002_0003,
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        let _ = gate_cmd_rx.drain().count();

        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 1,
                peer_ipv4: [127, 0, 0, 1],
                frame: _add_char_request_zone {
                    bySlotIndex: 0,
                    wszCharName: "nyx".to_string(),
                    byRaceSexCode: 1,
                    szClassCode: "BRB0".to_string(),
                    dwBaseShape: 0x0001_0001,
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        if let ClientGateCommand::SendFrame { frame, .. } = gate_cmd_rx.try_recv().unwrap() {
            let res = _add_char_result_zone::decode(&frame.payload).unwrap();
            assert_eq!(res.byRetCode, DB_RET_DUPLICATE_NAME);
        } else {
            panic!("expected duplicate name 25");
        }

        // Create and delete a throwaway character on slot 2 for Player 0, then create "Valkyrie" on Player 1
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _add_char_request_zone {
                    bySlotIndex: 2,
                    wszCharName: "TempDel".to_string(),
                    byRaceSexCode: 0,
                    szClassCode: "BWB0".to_string(),
                    dwBaseShape: 0,
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        let _ = gate_cmd_rx.drain().count();

        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _del_char_request_zone { bySlotIndex: 2 }.encode(),
            })
            .unwrap();
        pump(&mut main);
        if let ClientGateCommand::SendFrame { frame, .. } = gate_cmd_rx.try_recv().unwrap() {
            let del = _del_char_result_zone::decode(&frame.payload).unwrap();
            assert_eq!(del.byRetCode, 0);
            assert_eq!(del.bySlotIndex, 2);
        }

        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 1,
                peer_ipv4: [127, 0, 0, 1],
                frame: _add_char_request_zone {
                    bySlotIndex: 0,
                    wszCharName: "Valkyrie".to_string(),
                    byRaceSexCode: 1,
                    szClassCode: "BRB0".to_string(),
                    dwBaseShape: 0x0001_0001,
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        let _ = gate_cmd_rx.drain().count();

        // Verify [1, 8] now lists 1 character ("Nyx")
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _reged_char_request_zone.encode(),
            })
            .unwrap();
        pump(&mut main);
        if let ClientGateCommand::SendFrame { frame, .. } = gate_cmd_rx.try_recv().unwrap() {
            let reg = _reged_char_result_zone::decode(&frame.payload).unwrap();
            assert_eq!(reg.byRetCode, 0);
            assert_eq!(reg.byCharNum, 1);
            assert_eq!(reg.RegedList[0].m_wszAvatorName, "Nyx");
        }
        let _ = gate_cmd_rx.drain().count();

        // 5. Test UILock PIN init [13, 127] -> S2S [1, 16] -> certify [13, 129]
        main.users[0].m_byUILock = 0;
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _uilock_init_request_clzo {
                    uszUILockPW: "1234".to_string(),
                    uszUILockPW_Confirm: "1234".to_string(),
                    byUILock_HintIndex: 1,
                    uszUILock_HintAnswer: "Novus".to_string(),
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        auth_ev_tx
            .send(AccountLineEvent::Inbound(AuthToZoneMsg::UILockInitResult {
                ret: 0,
                user_index: 0,
                uilock_pw: "1234".to_string(),
                hint_index: 1,
                hint_answer: "Novus".to_string(),
            }))
            .unwrap();
        pump(&mut main);
        assert_eq!(main.users[0].m_byUILock, 2);

        main.users[0].m_byUILock = 1;
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _uilock_user_certify_request_clzo {
                    szUILockPW: "1234".to_string(),
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        assert_eq!(main.users[0].m_byUILock, 2);
        let _ = gate_cmd_rx.drain().count();

        // 6. Select character [1, 14] -> [8, 5] + [1, 15], then execute full 10-packet download burst & spawn!
        for slot in [0u16, 1u16] {
            gate_ev_tx
                .send(ClientGateEvent::Packet {
                    slot,
                    peer_ipv4: [127, 0, 0, 1],
                    frame: _sel_char_request_zone { bySlotIndex: 0 }.encode(),
                })
                .unwrap();
        }
        pump(&mut main);
        let sel_cmds: Vec<_> = gate_cmd_rx.drain().collect();
        assert_eq!(sel_cmds.len(), 4); // [8,5] + [1,15] per player
        if let ClientGateCommand::SendFrame { frame, .. } = &sel_cmds[1] {
            let sel_res = _sel_char_result_zone::decode(&frame.payload).unwrap();
            assert_eq!(sel_res.byRetCode, 0);
        }

        // Send all 9 download burst opcodes + [3, 1] NewPosStart for Player 0, then Player 1
        for (t0, t1, body) in [
            (3, 3, vec![]),
            (3, 5, vec![]),
            (3, 7, vec![]),
            (3, 9, vec![]),
            (3, 11, vec![]),
            (3, 13, vec![]),
            (3, 54, vec![]),
            (3, 46, vec![]),
            (3, 49, vec![0]),
            (3, 1, _new_pos_start_request_clzo { byMapInMode: 0 }.encode().payload.to_vec()),
        ] {
            gate_ev_tx
                .send(ClientGateEvent::Packet {
                    slot: 0,
                    peer_ipv4: [127, 0, 0, 1],
                    frame: RfFrame::new(t0, t1, body),
                })
                .unwrap();
        }
        pump(&mut main);
        assert_eq!(main.players[0].m_dwDownloadMask, 0x1FF);
        assert!(main.players[0].m_bMapIn);
        assert_eq!(main.maps[0].occupied_sector_count(), 1);

        let mut p0_burst: Vec<_> = gate_cmd_rx.drain().collect();
        // On a busy computer a second passes, and with it comes one more council list.
        p0_burst.truncate(33);
        // 9 requests produce 10 frames ([3,11] emits [3,12]+[3,57]), plus [3,1] emits
        // the trade rates [12,14] and [12,15], the player's own [4,25], and [3,2] (no [29,2] for
        // free/zero-date accounts), the ore amount [14, 68] and [14, 69], the PvP order view
        // [13, 124], the council [13, 101], the record of the race leader [13, 123], two greetings
        // [2, 11], the money of the cash shop [59, 17], the region [8, 6], the potion delays [3, 60],
        // the play time [13, 143], the ship [33, 1], the action points [11, 37], the state of the sales [57, 7] and the auction data [30, 25], [30, 26] and [30, 39]
        let kinds: Vec<_> = p0_burst.iter().filter_map(|c| c.frame_for_slot(0)).map(|f| (f.type0, f.type1)).collect();
        assert_eq!(p0_burst.len(), 33, "{kinds:?}");
        let rate = p0_burst[30].frame_for_slot(0).unwrap();
        assert_eq!((rate.type0, rate.type1, rate.payload.len()), (12, 15, 21), "{kinds:?}");
        // The client shows `price * (1 - tax)` in the NPC Sell tab: 100% would show 0.
        assert_eq!(rate.payload[5..9], 0.10f32.to_le_bytes());
        // The client enables the Booster skill icon only from its own [4,25].
        assert!(p0_burst[31]
            .frame_for_slot(0)
            .is_some_and(|f| (f.type0, f.type1) == (4, 25)));
        if let ClientGateCommand::SendFrame { frame, .. } = &p0_burst[0] {
            let base = _base_download_result_zocl::decode(&frame.payload).unwrap();
            assert_eq!(base.wZoneIndex, 0);
            assert_eq!(base.dwHP, base.dwMaxHP);
        }
        if let ClientGateCommand::SendFrame { frame, .. } = &p0_burst[32] {
            let start = _new_pos_start_result_zocl::decode(&frame.payload).unwrap();
            assert_eq!(start.byMapInMode, 0);
        }

        // Now spawn Player 1 at the same HQ sector -> Player 0 receives [3, 36] NewViewOther, Player 1 receives [4, 9] FixPosition!
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 1,
                peer_ipv4: [127, 0, 0, 1],
                frame: _new_pos_start_request_clzo { byMapInMode: 0 }.encode(),
            })
            .unwrap();
        pump(&mut main);
        let aoi_cmds: Vec<_> = gate_cmd_rx.drain().collect();
        assert!(aoi_cmds
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 36))));
        assert!(aoi_cmds.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { slot: 1, frame }
                if (frame.type0, frame.type1) == (4, 9)
                && _player_fixpositon_zocl::decode(&frame.payload).unwrap().wIndex == 0
        )));

        // 7. Player 1 queries Player 0's full appearance [3, 30] -> [3, 31] ("Nyx")
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 1,
                peer_ipv4: [127, 0, 0, 1],
                frame: _other_shape_request_clzo {
                    wIndex: 0,
                    byReqType: _other_shape_request_clzo::SHAPE_ALL,
                    byCashChangeStateFlag: 0,
                }
                .encode(),
            })
            .unwrap();
        pump(&mut main);
        if let ClientGateCommand::SendFrame { slot: 1, frame } = gate_cmd_rx.try_recv().unwrap() {
            let shape = _other_shape_all_zocl::decode(&frame.payload).unwrap();
            assert_eq!(shape.wszName, "Nyx");
        } else {
            panic!("expected _other_shape_all_zocl");
        }

        // 8. Player 0 returns to lobby [1, 6] -> Player 1 receives [3, 22] Destroy, Player 0 receives [1, 7] MoveOutResult!
        gate_ev_tx
            .send(ClientGateEvent::Packet {
                slot: 0,
                peer_ipv4: [127, 0, 0, 1],
                frame: _moveout_user_request_zone { byNextZoneType: 0 }.encode(),
            })
            .unwrap();
        pump(&mut main);
        let lobby_cmds: Vec<_> = gate_cmd_rx.drain().collect();
        assert!(lobby_cmds
            .iter()
            .any(|c| c.frame_for_slot(1).is_some_and(|f| (f.type0, f.type1) == (3, 22))));
        assert!(lobby_cmds.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { slot: 0, frame }
                if (frame.type0, frame.type1) == (1, 7)
                && _moveout_user_result_zone::decode(&frame.payload).unwrap().byRetCode == 0
        )));
        let _ = auth_out_rx.drain().count();
    }

    #[test]
    fn m3_single_race_lock_movement_aoi_diff_portal_chat_backdoor_immunity_and_gm_commands() {
        use zs_data::{_dummy_position, _portal_fld};
        use zs_protocol::chat_wire::{
            _chat_circle_request_clzo, _chat_far_request_clzo, _chat_message_receipt_udp,
            _trans_gm_msg_inform_zocl,
        };
        use zs_protocol::move_wire::{
            _move_error_result_zocl, _move_potal_request_clzo, _move_potal_result_zocl,
            _move_request_clzo, _player_move_zocl, _player_stop_clzo, _real_movpos_request_clzo,
        };
        use zs_world::PortalDummyEntry;

        let mut maps = synthetic_hq_maps();
        maps[0].m_pMapSet.m_nRadius = 1; // tight 1-sector radius so 300-unit walk triggers AOI diff!
        maps[0].m_pPortal.push(PortalDummyEntry {
            record: _portal_fld {
                m_dwIndex: 0,
                m_strCode: "PB0".to_string(),
                m_strLinkMapCode: "HQ_1".to_string(),
                m_strLinkPortalCode: "PC0".to_string(),
                m_strUseRace: "111".to_string(),
                m_nNeedChrLevel: -1,
                m_nUpLevelLim: -1,
                ..Default::default()
            },
            dummy: Some(_dummy_position {
                m_fCenterPos: [50.0, 0.0, 50.0],
                m_fMin: [50.0, 0.0, 50.0],
                m_fMax: [50.0, 0.0, 50.0],
                ..Default::default()
            }),
        });
        maps[1].m_pPortal.push(PortalDummyEntry {
            record: _portal_fld {
                m_dwIndex: 0,
                m_strCode: "PC0".to_string(),
                m_strLinkMapCode: "HQ_0".to_string(),
                m_strLinkPortalCode: "PB0".to_string(),
                m_strUseRace: "111".to_string(),
                m_nNeedChrLevel: -1,
                m_nUpLevelLim: -1,
                ..Default::default()
            },
            dummy: Some(_dummy_position {
                m_fCenterPos: [120.0, 0.0, -80.0],
                m_fMin: [120.0, 0.0, -80.0],
                m_fMax: [120.0, 0.0, -80.0],
                ..Default::default()
            }),
        });

        let mut main = CMainThread::new(SimConfig::default(), maps);
        // Test 1: Single-race-per-account lock in lobby
        main.users[0].m_bActive = true;
        main.users[0].m_bRegedLoaded = true;
        main.users[0].m_RegedList[0].m_bySlotIndex = 0;
        main.users[0].m_RegedList[0].m_byRaceSexCode = 0; // Bellato
        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();
        main.ClientLineAnalysis(
            0,
            [127, 0, 0, 1],
            &_add_char_request_zone {
                bySlotIndex: 1,
                wszCharName: "CrossRace".to_string(),
                byRaceSexCode: 2, // Cora -> MUST reject!
                szClassCode: "CWB0".to_string(),
                dwBaseShape: 0,
            }
            .encode(),
            &mut gate_out,
            &mut auth_out,
            &mut dqs_out,
        );
        assert!(dqs_out.is_empty());
        assert_eq!(
            _add_char_result_zone::decode(&gate_out[0].frame_for_slot(0).unwrap().payload)
                .unwrap()
                .byRetCode,
            lobby_and_spawn::RET_ERR_SLOT_STATE
        );
        gate_out.clear();

        // Spawn Player 0 (Bellato, slot 0), Player 1 (Bellato, slot 1), and Player 2 (Cora, slot 2) on map 0 at (0,0,0)
        for (slot, name, race_sex) in [(0u16, "Nyx", 0u8), (1u16, "PeerB", 1u8), (2u16, "AlienC", 2u8)] {
            let s = usize::from(slot);
            main.users[s].m_bActive = true;
            main.players[s].m_bLoad = true;
            main.players[s].m_bLive = true;
            main.players[s].m_dwAvatorSerial = 100 + u32::from(slot);
            main.players[s].m_wszAvatorName = name.to_string();
            main.players[s].m_byRaceCode = race_sex;
            main.players[s].m_szClassCode = if race_sex < 2 { "BWB0" } else { "CWB0" }.to_string();
            main.players[s].m_wMapIndex = 0;
            main.players[s].m_fCurPos = [0.0, 0.0, 0.0];
            main.pc_NewPosStart(slot, &[0], &mut gate_out);
        }
        gate_out.clear();

        // Test 2: Encrypted movement [4,1] -> CircleReport [4,4], rubberband (>100 units -> [4,3] err 11), AOI sector diff, Stop [4,19]
        let plus = main.players[0].m_byPlusKey;
        let xor = main.players[0].m_wXorKey;
        let mv1 = _move_request_clzo {
            byMoveType: 1,
            fCur: [80.0, 0.0, 0.0],
            dwSerial: 1,
            zTar: [350, 0],
            byDirect: 1,
        }
        .encode_encrypted(plus, xor);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &mv1, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out.iter().any(|c| matches!(c, ClientGateCommand::CircleReport { .. })));
        let f_mv = gate_out.iter().find_map(|c| c.frame_for_slot(1)).unwrap();
        assert_eq!(_player_move_zocl::decode(&f_mv.payload).unwrap().dwSerial, 100);
        gate_out.clear();

        // Walk 180 units in [4,2] RealMove (crosses 2 sectors > m_nRadius=1 -> streams [3,22] AOI exit to Player 1!)
        let rm2 = _real_movpos_request_clzo {
            dwSerial: 2,
            fCur: [260.0, 0.0, 0.0],
        }
        .encode_encrypted(plus, xor);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &rm2, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(1).is_some_and(|f| (f.type0, f.type1) == (3, 22))));
        gate_out.clear();

        // Walk back into AOI via [4,19] Stop -> streams [4,9] FixPosition re-entry + [4,20] Stop!
        let st3 = _player_stop_clzo {
            dwSerial: 3,
            fCur: [80.0, 0.0, 0.0],
        }
        .encode_encrypted(plus, xor);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &st3, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(1).is_some_and(|f| (f.type0, f.type1) == (4, 9))));
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(1).is_some_and(|f| (f.type0, f.type1) == (4, 20))));
        gate_out.clear();

        // Rubberband hack (> 100 units on NextPoint for non-GM -> [4, 3] err 11)
        let hack_mv = _move_request_clzo {
            byMoveType: 1,
            fCur: [500.0, 0.0, 0.0],
            dwSerial: 4,
            zTar: [600, 0],
            byDirect: 1,
        }
        .encode_encrypted(plus, xor);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &hack_mv, &mut gate_out, &mut auth_out, &mut dqs_out);
        let err_f = gate_out[0].frame_for_slot(0).unwrap();
        assert_eq!(
            _move_error_result_zocl::decode(&err_f.payload).unwrap().byErrCode,
            movement::MOVE_ERR_RUBBERBAND_DIST
        );
        gate_out.clear();

        // Test 3: Circle chat [2, 2] same-race readable vs alien-race filtered + CCR whisper crash backdoor immunity!
        let chat_req = _chat_circle_request_clzo {
            wszChatData: "Hello Bellato".to_string(),
        }
        .encode_with_sub(2);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &chat_req, &mut gate_out, &mut auth_out, &mut dqs_out);
        let msg_peer_b = _chat_message_receipt_udp::decode(
            &gate_out.iter().find_map(|c| c.frame_for_slot(1)).unwrap().payload,
        )
        .unwrap();
        assert!(!msg_peer_b.bFiltering);
        assert_eq!(msg_peer_b.wszChatData, "Hello Bellato");
        let msg_alien_c = _chat_message_receipt_udp::decode(
            &gate_out.iter().find_map(|c| c.frame_for_slot(2)).unwrap().payload,
        )
        .unwrap();
        assert!(msg_alien_c.bFiltering);
        assert!(msg_alien_c.wszChatData.is_empty());
        gate_out.clear();

        // Whisper CCR crash backdoor string "ccrvmfhrmfoatkfkaemf" -> MUST NOT crash!
        let backdoor = _chat_far_request_clzo {
            wszName: "PeerB".to_string(),
            wszChatData: "ccrvmfhrmfoatkfkaemf".to_string(),
        }
        .encode(3);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &backdoor, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(!gate_out.is_empty());
        gate_out.clear();

        // Test 4: GM Cheat Commands (%lv 55, %dalant 75000, %notice) & Portal Teleport [8, 1] -> [8, 2]
        let non_gm_lv = _chat_circle_request_clzo {
            wszChatData: "lv 55".to_string(),
        }
        .encode_with_sub(7);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &non_gm_lv, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(_chat_message_receipt_udp::decode(&gate_out[0].frame_for_slot(0).unwrap().payload)
            .unwrap()
            .wszChatData
            .contains("ERROR (authority)"));
        gate_out.clear();

        main.users[0].m_byUserDgr = 2; // Promote to GM
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &non_gm_lv, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(main.players[0].m_byLevel, 55);
        gate_out.clear();

        let gm_dalant = _chat_circle_request_clzo {
            wszChatData: "dalant 75000".to_string(),
        }
        .encode_with_sub(7);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &gm_dalant, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(main.players[0].m_dwDalant, 75_000);
        gate_out.clear();

        let gm_notice = _chat_circle_request_clzo {
            wszChatData: "%notice Server Event Live".to_string(),
        }
        .encode_with_sub(2);
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &gm_notice, &mut gate_out, &mut auth_out, &mut dqs_out);
        let nf = gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(2))
            .find(|f| (f.type0, f.type1) == (2, 14))
            .unwrap();
        assert_eq!(
            _trans_gm_msg_inform_zocl::decode(&nf.payload).unwrap().wszChatData,
            "Server Event Live"
        );
        gate_out.clear();

        // Portal [8, 1] from HQ_0 -> HQ_1 (target pos 120.0, 0.0, -80.0)
        let pot_req = _move_potal_request_clzo {
            byPotalIndex: 0,
            wConsumeItemSerial: [u16::MAX; 3],
        }
        .encode();
        main.ClientLineAnalysis(0, [127, 0, 0, 1], &pot_req, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(main.players[0].m_wMapIndex, 1);
        assert_eq!(main.players[0].m_fCurPos, [120.0, 0.0, -80.0]);
        let pot_res = gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .find(|f| (f.type0, f.type1) == (8, 2))
            .unwrap();
        assert_eq!(_move_potal_result_zocl::decode(&pot_res.payload).unwrap().byRet, 0);
    }

    #[test]
    fn fresh_player_with_require_uilock_false_gets_inform_type_zero_and_gm_skips_inform() {
        let cfg = SimConfig {
            require_uilock: false,
            ..Default::default()
        };
        let mut main = CMainThread::new(cfg, synthetic_hq_maps());
        let store = InMemoryCharacterStore::new();

        let (_auth_ev_tx, auth_ev_rx) = flume::unbounded();
        let (auth_out_tx, _auth_out_rx) = flume::unbounded();
        let (gate_ev_tx, gate_ev_rx) = flume::unbounded();
        let (gate_cmd_tx, gate_cmd_rx) = flume::unbounded();
        let (dqs_done_tx, dqs_done_rx) = flume::unbounded();
        let (dqs_req_tx, dqs_req_rx) = flume::unbounded();

        let pump = |m: &mut CMainThread| {
            m.OnRun(
                &auth_ev_rx,
                &auth_out_tx,
                &gate_ev_rx,
                &gate_cmd_tx,
                &dqs_done_rx,
                &dqs_req_tx,
            );
            while let Ok(req) = dqs_req_rx.try_recv() {
                let _ = dqs_done_tx.send(store.handle_request(req));
            }
            m.OnRun(
                &auth_ev_rx,
                &auth_out_tx,
                &gate_ev_rx,
                &gate_cmd_tx,
                &dqs_done_rx,
                &dqs_req_tx,
            );
        };

        // Case 1: Fresh non-GM (`playtestb`), empty uilock_pw -> server promotes m_byUILock = 2,
        // but wire [13, 133] MUST carry byInformType = 0 so stock client does not prompt existing PW.
        let key0 = CalcCodeKey(&[11, 22, 33, 44]);
        let mut fresh_player = sample_inform(1, "playtestb", key0);
        fresh_player.byUserDgr = 0;
        fresh_player.byUILock = 0;
        fresh_player.szUILock_pw.clear();
        assert_eq!(main.pc_TransIPKeyInform(fresh_player), 0);

        // Case 2: Existing-PIN non-GM -> wire [13, 133] MUST carry byInformType = 1.
        let key1 = CalcCodeKey(&[22, 33, 44, 55]);
        let mut locked_player = sample_inform(2, "locked_user", key1);
        locked_player.byUserDgr = 0;
        locked_player.byUILock = 1;
        locked_player.szUILock_pw = "1234".to_string();
        assert_eq!(main.pc_TransIPKeyInform(locked_player), 0);

        // Case 3: GM (byUserDgr = 4) -> must NOT receive [13, 133] at all.
        let key2 = CalcCodeKey(&[33, 44, 55, 66]);
        let mut gm_user = sample_inform(3, "gm_nyx", key2);
        gm_user.byUserDgr = 4;
        gm_user.byUILock = 0;
        gm_user.szUILock_pw.clear();
        assert_eq!(main.pc_TransIPKeyInform(gm_user), 0);

        for (slot, serial, key) in [(0u16, 1u32, key0), (1u16, 2u32, key1), (2u16, 3u32, key2)] {
            gate_ev_tx
                .send(ClientGateEvent::Packet {
                    slot,
                    peer_ipv4: [127, 0, 0, 1],
                    frame: _enter_world_request_zone {
                        dwAccountSerial: serial,
                        dwMasterKey: key,
                        bFullMode: true,
                        dwProtocolVer: 100_644,
                        szClientVerCheckKey: DEFAULT_CLIENT_VER_CHECK_KEY.to_string(),
                    }
                    .encode(),
                })
                .unwrap();
        }
        pump(&mut main);
        let _ = gate_cmd_rx.drain().count();

        assert_eq!(main.users[0].m_byUILock, 2);

        for slot in [0u16, 1u16, 2u16] {
            gate_ev_tx
                .send(ClientGateEvent::Packet {
                    slot,
                    peer_ipv4: [127, 0, 0, 1],
                    frame: _reged_char_request_zone.encode(),
                })
                .unwrap();
        }
        pump(&mut main);
        let cmds: Vec<_> = gate_cmd_rx.drain().collect();

        let inform0 = cmds
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .find(|f| (f.type0, f.type1) == (13, 133))
            .expect("fresh non-GM must receive [13, 133]");
        assert_eq!(inform0.payload[0], 0, "fresh empty-PW player must get byInformType=0");

        let inform1 = cmds
            .iter()
            .filter_map(|c| c.frame_for_slot(1))
            .find(|f| (f.type0, f.type1) == (13, 133))
            .expect("existing-PIN non-GM must receive [13, 133]");
        assert_eq!(inform1.payload[0], 1, "existing-PIN player must get byInformType=1");

        let inform2 = cmds
            .iter()
            .filter_map(|c| c.frame_for_slot(2))
            .find(|f| (f.type0, f.type1) == (13, 133));
        assert!(inform2.is_none(), "GM account must not receive [13, 133]");
    }
}
