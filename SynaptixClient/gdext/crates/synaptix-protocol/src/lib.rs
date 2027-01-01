//! `synaptix-protocol` — Pure-Rust RF Online Age of Patron 4.15 client protocol,
//! `VCAES` AES-192-CBC cipher, 93-byte `DefaultSet.tmp` handoff, `.edf`/`.rfs` data loaders,
//! offline `SynaptixLicense v1` gate, and Path C `ProtocolAdapter` worker.

pub mod actors;
pub mod adapter;
pub mod character;
pub mod default_set;
pub mod edf;
pub mod frame;
pub mod items;
pub mod launch_handoff;
pub mod license_gate;
pub mod netlog;
pub mod packets;
pub mod party;
pub mod systems;
pub mod players;
pub mod vc_aes;

pub use adapter::{
    AoP415Adapter, CleanRoomRustAdapter, ClientCommand, NetworkEvent, NetworkWorkerHandle,
    ProtocolAdapter, SessionPhase,
};
pub use default_set::{DefaultSetError, DefaultSetHandoff, DEFAULT_SET_LEN_415, NATION_INDEX_PH};
pub use edf::{
    decrypt_edf_candidates, load_nd_language_file, load_skill_force_edf_file,
    parse_item_coded_sections, parse_nd_language_payload, parse_record_arrays,
    parse_skill_force_edf_payload, tier_grade_to_required_pt, EdfCipher, EdfError, RfsDirectory,
    SkillForceEdfRecord,
};
pub use frame::{
    calc_code_key, crypt_move_payload_in_place, decrypt_move_payload_in_place,
    encode_encrypted_frame, encode_plain_frame, FrameError, FrameStreamDecoder, LoginCryptKey,
    WireMessage,
};
pub use license_gate::{
    discover_launcher_license_cache_dirs, verify_launcher_signed_cache,
    verify_launcher_signed_cache_at, verify_offline_customer_bundle, verify_startup_license_gate,
    ClientLicenseStatus, LAUNCHER_LICENSE_CACHE_STEM, OFFICIAL_LICENSE_PUBKEY_HEX,
};
pub use packets::{
    AssistBuffEvent, AtmosphereSnapshot, AttackDamageTarget, AuctionEntry, AuctionResult,
    AuctionSearchResult, BaseDownloadInfo, CharacterLobbySlot,
    ChatReceiptInfo, ChipWarPhaseSync, ClassSelectedInfo, CombatAttackResult, CombatResultKind,
    CombineItemResult, CreateCharOutcome, DTradeEvent, DeleteCharOutcome, GestureEvent,
    GuildBattleScoreEvent, GuildEvent, InventoryDownloadResult, InventoryItemSlot,
    ItemBoxAppeared, ItemBoxPickupResult, ItemOpResult, MapPortalMoveResult, MaxVitalsInfo,
    MoneyUpdatedInfo, PartyMemberState, PlayerDied, PlayerGone, PlayerLevelUp, PlayerRevived,
    PostContentResult, PostListEntry, PostResult, QuestEvent, RemoteActorMotion,
    ServerCapabilities, StoreBuyResult, StoreSellResult, TrunkDownloadResult, TrunkEstResult,
    TrunkIoResult, TrunkMoneyResult, WeatherStateSync, WireMode, WorldServerEntry,
    WorldSpecialEvent, WorldTimeSync, ATMOSPHERE_CONTRACT_VERSION, CAP_FLAG_ATMOSPHERE_SYNC,
    CAP_FLAG_RELIC_COLLECTION, CAP_FLAG_STAT_UNCAP32, NATIVE_VER_CHECK_KEY,
    ZONE_PROTOCOL_VER_DEFAULT, ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
};
pub use vc_aes::VcAes;
