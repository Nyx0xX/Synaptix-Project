# Legacy License Tools — DEPRECATED (Phase 2B)

The static XOR-encrypted `SynaptixMaster.dat` and per-product `Synaptix.dat` licensing scheme in this directory is **retired as of Phase 2B** and is no longer referenced by any runtime component in `SynaptixGuard`.

## Replacement: `SynaptixLicense v1`

All server-side license verification and feature entitlement gating now uses **`SynaptixLicense v1`**:

- **Cryptographic Verification:** Ed25519-signed customer manifests verified natively inside `synaptix_engine` (Rust core).
- **Hardware Binding:** Salted SHA-256 VPS HWID binding enforced server-side.
- **Offline Resilience:** 72-hour signed offline grace cache stored locally in the configured cache directory.
- **Configuration:** Configured with zero embedded secrets via `SynaptixConfig.License` in `content/server/Synaptix/Config/SynaptixCore.lua` (`CustomerID` via `SYNAPTIX_CUSTOMER_ID`, `CacheDir`, and optional `LicenseUrl`).

## Legacy Artifacts in This Directory

- `Configs_Templates/` — Gitignored local legacy templates and XOR scripts. Do not use for new deployments.
- `Release_Config/` — Legacy `.dat` outputs (`SynaptixMaster.dat`, `products/*/Synaptix.dat`). Retained only as deprecated historical artifacts until removed in a cleanup pass; never loaded by `SynaptixGuard`.
