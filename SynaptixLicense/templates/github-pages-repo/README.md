# Synaptix Licenses (GitHub Pages Distribution)

Public, read-only distribution repository for signed Synaptix License v1 manifests, served over HTTPS via GitHub Pages.

## Public Endpoint

- **Repository:** `https://github.com/Nyx0xX/synaptix-licenses`
- **GitHub Pages Base URL:** `https://nyx0xx.github.io/synaptix-licenses/v1/`

## Repository Layout

```text
.gitattributes                  # Enforces binary-exact LF handling for signed artifacts
v1/
  studio/
    licenses.json               # StudioRegistryV1 (schema: 1, LF-only)
    licenses.json.sig           # Detached Ed25519 signature (128 lowercase hex + LF)
  customers/
    <customer_id>.json          # CustomerLicenseV1 (schema: 1, LF-only)
    <customer_id>.json.sig      # Detached Ed25519 signature (128 lowercase hex + LF)
```

## GitHub Pages Setup

1. Create the public GitHub repository `Nyx0xX/synaptix-licenses` and push this template to `main`.
2. In GitHub repository **Settings -> Pages**, set **Source** to **Deploy from a branch**, select branch `main` and folder `/ (root)`, and save.
3. Verify HTTPS delivery at:
   - `https://nyx0xx.github.io/synaptix-licenses/v1/studio/licenses.json`
   - `https://nyx0xx.github.io/synaptix-licenses/v1/studio/licenses.json.sig`
4. Runtime consumers fetch unauthenticated HTTPS directly from GitHub Pages (`max_redirects(0)`). Never embed a GitHub Personal Access Token (PAT) in any client or server binary.

## Binary-Exact Signing Invariant (`.gitattributes`)

Every `.sig` file is an Ed25519 signature over the **exact raw bytes** of its paired `.json` file.

- `.gitattributes` MUST retain `*.json -text` and `*.sig -text` so Git never performs CRLF/LF line-ending conversion on checkout or push.
- All signed `.json` and `.sig` files MUST use LF (`\n`) line endings only.
- Validate the repository before every push with `synaptix-license-cli check-repo <repo-dir> <pubkey-hex>`.

## Security Policy

- **NEVER commit private signing keys** (keep `%USERPROFILE%\.synaptix-keys\license-master.key` strictly offline on the owner machine).
- **NEVER commit plaintext operator vaults** (keep `%APPDATA%\SynaptixLicenseManager\vault.json` strictly local).
- **NEVER commit GitHub PATs, raw license keys, or raw HWIDs.** Only per-entry salted SHA-256 hashes (`SYNAPTIX-LIC-V1|<salt>|<normalized>`) and detached Ed25519 signatures belong in this repository.
