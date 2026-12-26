# Cross-Team Contracts Index

> Pure router. Open only the contract leaf touching the boundary you are changing.

| Path | Tracks | Open when... | Approx. |
|---|---|---|---|
| [licensing/INDEX.md](./licensing/INDEX.md) | Licensing ↔ All Tracks | Implementing or verifying `SynaptixLicense v1` GitHub Ed25519 licensing | ~8 lines |
| [guard-rebuild/INDEX.md](./guard-rebuild/INDEX.md) | Guard ↔ Client Rebuild | Changing `SynaptixGuard/src/shared/` headers or control-plane opcodes | ~7 lines |
| [guard-launcher/INDEX.md](./guard-launcher/INDEX.md) | Guard ↔ Launcher | Changing release packaging, runtime flags, DLL injection, or `DefaultSet.tmp` | ~8 lines |
| [guard-auth/cash-wallet-rest.md](./guard-auth/cash-wallet-rest.md) | Guard ↔ AuthServer | Changing `/api/v1/overview`, `/api/v1/billing/:serial[/wallet]`, or `"cash_balance"` | ~29 lines |
| [auth-launcher/INDEX.md](./auth-launcher/INDEX.md) | AuthServer ↔ Launcher | Changing remote config signing, patch manifests, world selection, or 2FA | ~8 lines |
| [auth-website/INDEX.md](./auth-website/INDEX.md) | AuthServer ↔ Website | Changing web login/2FA/recovery proxy or Discord ticket bridge webhooks | ~7 lines |
| [studio-datatables/edf-415-455-parity.md](./studio-datatables/edf-415-455-parity.md) | Studio ↔ Guard ↔ Website | Changing `Item.edf`, `NDItem.edf`, `ItemCombine.edf`, or `MountItem` 4.55 layouts | ~30 lines |
| [data-assets/canonical-data-and-asset-formats.md](./data-assets/canonical-data-and-asset-formats.md) | Tracks 2, 3, 4, 7, 8 | **ADR-0001 (`ACCEPTED` Data/Studio):** `JSONL → MessagePack+zstd`, 3-mode `SynaptixStudio`, `SynaptixData/`, Godot policy | ~83 lines |
| [wire-protocols/ports-and-framing.md](./wire-protocols/ports-and-framing.md) | All networked tracks | Checking canonical TCP/HTTP ports, `_MSG_HEADER`, `SynPacketHeader`, or caps | ~38 lines |
| [icons-branding/unified-icon-assets.md](./icons-branding/unified-icon-assets.md) | All product tracks | Updating unified app icons or shared branding assets | ~30 lines |
