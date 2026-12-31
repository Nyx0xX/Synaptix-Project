//! Modern async `TrafficGuard`, persistent IP/CIDR blocklist, whitelist, and Dev-Account (`!`) IP guard.

use std::collections::{HashMap, HashSet};
use std::net::{IpAddr, Ipv4Addr};
use std::path::PathBuf;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use auth_config::stores::{FirewallRulesStore, WindowLimitConfig};
use auth_config::{parse_cidrs_checked, SecuritySection};
use ipnet::IpNet;
use parking_lot::{Mutex, RwLock};
use serde::{Deserialize, Serialize};

const HOUR: Duration = Duration::from_secs(3600);
/// Window for the per-account failure throttle.
const ACCOUNT_FAIL_WINDOW: Duration = Duration::from_secs(900);
/// Malformed-packet strikes are forgotten after this long without a new one.
const MALFORMED_DECAY: Duration = Duration::from_secs(600);
/// Idle per-IP entries are dropped after this long.
const STATS_IDLE_TTL: Duration = Duration::from_secs(3600);

#[derive(Debug, Clone)]
struct IpStats {
    active_conns: usize,
    window_start: Instant,
    accepts_in_window: u32,
    auth_window_start: Instant,
    auth_fails_in_window: u32,
    malformed_strikes: u32,
    malformed_last: Instant,
    reg_window_start: Instant,
    regs_in_window: u32,
    recovery_window_start: Instant,
    recoveries_in_window: u32,
    temp_ban_until: Option<Instant>,
    last_seen: Instant,
}

impl Default for IpStats {
    fn default() -> Self {
        let now = Instant::now();
        Self {
            active_conns: 0,
            window_start: now,
            accepts_in_window: 0,
            auth_window_start: now,
            auth_fails_in_window: 0,
            malformed_strikes: 0,
            malformed_last: now,
            reg_window_start: now,
            regs_in_window: 0,
            recovery_window_start: now,
            recoveries_in_window: 0,
            temp_ban_until: None,
            last_seen: now,
        }
    }
}

fn parse_logged(label: &str, items: &[String]) -> Vec<IpNet> {
    let (valid, rejected) = parse_cidrs_checked(items);
    for bad in rejected {
        tracing::warn!("Ignoring invalid {label} entry '{bad}' (expected an IP address or CIDR)");
    }
    valid
}

/// Normalizes IPv4-mapped IPv6 (`::ffff:a.b.c.d`) and `::1` to `IpAddr::V4`,
/// preserving all other native IPv6 addresses as `IpAddr::V6`.
pub fn normalize_ip(ip: IpAddr) -> IpAddr {
    match ip {
        IpAddr::V4(v4) => IpAddr::V4(v4),
        IpAddr::V6(v6) => {
            if let Some(v4) = v6.to_ipv4_mapped() {
                IpAddr::V4(v4)
            } else if v6.is_loopback() {
                IpAddr::V4(Ipv4Addr::LOCALHOST)
            } else {
                IpAddr::V6(v6)
            }
        }
    }
}

/// Converts an `IpAddr` to `Ipv4Addr` on IPv4-only paths:
/// accepts IPv4, IPv4-mapped IPv6, and `::1` (mapped to `127.0.0.1`),
/// and rejects all other native IPv6 addresses (`None`).
pub fn ip_to_ipv4_strict(ip: IpAddr) -> Option<Ipv4Addr> {
    match ip {
        IpAddr::V4(v4) => Some(v4),
        IpAddr::V6(v6) => {
            if let Some(v4) = v6.to_ipv4_mapped() {
                Some(v4)
            } else if v6.is_loopback() {
                Some(Ipv4Addr::LOCALHOST)
            } else {
                None
            }
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct TempBanEntry {
    pub ip: String,
    pub remaining_secs: u64,
    pub auth_fails: u32,
    pub malformed_strikes: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FirewallSnapshot {
    pub blocked_ips: Vec<String>,
    pub whitelist_cidrs: Vec<String>,
    pub dev_allowed_cidrs: Vec<String>,
    pub zone_allowed_cidrs: Vec<String>,
    pub temp_bans: Vec<TempBanEntry>,
    pub total_rejected_accepts: u64,
    pub total_malformed_drops: u64,
    pub total_dev_guard_blocks: u64,
}

pub struct ConnectionPermit {
    guard: Arc<TrafficGuard>,
    ip: IpAddr,
}

impl Drop for ConnectionPermit {
    fn drop(&mut self) {
        self.guard.on_close(self.ip);
    }
}

#[derive(Debug)]
struct FirewallState {
    stats: HashMap<IpAddr, IpStats>,
    blocked_ips: HashSet<IpAddr>,
    whitelist_cidrs: Vec<IpNet>,
    dev_allowed_cidrs: Vec<IpNet>,
    zone_allowed_cidrs: Vec<IpNet>,
    window_limit: WindowLimitConfig,
    window_limit_persisted: bool,
}

pub struct TrafficGuard {
    state: RwLock<FirewallState>,
    account_fails: Mutex<HashMap<String, (Instant, u32)>>,
    store_path: PathBuf,
    max_conns_per_ip: usize,
    max_conns_loopback: usize,
    max_accepts_per_sec: u32,
    max_auth_attempts_per_min: u32,
    max_auth_fails_per_account: u32,
    max_registrations_per_hour: u32,
    max_recovery_requests_per_hour: u32,
    auto_ban_duration: Duration,
    malformed_ban_strikes: u32,
    require_dev_ip_whitelist: bool,
    pub total_rejected_accepts: AtomicU64,
    pub total_malformed_drops: AtomicU64,
    pub total_dev_guard_blocks: AtomicU64,
}

impl TrafficGuard {
    pub fn new(sec: &SecuritySection, initial_blocked_ips: &[String]) -> Arc<Self> {
        let store_path = PathBuf::from(&sec.firewall_store_path);
        let (store, store_warning) = FirewallRulesStore::load_reporting(&store_path);
        if let Some(w) = store_warning {
            tracing::error!("{w}");
        }

        let mut blocked_ips = HashSet::new();
        for s in initial_blocked_ips.iter().chain(store.blocked_ips.iter()) {
            match s.trim().parse::<IpAddr>() {
                Ok(ip) => {
                    blocked_ips.insert(normalize_ip(ip));
                }
                Err(_) => tracing::warn!("Ignoring invalid blocked IP entry '{s}'"),
            }
        }

        let whitelist_cidrs = parse_logged("whitelist_cidrs", &store.whitelist_cidrs);
        let dev_allowed_cidrs = if store.dev_allowed_cidrs.is_empty() {
            parse_logged("dev_account_allowed_cidrs", &sec.dev_account_allowed_cidrs)
        } else {
            parse_logged("dev_allowed_cidrs", &store.dev_allowed_cidrs)
        };
        let zone_allowed_cidrs = parse_logged("zone_allowed_cidrs", &sec.zone_allowed_cidrs);
        if zone_allowed_cidrs.is_empty() {
            tracing::error!(
                "zone_allowed_cidrs has no valid entry: every ZoneServer connection will be refused"
            );
        }

        let default_window_limit = WindowLimitConfig {
            max_windows_per_hwid: sec.max_windows_per_hwid,
            require_client_hwid: sec.require_client_hwid,
            dev_hwid_exempt: sec.dev_hwid_exempt,
        };
        let (window_limit, window_limit_persisted) = match store.window_limit {
            Some(saved) => (saved, true),
            None => (default_window_limit, false),
        };

        Arc::new(Self {
            state: RwLock::new(FirewallState {
                stats: HashMap::new(),
                blocked_ips,
                whitelist_cidrs,
                dev_allowed_cidrs,
                zone_allowed_cidrs,
                window_limit,
                window_limit_persisted,
            }),
            account_fails: Mutex::new(HashMap::new()),
            store_path,
            max_conns_per_ip: sec.max_conns_per_ip.max(1),
            max_conns_loopback: sec.max_conns_loopback.max(4),
            max_accepts_per_sec: sec.max_accepts_per_sec.max(1),
            max_auth_attempts_per_min: sec.max_auth_attempts_per_min.max(1),
            max_auth_fails_per_account: sec.max_auth_fails_per_account,
            max_registrations_per_hour: sec.max_registrations_per_hour,
            max_recovery_requests_per_hour: sec.max_recovery_requests_per_hour,
            auto_ban_duration: Duration::from_secs(sec.auto_ban_minutes.max(1) * 60),
            malformed_ban_strikes: sec.malformed_packet_ban_strikes.max(1),
            require_dev_ip_whitelist: sec.require_dev_ip_whitelist,
            total_rejected_accepts: AtomicU64::new(0),
            total_malformed_drops: AtomicU64::new(0),
            total_dev_guard_blocks: AtomicU64::new(0),
        })
    }

    pub fn is_ip_allowed(&self, ip: impl Into<IpAddr>) -> bool {
        let ip = normalize_ip(ip.into());
        let st = self.state.read();
        if st.blocked_ips.contains(&ip) {
            return false;
        }
        if st.whitelist_cidrs.iter().any(|net| net.contains(&ip)) {
            return true;
        }
        if let Some(entry) = st.stats.get(&ip) {
            if let Some(until) = entry.temp_ban_until {
                if until > Instant::now() {
                    return false;
                }
            }
        }
        true
    }

    pub fn try_acquire(self: &Arc<Self>, ip: impl Into<IpAddr>) -> Result<ConnectionPermit, &'static str> {
        let ip = normalize_ip(ip.into());
        let mut st = self.state.write();
        if st.blocked_ips.contains(&ip) {
            self.total_rejected_accepts.fetch_add(1, Ordering::Relaxed);
            return Err("ip_blocklisted");
        }

        let is_whitelisted = st.whitelist_cidrs.iter().any(|net| net.contains(&ip));

        let max_conns = if ip.is_loopback() {
            self.max_conns_loopback
        } else {
            self.max_conns_per_ip
        };

        let now = Instant::now();
        let entry = st.stats.entry(ip).or_default();
        entry.last_seen = now;

        if !is_whitelisted {
            if let Some(until) = entry.temp_ban_until {
                if until > now {
                    self.total_rejected_accepts.fetch_add(1, Ordering::Relaxed);
                    return Err("temp_banned");
                }
                entry.temp_ban_until = None;
                entry.auth_fails_in_window = 0;
                entry.malformed_strikes = 0;
            }

            if now.duration_since(entry.window_start) < Duration::from_secs(1) {
                entry.accepts_in_window += 1;
                if entry.accepts_in_window > self.max_accepts_per_sec {
                    self.total_rejected_accepts.fetch_add(1, Ordering::Relaxed);
                    return Err("accept_rate_limit");
                }
            } else {
                entry.window_start = now;
                entry.accepts_in_window = 1;
            }
        }

        if entry.active_conns >= max_conns {
            self.total_rejected_accepts.fetch_add(1, Ordering::Relaxed);
            return Err("max_concurrent_connections");
        }

        entry.active_conns += 1;
        Ok(ConnectionPermit {
            guard: Arc::clone(self),
            ip,
        })
    }

    fn on_close(&self, ip: IpAddr) {
        let mut st = self.state.write();
        if let Some(entry) = st.stats.get_mut(&ip) {
            entry.active_conns = entry.active_conns.saturating_sub(1);
        }
    }

    pub fn on_login_fail(&self, ip: impl Into<IpAddr>) -> bool {
        let ip = normalize_ip(ip.into());
        let mut st = self.state.write();
        if st.whitelist_cidrs.iter().any(|net| net.contains(&ip)) {
            return false;
        }
        let now = Instant::now();
        let entry = st.stats.entry(ip).or_default();
        entry.last_seen = now;
        if now.duration_since(entry.auth_window_start) >= Duration::from_secs(60) {
            entry.auth_window_start = now;
            entry.auth_fails_in_window = 1;
        } else {
            entry.auth_fails_in_window += 1;
        }
        if entry.auth_fails_in_window >= self.max_auth_attempts_per_min {
            entry.temp_ban_until = Some(now + self.auto_ban_duration);
            return true;
        }
        false
    }

    /// Counts one public registration from `ip`. Returns `false` when the hourly
    /// allowance is used up. Loopback and whitelisted callers are not limited.
    pub fn try_register(&self, ip: impl Into<IpAddr>) -> bool {
        self.try_hourly(ip.into(), self.max_registrations_per_hour, |e| {
            (&mut e.reg_window_start, &mut e.regs_in_window)
        })
    }

    /// Counts one account-recovery request (forgot password, verification mail) from `ip`.
    pub fn try_recovery_request(&self, ip: impl Into<IpAddr>) -> bool {
        self.try_hourly(ip.into(), self.max_recovery_requests_per_hour, |e| {
            (&mut e.recovery_window_start, &mut e.recoveries_in_window)
        })
    }

    fn try_hourly(
        &self,
        ip: IpAddr,
        max: u32,
        pick: impl FnOnce(&mut IpStats) -> (&mut Instant, &mut u32),
    ) -> bool {
        let ip = normalize_ip(ip);
        if max == 0 || ip.is_loopback() {
            return true;
        }
        let mut st = self.state.write();
        if st.whitelist_cidrs.iter().any(|net| net.contains(&ip)) {
            return true;
        }
        let now = Instant::now();
        let entry = st.stats.entry(ip).or_default();
        entry.last_seen = now;
        let (window_start, count) = pick(entry);
        if now.duration_since(*window_start) >= HOUR {
            *window_start = now;
            *count = 0;
        }
        if *count >= max {
            return false;
        }
        *count += 1;
        true
    }

    /// True when `account_id` has too many recent failed credential checks.
    pub fn is_account_throttled(&self, account_id: &str) -> bool {
        if self.max_auth_fails_per_account == 0 {
            return false;
        }
        let key = account_id.trim().to_ascii_lowercase();
        let map = self.account_fails.lock();
        map.get(&key).is_some_and(|(start, fails)| {
            start.elapsed() < ACCOUNT_FAIL_WINDOW && *fails >= self.max_auth_fails_per_account
        })
    }

    pub fn on_account_fail(&self, account_id: &str) {
        if self.max_auth_fails_per_account == 0 {
            return;
        }
        let key = account_id.trim().to_ascii_lowercase();
        if key.is_empty() || key.len() > 64 {
            return;
        }
        let mut map = self.account_fails.lock();
        let now = Instant::now();
        let entry = map.entry(key).or_insert((now, 0));
        if now.duration_since(entry.0) >= ACCOUNT_FAIL_WINDOW {
            *entry = (now, 0);
        }
        entry.1 += 1;
    }

    /// A fully verified owner clears their own account's failure count. Per-IP
    /// counters are deliberately left alone so one success cannot reset them.
    pub fn on_account_success(&self, account_id: &str) {
        self.account_fails
            .lock()
            .remove(&account_id.trim().to_ascii_lowercase());
    }

    pub fn on_malformed_packet(&self, ip: impl Into<IpAddr>) -> bool {
        let ip = normalize_ip(ip.into());
        self.total_malformed_drops.fetch_add(1, Ordering::Relaxed);
        let mut st = self.state.write();
        if st.whitelist_cidrs.iter().any(|net| net.contains(&ip)) {
            return false;
        }
        let now = Instant::now();
        let entry = st.stats.entry(ip).or_default();
        entry.last_seen = now;
        if now.duration_since(entry.malformed_last) >= MALFORMED_DECAY {
            entry.malformed_strikes = 0;
        }
        entry.malformed_last = now;
        entry.malformed_strikes += 1;
        if entry.malformed_strikes >= self.malformed_ban_strikes {
            entry.temp_ban_until = Some(now + self.auto_ban_duration);
            return true;
        }
        false
    }

    /// Drops idle per-IP and per-account entries. Called periodically by the reaper.
    pub fn prune(&self) {
        let now = Instant::now();
        self.state.write().stats.retain(|_, e| {
            e.active_conns > 0
                || e.temp_ban_until.is_some_and(|until| until > now)
                || now.duration_since(e.last_seen) < STATS_IDLE_TTL
        });
        self.account_fails
            .lock()
            .retain(|_, (start, _)| now.duration_since(*start) < ACCOUNT_FAIL_WINDOW);
    }

    /// An empty allowlist refuses everyone: the zone link carries credentials, so
    /// a missing or invalid list must never mean "allow all".
    pub fn is_zone_ip_allowed(&self, ip: impl Into<IpAddr>) -> bool {
        let ip = normalize_ip(ip.into());
        let st = self.state.read();
        st.zone_allowed_cidrs.iter().any(|net| net.contains(&ip))
    }

    pub fn is_dev_ip_allowed(&self, ip: impl Into<IpAddr>) -> bool {
        if !self.require_dev_ip_whitelist {
            return true;
        }
        let ip = normalize_ip(ip.into());
        let st = self.state.read();
        let ok = st.dev_allowed_cidrs.iter().any(|net| net.contains(&ip));
        if !ok {
            self.total_dev_guard_blocks.fetch_add(1, Ordering::Relaxed);
        }
        ok
    }

    pub fn ban_ip(&self, ip: impl Into<IpAddr>) {
        let ip = normalize_ip(ip.into());
        {
            let mut st = self.state.write();
            st.blocked_ips.insert(ip);
            if let Some(entry) = st.stats.get_mut(&ip) {
                entry.temp_ban_until = None;
            }
        }
        self.persist_rules();
    }

    pub fn unban_ip(&self, ip: impl Into<IpAddr>) {
        let ip = normalize_ip(ip.into());
        {
            let mut st = self.state.write();
            st.blocked_ips.remove(&ip);
            if let Some(entry) = st.stats.get_mut(&ip) {
                entry.temp_ban_until = None;
                entry.auth_fails_in_window = 0;
                entry.malformed_strikes = 0;
            }
        }
        self.persist_rules();
    }

    pub fn add_whitelist_cidr(&self, cidr: IpNet) {
        {
            let mut st = self.state.write();
            if !st.whitelist_cidrs.contains(&cidr) {
                st.whitelist_cidrs.push(cidr);
            }
        }
        self.persist_rules();
    }

    pub fn remove_whitelist_cidr(&self, cidr: IpNet) {
        {
            let mut st = self.state.write();
            st.whitelist_cidrs.retain(|c| c != &cidr);
        }
        self.persist_rules();
    }

    pub fn add_dev_cidr(&self, cidr: IpNet) {
        {
            let mut st = self.state.write();
            if !st.dev_allowed_cidrs.contains(&cidr) {
                st.dev_allowed_cidrs.push(cidr);
            }
        }
        self.persist_rules();
    }

    pub fn remove_dev_cidr(&self, cidr: IpNet) {
        {
            let mut st = self.state.write();
            st.dev_allowed_cidrs.retain(|c| c != &cidr);
        }
        self.persist_rules();
    }

    pub fn window_limit(&self) -> WindowLimitConfig {
        self.state.read().window_limit
    }

    pub fn set_window_limit(&self, cfg: WindowLimitConfig) {
        {
            let mut st = self.state.write();
            st.window_limit = cfg;
            st.window_limit_persisted = true;
        }
        self.persist_rules();
    }

    fn persist_rules(&self) {
        let st = self.state.read();
        let store = FirewallRulesStore {
            blocked_ips: st.blocked_ips.iter().map(ToString::to_string).collect(),
            whitelist_cidrs: st.whitelist_cidrs.iter().map(ToString::to_string).collect(),
            dev_allowed_cidrs: st.dev_allowed_cidrs.iter().map(ToString::to_string).collect(),
            window_limit: st.window_limit_persisted.then_some(st.window_limit),
        };
        if let Err(e) = store.save(&self.store_path) {
            tracing::warn!("Failed to persist firewall rules: {e}");
        }
    }

    pub fn snapshot(&self) -> FirewallSnapshot {
        let st = self.state.read();
        let now = Instant::now();
        let mut blocked_ips: Vec<String> = st.blocked_ips.iter().map(ToString::to_string).collect();
        blocked_ips.sort();

        let temp_bans = st
            .stats
            .iter()
            .filter_map(|(ip, entry)| {
                entry.temp_ban_until.and_then(|until| {
                    if until > now {
                        Some(TempBanEntry {
                            ip: ip.to_string(),
                            remaining_secs: until.duration_since(now).as_secs(),
                            auth_fails: entry.auth_fails_in_window,
                            malformed_strikes: entry.malformed_strikes,
                        })
                    } else {
                        None
                    }
                })
            })
            .collect();

        FirewallSnapshot {
            blocked_ips,
            whitelist_cidrs: st.whitelist_cidrs.iter().map(ToString::to_string).collect(),
            dev_allowed_cidrs: st.dev_allowed_cidrs.iter().map(ToString::to_string).collect(),
            zone_allowed_cidrs: st.zone_allowed_cidrs.iter().map(ToString::to_string).collect(),
            temp_bans,
            total_rejected_accepts: self.total_rejected_accepts.load(Ordering::Relaxed),
            total_malformed_drops: self.total_malformed_drops.load(Ordering::Relaxed),
            total_dev_guard_blocks: self.total_dev_guard_blocks.load(Ordering::Relaxed),
        }
    }
}
