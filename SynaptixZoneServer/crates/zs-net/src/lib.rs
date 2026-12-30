//! Async `tokio` Game Gate (`TCP :27780`, `ClientLine`) implementing `CMainThread::NetworkInit`
//! (`0x14017FC20`), `CNetworkEX::DataAnalysis` (`0x14016EA80`), encrypt-once `CircleReport`
//! broadcast fan-out, and Anti-SpeedHack (`[102, 2..3]`) session enforcement.

#![allow(non_snake_case, non_camel_case_types)]

use std::net::{IpAddr, SocketAddr};
use std::sync::Arc;
use std::time::{Duration, Instant};

use bytes::Bytes;
use futures::StreamExt;
use parking_lot::RwLock;
use tokio::io::AsyncWriteExt;
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{mpsc, watch};
use tokio_util::codec::FramedRead;
use zs_crypto::{generate_challenge_key, VCAES};
use zs_protocol::frame::{
    EncryptedZoneCodec, RfFrame, SpeedHackVerdict, _check_speed_hack_ans, _check_speed_hack_ask,
};
use zs_protocol::MAX_PLAYER;
use zs_sim::{ClientGateCommand, ClientGateEvent};
use zs_world::{CircleReportTarget, PlayerBitset};

/// Pre-allocated `2,532`-slot outbound raw-ciphertext sender table (`CNetProcess` @ `0x1403C7840`).
/// Stores `mpsc::Sender<Bytes>` of pre-encrypted `VCAES` envelopes so `CircleReport` encrypts
/// once and clones `Bytes` (`O(1)` atomic refcount bump) across all AOI recipients.
pub struct CNetProcessHandle {
    aes: VCAES,
    slots: RwLock<Vec<Option<mpsc::Sender<Bytes>>>>,
}

impl Default for CNetProcessHandle {
    fn default() -> Self {
        Self::new()
    }
}

impl CNetProcessHandle {
    pub fn new() -> Self {
        Self {
            aes: VCAES::new_server(),
            slots: RwLock::new((0..MAX_PLAYER).map(|_| None).collect()),
        }
    }

    /// Allocates the lowest available client slot `0..2532` (`CNetProcess::wt_AcceptClient` @ `0x1403C9A30`).
    pub fn allocate_slot(&self, tx: mpsc::Sender<Bytes>) -> Option<u16> {
        let mut guard = self.slots.write();
        for (i, entry) in guard.iter_mut().enumerate() {
            if entry.is_none() {
                *entry = Some(tx);
                return Some(i as u16);
            }
        }
        None
    }

    /// Releases a client slot (`CNetProcess::wt_CloseClient` @ `0x1403C9B20`).
    pub fn release_slot(&self, slot: u16) {
        let idx = usize::from(slot);
        if let Some(entry) = self.slots.write().get_mut(idx) {
            *entry = None;
        }
    }

    /// Native: `CNetProcess::LoadSendMsg` (`[u8; 2]` overload) @ `0x1403CACB0` (`.c:521466-521608`).
    pub fn LoadSendMsg(&self, dwClientIndex: u16, pbyType: [u8; 2], payload: Bytes) -> bool {
        let frame = RfFrame::new(pbyType[0], pbyType[1], payload);
        let Ok(enc) = frame.encode_encrypted(&self.aes) else {
            return false;
        };
        let guard = self.slots.read();
        if let Some(Some(tx)) = guard.get(usize::from(dwClientIndex)) {
            queue(dwClientIndex, tx, enc)
        } else {
            false
        }
    }

    /// Native: `CNetProcess::LoadSendMsg` (`u16` packed opcode overload) @ `0x1403CB2E0` (`.c:521609-521633`).
    /// Logged in `docs/SYMBOL_CONCORDANCE.md` (`CNetProcessHandle::LoadSendMsg_Word`).
    pub fn LoadSendMsg_Word(&self, dwClientIndex: u16, wType: u16, payload: Bytes) -> bool {
        let pbyType = [(wType & 0xFF) as u8, (wType >> 8) as u8];
        self.LoadSendMsg(dwClientIndex, pbyType, payload)
    }

    pub fn encrypt_frame(&self, frame: &RfFrame) -> Option<Bytes> {
        frame.encode_encrypted(&self.aes).ok()
    }
}

/// Queues a packet for a client. A full queue loses it: the original closes the connection then
/// (`ExpulsionSocket`, `.c:521543`); here only the log tells it.
fn queue(slot: u16, tx: &mpsc::Sender<Bytes>, packet: Bytes) -> bool {
    match tx.try_send(packet) {
        Ok(()) => true,
        Err(mpsc::error::TrySendError::Full(_)) => {
            tracing::warn!(slot, "send queue full, packet lost");
            false
        }
        Err(mpsc::error::TrySendError::Closed(_)) => false,
    }
}

impl CircleReportTarget for CNetProcessHandle {
    fn CircleReport(&self, recipients: &PlayerBitset, encrypted_envelope: Bytes) {
        let guard = self.slots.read();
        for slot in recipients.iter_slots() {
            if let Some(Some(tx)) = guard.get(usize::from(slot)) {
                queue(slot, tx, encrypted_envelope.clone());
            }
        }
    }

    fn CircleReport_ExceptSerial(
        &self,
        recipients: &PlayerBitset,
        except_slot: Option<u16>,
        encrypted_envelope: Bytes,
    ) {
        let guard = self.slots.read();
        for slot in recipients.iter_slots() {
            if Some(slot) == except_slot {
                continue;
            }
            if let Some(Some(tx)) = guard.get(usize::from(slot)) {
                queue(slot, tx, encrypted_envelope.clone());
            }
        }
    }
}

#[derive(Debug, Clone)]
pub struct GateServerConfig {
    pub bind_addr: SocketAddr,
    pub enable_speed_hack_check: bool,
}

/// Runs the `:27780` Game Gate TCP listener and outbound command dispatcher.
/// Native: `CMainThread::NetworkInit` @ `0x14017FC20` (`ClientLine`, `m_wPort = 27780`, `m_wSocketMaxNum = 2532`).
pub async fn serve_client_gate(
    listener: TcpListener,
    cfg: GateServerConfig,
    net_handle: Arc<CNetProcessHandle>,
    sim_tx: flume::Sender<ClientGateEvent>,
    sim_cmd_rx: flume::Receiver<ClientGateCommand>,
    mut shutdown_rx: watch::Receiver<bool>,
) {
    let cmd_net = Arc::clone(&net_handle);
    let mut cmd_shutdown = shutdown_rx.clone();
    let cmd_driver = tokio::spawn(async move {
        loop {
            tokio::select! {
                _ = cmd_shutdown.changed() => {
                    if *cmd_shutdown.borrow() {
                        break;
                    }
                }
                cmd = sim_cmd_rx.recv_async() => {
                    match cmd {
                        Ok(ClientGateCommand::SendFrame { slot, frame }) => {
                            let _ = cmd_net.LoadSendMsg(slot, [frame.type0, frame.type1], frame.payload);
                        }
                        Ok(ClientGateCommand::CircleReport {
                            recipients,
                            except_slot,
                            frame,
                        }) => {
                            if let Some(enc) = cmd_net.encrypt_frame(&frame) {
                                if except_slot.is_some() {
                                    cmd_net.CircleReport_ExceptSerial(&recipients, except_slot, enc);
                                } else {
                                    cmd_net.CircleReport(&recipients, enc);
                                }
                            }
                        }
                        Ok(ClientGateCommand::CloseSlot {
                            slot,
                            account_serial,
                            opcode,
                            reason,
                        }) => {
                            tracing::warn!(
                                slot,
                                account_serial,
                                opcode = ?opcode,
                                reason,
                                "Gate releasing client slot on CloseSlot"
                            );
                            cmd_net.release_slot(slot);
                        }
                        Err(_) => break,
                    }
                }
            }
        }
    });

    loop {
        tokio::select! {
            _ = shutdown_rx.changed() => {
                if *shutdown_rx.borrow() {
                    break;
                }
            }
            acc = listener.accept() => {
                let (stream, peer) = match acc {
                    Ok(v) => v,
                    Err(e) => {
                        tracing::warn!("ClientLine (:27780) accept error: {e}");
                        continue;
                    }
                };
                let peer_ipv4 = match peer.ip() {
                    IpAddr::V4(v4) => v4.octets(),
                    IpAddr::V6(_) => {
                        drop(stream);
                        continue;
                    }
                };
                let (out_tx, out_rx) = mpsc::channel::<Bytes>(SEND_QUEUE);
                let Some(slot) = net_handle.allocate_slot(out_tx.clone()) else {
                    tracing::warn!(peer = %peer, "ClientLine (:27780) full (2532/2532); dropping connection");
                    drop(stream);
                    continue;
                };

                let nh = Arc::clone(&net_handle);
                let stx = sim_tx.clone();
                let enable_sh = cfg.enable_speed_hack_check;
                tokio::spawn(async move {
                    drive_client_socket(stream, slot, peer_ipv4, enable_sh, nh, stx, out_tx, out_rx).await;
                });
            }
        }
    }

    cmd_driver.abort();
}

/// Packets that wait for one client. The original keeps 40,000 bytes (`.c:208796`), about 1,300
/// packets of a usual size; entering a crowded map sends some hundred in one tick.
const SEND_QUEUE: usize = 2_048;
/// Silence after which the server shows that it is alive (`0x9C4`).
const KEEPALIVE_AFTER: Duration = Duration::from_millis(2_500);
/// `m_dwRecvPopMissTime` (`.c:521333`): a packet must be complete after this time.
const UNFINISHED_AFTER: Duration = Duration::from_millis(5_000);
/// Our own limit: a connection that never enters the world gives its place back.
const ENTER_WITHIN: Duration = Duration::from_secs(30);
/// `_CkeckSpeedHackDeley` (`.c:522228`).
const ANSWER_WITHIN: Duration = Duration::from_secs(180);
/// Answers a little too early that are accepted (`m_bySpeedHackContCount`).
const EARLY_ANSWERS: u8 = 5;

/// The speed check of one connection (`_InternalPacketProcess`, `.c:522030-522110`). The client
/// waits five seconds of its own clock before it answers, so an early answer means a fast clock.
#[derive(Debug, Default)]
struct SpeedCheck {
    asked: Option<([u32; 4], Instant)>,
    early: u8,
    /// One question got no answer in time and was asked again.
    missed: bool,
}

impl SpeedCheck {
    fn ask(&mut self, net: &CNetProcessHandle, out: &mpsc::Sender<Bytes>) {
        let key = generate_challenge_key();
        if let Some(enc) = net.encrypt_frame(&_check_speed_hack_ask { dwKey: key }.to_frame()) {
            self.asked = Some((key, Instant::now()));
            let _ = out.try_send(enc);
        }
    }

    fn is_late(&self) -> bool {
        self.asked.is_some_and(|(_, at)| at.elapsed() > ANSWER_WITHIN)
    }

    fn is_ignored(&self) -> bool {
        self.missed && self.is_late()
    }

    /// Whether the client may stay.
    fn answered(&mut self, ans: &_check_speed_hack_ans, slot: u16) -> bool {
        let Some((key, at)) = self.asked.take() else { return true };
        let elapsed_ms = at.elapsed().as_millis() as u64;
        self.missed = false;
        let stays = match ans.verify(&key, elapsed_ms) {
            SpeedHackVerdict::Valid => return true,
            SpeedHackVerdict::WarnFastResponse { .. } => {
                self.early = self.early.saturating_add(1);
                self.early <= EARLY_ANSWERS
            }
            SpeedHackVerdict::KickKeyMismatch | SpeedHackVerdict::KickTooFast { .. } => false,
        };
        tracing::warn!(slot, elapsed_ms, early = self.early, stays, "SH: early or wrong answer");
        stays
    }
}

#[allow(clippy::too_many_arguments)]
async fn drive_client_socket(
    stream: TcpStream,
    slot: u16,
    peer_ipv4: [u8; 4],
    enable_speed_hack_check: bool,
    net_handle: Arc<CNetProcessHandle>,
    sim_tx: flume::Sender<ClientGateEvent>,
    out_tx: mpsc::Sender<Bytes>,
    mut out_rx: mpsc::Receiver<Bytes>,
) {
    let _ = stream.set_nodelay(true);
    let (read_half, mut write_half) = stream.into_split();
    let mut reader = FramedRead::new(read_half, EncryptedZoneCodec::new_server());

    // `CNetProcess::_CheckSend` (`.c:521748`): a sign of life after 2.5 seconds without any packet.
    let keepalive = net_handle.encrypt_frame(&RfFrame::new(101, 1, vec![0]));
    let writer = tokio::spawn(async move {
        loop {
            let buf = match tokio::time::timeout(KEEPALIVE_AFTER, out_rx.recv()).await {
                Ok(Some(buf)) => buf,
                Ok(None) => break,
                Err(_) => match &keepalive {
                    Some(buf) => buf.clone(),
                    None => continue,
                },
            };
            if write_half.write_all(&buf).await.is_err() {
                break;
            }
        }
    });

    let _ = sim_tx.try_send(ClientGateEvent::Connected { slot, peer_ipv4 });

    let mut speed_check = SpeedCheck::default();
    let mut entered = false;
    let connected_at = Instant::now();
    // Bytes of an unfinished packet at the last timeout.
    let mut unfinished = 0;

    loop {
        let res = match tokio::time::timeout(UNFINISHED_AFTER, reader.next()).await {
            Ok(Some(res)) => res,
            Ok(None) => break,
            Err(_) => {
                let waiting = reader.read_buffer().len();
                if waiting > 0 && waiting == unfinished {
                    tracing::warn!(slot, waiting, "ClientLine: packet never finished");
                    break;
                }
                unfinished = waiting;
                if !entered && connected_at.elapsed() > ENTER_WITHIN {
                    break;
                }
                continue;
            }
        };
        unfinished = 0;
        let frame = match res {
            Ok(f) => f,
            Err(e) => {
                tracing::debug!(slot, "ClientLine VCAES frame error: {e}");
                break;
            }
        };

        if frame.is_keepalive() {
            if (frame.type0, frame.type1) == (101, 1) {
                if let Some(enc) = net_handle.encrypt_frame(&RfFrame::new(101, 2, vec![0])) {
                    let _ = out_tx.try_send(enc);
                }
            }
            continue;
        }

        if speed_check.is_ignored() {
            tracing::warn!(slot, "SH: XX no answer to the speed check; kicking client");
            break;
        }

        // Synaptix.dll Ping Overlay (`0xFFF8`): echo exact 8 plaintext bytes `[8u16, 0xFFF8u16, tick_ms: u32]`
        // (`SynaptixGuard/src/client/mods/Ping.cpp:28-55`).
        if (frame.type0, frame.type1) == (0xF8, 0xFF) && frame.payload.len() == 4 {
            let tick_ms = u32::from_le_bytes([
                frame.payload[0],
                frame.payload[1],
                frame.payload[2],
                frame.payload[3],
            ]);
            tracing::trace!(
                slot,
                tick_ms,
                "Synaptix.dll 0xFFF8 ping received; echoing 8B plaintext pong"
            );
            let mut pong = [0u8; 8];
            pong[0] = 0x08;
            pong[1] = 0x00;
            pong[2] = 0xF8;
            pong[3] = 0xFF;
            pong[4..8].copy_from_slice(&frame.payload[..4]);
            let _ = out_tx.try_send(Bytes::copy_from_slice(&pong));
            continue;
        }

        // Intercept Anti-SpeedHack `[102, 3]` (`CNetProcess::_InternalPacketProcess` @ `0x1403CC040`)
        if (frame.type0, frame.type1) == (102, 3) {
            let Ok(ans) = _check_speed_hack_ans::from_payload(&frame.payload) else { break };
            if !speed_check.answered(&ans, slot) {
                break;
            }
            // The next question goes out at once, so the clock of the client is always watched.
            speed_check.ask(&net_handle, &out_tx);
            continue;
        }

        // Issue initial `[102, 2]` SpeedHack challenge right after `[1, 1]` (`CNetworkEX::EnterWorldRequest` `.c:197418`)
        let is_enter_world = (frame.type0, frame.type1) == (1, 1);
        if sim_tx
            .try_send(ClientGateEvent::Packet {
                slot,
                peer_ipv4,
                frame,
            })
            .is_err()
        {
            break;
        }

        if is_enter_world && enable_speed_hack_check && !entered {
            speed_check.ask(&net_handle, &out_tx);
        } else if speed_check.is_late() {
            speed_check.missed = true;
            speed_check.ask(&net_handle, &out_tx);
        }
        entered |= is_enter_world;
    }

    net_handle.release_slot(slot);
    let _ = sim_tx.try_send(ClientGateEvent::Disconnected { slot });
    writer.abort();
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_few_early_answers_pass_and_then_the_client_is_out() {
        let mut check = SpeedCheck::default();
        let key = [1, 2, 3, 4];
        let ans = _check_speed_hack_ans { dwKey: zs_crypto::CalcCodeKey(&key) };
        let mut after = |ms: u64| {
            check.asked = Some((key, Instant::now().checked_sub(Duration::from_millis(ms)).unwrap()));
            check.answered(&ans, 0)
        };
        assert!(after(5_100));
        assert!((0..EARLY_ANSWERS).all(|_| after(4_800)));
        assert!(after(5_100) && !after(4_800));
        assert!(!after(4_000));
        check.asked = Some(([9; 4], Instant::now()));
        assert!(!check.answered(&ans, 0), "wrong key");
    }

    #[test]
    fn circle_report_fans_out_single_encrypted_buffer_across_aoi_recipients() {
        let net = CNetProcessHandle::new();
        let (tx0, mut rx0) = mpsc::channel(4);
        let (tx1, mut rx1) = mpsc::channel(4);
        assert_eq!(net.allocate_slot(tx0), Some(0));
        assert_eq!(net.allocate_slot(tx1), Some(1));

        let frame = RfFrame::new(4, 20, vec![0x11; 10]); // [4, 20] _player_stop_zocl
        let enc = net.encrypt_frame(&frame).unwrap();

        let mut aoi = PlayerBitset::EMPTY;
        aoi.insert(0);
        aoi.insert(1);
        net.CircleReport_ExceptSerial(&aoi, Some(0), enc.clone());

        assert!(rx0.try_recv().is_err());
        assert_eq!(rx1.try_recv().unwrap(), enc);
    }

    #[tokio::test]
    async fn tcp_27780_vcaes_loopback_drives_handshake_lobby_create_select_download_and_spawn() {
        use std::time::Duration;
        use zs_auth_link::{AccountLineEvent, AccountLineOutbound, _trans_account_inform_acwr};
        use zs_crypto::CalcCodeKey;
        use zs_data::_map_fld;
        use zs_db::{DqsCompletion, DqsRequest, InMemoryCharacterStore};
        use zs_protocol::frame::MAX_WIRE_FRAME_SIZE;
        use zs_protocol::gate_wire::{
            _add_char_request_zone, _add_char_result_zone, _base_download_result_zocl,
            _enter_world_request_zone, _enter_world_result_zone, _new_pos_start_request_clzo,
            _new_pos_start_result_zocl, _reged_char_request_zone, _reged_char_result_zone,
            _sel_char_request_zone, _sel_char_result_zone,
        };
        use zs_protocol::{DEFAULT_CLIENT_VER_CHECK_KEY, _GLBID, _SYSTEMTIME};
        use zs_sim::{CMainThread, SimConfig};
        use zs_world::{CBsp, CMapData};

        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let (shutdown_tx, shutdown_rx) = watch::channel(false);

        let (_auth_ev_tx, auth_ev_rx) = flume::bounded::<AccountLineEvent>(64);
        let (auth_out_tx, _auth_out_rx) = flume::bounded::<AccountLineOutbound>(64);
        let (gate_ev_tx, gate_ev_rx) = flume::bounded::<ClientGateEvent>(256);
        let (gate_cmd_tx, gate_cmd_rx) = flume::bounded::<ClientGateCommand>(256);
        let (dqs_req_tx, dqs_req_rx) = flume::bounded::<DqsRequest>(256);
        let (dqs_done_tx, dqs_done_rx) = flume::bounded::<DqsCompletion>(256);

        let dqs_worker = InMemoryCharacterStore::new().spawn_dqs_worker(
            dqs_req_rx,
            dqs_done_tx,
            shutdown_rx.clone(),
        );

        let net_handle = Arc::new(CNetProcessHandle::new());
        let gate_task = tokio::spawn(serve_client_gate(
            listener,
            GateServerConfig {
                bind_addr: addr,
                enable_speed_hack_check: false,
            },
            Arc::clone(&net_handle),
            gate_ev_tx,
            gate_cmd_rx,
            shutdown_rx.clone(),
        ));

        let mixed_key = CalcCodeKey(&[0x11, 0x22, 0x33, 0x44]);
        let hq_map = CMapData::OpenMap(
            _map_fld {
                m_dwIndex: 0,
                m_strCode: "NeutralBS1".to_string(),
                m_strFileName: "NeutralBS1".to_string(),
                m_nRaceVillageCode: 0,
                m_nRadius: 7,
                ..Default::default()
            },
            CBsp {
                m_bLoaded: true,
                bb_min: [-2000, -500, -2000],
                bb_max: [2000, 500, 2000],
                ..Default::default()
            },
        );
        let mut sim = CMainThread::new(SimConfig::default(), vec![hq_map]);
        assert_eq!(
            sim.pc_TransIPKeyInform(_trans_account_inform_acwr {
                gidGlobal: _GLBID { dwIndex: 1, dwSerial: 99 },
                dwKey: mixed_key,
                dwClientIP: [127, 0, 0, 1],
                dwAccountSerial: 777,
                szAccountID: "nyx".to_string(),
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
            }),
            0
        );

        let sim_shutdown = shutdown_rx.clone();
        let sim_driver = tokio::spawn(async move {
            while !*sim_shutdown.borrow() {
                sim.OnRun(
                    &auth_ev_rx,
                    &auth_out_tx,
                    &gate_ev_rx,
                    &gate_cmd_tx,
                    &dqs_done_rx,
                    &dqs_req_tx,
                );
                tokio::time::sleep(Duration::from_millis(5)).await;
            }
        });

        let stream = TcpStream::connect(addr).await.unwrap();
        let (r_half, mut w_half) = stream.into_split();
        let client_aes = VCAES::new_client_counterpart();
        let mut reader = FramedRead::new(
            r_half,
            EncryptedZoneCodec::with_aes(client_aes, MAX_WIRE_FRAME_SIZE),
        );

        // [1, 1] -> [1, 2]
        let enter = _enter_world_request_zone {
            dwAccountSerial: 777,
            dwMasterKey: mixed_key,
            bFullMode: true,
            dwProtocolVer: 100_644,
            szClientVerCheckKey: DEFAULT_CLIENT_VER_CHECK_KEY.to_string(),
        }
        .encode()
        .encode_encrypted(&client_aes)
        .unwrap();
        w_half.write_all(&enter).await.unwrap();
        let f_enter = reader.next().await.unwrap().unwrap();
        assert_eq!(_enter_world_result_zone::decode(&f_enter.payload).unwrap().byResult, 0);

        // [1, 8] -> [1, 9] + [1, 21] + [13, 133]
        w_half
            .write_all(&_reged_char_request_zone.encode().encode_encrypted(&client_aes).unwrap())
            .await
            .unwrap();
        let f_reg = reader.next().await.unwrap().unwrap();
        assert_eq!(_reged_char_result_zone::decode(&f_reg.payload).unwrap().byCharNum, 0);
        assert_eq!(reader.next().await.unwrap().unwrap().type1, 21);
        assert_eq!(reader.next().await.unwrap().unwrap().type1, 133);

        // [1, 10] -> [1, 11]
        let add = _add_char_request_zone {
            bySlotIndex: 0,
            wszCharName: "NyxGate".to_string(),
            byRaceSexCode: 0,
            szClassCode: "BWB0".to_string(),
            dwBaseShape: 0,
        }
        .encode()
        .encode_encrypted(&client_aes)
        .unwrap();
        w_half.write_all(&add).await.unwrap();
        let f_add = reader.next().await.unwrap().unwrap();
        assert_eq!(_add_char_result_zone::decode(&f_add.payload).unwrap().byRetCode, 0);

        // [1, 14] -> [8, 5] + [1, 15]
        let sel = _sel_char_request_zone { bySlotIndex: 0 }
            .encode()
            .encode_encrypted(&client_aes)
            .unwrap();
        w_half.write_all(&sel).await.unwrap();
        assert_eq!(reader.next().await.unwrap().unwrap().type0, 8);
        let f_sel = reader.next().await.unwrap().unwrap();
        assert_eq!(_sel_char_result_zone::decode(&f_sel.payload).unwrap().byRetCode, 0);

        // 10-packet download burst + [3, 1] -> [3, 2] (no [29, 2] for free/zero-date accounts)
        for (t0, t1, body) in [
            (3u8, 3u8, vec![]),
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
            let enc_pkt = RfFrame::new(t0, t1, body).encode_encrypted(&client_aes).unwrap();
            w_half.write_all(&enc_pkt).await.unwrap();
        }

        let f_base = reader.next().await.unwrap().unwrap();
        assert_eq!(_base_download_result_zocl::decode(&f_base.payload).unwrap().wZoneIndex, 0);
        for _ in 0..9 {
            let _ = reader.next().await.unwrap().unwrap();
        }
        // Spawn: ore amount, PvP view, race leaders and their record, greetings, potion time, skill
        // delays, element tolerance, play time, ship, action points, cash events, class refining, own auctions, region,
        // trade rates, own state, then the position.
        let mut told = Vec::new();
        let f_spawn = loop {
            let f = reader.next().await.unwrap().unwrap();
            if (f.type0, f.type1) == (3, 2) {
                break f;
            }
            told.push((f.type0, f.type1));
        };
        assert_eq!(
            told,
            [
                (14, 68), (14, 69), (13, 124), (13, 101), (13, 123), (2, 11), (2, 11), (3, 60), (3, 56), (11, 20),
                (13, 143), (33, 1), (11, 37), (57, 7), (59, 17), (30, 25), (30, 26), (30, 39), (8, 6), (12, 14), (12, 15), (4, 25),
            ]
        );
        assert_eq!(_new_pos_start_result_zocl::decode(&f_spawn.payload).unwrap().byMapInMode, 0);

        let _ = shutdown_tx.send(true);
        let _ = gate_task.await;
        let _ = dqs_worker.await;
        let _ = sim_driver.await;
    }
}
