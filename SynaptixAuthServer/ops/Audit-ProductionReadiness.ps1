<#
.SYNOPSIS
  Audits Synaptix-AuthServer production readiness (Windows PowerShell 5.1 compatible).
.DESCRIPTION
  Checks authserver.toml settings, Initialize/ launcher artifacts, Synaptix-* Scheduled Tasks,
  and latest .dump / .bak backups. Outputs [PASS], [WARN], or [FAIL] without echoing secrets.
#>
param(
    [string]$AuthRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$ConfigPath = "",
    [string]$BackupDir = "",
    [string]$LauncherPubKeyPath = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($ConfigPath)) {
    $ConfigPath = Join-Path $AuthRoot "authserver.toml"
}
if ([string]::IsNullOrWhiteSpace($BackupDir)) {
    $BackupDir = Join-Path $AuthRoot "backups"
}
if ([string]::IsNullOrWhiteSpace($LauncherPubKeyPath)) {
    $LauncherPubKeyPath = Join-Path (Split-Path -Parent $AuthRoot) "SynaptixLauncher\src-tauri\remote_pubkey.hex"
}

$script:PassCount = 0
$script:WarnCount = 0
$script:FailCount = 0

function Write-AuditResult {
    param(
        [ValidateSet("PASS", "WARN", "FAIL")]
        [string]$Status,
        [string]$Check,
        [string]$Detail
    )

    switch ($Status) {
        "PASS" { $script:PassCount++; $color = "Green" }
        "WARN" { $script:WarnCount++; $color = "Yellow" }
        "FAIL" { $script:FailCount++; $color = "Red" }
    }

    Write-Host ("[{0}] {1}: {2}" -f $Status, $Check, $Detail) -ForegroundColor $color
}

function Parse-TomlSections {
    param([string]$Path)

    $data = @{}
    $currentSection = ""
    foreach ($rawLine in Get-Content -LiteralPath $Path) {
        $line = $rawLine.Trim()
        if ($line -eq "" -or $line.StartsWith("#")) { continue }

        if ($line -match '^\[\[?([^\]]+)\]\]?$') {
            $currentSection = $Matches[1].Trim()
            if (-not $data.ContainsKey($currentSection)) {
                $data[$currentSection] = @{}
            }
            continue
        }

        if ($line -match '^([a-zA-Z0-9_]+)\s*=\s*(.+)$') {
            $key = $Matches[1].Trim()
            $val = $Matches[2].Trim()
            # Strip inline comments only when not inside quotes
            if ($val.StartsWith('"')) {
                if ($val -match '^"([^"]*)"') {
                    $val = $Matches[1]
                }
            } elseif ($val.StartsWith("'")) {
                if ($val -match "^'([^']*)'") {
                    $val = $Matches[1]
                }
            } else {
                $hashIdx = $val.IndexOf('#')
                if ($hashIdx -ge 0) {
                    $val = $val.Substring(0, $hashIdx).Trim()
                }
            }
            if (-not $data.ContainsKey($currentSection)) {
                $data[$currentSection] = @{}
            }
            $data[$currentSection][$key] = $val
        }
    }
    return $data
}

function Test-IsLoopbackBind {
    param([string]$BindValue)
    if ([string]::IsNullOrWhiteSpace($BindValue)) { return $false }
    $lower = $BindValue.Trim().ToLowerInvariant()
    return ($lower.StartsWith("127.0.0.1:") -or $lower.StartsWith("[::1]:") -or $lower.StartsWith("localhost:"))
}

Write-Host "=== Synaptix-AuthServer Production Readiness Audit ==="
Write-Host ("AuthRoot: {0}" -f $AuthRoot)
Write-Host ""

# 1. authserver.toml checks
if (-not (Test-Path -LiteralPath $ConfigPath)) {
    Write-AuditResult -Status "FAIL" -Check "authserver.toml" -Detail "Configuration file not found."
} else {
    Write-AuditResult -Status "PASS" -Check "authserver.toml" -Detail "Configuration file present."
    $cfg = Parse-TomlSections -Path $ConfigPath

    # api_bearer_token length >= 32
    $token = ""
    if ($cfg.ContainsKey("security") -and $cfg["security"].ContainsKey("api_bearer_token")) {
        $token = $cfg["security"]["api_bearer_token"]
    }
    if ($token.Length -ge 32) {
        Write-AuditResult -Status "PASS" -Check "security.api_bearer_token" -Detail ("Configured (length {0} >= 32)." -f $token.Length)
    } else {
        Write-AuditResult -Status "FAIL" -Check "security.api_bearer_token" -Detail ("Missing or too short (length {0} < 32)." -f $token.Length)
    }

    # api_bind & zone_bind loopback vs public
    $apiBind = ""
    if ($cfg.ContainsKey("server") -and $cfg["server"].ContainsKey("api_bind")) {
        $apiBind = $cfg["server"]["api_bind"]
    }
    if (Test-IsLoopbackBind -BindValue $apiBind) {
        Write-AuditResult -Status "PASS" -Check "server.api_bind" -Detail ("Bound to loopback ({0})." -f $apiBind)
    } elseif ([string]::IsNullOrWhiteSpace($apiBind)) {
        Write-AuditResult -Status "WARN" -Check "server.api_bind" -Detail "Not explicitly set (verify default is loopback)."
    } else {
        Write-AuditResult -Status "WARN" -Check "server.api_bind" -Detail ("Non-loopback bind ({0}); ensure firewall blocks port externally." -f $apiBind)
    }

    $zoneBind = ""
    if ($cfg.ContainsKey("server") -and $cfg["server"].ContainsKey("zone_bind")) {
        $zoneBind = $cfg["server"]["zone_bind"]
    }
    if (Test-IsLoopbackBind -BindValue $zoneBind) {
        Write-AuditResult -Status "PASS" -Check "server.zone_bind" -Detail ("Bound to loopback ({0})." -f $zoneBind)
    } elseif ([string]::IsNullOrWhiteSpace($zoneBind)) {
        Write-AuditResult -Status "WARN" -Check "server.zone_bind" -Detail "Not explicitly set (verify default is loopback)."
    } else {
        Write-AuditResult -Status "WARN" -Check "server.zone_bind" -Detail ("Non-loopback bind ({0}); ensure zone_allowed_cidrs and firewall restrict access." -f $zoneBind)
    }

    # database.password non-empty
    $dbPass = ""
    if ($cfg.ContainsKey("database") -and $cfg["database"].ContainsKey("password")) {
        $dbPass = $cfg["database"]["password"]
    }
    if (-not [string]::IsNullOrWhiteSpace($dbPass)) {
        Write-AuditResult -Status "PASS" -Check "database.password" -Detail "Configured (non-empty)."
    } else {
        Write-AuditResult -Status "FAIL" -Check "database.password" -Detail "Database password is empty."
    }

    # database.enabled / ssl_mode
    $dbSection = if ($cfg.ContainsKey("database")) { $cfg["database"] } else { @{} }
    if ($dbSection.ContainsKey("enabled") -and $dbSection["enabled"].ToLowerInvariant() -eq "false") {
        Write-AuditResult -Status "FAIL" -Check "database.enabled" -Detail "Disabled: the daemon will only start with --mock-db (test accounts)."
    }
    $dbHost = if ($dbSection.ContainsKey("host")) { $dbSection["host"] } else { "127.0.0.1" }
    $sslMode = if ($dbSection.ContainsKey("ssl_mode")) { $dbSection["ssl_mode"].ToLowerInvariant() } else { "prefer" }
    $dbIsLocal = ($dbHost -eq "127.0.0.1" -or $dbHost -eq "localhost" -or $dbHost -eq "::1")
    if ($dbIsLocal -or $sslMode -eq "require") {
        Write-AuditResult -Status "PASS" -Check "database.ssl_mode" -Detail ("'{0}' with host {1}." -f $sslMode, $dbHost)
    } else {
        Write-AuditResult -Status "FAIL" -Check "database.ssl_mode" -Detail ("Remote database host {0} with ssl_mode '{1}'; set ssl_mode = `"require`"." -f $dbHost, $sslMode)
    }

    # security: zone allowlist, registration, proxy trust
    $sec = if ($cfg.ContainsKey("security")) { $cfg["security"] } else { @{} }
    $zoneCidrs = if ($sec.ContainsKey("zone_allowed_cidrs")) { $sec["zone_allowed_cidrs"] } else { "" }
    if ([string]::IsNullOrWhiteSpace($zoneCidrs)) {
        Write-AuditResult -Status "PASS" -Check "security.zone_allowed_cidrs" -Detail "Not set (built-in default: loopback only)."
    } elseif ($zoneCidrs -match '/(0|8|16)\b') {
        Write-AuditResult -Status "WARN" -Check "security.zone_allowed_cidrs" -Detail ("Wide range allowed ({0}); list only the ZoneServer host(s). That link carries player passwords and the cash-DB credentials." -f $zoneCidrs)
    } else {
        Write-AuditResult -Status "PASS" -Check "security.zone_allowed_cidrs" -Detail ("Restricted ({0})." -f $zoneCidrs)
    }

    $allowReg = if ($sec.ContainsKey("allow_public_registration")) { $sec["allow_public_registration"].ToLowerInvariant() } else { "true" }
    if ($allowReg -eq "true") {
        Write-AuditResult -Status "WARN" -Check "security.allow_public_registration" -Detail "Enabled: anyone can create accounts (HTTP register and in-game join). Confirm this is intended."
    } else {
        Write-AuditResult -Status "PASS" -Check "security.allow_public_registration" -Detail "Disabled."
    }

    $proxies = if ($sec.ContainsKey("trusted_proxy_cidrs")) { $sec["trusted_proxy_cidrs"] } else { "" }
    if ($proxies -match '0\.0\.0\.0/0' -or $proxies -match '/(0|8)\b') {
        Write-AuditResult -Status "FAIL" -Check "security.trusted_proxy_cidrs" -Detail ("Too wide ({0}): any client could forge its IP via X-Forwarded-For." -f $proxies)
    } else {
        Write-AuditResult -Status "PASS" -Check "security.trusted_proxy_cidrs" -Detail $(if ($proxies) { "Restricted ($proxies)." } else { "Not set (built-in default: loopback only)." })
    }

    $devReq = if ($sec.ContainsKey("require_dev_ip_whitelist")) { $sec["require_dev_ip_whitelist"].ToLowerInvariant() } else { "true" }
    if ($devReq -eq "true") {
        Write-AuditResult -Status "PASS" -Check "security.require_dev_ip_whitelist" -Detail "Staff accounts are IP-restricted."
    } else {
        Write-AuditResult -Status "FAIL" -Check "security.require_dev_ip_whitelist" -Detail "Disabled: GM accounts can sign in from any address."
    }

    # Discord bridge token separation
    $botEnv = Join-Path $AuthRoot "discord_rfo_bot.env"
    if (Test-Path -LiteralPath $botEnv) {
        if (Select-String -LiteralPath $botEnv -Pattern '^\s*DISCORD_BRIDGE_TOKEN\s*=\s*\S+' -Quiet) {
            Write-AuditResult -Status "PASS" -Check "discord.bridge_token" -Detail "Separate DISCORD_BRIDGE_TOKEN configured."
        } else {
            Write-AuditResult -Status "WARN" -Check "discord.bridge_token" -Detail "DISCORD_BRIDGE_TOKEN not set: the ticket bridge shares the AuthServer admin token with the website."
        }
    }

    # smtp.enabled
    $smtpEnabled = "false"
    if ($cfg.ContainsKey("smtp") -and $cfg["smtp"].ContainsKey("enabled")) {
        $smtpEnabled = $cfg["smtp"]["enabled"].ToLowerInvariant()
    }
    if ($smtpEnabled -eq "true") {
        $smtpHost = ""
        if ($cfg["smtp"].ContainsKey("host")) { $smtpHost = $cfg["smtp"]["host"] }
        if ([string]::IsNullOrWhiteSpace($smtpHost)) {
            Write-AuditResult -Status "FAIL" -Check "smtp.enabled" -Detail "SMTP enabled but smtp.host is empty."
        } else {
            Write-AuditResult -Status "PASS" -Check "smtp.enabled" -Detail ("Enabled (host: {0})." -f $smtpHost)
        }
    } else {
        Write-AuditResult -Status "WARN" -Check "smtp.enabled" -Detail "Disabled (emails will only log to outbox_log_path)."
    }

    # alerts.enabled
    $alertsEnabled = "false"
    if ($cfg.ContainsKey("alerts") -and $cfg["alerts"].ContainsKey("enabled")) {
        $alertsEnabled = $cfg["alerts"]["enabled"].ToLowerInvariant()
    }
    if ($alertsEnabled -eq "true") {
        $webhookSet = $false
        if ($cfg["alerts"].ContainsKey("discord_webhook_url") -and -not [string]::IsNullOrWhiteSpace($cfg["alerts"]["discord_webhook_url"])) {
            $webhookSet = $true
        }
        if ($webhookSet) {
            Write-AuditResult -Status "PASS" -Check "alerts.enabled" -Detail "Enabled with Discord webhook configured."
        } else {
            Write-AuditResult -Status "WARN" -Check "alerts.enabled" -Detail "Enabled but discord_webhook_url is empty."
        }
    } else {
        Write-AuditResult -Status "WARN" -Check "alerts.enabled" -Detail "Disabled (no Discord security/zone alerts)."
    }
}

# 2. Initialize/ launcher artifact checks
$initDir = Join-Path $AuthRoot "Initialize"
$requiredInitFiles = @("launcher_remote.json", "launcher_remote.json.sig", "launcher_ed25519.key")
foreach ($fileName in $requiredInitFiles) {
    $filePath = Join-Path $initDir $fileName
    if (Test-Path -LiteralPath $filePath) {
        $item = Get-Item -LiteralPath $filePath
        if ($item.Length -gt 0) {
            Write-AuditResult -Status "PASS" -Check ("Initialize/{0}" -f $fileName) -Detail ("Present ({0} bytes)." -f $item.Length)
        } else {
            Write-AuditResult -Status "FAIL" -Check ("Initialize/{0}" -f $fileName) -Detail "File exists but is empty."
        }
    } else {
        Write-AuditResult -Status "FAIL" -Check ("Initialize/{0}" -f $fileName) -Detail "Missing required launcher file."
    }
}

# 2b. Verify Ed25519 keypair matches SynaptixLauncher/src-tauri/remote_pubkey.hex
$edKeyPath = Join-Path $initDir "launcher_ed25519.key"
if ((Test-Path -LiteralPath $edKeyPath) -and (Test-Path -LiteralPath $LauncherPubKeyPath)) {
    $expectedPubHex = (Get-Content -LiteralPath $LauncherPubKeyPath | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith("#") } | Select-Object -First 1)
    $nodeCmd = Get-Command node -ErrorAction SilentlyContinue
    if ([string]::IsNullOrWhiteSpace($expectedPubHex)) {
        Write-AuditResult -Status "WARN" -Check "Initialize/Ed25519Pubkey" -Detail "remote_pubkey.hex contains no public key hex."
    } elseif ($null -eq $nodeCmd) {
        Write-AuditResult -Status "WARN" -Check "Initialize/Ed25519Pubkey" -Detail "node.exe not found; skipped Ed25519 public key derivation check."
    } else {
        $js = "const c=require('crypto'),f=require('fs');const s=Buffer.from(f.readFileSync(process.argv[1],'utf8').trim(),'hex');if(s.length!==32)process.exit(2);const k=c.createPrivateKey({key:Buffer.concat([Buffer.from('302e020100300506032b657004220420','hex'),s]),format:'der',type:'pkcs8'});console.log(c.createPublicKey(k).export({format:'der',type:'spki'}).subarray(-32).toString('hex'));"
        $derivedPubHex = (& $nodeCmd.Source -e $js $edKeyPath 2>$null | Out-String).Trim()
        if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($derivedPubHex)) {
            Write-AuditResult -Status "FAIL" -Check "Initialize/Ed25519Pubkey" -Detail "Failed to derive public key from Initialize/launcher_ed25519.key."
        } elseif ($derivedPubHex.ToLowerInvariant() -eq $expectedPubHex.ToLowerInvariant()) {
            Write-AuditResult -Status "PASS" -Check "Initialize/Ed25519Pubkey" -Detail "Initialize/launcher_ed25519.key public key matches remote_pubkey.hex."
        } else {
            Write-AuditResult -Status "FAIL" -Check "Initialize/Ed25519Pubkey" -Detail "Initialize/launcher_ed25519.key public key does NOT match SynaptixLauncher/src-tauri/remote_pubkey.hex."
        }
    }
} else {
    Write-AuditResult -Status "WARN" -Check "Initialize/Ed25519Pubkey" -Detail "Skipped keypair match check (launcher_ed25519.key or remote_pubkey.hex not found)."
}

# 2c. Verify public URLs in Initialize/launcher_remote.json use https://
$remoteJsonPath = Join-Path $initDir "launcher_remote.json"
if (Test-Path -LiteralPath $remoteJsonPath) {
    try {
        $remoteCfg = Get-Content -LiteralPath $remoteJsonPath -Raw | ConvertFrom-Json
        $urlFields = @("patch_url", "race_online_url", "website_url", "discord_url", "support_url", "register_url", "forgot_url")
        $nonHttpsLocal = @()
        $nonHttpsPublic = @()
        foreach ($field in $urlFields) {
            $val = $remoteCfg.$field
            if (-not [string]::IsNullOrWhiteSpace($val)) {
                $u = ([string]$val).Trim()
                if (-not $u.StartsWith("https://", [System.StringComparison]::OrdinalIgnoreCase)) {
                    if ($u -match '^http://(127\.0\.0\.1|localhost)(:|/|$)') {
                        $nonHttpsLocal += "$field=$u"
                    } else {
                        $nonHttpsPublic += "$field=$u"
                    }
                }
            }
        }
        if ($nonHttpsPublic.Count -gt 0) {
            Write-AuditResult -Status "FAIL" -Check "Initialize/launcher_remote.json:HTTPS" -Detail ("Non-HTTPS public URLs: {0}" -f ($nonHttpsPublic -join ", "))
        } elseif ($nonHttpsLocal.Count -gt 0) {
            Write-AuditResult -Status "WARN" -Check "Initialize/launcher_remote.json:HTTPS" -Detail ("Local HTTP URLs found (replace with https:// for production): {0}" -f ($nonHttpsLocal -join ", "))
        } else {
            Write-AuditResult -Status "PASS" -Check "Initialize/launcher_remote.json:HTTPS" -Detail "All configured URLs use https://."
        }
    } catch {
        Write-AuditResult -Status "FAIL" -Check "Initialize/launcher_remote.json:HTTPS" -Detail ("Failed to parse JSON: {0}" -f $_.Exception.Message)
    }
}

# 3. Scheduled Tasks (Synaptix-*)
$expectedTasks = @(
    "Synaptix-PostgreSQL17",
    "Synaptix-AuthServer",
    "Synaptix-DiscordBot",
    "Synaptix-DailyAuthBackup",
    "Synaptix-World-Backup"
)

try {
    $registeredTasks = @(Get-ScheduledTask -TaskName "Synaptix-*" -ErrorAction SilentlyContinue)
    $registeredNames = @()
    foreach ($t in $registeredTasks) {
        $registeredNames += $t.TaskName
    }

    if ($registeredTasks.Count -eq 0) {
        Write-AuditResult -Status "WARN" -Check "ScheduledTasks" -Detail "No Synaptix-* scheduled tasks registered (run ops/Install-VpsTasks.ps1 on VPS)."
    } else {
        foreach ($taskName in $expectedTasks) {
            $match = $registeredTasks | Where-Object { $_.TaskName -eq $taskName } | Select-Object -First 1
            if ($null -ne $match) {
                Write-AuditResult -Status "PASS" -Check ("Task:{0}" -f $taskName) -Detail ("Registered (State: {0})." -f $match.State)
            } else {
                Write-AuditResult -Status "WARN" -Check ("Task:{0}" -f $taskName) -Detail "Not registered."
            }
        }
    }
} catch {
    Write-AuditResult -Status "WARN" -Check "ScheduledTasks" -Detail ("Unable to query scheduled tasks: {0}" -f $_.Exception.Message)
}

# 4. Latest .dump / .bak backups
if (-not (Test-Path -LiteralPath $BackupDir)) {
    Write-AuditResult -Status "WARN" -Check "Backups" -Detail ("Backup directory not found ({0})." -f $BackupDir)
} else {
    $now = Get-Date
    foreach ($ext in @("*.dump", "*.bak")) {
        $latest = Get-ChildItem -LiteralPath $BackupDir -Filter $ext -File -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime -Descending |
            Select-Object -First 1

        if ($null -eq $latest) {
            Write-AuditResult -Status "WARN" -Check ("Backup:{0}" -f $ext) -Detail "No backup files found."
        } else {
            $ageHours = [math]::Round(($now - $latest.LastWriteTime).TotalHours, 1)
            $sizeKb = [math]::Round($latest.Length / 1KB, 1)
            if ($ageHours -le 48) {
                Write-AuditResult -Status "PASS" -Check ("Backup:{0}" -f $ext) -Detail ("Latest {0} ({1} KB, {2}h ago)." -f $latest.Name, $sizeKb, $ageHours)
            } else {
                Write-AuditResult -Status "WARN" -Check ("Backup:{0}" -f $ext) -Detail ("Latest {0} is {1}h old (> 48h)." -f $latest.Name, $ageHours)
            }
        }
    }
}

Write-Host ""
Write-Host ("Summary: PASS={0}, WARN={1}, FAIL={2}" -f $script:PassCount, $script:WarnCount, $script:FailCount)

if ($script:FailCount -gt 0) {
    exit 1
}
exit 0
