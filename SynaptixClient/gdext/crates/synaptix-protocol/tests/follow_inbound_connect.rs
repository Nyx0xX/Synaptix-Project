//! The server's answer (`[21,8]`) is what moves the client to the ZoneServer, so the worker
//! has to open the new socket after inbound bytes too, not only after a command from the game.

use std::io::{Read, Write};
use std::net::{SocketAddr, TcpListener};
use std::thread;
use std::time::Duration;

use synaptix_protocol::{ClientCommand, NetworkEvent, NetworkWorkerHandle, ProtocolAdapter, SessionPhase};

/// Connects to `login` on a command; when `login` answers, moves to `zone` and says "enter".
struct Handoff {
    login: SocketAddr,
    zone: SocketAddr,
    pending: Option<SocketAddr>,
}

impl ProtocolAdapter for Handoff {
    fn adapter_name(&self) -> &'static str { "Handoff" }
    fn phase(&self) -> SessionPhase { SessionPhase::Disconnected }
    fn uses_encrypted_envelope(&self) -> bool { false }
    fn handle_command(&mut self, _: ClientCommand, _: u64, out: &mut Vec<Vec<u8>>, _: &mut Vec<NetworkEvent>) {
        self.pending = Some(self.login);
        out.push(b"hello".to_vec());
    }
    fn on_inbound_bytes(&mut self, raw: &[u8], _: u64, out: &mut Vec<Vec<u8>>, _: &mut Vec<NetworkEvent>) {
        if raw == b"go" {
            self.pending = Some(self.zone);
            out.push(b"enter".to_vec());
        }
    }
    fn on_tick(&mut self, _: u64, _: &mut Vec<Vec<u8>>, _: &mut Vec<NetworkEvent>) {}
    fn take_pending_connect(&mut self) -> Option<(SocketAddr, bool)> {
        self.pending.take().map(|a| (a, false))
    }
}

#[test]
fn inbound_answer_moves_the_next_frame_to_the_new_server() {
    let login = TcpListener::bind("127.0.0.1:0").unwrap();
    let zone = TcpListener::bind("127.0.0.1:0").unwrap();
    let adapter = Handoff { login: login.local_addr().unwrap(), zone: zone.local_addr().unwrap(), pending: None };
    let worker = NetworkWorkerHandle::spawn_with_adapter(Box::new(adapter));

    let login_thread = thread::spawn(move || {
        let (mut s, _) = login.accept().unwrap();
        s.set_read_timeout(Some(Duration::from_secs(3))).unwrap();
        let mut hello = [0u8; 5];
        s.read_exact(&mut hello).unwrap();
        s.write_all(b"go").unwrap();
        // Everything that still arrives on the login socket after its answer.
        let mut rest = Vec::new();
        let _ = s.read_to_end(&mut rest);
        rest
    });
    assert!(worker.send_command(ClientCommand::SelectWorld { world_index: 0 }));

    zone.set_nonblocking(true).unwrap();
    let mut got = Vec::new();
    for _ in 0..200 {
        if let Ok((mut s, _)) = zone.accept() {
            s.set_nonblocking(false).unwrap();
            s.set_read_timeout(Some(Duration::from_secs(3))).unwrap();
            let mut enter = [0u8; 5];
            s.read_exact(&mut enter).unwrap();
            got = enter.to_vec();
            break;
        }
        thread::sleep(Duration::from_millis(10));
    }
    let sent_to_login = login_thread.join().unwrap();
    assert_eq!(String::from_utf8_lossy(&sent_to_login), "", "bytes for the new server went to the old one");
    assert_eq!(got, b"enter", "the new server was never connected");
}

/// An account with no character: the server marks all three slots `0xFF`.
#[test]
fn empty_lobby_slots_are_not_characters() {
    use synaptix_protocol::packets::decode_reged_char_result;
    use synaptix_protocol::WireMessage;
    let mut payload = vec![0u8; 221];
    for i in 0..3 {
        let base = 14 + i * 69;
        payload[base + 17..base + 21].copy_from_slice(&u32::MAX.to_le_bytes());
        payload[base + 21] = 0xFF;
        payload[base + 22] = 0xFF;
    }
    let (ret, characters) = decode_reged_char_result(&WireMessage { msg_type: 1, sub_type: 9, payload }).unwrap();
    assert_eq!(ret, 0);
    assert!(characters.is_empty(), "empty slots listed as characters: {characters:?}");
}
