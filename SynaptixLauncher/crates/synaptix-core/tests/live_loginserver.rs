//! Opt-in check against a running LoginServer on 127.0.0.1:10001:
//! `cargo test -p synaptix-core --test live_loginserver -- --ignored --nocapture`
//! Uses an account name that cannot exist, so no real credentials are involved.
use std::net::SocketAddr;

use synaptix_core::network::{client, packets, NetError};

#[test]
#[ignore]
fn unknown_account_is_rejected_by_the_real_server() {
    let addr: SocketAddr = "127.0.0.1:10001".parse().unwrap();
    let mut stream = client::connect(addr).expect("LoginServer must be running on 127.0.0.1:10001");
    let err = client::login_flow(&mut stream, "zz_no_such_acct", "zz_not_a_pw", packets::DEFAULT_VERSION)
        .expect_err("an unknown account must not log in");
    println!("server answered: {err:?}");
    assert!(matches!(err, NetError::Rejected(_)), "expected a login rejection, got {err:?}");
}
