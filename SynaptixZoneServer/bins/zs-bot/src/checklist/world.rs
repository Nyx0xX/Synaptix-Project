//! The world of the checklist: the real simulation with the shipped tables and maps, the real game
//! gate on a local TCP port, and three players that speak the native 4.15 packets through VCAES.
//!
//! The simulation runs in this thread, so time can be skipped and a check never waits for real.

use std::io::{ErrorKind, Read, Write};
use std::net::{SocketAddr, TcpStream};
use std::path::Path;
use std::sync::Arc;
use std::time::{Duration, Instant};

use bytes::BytesMut;
use tokio_util::codec::{Decoder, Encoder};
use zs_auth_link::{
    AccountLineEvent, AccountLineOutbound, AuthToZoneMsg, _trans_account_inform_acwr,
};
use zs_crypto::VCAES;
use zs_data::{CaseSafeFs, GameDataTables};
use zs_db::{DbPoolConfig, DqsCompletion, DqsRequest, InMemoryCharacterStore, WorldRepository};
use zs_net::{serve_client_gate, CNetProcessHandle, GateServerConfig};
use zs_protocol::frame::{EncryptedZoneCodec, RfFrame, MAX_WIRE_FRAME_SIZE};
use zs_protocol::gate_wire::_enter_world_request_zone;
use zs_protocol::move_wire::{_move_request_clzo, _player_stop_clzo};
use zs_protocol::PROTOCOL_VER_NATIVE_CLIENT_415;
use zs_sim::{CMainThread, CPlayer, ClientGateCommand, ClientGateEvent, SimConfig};
use zs_world::{CMapData, CMapOperation};

/// Outcome of a step: the error text is shown in the report.
pub type Res<T> = Result<T, String>;

/// Account A: game master, Cora.
pub const A: usize = 0;
/// Account B: normal player, Cora.
pub const B: usize = 1;
/// Account C: normal player of another race.
pub const C: usize = 2;

const MASTER_KEY: [u32; 4] = [0x1357_2468, 0x2468_1357, 0x0BAD_CAFE, 0x5EED_1234];

/// Little-endian body of a packet.
#[derive(Default, Clone)]
pub struct Body(pub Vec<u8>);

impl Body {
    pub fn u8(mut self, v: u8) -> Self {
        self.0.push(v);
        self
    }
    pub fn u16(mut self, v: u16) -> Self {
        self.0.extend(v.to_le_bytes());
        self
    }
    pub fn u32(mut self, v: u32) -> Self {
        self.0.extend(v.to_le_bytes());
        self
    }
    pub fn i16(self, v: f32) -> Self {
        self.u16(v.round() as i16 as u16)
    }
    /// A text of a fixed size, filled with zero bytes.
    pub fn text(mut self, v: &str, size: usize) -> Self {
        let end = self.0.len() + size;
        self.0.extend(v.as_bytes().iter().take(size - 1));
        self.0.resize(end, 0);
        self
    }
    pub fn zeros(mut self, n: usize) -> Self {
        self.0.resize(self.0.len() + n, 0);
        self
    }
    pub fn none(self, n: usize) -> Self {
        (0..n).fold(self, |b, _| b.u16(0xFFFF))
    }
}

pub fn b() -> Body {
    Body::default()
}

/// Reads numbers out of an answer; bytes that are not there read as zero.
pub trait Bytes {
    fn b(&self, at: usize) -> u8;
    fn w(&self, at: usize) -> u16;
    fn d(&self, at: usize) -> u32;
    fn f64(&self, at: usize) -> f64;
}

impl Bytes for [u8] {
    fn b(&self, at: usize) -> u8 {
        self.get(at).copied().unwrap_or(0)
    }
    fn w(&self, at: usize) -> u16 {
        u16::from_le_bytes([self.b(at), self.b(at + 1)])
    }
    fn d(&self, at: usize) -> u32 {
        u32::from(self.w(at)) | (u32::from(self.w(at + 2)) << 16)
    }
    fn f64(&self, at: usize) -> f64 {
        f64::from_bits(u64::from(self.d(at)) | (u64::from(self.d(at + 4)) << 32))
    }
}

pub struct Bot {
    pub account: u32,
    pub dgr: u8,
    pub name: String,
    pub race_sex: u8,
    pub class: &'static str,
    /// Gate slot, which is also the player index in every packet.
    pub slot: u16,
    /// Serial of the character (`dwWorldSerial` of `[1, 15]`).
    pub serial: u32,
    stream: Option<TcpStream>,
    codec: EncryptedZoneCodec,
    buf: BytesMut,
    keys: (u8, u16),
    move_serial: u32,
    /// Frames that the server sent to this slot and that did not arrive yet.
    expected: usize,
    pub inbox: Vec<RfFrame>,
    pub closed: bool,
}

enum Store {
    Memory(InMemoryCharacterStore),
    Postgres(flume::Sender<DqsRequest>, flume::Receiver<DqsCompletion>, sqlx::PgPool),
}

pub struct World {
    pub sim: CMainThread,
    pub tables: Arc<GameDataTables>,
    pub bots: [Bot; 3],
    fourth: Bot,
    /// What the server told the account server.
    pub to_auth: Vec<AccountLineOutbound>,
    /// Audit rows of the server.
    pub audit: Vec<zs_db::SecurityAuditEvent>,
    pub packets_sent: usize,
    pub packets_received: usize,
    pub lost_frames: usize,
    maps: Vec<CMapData>,
    cfg: SimConfig,
    store: Store,
    pending_db: usize,
    gate_addr: SocketAddr,
    from_gate: flume::Receiver<ClientGateEvent>,
    to_gate: flume::Sender<ClientGateCommand>,
    auth_in: (flume::Sender<AccountLineEvent>, flume::Receiver<AccountLineEvent>),
    auth_out: (flume::Sender<AccountLineOutbound>, flume::Receiver<AccountLineOutbound>),
    events: (flume::Sender<ClientGateEvent>, flume::Receiver<ClientGateEvent>),
    commands: (flume::Sender<ClientGateCommand>, flume::Receiver<ClientGateCommand>),
    dqs_req: (flume::Sender<DqsRequest>, flume::Receiver<DqsRequest>),
    dqs_done: (flume::Sender<DqsCompletion>, flume::Receiver<DqsCompletion>),
    _stop: tokio::sync::watch::Sender<bool>,
    _rt: tokio::runtime::Runtime,
}

pub struct Options {
    pub rf_bin: std::path::PathBuf,
    pub database_url: Option<String>,
}

fn text<E: std::fmt::Display>(what: &str) -> impl FnOnce(E) -> String + '_ {
    move |e| format!("{what}: {e}")
}

impl World {
    pub fn open(opt: &Options) -> Res<Self> {
        let (tables, maps) = load(&opt.rf_bin)?;
        let rt = tokio::runtime::Builder::new_multi_thread()
            .worker_threads(2)
            .enable_all()
            .build()
            .map_err(text("runtime"))?;
        let (stop, stopped) = tokio::sync::watch::channel(false);
        let store = match &opt.database_url {
            None => Store::Memory(InMemoryCharacterStore::new()),
            Some(url) => {
                let (req_tx, req_rx) = flume::unbounded();
                let (done_tx, done_rx) = flume::unbounded();
                let cfg = DbPoolConfig { url: url.clone(), ..Default::default() };
                let pool = rt.block_on(async {
                    let repo = WorldRepository::connect(&cfg).await?;
                    repo.ensure_world_schema().await?;
                    repo.ensure_m4_schema().await?;
                    repo.ensure_m7_schema().await?;
                    repo.ensure_m8_schema().await?;
                    repo.ensure_m9_schema().await?;
                    repo.ensure_m10_schema().await?;
                    let pool = repo.pool().clone();
                    repo.spawn_dqs_worker(req_rx, done_tx, stopped.clone());
                    Ok::<_, zs_db::DbError>(pool)
                })
                .map_err(|_| "PostgreSQL test database: connection or schema failed".to_string())?;
                Store::Postgres(req_tx, done_rx, pool)
            }
        };
        let (ev_tx, from_gate) = flume::unbounded();
        let (to_gate, cmd_rx) = flume::unbounded();
        let gate_addr = rt
            .block_on(async {
                let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await?;
                let addr = listener.local_addr()?;
                let cfg = GateServerConfig { bind_addr: addr, enable_speed_hack_check: false };
                let net = Arc::new(CNetProcessHandle::new());
                tokio::spawn(serve_client_gate(listener, cfg, net, ev_tx, cmd_rx, stopped));
                Ok::<_, std::io::Error>(addr)
            })
            .map_err(text("gate"))?;

        // Names and accounts of their own for every run, so a kept test database works too.
        let run = zs_db::current_unix_u32();
        let tag: String = (0..5).map(|i| char::from(b'a' + (run / 26u32.pow(i) % 26) as u8)).collect();
        let bot = |i: u32, dgr, race_sex, class, who: &str| Bot {
            account: 500_000_000 + (run % 100_000_000) * 4 + i,
            dgr,
            name: format!("{who}{tag}"),
            race_sex,
            class,
            slot: 0,
            serial: 0,
            stream: None,
            codec: EncryptedZoneCodec::with_aes(VCAES::new_client_counterpart(), MAX_WIRE_FRAME_SIZE),
            buf: BytesMut::new(),
            keys: (0, 0),
            move_serial: 0,
            expected: 0,
            inbox: Vec::new(),
            closed: true,
        };
        let cfg = SimConfig::default();
        let mut w = Self {
            sim: CMainThread::new(cfg.clone(), Vec::new()),
            tables,
            bots: [
                bot(0, 4, 2, "CSB0", "Alpha"),
                bot(1, 0, 3, "CFB0", "Beta"),
                bot(2, 0, 4, "ARB0", "Gamma"),
            ],
            fourth: bot(3, 0, 0, "BWB0", "Delta"),
            to_auth: Vec::new(),
            audit: Vec::new(),
            packets_sent: 0,
            packets_received: 0,
            lost_frames: 0,
            maps,
            cfg,
            store,
            pending_db: 0,
            gate_addr,
            from_gate,
            to_gate,
            auth_in: flume::unbounded(),
            auth_out: flume::unbounded(),
            events: flume::unbounded(),
            commands: flume::unbounded(),
            dqs_req: flume::unbounded(),
            dqs_done: flume::unbounded(),
            _stop: stop,
            _rt: rt,
        };
        w.boot();
        Ok(w)
    }

    /// A new server process with the same database.
    fn boot(&mut self) {
        let mut sim = CMainThread::new(self.cfg.clone(), self.maps.clone())
            .with_data_tables(Some(self.tables.clone()));
        sim.m_bWorldOpen = true;
        sim.m_bWorldService = true;
        // The same dice in every run.
        sim.m_CombatRng = zs_sim::combat::CombatRng::new(20_261_229);
        self.sim = sim;
        self.run(200);
    }

    /// Everybody is saved, the server stops and starts again. Nobody is logged in after it.
    pub fn restart(&mut self) {
        for who in [A, B, C] {
            self.bots[who].stream = None;
            self.bots[who].closed = true;
        }
        self.sim.save_everything(&self.dqs_req.0);
        self.serve_db();
        while self.dqs_done.1.try_recv().is_ok() {}
        // The gate reports the closed connections to the old server.
        let end = Instant::now() + Duration::from_millis(300);
        while Instant::now() < end {
            while self.from_gate.try_recv().is_ok() {}
            std::thread::sleep(Duration::from_millis(10));
        }
        self.boot();
    }

    /// Bot C plays another account, with a Bellato (true) or with its own Accretian (false).
    pub fn play_bellato(&mut self, on: bool) -> Res<()> {
        if !self.bots[C].closed {
            self.logout(C)?;
        }
        std::mem::swap(&mut self.bots[C], &mut self.fourth);
        if !on || self.bots[C].serial != 0 {
            return self.login(C);
        }
        self.connect(C)?;
        let name = self.bots[C].name.clone();
        let made = self.create(C, 0, &name)?;
        if made.b(0) != 0 {
            return Err(format!("the Bellato was not created, code {}", made.b(0)));
        }
        self.enter_world(C, 0)
    }

    /// `release_service_mode`: off, two staff accounts can found a guild. Kept after a restart.
    pub fn service_mode(&mut self, on: bool) {
        self.cfg.release_service_mode = on;
        self.sim.cfg.release_service_mode = on;
    }

    pub fn uses_postgres(&self) -> bool {
        matches!(self.store, Store::Postgres(..))
    }

    fn serve_db(&mut self) {
        while let Ok(req) = self.dqs_req.1.try_recv() {
            match &self.store {
                Store::Memory(db) => {
                    let _ = self.dqs_done.0.send(db.handle_request(req));
                }
                Store::Postgres(tx, _, _) => {
                    self.pending_db += 1;
                    let _ = tx.send(req);
                }
            }
        }
        if let Store::Postgres(_, rx, _) = &self.store {
            while self.pending_db > 0 {
                let Ok(done) = rx.recv_timeout(Duration::from_secs(10)) else {
                    self.pending_db = 0;
                    break;
                };
                self.pending_db -= 1;
                let _ = self.dqs_done.0.send(done);
            }
        }
    }

    /// Balance of the cash shop of one account.
    pub fn give_cash(&mut self, who: usize, amount: i64) {
        let account = self.bots[who].account;
        match &self.store {
            Store::Memory(db) => db.set_cash_balance(account, amount),
            // The account server makes this row in real life.
            Store::Postgres(_, _, pool) => {
                let done = self._rt.block_on(
                    sqlx::query(
                        "INSERT INTO account_billing (account_serial, cash_balance) VALUES ($1, $2) \
                         ON CONFLICT (account_serial) DO UPDATE SET cash_balance = EXCLUDED.cash_balance",
                    )
                    .bind(i64::from(account))
                    .bind(amount)
                    .execute(pool),
                );
                if done.is_err() {
                    eprintln!("the balance of the test account could not be set");
                }
            }
        }
        self.pump();
    }

    /// One tick of the server, with its database and its outgoing packets.
    pub fn tick(&mut self) {
        self.sim.OnRun(
            &self.auth_in.1,
            &self.auth_out.0,
            &self.events.1,
            &self.commands.0,
            &self.dqs_done.1,
            &self.dqs_req.0,
        );
        self.audit.append(&mut self.sim.pending_audit_events);
        self.serve_db();
        self.to_auth.extend(self.auth_out.1.try_iter());
        while let Ok(cmd) = self.commands.1.try_recv() {
            for bot in self.bots.iter_mut().filter(|bot| !bot.closed) {
                match &cmd {
                    ClientGateCommand::SendFrame { slot, .. } if *slot == bot.slot => bot.expected += 1,
                    ClientGateCommand::CircleReport { recipients, except_slot, .. }
                        if recipients.contains(bot.slot) && *except_slot != Some(bot.slot) =>
                    {
                        bot.expected += 1;
                    }
                    ClientGateCommand::CloseSlot { slot, .. } if *slot == bot.slot => bot.closed = true,
                    _ => {}
                }
            }
            let _ = self.to_gate.send(cmd);
        }
        self.collect();
    }

    /// Reads what the server sent until every bot has all of it.
    fn collect(&mut self) {
        let end = Instant::now() + Duration::from_millis(1_500);
        for bot in &mut self.bots {
            let mut chunk = [0u8; 65_536];
            while bot.expected > 0 {
                let Some(stream) = bot.stream.as_mut() else {
                    bot.expected = 0;
                    break;
                };
                match stream.read(&mut chunk) {
                    Ok(0) => {
                        bot.expected = 0;
                        break;
                    }
                    Ok(n) => bot.buf.extend_from_slice(&chunk[..n]),
                    Err(e) if matches!(e.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut) => {}
                    Err(_) => {
                        bot.expected = 0;
                        break;
                    }
                }
                while let Ok(Some(frame)) = bot.codec.decode(&mut bot.buf) {
                    if !frame.is_keepalive() {
                        bot.expected = bot.expected.saturating_sub(1);
                        self.packets_received += 1;
                        bot.inbox.push(frame);
                    }
                }
                if Instant::now() > end {
                    self.lost_frames += bot.expected;
                    bot.expected = 0;
                }
            }
        }
    }

    /// Two ticks: requests that wait for the database are answered in the second one.
    pub fn pump(&mut self) {
        self.tick();
        self.tick();
    }

    /// Lets the world run, tick by tick.
    pub fn run(&mut self, ms: u64) {
        for _ in 0..ms.div_ceil(self.sim.cfg.tick_interval_ms) {
            self.tick();
        }
    }

    /// Waits for the next real second, because the effects end by the clock of the computer.
    pub fn second(&mut self) {
        std::thread::sleep(Duration::from_millis(1_050));
        self.run(1_000);
    }

    /// The clock of the server jumps; delays are over, nothing in between happens.
    pub fn skip(&mut self, ms: u64) {
        self.sim.tick_count += ms / self.sim.cfg.tick_interval_ms;
    }

    /// Runs until `done`, at most `ms` of server time.
    pub fn run_until(&mut self, ms: u64, mut done: impl FnMut(&mut Self) -> bool) -> bool {
        for _ in 0..ms.div_ceil(self.sim.cfg.tick_interval_ms) {
            if done(self) {
                return true;
            }
            self.tick();
        }
        done(self)
    }

    pub fn p(&self, who: usize) -> &CPlayer {
        &self.sim.players[usize::from(self.bots[who].slot)]
    }

    pub fn pm(&mut self, who: usize) -> &mut CPlayer {
        &mut self.sim.players[usize::from(self.bots[who].slot)]
    }

    pub fn slot(&self, who: usize) -> u16 {
        self.bots[who].slot
    }

    /// Writes one packet to the socket of a bot and waits until the gate handed it to the server.
    pub fn post(&mut self, who: usize, op: (u8, u8), body: Vec<u8>) -> Res<()> {
        let bot = &mut self.bots[who];
        let mut raw = BytesMut::new();
        bot.codec
            .encode(RfFrame::new(op.0, op.1, body), &mut raw)
            .map_err(text("encode"))?;
        let stream = bot.stream.as_mut().ok_or("not connected")?;
        stream.write_all(&raw).map_err(text("send"))?;
        self.packets_sent += 1;
        let end = Instant::now() + Duration::from_secs(3);
        while Instant::now() < end {
            let Ok(ev) = self.from_gate.recv_timeout(Duration::from_millis(500)) else { continue };
            let slot = match &ev {
                ClientGateEvent::Packet { slot, .. } => Some(*slot),
                _ => None,
            };
            let _ = self.events.0.send(ev);
            if let Some(slot) = slot {
                self.bots[who].slot = slot;
                return Ok(());
            }
        }
        Err(format!("[{}, {}] did not reach the server", op.0, op.1))
    }

    /// Sends a request and gives back everything that this bot gets as an answer.
    pub fn send(&mut self, who: usize, op: (u8, u8), body: Body) -> Res<Vec<RfFrame>> {
        for bot in &mut self.bots {
            bot.inbox.clear();
        }
        self.post(who, op, body.0)?;
        self.pump();
        Ok(self.bots[who].inbox.clone())
    }

    /// The first packet `op` in the inbox of a bot.
    pub fn got(&self, who: usize, op: (u8, u8)) -> Option<Vec<u8>> {
        let frame = self.bots[who].inbox.iter().find(|f| (f.type0, f.type1) == op)?;
        Some(frame.payload.to_vec())
    }

    pub fn all(&self, who: usize, op: (u8, u8)) -> Vec<Vec<u8>> {
        let of_kind = self.bots[who].inbox.iter().filter(|f| (f.type0, f.type1) == op);
        of_kind.map(|f| f.payload.to_vec()).collect()
    }

    pub fn need(&self, who: usize, op: (u8, u8)) -> Res<Vec<u8>> {
        self.got(who, op).ok_or_else(|| {
            let kinds: Vec<_> = self.bots[who].inbox.iter().map(|f| (f.type0, f.type1)).collect();
            format!("no [{}, {}]; got {kinds:?}", op.0, op.1)
        })
    }

    /// Sends a request and gives back the answer `op`.
    pub fn ask(&mut self, who: usize, op: (u8, u8), body: Body, answer: (u8, u8)) -> Res<Vec<u8>> {
        self.send(who, op, body)?;
        self.need(who, answer)
    }

    /// The same, and the first byte of the answer must be `code`.
    pub fn ask_code(
        &mut self,
        who: usize,
        op: (u8, u8),
        body: Body,
        answer: (u8, u8),
        code: u8,
    ) -> Res<Vec<u8>> {
        let got = self.ask(who, op, body, answer)?;
        if got.b(0) == code {
            Ok(got)
        } else {
            Err(format!("[{}, {}] gave code {}, expected {code}", answer.0, answer.1, got.b(0)))
        }
    }

    /// Everything that a bot received is forgotten.
    pub fn clear(&mut self) {
        for bot in &mut self.bots {
            bot.inbox.clear();
        }
    }

    /// A line in the normal chat; `%` lines are commands of the staff.
    pub fn say(&mut self, who: usize, line: &str) -> Res<Vec<RfFrame>> {
        self.send(who, (2, 2), b().u8(line.len() as u8).text(line, line.len() + 1))
    }

    /// A staff command that must work.
    pub fn gm(&mut self, line: &str) -> Res<Vec<RfFrame>> {
        let got = self.say(A, line)?;
        let said = self.system_lines(A);
        match said.last() {
            Some(last) if last.ends_with("OK") => Ok(got),
            Some(last) => Err(format!("{line}: {last}")),
            None => Err(format!("{line}: no answer")),
        }
    }

    pub fn system_lines(&self, who: usize) -> Vec<String> {
        let lines = self.all(who, (2, 10)).into_iter().filter(|m| m.b(0) == 0);
        lines.map(|m| chat_text(&m)).collect()
    }

    /// `%item` for A, or the same grant for another bot. Gives the serial of the last stack.
    pub fn item(&mut self, who: usize, code: &str) -> Res<u16> {
        self.items(who, code, 1)
    }

    pub fn items(&mut self, who: usize, code: &str, count: usize) -> Res<u16> {
        self.clear();
        if who == A {
            self.gm(&format!("%item {code} {count}"))?;
        } else {
            let slot = self.slot(who);
            let mut out = Vec::new();
            if self.sim.dev_loot_item(slot, code, count, None, 0, &mut out) == 0 {
                return Err(format!("{code} could not be given"));
            }
            self.deliver(out);
        }
        let last = self.all(who, (7, 3)).pop().ok_or("no item arrived")?;
        Ok(last.w(16))
    }

    pub fn map_index(&self, code: &str) -> Res<u16> {
        let found = self.sim.maps.iter().position(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(code));
        found.map(|i| i as u16).ok_or_else(|| format!("no map {code}"))
    }

    /// Hands over packets of a direct call into the server.
    pub fn deliver(&mut self, out: Vec<ClientGateCommand>) {
        for cmd in out {
            let _ = self.commands.0.send(cmd);
        }
        self.pump();
    }

    /// Puts a player on a place, as `%move` and `%recall` do, and loads the map.
    pub fn place(&mut self, who: usize, map: u16, pos: [f32; 3]) -> Res<()> {
        let slot = self.slot(who);
        let mut out = Vec::new();
        self.sim.OutOfMap(slot, map, pos, &mut out);
        for cmd in out {
            let _ = self.commands.0.send(cmd);
        }
        self.tick();
        self.enter_map(who)
    }

    /// `[3, 1]` after the map was loaded.
    pub fn enter_map(&mut self, who: usize) -> Res<()> {
        self.post(who, (3, 1), vec![1])?;
        self.pump();
        if self.p(who).m_bMapIn {
            Ok(())
        } else {
            Err("not in the map".to_string())
        }
    }

    /// Two bots next to each other.
    pub fn meet(&mut self, who: usize, at: usize) -> Res<()> {
        let (map, mut pos) = (self.p(at).m_wMapIndex, self.p(at).m_fCurPos);
        pos[0] += 12.0;
        self.place(who, map, pos)
    }

    /// Connects and enters the lobby: login ticket, `[1, 1]`, `[1, 8]`. Gives the answer `[1, 9]`.
    pub fn connect(&mut self, who: usize) -> Res<Vec<u8>> {
        let (account, dgr) = (self.bots[who].account, self.bots[who].dgr);
        let key = zs_crypto::CalcCodeKey(&MASTER_KEY);
        let ticket = login_ticket(account, dgr, key);
        let _ = self.auth_in.0.send(AccountLineEvent::Inbound(AuthToZoneMsg::TransAccountInform(
            Box::new(ticket),
        )));
        self.tick();
        let stream = TcpStream::connect(self.gate_addr).map_err(text("connect"))?;
        stream.set_nodelay(true).map_err(text("socket"))?;
        stream.set_read_timeout(Some(Duration::from_millis(5))).map_err(text("socket"))?;
        let bot = &mut self.bots[who];
        bot.stream = Some(stream);
        bot.buf.clear();
        bot.inbox.clear();
        bot.expected = 0;
        bot.move_serial = 0;
        bot.closed = false;
        bot.slot = u16::MAX;
        let hello = _enter_world_request_zone {
            dwAccountSerial: account,
            dwMasterKey: key,
            bFullMode: true,
            dwProtocolVer: PROTOCOL_VER_NATIVE_CLIENT_415,
            szClientVerCheckKey: self.cfg.client_ver_check_key.clone(),
        }
        .encode();
        self.post(who, (1, 1), hello.payload.to_vec())?;
        self.pump();
        let welcome = self.need(who, (1, 2))?;
        if welcome.b(0) != 0 {
            return Err(format!("login refused, code {}", welcome.b(0)));
        }
        self.ask_code(who, (1, 8), b(), (1, 9), 0)
    }

    pub fn create(&mut self, who: usize, place: u8, name: &str) -> Res<Vec<u8>> {
        let (race, class) = (self.bots[who].race_sex, self.bots[who].class);
        let body = b().u8(place).text(name, 17).u8(race).text(class, 5).u32(0);
        self.ask(who, (1, 10), body, (1, 11))
    }

    /// Chooses a character and loads everything, as the original client does.
    pub fn enter_world(&mut self, who: usize, place: u8) -> Res<()> {
        self.clear();
        self.post(who, (1, 14), vec![place])?;
        self.pump();
        let chosen = self.need(who, (1, 15))?;
        if chosen.b(0) != 0 {
            return Err(format!("[1, 15] code {}", chosen.b(0)));
        }
        self.bots[who].serial = chosen.d(2);
        for minor in [3, 5, 7, 9, 11, 13, 46, 54] {
            self.post(who, (3, minor), Vec::new())?;
        }
        self.post(who, (3, 49), vec![0])?;
        self.post(who, (3, 1), vec![0])?;
        for op in [(27, 5), (31, 3)] {
            self.post(who, op, vec![0])?;
        }
        self.post(who, (58, 3), Vec::new())?;
        self.pump();
        let base = self.need(who, (3, 4))?;
        self.bots[who].keys = (base.b(54), base.w(55));
        self.need(who, (3, 2))?;
        Ok(())
    }

    /// Leaves the game: `[3, 41]`, then the connection is closed and the character saved.
    pub fn logout(&mut self, who: usize) -> Res<()> {
        self.ask(who, (3, 41), b(), (3, 42))?;
        self.drop_connection(who)
    }

    /// The connection breaks without a word.
    pub fn drop_connection(&mut self, who: usize) -> Res<()> {
        let slot = self.slot(who);
        self.bots[who].stream = None;
        self.bots[who].closed = true;
        let end = Instant::now() + Duration::from_secs(3);
        while Instant::now() < end {
            let Ok(ev) = self.from_gate.recv_timeout(Duration::from_millis(200)) else { continue };
            let gone = matches!(&ev, ClientGateEvent::Disconnected { slot: s } if *s == slot);
            let _ = self.events.0.send(ev);
            if gone {
                self.pump();
                return Ok(());
            }
        }
        Err("the gate did not notice the lost connection".to_string())
    }

    pub fn login(&mut self, who: usize) -> Res<()> {
        self.connect(who)?;
        self.enter_world(who, 0)
    }

    pub fn relog(&mut self, who: usize) -> Res<()> {
        if !self.bots[who].closed {
            self.logout(who)?;
        } else if self.bots[who].stream.is_some() {
            // The gate may have noticed it before.
            let _ = self.drop_connection(who);
        }
        self.login(who)
    }

    /// `[4, 1]`: walk (0), run (1) or fly (2) to a place.
    pub fn walk(&mut self, who: usize, kind: u8, to: [f32; 2]) -> Res<Vec<RfFrame>> {
        let cur = self.p(who).m_fCurPos;
        self.walk_from(who, kind, cur, to)
    }

    /// The same from the place where the client sees its character.
    pub fn walk_from(&mut self, who: usize, kind: u8, cur: [f32; 3], to: [f32; 2]) -> Res<Vec<RfFrame>> {
        let bot = &mut self.bots[who];
        bot.move_serial += 1;
        let frame = _move_request_clzo {
            byMoveType: kind,
            fCur: cur,
            dwSerial: bot.move_serial,
            zTar: [to[0] as i16, to[1] as i16],
            byDirect: 0,
        }
        .encode_encrypted(bot.keys.0, bot.keys.1);
        self.send(who, (4, 1), Body(frame.payload.to_vec()))
    }

    /// `[4, 19]`: the character stands still at `at`.
    pub fn stop_at(&mut self, who: usize, at: [f32; 3]) -> Res<Vec<RfFrame>> {
        let bot = &mut self.bots[who];
        bot.move_serial += 1;
        let frame = _player_stop_clzo { dwSerial: bot.move_serial, fCur: at }
            .encode_encrypted(bot.keys.0, bot.keys.1);
        self.send(who, (4, 19), Body(frame.payload.to_vec()))
    }
}

/// Text of a `[2, 10]` line.
pub fn chat_text(m: &[u8]) -> String {
    let end = (26 + usize::from(m.b(25))).min(m.len());
    let raw = m.get(26..end).unwrap_or(&[]);
    String::from_utf8_lossy(raw).trim_end_matches('\0').to_string()
}

fn load(rf_bin: &Path) -> Res<(Arc<GameDataTables>, Vec<CMapData>)> {
    let vfs = CaseSafeFs::build(rf_bin).map_err(text("RF_Bin"))?;
    let tables = GameDataTables::DataFileInit(&vfs).map_err(text("tables"))?;
    let (maps, _) = CMapOperation::LoadMaps(&vfs, Some(&tables.monster_set_ini)).map_err(text("maps"))?;
    Ok((Arc::new(tables), maps.m_Maps))
}

fn login_ticket(account: u32, dgr: u8, key: [u32; 4]) -> _trans_account_inform_acwr {
    _trans_account_inform_acwr {
        gidGlobal: Default::default(),
        dwKey: key,
        dwClientIP: [127, 0, 0, 1],
        dwAccountSerial: account,
        szAccountID: format!("checklist{account}"),
        szJpnUSN: String::new(),
        szAccountOldID: String::new(),
        byUserDgr: dgr,
        bySubDgr: 0,
        bChatLock: false,
        iType: 1,
        szCMS: String::new(),
        lRemainTime: 0,
        stEndDate: Default::default(),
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
