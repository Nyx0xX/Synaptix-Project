# Unified UI, Batched Nameplates, Char Create/Select & Audio Engine (GM-6)

## 1. Wire Protocol (`src/net/`)
Verified against `RF_Online_415.bin.c` (`sub_55B430`, `sub_5A3920`..`sub_5A6100`):
- **Character Create / Delete (`kTypeSystem = 1`)**:
  - `[1, 10]` `AddCharRequestZone` (`28 B`), `[1, 11]` `AddCharResultZone` (`2 B`), `[1, 12]` `DelCharRequestZone` (`1 B`), `[1, 13]` `DelCharResultZone` (`2 B`).
- **Multi-Channel Chat (`kTypeChat = 2`)**:
  - `ChatChannel`: `Normal` (`[2, 2]`), `Party` (`[2, 2]/[2, 3]` server-mapped), `Guild` (`[2, 4]`), `Whisper` (`[2, 5]` `EncodeChatWhisperRequest` `18 + len B`), `Race` (`[2, 8]`), `Trade` (`[2, 13]`), `Map` (`[2, 11]`), `GmNotice` (`[2, 105]` / S2C `[2, 14]` `DecodeChatGmNoticeInform`).

## 2. Audio Engine (`src/audio/AudioEngine.{h,cpp}`)
- **Sample Cache (`AUD-01`)**: `RegisterWave` / `RegisterBgm` + 128-slot LRU cache (`kMaxSampleCacheEntries = 128`).
- **BGM State & Cross-Fade (`AUD-02`)**: Lobby `Snd/BGM/Title.mp3`, zone/town BGM switching, and native battle cross-fade (`0.1s` into `Battle.mp3`, `18.0s` hold, `4.0s` back to field).
- **3D Spatial Voice Pool (`AUD-03`)**: Distance attenuation (`1.0` at `<= 75`, linear to `0.0` at `>= 300`), `0.2s` duplicate suppression, and hard `kMaxConcurrentVoices = 10` cap.
- **UI Feedback & Headless Resilience (`AUD-04`, `AUD-05`)**: `UiSoundId` (`273002..273017`), master/music/SFX volume & mute, and safe headless operation when no audio device is present.

## 3. Single-Pass Batched UI & Nameplate Renderer (`src/render/UiQuadRenderer.{h,cpp}`, `src/ui/UiSystem.{h,cpp}`)
- **Instanced UI Pass**: `UiQuadInstance` (`64 B`) uploaded to a dynamic `StructuredBuffer` (`kMaxUiQuadInstances = 16384`) with an embedded `128x64` bitmap font atlas (`ID3D11Texture2D`), drawn in **1 `DrawIndexedInstanced` draw call/frame** at native resolution (`RND-09`, `RND-10`, `UI-07`).
- **Unified Screens & Hotkeys (`UI-00`..`UI-08`, `UI-14`)**: `Splash`, `Login`, `ServerSelect`, `CharSelect`, `CharCreate` (`CharCreateForm::PackBaseShape`), `InGameHud` (HP/FP/SP/DP bars, castbar, minimap, 10-slot hotbar `F1..F10`, multi-channel chat, GM notice banner, settings, and 500-bot nameplates in `0.076 ms` CPU).
