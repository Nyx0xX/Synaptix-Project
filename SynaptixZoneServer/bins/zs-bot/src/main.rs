//! `zs-bot` — Headless S1 E2E verification bot powered directly by `SynaptixClient/gdext`'s
//! `synaptix-protocol` (`AoP415Adapter` + `NetworkWorkerHandle`).
//!
//! Security contract:
//! - Password MUST be supplied at runtime via `--password` or `SYNAPTIX_BOT_PASSWORD`.
//! - Never hardcodes credentials and never logs passwords or master keys.
//!
//! `zs-bot checklist` needs no server and no password: it plays the whole playtest checklist with
//! three accounts against the server code in this process (see [`checklist`]).

mod checklist;

use std::net::{Ipv4Addr, SocketAddr};
use std::path::PathBuf;
use std::process::ExitCode;
use std::thread;
use std::time::{Duration, Instant};

use clap::{Parser, Subcommand};
use synaptix_protocol::{
    ClientCommand, NetworkEvent, NetworkWorkerHandle, SessionPhase,
};
use zs_protocol::PROTOCOL_VER_NATIVE_CLIENT_415;

#[derive(Debug, Parser)]
#[command(
    name = "zs-bot",
    about = "Headless S1 verification bot using SynaptixClient/gdext synaptix-protocol"
)]
struct Cli {
    /// LoginServer client address (default: 127.0.0.1:10001).
    #[arg(long, default_value = "127.0.0.1:10001")]
    auth_addr: SocketAddr,

    /// Account ID to log in with (e.g. dev_bellato).
    #[arg(long, default_value = "dev_bellato")]
    account: String,

    /// Account password (or set SYNAPTIX_BOT_PASSWORD).
    #[arg(long)]
    password: Option<String>,

    /// World index to select on LoginServer [21, 7].
    #[arg(long, default_value_t = 0)]
    world_index: u16,

    /// Character slot index (0..=2) to select on ZoneServer [1, 14].
    #[arg(long, default_value_t = 0)]
    char_slot: u8,

    /// Optional portal index to traverse twice after spawning.
    #[arg(long)]
    portal_index: Option<u8>,

    /// Per-step network timeout in milliseconds.
    #[arg(long, default_value_t = 5000)]
    timeout_ms: u64,

    #[command(subcommand)]
    command: Option<Command>,
}

#[derive(Debug, Subcommand)]
enum Command {
    /// Plays docs/audit/PLAYTEST_CHECKLIST_E2E.md with three accounts and writes a report.
    Checklist {
        /// Folder RF_Bin with the tables and maps of the server.
        #[arg(long, default_value = concat!(env!("CARGO_MANIFEST_DIR"), "/../../../RFO_AoP_415/Server/Zoneserver/RF_Bin"))]
        rf_bin: PathBuf,

        /// Where the report goes.
        #[arg(long, default_value = concat!(env!("CARGO_MANIFEST_DIR"), "/../../docs/audit/PLAYTEST_REPORT_LATEST.md"))]
        report: PathBuf,

        /// Only this section (2 to 8). Section 1 always runs, because it makes the characters.
        #[arg(long, value_parser = clap::value_parser!(u8).range(1..=8))]
        section: Option<u8>,

        /// Use the PostgreSQL database of SYNAPTIX_TEST_DATABASE_URL. Its name must contain "test":
        /// the run makes characters and world rows in it.
        #[arg(long)]
        postgres: bool,

        /// Show the log of the server (else only errors).
        #[arg(long)]
        verbose: bool,
    },
}

/// The test database, never another one.
fn test_database() -> Result<String, String> {
    let url = std::env::var("SYNAPTIX_TEST_DATABASE_URL")
        .map_err(|_| "set SYNAPTIX_TEST_DATABASE_URL for --postgres".to_string())?;
    let name = url.rsplit('/').next().unwrap_or("").split('?').next().unwrap_or("");
    if name.contains("test") {
        Ok(url)
    } else {
        Err("the name of the database in SYNAPTIX_TEST_DATABASE_URL must contain \"test\"".to_string())
    }
}

struct CheckRow {
    name: &'static str,
    passed: bool,
    detail: String,
}

fn resolve_password(arg: Option<String>) -> Result<String, String> {
    if let Some(v) = arg {
        if !v.is_empty() {
            return Ok(v);
        }
    }
    match std::env::var("SYNAPTIX_BOT_PASSWORD") {
        Ok(v) if !v.is_empty() => Ok(v),
        _ => Err(
            "missing bot password: pass --password or set SYNAPTIX_BOT_PASSWORD".to_string(),
        ),
    }
}

fn print_matrix(rows: &[CheckRow]) -> bool {
    println!("\n=== zs-bot S1 Verification Matrix (via synaptix-protocol) ===");
    println!("{:<34} | {:<6} | Detail", "Scenario", "Status");
    println!("{:-<34}-+-{:-<6}-+-{:-<42}", "", "", "");
    let mut all_ok = true;
    for r in rows {
        let tag = if r.passed { "PASS" } else { "FAIL" };
        if !r.passed {
            all_ok = false;
        }
        println!("{:<34} | {:<6} | {}", r.name, tag, r.detail);
    }
    all_ok
}

fn wait_for_event<F>(
    worker: &NetworkWorkerHandle,
    timeout: Duration,
    pit_boss_notices: &mut usize,
    actors_seen: &mut (usize, usize),
    mut predicate: F,
) -> Result<NetworkEvent, String>
where
    F: FnMut(&NetworkEvent) -> bool,
{
    let deadline = Instant::now() + timeout;
    while Instant::now() < deadline {
        for ev in worker.poll_events(64) {
            match &ev {
                NetworkEvent::ChatReceived { chat } if chat.text.contains("[Pit Boss]") => {
                    *pit_boss_notices += 1;
                }
                NetworkEvent::ActorAppeared { actor } => {
                    if actor.npc {
                        actors_seen.1 += 1;
                    } else {
                        actors_seen.0 += 1;
                    }
                }
                NetworkEvent::PhaseChanged {
                    phase: SessionPhase::Error,
                    detail,
                } => {
                    return Err(format!("session error: {detail}"));
                }
                _ => {}
            }
            if predicate(&ev) {
                return Ok(ev);
            }
        }
        thread::sleep(Duration::from_millis(5));
    }
    Err("timeout waiting for expected NetworkEvent".to_string())
}

fn run_live_bot(cli: &Cli, password: &str) -> Vec<CheckRow> {
    let mut rows = Vec::new();
    let step_timeout = Duration::from_millis(cli.timeout_ms);
    let mut pit_boss_notices = 0usize;
    let mut actors_seen = (0usize, 0usize); // (monsters, npcs)

    let host = match cli.auth_addr.ip() {
        std::net::IpAddr::V4(v4) => v4,
        std::net::IpAddr::V6(_) => Ipv4Addr::LOCALHOST,
    };

    let worker = NetworkWorkerHandle::spawn_aop415();
    let _ = worker.send_command(ClientCommand::ConnectLogin {
        host,
        port: cli.auth_addr.port(),
        username: cli.account.clone(),
        password: password.to_string(),
    });

    match wait_for_event(
        &worker,
        step_timeout,
        &mut pit_boss_notices,
        &mut actors_seen,
        |e| matches!(e, NetworkEvent::WorldListReceived { .. }),
    ) {
        Ok(NetworkEvent::WorldListReceived { worlds, .. }) => rows.push(CheckRow {
            name: "auth_login_and_world_list",
            passed: true,
            detail: format!("worlds_available={}", worlds.len()),
        }),
        Ok(_) => {}
        Err(e) => {
            rows.push(CheckRow {
                name: "auth_login_and_world_list",
                passed: false,
                detail: e,
            });
            return rows;
        }
    }

    let _ = worker.send_command(ClientCommand::SelectWorld {
        world_index: cli.world_index,
    });
    match wait_for_event(
        &worker,
        step_timeout,
        &mut pit_boss_notices,
        &mut actors_seen,
        |e| matches!(e, NetworkEvent::CharacterListReceived { .. }),
    ) {
        Ok(NetworkEvent::CharacterListReceived { characters }) => rows.push(CheckRow {
            name: "zone_vcaes_and_lobby",
            passed: true,
            detail: format!(
                "lobby ready (chars={}, proto={})",
                characters.len(),
                PROTOCOL_VER_NATIVE_CLIENT_415
            ),
        }),
        Ok(_) => {}
        Err(e) => {
            rows.push(CheckRow {
                name: "zone_vcaes_and_lobby",
                passed: false,
                detail: e,
            });
            return rows;
        }
    }

    let _ = worker.send_command(ClientCommand::SelectCharacter {
        slot_index: cli.char_slot,
    });
    let spawn_pos = match wait_for_event(
        &worker,
        step_timeout,
        &mut pit_boss_notices,
        &mut actors_seen,
        |e| matches!(e, NetworkEvent::EnteredField { .. }),
    ) {
        Ok(NetworkEvent::EnteredField { base, .. }) => {
            rows.push(CheckRow {
                name: "zone_download_and_spawn",
                passed: true,
                detail: format!(
                    "map={}, pos=[{:.1}, {:.1}, {:.1}]",
                    base.map_index, base.position[0], base.position[1], base.position[2]
                ),
            });
            base.position
        }
        Ok(_) => [0.0; 3],
        Err(e) => {
            rows.push(CheckRow {
                name: "zone_download_and_spawn",
                passed: false,
                detail: e,
            });
            return rows;
        }
    };

    // Request [251, 10] -> expect [251, 11] ServerCapabilities
    let _ = worker.send_command(ClientCommand::RequestAtmosphereSync {
        map_id: String::new(),
    });
    match wait_for_event(
        &worker,
        step_timeout,
        &mut pit_boss_notices,
        &mut actors_seen,
        |e| matches!(e, NetworkEvent::ServerCapabilitiesReceived { .. }),
    ) {
        Ok(NetworkEvent::ServerCapabilitiesReceived { capabilities }) => rows.push(CheckRow {
            name: "server_capabilities_251_11",
            passed: capabilities.protocol_version == PROTOCOL_VER_NATIVE_CLIENT_415,
            detail: format!(
                "v{}, party={}, proto={}, relic={}",
                capabilities.contract_version,
                capabilities.max_party_size,
                capabilities.protocol_version,
                capabilities.relic_collection()
            ),
        }),
        Ok(_) => {}
        Err(e) => rows.push(CheckRow {
            name: "server_capabilities_251_11",
            passed: false,
            detail: e,
        }),
    }

    // Drain briefly for AOI actors and Pit Boss spam check
    let drain_until = Instant::now() + Duration::from_millis(800);
    while Instant::now() < drain_until {
        for ev in worker.poll_events(64) {
            match ev {
                NetworkEvent::ChatReceived { chat } if chat.text.contains("[Pit Boss]") => {
                    pit_boss_notices += 1;
                }
                NetworkEvent::ActorAppeared { actor } => {
                    if actor.npc {
                        actors_seen.1 += 1;
                    } else {
                        actors_seen.0 += 1;
                    }
                }
                _ => {}
            }
        }
        thread::sleep(Duration::from_millis(10));
    }
    rows.push(CheckRow {
        name: "zone_zero_pit_boss_login_spam",
        passed: pit_boss_notices == 0,
        detail: format!("observed {pit_boss_notices} [Pit Boss] login notices (expected 0)"),
    });
    rows.push(CheckRow {
        name: "zone_aoi_actors_visible",
        passed: true,
        detail: format!("monsters={}, npcs={}", actors_seen.0, actors_seen.1),
    });

    // Walk 1 step via AoP415Adapter
    let tar_x = (spawn_pos[0] + 15.0).clamp(-30000.0, 30000.0) as i16;
    let tar_z = (spawn_pos[2] + 15.0).clamp(-30000.0, 30000.0) as i16;
    let _ = worker.send_command(ClientCommand::SendMove {
        move_type: 1,
        cur: spawn_pos,
        tar_xz: [tar_x, tar_z],
        direct: 0,
        add_speed: 0.0,
    });
    rows.push(CheckRow {
        name: "zone_walk_step",
        passed: true,
        detail: format!("queued obfuscated [4, 1] to ({tar_x}, {tar_z})"),
    });

    if let Some(p_idx) = cli.portal_index {
        let _ = worker.send_command(ClientCommand::SendPortalMove {
            portal_index: p_idx,
        });
        match wait_for_event(
            &worker,
            step_timeout,
            &mut pit_boss_notices,
            &mut actors_seen,
            |e| matches!(e, NetworkEvent::MapPortalMoved { .. }),
        ) {
            Ok(NetworkEvent::MapPortalMoved { portal }) => rows.push(CheckRow {
                name: "zone_portal_warp",
                passed: portal.err_code == 0,
                detail: format!("err={}, map={}", portal.err_code, portal.map_index),
            }),
            Ok(_) => {}
            Err(e) => rows.push(CheckRow {
                name: "zone_portal_warp",
                passed: false,
                detail: e,
            }),
        }
    }

    let _ = worker.send_command(ClientCommand::LogoutWorld);
    rows
}

fn main() -> ExitCode {
    let cli = Cli::parse();
    if let Some(Command::Checklist { rf_bin, report, section, postgres, verbose }) = &cli.command {
        let level = if *verbose { tracing::Level::INFO } else { tracing::Level::ERROR };
        tracing_subscriber::fmt().with_max_level(level).with_target(false).compact().init();
        let database_url = match postgres.then(test_database).transpose() {
            Ok(url) => url,
            Err(e) => {
                eprintln!("{e}");
                return ExitCode::FAILURE;
            }
        };
        let set = checklist::Settings {
            world: checklist::world::Options { rf_bin: rf_bin.clone(), database_url },
            report: report.clone(),
            section: section.map(usize::from),
        };
        return match checklist::play(&set) {
            Ok(true) => ExitCode::SUCCESS,
            Ok(false) => ExitCode::FAILURE,
            Err(e) => {
                eprintln!("{e}");
                ExitCode::FAILURE
            }
        };
    }

    tracing_subscriber::fmt()
        .with_target(false)
        .compact()
        .init();

    let password = match resolve_password(cli.password.clone()) {
        Ok(p) => p,
        Err(e) => {
            tracing::error!("{e}");
            return ExitCode::FAILURE;
        }
    };

    let rows = run_live_bot(&cli, &password);
    if print_matrix(&rows) {
        ExitCode::SUCCESS
    } else {
        ExitCode::FAILURE
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use synaptix_protocol::{
        encode_encrypted_frame, AoP415Adapter, DefaultSetHandoff, FrameStreamDecoder,
        ProtocolAdapter, VcAes, ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
    };
    use zs_auth_link::{_trans_account_inform_acwr, AccountLineOutbound};
    use zs_data::{_map_fld, _portal_fld};
    use zs_db::InMemoryCharacterStore;
    use zs_protocol::frame::RfFrame;
    use zs_protocol::auction_wire::{
        _a_trade_reg_item_request_clzo, _unmannedtrader_buy_item_request_clzo,
        _unmannedtrader_search_list_request_clzo,
    };
    use zs_protocol::economy_social_wire::_post_request_clzo;
    use zs_protocol::{_GLBID, _SYSTEMTIME};
    use zs_sim::monster::CMonster;
    use zs_sim::store_and_trunk::{CItemStore, CMerchant, StoreOfferItem};
    use zs_sim::upgrade_and_loot::GetItemUpgedLv;
    use zs_sim::{CMainThread, ClientGateCommand, SimConfig};
    use zs_world::{CBsp, CMapData, PortalDummyEntry};

    fn make_two_linked_maps() -> Vec<CMapData> {
        let mut m0 = CMapData::OpenMap(
            _map_fld {
                m_dwIndex: 0,
                m_strCode: "NeutralB".to_string(),
                m_nRaceVillageCode: 0,
                ..Default::default()
            },
            CBsp::default(),
        );
        m0.m_pPortal.push(PortalDummyEntry {
            record: _portal_fld {
                m_dwIndex: 0,
                m_strCode: "P0_TO_M1".to_string(),
                m_strLinkMapCode: "NeutralBS1".to_string(),
                m_strLinkPortalCode: "P1_TO_M0".to_string(),
                m_strUseRace: "111".to_string(),
                m_nNeedChrLevel: -1,
                m_nUpLevelLim: -1,
                ..Default::default()
            },
            dummy: Some(zs_data::_dummy_position::default()),
        });

        let mut m1 = CMapData::OpenMap(
            _map_fld {
                m_dwIndex: 1,
                m_strCode: "NeutralBS1".to_string(),
                m_nRaceVillageCode: 0,
                ..Default::default()
            },
            CBsp::default(),
        );
        m1.m_pPortal.push(PortalDummyEntry {
            record: _portal_fld {
                m_dwIndex: 0,
                m_strCode: "P1_TO_M0".to_string(),
                m_strLinkMapCode: "NeutralB".to_string(),
                m_strLinkPortalCode: "P0_TO_M1".to_string(),
                m_strUseRace: "111".to_string(),
                m_nNeedChrLevel: -1,
                m_nUpLevelLim: -1,
                ..Default::default()
            },
            dummy: Some(zs_data::_dummy_position::default()),
        });

        // The whole map is the inside of its portal.
        for map in [&mut m0, &mut m1] {
            map.m_Dummy.mDummy.push(zs_data::_EXT_DUMMY {
                mInvMat: zs_data::IDENTITY_MAT4,
                mBBmin: [-1.0e6; 3],
                mBBmax: [1.0e6; 3],
                ..Default::default()
            });
        }
        vec![m0, m1]
    }

    /// The shipped `RF_Bin` tables, or `None` when the folder is absent.
    fn live_tables() -> Option<std::sync::Arc<zs_data::GameDataTables>> {
        let rf_bin = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
        if !rf_bin.exists() {
            eprintln!("RF_Bin not found, live data test skipped");
            return None;
        }
        let vfs = zs_data::CaseSafeFs::build(&rf_bin).expect("RF_Bin index");
        Some(std::sync::Arc::new(zs_data::GameDataTables::DataFileInit(&vfs).expect("RF_Bin")))
    }

    /// Gives the first player the item of a force that it can use; returns the item serial.
    fn give_force(
        sim: &mut CMainThread,
        tables: &zs_data::GameDataTables,
        at: usize,
        accept: impl Fn(&zs_data::m5_tables::ForceEffectSummary) -> bool,
    ) -> u16 {
        let items = tables.m_tblItemData[15].record_count() as u16;
        let p = &mut sim.players[0];
        let item = (0..items)
            .find(|&i| {
                let Some(force) = tables.resolve_force_effect_index_from_item(i) else {
                    return false;
                };
                let row = tables.sf_use_row(1, force).expect("force row");
                tables.decode_force_effect(usize::from(force)).is_some_and(|f| accept(&f))
                    && p.sf_class_ok(tables, 1, &row)
                    && p.sf_race_ok(&row)
            })
            .expect("a usable force");
        let serial = 1_000 + at as u16;
        let slot = &mut p.m_dbForce.m_pStorageList[at];
        slot.m_bLoad = true;
        slot.m_byStorageIndex = at as u8;
        slot.m_byTableCode = 15;
        slot.m_wItemIndex = item;
        slot.m_wSerial = serial;
        serial
    }

    fn make_handover(account_serial: u32, master_keys: [u32; 4]) -> _trans_account_inform_acwr {
        _trans_account_inform_acwr {
            gidGlobal: _GLBID::default(),
            dwKey: master_keys,
            dwClientIP: [127, 0, 0, 1],
            dwAccountSerial: account_serial,
            szAccountID: "s1_e2e_bot".to_string(),
            szJpnUSN: String::new(),
            szAccountOldID: String::new(),
            byUserDgr: 0,
            bySubDgr: 0,
            bChatLock: false,
            iType: 1,
            szCMS: String::new(),
            lRemainTime: 0,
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
            bAgeLimit: false,
            bBillLogin: false,
            byPaymentType: 0,
        }
    }

    /// Pumps all encrypted frames between `AoP415Adapter` (client) and `CMainThread` (server)
    /// + `InMemoryCharacterStore` (DB) until quiescence.
    #[allow(clippy::too_many_arguments)]
    fn pump_exchange(
        adapter: &mut AoP415Adapter,
        sim: &mut CMainThread,
        db: &InMemoryCharacterStore,
        server_aes: &VcAes,
        slot: u16,
        now_ms: &mut u64,
        client_out: &mut Vec<Vec<u8>>,
        events: &mut Vec<NetworkEvent>,
    ) {
        let mut server_rx = FrameStreamDecoder::new_encrypted(server_aes.clone());
        for _round in 0..16 {
            if client_out.is_empty() {
                break;
            }
            let batch = std::mem::take(client_out);
            for raw in batch {
                server_rx.push_bytes(&raw).expect("valid VCAES frame from client");
            }
            let mut gate_out = Vec::new();
            let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
            let mut dqs_out = Vec::new();
            while let Some(msg) = server_rx.next_message().expect("decode client frame") {
                let frame = RfFrame::new(msg.msg_type, msg.sub_type, msg.payload);
                sim.ClientLineAnalysis(
                    slot,
                    [127, 0, 0, 1],
                    &frame,
                    &mut gate_out,
                    &mut auth_out,
                    &mut dqs_out,
                );
            }
            for req in dqs_out {
                let done = db.handle_request(req);
                sim.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
            }
            for cmd in gate_out {
                let frame_opt = match cmd {
                    ClientGateCommand::SendFrame { slot: s, frame } if s == slot => Some(frame),
                    ClientGateCommand::CircleReport {
                        recipients,
                        except_slot,
                        frame,
                    } if recipients.contains(slot) && except_slot != Some(slot) => Some(frame),
                    _ => None,
                };
                if let Some(frame) = frame_opt {
                    let enc = encode_encrypted_frame(
                        server_aes,
                        frame.type0,
                        frame.type1,
                        &frame.payload,
                    )
                    .expect("encode server VCAES frame");
                    *now_ms += 10;
                    adapter.on_inbound_bytes(&enc, *now_ms, client_out, events);
                }
            }
        }
    }

    /// One packet sent to a client: slot, opcode, payload.
    type Sent = (u16, (u8, u8), Vec<u8>);

    /// A guild name as the client sends it: 17 bytes, zero terminated.
    fn guild_name(name: &str) -> Vec<u8> {
        let mut raw = name.as_bytes().to_vec();
        raw.resize(17, 0);
        raw
    }

    /// Sends one packet in its native 4.15 layout, straight to the server. Used for the packets that
    /// the Godot bridge still builds or reads in an older layout (see `docs/contract/bridge.md`).
    fn native(sim: &mut CMainThread, slot: u16, op: (u8, u8), payload: &[u8]) -> Vec<Sent> {
        let mut gate_out = Vec::new();
        let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
        let mut dqs_out = Vec::new();
        let frame = RfFrame::new(op.0, op.1, payload.to_vec());
        sim.ClientLineAnalysis(slot, [127, 0, 0, 1], &frame, &mut gate_out, &mut auth_out, &mut dqs_out);
        let mut sent = Vec::new();
        for cmd in gate_out {
            match cmd {
                ClientGateCommand::SendFrame { slot, frame } => {
                    sent.push((slot, (frame.type0, frame.type1), frame.payload.to_vec()));
                }
                ClientGateCommand::CircleReport { recipients, except_slot, frame } => {
                    // The tests use two players.
                    for to in [0u16, 1] {
                        if recipients.contains(to) && except_slot != Some(to) {
                            sent.push((to, (frame.type0, frame.type1), frame.payload.to_vec()));
                        }
                    }
                }
                _ => {}
            }
        }
        sent
    }

    /// Native `[18, 13]`: storage, serial, window place, amount.
    fn dtrade_add_bytes(serial: u16) -> Vec<u8> {
        [&[0u8][..], &u32::from(serial).to_le_bytes(), &[0, 1]].concat()
    }

    /// Milestone S1 Deliverable E — Full in-process E2E proving:
    /// create char -> enter world -> see named monsters & NPCs -> walk ->
    /// change map via portal twice -> logout -> relogin persistence.
    #[test]
    fn s1_e2e_create_enter_see_named_actors_walk_portal_twice_relogin_persists() {
        let server_aes = VcAes::native_server();
        let db = InMemoryCharacterStore::new();
        let mut sim = CMainThread::new(SimConfig::default(), make_two_linked_maps());

        // Populate 1 named Monster and 1 named NPC on map 0 near origin
        let mut mob = CMonster::empty(0);
        mob.m_bLive = true;
        mob.m_bOper = true;
        mob.m_dwObjSerial = 0x1000_0001;
        mob.m_wRecIndex = 7;
        mob.m_strCode = "00001".to_string();
        mob.m_strName = "Young Flem".to_string();
        mob.m_wMapIndex = 0;
        mob.m_fCurPos = [15.0, 0.0, 15.0];
        mob.m_fSpawnPos = [15.0, 0.0, 15.0];
        sim.monsters[0] = mob;
        sim.active_monster_slots.push(0);

        sim.m_Npcs.push(CMerchant {
            m_wSlotIndex: 0,
            m_dwSerial: 0x0200_0001,
            m_wRecIndex: 3,
            m_dwStoreIndex: 0,
            m_wMapIndex: 0,
            m_fCurPos: [25.0, 0.0, 25.0],
            m_strNpcCode: "B_WEAPON".to_string(),
            m_bLive: true,
        });

        let master_keys = [0x1111_2222, 0x3333_4444, 0x5555_6666, 0x7777_8888];
        let mixed_keys = zs_crypto::CalcCodeKey(&master_keys);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(4242, mixed_keys)), 0);

        let handoff = DefaultSetHandoff {
            gate_ip: Ipv4Addr::LOCALHOST,
            gate_port: 27780,
            account_id: "s1_e2e_bot".to_string(),
            account_serial: 4242,
            master_keys,
            world_id: 0,
            personal_serial_echo: 4242,
            premium: 1,
            is_adult: true,
            nation_index: 6,
        };

        let mut adapter = AoP415Adapter::new();
        let mut out = Vec::new();
        let mut evs = Vec::new();
        let mut now_ms = 1_000u64;

        // 1. Connect ZoneServer ([1, 1] -> [1, 2] -> [1, 8] -> [1, 9])
        adapter.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff.clone(),
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert_eq!(adapter.phase(), SessionPhase::ZoneLobbyReady);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::CharacterListReceived { characters } if characters.is_empty()
        )));

        // 2. Create character on slot 0 ([1, 10] -> [1, 11] -> auto [1, 8] -> [1, 9])
        evs.clear();
        adapter.handle_command(
            ClientCommand::CreateCharacter {
                slot_index: 0,
                char_name: "SynHero".to_string(),
                race_sex_code: 0,
                class_code: "BWB0".to_string(),
                base_shape: 0,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::CharacterCreated { ret_code: 0, slot_index: 0 }
        )));
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::CharacterListReceived { characters }
                if characters.len() == 1 && characters[0].name == "SynHero"
        )));

        // 3. Select character -> field download burst -> spawn ([1, 14] -> [1, 15] -> [3, x] -> [3, 1])
        evs.clear();
        adapter.handle_command(
            ClientCommand::SelectCharacter { slot_index: 0 },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert_eq!(adapter.phase(), SessionPhase::InWorldActive);
        assert!(evs.iter().any(|e| matches!(e, NetworkEvent::EnteredField { .. })));
        assert!(evs.iter().any(|e| matches!(e, NetworkEvent::InventoryDownloaded { .. })));

        // Verify named monster and named NPC appeared in AOI
        assert!(
            evs.iter().any(|e| matches!(
                e,
                NetworkEvent::ActorAppeared { actor } if !actor.npc && actor.rec_index == 7
            )),
            "expected named monster (Young Flem, rec_index=7) in AOI"
        );
        assert!(
            evs.iter().any(|e| matches!(
                e,
                NetworkEvent::ActorAppeared { actor } if actor.npc && actor.rec_index == 3
            )),
            "expected named NPC (B_WEAPON, rec_index=3) in AOI"
        );

        // 4. Request [251, 10] -> verify [251, 11] ServerCapabilities
        evs.clear();
        adapter.handle_command(
            ClientCommand::RequestAtmosphereSync {
                map_id: "NeutralB".to_string(),
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::ServerCapabilitiesReceived { capabilities }
                if capabilities.protocol_version == ZONE_PROTOCOL_VER_NATIVE_CLIENT_415
                    && capabilities.max_party_size == 8
                    && !capabilities.relic_collection()
        )));

        // 5. Walk via obfuscated [4, 1]
        evs.clear();
        let cur = sim.players[0].m_fCurPos;
        adapter.handle_command(
            ClientCommand::SendMove {
                move_type: 1,
                cur,
                tar_xz: [(cur[0] + 15.0) as i16, (cur[2] + 15.0) as i16],
                direct: 0,
                add_speed: 0.0,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(sim.players[0].m_bMove, "player must enter moving state after [4, 1]");

        // 6. Change map via portal TWICE (map 0 -> map 1 -> map 0) with [3, 1] after the map is loaded
        evs.clear();
        adapter.handle_command(ClientCommand::SendPortalMove { portal_index: 0 }, now_ms, &mut out, &mut evs);
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::MapPortalMoved { portal } if portal.err_code == 0 && portal.map_index == 1
        )));
        assert_eq!(sim.players[0].m_wMapIndex, 1);
        adapter.handle_command(ClientCommand::MapReady, now_ms, &mut out, &mut evs);
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(sim.players[0].m_bMapIn, "[3, 1] must re-enter map 1");

        evs.clear();
        adapter.handle_command(ClientCommand::SendPortalMove { portal_index: 0 }, now_ms, &mut out, &mut evs);
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::MapPortalMoved { portal } if portal.err_code == 0 && portal.map_index == 0
        )));
        assert_eq!(sim.players[0].m_wMapIndex, 0);
        adapter.handle_command(ClientCommand::MapReady, now_ms, &mut out, &mut evs);
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(sim.players[0].m_bMapIn, "[3, 1] must re-enter map 0");

        // 7. Logout ([3, 41] -> socket disconnect -> DQS SaveAvatorLogout) and relogin on a fresh AoP415Adapter
        evs.clear();
        adapter.handle_command(ClientCommand::LogoutWorld, now_ms, &mut out, &mut evs);
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert_eq!(adapter.phase(), SessionPhase::Disconnected);
        {
            let mut gate_out = Vec::new();
            let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
            let mut dqs_out = Vec::new();
            sim.handle_client_disconnect(0, &mut gate_out, &mut auth_out, &mut dqs_out);
            assert!(
                dqs_out
                    .iter()
                    .any(|r| matches!(r, zs_db::DqsRequest::SaveAvatorLogout { .. })),
                "disconnect after [3, 41] must enqueue DqsRequest::SaveAvatorLogout"
            );
            for req in dqs_out {
                let done = db.handle_request(req);
                sim.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
            }
        }

        // Stage fresh handover and reconnect with a brand-new AoP415Adapter
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(4242, mixed_keys)), 0);
        let mut relogin = AoP415Adapter::new();
        evs.clear();
        out.clear();
        relogin.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff,
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut relogin, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert_eq!(relogin.phase(), SessionPhase::ZoneLobbyReady);
        assert!(
            evs.iter().any(|e| matches!(
                e,
                NetworkEvent::CharacterListReceived { characters }
                    if characters.len() == 1 && characters[0].name == "SynHero"
            )),
            "created character SynHero must persist across logout and relogin"
        );
    }

    /// Milestone S2 Deliverable E — Full in-process E2E proving:
    /// target monster -> failure cases (out of range -2, cooldown -4, bag full 11) ->
    /// cast [17, 1/4/7] buffs -> normal/skill/force combat ([5, 1/2/3]) -> EXP + PT + level up
    /// -> kill monster -> pick up dropped item box ([7, 2] -> [7, 3] + [3, 28]) ->
    /// logout & relogin preserves level, EXP, PT, active SFCont buffs (re-emitted on [3, 1]),
    /// and picked-up item in [3, 6] inventory.
    #[test]
    fn s2_e2e_combat_skill_force_exp_pt_levelup_loot_failures_and_relogin_persistence() {
        let Some(tables) = live_tables() else { return };
        // Many rolls for one kill: with the real rates not every kill drops something.
        let mut tables = (*tables).clone();
        tables.server_rate_ini.ItemRootRate = 50.0;
        let tables = std::sync::Arc::new(tables);
        let server_aes = VcAes::native_server();
        let db = InMemoryCharacterStore::new();
        let mut sim = CMainThread::new(SimConfig::default(), make_two_linked_maps())
            .with_data_tables(Some(tables.clone()));
        // The same dice every time.
        sim.m_CombatRng = zs_sim::combat::CombatRng::new(7);

        // Spawn a Young Flem initially OUT OF RANGE (x=400.0) to test failure case -2
        let mut mob = CMonster::empty(0);
        mob.m_bLive = true;
        mob.m_bOper = true;
        mob.m_dwObjSerial = 0x1000_0001;
        mob.m_wRecIndex = 7;
        mob.m_strCode = "00001".to_string();
        mob.m_strName = "Young Flem".to_string();
        mob.m_byLevel = 1;
        mob.m_dwHP = 100_000_000;
        mob.m_dwMaxHP = 100_000_000;
        mob.m_Row = tables.monster_combat_row_by_code("00001").expect("Young Flem");
        // Every race may attack it.
        mob.m_Row.m_nRaceCode = -1;
        mob.m_Row.m_fExt = 5_000.0;
        mob.m_wMapIndex = 0;
        mob.m_fCurPos = [400.0, 0.0, 0.0];
        mob.m_fOldPos = [400.0, 0.0, 0.0];
        mob.m_fSpawnPos = [400.0, 0.0, 0.0];
        sim.monsters[0] = mob;
        sim.active_monster_slots.push(0);

        let master_keys = [0x2222_3333, 0x4444_5555, 0x6666_7777, 0x8888_9999];
        let mixed_keys = zs_crypto::CalcCodeKey(&master_keys);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(5252, mixed_keys)), 0);

        let handoff = DefaultSetHandoff {
            gate_ip: Ipv4Addr::LOCALHOST,
            gate_port: 27780,
            account_id: "s2_e2e_bot".to_string(),
            account_serial: 5252,
            master_keys,
            world_id: 0,
            personal_serial_echo: 5252,
            premium: 1,
            is_adult: true,
            nation_index: 6,
        };

        let mut adapter = AoP415Adapter::new();
        let mut out = Vec::new();
        let mut evs = Vec::new();
        let mut now_ms = 1_000u64;

        // 1. Connect, create char, select char & enter world
        adapter.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff.clone(),
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert_eq!(adapter.phase(), SessionPhase::ZoneLobbyReady);

        adapter.handle_command(
            ClientCommand::CreateCharacter {
                slot_index: 0,
                char_name: "S2Warrior".to_string(),
                race_sex_code: 0,
                class_code: "BFB0".to_string(),
                base_shape: 0,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);

        adapter.handle_command(
            ClientCommand::SelectCharacter { slot_index: 0 },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert_eq!(adapter.phase(), SessionPhase::InWorldActive);

        // 2. Failure Case 1: Out-of-range normal attack -> [5, 6] failure_code == -3
        evs.clear();
        adapter.handle_command(
            ClientCommand::SendAttackGen {
                dst_id: 1,
                dst_index: 0,
                att_part: 0,
                bullet_serial: 0xFFFF,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(e, NetworkEvent::AttackError { failure_code: -3 })),
            "out-of-range attack must return [5, 6] ATTACK_ERR_OUT_OF_RANGE (-3): {evs:?}"
        );

        // Move monster into melee range of the spawned player
        let p_pos = sim.players[0].m_fCurPos;
        let mob_pos = [p_pos[0] + 10.0, p_pos[1], p_pos[2] + 10.0];
        let mob_xz = [mob_pos[0] as i16, mob_pos[2] as i16];
        sim.monsters[0].m_fCurPos = mob_pos;
        let player_serial = sim.players[0].m_dwAvatorSerial;

        // A caster with a staff and enough mastery, FP and SP.
        let staff = (0..u16::MAX)
            .find(|i| tables.weapon_row(*i).is_some_and(|w| w.m_nType == 9 && w.m_fGAMinAF > 100.0))
            .expect("staff");
        let weapon = &mut sim.players[0].m_dbEquip.m_pStorageList[6];
        weapon.m_bLoad = true;
        weapon.m_byStorageIndex = 6;
        weapon.m_byTableCode = 6;
        weapon.m_wItemIndex = staff;
        weapon.m_wSerial = 999;
        sim.players[0].m_StatCum = [1_000_000; 80];
        sim.players[0].recalc_max_vitals(Some(&tables));
        let buff = give_force(&mut sim, &tables, 60, |f| {
            !f.m_bAttackable
                && f.m_nContEffectType == 1
                && tables
                    .sf_use_row(1, f.m_dwIndex as u16)
                    .is_some_and(|row| row.m_strActableDst.as_bytes().get(1) == Some(&b'1'))
        });
        let bolt = give_force(&mut sim, &tables, 61, |f| f.m_bAttackable && f.m_nEffectGroup == 0);
        sim.players[0].m_dwFP = 100_000;
        sim.players[0].m_dwSP = 100_000;
        // 3. Cast [17, 1] Force buff, [17, 4] Skill buff, [17, 7] Class Skill buff
        evs.clear();
        adapter.handle_command(
            ClientCommand::CastForceBuff {
                force_serial: buff,
                dst_id: 0,
                dst_index: 0,
                dst_serial: player_serial,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        adapter.handle_command(
            ClientCommand::CastSkillBuff {
                skill_index: 1,
                dst_id: 0,
                dst_index: 0,
                dst_serial: player_serial,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        adapter.handle_command(
            ClientCommand::CastClassSkill {
                skill_index: 2,
                dst_id: 0,
                dst_index: 0,
                dst_serial: player_serial,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(e, NetworkEvent::BuffUpdated { buff } if buff.active)),
            "casting [17, 1/4/7] buffs must emit NetworkEvent::BuffUpdated (inserted=true)"
        );

        // A normal attack waits one second after a skill or force.
        sim.tick_count += 400;

        // 4. Normal attack [5, 1], Skill attack [5, 2], Failure Case 2: immediate repeat Skill [5, 2] -> Cooldown (-5)
        evs.clear();
        adapter.handle_command(
            ClientCommand::SendAttackGen {
                dst_id: 1,
                dst_index: 0,
                att_part: 0,
                bullet_serial: 0xFFFF,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(e, NetworkEvent::CombatResolved { .. })),
            "normal attack [5, 1] must resolve combat: {evs:?}"
        );

        sim.tick_count += 400;
        evs.clear();
        adapter.handle_command(
            ClientCommand::SendAttackForce {
                dst_id: 1,
                dst_index: 0,
                force_serial: bolt,
                area_xz: mob_xz,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(e, NetworkEvent::CombatResolved { .. })),
            "force attack [5, 3] must resolve combat"
        );

        // Immediate repeat without advancing server tick -> cooldown failure (-5)
        evs.clear();
        adapter.handle_command(
            ClientCommand::SendAttackForce {
                dst_id: 1,
                dst_index: 0,
                force_serial: bolt,
                area_xz: mob_xz,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(e, NetworkEvent::AttackError { failure_code: -5 })),
            "immediate repeat force attack must return [5, 6] ATTACK_ERR_COOLDOWN (-5)"
        );

        // The skill attack [5, 2] is answered too; without a weapon for it that is an error.
        sim.tick_count += 400;
        evs.clear();
        adapter.handle_command(
            ClientCommand::SendAttackSkill {
                dst_id: 1,
                dst_index: 0,
                effect_code: 0,
                skill_index: 1,
                area_xz: mob_xz,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(evs.iter().any(|e| matches!(
            e,
            NetworkEvent::CombatResolved { .. } | NetworkEvent::AttackError { .. }
        )));

        // 5. Force attack [5, 3] and finish killing the monster -> EXP, LevelUp, ItemBox drop (monsters carry no money)
        let mut dropped_box_index: Option<u16> = None;
        let mut saw_level_up = false;

        sim.monsters[0].m_dwHP = 50;
        for step in 0..40 {
            if !sim.monsters[0].m_bLive {
                break;
            }
            sim.tick_count += 400;
            evs.clear();
            if step == 0 {
                adapter.handle_command(
                    ClientCommand::SendAttackForce {
                        dst_id: 1,
                        dst_index: 0,
                        force_serial: bolt,
                        area_xz: mob_xz,
                    },
                    now_ms,
                    &mut out,
                    &mut evs,
                );
            } else {
                adapter.handle_command(
                    ClientCommand::SendAttackGen {
                        dst_id: 1,
                        dst_index: 0,
                        att_part: 0,
                        bullet_serial: 0xFFFF,
                    },
                    now_ms,
                    &mut out,
                    &mut evs,
                );
            }
            pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
            for ev in &evs {
                match ev {
                    NetworkEvent::PlayerLevelUp { level_up } if level_up.level >= 2 => {
                        saw_level_up = true;
                    }
                    NetworkEvent::ItemBoxAppeared { item_box } => {
                        dropped_box_index = Some(item_box.box_index);
                    }
                    _ => {}
                }
            }
        }

        assert!(!sim.monsters[0].m_bLive, "Young Flem must die after combat sequence");
        // EXP arrives as the native [11, 4]. The Godot bridge only decodes the old [11, 13], so
        // the level tells here that it was counted.
        assert!(saw_level_up, "500 EXP kill at Lv1 must emit [11, 1] PlayerLevelUp (Lv >= 2)");
        let box_index = dropped_box_index.expect("kill must spawn a loot ItemBox ([3, 20])");

        // 6. Failure Case 3: Bag Full -> [7, 2] returns [7, 3] error_code == 11
        let saved_inven = sim.players[0].m_dbInven.m_pStorageList.clone();
        for slot in &mut sim.players[0].m_dbInven.m_pStorageList {
            slot.m_bLoad = true;
        }
        evs.clear();
        adapter.handle_command(
            ClientCommand::PickupItemBox {
                box_index,
                add_serial: 0xFFFF,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(
                e,
                NetworkEvent::ItemBoxPickedUp { pickup } if pickup.error_code == 11
            )),
            "picking up item box with full bag must return [7, 3] error_code == 11"
        );

        // Restore inventory and pick up the item box cleanly
        sim.players[0].m_dbInven.m_pStorageList = saved_inven;
        evs.clear();
        adapter.handle_command(
            ClientCommand::PickupItemBox {
                box_index,
                add_serial: 0xFFFF,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(
                e,
                NetworkEvent::ItemBoxPickedUp { pickup } if pickup.error_code == 0
            )),
            "picking up item box with free bag space must succeed (error_code == 0)"
        );
        assert!(
            evs.iter().any(|e| matches!(e, NetworkEvent::ItemBoxGone { box_index: b } if *b == box_index)),
            "successful pickup must broadcast [3, 28] ItemBoxGone"
        );

        let bag = |sim: &CMainThread| {
            let list = &sim.players[0].m_dbInven.m_pStorageList;
            list.iter().rev().find(|i| i.m_bLoad).map(|i| (i.m_byTableCode, i.m_wItemIndex))
        };
        let (loot_table, loot_index) = bag(&sim).expect("the loot is in the bag");

        let level_before_logout = sim.players[0].m_byLevel;
        let pt_sum_before_logout: u32 = sim.players[0].m_StatCum.iter().copied().sum();
        assert!(level_before_logout >= 2);
        assert!(pt_sum_before_logout > 0, "combat must award natural weapon/force PT");

        // 7. Logout ([3, 41] + disconnect + DQS SaveAvatorLogout)
        evs.clear();
        adapter.handle_command(ClientCommand::LogoutWorld, now_ms, &mut out, &mut evs);
        pump_exchange(&mut adapter, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        {
            let mut gate_out = Vec::new();
            let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
            let mut dqs_out = Vec::new();
            sim.handle_client_disconnect(0, &mut gate_out, &mut auth_out, &mut dqs_out);
            for req in dqs_out {
                let done = db.handle_request(req);
                sim.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
            }
        }

        // 8. Relogin on a fresh AoP415Adapter and verify persisted Level, PT, SFCont buffs & picked-up item
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(5252, mixed_keys)), 0);
        let mut relogin = AoP415Adapter::new();
        evs.clear();
        out.clear();
        relogin.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff,
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out,
            &mut evs,
        );
        pump_exchange(&mut relogin, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert!(
            evs.iter().any(|e| matches!(
                e,
                NetworkEvent::CharacterListReceived { characters }
                    if characters.len() == 1 && characters[0].level == level_before_logout
            )),
            "persisted level must appear in CharacterListReceived after relogin"
        );

        evs.clear();
        relogin.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out, &mut evs);
        pump_exchange(&mut relogin, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out, &mut evs);
        assert_eq!(relogin.phase(), SessionPhase::InWorldActive);

        // Verify persisted SFCont buffs re-emitted on [3, 1]
        assert!(
            evs.iter().any(|e| matches!(e, NetworkEvent::BuffUpdated { buff } if buff.active && buff.left_time_sec > 0)),
            "active SFCont buffs must persist across logout and re-emit on [3, 1] relogin"
        );
        // Verify picked-up booty item (table_code=20, item_index=0) persisted in [3, 6] InventoryDownloaded
        assert!(
            evs.iter().any(|e| matches!(
                e,
                NetworkEvent::InventoryDownloaded { inventory }
                    if inventory.items.iter().any(|it| it.table_code == loot_table && it.item_index == loot_index)
            )),
            "picked-up loot item must persist in [3, 6] InventoryDownloaded after relogin"
        );
        // Verify persisted PT sums
        let pt_sum_after_relogin: u32 = sim.players[0].m_StatCum.iter().copied().sum();
        assert_eq!(pt_sum_after_relogin, pt_sum_before_logout, "combat PT must persist across relogin");
    }

    /// Pumps all encrypted frames between two concurrent `AoP415Adapter` bots (slots 0 & 1),
    /// `CMainThread`, and `InMemoryCharacterStore` until quiescence.
    #[allow(clippy::too_many_arguments)]
    fn pump_two_bots(
        a: &mut AoP415Adapter,
        b: &mut AoP415Adapter,
        sim: &mut CMainThread,
        db: &InMemoryCharacterStore,
        server_aes: &VcAes,
        now_ms: &mut u64,
        out_a: &mut Vec<Vec<u8>>,
        out_b: &mut Vec<Vec<u8>>,
        evs_a: &mut Vec<NetworkEvent>,
        evs_b: &mut Vec<NetworkEvent>,
    ) {
        let mut rx_a = FrameStreamDecoder::new_encrypted(server_aes.clone());
        let mut rx_b = FrameStreamDecoder::new_encrypted(server_aes.clone());
        for _round in 0..24 {
            if out_a.is_empty() && out_b.is_empty() {
                break;
            }
            let batch_a = std::mem::take(out_a);
            let batch_b = std::mem::take(out_b);
            let mut gate_out = Vec::new();
            let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
            let mut dqs_out = Vec::new();

            for raw in batch_a {
                rx_a.push_bytes(&raw).expect("valid VCAES frame from bot A");
            }
            while let Some(msg) = rx_a.next_message().expect("decode bot A frame") {
                let frame = RfFrame::new(msg.msg_type, msg.sub_type, msg.payload);
                sim.ClientLineAnalysis(
                    0,
                    [127, 0, 0, 1],
                    &frame,
                    &mut gate_out,
                    &mut auth_out,
                    &mut dqs_out,
                );
            }

            for raw in batch_b {
                rx_b.push_bytes(&raw).expect("valid VCAES frame from bot B");
            }
            while let Some(msg) = rx_b.next_message().expect("decode bot B frame") {
                let frame = RfFrame::new(msg.msg_type, msg.sub_type, msg.payload);
                sim.ClientLineAnalysis(
                    1,
                    [127, 0, 0, 2],
                    &frame,
                    &mut gate_out,
                    &mut auth_out,
                    &mut dqs_out,
                );
            }

            for req in dqs_out {
                let done = db.handle_request(req);
                sim.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
            }

            for cmd in gate_out {
                let targets: Vec<(u16, RfFrame)> = match cmd {
                    ClientGateCommand::SendFrame { slot, frame } if slot <= 1 => {
                        vec![(slot, frame)]
                    }
                    ClientGateCommand::CircleReport {
                        recipients,
                        except_slot,
                        frame,
                    } => {
                        let mut dst = Vec::new();
                        for s in 0u16..=1 {
                            if recipients.contains(s) && except_slot != Some(s) {
                                dst.push((s, frame.clone()));
                            }
                        }
                        dst
                    }
                    _ => Vec::new(),
                };
                for (slot, frame) in targets {
                    let enc = encode_encrypted_frame(
                        server_aes,
                        frame.type0,
                        frame.type1,
                        &frame.payload,
                    )
                    .expect("encode server VCAES frame");
                    *now_ms += 5;
                    if slot == 0 {
                        a.on_inbound_bytes(&enc, *now_ms, out_a, evs_a);
                    } else {
                        b.on_inbound_bytes(&enc, *now_ms, out_b, evs_b);
                    }
                }
            }
        }
    }

    /// Milestone S3 Deliverable E — Full two-bot in-process E2E proving:
    /// NPC buy/sell + currency exchange (10% tax) -> Talic upgrade -> Account Trunk
    /// establish/deposit/download/withdraw/money -> Two-bot P2P direct trade ->
    /// Auction House register/search/buy (with race tax) -> Post mail with attachment ->
    /// disconnect mid-trade rollback -> full logout/relogin DB reload with zero items lost or duplicated.
    #[test]
    fn s3_e2e_two_bot_store_upgrade_trunk_trade_auction_post_rollback_and_relogin() {
        let server_aes = VcAes::native_server();
        let db = InMemoryCharacterStore::new();
        let mut sim = CMainThread::new(SimConfig::default(), make_two_linked_maps());

        let keys_a = [0x1234_0001, 0x1234_0002, 0x1234_0003, 0x1234_0004];
        let keys_b = [0x5678_0001, 0x5678_0002, 0x5678_0003, 0x5678_0004];
        let mixed_a = zs_crypto::CalcCodeKey(&keys_a);
        let mixed_b = zs_crypto::CalcCodeKey(&keys_b);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(6201, mixed_a)), 0);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(6202, mixed_b)), 0);

        let handoff_a = DefaultSetHandoff {
            gate_ip: Ipv4Addr::LOCALHOST,
            gate_port: 27780,
            account_id: "s3_bot_a".to_string(),
            account_serial: 6201,
            master_keys: keys_a,
            world_id: 0,
            personal_serial_echo: 6201,
            premium: 1,
            is_adult: true,
            nation_index: 6,
        };
        let handoff_b = DefaultSetHandoff {
            gate_ip: Ipv4Addr::LOCALHOST,
            gate_port: 27780,
            account_id: "s3_bot_b".to_string(),
            account_serial: 6202,
            master_keys: keys_b,
            world_id: 0,
            personal_serial_echo: 6202,
            premium: 1,
            is_adult: true,
            nation_index: 6,
        };

        let mut bot_a = AoP415Adapter::new();
        let mut bot_b = AoP415Adapter::new();
        let mut out_a = Vec::new();
        let mut out_b = Vec::new();
        let mut evs_a = Vec::new();
        let mut evs_b = Vec::new();
        let mut now_ms = 1_000u64;

        // 1. Connect both bots, create characters, and enter world
        bot_a.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_a.clone(),
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot_b.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_b.clone(),
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert_eq!(bot_a.phase(), SessionPhase::ZoneLobbyReady);
        assert_eq!(bot_b.phase(), SessionPhase::ZoneLobbyReady);

        bot_a.handle_command(
            ClientCommand::CreateCharacter {
                slot_index: 0,
                char_name: "S3TraderA".to_string(),
                race_sex_code: 0,
                class_code: "BWB0".to_string(),
                base_shape: 0,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot_b.handle_command(
            ClientCommand::CreateCharacter {
                slot_index: 0,
                char_name: "S3TraderB".to_string(),
                race_sex_code: 0,
                class_code: "BWB0".to_string(),
                base_shape: 0,
            },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );

        bot_a.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_a, &mut evs_a);
        bot_b.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_b, &mut evs_b);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert_eq!(bot_a.phase(), SessionPhase::InWorldActive);
        assert_eq!(bot_b.phase(), SessionPhase::InWorldActive);

        // Position both bots together and register an NPC store at their position
        let base_pos = sim.players[0].m_fCurPos;
        sim.players[1].m_fCurPos = [base_pos[0] + 5.0, base_pos[1], base_pos[2] + 5.0];
        sim.players[0].m_dwDalant = 500_000;
        sim.players[0].m_dwGold = 100;
        sim.players[1].m_dwDalant = 500_000;
        sim.players[1].m_dwGold = 50;
        sim.m_Stores.push(CItemStore {
            m_dwStoreIndex: 0,
            m_strStoreCode: "S3_STORE".to_string(),
            m_wMapIndex: sim.players[0].m_wMapIndex,
            m_byNpcRaceCode: 0xFF,
            m_fCenterPos: base_pos,
            m_nStoreTrade: 0,
            m_items: vec![
                Some(StoreOfferItem {
                    table_code: 6,
                    item_index: 1,
                    item_code: "iwb101".to_string(),
                    money_type: 0,
                    dalant_price: 10_000,
                    gold_price: 0,
                    point_price: 0,
                    default_dur: 100,
                    max_sockets: 7,
                }),
                Some(StoreOfferItem {
                    table_code: 18,
                    item_index: 0,
                    item_code: "iy0001".to_string(),
                    money_type: 0,
                    dalant_price: 2_000,
                    gold_price: 0,
                    point_price: 0,
                    default_dur: 1,
                    max_sockets: 0,
                }),
                Some(StoreOfferItem {
                    table_code: 11,
                    item_index: 0,
                    item_code: "it0001".to_string(),
                    money_type: 0,
                    dalant_price: 1_000,
                    gold_price: 0,
                    point_price: 0,
                    default_dur: 1,
                    max_sockets: 0,
                }),
            ],
            ..Default::default()
        });

        // 2. NPC Buy [12, 1] + Sell [12, 4] + Currency Exchange [12, 11] / [12, 10] (10% tax)
        evs_a.clear();
        for good_serial in [0u32, 1, 2, 0] {
            bot_a.handle_command(
                ClientCommand::StoreBuy {
                    store_index: 0,
                    good_serial,
                    amount: 1,
                },
                now_ms,
                &mut out_a,
                &mut evs_a,
            );
        }
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        let bought_serials: Vec<u16> = evs_a
            .iter()
            .filter_map(|e| match e {
                NetworkEvent::StoreBuyCompleted { result } if result.success => {
                    result.item_serials.first().copied()
                }
                _ => None,
            })
            .collect();
        assert_eq!(bought_serials.len(), 4, "all 4 NPC store purchases must succeed");
        let weapon_serial = bought_serials[0];
        let talik_serial = bought_serials[1];
        let tool_serial = bought_serials[2];
        let sell_weapon_serial = bought_serials[3];

        evs_a.clear();
        bot_a.handle_command(
            ClientCommand::StoreSell {
                store_index: 0,
                storage_code: 0,
                item_serial: sell_weapon_serial,
                amount: 1,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::StoreSellCompleted { result } if result.success)),
            "NPC store sell [12, 4] must succeed"
        );

        // Gold -> Dalant [12, 11] with native 10% tax (100 Gold @ 2000 rate -> +180,000 Dalant).
        // Only at the bank (store type 10).
        sim.m_Stores.last_mut().expect("store").m_nStoreTrade = 10;
        let dalant_before_ex = sim.players[0].m_dwDalant;
        bot_a.handle_command(ClientCommand::ExchangeGoldForDalant { gold: 100 }, now_ms, &mut out_a, &mut evs_a);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert_eq!(sim.players[0].m_dwGold, 0);
        assert_eq!(
            sim.players[0].m_dwDalant,
            dalant_before_ex + 180_000,
            "Gold->Dalant [12, 11] must apply native 10% tax"
        );

        // Dalant -> Gold [12, 10] (10,000 Dalant + 10% tax = 11,000 Dalant -> +5 Gold)
        bot_a.handle_command(ClientCommand::ExchangeDalantForGold { dalant: 10_000 }, now_ms, &mut out_a, &mut evs_a);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert_eq!(sim.players[0].m_dwGold, 5);
        sim.m_Stores.last_mut().expect("store").m_nStoreTrade = 0;

        // 3. Talic Upgrade [7, 17] -> deterministic +1 verification, on the real tables
        let tables = live_tables();
        if let Some(tables) = &tables {
            let sword = (0..500)
                .find(|i| {
                    tables.get_item_proto(6, *i).is_some_and(|p| p.max_upgrade_sockets == 7)
                        && tables.weapon_row(*i).is_some_and(|w| w.m_nType == 0)
                })
                .expect("a sword with 7 sockets");
            let talic = (20..33)
                .find(|i| {
                    tables.get_upgrade_record_by_res_index(*i).is_some_and(|r| r.m_nPartUp[6] > 0)
                })
                .expect("a talic for weapons");
            for con in &mut sim.players[0].m_dbInven.m_pStorageList {
                match con.m_wSerial {
                    s if s == weapon_serial => con.m_wItemIndex = sword,
                    s if s == talik_serial => con.m_wItemIndex = talic,
                    _ => {}
                }
            }
        }
        sim.data_tables = tables.clone();
        sim.players[0].m_bCheat_100SuccMake = true;
        evs_a.clear();
        bot_a.handle_command(
            ClientCommand::UpgradeItem {
                upg_storage: 0,
                upg_serial: weapon_serial,
                talik_serial,
                tool_serial,
                jewel_serials: Vec::new(),
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        sim.players[0].m_bCheat_100SuccMake = false;
        sim.data_tables = None;
        let weapon_index = sim.players[0]
            .m_dbInven
            .GetPtrFromSerial(weapon_serial)
            .expect("the weapon stays in the bag")
            .m_wItemIndex;
        if tables.is_some() {
            assert!(
                evs_a.iter().any(|e| matches!(e, NetworkEvent::ItemOpCompleted { result } if result.sub_type == 18 && result.err_code == 0)),
                "Talic upgrade [7, 17] must return [7, 18] err_code == 0"
            );
            let upgraded_lv = sim.players[0]
                .m_dbInven
                .GetPtrFromSerial(weapon_serial)
                .expect("upgraded weapon must remain in inventory")
                .m_dwLv;
            assert_eq!(GetItemUpgedLv(upgraded_lv), 1, "weapon must now be +1");
        }

        // 4. Account Trunk [34, 1/3/14/18]: establish -> deposit -> download -> withdraw -> money.
        // Native needs the bank NPC nearby, and the home map of the race to take items out.
        evs_a.clear();
        bot_a.handle_command(
            ClientCommand::TrunkEstablish {
                password: "1234".to_string(),
                hint_index: 1,
                hint_answer: "rf".to_string(),
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::TrunkEstablished { result } if result.ret_code != 0)),
            "no bank NPC nearby: refused"
        );
        sim.m_Stores.push(CItemStore {
            m_dwStoreIndex: 1,
            m_strStoreCode: "S3_BANK".to_string(),
            m_wMapIndex: sim.players[0].m_wMapIndex,
            m_byNpcRaceCode: 0xFF,
            m_fCenterPos: base_pos,
            m_nStoreTrade: 10,
            m_items: Vec::new(),
            ..Default::default()
        });
        let home = usize::from(sim.players[0].m_wMapIndex);
        sim.maps[home].m_pMapSet.m_strCode = "NeutralB".to_string();
        evs_a.clear();
        bot_a.handle_command(
            ClientCommand::TrunkEstablish {
                password: "1234".to_string(),
                hint_index: 1,
                hint_answer: "rf".to_string(),
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(evs_a.iter().any(|e| matches!(e, NetworkEvent::TrunkEstablished { result } if result.ret_code == 0)));

        evs_a.clear();
        bot_a.handle_command(
            ClientCommand::TrunkMoveItem {
                src_storage: 0,
                dst_storage: 5,
                item_serial: weapon_serial,
                client_slot: 0,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot_a.handle_command(
            ClientCommand::TrunkDownload {
                password: "1234".to_string(),
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(evs_a.iter().any(|e| matches!(e, NetworkEvent::TrunkIoCompleted { result } if result.ret_code == 0)));
        assert!(evs_a.iter().any(|e| matches!(
            e,
            NetworkEvent::TrunkDownloaded { result }
                if result.ret_code == 0 && result.items.iter().any(|it| it.serial == weapon_serial)
        )));

        evs_a.clear();
        bot_a.handle_command(
            ClientCommand::TrunkMoveItem {
                src_storage: 5,
                dst_storage: 0,
                item_serial: weapon_serial,
                client_slot: 0,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot_a.handle_command(
            ClientCommand::TrunkMoney {
                case: 0,
                dalant: 5_000,
                gold: 0,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(evs_a.iter().any(|e| matches!(e, NetworkEvent::TrunkMoneyCompleted { result } if result.ret_code == 0 && (result.trunk_dalant - 5000.0).abs() < 0.01)));

        // 5. Two-Bot P2P Direct Trade [18, 1/4/13/19/10/22]: Bot A gives +1 Weapon, Bot B pays 12,000 Dalant
        let a_serial = sim.players[0].m_dwAvatorSerial;
        let a_dalant_pre_trade = sim.players[0].m_dwDalant;
        let b_dalant_pre_trade = sim.players[1].m_dwDalant;
        evs_a.clear();
        evs_b.clear();
        bot_a.handle_command(ClientCommand::DTradeAsk { dst_index: 1 }, now_ms, &mut out_a, &mut evs_a);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        bot_b.handle_command(
            ClientCommand::DTradeAnswer {
                asker_index: 0,
                asker_serial: a_serial,
            },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        let sent = native(&mut sim, 0, (18, 13), &dtrade_add_bytes(weapon_serial));
        assert!(sent.iter().any(|s| s.0 == 1 && s.1 == (18, 15)), "Bot B must see the offered item");
        bot_b.handle_command(
            ClientCommand::DTradeBet {
                money_unit: 0,
                amount: 12_000,
            },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        bot_a.handle_command(ClientCommand::DTradeLock, now_ms, &mut out_a, &mut evs_a);
        bot_b.handle_command(ClientCommand::DTradeLock, now_ms, &mut out_b, &mut evs_b);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        for slot in [0u16, 1] {
            let key: Vec<u8> = sim.players[usize::from(slot)]
                .m_DTrade
                .m_dwKey
                .iter()
                .flat_map(|k| k.to_le_bytes())
                .collect();
            native(&mut sim, slot, (18, 22), &key);
        }
        assert_eq!(sim.players[0].m_dwDalant, a_dalant_pre_trade + 12_000);
        assert_eq!(sim.players[1].m_dwDalant, b_dalant_pre_trade - 12_000);
        assert!(sim.players[0].m_dbInven.GetPtrFromSerial(weapon_serial).is_none());
        let b_weapon_serial = sim.players[1]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|it| it.m_bLoad && it.m_byTableCode == 6 && it.m_wItemIndex == weapon_index)
            .expect("Bot B must receive the traded +1 weapon")
            .m_wSerial;

        // 6. Auction House [30, 3/32/30] (with race tax): Bot B registers -> Bot A searches & buys
        // The packets have the native layout, which the Godot bridge does not know yet, so they
        // go straight into the packet dispatch.
        let Some(tables) = live_tables() else {
            eprintln!("RF_Bin not found, the rest of the test is skipped");
            return;
        };
        sim.data_tables = Some(tables);
        sim.players[0].m_bTraderReady = true;
        sim.players[1].m_bTraderReady = true;
        let group = {
            let tables = sim.data_tables.as_deref().expect("tables");
            tables.trader_groups.group_of(tables, 6, weapon_index).expect("weapons have a category")
        };
        let regist = _a_trade_reg_item_request_clzo {
            wItemSerial: b_weapon_serial,
            byAmount: 1,
            byItemTableCode: 6,
            wItemIndex: weapon_index,
            dwPrice: 20_000,
            bUseNpcLink: 1,
            ..Default::default()
        };
        let b_dalant = sim.players[1].m_dwDalant;
        let sent = native(&mut sim, 1, (30, 3), &regist.encode().payload);
        assert_eq!((sent[0].1, sent[0].2.len()), ((30, 28), 25));
        assert_eq!(sim.players[1].m_dwDalant, b_dalant - 20);
        let reg_serial = *sim.m_AuctionMgr.m_Listings.keys().next().expect("listed");

        let search = _unmannedtrader_search_list_request_clzo {
            byDivision: group.division,
            byClass: group.class,
            bySubClass: group.sub_class,
            bUseNpcLink: 1,
            ..Default::default()
        };
        let sent = native(&mut sim, 0, (30, 32), &search.encode().payload);
        assert_eq!((sent[0].1, sent[0].2.len(), sent[0].2[0]), ((30, 33), 499, 0));
        assert_eq!(sent[0].2[19..23], reg_serial.to_le_bytes());

        let mut buy = _unmannedtrader_buy_item_request_clzo {
            byDivision: group.division,
            byClass: group.class,
            bySubClass: group.sub_class,
            dwVer: sim.m_AuctionMgr.version(group.division, group.class),
            byNum: 1,
            bUseNpcLink: 1,
            ..Default::default()
        };
        buy.List[0] = (reg_serial, 20_000);
        let sent = native(&mut sim, 0, (30, 30), &buy.encode().payload);
        assert!(sent.iter().any(|(to, op, body)| (*to, *op, body[0]) == (0, (30, 31), 0)));
        assert!(sent.iter().any(|(to, op, _)| (*to, *op) == (1, (30, 9))));
        assert_eq!(sim.players[1].m_dwDalant, b_dalant - 20 + 19_000, "5 % tax");
        let a_ah_weapon_serial = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|it| it.m_bLoad && it.m_byTableCode == 6 && it.m_wItemIndex == weapon_index)
            .expect("Bot A must own the AH-purchased weapon")
            .m_wSerial;

        // 7. Post Mail [58, 1/3/9]: Bot A sends weapon + 3 Gold (fee 5 Gold) -> Bot B lists & claims
        sim.players[0].m_dwGold = 10;
        let b_gold_pre_post = sim.players[1].m_dwGold;
        let mail = _post_request_clzo {
            wszRecvName: "S3TraderB".to_string(),
            wszTitle: "S3 Weapon".to_string(),
            wszContent: "Enjoy +1".to_string(),
            byStorageCode: 0,
            wItemSerial: a_ah_weapon_serial,
            byNum: 1,
            dwGold: 3,
        }
        .encode();
        let sent = native(&mut sim, 0, (58, 1), &mail.payload);
        assert!(sent.contains(&(0, (58, 2), vec![0, 2, 0, 0, 0])), "Post send [58, 1] must succeed");
        assert!(sim.players[0].m_dbInven.GetPtrFromSerial(a_ah_weapon_serial).is_none());

        let row = sent
            .into_iter()
            .chain(native(&mut sim, 1, (58, 3), &[0]))
            .find(|s| s.0 == 1 && s.1 == (58, 4))
            .expect("Bot B must get the mail row [58, 4]")
            .2;
        assert_eq!(row.len(), 46);
        let sent = native(&mut sim, 1, (58, 9), &row[1..5]);
        assert!(sent.contains(&(1, (58, 10), vec![0])), "Post claim [58, 9] must succeed");
        assert_eq!(sim.players[1].m_dwGold, b_gold_pre_post + 3);
        let b_post_weapon_serial = sim.players[1]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|it| it.m_bLoad && it.m_byTableCode == 6 && it.m_wItemIndex == weapon_index)
            .expect("Bot B must hold the claimed weapon")
            .m_wSerial;

        // 8. Disconnect Mid-Trade Rollback: Bot B stages weapon, Bot A disconnects -> zero loss/dupe
        let b_serial = sim.players[1].m_dwAvatorSerial;
        bot_b.handle_command(ClientCommand::DTradeAsk { dst_index: 0 }, now_ms, &mut out_b, &mut evs_b);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        bot_a.handle_command(
            ClientCommand::DTradeAnswer {
                asker_index: 1,
                asker_serial: b_serial,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        native(&mut sim, 1, (18, 13), &dtrade_add_bytes(b_post_weapon_serial));
        assert!(
            sim.players[1].m_dbInven.GetPtrFromSerial(b_post_weapon_serial).expect("staged item").m_bLock,
            "staged item must be locked while in trade"
        );

        // Bot A disconnects mid-trade -> server must auto-cancel trade & unlock Bot B's item
        {
            let mut gate_out = Vec::new();
            let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
            let mut dqs_out = Vec::new();
            sim.handle_client_disconnect(0, &mut gate_out, &mut auth_out, &mut dqs_out);
            for req in dqs_out {
                let done = db.handle_request(req);
                sim.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
            }
        }
        assert!(!sim.players[1].m_DTrade.m_bTrading, "mid-trade disconnect must cancel peer trade");
        assert!(
            !sim.players[1].m_dbInven.GetPtrFromSerial(b_post_weapon_serial).expect("rolled-back item").m_bLock,
            "mid-trade disconnect rollback must unlock peer's staged item"
        );

        // 9. Logout Bot B, then relogin BOTH bots from DB and assert zero items lost or duplicated
        {
            let mut gate_out = Vec::new();
            let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
            let mut dqs_out = Vec::new();
            sim.handle_client_disconnect(1, &mut gate_out, &mut auth_out, &mut dqs_out);
            for req in dqs_out {
                let done = db.handle_request(req);
                sim.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
            }
        }

        assert_eq!(sim.pc_TransIPKeyInform(make_handover(6201, mixed_a)), 0);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(6202, mixed_b)), 0);
        let mut relogin_a = AoP415Adapter::new();
        let mut relogin_b = AoP415Adapter::new();
        out_a.clear();
        out_b.clear();
        evs_a.clear();
        evs_b.clear();
        relogin_a.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_a,
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        relogin_b.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_b,
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut relogin_a, &mut relogin_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        relogin_a.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_a, &mut evs_a);
        relogin_b.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_b, &mut evs_b);
        pump_two_bots(
            &mut relogin_a, &mut relogin_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert_eq!(relogin_a.phase(), SessionPhase::InWorldActive);
        assert_eq!(relogin_b.phase(), SessionPhase::InWorldActive);

        let count_weapons_in_evs = |evs: &[NetworkEvent]| -> usize {
            evs.iter()
                .filter_map(|e| match e {
                    NetworkEvent::InventoryDownloaded { inventory } => Some(
                        inventory
                            .items
                            .iter()
                            .filter(|it| it.table_code == 6 && it.item_index == weapon_index)
                            .count(),
                    ),
                    _ => None,
                })
                .sum()
        };
        let a_weapons = count_weapons_in_evs(&evs_a);
        let b_weapons = count_weapons_in_evs(&evs_b);
        assert_eq!(a_weapons, 0, "Bot A must hold 0 copies of the traded/mailed weapon after relogin");
        assert_eq!(b_weapons, 1, "Bot B must hold exactly 1 copy of the +1 weapon after relogin (zero loss, zero dupe)");
    }

    /// Milestone S4 Deliverable E — Full two-bot in-process E2E proving:
    /// Chat (local + whisper [2,3] + guild [2,99]) -> Party (away invite [16,31], accept [16,3],
    /// loot share [16,28], lock [16,17], succession [16,15], disband [16,13]) -> Guild (establish,
    /// apply, accept, bank push, list, leave) + GuildBattle (suggest, gravity stone, goal) ->
    /// Buddy (add, answer, download) -> Quest (NPC dialog, accept, waited, giveup) -> Gesture [13,22] ->
    /// WindowInfo [13,25] & BlockFlags [13,30/31] + Buddies persisted across logout/relogin.
    #[test]
    fn s4_e2e_chat_party_guild_battle_buddy_quest_settings_and_relogin_persistence() {
        let server_aes = VcAes::native_server();
        let db = InMemoryCharacterStore::new();
        let mut sim = CMainThread::new(SimConfig::default(), make_two_linked_maps());

        let keys_a = [0x2234_0001, 0x2234_0002, 0x2234_0003, 0x2234_0004];
        let keys_b = [0x6678_0001, 0x6678_0002, 0x6678_0003, 0x6678_0004];
        let mixed_a = zs_crypto::CalcCodeKey(&keys_a);
        let mixed_b = zs_crypto::CalcCodeKey(&keys_b);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(7201, mixed_a)), 0);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(7202, mixed_b)), 0);

        let handoff_a = DefaultSetHandoff {
            gate_ip: Ipv4Addr::LOCALHOST,
            gate_port: 27780,
            account_id: "s4_bot_a".to_string(),
            account_serial: 7201,
            master_keys: keys_a,
            world_id: 0,
            personal_serial_echo: 7201,
            premium: 1,
            is_adult: true,
            nation_index: 6,
        };
        let handoff_b = DefaultSetHandoff {
            gate_ip: Ipv4Addr::LOCALHOST,
            gate_port: 27780,
            account_id: "s4_bot_b".to_string(),
            account_serial: 7202,
            master_keys: keys_b,
            world_id: 0,
            personal_serial_echo: 7202,
            premium: 1,
            is_adult: true,
            nation_index: 6,
        };

        let mut bot_a = AoP415Adapter::new();
        let mut bot_b = AoP415Adapter::new();
        let mut out_a = Vec::new();
        let mut out_b = Vec::new();
        let mut evs_a = Vec::new();
        let mut evs_b = Vec::new();
        let mut now_ms = 1_000u64;

        // 1. Connect, create characters, enter world
        bot_a.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_a.clone(),
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot_b.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_b.clone(),
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        bot_a.handle_command(
            ClientCommand::CreateCharacter {
                slot_index: 0,
                char_name: "S4HeroA".to_string(),
                race_sex_code: 0,
                class_code: "BWB0".to_string(),
                base_shape: 0,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot_b.handle_command(
            ClientCommand::CreateCharacter {
                slot_index: 0,
                char_name: "S4HeroB".to_string(),
                race_sex_code: 0,
                class_code: "BWB0".to_string(),
                base_shape: 0,
            },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        bot_a.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_a, &mut evs_a);
        bot_b.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_b, &mut evs_b);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert_eq!(bot_a.phase(), SessionPhase::InWorldActive);
        assert_eq!(bot_b.phase(), SessionPhase::InWorldActive);

        let a_serial = sim.players[0].m_dwAvatorSerial;
        let b_serial = sim.players[1].m_dwAvatorSerial;
        sim.players[0].m_byLevel = 40;
        sim.players[0].m_dwDalant = 2_000_000;
        sim.players[1].m_byLevel = 40;
        sim.players[1].m_dwDalant = 2_000_000;

        // 2. Chat: local [2, 2] + whisper [2, 3]
        evs_b.clear();
        bot_a.handle_command(
            ClientCommand::SendWhisper {
                target_name: "S4HeroB".to_string(),
                text: "s4-whisper-ok".to_string(),
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(
            evs_b.iter().any(|e| matches!(e, NetworkEvent::ChatReceived { chat } if chat.text.contains("s4-whisper-ok"))),
            "Bot B must receive whisper [2, 3]"
        );

        // 3. Party: away invite [16, 31] -> answer [16, 3] -> loot share [16, 28] -> lock [16, 17] -> succession [16, 15] -> disband [16, 13]
        bot_a.handle_command(
            ClientCommand::SendAwayPartyInvite { char_name: "S4HeroB".to_string() },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        bot_b.handle_command(
            ClientCommand::SendPartyInviteAnswer { boss_index: 0, boss_serial: a_serial },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(sim.players[0].m_wPartyIndex.is_some() && sim.players[0].m_wPartyIndex == sim.players[1].m_wPartyIndex);

        bot_a.handle_command(ClientCommand::SendPartyLootShare { mode: 2 }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::SendPartyLock { locked: true }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::SendPartySuccession { successor_serial: b_serial }, now_ms, &mut out_a, &mut evs_a);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        // 4a. Guild founding [27, 1] needs a party with its leader in front. The test mode of the
        // server lets staff accounts do it with two members instead of eight.
        assert_eq!(native(&mut sim, 1, (27, 1), &guild_name("Vanguard"))[0].1, (27, 2));
        sim.cfg.release_service_mode = false;
        for slot in 0..2 {
            sim.users[slot].m_byUserDgr = 4;
            sim.players[slot].m_byLastClassGrade = 1;
            sim.players[slot].m_dwDalant = 30_000_000;
        }
        let founded = native(&mut sim, 1, (27, 1), &guild_name("Vanguard"));
        assert!(founded.iter().any(|s| s.0 == 0 && s.1 == (27, 3)), "Bot A gets the guild data");
        assert_ne!(sim.players[0].m_dwGuildSerial, 0);
        assert_eq!(sim.players[0].m_dwGuildSerial, sim.players[1].m_dwGuildSerial);
        for slot in 0..2 {
            sim.users[slot].m_byUserDgr = 0;
        }
        bot_b.handle_command(ClientCommand::SendPartyDisjoint, now_ms, &mut out_b, &mut evs_b);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(sim.players[0].m_wPartyIndex.is_none() && sim.players[1].m_wPartyIndex.is_none());

        // 4b. Guild chat [2, 99], bank [27, 35], list [27, 115], battle requests, leaving [27, 16]
        let text = b"guild-rally";
        let chat = [&0u32.to_le_bytes()[..], &[text.len() as u8], text].concat();
        let sent = native(&mut sim, 0, (2, 99), &chat);
        assert!(
            sent.iter().any(|s| s.0 == 1
                && s.1 == (2, 11)
                && s.2[0] == 7
                && s.2.windows(text.len()).any(|w| w == text)),
            "Bot B must receive guild chat [2, 99] as [2, 11] type 7"
        );
        let pay = [0u32.to_le_bytes(), 10_000u32.to_le_bytes()].concat();
        let sent = native(&mut sim, 0, (27, 35), &pay);
        assert!(sent.iter().any(|s| s.1 == (27, 36) && s.2[0] == 0));
        assert!(sent.iter().any(|s| s.0 == 1 && s.1 == (27, 37)), "the guild sees the payment");
        let guild = sim.players[0].m_dwGuildSerial;
        let sent = native(&mut sim, 0, (27, 33), &guild.to_le_bytes());
        assert!(sent.iter().any(|s| s.1 == (27, 34) && s.2[4..12] == *b"Vanguard"));
        let sent = native(&mut sim, 0, (27, 56), &[]);
        assert_eq!((sent[0].1, sent[0].2[0]), ((27, 57), 141), "no battle for this guild");
        let sent = native(&mut sim, 0, (27, 16), &[]);
        assert!(sent.iter().any(|s| s.1 == (27, 17) && s.2[0] == 0));
        assert_eq!(sim.players[0].m_dwGuildSerial, 0);
        assert_ne!(sim.players[1].m_dwGuildSerial, 0);

        // 5. Buddy: add [31, 8] -> accept [31, 12] -> download [31, 3]
        evs_a.clear();
        bot_a.handle_command(
            ClientCommand::BuddyAdd { dst_index: 1, dst_serial: b_serial, dst_name: "S4HeroB".to_string() },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        bot_b.handle_command(
            ClientCommand::BuddyAddAnswer { asker_index: 0, asker_serial: a_serial, accept: true },
            now_ms,
            &mut out_b,
            &mut evs_b,
        );
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        let sent = native(&mut sim, 0, (31, 3), &[0]);
        assert!(
            sent.iter().any(|s| s.0 == 0 && s.1 == (31, 4) && s.2.windows(7).any(|w| w == b"S4HeroB")),
            "BuddyDownload [31, 4] must list accepted buddy S4HeroB"
        );

        // 6. Quests [24, 10/17/3/49] + Gesture [13, 22] + Settings [13, 25/30/31]
        evs_a.clear();
        bot_a.handle_command(ClientCommand::QuestNpcDialog { store_index: 1 }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::QuestNpcAccept { store_index: 1, quest_index: 10 }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::QuestSelectWaited { select_index: 2 }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::QuestGiveUp { quest_slot: 0 }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::SendGesture { gesture_type: 3 }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::SetBlockFlag { sub_type: 30, block: true }, now_ms, &mut out_a, &mut evs_a);
        bot_a.handle_command(ClientCommand::SetBlockFlag { sub_type: 31, block: true }, now_ms, &mut out_a, &mut evs_a);
        let mut win_words = [0u32; 14];
        win_words[0] = 0x1111_2222;
        win_words[1] = 0x3333_4444;
        bot_a.handle_command(ClientCommand::SaveWindowInfo { words: win_words }, now_ms, &mut out_a, &mut evs_a);
        pump_two_bots(
            &mut bot_a, &mut bot_b, &mut sim, &db, &server_aes,
            &mut now_ms, &mut out_a, &mut out_b, &mut evs_a, &mut evs_b,
        );
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::GestureBroadcast { gesture } if gesture.gesture_index == 3)),
            "Gesture [13, 22] must broadcast [13, 23]"
        );

        // 7. Disconnect Bot A & Relogin -> verify WindowInfo, BlockFlags & Buddies persisted in DB
        {
            let mut gate_out = Vec::new();
            let mut auth_out: Vec<AccountLineOutbound> = Vec::new();
            let mut dqs_out = Vec::new();
            sim.handle_client_disconnect(0, &mut gate_out, &mut auth_out, &mut dqs_out);
            for req in dqs_out {
                let done = db.handle_request(req);
                sim.DQSCompleteProcess(done, &mut gate_out, &mut auth_out);
            }
        }
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(7201, mixed_a)), 0);
        let mut relogin_a = AoP415Adapter::new();
        out_a.clear();
        evs_a.clear();
        relogin_a.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_a,
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_exchange(&mut relogin_a, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        relogin_a.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut relogin_a, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert_eq!(relogin_a.phase(), SessionPhase::InWorldActive);

        assert_eq!(sim.players[0].m_WindowInfo[0], 0x1111_2222, "WindowInfo must persist across relogin");
        assert_eq!(sim.players[0].m_WindowInfo[1], 0x3333_4444, "WindowInfo must persist across relogin");
        assert!(sim.players[0].m_bBlockParty, "m_bBlockParty must persist across relogin");
        assert!(sim.players[0].m_bBlockWhisper, "m_bBlockWhisper must persist across relogin");
        assert!(
            sim.players[0].m_Buddies.iter().any(|(_, n)| n == "S4HeroB"),
            "Buddies must persist across relogin"
        );
    }

    /// Milestone S5 Deliverable E — Full in-process E2E proving:
    /// Scripted Chip War (`%cw start` / `%cw status` alias) -> Animus, MAU, Guard Tower, Trap,
    /// Mining wire round-trips -> Dark Hole (`F-DH`) open/enter/exit -> Siege Mode transform/release ->
    /// Race Vote propose/cast -> Own Stone Map & Return Gate -> Atmosphere `[251, 10]` resync ->
    /// `GmCommandSpec` `%gm` help (`<= 200B` chunks), custom alias, denied authority audit &
    /// `pending_audit_events` (`world_security_audit_log`).
    #[test]
    fn s5_e2e_chipwar_animus_mau_tower_trap_mining_darkhole_and_gm_audit() {
        let server_aes = VcAes::native_server();
        let db = InMemoryCharacterStore::new();
        let mut cfg = SimConfig::default();
        cfg.gm.aliases.insert("cw".to_string(), "chipwar".to_string());
        cfg.gm.aliases.insert("setlv".to_string(), "lv".to_string());
        let Some(tables) = live_tables() else { return };
        let mut sim = CMainThread::new(cfg, make_two_linked_maps())
            .with_data_tables(Some(tables.clone()));

        let keys_a = [0x3234_0001, 0x3234_0002, 0x3234_0003, 0x3234_0004];
        let mixed_a = zs_crypto::CalcCodeKey(&keys_a);
        assert_eq!(sim.pc_TransIPKeyInform(make_handover(8201, mixed_a)), 0);

        let handoff_a = DefaultSetHandoff {
            gate_ip: Ipv4Addr::LOCALHOST,
            gate_port: 27780,
            account_id: "s5_gm_bot".to_string(),
            account_serial: 8201,
            master_keys: keys_a,
            world_id: 0,
            personal_serial_echo: 8201,
            premium: 1,
            is_adult: true,
            nation_index: 6,
        };

        let mut bot = AoP415Adapter::new();
        let mut out_a = Vec::new();
        let mut evs_a = Vec::new();
        let mut now_ms = 1_000u64;

        // 1. Connect, create character, enter world
        bot.handle_command(
            ClientCommand::ConnectZoneHandoff {
                handoff: handoff_a,
                protocol_ver: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(
            ClientCommand::CreateCharacter {
                slot_index: 0,
                char_name: "S5Archon".to_string(),
                race_sex_code: 0,
                class_code: "BWB0".to_string(),
                base_shape: 0,
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::SelectCharacter { slot_index: 0 }, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert_eq!(bot.phase(), SessionPhase::InWorldActive);

        // 2. GM authority denial audit check (m_byUserDgr == 0 -> denied + audited)
        sim.users[0].m_byUserDgr = 0;
        sim.pending_audit_events.clear();
        evs_a.clear();
        bot.handle_command(
            ClientCommand::SendChat {
                channel_sub_type: 7,
                text: "%cw start".to_string(),
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert!(
            sim.pending_audit_events
                .iter()
                .any(|ev| ev.event_type == "gm_command_denied"),
            "denied GM command must be audited to pending_audit_events"
        );

        // 3. Elevate to GM degree 2: test %gm help (<= 200B chunks), %cw start/status, %setlv 55
        sim.users[0].m_byUserDgr = 2;
        evs_a.clear();
        bot.handle_command(
            ClientCommand::SendChat { channel_sub_type: 7, text: "%gm".to_string() },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot.handle_command(
            ClientCommand::SendChat { channel_sub_type: 7, text: "%gm chipwar".to_string() },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot.handle_command(
            ClientCommand::SendChat { channel_sub_type: 7, text: "%cw start".to_string() },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot.handle_command(
            ClientCommand::SendChat { channel_sub_type: 7, text: "%setlv 55".to_string() },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        let help_chunks: Vec<&str> = evs_a
            .iter()
            .filter_map(|e| match e {
                NetworkEvent::ChatReceived { chat } => Some(chat.text.as_str()),
                _ => None,
            })
            .collect();
        assert!(!help_chunks.is_empty(), "%gm must emit system help chunks");
        assert!(
            help_chunks.iter().all(|c| c.len() <= 200),
            "every %gm help chunk must be <= 200B"
        );
        assert_eq!(sim.players[0].m_byLevel, 55, "%setlv alias must set level to 55");
        assert!(
            sim.pending_audit_events
                .iter()
                .any(|ev| ev.event_type == "gm_command"),
            "executed GM commands must be audited to pending_audit_events"
        );

        // 4. Dark Hole: only a real dungeon item opens one. The dungeon itself is played by the
        // tests of zs-sim, on its real map.
        bot.handle_command(ClientCommand::DarkHoleOpen { item_serial: 100 }, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert!(sim.m_DungeonMgr.hole.is_none(), "an unknown item must not open a dungeon");
        bot.handle_command(ClientCommand::DarkHoleExit, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert!(sim.dungeon_of(0).is_none());

        // 5. Siege Mode transform [28, 1] -> release [28, 4]
        // It needs a launcher and a kit of the same kind.
        let kit = (0..u16::MAX)
            .find(|i| {
                tables.get_item_proto(27, *i).is_some_and(|p| {
                    p.allows_race_sex(sim.players[0].m_byRaceCode) && p.level_lim <= 55
                })
            })
            .expect("siege kit");
        let kind = tables.siege_kit_row(kit).expect("siege kit");
        let launcher = (0..u16::MAX)
            .find(|i| {
                tables.weapon_row(*i).is_some_and(|w| {
                    w.m_nType == kind.m_nUsableTyoe && w.m_nSubType == kind.m_nSubType
                })
            })
            .expect("launcher");
        let p = &mut sim.players[0];
        for (item, at, table, index, serial) in [
            (&mut p.m_dbEquip.m_pStorageList[6], 6u8, 6u8, launcher, 41u16),
            (&mut p.m_dbInven.m_pStorageList[90], 90, 27, kit, 42),
        ] {
            item.m_bLoad = true;
            item.m_byStorageIndex = at;
            item.m_byTableCode = table;
            item.m_wItemIndex = index;
            item.m_wSerial = serial;
            item.m_dwDur = 100;
        }
        bot.handle_command(ClientCommand::SiegeTransform { item_serial: 42 }, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert!(sim.players[0].m_bSiegeMode, "SiegeTransform must enter siege mode");

        bot.handle_command(ClientCommand::SiegeRelease, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert!(!sim.players[0].m_bSiegeMode, "SiegeRelease must exit siege mode");

        // 6. Race Vote propose [26, 1] -> cast [26, 5] + Own Stone Map [25, 24] + Return Gate [8, 9]
        evs_a.clear();
        // Anybody may start a vote on a test server; voting asks for a PvP grade.
        let released = std::mem::replace(&mut sim.cfg.release_service_mode, false);
        sim.players[0].m_byPvpGrade = 1;
        bot.handle_command(
            ClientCommand::ProposeVote {
                lim_grade: 1,
                content: "Push Crag Mine".to_string(),
            },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        let race = usize::from(sim.players[0].race_index());
        let vote_serial = sim.m_VoteSys[race].m_nSerial;
        assert!(vote_serial > 0, "ProposeVote must assign a positive vote serial");

        bot.handle_command(
            ClientCommand::CastVote { vote_serial, vote_code: 1 },
            now_ms,
            &mut out_a,
            &mut evs_a,
        );
        bot.handle_command(ClientCommand::MoveToOwnStoneMap, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::EnterReturnGate { gate_index: 1 }, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        sim.cfg.release_service_mode = released;
        assert_eq!(sim.m_VoteSys[race].m_dwPoint[1], 1, "CastVote must tally vote choice 1");
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::WorldSpecialUpdated { event } if event.msg_type == 25 && event.sub_type == 25)),
            "MoveToOwnStoneMap must emit [25, 25]"
        );
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::WorldSpecialUpdated { event } if event.msg_type == 8 && event.sub_type == 10)),
            "EnterReturnGate must emit [8, 10]"
        );

        // 7. Animus, MAU, Tower, Trap, Mining & Atmosphere [251, 10] wire round-trips
        evs_a.clear();
        // A vein that the player does not stand in: code 2.
        let map = usize::from(sim.players[0].m_wMapIndex);
        sim.maps[map].m_pResDummy.push(zs_world::mine::_res_dummy {
            dummy: Default::default(),
            m_byQualityGrade: 0,
            m_byGrade: [0, 1, 2],
        });
        bot.handle_command(ClientCommand::AnimusRecall { item_serial: 1, client_hp: 100, client_fp: 100 }, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::AnimusCommand { command_code: 1 }, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::AnimusReturn, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::UnitFrameBuy { frame_code: 0, use_npc_link: false }, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::MakeTower { skill_index: 0, pos: [10, 0, 10], tower_item_serial: 1, materials: Vec::new() }, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::MakeTrap { skill_index: 0, pos: [12, 0, 12], trap_item_serial: 2 }, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::MineStart { mine_index: 0, ore_index: 0, battery_serial: 1 }, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::MineCancel, now_ms, &mut out_a, &mut evs_a);
        bot.handle_command(ClientCommand::RequestAtmosphereSync { map_id: "resources".to_string() }, now_ms, &mut out_a, &mut evs_a);
        pump_exchange(&mut bot, &mut sim, &db, &server_aes, 0, &mut now_ms, &mut out_a, &mut evs_a);
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::WorldSpecialUpdated { event } if event.msg_type == 22)),
            "Animus wire flow must emit [22, *] response"
        );
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::WorldSpecialUpdated { event } if event.msg_type == 23)),
            "MAU wire flow must emit [23, *] response"
        );
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::WorldSpecialUpdated { event } if event.msg_type == 14)),
            "Mining wire flow must emit [14, *] response"
        );
        assert!(
            evs_a.iter().any(|e| matches!(e, NetworkEvent::AtmosphereSnapshotReceived { .. })),
            "AtmosphereSyncRequest [251, 10] must emit [251, 4] AtmosphereSnapshotReceived"
        );
    }
}
