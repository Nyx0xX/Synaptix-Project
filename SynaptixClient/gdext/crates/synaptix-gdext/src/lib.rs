//! Godot 4.8 `GDExtension` (`godot = 0.5.6`, `api-4-7` forward-compatible ABI) bridge
//! exposing off-thread RF Online AoP 4.15 networking, `DefaultSet.tmp` handoff,
//! `.edf` DataTable lookups, and offline `SynaptixLicense v1` verification.

use std::collections::HashMap;
use std::net::Ipv4Addr;
use std::path::Path;
use std::sync::{Arc, Mutex};

use godot::prelude::*;
use synaptix_protocol::launch_handoff::decode_launch_handoff;
use synaptix_protocol::{
    decrypt_edf_candidates, load_nd_language_file, load_skill_force_edf_file,
    parse_item_coded_sections, parse_record_arrays, verify_launcher_signed_cache,
    verify_startup_license_gate, ClientCommand, DefaultSetHandoff, NetworkWorkerHandle,
    SkillForceEdfRecord, WireMode, NATION_INDEX_PH, ZONE_PROTOCOL_VER_DEFAULT,
    ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
};
use synaptix_protocol::packets::AuctionQuery;
use synaptix_protocol::netlog::NetLog;
use synaptix_protocol::AoP415Adapter;

mod launcher_pipe;
mod party;
use launcher_pipe::{LauncherPipe, PipePoll};

/// The launcher looks for this text in the library before it sends a session over the pipe.
const LAUNCHER_PIPE_MARKER: &str = "SYNAPTIX_STDIN_HANDOFF_V1";

struct SynaptixClientExtension;

#[gdextension]
unsafe impl ExtensionLibrary for SynaptixClientExtension {}

/// Off-thread TCP & `ProtocolAdapter` bridge node for Godot 4.8.
///
/// All socket connects, `VCAES` AES-192-CBC encryption/decryption, `[101, 0]` 2500ms keepalives,
/// and `[102, 2] -> [102, 3]` 5050ms delayed SpeedHack responses execute on a dedicated Rust thread.
#[derive(GodotClass)]
#[class(base = Node)]
pub struct SynaptixNetworkBridge {
    base: Base<Node>,
    worker: Option<NetworkWorkerHandle>,
    net_log: Option<Arc<Mutex<NetLog>>>,
    active_phase: String,
    last_atmosphere_snapshot_json: String,
    launcher_pipe: Option<LauncherPipe>,
}

#[godot_api]
impl INode for SynaptixNetworkBridge {
    fn init(base: Base<Node>) -> Self {
        Self {
            base,
            worker: None,
            net_log: None,
            active_phase: "disconnected".to_string(),
            last_atmosphere_snapshot_json: "{}".to_string(),
            launcher_pipe: None,
        }
    }

    fn exit_tree(&mut self) {
        self.shutdown_worker();
    }
}

#[godot_api]
impl SynaptixNetworkBridge {
    /// Emitted when `[251, 4]` `AtmosphereSnapshot` arrives from the server.
    #[signal]
    fn atmosphere_snapshot_received(snapshot_json: GString);

    /// Emitted when `[251, 1]` `WorldTimeSync` arrives from the server.
    #[signal]
    fn world_time_synced(day_fraction: f32, day_length_sec: f32, slew: bool);

    /// Emitted when `[251, 2]` `WeatherStateSync` arrives from the server.
    #[signal]
    fn weather_state_synced(state_id: GString, intensity: f32, transition_sec: f32);

    /// Emitted when `[251, 3]` `ChipWarPhaseSync` arrives from the server.
    #[signal]
    fn chip_war_phase_synced(phase: i32, progress: f32, winner_faction: i32);

    fn spawn_worker(&self) -> NetworkWorkerHandle {
        NetworkWorkerHandle::spawn_logged(Box::new(AoP415Adapter::new()), self.net_log.clone())
    }

    fn ensure_worker(&mut self) -> &NetworkWorkerHandle {
        if self.worker.is_none() {
            self.worker = Some(self.spawn_worker());
        }
        self.worker.as_ref().expect("worker initialized")
    }

    /// Starts (or restarts) the background `AoP415Adapter` network thread.
    #[func]
    pub fn start_worker(&mut self) -> bool {
        self.shutdown_worker();
        self.worker = Some(self.spawn_worker());
        self.active_phase = "disconnected".to_string();
        true
    }

    /// Writes packet numbers, sizes and refusal codes to `path` from the next connection on.
    #[func]
    pub fn set_net_log(&mut self, path_str: GString, header: GString) -> bool {
        match NetLog::create(Path::new(&path_str.to_string()), &header.to_string()) {
            Ok(log) => {
                self.shutdown_worker();
                self.net_log = Some(Arc::new(Mutex::new(log)));
                true
            }
            Err(_) => false,
        }
    }

    /// Adds a line of the game's own to the network log.
    #[func]
    pub fn net_note(&self, text: GString) {
        if let Some(mut log) = self.net_log.as_ref().and_then(|l| l.lock().ok()) {
            log.note(&text.to_string());
        }
    }

    /// Cleanly stops and joins the background network worker thread.
    #[func]
    pub fn shutdown_worker(&mut self) {
        if let Some(w) = self.worker.take() {
            let _ = w.send_command(ClientCommand::Disconnect);
            drop(w);
        }
        self.active_phase = "disconnected".to_string();
    }

    /// Parses a 93-byte `System/DefaultSet.tmp` file without connecting yet.
    #[func]
    pub fn inspect_default_set(&self, path_str: GString) -> VarDictionary {
        let path_rust = path_str.to_string();
        match DefaultSetHandoff::from_file(Path::new(&path_rust), Some(NATION_INDEX_PH)) {
            Ok(h) => vdict! {
                "ok" => true,
                "gate_ip" => &GString::from(&h.gate_ip.to_string()),
                "gate_port" => i64::from(h.gate_port),
                "account_id" => &GString::from(&h.account_id),
                "account_serial" => i64::from(h.account_serial),
                "world_id" => i64::from(h.world_id),
                "premium" => i64::from(h.premium),
                "is_adult" => h.is_adult,
                "nation_index" => i64::from(h.nation_index),
            },
            Err(err) => vdict! {
                "ok" => false,
                "error" => &GString::from(&err.to_string()),
            },
        }
    }

    /// Connects directly to `ZoneServer 4.15` (`:27780`) using a 93-byte `System/DefaultSet.tmp`.
    /// Pass `use_native_client_415_ver = true` for `100644` (stock `RF_Online_415.bin` literal) or `false` for `126455` (`Default`).
    #[func]
    pub fn connect_zone_from_default_set(
        &mut self,
        path_str: GString,
        use_native_client_415_ver: bool,
    ) -> VarDictionary {
        let path_rust = path_str.to_string();
        let handoff = match DefaultSetHandoff::from_file(Path::new(&path_rust), None) {
            Ok(h) => h,
            Err(err) => {
                return vdict! {
                    "ok" => false,
                    "error" => &GString::from(&err.to_string()),
                };
            }
        };
        let protocol_ver = if use_native_client_415_ver {
            ZONE_PROTOCOL_VER_NATIVE_CLIENT_415
        } else {
            ZONE_PROTOCOL_VER_DEFAULT
        };
        let gate_endpoint = format!("{}:{}", handoff.gate_ip, handoff.gate_port);
        let account_id = handoff.account_id.clone();
        let sent = self
            .ensure_worker()
            .send_command(ClientCommand::ConnectZoneHandoff {
                handoff,
                protocol_ver,
            });
        vdict! {
            "ok" => sent,
            "endpoint" => &GString::from(&gate_endpoint),
            "account_id" => &GString::from(&account_id),
            "protocol_ver" => i64::from(protocol_ver),
        }
    }

    /// Overwrites the launcher's used hand-off file with zeros and removes it.
    #[func]
    pub fn wipe_handoff_file(&self, path_str: GString) -> bool {
        synaptix_shield::secure_wipe_and_delete(Path::new(&path_str.to_string())).is_ok()
    }

    /// Takes the launcher's session from standard input; call once per frame while the answer is
    /// `state = "pending"`. `"none"`: no pipe or nothing in it. `"error"`: a broken message, `reason`
    /// says what is wrong. `"ok"`: connecting; only `endpoint` and `account_id` come back.
    #[func]
    pub fn poll_launcher_pipe(&mut self) -> VarDictionary {
        let state = |name: &str| vdict! { "state" => &GString::from(name) };
        if self.launcher_pipe.is_none() {
            self.launcher_pipe = LauncherPipe::open();
        }
        let Some(pipe) = self.launcher_pipe.as_mut() else {
            return state("none");
        };
        let outcome = match pipe.poll() {
            PipePoll::Pending => return state("pending"),
            PipePoll::NoMessage => Ok(None),
            PipePoll::Broken(reason) => Err(reason),
            PipePoll::Complete => {
                decode_launch_handoff(pipe.message(), pipe.arrived_unix()).map(Some)
            }
        };
        // Wipes the received bytes and closes standard input.
        self.launcher_pipe = None;
        match outcome {
            Ok(None) => state("none"),
            Err(reason) => vdict! { "state" => &GString::from("error"), "reason" => &GString::from(reason) },
            Ok(Some(handoff)) => {
                self.net_note(GString::from(&format!("handoff: pipe ({LAUNCHER_PIPE_MARKER})")));
                let endpoint = format!("{}:{}", handoff.gate_ip, handoff.gate_port);
                let account_id = handoff.account_id.clone();
                if !self.ensure_worker().send_command(ClientCommand::ConnectZoneHandoff { handoff, protocol_ver: ZONE_PROTOCOL_VER_DEFAULT }) {
                    return vdict! { "state" => &GString::from("error"), "reason" => &GString::from("the network could not start") };
                }
                vdict! {
                    "state" => &GString::from("ok"),
                    "endpoint" => &GString::from(&endpoint),
                    "account_id" => &GString::from(&account_id),
                }
            }
        }
    }

    /// Initiates a direct LoginServer (`:10001`) handshake (`[21,12] -> [21,13] -> [21,3] -> [21,5]`).
    #[func]
    pub fn connect_login(
        &mut self,
        host_ip: GString,
        port: i32,
        username: GString,
        password: GString,
    ) -> bool {
        let Ok(host) = host_ip.to_string().parse::<Ipv4Addr>() else {
            godot_error!("SynaptixNetworkBridge::connect_login invalid IPv4 '{}'", host_ip);
            return false;
        };
        let Ok(port_u16) = u16::try_from(port) else {
            return false;
        };
        self.ensure_worker().send_command(ClientCommand::ConnectLogin {
            host,
            port: port_u16,
            username: username.to_string(),
            password: password.to_string(),
        })
    }

    /// Sends `[21, 7]` world selection and transitions automatically to `ZoneServer` on `[21, 8]`.
    #[func]
    pub fn select_world(&mut self, world_index: i32) -> bool {
        let Ok(idx) = u16::try_from(world_index) else {
            return false;
        };
        self.ensure_worker()
            .send_command(ClientCommand::SelectWorld { world_index: idx })
    }

    /// Sends `[1, 10]` character creation request on an empty lobby slot (`0..=2`).
    #[func]
    pub fn create_character(
        &mut self,
        slot_index: i32,
        char_name: GString,
        race_sex_code: i32,
        class_code: GString,
        base_shape: i64,
    ) -> bool {
        let Ok(slot) = u8::try_from(slot_index) else {
            return false;
        };
        let Ok(race_sex) = u8::try_from(race_sex_code) else {
            return false;
        };
        self.ensure_worker()
            .send_command(ClientCommand::CreateCharacter {
                slot_index: slot,
                char_name: char_name.to_string(),
                race_sex_code: race_sex,
                class_code: class_code.to_string(),
                base_shape: base_shape.max(0) as u32,
            })
    }

    /// Sends `[1, 12]` character deletion request for slot (`0..=2`).
    #[func]
    pub fn delete_character(&mut self, slot_index: i32) -> bool {
        let Ok(slot) = u8::try_from(slot_index) else {
            return false;
        };
        self.ensure_worker()
            .send_command(ClientCommand::DeleteCharacter { slot_index: slot })
    }

    /// Sends `[1, 14]` character slot selection (`0..=2`), followed by the 10-packet `[3,x]` field burst on `[1, 15]`.
    #[func]
    pub fn select_character(&mut self, slot_index: i32) -> bool {
        let Ok(slot) = u8::try_from(slot_index) else {
            return false;
        };
        self.ensure_worker()
            .send_command(ClientCommand::SelectCharacter { slot_index: slot })
    }

    /// Sends `[1, 6]` request to return from the active world back to the character lobby.
    #[func]
    pub fn send_map_ready(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::MapReady)
    }
    #[func]
    pub fn return_to_lobby(&mut self) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::ReturnToLobby)
    }

    /// Sends `[3, 41]` clean world save & logout, then disconnects the session.
    #[func]
    pub fn logout_world(&mut self) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::LogoutWorld)
    }

    /// Toggles `SynaptixGuard` `StatUncap` 32-bit widened vitals/combat wire decoding.
    #[func]
    pub fn set_stat_uncap_mode(&mut self, enabled: bool) -> bool {
        let mode = if enabled {
            WireMode::StatUncap32
        } else {
            WireMode::Vanilla415
        };
        self.ensure_worker()
            .send_command(ClientCommand::SetWireMode { mode })
    }

    /// Queues an obfuscated `[4, 1]` movement packet (`sub_553EB0`, 26-byte AoP payload).
    #[func]
    pub fn send_move(
        &mut self,
        move_type: i32,
        cur_pos: Vector3,
        tar_x: i32,
        tar_z: i32,
        direct: i32,
        add_speed: f32,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::SendMove {
            move_type: move_type.clamp(0, 255) as u8,
            cur: [cur_pos.x, cur_pos.y, cur_pos.z],
            tar_xz: [
                tar_x.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                tar_z.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
            ],
            direct: direct.clamp(0, 255) as u8,
            add_speed,
        })
    }

    /// Queues an obfuscated `[4, 2]` periodic `RealMovPos` heartbeat (`> 500 ms` while moving).
    #[func]
    pub fn send_real_move(&mut self, cur_pos: Vector3) -> bool {
        self.ensure_worker().send_command(ClientCommand::SendRealMove {
            cur: [cur_pos.x, cur_pos.y, cur_pos.z],
        })
    }

    /// Queues an obfuscated `[4, 19]` `PlayerStop` arrival packet.
    #[func]
    pub fn send_stop(&mut self, cur_pos: Vector3) -> bool {
        self.ensure_worker().send_command(ClientCommand::SendStop {
            cur: [cur_pos.x, cur_pos.y, cur_pos.z],
        })
    }

    /// Queues `[5, 1]` `_attack_gen_request_clzo` (8B normal melee/ranged attack).
    #[func]
    pub fn send_attack_gen(
        &mut self,
        dst_id: i32,
        dst_index: i32,
        att_part: i32,
        bullet_serial: i32,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendAttackGen {
                dst_id: dst_id.clamp(0, 255) as u8,
                dst_index: dst_index.clamp(0, 65535) as u16,
                att_part: att_part.clamp(0, 255) as u8,
                bullet_serial: bullet_serial.clamp(0, 65535) as u16,
            })
    }

    /// Queues `[5, 2]` `_attack_skill_request_clzo` (20B AoP 4.15 skill attack).
    #[func]
    pub fn send_attack_skill(
        &mut self,
        dst_id: i32,
        dst_index: i32,
        effect_code: i32,
        skill_index: i32,
        area_x: i32,
        area_z: i32,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendAttackSkill {
                dst_id: dst_id.clamp(0, 255) as u8,
                dst_index: dst_index.clamp(0, 65535) as u16,
                effect_code: effect_code.clamp(0, 255) as u8,
                skill_index: skill_index.clamp(0, 65535) as u16,
                area_xz: [
                    area_x.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                    area_z.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                ],
            })
    }

    /// Queues `[5, 3]` `_attack_force_request_clzo` (17B AoP 4.15 Force attack).
    #[func]
    pub fn send_attack_force(
        &mut self,
        dst_id: i32,
        dst_index: i32,
        force_serial: i32,
        area_x: i32,
        area_z: i32,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendAttackForce {
                dst_id: dst_id.clamp(0, 255) as u8,
                dst_index: dst_index.clamp(0, 65535) as u16,
                force_serial: force_serial.clamp(0, 65535) as u16,
                area_xz: [
                    area_x.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                    area_z.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                ],
            })
    }

    /// Queues `[17, 1]` `_force_request_clzo` (pass exact `Force.dat` `m_dwIndex`, never hardcoded `7`).
    #[func]
    pub fn cast_force(
        &mut self,
        force_serial: i32,
        dst_id: i32,
        dst_index: i32,
        dst_serial: i64,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::CastForceBuff {
            force_serial: force_serial.clamp(0, 65535) as u16,
            dst_id: dst_id.clamp(0, 255) as u8,
            dst_index: dst_index.clamp(0, 65535) as u16,
            dst_serial: dst_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    /// Queues `[17, 4]` `_skill_request_clzo` skill buff/debuff cast.
    #[func]
    pub fn cast_skill(
        &mut self,
        skill_index: i32,
        dst_id: i32,
        dst_index: i32,
        dst_serial: i64,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::CastSkillBuff {
            skill_index: skill_index.clamp(0, 65535) as u16,
            dst_id: dst_id.clamp(0, 255) as u8,
            dst_index: dst_index.clamp(0, 65535) as u16,
            dst_serial: dst_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    /// Queues `[17, 7]` `_class_skill_request_clzo` class skill cast.
    #[func]
    pub fn cast_class_skill(
        &mut self,
        skill_index: i32,
        dst_id: i32,
        dst_index: i32,
        dst_serial: i64,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::CastClassSkill {
            skill_index: skill_index.clamp(0, 65535) as u16,
            dst_id: dst_id.clamp(0, 255) as u8,
            dst_index: dst_index.clamp(0, 65535) as u16,
            dst_serial: dst_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    /// Queues `[17, 110]` right-click beneficial buff cancel (`cont_type = 0`).
    #[func]
    pub fn cancel_buff(&mut self, cont_type: i32, effect_code: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::CancelBuff {
            cont_type: cont_type.clamp(0, 255) as u8,
            effect_code: effect_code.clamp(0, 65535) as u16,
        })
    }

    /// Queues `[3, 37]` `_player_revival_request_clzo` to respawn after death.
    #[func]
    pub fn revive_player(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::RevivePlayer)
    }

    /// `[7, 7]`: a potion from the bag on yourself. `own_index` is `wZoneIndex` of `[3, 4]`.
    #[func]
    pub fn use_potion(&mut self, own_index: i32, own_serial: i64, item_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::UsePotion {
            dst_id: 0,
            dst_index: own_index.clamp(0, 65535) as u16,
            dst_serial: own_serial.clamp(0, i64::from(u32::MAX)) as u32,
            storage_code: 0,
            item_serial: item_serial.clamp(0, 65535) as u16,
        })
    }

    /// Queues `[7, 2]` `_itembox_take_request_clzo` (`add_serial = 65535` for new slot).
    #[func]
    pub fn pickup_item_box(&mut self, box_index: i32, add_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::PickupItemBox {
            box_index: box_index.clamp(0, 65535) as u16,
            add_serial: add_serial.clamp(0, 65535) as u16,
        })
    }

    /// Queues `[11, 6]` `SelectClassRequest` (level 30/40+ class promotion).
    #[func]
    pub fn select_class(&mut self, class_index: i32, reward_item: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::SelectClass {
            class_index: class_index.clamp(0, 65535) as u16,
            reward_item: reward_item.clamp(0, 255) as u8,
        })
    }

    /// Queues `[11, 24]` `InitClassRequest` (class reset).
    #[func]
    pub fn init_class(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::InitClass)
    }

    /// Queues `[11, 26]` `InitClassCostRequest` to query class reset Dalant cost.
    #[func]
    pub fn request_init_class_cost(&mut self) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::RequestInitClassCost)
    }

    // --- Milestone S3: Inventory, Equipment, Upgrade, Store, Trunk, DTrade, Auction & Post ---

    #[func]
    pub fn equip_item(&mut self, storage_code: i32, item_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::EquipItem {
            storage_code: storage_code.clamp(0, 255) as u8,
            item_serial: item_serial.clamp(0, 65535) as u16,
        })
    }

    /// Wears a jewel or ammunition from the bag; `change_serial` below 0 replaces nothing.
    #[func]
    pub fn embellish_item(&mut self, item_serial: i32, change_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::EmbellishItem {
            item_serial: item_serial.clamp(0, 65535) as u16,
            change_serial: u16::try_from(change_serial).unwrap_or(0xFFFF),
        })
    }

    #[func]
    pub fn unequip_item(&mut self, storage_code: i32, item_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::UnequipItem {
            storage_code: storage_code.clamp(0, 255) as u8,
            item_serial: item_serial.clamp(0, 65535) as u16,
        })
    }

    #[func]
    pub fn drop_item(&mut self, storage_code: i32, item_serial: i32, amount: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::DropItem {
            storage_code: storage_code.clamp(0, 255) as u8,
            item_serial: item_serial.clamp(0, 65535) as u16,
            amount: amount.clamp(1, 99) as u8,
        })
    }

    #[func]
    pub fn upgrade_item(
        &mut self,
        upg_storage: i32,
        upg_serial: i32,
        talik_serial: i32,
        tool_serial: i32,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::UpgradeItem {
            upg_storage: upg_storage.clamp(0, 255) as u8,
            upg_serial: upg_serial.clamp(0, 65535) as u16,
            talik_serial: talik_serial.clamp(0, 65535) as u16,
            tool_serial: tool_serial.clamp(0, 65535) as u16,
            jewel_serials: Vec::new(),
        })
    }

    #[func]
    pub fn store_buy(&mut self, store_index: i64, good_serial: i64, amount: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::StoreBuy {
            store_index: store_index.clamp(0, i64::from(u32::MAX)) as u32,
            good_serial: good_serial.clamp(0, i64::from(u32::MAX)) as u32,
            amount: amount.clamp(1, 99) as u8,
        })
    }

    #[func]
    pub fn store_sell(
        &mut self,
        store_index: i64,
        storage_code: i32,
        item_serial: i32,
        amount: i32,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::StoreSell {
            store_index: store_index.clamp(0, i64::from(u32::MAX)) as u32,
            storage_code: storage_code.clamp(0, 255) as u8,
            item_serial: item_serial.clamp(0, 65535) as u16,
            amount: amount.clamp(1, 99) as u8,
        })
    }

    #[func]
    pub fn exchange_dalant_for_gold(&mut self, dalant: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::ExchangeDalantForGold {
                dalant: dalant.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn exchange_gold_for_dalant(&mut self, gold: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::ExchangeGoldForDalant {
                gold: gold.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn trunk_establish(
        &mut self,
        password: GString,
        hint_index: i32,
        hint_answer: GString,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::TrunkEstablish {
                password: password.to_string(),
                hint_index: hint_index.clamp(0, 255) as u8,
                hint_answer: hint_answer.to_string(),
            })
    }

    #[func]
    pub fn trunk_download(&mut self, password: GString) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::TrunkDownload {
                password: password.to_string(),
            })
    }

    #[func]
    pub fn trunk_move_item(
        &mut self,
        src_storage: i32,
        dst_storage: i32,
        item_serial: i32,
        client_slot: i32,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::TrunkMoveItem {
                src_storage: src_storage.clamp(0, 255) as u8,
                dst_storage: dst_storage.clamp(0, 255) as u8,
                item_serial: item_serial.clamp(0, 65535) as u16,
                client_slot: client_slot.clamp(0, 255) as u8,
            })
    }

    #[func]
    pub fn trunk_money(&mut self, case: i32, dalant: i64, gold: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::TrunkMoney {
            case: case.clamp(0, 255) as u8,
            dalant: dalant.clamp(0, i64::from(u32::MAX)) as u32,
            gold: gold.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn dtrade_ask(&mut self, dst_index: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::DTradeAsk {
            dst_index: dst_index.clamp(0, 65535) as u16,
        })
    }

    #[func]
    pub fn dtrade_answer(&mut self, asker_index: i32, asker_serial: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::DTradeAnswer {
                asker_index: asker_index.clamp(0, 65535) as u16,
                asker_serial: asker_serial.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn dtrade_cancel(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::DTradeCancel)
    }

    #[func]
    pub fn dtrade_lock(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::DTradeLock)
    }

    #[func]
    pub fn dtrade_add(&mut self, slot_index: i32, storage_code: i32, item_serial: i64, amount: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::DTradeAdd {
            slot_index: slot_index.clamp(0, 14) as u8,
            storage_code: storage_code.clamp(0, 255) as u8,
            item_serial: item_serial.clamp(0, i64::from(u32::MAX)) as u32,
            amount: amount.clamp(1, 99) as u8,
        })
    }

    #[func]
    pub fn dtrade_bet(&mut self, money_unit: i32, amount: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::DTradeBet {
            money_unit: money_unit.clamp(0, 1) as u8,
            amount: amount.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn dtrade_ok(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::DTradeOk)
    }

    #[func]
    pub fn auction_register(
        &mut self,
        store_index: i32,
        item_serial: i32,
        amount: i32,
        table_code: i32,
        item_index: i32,
        price: i64,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::AuctionRegister {
                store_index: store_index.clamp(0, 255) as u8,
                item_serial: item_serial.clamp(0, 65535) as u16,
                amount: amount.clamp(1, 99) as u8,
                table_code: table_code.clamp(0, 255) as u8,
                item_index: item_index.clamp(0, 65535) as u16,
                price: price.clamp(1, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn auction_buy(&mut self, regist_serial: i64, expected_price: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::AuctionBuy {
            regist_serial: regist_serial.clamp(0, i64::from(u32::MAX)) as u32,
            expected_price: expected_price.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn auction_search(&mut self, store_index: i32, division: i32, class: i32, sub_class: i32, sort_type: i32, page: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::AuctionSearch {
            query: AuctionQuery {
                store_index: store_index.clamp(0, 255) as u8,
                division: division.clamp(0, 255) as u8,
                class: class.clamp(0, 255) as u8,
                sub_class: sub_class.clamp(0, 255) as u8,
                sort_type: sort_type.clamp(0, 255) as u8,
            },
            page: page.clamp(0, 255) as u8,
        })
    }

    #[func]
    pub fn post_send(&mut self, recv_name: GString, title: GString, content: GString, item_serial: i32, item_amount: i32, gold: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::PostSend {
            recv_name: recv_name.to_string(),
            title: title.to_string(),
            content: content.to_string(),
            item_serial: item_serial.clamp(0, 65535) as u16,
            item_amount: item_amount.clamp(0, 99) as u8,
            gold: gold.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn post_list(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::PostList)
    }

    #[func]
    pub fn post_claim(&mut self, post_serial: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::PostClaim {
            post_serial: post_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn post_delete(&mut self, post_serial: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::PostDelete {
            post_serial: post_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    /// Queues `[2, sub_type]` 257B chat request (`2`=Normal, `3`=Party, `4`=Guild, `7`=Cheat `%...`, `8`=Race).
    #[func]
    pub fn send_chat(&mut self, channel_sub_type: i32, text: GString) -> bool {
        self.ensure_worker().send_command(ClientCommand::SendChat {
            channel_sub_type: channel_sub_type.clamp(1, 255) as u8,
            text: text.to_string(),
        })
    }

    /// Queues `[2, 3]` `ChatFarRequest` whisper chat request.
    #[func]
    pub fn send_whisper(&mut self, target_name: GString, text: GString) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendWhisper {
                target_name: target_name.to_string(),
                text: text.to_string(),
            })
    }

    /// Queues `[2, 99]` `ChatGuildRequest` guild chat request.
    #[func]
    pub fn send_guild_chat(&mut self, dst_serial: i64, text: GString) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendGuildChat {
                dst_serial: dst_serial.clamp(0, i64::from(u32::MAX)) as u32,
                text: text.to_string(),
            })
    }

    /// Queues `[16, 1]` party invite request.
    #[func]
    pub fn send_party_invite(&mut self, dst_index: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPartyInvite {
                dst_index: dst_index.clamp(0, 65535) as u16,
            })
    }

    /// Queues `[16, 3]` party invite answer request.
    #[func]
    pub fn send_party_invite_answer(&mut self, boss_index: i32, boss_serial: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPartyInviteAnswer {
                boss_index: boss_index.clamp(0, 65535) as u16,
                boss_serial: boss_serial.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    /// `[13, 6]`: split `amount` off a resource stack.
    #[func]
    pub fn split_stack(&mut self, serial: i64, amount: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::SplitStack {
            start_serial: serial.clamp(0, i64::from(u16::MAX)) as u16,
            amount: amount.clamp(0, i64::from(u8::MAX)) as u8,
        })
    }

    /// `[13, 8]`: move `amount` from one resource stack onto another.
    #[func]
    pub fn merge_stacks(&mut self, from: i64, to: i64, amount: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::MergeStack {
            start_serial: from.clamp(0, i64::from(u16::MAX)) as u16,
            tar_serial: to.clamp(0, i64::from(u16::MAX)) as u16,
            amount: amount.clamp(0, i64::from(u8::MAX)) as u8,
        })
    }

    /// `[3, 30]`: ask what another player looks like (`req_type` 0 everything, 1 gear).
    #[func]
    pub fn request_player_shape(&mut self, net_index: i64, req_type: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::RequestPlayerShape {
            net_index: net_index.clamp(0, i64::from(u16::MAX)) as u16,
            req_type: req_type.clamp(0, 1) as u8,
        })
    }

    /// Queues `[16, 9]` party leave self request.
    #[func]
    pub fn send_party_leave(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::SendPartyLeave)
    }

    /// Queues `[16, 11]` party kick request.
    #[func]
    pub fn send_party_kick(&mut self, target_serial: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPartyKick {
                target_serial: target_serial.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    /// Queues `[16, 13]` party disband request.
    #[func]
    pub fn send_party_disjoint(&mut self) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPartyDisjoint)
    }

    /// Queues `[16, 15]` party leader succession request.
    #[func]
    pub fn send_party_succession(&mut self, successor_serial: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPartySuccession {
                successor_serial: successor_serial.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    /// Queues `[16, 17]` party lock toggle request.
    #[func]
    pub fn send_party_lock(&mut self, locked: bool) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPartyLock { locked })
    }

    /// Queues `[16, 28]` party loot share mode request.
    #[func]
    pub fn send_party_loot_share(&mut self, mode: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPartyLootShare {
                mode: mode.clamp(0, 255) as u8,
            })
    }

    /// Queues `[16, 31]` away party invite request by character name.
    #[func]
    pub fn send_away_party_invite(&mut self, char_name: GString) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendAwayPartyInvite {
                char_name: char_name.to_string(),
            })
    }

    // --- Milestone S4: Guild, GuildBattle, Buddy, Quest, Gesture & Settings ---

    #[func]
    pub fn guild_establish(&mut self, guild_name: GString) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::GuildEstablish {
                guild_name: guild_name.to_string(),
            })
    }

    #[func]
    pub fn guild_download(&mut self) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::GuildDownload)
    }

    #[func]
    pub fn guild_join_apply(&mut self, guild_name: GString) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::GuildJoinApply {
                guild_name: guild_name.to_string(),
            })
    }

    #[func]
    pub fn guild_join_accept(&mut self, applier_serial: i64, accept: bool) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::GuildJoinAccept {
                applier_serial: applier_serial.clamp(0, i64::from(u32::MAX)) as u32,
                accept,
            })
    }

    #[func]
    pub fn guild_leave(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::GuildLeave)
    }

    #[func]
    pub fn guild_push_money(&mut self, gold: i64, dalant: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::GuildPushMoney {
                gold: gold.clamp(0, i64::from(u32::MAX)) as u32,
                dalant: dalant.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn guild_battle_suggest(&mut self, dest_guild_serial: i64, start_hour: i32, number: i32, map_index: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::GuildBattleSuggest {
            dest_guild_serial: dest_guild_serial.clamp(0, i64::from(u32::MAX)) as u32,
            start_hour: start_hour.clamp(0, 22) as u32,
            number: number.clamp(0, 4) as u32,
            map_index: map_index.clamp(0, 255) as u32,
        })
    }
    #[func]
    pub fn guild_battle_join(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::GuildBattleJoin)
    }

    #[func]
    pub fn guild_battle_take_gravity_stone(&mut self, portal_inx: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::GuildBattleTakeGravityStone { portal_inx })
    }

    #[func]
    pub fn guild_battle_get_gravity_stone(&mut self, portal_inx: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::GuildBattleGetGravityStone { portal_inx })
    }

    #[func]
    pub fn guild_battle_goal(&mut self, portal_index: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::GuildBattleGoal { portal_index })
    }

    #[func]
    pub fn guild_list(&mut self, page: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::GuildList {
            page: page.clamp(0, 255) as u8,
        })
    }

    #[func]
    pub fn buddy_download(&mut self) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::BuddyDownload)
    }

    #[func]
    pub fn buddy_add(&mut self, dst_index: i32, dst_serial: i64, dst_name: GString) -> bool {
        self.ensure_worker().send_command(ClientCommand::BuddyAdd {
            dst_index: dst_index.clamp(0, 65535) as u16,
            dst_serial: dst_serial.clamp(0, i64::from(u32::MAX)) as u32,
            dst_name: dst_name.to_string(),
        })
    }

    #[func]
    pub fn buddy_add_answer(&mut self, asker_index: i32, asker_serial: i64, accept: bool) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::BuddyAddAnswer {
                asker_index: asker_index.clamp(0, 65535) as u16,
                asker_serial: asker_serial.clamp(0, i64::from(u32::MAX)) as u32,
                accept,
            })
    }

    /// A request of one game system (`synaptix_protocol::systems`), as JSON.
    #[func]
    pub fn system_request(&mut self, name: GString, data_json: GString) -> bool {
        let name = name.to_string();
        let Ok(data) = serde_json::from_str::<serde_json::Value>(&data_json.to_string()) else {
            return false;
        };
        if !synaptix_protocol::systems::parses(&name, &data) {
            return false;
        }
        self.ensure_worker().send_command(ClientCommand::System { name, data })
    }

    #[func]
    pub fn buddy_del(&mut self, buddy_serial: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::BuddyDel {
            buddy_serial: buddy_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn quest_select_waited(&mut self, select_index: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::QuestSelectWaited {
            select_index: select_index.clamp(0, 255) as u8,
        })
    }

    #[func]
    pub fn quest_select_reward(
        &mut self,
        quest_slot: i32,
        reward_item_slot: i32,
        link_quest_index: i32,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::QuestSelectReward {
                quest_slot: quest_slot.clamp(0, 255) as u8,
                reward_item_slot: reward_item_slot.clamp(0, 255) as u8,
                link_quest_index: link_quest_index.clamp(0, 255) as u8,
            })
    }

    #[func]
    pub fn quest_npc_dialog(&mut self, store_index: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::QuestNpcDialog {
                store_index: store_index.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn quest_npc_accept(&mut self, store_index: i64, quest_index: i64) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::QuestNpcAccept {
                store_index: store_index.clamp(0, i64::from(u32::MAX)) as u32,
                quest_index: quest_index.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn quest_give_up(&mut self, quest_slot: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::QuestGiveUp {
                quest_slot: quest_slot.clamp(0, 255) as u8,
            })
    }

    #[func]
    pub fn send_gesture(&mut self, gesture_type: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::SendGesture {
            gesture_type: gesture_type.clamp(0, 255) as u8,
        })
    }

    #[func]
    pub fn set_block_flag(&mut self, sub_type: i32, block: bool) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SetBlockFlag {
                sub_type: sub_type.clamp(30, 35) as u8,
                block,
            })
    }

    // --- Milestone S5: Animus, MAU, Tower, Trap, Mining, ChipWar, Patriarch, Vote, DarkHole & Siege ---

    #[func]
    pub fn animus_recall(&mut self, item_serial: i64, client_hp: i32, client_fp: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::AnimusRecall {
            item_serial: item_serial.clamp(0, i64::from(u32::MAX)) as u32,
            client_hp: client_hp.clamp(0, 65535) as u16,
            client_fp: client_fp.clamp(0, 65535) as u16,
        })
    }

    #[func]
    pub fn animus_return(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::AnimusReturn)
    }

    #[func]
    pub fn animus_command(&mut self, command_code: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::AnimusCommand {
            command_code: command_code.clamp(0, 2) as u8,
        })
    }

    #[func]
    pub fn animus_target(&mut self, obj_id: i32, obj_index: i32, obj_serial: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::AnimusTarget {
            obj_id: obj_id.clamp(0, 255) as u8,
            obj_index: obj_index.clamp(0, 65535) as u16,
            obj_serial: obj_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn unit_frame_buy(&mut self, frame_code: i32, use_npc_link: bool) -> bool {
        self.ensure_worker().send_command(ClientCommand::UnitFrameBuy {
            frame_code: frame_code.clamp(0, 255) as u8,
            use_npc_link,
        })
    }

    #[func]
    pub fn unit_sell(&mut self, slot_index: i32, use_npc_link: bool) -> bool {
        self.ensure_worker().send_command(ClientCommand::UnitSell {
            slot_index: slot_index.clamp(0, 3) as u8,
            use_npc_link,
        })
    }

    #[func]
    pub fn unit_repair(&mut self, slot_index: i32, use_npc_link: bool, repair_out: bool) -> bool {
        self.ensure_worker().send_command(ClientCommand::UnitRepair {
            slot_index: slot_index.clamp(0, 3) as u8,
            use_npc_link,
            repair_out,
        })
    }

    #[func]
    pub fn unit_delivery(
        &mut self,
        slot_index: i32,
        store_index: i64,
        x: i32,
        y: i32,
        z: i32,
        use_npc_link: bool,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::UnitDelivery {
            slot_index: slot_index.clamp(0, 3) as u8,
            store_index: store_index.clamp(0, i64::from(u32::MAX)) as u32,
            unit_pos: [
                x.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                y.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                z.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
            ],
            use_npc_link,
        })
    }

    #[func]
    pub fn unit_leave(&mut self, x: i32, y: i32, z: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::UnitLeave {
            player_pos: [
                x.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                y.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                z.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
            ],
        })
    }

    #[func]
    pub fn make_tower(
        &mut self,
        skill_index: i32,
        x: i32,
        y: i32,
        z: i32,
        tower_item_serial: i32,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::MakeTower {
            skill_index: skill_index.clamp(0, 65535) as u16,
            pos: [
                x.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                y.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                z.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
            ],
            tower_item_serial: tower_item_serial.clamp(0, 65535) as u16,
            materials: Vec::new(),
        })
    }

    #[func]
    pub fn back_tower(&mut self, tower_serial: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::BackTower {
            tower_serial: tower_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn make_trap(
        &mut self,
        skill_index: i32,
        x: i32,
        y: i32,
        z: i32,
        trap_item_serial: i32,
    ) -> bool {
        self.ensure_worker().send_command(ClientCommand::MakeTrap {
            skill_index: skill_index.clamp(0, 65535) as u16,
            pos: [
                x.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                y.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
                z.clamp(i32::from(i16::MIN), i32::from(i16::MAX)) as i16,
            ],
            trap_item_serial: trap_item_serial.clamp(0, 65535) as u16,
        })
    }

    #[func]
    pub fn back_trap(&mut self, trap_serial: i64, add_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::BackTrap {
            trap_serial: trap_serial.clamp(0, i64::from(u32::MAX)) as u32,
            add_serial: add_serial.clamp(0, 65535) as u16,
        })
    }

    #[func]
    pub fn mine_start(&mut self, mine_index: i32, ore_index: i32, battery_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::MineStart {
            mine_index: mine_index.clamp(0, 255) as u8,
            ore_index: ore_index.clamp(0, 255) as u8,
            battery_serial: battery_serial.clamp(0, 65535) as u16,
        })
    }

    #[func]
    pub fn mine_cancel(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::MineCancel)
    }

    #[func]
    pub fn ore_cutting(&mut self, cutting_house: i32, ore_serial: i32, process_num: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::OreCutting {
            cutting_house: cutting_house.clamp(0, 255) as u8,
            ore_serial: ore_serial.clamp(0, 65535) as u16,
            process_num: process_num.clamp(1, 99) as u8,
        })
    }

    #[func]
    pub fn ore_into_bag(&mut self, res_index: i32, serial: i32, amount: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::OreIntoBag {
            res_index: res_index.clamp(0, 65535) as u16,
            serial: serial.clamp(0, 65535) as u16,
            amount: amount.clamp(1, 99) as u8,
        })
    }

    #[func]
    pub fn move_to_own_stone_map(&mut self) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::MoveToOwnStoneMap)
    }

    #[func]
    pub fn propose_vote(&mut self, lim_grade: i32, content: GString) -> bool {
        self.ensure_worker().send_command(ClientCommand::ProposeVote {
            lim_grade: lim_grade.clamp(0, 255) as u8,
            content: content.to_string(),
        })
    }

    #[func]
    pub fn cast_vote(&mut self, vote_serial: i32, vote_code: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::CastVote {
            vote_serial,
            vote_code: vote_code.clamp(0, 255) as u8,
        })
    }

    #[func]
    pub fn patriarch_vote(&mut self, rank: i32, candidate_name: GString) -> bool {
        self.ensure_worker().send_command(ClientCommand::PatriarchVote {
            rank: rank.clamp(0, 255) as u8,
            candidate_name: candidate_name.to_string(),
        })
    }

    #[func]
    pub fn patriarch_tax_change(&mut self, next_tax: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::PatriarchTaxChange {
                next_tax: next_tax.clamp(0, 100) as u8,
            })
    }

    #[func]
    pub fn patriarch_punishment(
        &mut self,
        punish_type: i32,
        char_name: GString,
        content: GString,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::PatriarchPunishment {
                punish_type: punish_type.clamp(0, 255) as u8,
                char_name: char_name.to_string(),
                content: content.to_string(),
            })
    }

    #[func]
    pub fn darkhole_open(&mut self, item_serial: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::DarkHoleOpen {
            item_serial: item_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn darkhole_enter(&mut self, hole_index: i32, hole_serial: i64) -> bool {
        self.ensure_worker().send_command(ClientCommand::DarkHoleEnter {
            hole_index: hole_index.clamp(0, 65535) as u16,
            hole_serial: hole_serial.clamp(0, i64::from(u32::MAX)) as u32,
        })
    }

    #[func]
    pub fn darkhole_exit(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::DarkHoleExit)
    }

    #[func]
    pub fn darkhole_reenter_answer(
        &mut self,
        enter: bool,
        channel_index: i32,
        channel_serial: i64,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::DarkHoleReenterAnswer {
                enter,
                channel_index: channel_index.clamp(0, 65535) as u16,
                channel_serial: channel_serial.clamp(0, i64::from(u32::MAX)) as u32,
            })
    }

    #[func]
    pub fn siege_transform(&mut self, item_serial: i32) -> bool {
        self.ensure_worker().send_command(ClientCommand::SiegeTransform {
            item_serial: item_serial.clamp(0, 65535) as u16,
        })
    }

    #[func]
    pub fn siege_release(&mut self) -> bool {
        self.ensure_worker().send_command(ClientCommand::SiegeRelease)
    }

    #[func]
    pub fn enter_return_gate(&mut self, gate_index: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::EnterReturnGate {
                gate_index: gate_index.clamp(0, 65535) as u16,
            })
    }

    #[func]
    pub fn recall_teleport(
        &mut self,
        sub_type: i32,
        index_or_serial: i32,
        recall_name: GString,
    ) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::RecallTeleport {
                sub_type: sub_type.clamp(40, 42) as u8,
                index_or_serial: index_or_serial.clamp(0, 65535) as u16,
                recall_name: recall_name.to_string(),
                consume_serials: [0xFFFF; 3],
            })
    }

    #[func]
    pub fn decide_recall(&mut self, request_id: i32, agree: bool) -> bool {
        self.ensure_worker().send_command(ClientCommand::DecideRecall {
            request_id: request_id.clamp(0, 65535) as u16,
            agree,
        })
    }

    /// Queues `[8, 1]` `_move_potal_request_clzo` map portal warp request.
    #[func]
    pub fn send_portal_move(&mut self, portal_index: i32) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::SendPortalMove {
                portal_index: portal_index.clamp(0, 255) as u8,
            })
    }

    /// Queues `[251, 10]` optional server atmosphere resync request (`map_id` may be empty for current map).
    #[func]
    pub fn request_atmosphere_sync(&mut self, map_id: GString) -> bool {
        self.ensure_worker()
            .send_command(ClientCommand::RequestAtmosphereSync {
                map_id: map_id.to_string(),
            })
    }

    /// Returns the most recent server `AtmosphereSnapshot` JSON string (or `"{}"` when offline).
    #[func]
    pub fn get_last_atmosphere_snapshot_json(&self) -> GString {
        GString::from(&self.last_atmosphere_snapshot_json)
    }

    /// Non-blocking main-thread poll returning up to `max_events` serialized as a JSON array string.
    /// Returns `"[]"` immediately when the queue is empty (`0` allocations on idle frames).
    #[func]
    pub fn poll_events_json(&mut self, max_events: i32) -> GString {
        let Some(worker) = self.worker.as_ref() else {
            return GString::from("[]");
        };
        let cap = usize::try_from(max_events.max(1)).unwrap_or(128);
        let batch = worker.poll_events(cap);
        if batch.is_empty() {
            return GString::from("[]");
        }
        let mut emit_snapshots: Vec<String> = Vec::new();
        let mut emit_times: Vec<(f32, f32, bool)> = Vec::new();
        let mut emit_weathers: Vec<(String, f32, f32)> = Vec::new();
        let mut emit_wars: Vec<(i32, f32, i32)> = Vec::new();
        for ev in &batch {
            match ev {
                synaptix_protocol::NetworkEvent::PhaseChanged { phase, .. } => {
                    self.active_phase = phase.as_str().to_string();
                }
                synaptix_protocol::NetworkEvent::AtmosphereSnapshotReceived { snapshot } => {
                    if let Ok(json) = serde_json::to_string(snapshot) {
                        self.last_atmosphere_snapshot_json = json.clone();
                        emit_snapshots.push(json);
                    }
                }
                synaptix_protocol::NetworkEvent::WorldTimeSynced { sync } => {
                    emit_times.push((sync.day_fraction, sync.day_length_sec, sync.slew));
                }
                synaptix_protocol::NetworkEvent::WeatherStateSynced { sync } => {
                    emit_weathers.push((sync.state_id.clone(), sync.intensity, sync.transition_sec));
                }
                synaptix_protocol::NetworkEvent::ChipWarPhaseSynced { sync } => {
                    emit_wars.push((
                        i32::from(sync.phase),
                        sync.progress,
                        i32::from(sync.winner_faction),
                    ));
                }
                _ => {}
            }
        }
        for json in emit_snapshots {
            self.base_mut().emit_signal(
                "atmosphere_snapshot_received",
                &[GString::from(&json).to_variant()],
            );
        }
        for (day_frac, day_len, slew) in emit_times {
            self.base_mut().emit_signal(
                "world_time_synced",
                &[
                    day_frac.to_variant(),
                    day_len.to_variant(),
                    slew.to_variant(),
                ],
            );
        }
        for (state_id, intensity, transition_sec) in emit_weathers {
            self.base_mut().emit_signal(
                "weather_state_synced",
                &[
                    GString::from(&state_id).to_variant(),
                    intensity.to_variant(),
                    transition_sec.to_variant(),
                ],
            );
        }
        for (phase, progress, winner_faction) in emit_wars {
            self.base_mut().emit_signal(
                "chip_war_phase_synced",
                &[
                    phase.to_variant(),
                    progress.to_variant(),
                    winner_faction.to_variant(),
                ],
            );
        }
        match serde_json::to_string(&batch) {
            Ok(json) => GString::from(&json),
            Err(_) => GString::from("[]"),
        }
    }

    /// Verifies a local `SynaptixLauncher` signed license cache offline (`0` outbound HTTP).
    #[func]
    pub fn verify_cached_license(
        &self,
        cache_dir_str: GString,
        customer_id_str: GString,
    ) -> VarDictionary {
        let cache_path = cache_dir_str.to_string();
        let cust_id = customer_id_str.to_string();
        let status = verify_launcher_signed_cache(Path::new(&cache_path), &cust_id);
        vdict! {
            "allowed" => status.allowed,
            "outcome" => &GString::from(&status.outcome_slug),
            "revision" => status.revision.unwrap_or(0) as i64,
            "message" => &GString::from(&status.message),
        }
    }

    /// Evaluates the startup offline `SynaptixLicense v1` gate matching `SynaptixLauncher` `launcher-license` cache rules.
    #[func]
    pub fn check_startup_license_gate(
        &self,
        customer_id_str: GString,
        exe_dir_str: GString,
        enforce_strict: bool,
    ) -> VarDictionary {
        let cid_rust = customer_id_str.to_string();
        let exe_rust = exe_dir_str.to_string();
        let cid_opt = (!cid_rust.trim().is_empty()).then_some(cid_rust.as_str());
        let exe_opt = (!exe_rust.trim().is_empty()).then(|| Path::new(exe_rust.as_str()));
        let status = verify_startup_license_gate(cid_opt, exe_opt, enforce_strict);
        vdict! {
            "allowed" => status.allowed,
            "outcome" => &GString::from(&status.outcome_slug),
            "customer_id" => &GString::from(status.customer_id.as_deref().unwrap_or("")),
            "revision" => status.revision.unwrap_or(0) as i64,
            "message" => &GString::from(&status.message),
        }
    }

    #[func]
    pub fn get_active_phase(&self) -> GString {
        GString::from(&self.active_phase)
    }
}

/// `.edf` DataTable loader, localized string lookup, and `SkillForce.edf` weapon/PT prerequisite gate.
#[derive(GodotClass)]
#[class(base = Node)]
pub struct SynaptixDataTableBridge {
    base: Base<Node>,
    ui_strings: HashMap<i32, String>,
    skills: Vec<SkillForceEdfRecord>,
    forces: Vec<SkillForceEdfRecord>,
}

#[godot_api]
impl INode for SynaptixDataTableBridge {
    fn init(base: Base<Node>) -> Self {
        Self {
            base,
            ui_strings: HashMap::new(),
            skills: Vec::new(),
            forces: Vec::new(),
        }
    }
}

#[godot_api]
impl SynaptixDataTableBridge {
    /// Decrypts and indexes `DataTable/<locale>/NDLanguage.edf` (`sub_5DF1A0`).
    #[func]
    pub fn load_nd_language(&mut self, path_str: GString) -> VarDictionary {
        let path_rust = path_str.to_string();
        match load_nd_language_file(Path::new(&path_rust)) {
            Ok((table, cipher)) => {
                let count = table.len() as i64;
                self.ui_strings = table;
                vdict! {
                    "ok" => true,
                    "count" => count,
                    "cipher" => &GString::from(&format!("{cipher:?}")),
                }
            }
            Err(err) => vdict! {
                "ok" => false,
                "error" => &GString::from(&err.to_string()),
            },
        }
    }

    /// Looks up a localized UI string by integer ID (`sub_5DE430` parity).
    #[func]
    pub fn get_ui_string(&self, string_id: i32, fallback: GString) -> GString {
        match self.ui_strings.get(&string_id) {
            Some(val) => GString::from(val),
            None => fallback,
        }
    }

    /// Inspects an OdinTeam `.edf` container and returns its decrypted payload length and table layout.
    #[func]
    pub fn inspect_edf(&self, path_str: GString, is_coded_item_edf: bool) -> VarDictionary {
        let path_rust = path_str.to_string();
        let raw = match std::fs::read(Path::new(&path_rust)) {
            Ok(b) => b,
            Err(e) => {
                return vdict! {
                    "ok" => false,
                    "error" => &GString::from(&e.to_string()),
                };
            }
        };
        let candidates = match decrypt_edf_candidates(&raw) {
            Ok(c) => c,
            Err(e) => {
                return vdict! {
                    "ok" => false,
                    "error" => &GString::from(&e.to_string()),
                };
            }
        };
        let (payload, cipher) = &candidates[0];
        let table_count = if is_coded_item_edf {
            parse_item_coded_sections(payload)
                .map(|s| s.len() as i64)
                .unwrap_or(-1)
        } else {
            parse_record_arrays(payload, 32)
                .map(|s| s.len() as i64)
                .unwrap_or(-1)
        };
        vdict! {
            "ok" => true,
            "payload_bytes" => payload.len() as i64,
            "cipher" => &GString::from(&format!("{cipher:?}")),
            "table_count" => table_count,
        }
    }

    /// Decrypts and indexes `DataTable/SkillForce.edf` (Array 0 Force matrix + Array 1 Combat Skill matrix).
    #[func]
    pub fn load_skill_force_edf(&mut self, path_str: GString) -> VarDictionary {
        let path_rust = path_str.to_string();
        match load_skill_force_edf_file(Path::new(&path_rust)) {
            Ok((skills, forces, cipher)) => {
                let skill_count = skills.len() as i64;
                let force_count = forces.len() as i64;
                self.skills = skills;
                self.forces = forces;
                vdict! {
                    "ok" => true,
                    "skill_count" => skill_count,
                    "force_count" => force_count,
                    "cipher" => &GString::from(&format!("{cipher:?}")),
                }
            }
            Err(err) => vdict! {
                "ok" => false,
                "error" => &GString::from(&err.to_string()),
            },
        }
    }

    /// Takes the client's own table (`res://data/skill_force.json`): `{"skills": [...], "forces": [...]}`.
    /// The player build ships this instead of `SkillForce.edf`.
    #[func]
    pub fn load_skill_force_json(&mut self, text: GString) -> VarDictionary {
        let parsed = serde_json::from_str::<serde_json::Value>(&text.to_string()).and_then(|mut table| {
            let skills: Vec<SkillForceEdfRecord> = serde_json::from_value(table["skills"].take())?;
            let forces: Vec<SkillForceEdfRecord> = serde_json::from_value(table["forces"].take())?;
            Ok((skills, forces))
        });
        match parsed {
            Ok((skills, forces)) => {
                let skill_count = skills.len() as i64;
                let force_count = forces.len() as i64;
                self.skills = skills;
                self.forces = forces;
                vdict! {
                    "ok" => true,
                    "skill_count" => skill_count,
                    "force_count" => force_count,
                }
            }
            Err(err) => vdict! {
                "ok" => false,
                "error" => &GString::from(&err.to_string()),
            },
        }
    }

    #[func]
    pub fn get_skill_catalog_json(&self) -> GString {
        serde_json::to_string(&self.skills)
            .map(|s| GString::from(&s))
            .unwrap_or_else(|_| GString::from("[]"))
    }

    #[func]
    pub fn get_force_catalog_json(&self) -> GString {
        serde_json::to_string(&self.forces)
            .map(|s| GString::from(&s))
            .unwrap_or_else(|_| GString::from("[]"))
    }

    /// Evaluates weapon class & PT mastery prerequisites against the loaded `SkillForce.edf` table.
    #[func]
    pub fn validate_skill_prerequisites(
        &self,
        record_index: i32,
        is_force: bool,
        equipped_weapon_family: GString,
        melee_pt: i32,
        range_pt: i32,
        force_pt: i32,
        practice_bypass: bool,
    ) -> VarDictionary {
        let list = if is_force { &self.forces } else { &self.skills };
        let target_idx = record_index.max(0) as u32;
        let found = list
            .iter()
            .find(|r| r.index == target_idx)
            .or_else(|| list.get(target_idx as usize));

        let Some(rec) = found else {
            return vdict! {
                "allowed" => true,
                "reason" => &GString::from("unindexed_default_allow"),
                "required_pt" => 1_i64,
                "current_pt" => i64::from(if is_force { force_pt } else { melee_pt }),
                "weapon_family" => &GString::from("ANY"),
                "skill_name" => &GString::from(""),
            };
        };

        let cur_pt = match rec.mastery_class {
            0 => melee_pt,
            1 | 2 => range_pt,
            3 => force_pt,
            _ => melee_pt.max(range_pt),
        };
        let req_pt = i32::from(rec.required_pt);
        let wpn_up = equipped_weapon_family.to_string().to_ascii_uppercase();
        let weapon_ok = rec.weapon_family == "ANY" || rec.weapon_family == wpn_up;
        let pt_ok = cur_pt >= req_pt;

        if practice_bypass {
            return vdict! {
                "allowed" => true,
                "reason" => &GString::from(if weapon_ok && pt_ok { "ok" } else { "practice_bypass" }),
                "required_pt" => i64::from(req_pt),
                "current_pt" => i64::from(cur_pt),
                "weapon_family" => &GString::from(&rec.weapon_family),
                "skill_name" => &GString::from(&rec.name),
            };
        }

        if !weapon_ok {
            let msg = format!("Requires {} weapon (equipped: {})", rec.weapon_family, wpn_up);
            return vdict! {
                "allowed" => false,
                "reason" => &GString::from(&msg),
                "required_pt" => i64::from(req_pt),
                "current_pt" => i64::from(cur_pt),
                "weapon_family" => &GString::from(&rec.weapon_family),
                "skill_name" => &GString::from(&rec.name),
            };
        }
        if !pt_ok {
            let msg = format!("Requires {} >= {} PT (current: {} PT)", rec.category, req_pt, cur_pt);
            return vdict! {
                "allowed" => false,
                "reason" => &GString::from(&msg),
                "required_pt" => i64::from(req_pt),
                "current_pt" => i64::from(cur_pt),
                "weapon_family" => &GString::from(&rec.weapon_family),
                "skill_name" => &GString::from(&rec.name),
            };
        }

        vdict! {
            "allowed" => true,
            "reason" => &GString::from("ok"),
            "required_pt" => i64::from(req_pt),
            "current_pt" => i64::from(cur_pt),
            "weapon_family" => &GString::from(&rec.weapon_family),
            "skill_name" => &GString::from(&rec.name),
        }
    }
}
