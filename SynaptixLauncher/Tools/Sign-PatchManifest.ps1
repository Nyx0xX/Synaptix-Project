<#
.SYNOPSIS
  Signs a manifest (or the remote config JSON) with the owner's ed25519 secret key.
.DESCRIPTION
  Writes <file>.sig next to the file. The secret file is created once with:
    cargo run -p synaptix-core --example remote_sign -- keygen <secret-file>
  Keep that file offline. The printed public key goes into src-tauri\remote_pubkey.hex.
.EXAMPLE
  .\Sign-PatchManifest.ps1 -SecretFile D:\keys\synaptix.key -File D:\Release\manifest.json
#>
param(
  [Parameter(Mandatory)][string]$SecretFile,
  [Parameter(Mandatory)][string]$File
)
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
Push-Location $project
try {
  cargo run -q -p synaptix-core --example remote_sign -- sign $SecretFile $File
  if ($LASTEXITCODE -ne 0) { throw 'signing failed' }
  if ($File -like '*manifest.json') {
    cargo run -q -p synaptix-core --example remote_sign -- check-manifest $File
    if ($LASTEXITCODE -ne 0) { throw 'the manifest is not valid for the launcher' }
  }
} finally { Pop-Location }
