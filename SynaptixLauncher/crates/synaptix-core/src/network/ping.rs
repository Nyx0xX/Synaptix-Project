//! TCP connect ping used for gate and server-slot status (mapping §6).
use std::net::{SocketAddr, TcpStream};
use std::time::{Duration, Instant};

/// Same budget as the legacy launcher.
pub const PING_TIMEOUT: Duration = Duration::from_millis(600);

/// Milliseconds to open a TCP connection, or `None` when it fails or times out.
pub fn tcp_ping(addr: SocketAddr, timeout: Duration) -> Option<u32> {
    let started = Instant::now();
    TcpStream::connect_timeout(&addr, timeout).ok()?;
    Some(u32::try_from(started.elapsed().as_millis()).unwrap_or(u32::MAX))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::TcpListener;

    #[test]
    fn reachable_listener_gives_a_time() {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        assert!(tcp_ping(l.local_addr().unwrap(), PING_TIMEOUT).is_some());
    }

    #[test]
    fn closed_port_gives_none() {
        let addr = {
            let l = TcpListener::bind("127.0.0.1:0").unwrap();
            l.local_addr().unwrap()
        };
        assert!(tcp_ping(addr, PING_TIMEOUT).is_none());
    }
}
