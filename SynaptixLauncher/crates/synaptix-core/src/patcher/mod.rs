//! Patch trust chain: path sanitising, manifest parsing and signature verification.
//! Plus hashing, resumable downloads, scheduling and the whole patch run (`sync`).
pub mod downloader;
pub mod error;
pub mod hasher;
pub mod hex;
pub mod manifest;
pub mod path_guard;
pub mod progress;
pub mod replace;
pub mod scheduler;
pub mod signature;
pub mod sync;

pub use error::PatchError;
