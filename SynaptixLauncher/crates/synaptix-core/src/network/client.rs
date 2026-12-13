//! LoginServer conversation over any byte stream: login → world list → enter world.
//! Packets that are not the awaited reply (stray notices the server may add) are skipped.
use std::io::{Read, Write};
use std::net::{SocketAddr, TcpStream};
use std::time::Duration;

use super::frame::read_frame;
use super::packets;
use super::responses::{self, LoginOk, World, WorldEndpoint};
use super::NetError;

pub const CONNECT_TIMEOUT: Duration = Duration::from_secs(5);
pub const IO_TIMEOUT: Duration = Duration::from_secs(10);
/// Unrelated frames tolerated while waiting for one reply.
const MAX_SKIPPED: usize = 8;

const OP_CRYPT_KEY: [u8; 2] = [0x15, 0x0D];
const OP_LOGIN: [u8; 2] = [0x15, 0x04];
const OP_WORLD_LIST: [u8; 2] = [0x15, 0x06];
const OP_ENTER_WORLD: [u8; 2] = [0x15, 0x08];

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Session {
    pub login: LoginOk,
    pub worlds: Vec<World>,
}

/// TCP connection with the launcher's timeouts (5 s connect, 10 s read/write).
pub fn connect(addr: SocketAddr) -> Result<TcpStream, NetError> {
    let stream = TcpStream::connect_timeout(&addr, CONNECT_TIMEOUT)?;
    stream.set_nodelay(true)?;
    stream.set_read_timeout(Some(IO_TIMEOUT))?;
    stream.set_write_timeout(Some(IO_TIMEOUT))?;
    Ok(stream)
}

fn send<S: Write>(s: &mut S, packet: &[u8]) -> Result<(), NetError> {
    s.write_all(packet)?;
    s.flush()?;
    Ok(())
}

fn expect<S: Read>(s: &mut S, opcode: [u8; 2]) -> Result<Vec<u8>, NetError> {
    for _ in 0..=MAX_SKIPPED {
        let frame = read_frame(s)?;
        if frame[2..4] == opcode {
            return Ok(frame);
        }
    }
    Err(NetError::Protocol("expected reply never arrived"))
}

/// Crypt key → login → select world. A rejected login surfaces as [`NetError::Rejected`].
pub fn login_flow<S: Read + Write>(s: &mut S, user: &str, pass: &str, version: &str) -> Result<Session, NetError> {
    send(s, &packets::crypt_key_request())?;
    let key = responses::parse_crypt_key(&expect(s, OP_CRYPT_KEY)?)?;
    send(s, &packets::login_request(user, pass, key, version))?;
    let login = responses::parse_login(&expect(s, OP_LOGIN)?)?;
    send(s, &packets::select_world())?;
    let frame = expect(s, OP_WORLD_LIST)?;
    if let Some(code) = responses::world_list_status(&frame) {
        log::warn!("[Net] world list refused with code {code}");
        return Err(NetError::Rejected(code));
    }
    let worlds = responses::parse_world_list(&frame);
    // Names and flags only, no secrets: this is what the server sent for the world list.
    log::info!("[Net] world list: {} world(s)", worlds.len());
    log::debug!("[Net] world list frame ({} bytes, ret {}): {:02x?}", frame.len(), frame.get(4).copied().unwrap_or(0), frame);
    Ok(Session { login, worlds })
}

/// Asks to enter the world at list position `index`; returns the game gate and master keys.
pub fn enter_world<S: Read + Write>(s: &mut S, index: u8) -> Result<WorldEndpoint, NetError> {
    send(s, &packets::enter_world(index))?;
    responses::parse_enter_world(&expect(s, OP_ENTER_WORLD)?)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::TcpListener;
    use std::thread::{self, JoinHandle};

    fn frame(op: [u8; 2], body: &[u8]) -> Vec<u8> {
        let mut f = vec![(body.len() + 4) as u8, 0, op[0], op[1]];
        f.extend_from_slice(body);
        f
    }

    fn read_n(s: &mut TcpStream, n: usize) -> Vec<u8> {
        let mut b = vec![0; n];
        s.read_exact(&mut b).unwrap();
        b
    }

    /// Scripted server: answers each request in `replies`, returns the requests it saw.
    fn serve(replies: Vec<(usize, Vec<Vec<u8>>)>) -> (SocketAddr, JoinHandle<Vec<Vec<u8>>>) {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let handle = thread::spawn(move || {
            let (mut s, _) = listener.accept().unwrap();
            let mut seen = Vec::new();
            for (request_len, frames) in replies {
                seen.push(read_n(&mut s, request_len));
                for f in frames {
                    s.write_all(&f).unwrap();
                }
            }
            seen
        });
        (addr, handle)
    }

    fn login_ok_body() -> Vec<u8> {
        let mut b = vec![0u8; 14];
        b[1..5].copy_from_slice(&77u32.to_le_bytes());
        b[6..10].copy_from_slice(&1u32.to_le_bytes());
        b[13] = 1;
        b
    }

    #[test]
    fn full_login_flow_over_a_socket() {
        let keepalive = frame([0x65, 0], &[]);
        let crypt = frame(OP_CRYPT_KEY, &[0x10, 0x34, 0x12]);
        let world_body = [&[0u8, 0, 0, 1][..], &[1, 6], b"Ether\0", &[0]].concat();
        let (addr, server) = serve(vec![
            (5, vec![keepalive, crypt]),
            (57, vec![frame(OP_LOGIN, &login_ok_body())]),
            (8, vec![frame([0x15, 0x42], &[1, 2]), frame(OP_WORLD_LIST, &world_body)]),
        ]);
        let mut s = connect(addr).unwrap();
        let session = login_flow(&mut s, "user", "pw", packets::DEFAULT_VERSION).unwrap();
        assert_eq!(session.login.account_serial, 77);
        assert!(session.login.is_adult);
        assert_eq!(session.worlds.len(), 1);
        assert_eq!(session.worlds[0].name, "Ether");

        let seen = server.join().unwrap();
        assert_eq!(seen[0], packets::crypt_key_request());
        assert_eq!(seen[1][..4], [57, 0, 0x15, 0x03]);
        assert_eq!(seen[1][4], (b'u' + 0x11) ^ 0x37, "credentials must be sent obfuscated with the server key");
        assert_eq!(seen[2], packets::select_world());
    }

    #[test]
    fn rejected_login_reports_the_code() {
        let (addr, server) = serve(vec![
            (5, vec![frame(OP_CRYPT_KEY, &[0, 0, 0])]),
            (57, vec![frame(OP_LOGIN, &[3; 48])]),
        ]);
        let mut s = connect(addr).unwrap();
        let err = login_flow(&mut s, "u", "p", packets::DEFAULT_VERSION).unwrap_err();
        assert!(matches!(err, NetError::Rejected(3)), "{err:?}");
        server.join().unwrap();
    }

    #[test]
    fn enter_world_returns_endpoint() {
        let mut body = vec![0u8, 127, 0, 0, 1];
        body.extend_from_slice(&7777u16.to_le_bytes());
        body.extend_from_slice(&[9; 16]);
        body.push(1);
        let (addr, server) = serve(vec![(6, vec![frame(OP_ENTER_WORLD, &body)])]);
        let mut s = connect(addr).unwrap();
        let e = enter_world(&mut s, 2).unwrap();
        assert_eq!((e.ip, e.port), ([127, 0, 0, 1], 7777));
        assert_eq!(server.join().unwrap()[0], packets::enter_world(2));
    }

    #[test]
    fn closed_connection_is_an_error() {
        let (addr, server) = serve(vec![(5, vec![])]);
        let mut s = connect(addr).unwrap();
        assert!(matches!(login_flow(&mut s, "u", "p", "4.15"), Err(NetError::Closed(_))));
        server.join().unwrap();
    }

    #[test]
    fn endless_noise_gives_up() {
        let noise = (0..20).map(|_| frame([0x15, 0x99], &[0])).collect();
        let (addr, server) = serve(vec![(5, noise)]);
        let mut s = connect(addr).unwrap();
        assert!(matches!(login_flow(&mut s, "u", "p", "4.15"), Err(NetError::Protocol(_))));
        server.join().unwrap();
    }
}
