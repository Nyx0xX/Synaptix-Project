//! Tiny file logger: `Synaptix/Launcher/launcher.log` beside the exe. Passwords are never passed to
//! `log`. A shipped build keeps `info` and above, which carry no account names, addresses or folder
//! paths; those are `debug` lines and only debug builds write them. Truncated past 512 KB.
use std::fs::{File, OpenOptions};
use std::io::Write;
use std::path::Path;
use std::sync::Mutex;
use std::time::{SystemTime, UNIX_EPOCH};

use log::{LevelFilter, Log, Metadata, Record};

const MAX_BYTES: u64 = 512 * 1024;
const MAX_LEVEL: LevelFilter = if cfg!(debug_assertions) { LevelFilter::Debug } else { LevelFilter::Info };

struct FileLogger(Mutex<File>);

impl Log for FileLogger {
    fn enabled(&self, m: &Metadata) -> bool {
        m.level() <= MAX_LEVEL
    }

    fn log(&self, r: &Record) {
        if !self.enabled(r.metadata()) {
            return;
        }
        let secs = SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs());
        if let Ok(mut f) = self.0.lock() {
            let _ = writeln!(f, "{secs} {:<5} {}", r.level(), r.args());
        }
    }

    fn flush(&self) {}
}

pub fn init(log_path: &Path) {
    if let Some(dir) = log_path.parent() {
        let _ = std::fs::create_dir_all(dir);
    }
    let too_big = std::fs::metadata(log_path).is_ok_and(|m| m.len() > MAX_BYTES);
    let file = OpenOptions::new().create(true).append(!too_big).write(true).truncate(too_big).open(log_path);
    if let Ok(file) = file {
        if log::set_boxed_logger(Box::new(FileLogger(Mutex::new(file)))).is_ok() {
            log::set_max_level(MAX_LEVEL);
        }
    }
}
