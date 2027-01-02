//! Path C `ProtocolAdapter` trait, `AoP415Adapter` live session state machine,
//! `CleanRoomRustAdapter` future server seam, and off-thread non-blocking `NetworkWorker`.
//!
//! Architecture invariants:
//! - Zero main-thread socket blocking: all TCP connect/read/write + AES-192-CBC framing run
//!   on a dedicated background worker thread communicating via bounded `mpsc` channels.
//! - Anti-SpeedHack safety floor (`sub_896D10` / `ZS sub_896800`): incoming `[102, 2]` challenges
//!   are queued and answered strictly after `>= 5050 ms` (above native `> 5000 ms` threshold;
//!   `< 4500 ms` causes immediate server kick `SH: XX`).
//! - NetLib idle keepalive (`sub_8957C0`): transmits `[101, 1]` after `2500 ms` of outbound silence.

use std::collections::VecDeque;
use std::io::{ErrorKind, Read, Write};
use std::net::{Ipv4Addr, SocketAddr, SocketAddrV4, TcpStream};
use std::sync::mpsc::{self, Receiver, Sender, SyncSender, TrySendError};
use std::sync::{Arc, Mutex};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use serde::{Deserialize, Serialize};

use crate::actors::{decode_actor_appeared, decode_actor_gone, ActorAppeared, ActorGone};
use crate::default_set::DefaultSetHandoff;
use crate::netlog::{NetLog, PacketTrace};
use crate::frame::{
    encode_encrypted_frame, encode_plain_frame, FrameStreamDecoder, LoginCryptKey, WireMessage,
};
use crate::packets::{
    build_add_bag_request, build_animus_command_request, build_animus_recall_request,
    build_animus_return_request, build_animus_target_request, build_atmosphere_sync_request,
    build_atrade_buy_item_request, build_atrade_clear_item_request, build_atrade_reg_item_request,
    build_atrade_search_list_request, build_atrade_tax_rate_request, build_attack_force_request,
    build_attack_gen_request, build_attack_skill_request, build_away_party_invite_request,
    build_back_tower_request, build_back_trap_request, build_block_flag_report,
    build_buddy_add_answer_request, build_buddy_add_request, build_buddy_del_request,
    build_buddy_download_request, build_buy_store_request, build_cast_vote_request,
    build_chat_guild_request, build_chat_text_request, build_chat_whisper_request,
    build_combine_item_request, build_create_char_request, build_darkhole_enter_request,
    build_darkhole_exit_request, build_darkhole_open_request,
    build_darkhole_reenter_answer_request, build_decide_recall_request, build_delete_char_request,
    build_dtrade_add_request, build_dtrade_answer_request, build_dtrade_ask_request,
    build_dtrade_bet_request, build_dtrade_cancel_request, build_dtrade_del_request,
    build_dtrade_lock_request, build_dtrade_ok_request, build_effect_cancel_request,
    build_enter_return_gate_request, build_enter_world_request, build_embellish_request, build_equip_part_request,
    build_exchange_dalant_for_gold_request, build_exchange_gold_for_dalant_request,
    build_exit_world_request, build_field_download_burst, build_force_buff_request,
    build_gesture_request, build_guild_battle_goal_request,
    build_guild_battle_gravity_stone_request, build_guild_battle_suggest_request,
    build_guild_download_request, build_guild_establish_request, build_guild_join_accept_request,
    build_guild_join_apply_request, build_guild_leave_request, build_guild_list_request,
    build_guild_push_money_request, build_init_class_cost_request, build_init_class_request,
    build_itembox_take_request, build_login_account_request, build_login_crypt_key_request,
    build_make_tower_request, build_make_trap_request, build_mine_cancel_request,
    build_mine_start_request, build_move_lobby_request, build_move_portal_request,
    build_move_request, build_move_to_own_stone_map_request, build_off_part_request,
    build_ore_cutting_request, build_ore_into_bag_request, build_party_disjoint_request,
    build_party_invite_answer_request, build_party_invite_request, build_party_kick_request,
    build_party_leave_request, build_party_lock_request, build_party_loot_share_request,
    build_party_succession_request, build_patriarch_punishment_request,
    build_patriarch_tax_change_request, build_patriarch_vote_request, build_player_stop_request,
    build_post_list_request, build_post_send_request, build_post_serial_request,
    build_propose_vote_request, build_quest_giveup_request, build_quest_npc_accept_request,
    build_quest_npc_dialog_request, build_quest_select_reward_request,
    build_quest_select_waited_request, build_real_movpos_request, build_recall_teleport_request,
    build_reged_char_request, build_res_division_request, build_res_separation_request,
    build_revival_request, build_select_char_request, build_select_class_request,
    build_select_world_request, build_sell_store_request, build_siege_release_request,
    build_guild_battle_join_request, build_siege_transform_request, build_skill_buff_request, build_speed_challenge_response,
    build_storage_inven_change_request, build_store_list_request, build_throw_storage_request,
    build_trunk_download_request, build_trunk_est_request, build_trunk_io_money_request,
    build_trunk_io_move_request, build_unit_delivery_request, build_unit_frame_buy_request,
    build_unit_leave_request, build_unit_repair_request, build_unit_sell_request,
    build_upgrade_item_request, build_use_potion_request, build_window_info_request,
    build_world_list_request, decode_alter_exp, decode_alter_hp, decode_alter_money,
    decode_assist_delete, decode_assist_insert, decode_atmosphere_snapshot, decode_attack_error,
    decode_auction_result, decode_auction_search_list, decode_base_download_result,
    decode_buy_store_failure, decode_buy_store_success, decode_chat_receipt,
    decode_chip_war_phase_sync, decode_combat_attack_result, decode_create_char_result,
    decode_delete_char_result, decode_enter_world_result, decode_gesture_event,
    decode_guild_battle_score, decode_inven_download_result, decode_itembox_create,
    decode_itembox_destroy, decode_itembox_take_add_result, decode_itembox_take_new_result,
    decode_level_up, decode_login_account_result, decode_login_crypt_key_inform,
    decode_max_hfsp, decode_move_error_result, decode_move_lobby_result,
    decode_move_portal_result, decode_player_destroy,
    decode_player_die, decode_player_revival, decode_post_content, decode_post_list,
    decode_post_result, decode_reged_char_result, decode_remote_actor_motion,
    decode_select_char_result, decode_select_class_result, decode_select_world_result,
    decode_sell_store_result, decode_server_capabilities, decode_speed_challenge,
    decode_trunk_download, decode_vitals_recover, decode_weather_state_sync,
    decode_world_list_result, decode_world_time_sync, msg_type, AssistBuffEvent,
    AtmosphereSnapshot, AuctionQuery, AuctionResult, AuctionSearchResult, BaseDownloadInfo,
    CharacterLobbySlot, ChatReceiptInfo, ChipWarPhaseSync, ClassSelectedInfo,
    CombatAttackResult, CombineItemResult, GestureEvent, GuildBattleScoreEvent,
    GuildEvent, InventoryDownloadResult, ItemBoxAppeared, ItemBoxPickupResult, ItemOpResult,
    MapPortalMoveResult, MaxVitalsInfo, MoneyUpdatedInfo, PartyMemberState, PlayerDied,
    PlayerGone, PlayerLevelUp, PlayerRevived, PostContentResult, PostListEntry, PostResult,
    QuestEvent, RemoteActorMotion, ServerCapabilities, StoreBuyResult, StoreSellResult,
    TrunkDownloadResult, TrunkEstResult, TrunkIoResult, TrunkMoneyResult, WeatherStateSync,
    WireMode, WorldServerEntry, WorldSpecialEvent, WorldTimeSync, NATIVE_VER_CHECK_KEY,
    ZONE_PROTOCOL_VER_DEFAULT,
};
use crate::vc_aes::VcAes;

/// Safe response delay for `[102, 2]` -> `[102, 3]` (`sub_896D10` waits `> 5000 ms`).
pub const SPEED_CHALLENGE_SAFE_DELAY_MS: u64 = 5_050;
/// Idle outbound keepalive cadence (`sub_8957C0` waits `> 2500 ms`).
pub const IDLE_KEEPALIVE_INTERVAL_MS: u64 = 2_500;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum SessionPhase {
    Disconnected,
    LoginConnecting,
    LoginAuthenticating,
    WorldListReady,
    WorldSelecting,
    ZoneConnecting,
    ZoneEnterWorldSent,
    ZoneLobbyReady,
    ZoneCharacterSelecting,
    ZoneFieldDownloading,
    InWorldActive,
    Error,
}

impl SessionPhase {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Disconnected => "disconnected",
            Self::LoginConnecting => "login_connecting",
            Self::LoginAuthenticating => "login_authenticating",
            Self::WorldListReady => "world_list_ready",
            Self::WorldSelecting => "world_selecting",
            Self::ZoneConnecting => "zone_connecting",
            Self::ZoneEnterWorldSent => "zone_enter_world_sent",
            Self::ZoneLobbyReady => "zone_lobby_ready",
            Self::ZoneCharacterSelecting => "zone_character_selecting",
            Self::ZoneFieldDownloading => "zone_field_downloading",
            Self::InWorldActive => "in_world_active",
            Self::Error => "error",
        }
    }
}

/// High-level client commands sent from Godot main thread -> off-thread `ProtocolAdapter`.
#[derive(Debug, Clone)]
pub enum ClientCommand {
    RequestPlayerShape { net_index: u16, req_type: u8 },
    ConnectLogin {
        host: Ipv4Addr,
        port: u16,
        username: String,
        password: String,
    },
    SelectWorld {
        world_index: u16,
    },
    ConnectZoneHandoff {
        handoff: DefaultSetHandoff,
        protocol_ver: u32,
    },
    CreateCharacter {
        slot_index: u8,
        char_name: String,
        race_sex_code: u8,
        class_code: String,
        base_shape: u32,
    },
    DeleteCharacter {
        slot_index: u8,
    },
    SelectCharacter {
        slot_index: u8,
    },
    ReturnToLobby,
    /// `[3, 1]` with 1: the map is loaded.
    MapReady,
    LogoutWorld,
    SendMove {
        move_type: u8,
        cur: [f32; 3],
        tar_xz: [i16; 2],
        direct: u8,
        add_speed: f32,
    },
    SendRealMove {
        cur: [f32; 3],
    },
    SendStop {
        cur: [f32; 3],
    },
    SendAttackGen {
        dst_id: u8,
        dst_index: u16,
        att_part: u8,
        bullet_serial: u16,
    },
    SendAttackSkill {
        dst_id: u8,
        dst_index: u16,
        effect_code: u8,
        skill_index: u16,
        area_xz: [i16; 2],
    },
    SendAttackForce {
        dst_id: u8,
        dst_index: u16,
        force_serial: u16,
        area_xz: [i16; 2],
    },
    CastForceBuff {
        force_serial: u16,
        dst_id: u8,
        dst_index: u16,
        dst_serial: u32,
    },
    CastSkillBuff {
        skill_index: u16,
        dst_id: u8,
        dst_index: u16,
        dst_serial: u32,
    },
    CastClassSkill {
        skill_index: u16,
        dst_id: u8,
        dst_index: u16,
        dst_serial: u32,
    },
    CancelBuff {
        cont_type: u8,
        effect_code: u16,
    },
    RevivePlayer,
    PickupItemBox {
        box_index: u16,
        add_serial: u16,
    },
    SelectClass {
        class_index: u16,
        reward_item: u8,
    },
    InitClass,
    RequestInitClassCost,
    EquipItem {
        storage_code: u8,
        item_serial: u16,
    },
    /// `[7, 11]`; `change_serial` `0xFFFF` replaces nothing.
    EmbellishItem {
        item_serial: u16,
        change_serial: u16,
    },
    UnequipItem {
        storage_code: u8,
        item_serial: u16,
    },
    DropItem {
        storage_code: u8,
        item_serial: u16,
        amount: u8,
    },
    UsePotion {
        dst_id: u8,
        dst_index: u16,
        dst_serial: u32,
        storage_code: u8,
        item_serial: u16,
    },
    UpgradeItem {
        upg_storage: u8,
        upg_serial: u16,
        talik_serial: u16,
        tool_serial: u16,
        jewel_serials: Vec<u16>,
    },
    CombineItems {
        manual_index: u16,
        overlap_serial: u16,
        materials: Vec<(u8, u16, u8)>,
    },
    AddBag {
        bag_item_serial: u16,
    },
    SplitStack {
        start_serial: u16,
        amount: u8,
    },
    MergeStack {
        start_serial: u16,
        tar_serial: u16,
        amount: u8,
    },
    StoreList,
    StoreBuy {
        store_index: u32,
        good_serial: u32,
        amount: u8,
    },
    StoreSell {
        store_index: u32,
        storage_code: u8,
        item_serial: u16,
        amount: u8,
    },
    ExchangeDalantForGold {
        dalant: u32,
    },
    ExchangeGoldForDalant {
        gold: u32,
    },
    TrunkEstablish {
        password: String,
        hint_index: u8,
        hint_answer: String,
    },
    TrunkDownload {
        password: String,
    },
    TrunkMoveItem {
        src_storage: u8,
        dst_storage: u8,
        item_serial: u16,
        client_slot: u8,
    },
    TrunkMoney {
        case: u8,
        dalant: u32,
        gold: u32,
    },
    DTradeAsk {
        dst_index: u16,
    },
    DTradeAnswer {
        asker_index: u16,
        asker_serial: u32,
    },
    DTradeCancel,
    DTradeLock,
    DTradeAdd {
        slot_index: u8,
        storage_code: u8,
        item_serial: u32,
        amount: u8,
    },
    DTradeDel {
        slot_index: u8,
    },
    DTradeBet {
        money_unit: u8,
        amount: u32,
    },
    DTradeOk,
    AuctionRegister {
        store_index: u8,
        item_serial: u16,
        amount: u8,
        table_code: u8,
        item_index: u16,
        price: u32,
    },
    AuctionCancel {
        store_index: u8,
        item_serial: u16,
        regist_serial: u32,
    },
    AuctionBuy {
        regist_serial: u32,
        expected_price: u32,
    },
    AuctionSearch {
        query: AuctionQuery,
        page: u8,
    },
    AuctionTaxRate,
    PostSend {
        recv_name: String,
        title: String,
        content: String,
        item_serial: u16,
        item_amount: u8,
        gold: u32,
    },
    PostList,
    PostRead {
        post_serial: u32,
    },
    PostClaim {
        post_serial: u32,
    },
    PostDelete {
        post_serial: u32,
    },
    SendChat {
        channel_sub_type: u8,
        text: String,
    },
    SendWhisper {
        target_name: String,
        text: String,
    },
    SendGuildChat {
        dst_serial: u32,
        text: String,
    },
    SendPartyInvite {
        dst_index: u16,
    },
    SendPartyInviteAnswer {
        boss_index: u16,
        boss_serial: u32,
    },
    SendPartyLeave,
    SendPartyKick {
        target_serial: u32,
    },
    SendPartyDisjoint,
    SendPartySuccession {
        successor_serial: u32,
    },
    SendPartyLock {
        locked: bool,
    },
    SendPartyLootShare {
        mode: u8,
    },
    /// A party request built by `crate::party`.
    PartyRequest {
        sub_type: u8,
        payload: Vec<u8>,
    },
    SendAwayPartyInvite {
        char_name: String,
    },
    GuildEstablish {
        guild_name: String,
    },
    GuildDownload,
    GuildJoinApply {
        guild_name: String,
    },
    GuildJoinAccept {
        applier_serial: u32,
        accept: bool,
    },
    GuildLeave,
    GuildPushMoney {
        gold: u32,
        dalant: u32,
    },
    GuildBattleSuggest {
        dest_guild_serial: u32,
        start_hour: u32,
        number: u32,
        map_index: u32,
    },
    GuildBattleJoin,
    GuildBattleTakeGravityStone {
        portal_inx: i32,
    },
    GuildBattleGetGravityStone {
        portal_inx: i32,
    },
    GuildBattleGoal {
        portal_index: i32,
    },
    GuildList {
        page: u8,
    },
    /// A request of one file in `systems/`.
    System {
        name: String,
        data: serde_json::Value,
    },
    BuddyDownload,
    BuddyAdd {
        dst_index: u16,
        dst_serial: u32,
        dst_name: String,
    },
    BuddyAddAnswer {
        asker_index: u16,
        asker_serial: u32,
        accept: bool,
    },
    BuddyDel {
        buddy_serial: u32,
    },
    QuestSelectWaited {
        select_index: u8,
    },
    QuestSelectReward {
        quest_slot: u8,
        reward_item_slot: u8,
        link_quest_index: u8,
    },
    QuestNpcDialog {
        store_index: u32,
    },
    QuestNpcAccept {
        store_index: u32,
        quest_index: u32,
    },
    QuestGiveUp {
        quest_slot: u8,
    },
    SendGesture {
        gesture_type: u8,
    },
    SetBlockFlag {
        sub_type: u8,
        block: bool,
    },
    SaveWindowInfo {
        words: [u32; 14],
    },
    // Milestone S5: Animus, MAU, Tower, Trap, Mining, ChipWar, Patriarch, Vote, DarkHole, Siege
    AnimusRecall {
        item_serial: u32,
        client_hp: u16,
        client_fp: u16,
    },
    AnimusReturn,
    AnimusCommand {
        command_code: u8,
    },
    AnimusTarget {
        obj_id: u8,
        obj_index: u16,
        obj_serial: u32,
    },
    UnitFrameBuy {
        frame_code: u8,
        use_npc_link: bool,
    },
    UnitSell {
        slot_index: u8,
        use_npc_link: bool,
    },
    UnitRepair {
        slot_index: u8,
        use_npc_link: bool,
        repair_out: bool,
    },
    UnitDelivery {
        slot_index: u8,
        store_index: u32,
        unit_pos: [i16; 3],
        use_npc_link: bool,
    },
    UnitLeave {
        player_pos: [i16; 3],
    },
    MakeTower {
        skill_index: u16,
        pos: [i16; 3],
        tower_item_serial: u16,
        materials: Vec<(u16, u8, u8)>,
    },
    BackTower {
        tower_serial: u32,
    },
    MakeTrap {
        skill_index: u16,
        pos: [i16; 3],
        trap_item_serial: u16,
    },
    BackTrap {
        trap_serial: u32,
        add_serial: u16,
    },
    MineStart {
        mine_index: u8,
        ore_index: u8,
        battery_serial: u16,
    },
    MineCancel,
    OreCutting {
        cutting_house: u8,
        ore_serial: u16,
        process_num: u8,
    },
    OreIntoBag {
        res_index: u16,
        serial: u16,
        amount: u8,
    },
    MoveToOwnStoneMap,
    ProposeVote {
        lim_grade: u8,
        content: String,
    },
    CastVote {
        vote_serial: i32,
        vote_code: u8,
    },
    PatriarchVote {
        rank: u8,
        candidate_name: String,
    },
    PatriarchTaxChange {
        next_tax: u8,
    },
    PatriarchPunishment {
        punish_type: u8,
        char_name: String,
        content: String,
    },
    DarkHoleOpen {
        item_serial: u32,
    },
    DarkHoleEnter {
        hole_index: u16,
        hole_serial: u32,
    },
    DarkHoleExit,
    DarkHoleReenterAnswer {
        enter: bool,
        channel_index: u16,
        channel_serial: u32,
    },
    SiegeTransform {
        item_serial: u16,
    },
    SiegeRelease,
    EnterReturnGate {
        gate_index: u16,
    },
    StorageInvenChange {
        sub_type: u8,
        storage_code: u8,
        item_serial: u16,
        num: u8,
        replace_serial: u16,
    },
    RecallTeleport {
        sub_type: u8,
        index_or_serial: u16,
        recall_name: String,
        consume_serials: [u16; 3],
    },
    DecideRecall {
        request_id: u16,
        agree: bool,
    },
    SendPortalMove {
        portal_index: u8,
    },
    RequestAtmosphereSync {
        map_id: String,
    },
    SetWireMode {
        mode: WireMode,
    },
    Disconnect,
}

/// Engine-agnostic network events emitted from `ProtocolAdapter` -> Godot 4.8 scene tree.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub enum NetworkEvent {
    PhaseChanged {
        phase: SessionPhase,
        detail: String,
    },
    WorldListReceived {
        account_serial: u32,
        worlds: Vec<WorldServerEntry>,
    },
    WorldHandoffReady {
        handoff: DefaultSetHandoff,
    },
    CharacterListReceived {
        characters: Vec<CharacterLobbySlot>,
    },
    CharacterCreated {
        ret_code: u8,
        slot_index: u8,
    },
    CharacterDeleted {
        ret_code: u8,
        slot_index: u8,
    },
    ReturnedToLobby {
        ret_code: u8,
    },
    EnteredField {
        world_serial: u32,
        base: BaseDownloadInfo,
    },
    InventoryDownloaded {
        inventory: InventoryDownloadResult,
    },
    LocalRubberband {
        err_code: u8,
        server_pos: [f32; 3],
    },
    RemoteActorMoved {
        motion: RemoteActorMotion,
    },
    ActorAppeared {
        actor: ActorAppeared,
    },
    ActorGone {
        actor: ActorGone,
    },
    Character {
        change: crate::character::CharacterChange,
    },
    PlayerSighted {
        player: crate::players::PlayerSighting,
    },
    PlayerShape {
        shape: crate::players::PlayerShape,
    },
    PlayerGone {
        player: PlayerGone,
    },
    ItemBoxAppeared {
        item_box: ItemBoxAppeared,
    },
    ItemBoxGone {
        box_index: u16,
    },
    VitalsUpdated {
        hp: u32,
        fp: u32,
        sp: u32,
        dp: u32,
    },
    CombatResolved {
        result: CombatAttackResult,
    },
    AttackError {
        failure_code: i8,
    },
    PlayerDied {
        died: PlayerDied,
    },
    /// `[3, 48]`: somebody else stands up again.
    PlayerStoodUp {
        serial: u32,
    },
    /// `[1, 2]` `byUserGrade`: 0 is an ordinary account, above 0 a game master.
    AccountGrade {
        grade: u8,
    },
    PlayerRevived {
        revived: PlayerRevived,
    },
    PlayerLevelUp {
        level_up: PlayerLevelUp,
    },
    ExpUpdated {
        /// Part of the current level, 0 to 100_000_000.
        exp_rate: u32,
    },
    HpAltered {
        hp: u32,
    },
    MaxVitalsUpdated {
        max_vitals: MaxVitalsInfo,
    },
    MoneyUpdated {
        money: MoneyUpdatedInfo,
    },
    ClassSelected {
        outcome: ClassSelectedInfo,
    },
    InitClassCostReceived {
        ret_code: u8,
        cost: u32,
    },
    InitClassResult {
        ret_code: u8,
    },
    ItemBoxPickedUp {
        pickup: ItemBoxPickupResult,
    },
    /// The carried lists after a change; replace, do not patch.
    ItemsChanged {
        bag_count: u8,
        bag: Vec<crate::items::BagItem>,
        equipment: Vec<crate::items::WornItem>,
        forces: Vec<crate::items::ForceEntry>,
    },
    WhisperRefused {
        blocked: bool,
    },
    ItemOpCompleted {
        result: ItemOpResult,
    },
    CombineCompleted {
        result: CombineItemResult,
    },
    StoreBuyCompleted {
        result: StoreBuyResult,
    },
    StoreSellCompleted {
        result: StoreSellResult,
    },
    TrunkEstablished {
        result: TrunkEstResult,
    },
    TrunkDownloaded {
        result: TrunkDownloadResult,
    },
    TrunkIoCompleted {
        result: TrunkIoResult,
    },
    TrunkMoneyCompleted {
        result: TrunkMoneyResult,
    },
    AuctionCompleted {
        result: AuctionResult,
    },
    AuctionSearchCompleted {
        result: AuctionSearchResult,
    },
    AuctionTaxRateReceived {
        ret_code: u8,
        tax_rate: u8,
    },
    PostCompleted {
        result: PostResult,
    },
    PostListReceived {
        entries: Vec<PostListEntry>,
    },
    PostContentReceived {
        content: PostContentResult,
    },
    BuffUpdated {
        buff: AssistBuffEvent,
    },
    ChatReceived {
        chat: ChatReceiptInfo,
    },
    PartyMemberUpdated {
        member: PartyMemberState,
    },
    /// Every party message `[16, *]` from the server.
    Party {
        event: crate::party::PartyEvent,
    },
    GuildUpdated {
        event: GuildEvent,
    },
    GuildBattleScoreUpdated {
        score: GuildBattleScoreEvent,
    },
    /// An event of one file in `systems/`.
    System {
        name: String,
        data: serde_json::Value,
    },
    QuestUpdated {
        event: QuestEvent,
    },
    GestureBroadcast {
        gesture: GestureEvent,
    },
    WorldSpecialUpdated {
        event: WorldSpecialEvent,
    },
    MapPortalMoved {
        portal: MapPortalMoveResult,
    },
    WorldTimeSynced {
        sync: WorldTimeSync,
    },
    WeatherStateSynced {
        sync: WeatherStateSync,
    },
    ChipWarPhaseSynced {
        sync: ChipWarPhaseSync,
    },
    AtmosphereSnapshotReceived {
        snapshot: AtmosphereSnapshot,
    },
    ServerCapabilitiesReceived {
        capabilities: ServerCapabilities,
    },
    TelemetrySnapshot {
        phase: SessionPhase,
        rx_packets: u64,
        tx_packets: u64,
        rx_bytes: u64,
        tx_bytes: u64,
        pending_speed_challenges: usize,
    },
    ProtocolWarning {
        message: String,
    },
}

/// Path C Strategic Seam: isolates wire framing, crypto, and opcode dispatch from Godot 4.8 scenes.
pub trait ProtocolAdapter: Send {
    fn adapter_name(&self) -> &'static str;
    fn phase(&self) -> SessionPhase;
    fn uses_encrypted_envelope(&self) -> bool;
    fn handle_command(&mut self, cmd: ClientCommand, now_ms: u64, out_frames: &mut Vec<Vec<u8>>, events: &mut Vec<NetworkEvent>);
    fn on_inbound_bytes(&mut self, raw: &[u8], now_ms: u64, out_frames: &mut Vec<Vec<u8>>, events: &mut Vec<NetworkEvent>);
    fn on_tick(&mut self, now_ms: u64, out_frames: &mut Vec<Vec<u8>>, events: &mut Vec<NetworkEvent>);
    fn take_pending_connect(&mut self) -> Option<(SocketAddr, bool)>;
    /// Keeps a list of packet numbers and sizes for the test log.
    fn set_tracing(&mut self, _on: bool) {}
    fn take_trace(&mut self) -> Vec<PacketTrace> {
        Vec::new()
    }
}

struct PendingChallenge {
    received_ms: u64,
    keys: [u32; 4],
}

/// Production RF Online Age of Patron 4.15 wire adapter (`SynaptixAuthServer` + `ZoneServer 4.15`).
pub struct AoP415Adapter {
    phase: SessionPhase,
    wire_mode: WireMode,
    aes: VcAes,
    decoder: FrameStreamDecoder,
    encrypted_line: bool,
    /// `dwKey` of the last `[18, 6]`, answered by `[18, 22]`.
    dtrade_key: [u32; 4],
    auction_query: AuctionQuery,
    auction_version: u32,
    items: crate::items::ItemBook,
    systems: crate::systems::Systems,
    tracing: bool,
    trace: Vec<PacketTrace>,
    pending_connect: Option<(SocketAddr, bool)>,
    pending_login_creds: Option<(String, String)>,
    login_serial: u32,
    login_is_adult: bool,
    handoff: Option<DefaultSetHandoff>,
    zone_protocol_ver: u32,
    world_serial: u32,
    base_info: Option<BaseDownloadInfo>,
    move_plus_key: u8,
    move_xor_key: u16,
    move_serial: u32,
    last_tx_ms: u64,
    last_telemetry_ms: u64,
    rx_packets: u64,
    tx_packets: u64,
    rx_bytes: u64,
    tx_bytes: u64,
    challenges: VecDeque<PendingChallenge>,
}

impl Default for AoP415Adapter {
    fn default() -> Self {
        Self::new()
    }
}

impl AoP415Adapter {
    pub fn new() -> Self {
        Self {
            phase: SessionPhase::Disconnected,
            wire_mode: WireMode::Vanilla415,
            aes: VcAes::native_client(),
            decoder: FrameStreamDecoder::new_plain(),
            encrypted_line: false,
            dtrade_key: [0; 4],
            auction_query: AuctionQuery::default(),
            auction_version: 0,
            items: crate::items::ItemBook::default(),
            systems: crate::systems::Systems::default(),
            tracing: false,
            trace: Vec::new(),
            pending_connect: None,
            pending_login_creds: None,
            login_serial: 0,
            login_is_adult: false,
            handoff: None,
            zone_protocol_ver: ZONE_PROTOCOL_VER_DEFAULT,
            world_serial: 0,
            base_info: None,
            move_plus_key: 0,
            move_xor_key: 0,
            move_serial: 1,
            last_tx_ms: 0,
            last_telemetry_ms: 0,
            rx_packets: 0,
            tx_packets: 0,
            rx_bytes: 0,
            tx_bytes: 0,
            challenges: VecDeque::new(),
        }
    }

    fn set_phase(&mut self, phase: SessionPhase, detail: impl Into<String>, events: &mut Vec<NetworkEvent>) {
        self.phase = phase;
        events.push(NetworkEvent::PhaseChanged {
            phase,
            detail: detail.into(),
        });
    }

    fn queue_msg(
        &mut self,
        msg: &WireMessage,
        now_ms: u64,
        out_frames: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        let encoded = if self.encrypted_line {
            encode_encrypted_frame(&self.aes, msg.msg_type, msg.sub_type, &msg.payload)
        } else {
            encode_plain_frame(msg.msg_type, msg.sub_type, &msg.payload)
        };
        match encoded {
            Ok(bytes) => {
                self.tx_packets += 1;
                self.tx_bytes += bytes.len() as u64;
                self.last_tx_ms = now_ms;
                out_frames.push(bytes);
                if self.tracing {
                    self.trace.push(PacketTrace::new(true, msg.msg_type, msg.sub_type, &msg.payload));
                }
            }
            Err(err) => {
                events.push(NetworkEvent::ProtocolWarning {
                    message: format!("Failed to encode [{}, {}]: {err}", msg.msg_type, msg.sub_type),
                });
            }
        }
    }

    fn dispatch_message(
        &mut self,
        msg: WireMessage,
        now_ms: u64,
        out_frames: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        if self.items.apply(&msg) {
            events.push(NetworkEvent::ItemsChanged {
                bag_count: self.items.bag_count,
                bag: self.items.bag.clone(),
                equipment: self.items.equipment.clone(),
                forces: self.items.forces.clone(),
            });
        }
        if let Some(change) = crate::character::decode_item_gained(&msg) {
            events.push(NetworkEvent::Character { change });
        }
        if let Some(change) = crate::character::decode_character_change(&msg) {
            events.push(NetworkEvent::Character { change });
            // These have no other reader below.
            if matches!((msg.msg_type, msg.sub_type), (3, 43 | 60) | (11, 5 | 12) | (17, 8 | 12 | 13 | 14 | 114)) {
                return;
            }
        }
        // [13, 7] and [13, 9]: the answer to a split or merge.
        if let (13, 7 | 9, Some(&err_code)) = (msg.msg_type, msg.sub_type, msg.payload.first()) {
            events.push(NetworkEvent::ItemOpCompleted {
                result: crate::packets::ItemOpResult { sub_type: 100 + msg.sub_type, err_code },
            });
            return;
        }
        match (msg.msg_type, msg.sub_type) {
            // LoginServer [21, 13] CryptKey
            (msg_type::LOGIN, 13) => match decode_login_crypt_key_inform(&msg) {
                Ok(LoginCryptKey { plus, xor }) => {
                    if let Some((user, pass)) = self.pending_login_creds.clone() {
                        let req = build_login_account_request(LoginCryptKey { plus, xor }, &user, &pass);
                        self.set_phase(SessionPhase::LoginAuthenticating, "Submitting obfuscated credentials [21,3]", events);
                        self.queue_msg(&req, now_ms, out_frames, events);
                    }
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // LoginServer [21, 4] LoginAccountResult
            (msg_type::LOGIN, 4) => match decode_login_account_result(&msg) {
                Ok(outcome) if outcome.accepted => {
                    self.login_serial = outcome.account_serial;
                    self.login_is_adult = outcome.is_adult;
                    let req = build_world_list_request(0);
                    self.queue_msg(&req, now_ms, out_frames, events);
                }
                Ok(outcome) => {
                    self.set_phase(
                        SessionPhase::Error,
                        format!("Login rejected (ret_code={}, reason='{}')", outcome.ret_code, outcome.block_reason),
                        events,
                    );
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // LoginServer [21, 6] WorldListResult
            (msg_type::LOGIN, 6) => match decode_world_list_result(&msg) {
                Ok(worlds) => {
                    self.set_phase(SessionPhase::WorldListReady, format!("Received {} world(s)", worlds.len()), events);
                    events.push(NetworkEvent::WorldListReceived {
                        account_serial: self.login_serial,
                        worlds,
                    });
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // LoginServer [21, 8] SelectWorldResult
            (msg_type::LOGIN, 8) => match decode_select_world_result(&msg) {
                Ok(sel) if sel.ret_code == 0 => {
                    let account_id = self
                        .pending_login_creds
                        .as_ref()
                        .map(|(u, _)| u.clone())
                        .unwrap_or_default();
                    let handoff = DefaultSetHandoff {
                        gate_ip: sel.gate_ip,
                        gate_port: sel.gate_port,
                        account_id,
                        account_serial: self.login_serial,
                        master_keys: sel.master_keys,
                        world_id: 0,
                        personal_serial_echo: self.login_serial,
                        premium: 1,
                        is_adult: self.login_is_adult,
                        nation_index: 6,
                    };
                    events.push(NetworkEvent::WorldHandoffReady {
                        handoff: handoff.clone(),
                    });
                    self.begin_zone_connect(handoff, self.zone_protocol_ver, now_ms, out_frames, events);
                }
                Ok(sel) => {
                    self.set_phase(SessionPhase::Error, format!("World selection rejected (ret_code={})", sel.ret_code), events);
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [1, 2] EnterWorldResult
            (msg_type::SYSTEM, 2) => match decode_enter_world_result(&msg) {
                Ok(res) if res.result == 0 => {
                    events.push(NetworkEvent::AccountGrade { grade: res.user_grade });
                    let req = build_reged_char_request();
                    self.queue_msg(&req, now_ms, out_frames, events);
                }
                Ok(res) => {
                    self.set_phase(
                        SessionPhase::Error,
                        format!("Zone EnterWorld rejected (byResult={:#04x})", res.result),
                        events,
                    );
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [1, 9] RegedCharResult
            (msg_type::SYSTEM, 9) => match decode_reged_char_result(&msg) {
                Ok((0, characters)) => {
                    self.set_phase(
                        SessionPhase::ZoneLobbyReady,
                        format!("Lobby ready ({} character(s))", characters.len()),
                        events,
                    );
                    events.push(NetworkEvent::CharacterListReceived { characters });
                }
                Ok((ret, _)) => {
                    self.set_phase(SessionPhase::Error, format!("RegedChar failed (ret={ret})"), events);
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [1, 7] MoveLobbyResult
            (msg_type::SYSTEM, 7) => match decode_move_lobby_result(&msg) {
                Ok(ret_code) => {
                    if ret_code == 0 {
                        self.set_phase(SessionPhase::ZoneLobbyReady, "Returned to character lobby", events);
                        let req = build_reged_char_request();
                        self.queue_msg(&req, now_ms, out_frames, events);
                    }
                    events.push(NetworkEvent::ReturnedToLobby { ret_code });
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [1, 11] AddCharResult
            (msg_type::SYSTEM, 11) => match decode_create_char_result(&msg) {
                Ok(out) => {
                    events.push(NetworkEvent::CharacterCreated {
                        ret_code: out.ret_code,
                        slot_index: out.slot_index,
                    });
                    if out.ret_code == 0 {
                        let req = build_reged_char_request();
                        self.queue_msg(&req, now_ms, out_frames, events);
                    }
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [1, 13] DelCharResult
            (msg_type::SYSTEM, 13) => match decode_delete_char_result(&msg) {
                Ok(out) => {
                    events.push(NetworkEvent::CharacterDeleted {
                        ret_code: out.ret_code,
                        slot_index: out.slot_index,
                    });
                    if out.ret_code == 0 {
                        let req = build_reged_char_request();
                        self.queue_msg(&req, now_ms, out_frames, events);
                    }
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [1, 15] SelCharResult
            (msg_type::SYSTEM, 15) => match decode_select_char_result(&msg) {
                Ok(sel) if sel.ret_code == 0 => {
                    self.world_serial = sel.world_serial;
                    events.push(NetworkEvent::MoneyUpdated {
                        money: MoneyUpdatedInfo { reason: 0, gold: sel.gold, dalant: sel.dalant },
                    });
                    self.set_phase(
                        SessionPhase::ZoneFieldDownloading,
                        format!("Selected slot {}, requesting field burst", sel.slot_index),
                        events,
                    );
                    for pkt in build_field_download_burst() {
                        self.queue_msg(&pkt, now_ms, out_frames, events);
                    }
                }
                Ok(sel) => {
                    self.set_phase(SessionPhase::Error, format!("SelectCharacter rejected (ret={})", sel.ret_code), events);
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [3, 4] BaseDownloadResult
            (msg_type::INIT, 4) => match decode_base_download_result(&msg) {
                Ok(base) if base.ret_code == 0 => {
                    self.move_plus_key = base.move_plus_key;
                    self.move_xor_key = base.move_xor_key;
                    self.move_serial = 1;
                    self.base_info = Some(base.clone());
                    self.set_phase(
                        SessionPhase::InWorldActive,
                        format!("Spawned on map_index={} at ({:.1}, {:.1}, {:.1})", base.map_index, base.position[0], base.position[1], base.position[2]),
                        events,
                    );
                    events.push(NetworkEvent::EnteredField {
                        world_serial: self.world_serial,
                        base,
                    });
                }
                Ok(base) => {
                    self.set_phase(SessionPhase::Error, format!("BaseDownload rejected (ret={})", base.ret_code), events);
                }
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [3, 6] InvenDownloadResult
            (msg_type::INIT, 6) => match decode_inven_download_result(&msg) {
                Ok(inventory) => events.push(NetworkEvent::InventoryDownloaded { inventory }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [3, 20] ItemBoxCreate
            (msg_type::INIT, 20) => match decode_itembox_create(&msg) {
                Ok(item_box) => events.push(NetworkEvent::ItemBoxAppeared { item_box }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // ZoneServer [3, 22] PlayerDestroy
            (msg_type::INIT, 22) => match decode_player_destroy(&msg) {
                Ok(player) => events.push(NetworkEvent::PlayerGone { player }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // [3, 36] another player came into view.
            (msg_type::INIT, 36) => {
                if let Some(player) = crate::players::decode_player_sighting(&msg) {
                    if player.serial != self.world_serial {
                        let motion = RemoteActorMotion {
                            serial: player.serial,
                            net_index: Some(player.net_index),
                            race_or_rec: u16::from(player.race_code),
                            cur: player.pos,
                            target_xz: None,
                            is_monster: false,
                        };
                        events.push(NetworkEvent::PlayerSighted { player });
                        events.push(NetworkEvent::RemoteActorMoved { motion });
                    }
                }
            }
            (msg_type::INIT, 31 | 32 | 34 | 61) => {
                if let Some(shape) = crate::players::decode_player_shape(&msg) {
                    events.push(NetworkEvent::PlayerShape { shape });
                }
            }
            // [3, 33] the appearance was refused: asked again at a later sighting.
            (msg_type::INIT, 33) => {}
            // [3, 39] another player left for another map.
            (msg_type::INIT, 39) => {
                if let Some(b) = msg.payload.get(1..5) {
                    let serial = u32::from_le_bytes([b[0], b[1], b[2], b[3]]);
                    events.push(NetworkEvent::PlayerGone {
                        player: crate::packets::PlayerGone { net_index: 0, serial, state: 255 },
                    });
                }
            }
            // ZoneServer [3, 28] ItemBoxDestroy
            (msg_type::INIT, 28) => match decode_itembox_destroy(&msg) {
                Ok(box_index) => events.push(NetworkEvent::ItemBoxGone { box_index }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // Login downloads & world spawns for quest/MAU/animus/tower/trap on MSG_TYPE = 3
            (msg_type::INIT, sub @ (12 | 14 | 15 | 18 | 19 | 21 | 26 | 27 | 29 | 35 | 57 | 208 | 213)) => {
                for (name, data) in self.systems.init_event(sub, &msg.payload) {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
            }
            // Expected field-download acks and sync notices without separate UI events
            (msg_type::INIT, 2 | 8 | 10 | 47 | 50 | 55) => {}
            // ZoneServer [4, 3] MoveError rubberband
            (msg_type::MOVE, 3) => {
                if let Ok((err_code, server_pos)) = decode_move_error_result(&msg) {
                    events.push(NetworkEvent::LocalRubberband {
                        err_code,
                        server_pos,
                    });
                }
            }
            // ZoneServer [4, 4 | 5 | 9 | 20 | 21] Remote actor motion
            (msg_type::MOVE, 4 | 5 | 9 | 20 | 21) => {
                if let Some(player) = crate::players::decode_player_sighting(&msg) {
                    if player.serial != self.world_serial {
                        events.push(NetworkEvent::PlayerSighted { player });
                    }
                }
                if let Ok(motion) = decode_remote_actor_motion(&msg) {
                    // The server sends our own movement back; it must not become a second figure.
                    let own = !motion.is_monster && motion.serial == self.world_serial;
                    if !own {
                        events.push(NetworkEvent::RemoteActorMoved { motion });
                    }
                }
            }
            // ZoneServer [3, 23] Player died / [3, 38] Player revival
            (msg_type::INIT, 23) => {
                if let Ok(died) = decode_player_die(&msg) {
                    events.push(NetworkEvent::PlayerDied { died });
                }
            }
            (msg_type::INIT, 48) => {
                if let Some(bytes) = msg.payload.get(..4) {
                    let serial = u32::from_le_bytes([bytes[0], bytes[1], bytes[2], bytes[3]]);
                    events.push(NetworkEvent::PlayerStoodUp { serial });
                }
            }
            (msg_type::INIT, 38) => {
                if let Ok(revived) = decode_player_revival(&msg) {
                    events.push(NetworkEvent::PlayerRevived { revived });
                }
            }
            // ZoneServer [7, 3 | 4] ItemBox pickup new / stack-add results
            (msg_type::ITEM, 3) => {
                if let Ok(pickup) = decode_itembox_take_new_result(&msg) {
                    events.push(NetworkEvent::ItemBoxPickedUp { pickup });
                }
            }
            (msg_type::ITEM, 4) => {
                if let Ok(pickup) = decode_itembox_take_add_result(&msg) {
                    events.push(NetworkEvent::ItemBoxPickedUp { pickup });
                }
            }
            (msg_type::ITEM, sub @ (6 | 8 | 10 | 12 | 14 | 16 | 18 | 20 | 22 | 33 | 36)) if !msg.payload.is_empty() => {
                events.push(NetworkEvent::ItemOpCompleted {
                    result: ItemOpResult {
                        sub_type: sub,
                        err_code: msg.payload[0],
                    },
                });
            }
            (msg_type::ITEM, 29) if msg.payload.len() >= 6 => {
                let dalant = u32::from_le_bytes([
                    msg.payload[2],
                    msg.payload[3],
                    msg.payload[4],
                    msg.payload[5],
                ]);
                events.push(NetworkEvent::CombineCompleted {
                    result: CombineItemResult {
                        err_code: msg.payload[0],
                        dlg_type: msg.payload[1],
                        dalant,
                    },
                });
            }
            // NPC Store & Currency Exchange ([12, *]): routed through systems::store (with legacy StoreBuyCompleted/StoreSellCompleted preserved for zs-bot)
            (msg_type::STORE, sub) => {
                let (system_events, items_changed) = self.systems.event(&msg, &mut self.items);
                for (name, data) in system_events {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
                if items_changed {
                    events.push(NetworkEvent::ItemsChanged {
                        bag_count: self.items.bag_count,
                        bag: self.items.bag.clone(),
                        equipment: self.items.equipment.clone(),
                        forces: self.items.forces.clone(),
                    });
                }
                match sub {
                    2 => {
                        if let Ok(result) = decode_buy_store_success(&msg) {
                            events.push(NetworkEvent::StoreBuyCompleted { result });
                        }
                    }
                    3 => {
                        if let Ok(result) = decode_buy_store_failure(&msg) {
                            events.push(NetworkEvent::StoreBuyCompleted { result });
                        }
                    }
                    5 => {
                        if let Ok(result) = decode_sell_store_result(&msg) {
                            events.push(NetworkEvent::StoreSellCompleted { result });
                        }
                    }
                    _ => {}
                }
            }
            // Bank / Account Trunk ([34, *]): routed through systems::trunk (with legacy Trunk* events preserved for zs-bot)
            (msg_type::TRUNK, sub) => {
                let (system_events, items_changed) = self.systems.event(&msg, &mut self.items);
                for (name, data) in system_events {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
                if items_changed {
                    events.push(NetworkEvent::ItemsChanged {
                        bag_count: self.items.bag_count,
                        bag: self.items.bag.clone(),
                        equipment: self.items.equipment.clone(),
                        forces: self.items.forces.clone(),
                    });
                }
                match sub {
                    2 if msg.payload.len() >= 5 => {
                        let left_dalant = u32::from_le_bytes([
                            msg.payload[1],
                            msg.payload[2],
                            msg.payload[3],
                            msg.payload[4],
                        ]);
                        events.push(NetworkEvent::TrunkEstablished {
                            result: TrunkEstResult {
                                ret_code: msg.payload[0],
                                left_dalant,
                            },
                        });
                    }
                    4 => {
                        if let Ok(result) = decode_trunk_download(&msg) {
                            events.push(NetworkEvent::TrunkDownloaded { result });
                        }
                    }
                    17 if msg.payload.len() >= 10 => {
                        events.push(NetworkEvent::TrunkIoCompleted {
                            result: TrunkIoResult {
                                case: msg.payload[0],
                                ret_code: msg.payload[1],
                                left_dalant: u32::from_le_bytes([
                                    msg.payload[2],
                                    msg.payload[3],
                                    msg.payload[4],
                                    msg.payload[5],
                                ]),
                                consumed_dalant: u32::from_le_bytes([
                                    msg.payload[6],
                                    msg.payload[7],
                                    msg.payload[8],
                                    msg.payload[9],
                                ]),
                            },
                        });
                    }
                    19 if msg.payload.len() >= 29 => {
                        events.push(NetworkEvent::TrunkMoneyCompleted {
                            result: TrunkMoneyResult {
                                ret_code: msg.payload[0],
                                trunk_dalant: f64::from_le_bytes([
                                    msg.payload[1], msg.payload[2], msg.payload[3], msg.payload[4],
                                    msg.payload[5], msg.payload[6], msg.payload[7], msg.payload[8],
                                ]),
                                trunk_gold: f64::from_le_bytes([
                                    msg.payload[9], msg.payload[10], msg.payload[11], msg.payload[12],
                                    msg.payload[13], msg.payload[14], msg.payload[15], msg.payload[16],
                                ]),
                                char_dalant: u32::from_le_bytes([
                                    msg.payload[17], msg.payload[18], msg.payload[19], msg.payload[20],
                                ]),
                                char_gold: u32::from_le_bytes([
                                    msg.payload[21], msg.payload[22], msg.payload[23], msg.payload[24],
                                ]),
                            },
                        });
                    }
                    _ => {}
                }
            }
            // Auction House / Unmanned Trader ([30, *]): routed through systems::auction (legacy Auction* events preserved)
            (msg_type::AUCTION, sub) => {
                let (system_events, items_changed) = self.systems.event(&msg, &mut self.items);
                for (name, data) in system_events {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
                if items_changed {
                    events.push(NetworkEvent::ItemsChanged {
                        bag_count: self.items.bag_count,
                        bag: self.items.bag.clone(),
                        equipment: self.items.equipment.clone(),
                        forces: self.items.forces.clone(),
                    });
                }
                match sub {
                    4 | 10 | 12 | 31 | 35 => {
                        if let Ok(result) = decode_auction_result(&msg) {
                            events.push(NetworkEvent::AuctionCompleted { result });
                        }
                    }
                    24 if msg.payload.len() >= 2 => {
                        events.push(NetworkEvent::AuctionTaxRateReceived {
                            ret_code: 0,
                            tax_rate: msg.payload[0],
                        });
                    }
                    33 => {
                        if msg.payload.len() >= 13 {
                            let v = &msg.payload[9..13];
                            self.auction_version = u32::from_le_bytes([v[0], v[1], v[2], v[3]]);
                        }
                        if let Ok(result) = decode_auction_search_list(&msg) {
                            events.push(NetworkEvent::AuctionSearchCompleted { result });
                        }
                    }
                    _ => {}
                }
            }
            // Post Mail ([58, *]): routed through systems::post (legacy Post* events preserved for zs-bot)
            (msg_type::POST, sub) => {
                let (system_events, items_changed) = self.systems.event(&msg, &mut self.items);
                for (name, data) in system_events {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
                if items_changed {
                    events.push(NetworkEvent::ItemsChanged {
                        bag_count: self.items.bag_count,
                        bag: self.items.bag.clone(),
                        equipment: self.items.equipment.clone(),
                        forces: self.items.forces.clone(),
                    });
                }
                match sub {
                    2 | 10 | 12 | 15 => {
                        if let Ok(result) = decode_post_result(&msg) {
                            events.push(NetworkEvent::PostCompleted { result });
                        }
                    }
                    4 => {
                        if let Ok(entries) = decode_post_list(&msg) {
                            events.push(NetworkEvent::PostListReceived { entries });
                        }
                    }
                    6 => {
                        if let Ok(content) = decode_post_content(&msg) {
                            events.push(NetworkEvent::PostContentReceived { content });
                        }
                    }
                    _ => {}
                }
            }
            // ZoneServer [11, 1] Level up / [11, 2] Vitals recover / [11, 3] Max HFSP / [11, 7] Class / [11, 13] EXP / [11, 14] HP / [11, 19] Money
            (msg_type::EFFECT, 1) => {
                if let Ok(level_up) = decode_level_up(&msg) {
                    events.push(NetworkEvent::PlayerLevelUp { level_up });
                }
            }
            (msg_type::EFFECT, 2) => {
                if let Ok((hp, fp, sp, dp)) = decode_vitals_recover(&msg, self.wire_mode) {
                    events.push(NetworkEvent::VitalsUpdated { hp, fp, sp, dp });
                }
            }
            (msg_type::EFFECT, 3) => {
                if let Ok(max_vitals) = decode_max_hfsp(&msg, self.wire_mode) {
                    events.push(NetworkEvent::MaxVitalsUpdated { max_vitals });
                }
            }
            (msg_type::EFFECT, 7) => {
                if let Ok(outcome) = decode_select_class_result(&msg) {
                    events.push(NetworkEvent::ClassSelected { outcome });
                }
            }
            (msg_type::EFFECT, 4) => {
                if let Ok(exp_rate) = decode_alter_exp(&msg) {
                    events.push(NetworkEvent::ExpUpdated { exp_rate });
                }
            }
            (msg_type::EFFECT, 14) => {
                if let Ok(hp) = decode_alter_hp(&msg, self.wire_mode) {
                    events.push(NetworkEvent::HpAltered { hp });
                }
            }
            (msg_type::EFFECT, 19) => {
                if let Ok(money) = decode_alter_money(&msg) {
                    events.push(NetworkEvent::MoneyUpdated { money });
                }
            }
            (msg_type::EFFECT, 25) if !msg.payload.is_empty() => {
                events.push(NetworkEvent::InitClassResult {
                    ret_code: msg.payload[0],
                });
            }
            (msg_type::EFFECT, 27) if msg.payload.len() >= 5 => {
                let cost = u32::from_le_bytes([
                    msg.payload[1],
                    msg.payload[2],
                    msg.payload[3],
                    msg.payload[4],
                ]);
                events.push(NetworkEvent::InitClassCostReceived {
                    ret_code: msg.payload[0],
                    cost,
                });
            }
            // Monster state/rotate/target AI broadcasts ([11, 151..=153]): expected ambient combat frames
            (msg_type::EFFECT, 151..=153) => {}
            // ZoneServer [5, 6] Attack error / [5, 7 | 8 | 9] Normal / Skill / Force attack damage resolution
            (msg_type::COMBAT, 6) => {
                if let Ok(failure_code) = decode_attack_error(&msg) {
                    events.push(NetworkEvent::AttackError { failure_code });
                }
            }
            (msg_type::COMBAT, 7 | 8 | 9) => {
                if let Ok(result) = decode_combat_attack_result(&msg, self.wire_mode) {
                    events.push(NetworkEvent::CombatResolved { result });
                }
            }
            // ZoneServer [17, 10 | 11 | 25] Assist continuous buff / aura insert, delete, and start timer ack
            (msg_type::ASSIST, 10) => {
                if let Ok(buff) = decode_assist_insert(&msg, self.world_serial) {
                    events.push(NetworkEvent::BuffUpdated { buff });
                }
            }
            (msg_type::ASSIST, 11) => {
                if let Ok(buff) = decode_assist_delete(&msg) {
                    events.push(NetworkEvent::BuffUpdated { buff });
                }
            }
            // [17, 25] an effect starts on the own character: level, code, seconds.
            (msg_type::ASSIST, 25) if msg.payload.len() >= 5 => {
                let p = &msg.payload;
                let (code, left) = (u16::from_le_bytes([p[1], p[2]]), u16::from_le_bytes([p[3], p[4]]));
                events.push(NetworkEvent::BuffUpdated {
                    buff: crate::packets::AssistBuffEvent {
                        active: true,
                        effect_code: p[0],
                        effect_index: code,
                        left_time_sec: left,
                        actor_serial: self.world_serial,
                        caster_name: String::new(),
                    },
                });
            }
            // [17, 24] how long the running effects still last; level 0 keeps the known one.
            (msg_type::ASSIST, 24) => {
                let p = &msg.payload;
                let count = usize::from(p.first().copied().unwrap_or(0));
                for c in p.get(1..).unwrap_or_default().chunks_exact(4).take(count) {
                    let left = i16::from_le_bytes([c[2], c[3]]).max(0) as u16;
                    events.push(NetworkEvent::BuffUpdated {
                        buff: crate::packets::AssistBuffEvent {
                            active: left > 0,
                            effect_code: 0,
                            effect_index: u16::from_le_bytes([c[0], c[1]]),
                            left_time_sec: left,
                            actor_serial: self.world_serial,
                            caster_name: String::new(),
                        },
                    });
                }
            }
            // ZoneServer [2, 10 | 14] Multi-channel chat receipt & GM notice
            // A whisper that did not arrive: a code, the words are the window's.
            (msg_type::CHAT, 4) => {
                let blocked = msg.payload.first().copied().unwrap_or(0) != 0;
                events.push(NetworkEvent::WhisperRefused { blocked });
            }
            (msg_type::CHAT, 10 | 11 | 12 | 14 | 100) => {
                if let Some(chat) = decode_chat_receipt(&msg).ok().filter(|c| !c.text.is_empty()) {
                    events.push(NetworkEvent::ChatReceived { chat });
                }
            }
            // ZoneServer [16, 19] Party member vitals & position update
            (msg_type::PARTY, sub) => {
                if let Some(event) = crate::party::decode_party(sub, &msg.payload) {
                    events.push(NetworkEvent::Party { event });
                }
            }
            // S4 Guild & GuildBattle ([27, *]): routed through systems::guild (legacy Guild* events preserved)
            (msg_type::GUILD, 63) => {
                if let Ok(score) = decode_guild_battle_score(&msg) {
                    events.push(NetworkEvent::GuildBattleScoreUpdated { score });
                }
            }
            (msg_type::GUILD, sub) => {
                let (system_events, _) = self.systems.event(&msg, &mut self.items);
                for (name, data) in system_events {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
                let ret_code = msg.payload.first().copied().unwrap_or(0);
                let guild_serial = if msg.payload.len() >= 5 {
                    u32::from_le_bytes([
                        msg.payload[1],
                        msg.payload[2],
                        msg.payload[3],
                        msg.payload[4],
                    ])
                } else {
                    0
                };
                let grade = msg.payload.get(5).copied().unwrap_or(0);
                events.push(NetworkEvent::GuildUpdated {
                    event: GuildEvent {
                        sub_type: sub,
                        ret_code,
                        guild_serial,
                        grade,
                        name: String::new(),
                    },
                });
            }
            // S4 Quest ([24, *]): routed through systems::quest (legacy QuestUpdated preserved)
            (msg_type::QUEST, sub) => {
                let (system_events, _) = self.systems.event(&msg, &mut self.items);
                for (name, data) in system_events {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
                let quest_slot = msg.payload.first().copied().unwrap_or(0);
                let code = msg.payload.get(1).copied().unwrap_or(0);
                let value = if msg.payload.len() >= 6 {
                    u32::from_le_bytes([
                        msg.payload[2],
                        msg.payload[3],
                        msg.payload[4],
                        msg.payload[5],
                    ])
                } else {
                    0
                };
                events.push(NetworkEvent::QuestUpdated {
                    event: QuestEvent {
                        sub_type: sub,
                        quest_slot,
                        code,
                        value,
                    },
                });
            }
            // S4 UI Gesture ([13, 23]) & Group Target ([13, 107/109])
            (msg_type::UI, 23) => {
                if let Ok(gesture) = decode_gesture_event(&msg) {
                    events.push(NetworkEvent::GestureBroadcast { gesture });
                }
            }
            (msg_type::UI, 107 | 109) => {}
            // Generic system dispatch (friends, trade, skills, etc.)
            (kind, sub) if crate::systems::owns(kind, sub) && !matches!(kind, msg_type::MINING | msg_type::ANIMUS | msg_type::UNIT | msg_type::ASSIST) => {
                let (system_events, items_changed) = self.systems.event(&msg, &mut self.items);
                for (name, data) in system_events {
                    events.push(NetworkEvent::System { name: name.to_string(), data });
                }
                if items_changed {
                    events.push(NetworkEvent::ItemsChanged {
                        bag_count: self.items.bag_count,
                        bag: self.items.bag.clone(),
                        equipment: self.items.equipment.clone(),
                        forces: self.items.forces.clone(),
                    });
                }
            }
            // S5 World/Special, Summon, Mining, Tower/Trap: emit systems::* events alongside legacy WorldSpecialUpdated
            (
                msg_type::MINING
                | msg_type::ANIMUS
                | msg_type::UNIT
                | msg_type::HOLY_STONE
                | msg_type::VOTE
                | msg_type::SIEGE
                | msg_type::DARK_HOLE
                | msg_type::PATRIARCH
                | msg_type::NUCLEAR,
                sub,
            )
            | (msg_type::MAP, sub @ 10)
            | (msg_type::UI, sub @ (3 | 5 | 116 | 121))
            | (msg_type::ASSIST, sub @ (19 | 21 | 22 | 23 | 28 | 29 | 33 | 35 | 39 | 231)) => {
                if crate::systems::owns(msg.msg_type, sub) {
                    let (system_events, items_changed) = self.systems.event(&msg, &mut self.items);
                    for (name, data) in system_events {
                        events.push(NetworkEvent::System { name: name.to_string(), data });
                    }
                    if items_changed {
                        events.push(NetworkEvent::ItemsChanged {
                            bag_count: self.items.bag_count,
                            bag: self.items.bag.clone(),
                            equipment: self.items.equipment.clone(),
                            forces: self.items.forces.clone(),
                        });
                    }
                }
                let ret_code = msg.payload.first().copied().unwrap_or(0);
                let serial = if msg.payload.len() >= 5 {
                    u32::from_le_bytes([
                        msg.payload[1],
                        msg.payload[2],
                        msg.payload[3],
                        msg.payload[4],
                    ])
                } else {
                    0
                };
                let extra = if msg.payload.len() >= 9 {
                    u32::from_le_bytes([
                        msg.payload[5],
                        msg.payload[6],
                        msg.payload[7],
                        msg.payload[8],
                    ])
                } else {
                    0
                };
                events.push(NetworkEvent::WorldSpecialUpdated {
                    event: WorldSpecialEvent {
                        msg_type: msg.msg_type,
                        sub_type: sub,
                        ret_code,
                        serial,
                        extra,
                    },
                });
            }
            // ZoneServer [8, 2] Portal map warp result. The server waits for [3, 1] with 1, sent by
            // `ClientCommand::MapReady` once the game has loaded the map.
            (msg_type::MAP, 2) => {
                if let Ok(portal) = decode_move_portal_result(&msg) {
                    events.push(NetworkEvent::MapPortalMoved { portal });
                }
            }
            // ZoneServer [251, 1..=4] Server-authoritative atmosphere, time, weather & Chip War sync
            (msg_type::ATMOSPHERE, 1) => match decode_world_time_sync(&msg) {
                Ok(sync) => events.push(NetworkEvent::WorldTimeSynced { sync }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            (msg_type::ATMOSPHERE, 2) => match decode_weather_state_sync(&msg) {
                Ok(sync) => events.push(NetworkEvent::WeatherStateSynced { sync }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            (msg_type::ATMOSPHERE, 3) => match decode_chip_war_phase_sync(&msg) {
                Ok(sync) => events.push(NetworkEvent::ChipWarPhaseSynced { sync }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            (msg_type::ATMOSPHERE, 4) => match decode_atmosphere_snapshot(&msg) {
                Ok(snapshot) => events.push(NetworkEvent::AtmosphereSnapshotReceived { snapshot }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            (msg_type::ATMOSPHERE, 11) => match decode_server_capabilities(&msg) {
                Ok(capabilities) => events.push(NetworkEvent::ServerCapabilitiesReceived { capabilities }),
                Err(e) => events.push(NetworkEvent::ProtocolWarning { message: e.to_string() }),
            },
            // NetLib [102, 2] Anti-SpeedHack Challenge (sub_896FE0 -> queue for >= 5050 ms!)
            (msg_type::SPEED_CHALLENGE, 2) => {
                if let Ok(keys) = decode_speed_challenge(&msg) {
                    self.challenges.push_back(PendingChallenge {
                        received_ms: now_ms,
                        keys,
                    });
                }
            }
            // NetLib keepalive: answer the server's [101, 1] with [101, 2]; ignore the rest
            (msg_type::KEEPALIVE, 1) if self.encrypted_line => {
                let pong = WireMessage::new(msg_type::KEEPALIVE, 2, vec![0]);
                self.queue_msg(&pong, now_ms, out_frames, events);
            }
            (msg_type::KEEPALIVE, _) => {}
            // The mount slot's state: the item lists above took it.
            (250, 16) => {}
            _ => {
                if let Some(actor) = decode_actor_appeared(&msg) {
                    events.push(NetworkEvent::ActorAppeared { actor });
                } else if let Some(actor) = decode_actor_gone(&msg) {
                    events.push(NetworkEvent::ActorGone { actor });
                } else {
                    events.push(NetworkEvent::ProtocolWarning {
                        message: format!(
                            "Unhandled or malformed S2C frame [{}, {}] ({}B)",
                            msg.msg_type,
                            msg.sub_type,
                            msg.payload.len()
                        ),
                    });
                }
            }
        }
    }

    fn begin_zone_connect(
        &mut self,
        handoff: DefaultSetHandoff,
        protocol_ver: u32,
        now_ms: u64,
        out_frames: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        let addr = SocketAddr::V4(SocketAddrV4::new(handoff.gate_ip, handoff.gate_port));
        self.encrypted_line = true;
        self.decoder = FrameStreamDecoder::new_encrypted(self.aes.clone());
        self.zone_protocol_ver = protocol_ver;
        self.challenges.clear();
        self.pending_connect = Some((addr, true));

        self.set_phase(
            SessionPhase::ZoneConnecting,
            format!("Connecting to ZoneServer {addr} (ver={protocol_ver})"),
            events,
        );

        let enter = build_enter_world_request(
            handoff.account_serial,
            &handoff.master_keys,
            true,
            protocol_ver,
            NATIVE_VER_CHECK_KEY,
        );
        self.handoff = Some(handoff);
        self.set_phase(SessionPhase::ZoneEnterWorldSent, "Transmitting [1,1] EnterWorldRequest", events);
        self.queue_msg(&enter, now_ms, out_frames, events);
    }
}

impl ProtocolAdapter for AoP415Adapter {
    fn adapter_name(&self) -> &'static str {
        "AoP415Adapter (RF_Online_415.bin 1:1 Wire Parity)"
    }

    fn phase(&self) -> SessionPhase {
        self.phase
    }

    fn uses_encrypted_envelope(&self) -> bool {
        self.encrypted_line
    }

    fn take_pending_connect(&mut self) -> Option<(SocketAddr, bool)> {
        self.pending_connect.take()
    }

    fn handle_command(
        &mut self,
        cmd: ClientCommand,
        now_ms: u64,
        out_frames: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        match cmd {
            ClientCommand::ConnectLogin {
                host,
                port,
                username,
                password,
            } => {
                let addr = SocketAddr::V4(SocketAddrV4::new(host, port));
                self.encrypted_line = false;
                self.decoder = FrameStreamDecoder::new_plain();
                self.pending_login_creds = Some((username, password));
                self.pending_connect = Some((addr, false));
                self.set_phase(SessionPhase::LoginConnecting, format!("Connecting to LoginServer {addr}"), events);
                let req = build_login_crypt_key_request();
                self.queue_msg(&req, now_ms, out_frames, events);
            }
            ClientCommand::SelectWorld { world_index } => {
                self.set_phase(SessionPhase::WorldSelecting, format!("Selecting world index {world_index}"), events);
                let req = build_select_world_request(world_index);
                self.queue_msg(&req, now_ms, out_frames, events);
            }
            ClientCommand::ConnectZoneHandoff {
                handoff,
                protocol_ver,
            } => {
                self.begin_zone_connect(handoff, protocol_ver, now_ms, out_frames, events);
            }
            ClientCommand::CreateCharacter {
                slot_index,
                char_name,
                race_sex_code,
                class_code,
                base_shape,
            } => {
                let req = build_create_char_request(
                    slot_index,
                    &char_name,
                    race_sex_code,
                    &class_code,
                    base_shape,
                );
                self.queue_msg(&req, now_ms, out_frames, events);
            }
            ClientCommand::DeleteCharacter { slot_index } => {
                let req = build_delete_char_request(slot_index);
                self.queue_msg(&req, now_ms, out_frames, events);
            }
            ClientCommand::SelectCharacter { slot_index } => {
                self.set_phase(
                    SessionPhase::ZoneCharacterSelecting,
                    format!("Selecting character slot {slot_index}"),
                    events,
                );
                self.items.clear();
                self.systems = crate::systems::Systems::default();
                let req = build_select_char_request(slot_index);
                self.queue_msg(&req, now_ms, out_frames, events);
            }
            ClientCommand::MapReady => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = WireMessage::new(msg_type::INIT, 1, vec![1]);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::ReturnToLobby => {
                if self.phase == SessionPhase::InWorldActive {
                    let req = build_move_lobby_request();
                    self.queue_msg(&req, now_ms, out_frames, events);
                }
            }
            ClientCommand::LogoutWorld => {
                if self.phase == SessionPhase::InWorldActive {
                    let req = build_exit_world_request();
                    self.queue_msg(&req, now_ms, out_frames, events);
                }
                self.challenges.clear();
                self.set_phase(SessionPhase::Disconnected, "Client requested world logout", events);
            }
            ClientCommand::SendMove {
                move_type,
                cur,
                tar_xz,
                direct,
                add_speed,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let serial = self.move_serial;
                    self.move_serial = self.move_serial.wrapping_add(1);
                    let pkt = build_move_request(
                        move_type,
                        cur,
                        serial,
                        tar_xz,
                        direct,
                        add_speed,
                        self.move_plus_key,
                        self.move_xor_key,
                    );
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendRealMove { cur } => {
                if self.phase == SessionPhase::InWorldActive {
                    let serial = self.move_serial;
                    self.move_serial = self.move_serial.wrapping_add(1);
                    let pkt = build_real_movpos_request(serial, cur, self.move_plus_key, self.move_xor_key);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendStop { cur } => {
                if self.phase == SessionPhase::InWorldActive {
                    let serial = self.move_serial;
                    self.move_serial = self.move_serial.wrapping_add(1);
                    let pkt = build_player_stop_request(serial, cur, self.move_plus_key, self.move_xor_key);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendAttackGen {
                dst_id,
                dst_index,
                att_part,
                bullet_serial,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_attack_gen_request(dst_id, dst_index, att_part, bullet_serial, 0xFFFF);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendAttackSkill {
                dst_id,
                dst_index,
                effect_code,
                skill_index,
                area_xz,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_attack_skill_request(
                        dst_id,
                        dst_index,
                        effect_code,
                        skill_index,
                        0xFFFF,
                        area_xz,
                        [0xFFFF; 3],
                        0xFFFF,
                    );
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendAttackForce {
                dst_id,
                dst_index,
                force_serial,
                area_xz,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_attack_force_request(
                        dst_id,
                        dst_index,
                        area_xz,
                        force_serial,
                        [0xFFFF; 3],
                        0xFFFF,
                    );
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::CastForceBuff {
                force_serial,
                dst_id,
                dst_index,
                dst_serial,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_force_buff_request(force_serial, dst_id, dst_index, dst_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::CastSkillBuff {
                skill_index,
                dst_id,
                dst_index,
                dst_serial,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_skill_buff_request(4, skill_index, dst_id, dst_index, dst_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::CastClassSkill {
                skill_index,
                dst_id,
                dst_index,
                dst_serial,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_skill_buff_request(7, skill_index, dst_id, dst_index, dst_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::CancelBuff {
                cont_type,
                effect_code,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_effect_cancel_request(cont_type, effect_code);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::RevivePlayer => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_revival_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PickupItemBox {
                box_index,
                add_serial,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_itembox_take_request(box_index, add_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SelectClass { class_index, reward_item } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_select_class_request(class_index, reward_item);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::InitClass => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_init_class_request(0);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::EquipItem { storage_code, item_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    self.items.expect(crate::items::ItemRequest::Equip(item_serial));
                    let pkt = build_equip_part_request(storage_code, item_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::EmbellishItem { item_serial, change_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let replaced = (change_serial != 0xFFFF).then_some(change_serial);
                    self.items.expect(crate::items::ItemRequest::Embellish(item_serial, replaced));
                    let pkt = build_embellish_request(crate::items::STORAGE_BAG, item_serial, change_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UnequipItem { storage_code, item_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    self.items.expect(crate::items::ItemRequest::Unequip(item_serial));
                    let pkt = build_off_part_request(storage_code, item_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DropItem { storage_code, item_serial, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    self.items.expect(crate::items::ItemRequest::Drop(item_serial, amount));
                    let pkt = build_throw_storage_request(storage_code, item_serial, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UsePotion { dst_id, dst_index, dst_serial, storage_code, item_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_use_potion_request(dst_id, dst_index, dst_serial, storage_code, item_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UpgradeItem { upg_storage, upg_serial, talik_serial, tool_serial, jewel_serials } => {
                if self.phase == SessionPhase::InWorldActive {
                    self.items.expect_upgrade(upg_serial, talik_serial, &jewel_serials);
                    let pkt = build_upgrade_item_request(upg_storage, upg_serial, talik_serial, tool_serial, &jewel_serials);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::CombineItems { manual_index, overlap_serial, materials } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_combine_item_request(manual_index, overlap_serial, &materials);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AddBag { bag_item_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_add_bag_request(bag_item_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SplitStack { start_serial, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_res_separation_request(start_serial, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::MergeStack { start_serial, tar_serial, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_res_division_request(start_serial, tar_serial, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::StoreList => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_store_list_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::StoreBuy { store_index, good_serial, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_buy_store_request(store_index, good_serial, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::StoreSell { store_index, storage_code, item_serial, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_sell_store_request(store_index, storage_code, item_serial, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::ExchangeDalantForGold { dalant } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_exchange_dalant_for_gold_request(dalant);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::ExchangeGoldForDalant { gold } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_exchange_gold_for_dalant_request(gold);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::TrunkEstablish { password, hint_index, hint_answer } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_trunk_est_request(&password, hint_index, &hint_answer);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::TrunkDownload { password } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_trunk_download_request(&password);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::TrunkMoveItem { src_storage, dst_storage, item_serial, client_slot } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_trunk_io_move_request(src_storage, dst_storage, item_serial, client_slot);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::TrunkMoney { case, dalant, gold } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_trunk_io_money_request(case, dalant, gold);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeAsk { dst_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_ask_request(dst_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeAnswer { asker_index, asker_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_answer_request(asker_index, asker_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeCancel => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_cancel_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeLock => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_lock_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeAdd { slot_index, storage_code, item_serial, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_add_request(slot_index, storage_code, item_serial, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeDel { slot_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_del_request(slot_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeBet { money_unit, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_bet_request(money_unit, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DTradeOk => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_dtrade_ok_request(&self.dtrade_key);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AuctionRegister { store_index, item_serial, amount, table_code, item_index, price } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_atrade_reg_item_request(store_index, item_serial, amount, table_code, item_index, price);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AuctionCancel { store_index, item_serial, regist_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_atrade_clear_item_request(store_index, item_serial, regist_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AuctionBuy { regist_serial, expected_price } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_atrade_buy_item_request(&self.auction_query, self.auction_version, &[(regist_serial, expected_price)]);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AuctionSearch { query, page } => {
                if self.phase == SessionPhase::InWorldActive {
                    if query != self.auction_query {
                        self.auction_query = query;
                        self.auction_version = 0;
                    }
                    let pkt = build_atrade_search_list_request(&query, self.auction_version, page);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AuctionTaxRate => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_atrade_tax_rate_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PostSend { recv_name, title, content, item_serial, item_amount, gold } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_post_send_request(&recv_name, &title, &content, item_serial, item_amount, gold);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PostList => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_post_list_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PostRead { post_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_post_serial_request(5, post_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PostClaim { post_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_post_serial_request(9, post_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PostDelete { post_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_post_serial_request(11, post_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::RequestInitClassCost => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_init_class_cost_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendChat {
                channel_sub_type,
                text,
            } => {
                if self.phase == SessionPhase::InWorldActive {
                    let sub = if text.trim_start().starts_with('%') {
                        7
                    } else {
                        channel_sub_type
                    };
                    let pkt = build_chat_text_request(sub, &text);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendWhisper { target_name, text } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_chat_whisper_request(&target_name, &text);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendGuildChat { dst_serial, text } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_chat_guild_request(dst_serial, &text);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PartyRequest { sub_type, payload } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = WireMessage::new(msg_type::PARTY, sub_type, payload);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartyInvite { dst_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_invite_request(dst_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartyInviteAnswer { boss_index, boss_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_invite_answer_request(boss_index, boss_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::RequestPlayerShape { net_index, req_type } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = crate::players::build_player_shape_request(net_index, req_type);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartyLeave => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_leave_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartyKick { target_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_kick_request(target_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartyDisjoint => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_disjoint_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartySuccession { successor_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_succession_request(successor_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartyLock { locked } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_lock_request(locked);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPartyLootShare { mode } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_party_loot_share_request(mode);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendAwayPartyInvite { char_name } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_away_party_invite_request(&char_name);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildEstablish { guild_name } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_establish_request(&guild_name);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildDownload => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_download_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildJoinApply { guild_name } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_join_apply_request(&guild_name);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildJoinAccept { applier_serial, accept } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_join_accept_request(applier_serial, accept);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildLeave => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_leave_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildPushMoney { gold, dalant } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_push_money_request(gold, dalant);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildBattleSuggest { dest_guild_serial, start_hour, number, map_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_battle_suggest_request(dest_guild_serial, start_hour, number, map_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildBattleJoin => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_battle_join_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildBattleTakeGravityStone { portal_inx } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_battle_gravity_stone_request(70, portal_inx);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildBattleGetGravityStone { portal_inx } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_battle_gravity_stone_request(71, portal_inx);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildBattleGoal { portal_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_battle_goal_request(portal_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::GuildList { page } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_guild_list_request(page);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::System { name, data } => {
                if self.phase == SessionPhase::InWorldActive {
                    if let Some(pkt) = self.systems.request(&name, &data, &self.items) {
                        self.queue_msg(&pkt, now_ms, out_frames, events);
                    }
                }
            }
            ClientCommand::BuddyDownload => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_buddy_download_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::BuddyAdd { dst_index, dst_serial, dst_name } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_buddy_add_request(dst_index, dst_serial, &dst_name);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::BuddyAddAnswer { asker_index, asker_serial, accept } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_buddy_add_answer_request(asker_index, asker_serial, accept);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::BuddyDel { buddy_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_buddy_del_request(buddy_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::QuestSelectWaited { select_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_quest_select_waited_request(select_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::QuestSelectReward { quest_slot, reward_item_slot, link_quest_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_quest_select_reward_request(quest_slot, reward_item_slot, link_quest_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::QuestNpcDialog { store_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_quest_npc_dialog_request(store_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::QuestNpcAccept { store_index, quest_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_quest_npc_accept_request(store_index, quest_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::QuestGiveUp { quest_slot } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_quest_giveup_request(quest_slot);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendGesture { gesture_type } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_gesture_request(gesture_type);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SetBlockFlag { sub_type, block } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_block_flag_report(sub_type, block);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SaveWindowInfo { words } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_window_info_request(&words);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AnimusRecall { item_serial, client_hp, client_fp } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_animus_recall_request(item_serial, client_hp, client_fp);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AnimusReturn => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_animus_return_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AnimusCommand { command_code } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_animus_command_request(command_code);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::AnimusTarget { obj_id, obj_index, obj_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_animus_target_request(obj_id, obj_index, obj_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UnitFrameBuy { frame_code, use_npc_link } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_unit_frame_buy_request(frame_code, use_npc_link);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UnitSell { slot_index, use_npc_link } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_unit_sell_request(slot_index, use_npc_link);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UnitRepair { slot_index, use_npc_link, repair_out } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_unit_repair_request(slot_index, use_npc_link, repair_out);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UnitDelivery { slot_index, store_index, unit_pos, use_npc_link } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_unit_delivery_request(slot_index, store_index, unit_pos, use_npc_link);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::UnitLeave { player_pos } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_unit_leave_request(player_pos);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::MakeTower { skill_index, pos, tower_item_serial, materials } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_make_tower_request(skill_index, pos, tower_item_serial, &materials);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::BackTower { tower_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_back_tower_request(tower_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::MakeTrap { skill_index, pos, trap_item_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_make_trap_request(skill_index, pos, trap_item_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::BackTrap { trap_serial, add_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_back_trap_request(trap_serial, add_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::MineStart { mine_index, ore_index, battery_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_mine_start_request(mine_index, ore_index, battery_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::MineCancel => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_mine_cancel_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::OreCutting { cutting_house, ore_serial, process_num } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_ore_cutting_request(cutting_house, ore_serial, process_num);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::OreIntoBag { res_index, serial, amount } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_ore_into_bag_request(res_index, serial, amount);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::MoveToOwnStoneMap => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_move_to_own_stone_map_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::ProposeVote { lim_grade, content } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_propose_vote_request(lim_grade, &content);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::CastVote { vote_serial, vote_code } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_cast_vote_request(vote_serial, vote_code);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PatriarchVote { rank, candidate_name } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_patriarch_vote_request(rank, &candidate_name);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PatriarchTaxChange { next_tax } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_patriarch_tax_change_request(next_tax);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::PatriarchPunishment { punish_type, char_name, content } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_patriarch_punishment_request(punish_type, &char_name, &content);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DarkHoleOpen { item_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_darkhole_open_request(item_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DarkHoleEnter { hole_index, hole_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_darkhole_enter_request(hole_index, hole_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DarkHoleExit => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_darkhole_exit_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DarkHoleReenterAnswer { enter, channel_index, channel_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_darkhole_reenter_answer_request(enter, channel_index, channel_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SiegeTransform { item_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_siege_transform_request(item_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SiegeRelease => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_siege_release_request();
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::EnterReturnGate { gate_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_enter_return_gate_request(gate_index);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::StorageInvenChange { sub_type, storage_code, item_serial, num, replace_serial } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_storage_inven_change_request(sub_type, storage_code, item_serial, num, replace_serial);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::RecallTeleport { sub_type, index_or_serial, recall_name, consume_serials } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_recall_teleport_request(sub_type, index_or_serial, &recall_name, consume_serials);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::DecideRecall { request_id, agree } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_decide_recall_request(request_id, agree);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SendPortalMove { portal_index } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_move_portal_request(portal_index, [0xFFFF; 3]);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::RequestAtmosphereSync { map_id } => {
                if self.phase == SessionPhase::InWorldActive {
                    let pkt = build_atmosphere_sync_request(&map_id);
                    self.queue_msg(&pkt, now_ms, out_frames, events);
                }
            }
            ClientCommand::SetWireMode { mode } => {
                self.wire_mode = mode;
            }
            ClientCommand::Disconnect => {
                self.challenges.clear();
                self.set_phase(SessionPhase::Disconnected, "Client requested disconnect", events);
            }
        }
    }

    fn set_tracing(&mut self, on: bool) {
        self.tracing = on;
        self.trace.clear();
    }

    fn take_trace(&mut self) -> Vec<PacketTrace> {
        std::mem::take(&mut self.trace)
    }

    fn on_inbound_bytes(
        &mut self,
        raw: &[u8],
        now_ms: u64,
        out_frames: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        self.rx_bytes += raw.len() as u64;
        if let Err(err) = self.decoder.push_bytes(raw) {
            self.set_phase(SessionPhase::Error, format!("Frame stream error: {err}"), events);
            return;
        }
        loop {
            match self.decoder.next_message() {
                Ok(Some(msg)) => {
                    self.rx_packets += 1;
                    if self.tracing {
                        self.trace.push(PacketTrace::new(false, msg.msg_type, msg.sub_type, &msg.payload));
                    }
                    self.dispatch_message(msg, now_ms, out_frames, events);
                }
                Ok(None) => break,
                Err(err) => {
                    self.set_phase(SessionPhase::Error, format!("Frame decode error: {err}"), events);
                    break;
                }
            }
        }
    }

    fn on_tick(
        &mut self,
        now_ms: u64,
        out_frames: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        // 1. Process delayed [102, 2] -> [102, 3] anti-speedhack challenges (>= 5050 ms)
        while let Some(front) = self.challenges.front() {
            if now_ms.saturating_sub(front.received_ms) >= SPEED_CHALLENGE_SAFE_DELAY_MS {
                let ch = self.challenges.pop_front().unwrap();
                let resp = build_speed_challenge_response(&ch.keys);
                self.queue_msg(&resp, now_ms, out_frames, events);
            } else {
                break;
            }
        }

        // 2. Transmit [101, 1] NetLib keepalive after > 2500 ms idle on an active Zone connection
        if self.encrypted_line
            && !matches!(self.phase, SessionPhase::Disconnected | SessionPhase::Error)
            && now_ms.saturating_sub(self.last_tx_ms) >= IDLE_KEEPALIVE_INTERVAL_MS
        {
            let hb = WireMessage::heartbeat();
            self.queue_msg(&hb, now_ms, out_frames, events);
        }

        // 3. Periodic 1 Hz telemetry snapshot for HUD overlay
        if now_ms.saturating_sub(self.last_telemetry_ms) >= 1_000 {
            self.last_telemetry_ms = now_ms;
            events.push(NetworkEvent::TelemetrySnapshot {
                phase: self.phase,
                rx_packets: self.rx_packets,
                tx_packets: self.tx_packets,
                rx_bytes: self.rx_bytes,
                tx_bytes: self.tx_bytes,
                pending_speed_challenges: self.challenges.len(),
            });
        }
    }
}

/// Future Path C swap target for the clean-room Rust `ZoneServer` (QUIC/TLS or framed modern binary).
pub struct CleanRoomRustAdapter {
    phase: SessionPhase,
}

impl Default for CleanRoomRustAdapter {
    fn default() -> Self {
        Self {
            phase: SessionPhase::Disconnected,
        }
    }
}

impl ProtocolAdapter for CleanRoomRustAdapter {
    fn adapter_name(&self) -> &'static str {
        "CleanRoomRustAdapter (Path C Future Swap Target)"
    }

    fn phase(&self) -> SessionPhase {
        self.phase
    }

    fn uses_encrypted_envelope(&self) -> bool {
        false
    }

    fn take_pending_connect(&mut self) -> Option<(SocketAddr, bool)> {
        None
    }

    fn handle_command(
        &mut self,
        _cmd: ClientCommand,
        _now_ms: u64,
        _out_frames: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        events.push(NetworkEvent::ProtocolWarning {
            message: "CleanRoomRustAdapter is reserved for Phase 2 clean-room ZoneServer migration; use AoP415Adapter for live servers.".into(),
        });
    }

    fn on_inbound_bytes(&mut self, _: &[u8], _: u64, _: &mut Vec<Vec<u8>>, _: &mut Vec<NetworkEvent>) {}
    fn on_tick(&mut self, _: u64, _: &mut Vec<Vec<u8>>, _: &mut Vec<NetworkEvent>) {}
}

/// Drops the current socket and dials `target_addr`; queued `out_frames` then go to the new server.
fn open_connection(
    target_addr: SocketAddr,
    stream: &mut Option<TcpStream>,
    pending_write: &mut VecDeque<Vec<u8>>,
    out_frames: &mut Vec<Vec<u8>>,
    events: &mut Vec<NetworkEvent>,
) {
    *stream = None;
    pending_write.clear();
    match TcpStream::connect_timeout(&target_addr, Duration::from_secs(4)) {
        Ok(sock) => {
            let _ = sock.set_nodelay(true);
            let _ = sock.set_nonblocking(true);
            *stream = Some(sock);
        }
        Err(err) => {
            events.push(NetworkEvent::PhaseChanged {
                phase: SessionPhase::Error,
                detail: format!("TCP connect to {target_addr} failed: {err}"),
            });
            out_frames.clear();
        }
    }
}

/// Handle owned by `SynaptixNetworkBridge` on the Godot main thread (zero mutexes, non-blocking poll).
pub struct NetworkWorkerHandle {
    cmd_tx: SyncSender<ClientCommand>,
    evt_rx: Receiver<NetworkEvent>,
    stop_tx: Sender<()>,
    join_handle: Option<JoinHandle<()>>,
}

impl NetworkWorkerHandle {
    pub fn spawn_aop415() -> Self {
        Self::spawn_with_adapter(Box::new(AoP415Adapter::new()))
    }

    pub fn spawn_with_adapter(adapter: Box<dyn ProtocolAdapter>) -> Self {
        Self::spawn_logged(adapter, None)
    }

    /// As `spawn_with_adapter`; with a log, packets, events and notes go into it.
    pub fn spawn_logged(mut adapter: Box<dyn ProtocolAdapter>, log: Option<Arc<Mutex<NetLog>>>) -> Self {
        adapter.set_tracing(log.is_some());
        let (cmd_tx, cmd_rx) = mpsc::sync_channel::<ClientCommand>(512);
        let (evt_tx, evt_rx) = mpsc::sync_channel::<NetworkEvent>(2048);
        let (stop_tx, stop_rx) = mpsc::channel::<()>();

        let handle = thread::Builder::new()
            .name("synaptix-net-worker".into())
            .spawn(move || {
                let epoch = Instant::now();
                let mut stream: Option<TcpStream> = None;
                let mut rx_scratch = [0u8; 16_384];
                let mut out_frames: Vec<Vec<u8>> = Vec::with_capacity(16);
                let mut pending_write = VecDeque::<Vec<u8>>::new();
                let mut events: Vec<NetworkEvent> = Vec::with_capacity(32);

                loop {
                    if stop_rx.try_recv().is_ok() {
                        break;
                    }
                    let now_ms = epoch.elapsed().as_millis() as u64;

                    while let Ok(cmd) = cmd_rx.try_recv() {
                        let is_disconnect = matches!(cmd, ClientCommand::Disconnect);
                        adapter.handle_command(cmd, now_ms, &mut out_frames, &mut events);
                        if is_disconnect {
                            if let Some(mut log) = log.as_ref().and_then(|l| l.lock().ok()) {
                                log.note("the client closes the connection");
                            }
                            stream = None;
                            pending_write.clear();
                            out_frames.clear();
                        }
                        if let Some((target_addr, _)) = adapter.take_pending_connect() {
                            open_connection(target_addr, &mut stream, &mut pending_write, &mut out_frames, &mut events);
                        }
                        for f in out_frames.drain(..) {
                            pending_write.push_back(f);
                        }
                    }

                    // Non-blocking socket read
                    let mut next_server: Option<SocketAddr> = None;
                    if let Some(sock) = stream.as_mut() {
                        loop {
                            match sock.read(&mut rx_scratch) {
                                Ok(0) => {
                                    events.push(NetworkEvent::PhaseChanged {
                                        phase: SessionPhase::Disconnected,
                                        detail: "Remote server closed TCP connection".into(),
                                    });
                                    stream = None;
                                    break;
                                }
                                Ok(n) => {
                                    adapter.on_inbound_bytes(
                                        &rx_scratch[..n],
                                        now_ms,
                                        &mut out_frames,
                                        &mut events,
                                    );
                                    // The answer may move us on (`[21,8]`): stop reading the old server.
                                    if let Some((target_addr, _)) = adapter.take_pending_connect() {
                                        next_server = Some(target_addr);
                                        break;
                                    }
                                }
                                Err(ref e) if e.kind() == ErrorKind::WouldBlock => break,
                                Err(err) => {
                                    events.push(NetworkEvent::PhaseChanged {
                                        phase: SessionPhase::Error,
                                        detail: format!("TCP read error: {err}"),
                                    });
                                    stream = None;
                                    break;
                                }
                            }
                        }
                    }

                    if let Some(target_addr) = next_server {
                        open_connection(target_addr, &mut stream, &mut pending_write, &mut out_frames, &mut events);
                    }

                    adapter.on_tick(now_ms, &mut out_frames, &mut events);
                    for f in out_frames.drain(..) {
                        pending_write.push_back(f);
                    }

                    // Non-blocking socket flush
                    if let Some(sock) = stream.as_mut() {
                        while let Some(front) = pending_write.pop_front() {
                            match sock.write_all(&front) {
                                Ok(()) => {}
                                Err(ref e) if e.kind() == ErrorKind::WouldBlock => {
                                    pending_write.push_front(front);
                                    break;
                                }
                                Err(err) => {
                                    events.push(NetworkEvent::PhaseChanged {
                                        phase: SessionPhase::Error,
                                        detail: format!("TCP write error: {err}"),
                                    });
                                    stream = None;
                                    pending_write.clear();
                                    break;
                                }
                            }
                        }
                    }

                    if let Some(log) = log.as_ref() {
                        if let Ok(mut log) = log.lock() {
                            // Without a socket nothing was sent; leave those lines out.
                            for p in adapter.take_trace() {
                                if stream.is_some() || !p.sent {
                                    log.packet(&p);
                                }
                            }
                            for ev in &events {
                                log.event(ev);
                            }
                        }
                    }

                    for ev in events.drain(..) {
                        if let Err(TrySendError::Disconnected(_)) = evt_tx.try_send(ev) {
                            return;
                        }
                    }

                    thread::sleep(Duration::from_millis(2));
                }
            })
            .expect("failed to spawn synaptix-net-worker thread");

        Self {
            cmd_tx,
            evt_rx,
            stop_tx,
            join_handle: Some(handle),
        }
    }

    pub fn send_command(&self, cmd: ClientCommand) -> bool {
        self.cmd_tx.try_send(cmd).is_ok()
    }

    pub fn poll_events(&self, max_events: usize) -> Vec<NetworkEvent> {
        let mut out = Vec::with_capacity(max_events.min(64));
        while out.len() < max_events {
            match self.evt_rx.try_recv() {
                Ok(ev) => out.push(ev),
                Err(_) => break,
            }
        }
        out
    }
}

impl Drop for NetworkWorkerHandle {
    fn drop(&mut self) {
        let _ = self.stop_tx.send(());
        if let Some(h) = self.join_handle.take() {
            let _ = h.join();
        }
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn own_movement_is_not_a_remote_actor() {
        let mut adapter = AoP415Adapter::new();
        let (mut out, mut evs) = (Vec::new(), Vec::new());
        let mut chosen = vec![0u8; 14];
        chosen[2..6].copy_from_slice(&77u32.to_le_bytes());
        adapter.on_inbound_bytes(&encode_plain_frame(1, 15, &chosen).unwrap(), 1, &mut out, &mut evs);
        // (sub, payload length, offset of the serial)
        for (sub, len, at) in [(4u8, 17usize, 0usize), (9, 34, 2), (20, 10, 0), (21, 41, 2)] {
            for (serial, actors) in [(77u32, 0usize), (78, 1)] {
                let mut payload = vec![0u8; len];
                payload[at..at + 4].copy_from_slice(&serial.to_le_bytes());
                evs.clear();
                adapter.on_inbound_bytes(&encode_plain_frame(4, sub, &payload).unwrap(), 2, &mut out, &mut evs);
                let moved = evs.iter().filter(|e| matches!(e, super::NetworkEvent::RemoteActorMoved { .. })).count();
                assert_eq!(moved, actors, "[4, {sub}] of {serial}");
            }
        }
        // A monster may carry the same number as our character.
        let mut monster = vec![0u8; 14];
        monster[0..4].copy_from_slice(&77u32.to_le_bytes());
        evs.clear();
        adapter.on_inbound_bytes(&encode_plain_frame(4, 5, &monster).unwrap(), 3, &mut out, &mut evs);
        assert_eq!(evs.len(), 1);
    }

    #[test]
    fn trace_lists_packets_without_keys() {
        let mut adapter = AoP415Adapter::new();
        adapter.set_tracing(true);
        let handoff = DefaultSetHandoff {
            gate_ip: Ipv4Addr::new(127, 0, 0, 1),
            gate_port: 27780,
            account_id: "tester".into(),
            account_serial: 42,
            master_keys: [0x1122_3344, 20, 30, 40],
            world_id: 0,
            personal_serial_echo: 42,
            premium: 1,
            is_adult: false,
            nation_index: 6,
        };
        let (mut out, mut evs) = (Vec::new(), Vec::new());
        adapter.handle_command(
            ClientCommand::ConnectZoneHandoff { handoff: handoff.clone(), protocol_ver: ZONE_PROTOCOL_VER_DEFAULT },
            1_000,
            &mut out,
            &mut evs,
        );
        let trace = adapter.take_trace();
        assert_eq!(trace.len(), 1);
        assert!(trace[0].sent && trace[0].msg_type == 1 && trace[0].body.is_empty());
        assert!(PacketTrace::new(false, 101, 1, &[1, 2, 3, 4]).body.is_empty());
        assert_eq!(PacketTrace::new(false, 5, 2, &[7]).body, vec![7]);
        assert!(PacketTrace::new(false, 5, 2, &[0; 9]).body.is_empty());
        let text = crate::netlog::describe(&NetworkEvent::WorldHandoffReady { handoff }).unwrap();
        assert_eq!(text, "WorldHandoffReady");
        let refused = NetworkEvent::CharacterCreated { ret_code: 3, slot_index: 1 };
        assert_eq!(crate::netlog::describe(&refused).unwrap(), "CharacterCreated ret_code=3 slot_index=1");
    }

    use super::*;
    use crate::frame::calc_code_key;

    #[test]
    fn speed_challenge_waits_full_5050ms_before_responding() {
        let mut adapter = AoP415Adapter::new();
        let server_aes = VcAes::native_server();
        let handoff = DefaultSetHandoff {
            gate_ip: Ipv4Addr::new(127, 0, 0, 1),
            gate_port: 27780,
            account_id: "tester".into(),
            account_serial: 42,
            master_keys: [10, 20, 30, 40],
            world_id: 0,
            personal_serial_echo: 42,
            premium: 1,
            is_adult: false,
            nation_index: 6,
        };

        let mut out = Vec::new();
        let mut evs = Vec::new();
        adapter.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff,
                protocol_ver: ZONE_PROTOCOL_VER_DEFAULT,
            },
            1_000,
            &mut out,
            &mut evs,
        );
        out.clear();

        // Simulate ZoneServer sending [102, 2] SpeedHack challenge at t = 2,000 ms
        let keys = [0x1111_2222u32, 0x3333_4444, 0x5555_6666, 0x7777_8888];
        let mut ch_payload = Vec::new();
        for w in keys {
            ch_payload.extend_from_slice(&w.to_le_bytes());
        }
        let s2c_frame = encode_encrypted_frame(&server_aes, 102, 2, &ch_payload).unwrap();
        adapter.on_inbound_bytes(&s2c_frame, 2_000, &mut out, &mut evs);
        assert!(out.is_empty(), "must NEVER answer [102,2] immediately (< 4500ms kicks SH: XX)");

        // At t = 6,500 ms (4,500 ms elapsed): still must NOT send [102, 3] (only keepalive allowed)
        adapter.on_tick(6_500, &mut out, &mut evs);
        let mut early_dec = FrameStreamDecoder::new_encrypted(server_aes.clone());
        for f in &out {
            early_dec.push_bytes(f).unwrap();
        }
        while let Some(m) = early_dec.next_message().unwrap() {
            assert_eq!(
                (m.msg_type, m.sub_type),
                (msg_type::KEEPALIVE, 1),
                "only [101, 1] keepalive is allowed before 5,050 ms elapsed"
            );
        }
        out.clear();

        // At t = 7,060 ms (5,060 ms elapsed >= 5,050 ms): must emit [102, 3] response!
        adapter.on_tick(7_060, &mut out, &mut evs);
        assert!(!out.is_empty());

        let mut srv_dec = FrameStreamDecoder::new_encrypted(server_aes);
        for f in &out {
            srv_dec.push_bytes(f).unwrap();
        }
        let mut found_102_3 = false;
        while let Some(m) = srv_dec.next_message().unwrap() {
            if m.msg_type == 102 && m.sub_type == 3 {
                let expected = calc_code_key(&keys);
                for (i, w) in expected.iter().enumerate() {
                    let got = u32::from_le_bytes(m.payload[i * 4..(i + 1) * 4].try_into().unwrap());
                    assert_eq!(got, *w);
                }
                found_102_3 = true;
            }
        }
        assert!(found_102_3);
    }

    #[test]
    fn adapter_dispatches_atmosphere_sync_packets() {
        use crate::packets::{
            build_atmosphere_snapshot, build_chip_war_phase_sync, build_weather_state_sync,
            build_world_time_sync, ATMOSPHERE_CONTRACT_VERSION,
        };

        let mut adapter = AoP415Adapter::new();
        let mut out = Vec::new();
        let mut evs = Vec::new();

        let wt = build_world_time_sync(&WorldTimeSync {
            version: ATMOSPHERE_CONTRACT_VERSION,
            day_fraction: 0.25,
            day_length_sec: 6000.0,
            slew: false,
            server_unix_ms: None,
        });
        let ws = build_weather_state_sync(&WeatherStateSync {
            version: ATMOSPHERE_CONTRACT_VERSION,
            state_id: "rain".into(),
            intensity: 0.7,
            transition_sec: 10.0,
            seed: Some(77),
            map_id: Some("mountain_beast".into()),
        });
        let cw = build_chip_war_phase_sync(&ChipWarPhaseSync {
            version: ATMOSPHERE_CONTRACT_VERSION,
            phase: 2,
            progress: 0.5,
            winner_faction: -1,
            map_id: Some("crag_mine".into()),
        });
        let snap = build_atmosphere_snapshot(&AtmosphereSnapshot {
            version: ATMOSPHERE_CONTRACT_VERSION,
            server_unix_ms: None,
            day_fraction: Some(0.5),
            day_length_s: Some(6000.0),
            map_id: Some("crag_mine".into()),
            weather_id: Some("fair".into()),
            intensity: Some(0.0),
            transition_s: Some(5.0),
            seed: None,
            war_phase: Some(0),
            war_progress: Some(0.0),
            war_winner: Some(-1),
        });

        for msg in [wt, ws, cw, snap] {
            let wire = encode_plain_frame(msg.msg_type, msg.sub_type, &msg.payload).unwrap();
            adapter.on_inbound_bytes(&wire, 500, &mut out, &mut evs);
        }

        assert!(evs.iter().any(|e| matches!(e, NetworkEvent::WorldTimeSynced { .. })));
        assert!(evs.iter().any(|e| matches!(e, NetworkEvent::WeatherStateSynced { .. })));
        assert!(evs.iter().any(|e| matches!(e, NetworkEvent::ChipWarPhaseSynced { .. })));
        assert!(evs
            .iter()
            .any(|e| matches!(e, NetworkEvent::AtmosphereSnapshotReceived { .. })));
    }

    #[test]
    fn portal_result_waits_for_the_map() {
        let mut adapter = AoP415Adapter::new();
        let mut out = Vec::new();
        let mut evs = Vec::new();

        // 1. Success [8, 2]: err_code = 0, map_index = 2, start_pos = [100.0, 12.5, -200.0]
        let mut ok_payload = vec![0u8, 2u8];
        ok_payload.extend_from_slice(&100.0f32.to_le_bytes());
        ok_payload.extend_from_slice(&12.5f32.to_le_bytes());
        ok_payload.extend_from_slice(&(-200.0f32).to_le_bytes());
        let ok_wire = encode_plain_frame(msg_type::MAP, 2, &ok_payload).unwrap();
        adapter.on_inbound_bytes(&ok_wire, 1_000, &mut out, &mut evs);

        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::MapPortalMoved { portal } if portal.err_code == 0 && portal.map_index == 2
        )));
        assert!(out.is_empty(), "[3, 1] waits until the game has loaded the map");

        // 2. Failure [8, 2]: err_code = 3 (portal unavailable) must NOT queue [3, 1]
        out.clear();
        evs.clear();
        let err_wire = encode_plain_frame(msg_type::MAP, 2, &[3u8, 0u8]).unwrap();
        adapter.on_inbound_bytes(&err_wire, 1_100, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::MapPortalMoved { portal } if portal.err_code == 3
        )));
        assert!(
            out.is_empty(),
            "failed [8, 2] must not send [3, 1] _new_pos_start_request_clzo"
        );
    }

    #[test]
    fn monsters_and_npcs_reach_the_game() {
        let mut adapter = AoP415Adapter::new();
        let mut out = Vec::new();
        let mut evs = Vec::new();
        for (kind, sub, len) in [(3u8, 16u8, 17usize), (4, 12, 16), (3, 24, 7)] {
            let wire = encode_plain_frame(kind, sub, &vec![0u8; len]).unwrap();
            adapter.on_inbound_bytes(&wire, 500, &mut out, &mut evs);
        }
        let json = serde_json::to_string(&evs).unwrap();
        assert_eq!(json.matches("\"ActorAppeared\":{\"actor\":{\"npc\":").count(), 2, "{json}");
        assert_eq!(json.matches("\"ActorGone\":{\"actor\":{\"npc\":").count(), 1, "{json}");
        assert!(out.is_empty());
    }

    #[test]
    fn s1_capabilities_lobby_itembox_and_unknown_frame_warning() {
        let mut adapter = AoP415Adapter::new();
        let mut out = Vec::new();
        let mut evs = Vec::new();

        // [251, 11] ServerCapabilities golden hex
        let cap_wire = encode_plain_frame(
            msg_type::ATMOSPHERE,
            11,
            &[0x01, 0x00, 0x08, 0x04, 0x00, 0x24, 0x89, 0x01, 0x00],
        )
        .unwrap();
        adapter.on_inbound_bytes(&cap_wire, 100, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::ServerCapabilitiesReceived { capabilities }
                if capabilities.protocol_version == 100_644
                    && capabilities.max_party_size == 8
                    && capabilities.atmosphere_sync()
                    && !capabilities.relic_collection()
        )));

        // [1, 11] CharacterCreated success triggers [1, 8] refresh
        let add_wire = encode_plain_frame(msg_type::SYSTEM, 11, &[0, 1]).unwrap();
        adapter.on_inbound_bytes(&add_wire, 150, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::CharacterCreated { ret_code: 0, slot_index: 1 }
        )));
        assert!(!out.is_empty(), "successful [1, 11] must queue [1, 8] refresh");

        // Unknown frame [99, 1] must emit ProtocolWarning (never silently dropped)
        let unk_wire = encode_plain_frame(99, 1, &[1, 2, 3, 4]).unwrap();
        adapter.on_inbound_bytes(&unk_wire, 200, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::ProtocolWarning { message } if message.contains("[99, 1]")
        )));
    }
}
