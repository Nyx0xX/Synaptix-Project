//! Private S2S `AccountLine` (`TCP :29000`) wire protocol and resilient async client linking
//! `SynaptixZoneServer` (`synaptix-zoned`) with `SynaptixAuthServer` (`zone_listener.rs`).
//!
//! Verified 1:1 against:
//! - Native `CNetworkEX::AccountLineAnalysis` @ `0x14016EB50` (`.c:202270-202371`)
//! - Native `CMainThread::CheckAccountLineState` @ `0x14018B010` (`.c:214095-214131`, `0x2EE0 = 12000 ms` reconnect)
//! - Native `CMainThread::AccountServerLogin` @ `0x14018CC50` (`.c:214773-214805`)
//! - Native `CMainThread::SerivceSelfStart` @ `0x14018CDB0` (`.c:214806-214838`)
//! - Native `CMainThread::PingToAccount` @ `0x14018CFE0` (`.c:214871-214895`)
//! - `SynaptixAuthServer/crates/auth-proto/src/zone_wire.rs` & `auth-core/src/zone_listener.rs`

#![allow(non_snake_case, non_camel_case_types)]

pub mod client;
pub mod wire;

pub use client::{AccountLineClient, AccountLineConfig, AccountLineEvent, AccountLineOutbound};
pub use wire::*;
