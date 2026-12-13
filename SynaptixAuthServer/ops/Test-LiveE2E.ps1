<#
.SYNOPSIS
  Live End-to-End (E2E) verification suite for the running Synaptix-AuthServer + ZoneServer + Client stack.
.DESCRIPTION
  Runs 5 non-destructive live verification groups against the running local stack:
    1. TCP Ports (5432, 1433, 10001, 28080, 29000, 27780)
    2. AuthServer & ZoneServer HTTP/API (/healthz, /metrics, /api/v1/overview auth, /api/v1/worlds)
    3. Launcher Hub & Patch CDN (/launcher/remote.json, .sig, race-online.json, /patches/manifest.json, .sig, traversal)
    4. Full Disposable Client Lifecycle (Register -> Login -> Worlds -> Send OTP -> Outbox -> Verify OTP -> Logout)
    5. Deployed Client & Launcher PE Machine Header Check (SynaptixLauncher.exe, RF_Online.bin, Reforged Faith Online.bin)

  Any disposable e2etest* account created during Group 4 is ALWAYS deleted from PostgreSQL in a finally block.
  Compatible with Windows PowerShell 5.1.
#>
param(
    [string]$ConfigPath = (Join-Path (Split-Path -Parent $PSScriptRoot) "authserver.toml"),
    [string]$PsqlPath = $(Join-Path $(if ($env:SYNAPTIX_PG_BIN) { $env:SYNAPTIX_PG_BIN } else { "D:\Apps\PostgreSQL\17\bin" }) "psql.exe"),
    [string]$ClientDir = "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client"
)

$ErrorActionPreference = "Stop"

Add-Type -AssemblyName System.Net.Http

$script:PassCount = 0
$script:FailCount = 0

function Assert-Check {
    param(
        [string]$Group,
        [string]$Name,
        [bool]$Condition,
        [string]$Detail = ""
    )
    if ($Condition) {
        $script:PassCount++
        Write-Host ("[PASS] [{0}] {1}" -f $Group, $Name) -ForegroundColor Green -NoNewline
        if ($Detail) {
            Write-Host (" - {0}" -f $Detail) -ForegroundColor Gray
        } else {
            Write-Host ""
        }
    } else {
        $script:FailCount++
        Write-Host ("[FAIL] [{0}] {1}" -f $Group, $Name) -ForegroundColor Red -NoNewline
        if ($Detail) {
            Write-Host (" - {0}" -f $Detail) -ForegroundColor Yellow
        } else {
            Write-Host ""
        }
    }
}

function Read-AuthConfig {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        throw "authserver.toml not found at $Path"
    }

    $cfg = @{
        api_bind = "127.0.0.1:28080"
        api_bearer_token = ""
        db_host = "127.0.0.1"
        db_port = "5432"
        db_name = "synaptix_auth"
        db_user = "synaptix"
        db_pass = ""
    }

    $section = ""
    foreach ($line in Get-Content -LiteralPath $Path) {
        $trim = $line.Trim()
        if ($trim -eq "" -or $trim.StartsWith("#")) { continue }
        if ($trim -match '^\[(.+)\]$') {
            $section = $Matches[1].Trim()
            continue
        }
        if ($trim -match '^([a-zA-Z0-9_]+)\s*=\s*(.+)$') {
            $k = $Matches[1]
            $v = $Matches[2]
            # Strip inline comment if outside quotes
            if ($v -match '^"([^"]*)"') {
                $v = $Matches[1]
            } elseif ($v -match "^'([^']*)'") {
                $v = $Matches[1]
            } else {
                $v = ($v -split '#', 2)[0].Trim()
            }

            if ($section -eq "" -or $section -eq "server" -or $section -eq "api" -or $section -eq "security") {
                if ($k -eq "api_bind") {
                    $cfg.api_bind = $v.Replace("0.0.0.0", "127.0.0.1")
                } elseif ($k -eq "api_bearer_token") {
                    $cfg.api_bearer_token = $v
                }
            } elseif ($section -eq "database") {
                switch ($k) {
                    "host" { $cfg.db_host = $v }
                    "port" { $cfg.db_port = $v }
                    "database" { $cfg.db_name = $v }
                    "username" { $cfg.db_user = $v }
                    "password" { $cfg.db_pass = $v }
                }
            }
        }
    }
    return $cfg
}

function Test-TcpPort {
    param(
        [string]$HostName = "127.0.0.1",
        [int]$Port,
        [int]$TimeoutMs = 2000
    )
    $client = New-Object System.Net.Sockets.TcpClient
    try {
        $ar = $client.BeginConnect($HostName, $Port, $null, $null)
        $wait = $ar.AsyncWaitHandle.WaitOne($TimeoutMs, $false)
        if (-not $wait) { return $false }
        $client.EndConnect($ar)
        return $true
    } catch {
        return $false
    } finally {
        $client.Dispose()
    }
}

function Invoke-Http {
    param(
        [System.Net.Http.HttpClient]$Client,
        [string]$Method,
        [string]$Url,
        [hashtable]$Headers = @{},
        [AllowNull()][string]$JsonBody = $null
    )
    $req = New-Object System.Net.Http.HttpRequestMessage((New-Object System.Net.Http.HttpMethod($Method)), $Url)
    foreach ($key in $Headers.Keys) {
        $req.Headers.TryAddWithoutValidation($key, [string]$Headers[$key]) | Out-Null
    }
    if (-not [string]::IsNullOrEmpty($JsonBody)) {
        $req.Content = New-Object System.Net.Http.StringContent($JsonBody, [System.Text.Encoding]::UTF8, "application/json")
    }
    $resp = $Client.SendAsync($req).GetAwaiter().GetResult()
    $body = $resp.Content.ReadAsStringAsync().GetAwaiter().GetResult()
    $code = [int]$resp.StatusCode
    $resp.Dispose()
    $req.Dispose()
    return @{
        StatusCode = $code
        Body = $body
    }
}

function Get-PeMachineHeader {
    param([string]$FilePath)
    if (-not (Test-Path -LiteralPath $FilePath)) {
        return $null
    }
    $fs = [System.IO.File]::OpenRead($FilePath)
    try {
        $buf = New-Object byte[] 4096
        $read = $fs.Read($buf, 0, $buf.Length)
        if ($read -lt 64) { return $null }
        if ($buf[0] -ne 0x4D -or $buf[1] -ne 0x5A) { return $null }
        $peOffset = [BitConverter]::ToInt32($buf, 0x3C)
        if ($peOffset -lt 0 -or ($peOffset + 6) -gt $read) { return $null }
        if ($buf[$peOffset] -ne 0x50 -or $buf[$peOffset + 1] -ne 0x45 -or $buf[$peOffset + 2] -ne 0x00 -or $buf[$peOffset + 3] -ne 0x00) {
            return $null
        }
        return [BitConverter]::ToUInt16($buf, $peOffset + 4)
    } finally {
        $fs.Dispose()
    }
}

$cfg = Read-AuthConfig -Path $ConfigPath
$baseUrl = "http://$($cfg.api_bind)"
$adminHeaders = @{}
if ($cfg.api_bearer_token) {
    $adminHeaders["Authorization"] = "Bearer $($cfg.api_bearer_token)"
}

$httpHandler = New-Object System.Net.Http.HttpClientHandler
$httpHandler.AllowAutoRedirect = $false
$httpClient = New-Object System.Net.Http.HttpClient($httpHandler)
$httpClient.Timeout = [TimeSpan]::FromSeconds(10)

# Disposable test account (<= 12 chars required by AuthServer)
$randSuffix = Get-Random -Minimum 1000 -Maximum 9999
$testAccountId = "e2etest$randSuffix"
$testPassword = "E2e!Pass$randSuffix"
$testEmail = "$testAccountId@example.test"
$dbCleanupStatus = "Not needed"

Write-Host ""
Write-Host "=== Synaptix Live E2E Verification Suite ===" -ForegroundColor Cyan
Write-Host "Target API : $baseUrl" -ForegroundColor Gray
Write-Host "Test User  : $testAccountId" -ForegroundColor Gray
Write-Host ""

try {
    # -------------------------------------------------------------------------
    # Group 1: TCP Ports
    # -------------------------------------------------------------------------
    $ports = @(
        @{ Port = 5432;  Label = "PostgreSQL 17 (5432)" },
        @{ Port = 1433;  Label = "MSSQL (1433)" },
        @{ Port = 10001; Label = "Auth Login (10001)" },
        @{ Port = 28080; Label = "Auth API (28080)" },
        @{ Port = 29000; Label = "Auth Zone (29000)" },
        @{ Port = 27780; Label = "ZoneServer (27780)" }
    )
    foreach ($p in $ports) {
        $open = Test-TcpPort -HostName "127.0.0.1" -Port $p.Port
        Assert-Check -Group "1-TCP" -Name $p.Label -Condition $open -Detail ($(if ($open) { "LISTENING" } else { "CLOSED" }))
    }

    # -------------------------------------------------------------------------
    # Group 2: AuthServer & ZoneServer
    # -------------------------------------------------------------------------
    $resHealth = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/healthz"
    $healthOk = $false
    if ($resHealth.StatusCode -eq 200) {
        try {
            $hj = $resHealth.Body | ConvertFrom-Json
            $healthOk = ($hj.status -eq "ok")
        } catch { $healthOk = $false }
    }
    Assert-Check -Group "2-Auth" -Name "GET /healthz (status=ok)" -Condition $healthOk -Detail ("HTTP {0}" -f $resHealth.StatusCode)

    $resMetrics = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/metrics"
    $metricsOk = ($resMetrics.StatusCode -eq 200 -and $resMetrics.Body -match "synaptix_")
    Assert-Check -Group "2-Auth" -Name "GET /metrics (contains synaptix_)" -Condition $metricsOk -Detail ("HTTP {0}" -f $resMetrics.StatusCode)

    $resOvUnauth = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/api/v1/overview"
    Assert-Check -Group "2-Auth" -Name "GET /api/v1/overview without token -> 401" -Condition ($resOvUnauth.StatusCode -eq 401) -Detail ("HTTP {0}" -f $resOvUnauth.StatusCode)

    $resOvAuth = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/api/v1/overview" -Headers $adminHeaders
    Assert-Check -Group "2-Auth" -Name "GET /api/v1/overview with bearer token -> 200" -Condition ($resOvAuth.StatusCode -eq 200) -Detail ("HTTP {0}" -f $resOvAuth.StatusCode)

    $resWorlds = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/api/v1/worlds" -Headers $adminHeaders
    $worldOk = $false
    $worldDetail = "HTTP $($resWorlds.StatusCode)"
    if ($resWorlds.StatusCode -eq 200) {
        try {
            $wj = @($resWorlds.Body | ConvertFrom-Json)
            $novus = $wj | Where-Object { $_.name -eq "RF NOVUS" } | Select-Object -First 1
            if ($novus -and $novus.open -eq $true -and $novus.service -eq $true -and [int]$novus.gate_port -eq 27780) {
                $worldOk = $true
                $worldDetail = "RF NOVUS open=true service=true gate_port=27780"
            } elseif ($novus) {
                $worldDetail = "RF NOVUS open=$($novus.open) service=$($novus.service) gate_port=$($novus.gate_port)"
            } else {
                $worldDetail = "RF NOVUS not found"
            }
        } catch {
            $worldDetail = "Invalid JSON"
        }
    }
    Assert-Check -Group "2-Auth" -Name "GET /api/v1/worlds -> RF NOVUS online" -Condition $worldOk -Detail $worldDetail

    # -------------------------------------------------------------------------
    # Group 3: Launcher Hub & Patch CDN
    # -------------------------------------------------------------------------
    $resRemote = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/launcher/remote.json"
    $remoteJsonOk = $false
    if ($resRemote.StatusCode -eq 200) {
        try { $null = $resRemote.Body | ConvertFrom-Json; $remoteJsonOk = $true } catch { $remoteJsonOk = $false }
    }
    Assert-Check -Group "3-CDN" -Name "GET /launcher/remote.json" -Condition $remoteJsonOk -Detail ("HTTP {0}" -f $resRemote.StatusCode)

    $resRemoteSig = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/launcher/remote.json.sig"
    $remoteSigTrim = $resRemoteSig.Body.Trim()
    $remoteSigOk = ($resRemoteSig.StatusCode -eq 200 -and $remoteSigTrim -match '^[0-9a-fA-F]{128}$')
    Assert-Check -Group "3-CDN" -Name "GET /launcher/remote.json.sig (128 hex chars)" -Condition $remoteSigOk -Detail ("HTTP {0}, len={1}" -f $resRemoteSig.StatusCode, $remoteSigTrim.Length)

    $resRace = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/launcher/race-online.json"
    $raceOk = $false
    if ($resRace.StatusCode -eq 200) {
        try { $null = $resRace.Body | ConvertFrom-Json; $raceOk = $true } catch { $raceOk = $false }
    }
    Assert-Check -Group "3-CDN" -Name "GET /launcher/race-online.json" -Condition $raceOk -Detail ("HTTP {0}" -f $resRace.StatusCode)

    $resManifest = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/patches/manifest.json"
    $manifestOk = $false
    if ($resManifest.StatusCode -eq 200) {
        try { $null = $resManifest.Body | ConvertFrom-Json; $manifestOk = $true } catch { $manifestOk = $false }
    }
    Assert-Check -Group "3-CDN" -Name "GET /patches/manifest.json" -Condition $manifestOk -Detail ("HTTP {0}" -f $resManifest.StatusCode)

    $resManifestSig = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/patches/manifest.json.sig"
    $manifestSigTrim = $resManifestSig.Body.Trim()
    $manifestSigOk = ($resManifestSig.StatusCode -eq 200 -and $manifestSigTrim -match '^[0-9a-fA-F]{128}$')
    Assert-Check -Group "3-CDN" -Name "GET /patches/manifest.json.sig (128 hex chars)" -Condition $manifestSigOk -Detail ("HTTP {0}, len={1}" -f $resManifestSig.StatusCode, $manifestSigTrim.Length)

    $resTraversal = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/patches/../authserver.toml"
    $travOk = ($resTraversal.StatusCode -ne 200 -and $resTraversal.Body -notmatch 'api_bearer_token')
    Assert-Check -Group "3-CDN" -Name "Path traversal /patches/../authserver.toml rejected" -Condition $travOk -Detail ("HTTP {0}" -f $resTraversal.StatusCode)

    # -------------------------------------------------------------------------
    # Group 4: Full Disposable Client Lifecycle
    # -------------------------------------------------------------------------
    $regPayload = @{
        account_id = $testAccountId
        password   = $testPassword
        email      = $testEmail
        birth_date = "1995-05-15"
    } | ConvertTo-Json -Compress
    $resReg = Invoke-Http -Client $httpClient -Method "POST" -Url "$baseUrl/api/v1/client/register" -JsonBody $regPayload
    $regOk = $false
    if ($resReg.StatusCode -eq 201) {
        try {
            $rj = $resReg.Body | ConvertFrom-Json
            $regOk = ($rj.account_id -eq $testAccountId -and [int]$rj.serial -gt 0)
        } catch { $regOk = $false }
    }
    $regDetail = if ($regOk) { "HTTP $($resReg.StatusCode)" } else { "HTTP $($resReg.StatusCode): $($resReg.Body)" }
    Assert-Check -Group "4-Life" -Name "POST /api/v1/client/register" -Condition $regOk -Detail $regDetail

    $loginPayload = @{
        account_id = $testAccountId
        password   = $testPassword
    } | ConvertTo-Json -Compress
    $resLogin = Invoke-Http -Client $httpClient -Method "POST" -Url "$baseUrl/api/v1/client/login" -JsonBody $loginPayload
    $sessionToken = $null
    $loginOk = $false
    if ($resLogin.StatusCode -eq 200) {
        try {
            $lj = $resLogin.Body | ConvertFrom-Json
            if ($lj.session_token -and $lj.account_id -eq $testAccountId) {
                $sessionToken = [string]$lj.session_token
                $loginOk = $true
            }
        } catch { $loginOk = $false }
    }
    Assert-Check -Group "4-Life" -Name "POST /api/v1/client/login" -Condition $loginOk -Detail ("HTTP {0}" -f $resLogin.StatusCode)

    $clientHeaders = @{}
    if ($sessionToken) {
        $clientHeaders["Authorization"] = "Bearer $sessionToken"
    }

    $resClientWorlds = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/api/v1/client/worlds" -Headers $clientHeaders
    $cwOk = $false
    if ($resClientWorlds.StatusCode -eq 200) {
        try {
            $cwj = @($resClientWorlds.Body | ConvertFrom-Json)
            $cwOk = ($cwj.Count -ge 1 -and ($cwj | Where-Object { $_.name -eq "RF NOVUS" }).Count -ge 1)
        } catch { $cwOk = $false }
    }
    Assert-Check -Group "4-Life" -Name "GET /api/v1/client/worlds" -Condition $cwOk -Detail ("HTTP {0}" -f $resClientWorlds.StatusCode)

    $sendVerifyPayload = @{
        account_id = $testAccountId
        password   = $testPassword
    } | ConvertTo-Json -Compress
    $resSendVerify = Invoke-Http -Client $httpClient -Method "POST" -Url "$baseUrl/api/v1/client/email/send-verify" -JsonBody $sendVerifyPayload
    $svOk = $false
    if ($resSendVerify.StatusCode -eq 200) {
        try {
            $svj = $resSendVerify.Body | ConvertFrom-Json
            $svOk = ($svj.ok -eq $true)
        } catch { $svOk = $false }
    }
    Assert-Check -Group "4-Life" -Name "POST /api/v1/client/email/send-verify" -Condition $svOk -Detail ("HTTP {0}" -f $resSendVerify.StatusCode)

    $resOutbox = Invoke-Http -Client $httpClient -Method "GET" -Url "$baseUrl/api/v1/mail/outbox?limit=20" -Headers $adminHeaders
    $otpCode = $null
    $outboxOk = $false
    if ($resOutbox.StatusCode -eq 200) {
        try {
            $parsedOutbox = $resOutbox.Body | ConvertFrom-Json
            $ob = if ($parsedOutbox -is [System.Array]) { $parsedOutbox } else { @($parsedOutbox) }
            $entry = $ob | Where-Object { $_.account_id -eq $testAccountId -and $_.purpose -eq "EMAIL_VERIFY" -and $_.code } | Select-Object -First 1
            if ($entry) {
                $otpCode = [string]$entry.code
                $outboxOk = ($otpCode -match '^\d{6}$')
            }
        } catch { $outboxOk = $false }
    }
    Assert-Check -Group "4-Life" -Name "GET /api/v1/mail/outbox (fetch 6-digit OTP)" -Condition $outboxOk -Detail ("HTTP {0}" -f $resOutbox.StatusCode)

    $verifyPayload = @{
        account_id = $testAccountId
        code       = $(if ($otpCode) { $otpCode } else { "000000" })
    } | ConvertTo-Json -Compress
    $resVerify = Invoke-Http -Client $httpClient -Method "POST" -Url "$baseUrl/api/v1/client/email/verify" -JsonBody $verifyPayload
    $verifyOk = $false
    if ($resVerify.StatusCode -eq 200) {
        try {
            $vj = $resVerify.Body | ConvertFrom-Json
            $verifyOk = ($vj.ok -eq $true -and $vj.email_verified -eq $true)
        } catch { $verifyOk = $false }
    }
    Assert-Check -Group "4-Life" -Name "POST /api/v1/client/email/verify" -Condition $verifyOk -Detail ("HTTP {0}" -f $resVerify.StatusCode)

    $resLogout = Invoke-Http -Client $httpClient -Method "POST" -Url "$baseUrl/api/v1/client/logout" -Headers $clientHeaders
    $logoutOk = $false
    if ($resLogout.StatusCode -eq 200) {
        try {
            $loj = $resLogout.Body | ConvertFrom-Json
            $logoutOk = ($loj.ok -eq $true)
        } catch { $logoutOk = $false }
    }
    Assert-Check -Group "4-Life" -Name "POST /api/v1/client/logout" -Condition $logoutOk -Detail ("HTTP {0}" -f $resLogout.StatusCode)

    # -------------------------------------------------------------------------
    # Group 5: Deployed Client & Launcher PE Check
    # -------------------------------------------------------------------------
    $peTargets = @(
        @{ File = "SynaptixLauncher.exe";         Expected = 0x014C; Label = "SynaptixLauncher.exe (x86 0x014C)" },
        @{ File = "RF_Online.bin";                Expected = 0x014C; Label = "RF_Online.bin (x86 0x014C)" },
        @{ File = "Reforged Faith Online.bin";    Expected = 0x8664; Label = "Reforged Faith Online.bin (x64 0x8664)" }
    )
    foreach ($t in $peTargets) {
        $fullPath = Join-Path $ClientDir $t.File
        $machine = Get-PeMachineHeader -FilePath $fullPath
        $ok = ($null -ne $machine -and $machine -eq $t.Expected)
        $detail = if ($null -eq $machine) { "Missing or invalid PE: $fullPath" } else { "Machine=0x{0:X4}" -f $machine }
        Assert-Check -Group "5-PE" -Name $t.Label -Condition $ok -Detail $detail
    }

} finally {
    if ($null -ne $httpClient) { $httpClient.Dispose() }
    if ($null -ne $httpHandler) { $httpHandler.Dispose() }

    # Clean up only the account this run created (exact ID match, never a prefix:
    # a real player could own an ID that starts with 'e2etest').
    if (Test-Path -LiteralPath $PsqlPath) {
        $sqlCleanup = @"
DELETE FROM account_tokens WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM account_2fa_backup_codes WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM account_billing WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM cash_transactions WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM account_bans WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM account_ban_history WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM account_uilock WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM session_logs WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM push_close_logs WHERE account_serial IN (SELECT serial FROM accounts WHERE account_id = '$testAccountId');
DELETE FROM accounts WHERE account_id = '$testAccountId';
"@
        $prevPw = $env:PGPASSWORD
        try {
            $env:PGPASSWORD = $cfg.db_pass
            $out = $sqlCleanup | & $PsqlPath -h $cfg.db_host -p $cfg.db_port -U $cfg.db_user -d $cfg.db_name -v ON_ERROR_STOP=1 2>&1
            if ($LASTEXITCODE -eq 0) {
                $rem = & $PsqlPath -h $cfg.db_host -p $cfg.db_port -U $cfg.db_user -d $cfg.db_name -t -A -c "SELECT COUNT(*) FROM accounts WHERE account_id = '$testAccountId';" 2>&1
                $dbCleanupStatus = "OK (remaining rows for ${testAccountId}: $($rem.Trim()))"
            } else {
                $dbCleanupStatus = "FAILED (exit=$LASTEXITCODE): $out"
            }
        } catch {
            $dbCleanupStatus = "ERROR: $($_.Exception.Message)"
        } finally {
            $env:PGPASSWORD = $prevPw
        }
    } else {
        $dbCleanupStatus = "SKIPPED (psql.exe not found at $PsqlPath)"
    }
}

Write-Host ""
Write-Host "=== Summary ===" -ForegroundColor Cyan
Write-Host ("Passed  : {0}" -f $script:PassCount) -ForegroundColor Green
Write-Host ("Failed  : {0}" -f $script:FailCount) -ForegroundColor $(if ($script:FailCount -eq 0) { "Green" } else { "Red" })
Write-Host ("Cleanup : {0}" -f $dbCleanupStatus) -ForegroundColor Gray
Write-Host ""

if ($script:FailCount -gt 0) {
    exit 1
}
exit 0
