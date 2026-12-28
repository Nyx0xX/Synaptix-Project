use super::*;

const REAL: &str = "; Synaptix Launcher Configuration\n[SETTINGS]\nCustCode=SYN-X\nLoginIP=127.0.0.1\nLoginPort=10001\nWorldIP=127.0.0.1\nWorldPort=27780\nNation=PH\nGameDir=D:\\Game\nOverrideWorld=true\n;gate1=Main,127.0.0.1,10001\n";

#[test]
fn reads_the_shipped_file() {
    let s = LauncherSettings::parse(REAL);
    assert_eq!(s.login_addr().unwrap().to_string(), "127.0.0.1:10001");
    assert_eq!((s.world_port, s.override_world, s.nation.as_str()), (27780, true, "PH"));
    assert_eq!(s.game_dir, r"D:\Game");
}

#[test]
fn keys_are_case_insensitive_and_bad_values_keep_defaults() {
    let s = LauncherSettings::parse("loginip = 10.0.0.5\nLOGINPORT=abc\nOverrideWorld=0\n");
    assert_eq!(s.login_ip, "10.0.0.5");
    assert_eq!(s.login_port, 10001);
    assert!(!s.override_world);
}

#[test]
fn resolves_ipv4_literal_and_hostname() {
    assert_eq!(resolve_ipv4("127.0.0.1"), Some(Ipv4Addr::LOCALHOST));
    assert_eq!(resolve_ipv4("localhost"), Some(Ipv4Addr::LOCALHOST));
    assert_eq!(resolve_ipv4_addr("127.0.0.1", 10001).map(|a| a.to_string()).as_deref(), Some("127.0.0.1:10001"));
    assert_eq!(resolve_ipv4_addr("localhost", 10001).map(|a| a.to_string()).as_deref(), Some("127.0.0.1:10001"));
    assert_eq!(LauncherSettings::parse("LoginIP=localhost\nLoginPort=10001").login_addr().map(|a| a.port()), Some(10001));
    assert!(resolve_ipv4("").is_none());
    assert!(resolve_ipv4_addr("127.0.0.1", 0).is_none());
    assert!(resolve_ipv4("invalid host name!!").is_none());
    assert!(resolve_ipv4_addr("nonexistent.invalid", 10001).is_none());
}

#[test]
fn empty_file_gives_one_default_gate_and_no_theme() {
    let s = LauncherSettings::parse("");
    assert_eq!((s.gates.len(), s.gates[0].name.as_str(), s.theme.clone()), (1, "Main Gateway", None));
}

#[test]
fn reads_theme_engine_and_gates_in_order() {
    let s = LauncherSettings::parse("Theme=ether-of-heaven\nClientEngine=NextGenX64\ngate10=C,3.3.3.3,3\ngate2=B,2.2.2.2,2\ngate1=A,1.1.1.1,1\ngate3=Broken\n;gate4=X,4.4.4.4,4\n");
    assert_eq!((s.theme.as_deref(), s.client_engine), (Some("ether-of-heaven"), ClientEngine::NextGenX64));
    assert_eq!(s.gates.iter().map(|g| g.name.as_str()).collect::<Vec<_>>(), ["A", "B", "C"]);
    assert_eq!(s.gates[0], Gate { name: "A".into(), ip: "1.1.1.1".into(), port: 1 });
    assert_eq!(LauncherSettings::parse("ClientEngine=Classic").client_engine, ClientEngine::Classic);
}

#[test]
fn gate_precedence_is_file_then_remote_then_default() {
    let remote = [
        GateEntry { name: "Remote".into(), ip: "9.9.9.9".into(), port: 5 },
        GateEntry { name: " ".into(), ip: "1.1.1.1".into(), port: 5 },
        GateEntry { name: "NoPort".into(), ip: "1.1.1.1".into(), port: 0 },
    ];
    let plain = LauncherSettings::parse("LoginIP=2.2.2.2");
    assert_eq!(plain.effective_gates(&[]).len(), 1);
    let from_remote = plain.effective_gates(&remote);
    assert_eq!((from_remote.len(), from_remote[0].name.as_str()), (1, "Remote"));
    assert_eq!(LauncherSettings::parse("gate1=Mine,3.3.3.3,7").effective_gates(&remote)[0].name, "Mine");
}
