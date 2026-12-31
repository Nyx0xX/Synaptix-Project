# Turns a recorded scene (Ctrl+Shift+R in the game) into a clean MP4 without interface.
# Uses Godot Movie Maker, then the video converter that is built into Windows.
param(
    [string]$Scene = 'latest',                                       # file name in scene_tapes, a full path, or 'latest'
    [ValidateSet('1080p', '1440p', '4K')][string]$Size = '1080p',
    [ValidateSet('low', 'medium', 'high', 'ultra', 'extreme', '')][string]$Quality = 'extreme',
    [ValidateSet(30, 60)][int]$Fps = 60,
    [double]$Speed = 1.0,                                            # 0.5 = slow motion
    [ValidateSet('recorded', 'orbit')][string]$Camera = 'recorded',
    [string]$Orbit = '9,2.5,20',                                     # distance, height, degrees per second
    [string]$Out = 'D:\Apps\SynaptixVideos',
    [string]$Project = '',
    [string]$Godot = 'D:\Apps\Godot\Godot_v4.8-stable_win64_console.exe',
    [switch]$KeepAvi
)
$ErrorActionPreference = 'Stop'
if (-not $Project) { $Project = Join-Path (Split-Path -Parent $PSScriptRoot) 'godot' }
if (-not (Test-Path (Join-Path $Project 'project.godot'))) { throw "No Godot project at $Project" }
if (Get-Process -Name 'Godot*' -ErrorAction SilentlyContinue) { Write-Host 'Another Godot is open. This works, but it is much slower. Closing the game first is better.' }

$name = (Select-String -Path (Join-Path $Project 'project.godot') -Pattern '^config/name="(.+)"').Matches[0].Groups[1].Value
$tapes = Join-Path $env:APPDATA "Godot\app_userdata\$name\scene_tapes"
if ($Scene -eq 'latest') {
    $f = Get-ChildItem $tapes -Filter *.rftape -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1
    if ($null -eq $f) { throw "No recorded scene in $tapes. Press Ctrl+Shift+R in the game first." }
    $Scene = $f.FullName
} elseif (-not (Test-Path $Scene)) { $Scene = Join-Path $tapes $Scene }
if (-not (Test-Path $Scene)) { throw "Scene not found: $Scene" }

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$base = Join-Path $Out ("{0}_{1}_{2}" -f [IO.Path]::GetFileNameWithoutExtension($Scene), $Size, (Get-Date -Format 'HHmmss'))
$avi = "$base.avi"; $mark = "$base.mark"; $log = "$base.log"; $mp4 = "$base.mp4"
$wh = @{ '1080p' = '1920x1080'; '1440p' = '2560x1440'; '4K' = '3840x2160' }[$Size]

# The size and sharpness of a movie come from project.godot, so a small project of its own holds those values.
# Everything else in it is a link to the client. The client itself is only read. Do not delete this folder's links with their contents.
$client = Split-Path -Parent $Project
$work = Join-Path $Out '_render_project'
$rg = Join-Path $work 'SynaptixClient\godot'
New-Item -ItemType Directory -Force -Path (Join-Path $rg '.godot') | Out-Null
function Add-Link([string]$Path, [string]$Target) {
    if ((Test-Path -LiteralPath $Target) -and -not (Test-Path -LiteralPath $Path)) { New-Item -ItemType Junction -Path $Path -Target $Target | Out-Null }
}
foreach ($d in 'assets', 'scenes', 'scripts', 'shaders', '.godot\imported') { Add-Link (Join-Path $rg $d) (Join-Path $Project $d) }
foreach ($d in 'gdext', 'docs', 'tools') { Add-Link (Join-Path $work "SynaptixClient\$d") (Join-Path $client $d) }
Add-Link (Join-Path $work 'RFO_AoP_415') (Join-Path (Split-Path -Parent $client) 'RFO_AoP_415')
Get-ChildItem -LiteralPath $Project -File | Where-Object { $_.Name -ne 'project.godot' } | Copy-Item -Destination $rg -Force
Get-ChildItem -LiteralPath (Join-Path $Project '.godot') -File -Force | Copy-Item -Destination (Join-Path $rg '.godot') -Force
$parts = $wh -split 'x'
$cfg = [IO.File]::ReadAllText((Join-Path $Project 'project.godot'))
$cfg = $cfg -replace 'window/size/viewport_width=\d+', "window/size/viewport_width=$($parts[0])" -replace 'window/size/viewport_height=\d+', "window/size/viewport_height=$($parts[1])" -replace 'window/size/mode=\d+', 'window/size/mode=0'
$cfg += "`n[editor]`n`nmovie_writer/video_quality=0.95`nmovie_writer/mjpeg_quality=0.95`n"
[IO.File]::WriteAllText((Join-Path $rg 'project.godot'), $cfg)

$inv = [Globalization.CultureInfo]::InvariantCulture

$list = @('--windowed', '--resolution', $wh, '--fixed-fps', "$Fps", '--write-movie', $avi, '--path', $rg, '--',
    "--replay-scene=$Scene", "--replay-mark=$mark", "--replay-speed=$($Speed.ToString($inv))", "--replay-camera=$Camera", "--replay-orbit=$Orbit")
if ($Quality) { $list += "--gfx-preset=$Quality" }
$quoted = ($list | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
Write-Host "Drawing the scene. This takes longer than the scene itself."
$p = Start-Process -FilePath $Godot -ArgumentList $quoted -NoNewWindow -PassThru -Wait -RedirectStandardOutput $log -RedirectStandardError "$base.err.log"
if ($p.ExitCode -ne 0 -or -not (Select-String -Path $log -Pattern '^SCENE_END' -Quiet)) { throw "Drawing did not finish. See $log" }

$start = [int](Get-Content $mark) / $Fps
[void][Windows.Media.Transcoding.MediaTranscoder, Windows.Media.Transcoding, ContentType = WindowsRuntime]
[void][Windows.Media.MediaProperties.MediaEncodingProfile, Windows.Media.MediaProperties, ContentType = WindowsRuntime]
[void][Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]
[void][Windows.Storage.StorageFolder, Windows.Storage, ContentType = WindowsRuntime]
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$ext = [System.WindowsRuntimeSystemExtensions].GetMethods()
$asOp = $ext | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } | Select-Object -First 1
$asProgress = $ext | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncActionWithProgress`1' } | Select-Object -First 1
function Wait-Op($op, [Type]$type) { $t = $asOp.MakeGenericMethod($type).Invoke($null, @($op)); $t.Wait(); $t.Result }

$src = Wait-Op ([Windows.Storage.StorageFile]::GetFileFromPathAsync($avi)) ([Windows.Storage.StorageFile])
$dir = Wait-Op ([Windows.Storage.StorageFolder]::GetFolderFromPathAsync($Out)) ([Windows.Storage.StorageFolder])
$dst = Wait-Op ($dir.CreateFileAsync([IO.Path]::GetFileName($mp4), [Windows.Storage.CreationCollisionOption]::ReplaceExisting)) ([Windows.Storage.StorageFile])
$profile1 = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp4([Windows.Media.MediaProperties.VideoEncodingQuality]::HD1080p)
$profile1.Video.Width = [uint32]$parts[0]; $profile1.Video.Height = [uint32]$parts[1]
$profile1.Video.FrameRate.Numerator = [uint32]$Fps; $profile1.Video.FrameRate.Denominator = [uint32]1
$profile1.Video.Bitrate = [uint32](@{ '1080p' = 30000000; '1440p' = 50000000; '4K' = 90000000 }[$Size] * $(if ($Fps -eq 30) { 0.6 } else { 1.0 }))
$tr = New-Object Windows.Media.Transcoding.MediaTranscoder
$tr.TrimStartTime = [TimeSpan]::FromSeconds($start)
$ready = Wait-Op ($tr.PrepareFileTranscodeAsync($src, $dst, $profile1)) ([Windows.Media.Transcoding.PrepareTranscodeResult])
if (-not $ready.CanTranscode) { throw "Windows could not convert the video ($($ready.FailureReason)). The raw video is $avi" }
Write-Host 'Converting to MP4.'
$asProgress.MakeGenericMethod([double]).Invoke($null, @($ready.TranscodeAsync())).Wait()
if ((Get-Item $mp4).Length -lt 10000) { throw "The MP4 is empty. The raw video is $avi" }
if (-not $KeepAvi) { Remove-Item $avi }
Remove-Item $mark, $log, "$base.err.log" -ErrorAction SilentlyContinue
Write-Host "Ready: $mp4"
