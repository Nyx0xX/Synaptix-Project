# R-AUDIO-01 — Sound lists, audio system, movies (research notes)

> **Status: RESEARCH NOTES, 2026-11-22 (Track 01, GM-0).** Input for `GM-2` (list loaders) and `GM-6`
> (playback). Reported by read-only review of the 2.15 engine source and the 4.15 import table; the 4.15
> sound-init and list-loader bodies are **not** in the decompile.
> **[M]** = measured by the lead on the real file.

## 1. API
The 4.15 client uses **Miles Sound System** (`mss32.dll`; import block at `RF_Online_415.bin.asm`
lines 2854925–2855030): 2D samples, 3D samples with a 3D provider and listener, streams, ADPCM/ASI (MP3)
decoding. No DirectSound or DirectShow static imports. The rebuild cannot ship Miles; the audio backend
is a `MODERNIZE` item (WASAPI/XAudio2-class mixer with its own decoders).

2.15 init (`E\R3Engine\R3Engine\2ndclass\r3sound.cpp:68-131`): 44100 Hz, 16-bit, stereo; 144 mixer
channels; sample cache of 128; **at most 10 simultaneously playing samples** — further sounds are dropped.

## 2. `Snd\waveList.spt` — text
**[M]** 513,339 bytes, 12,507 lines, CP949, header line `[WaveList]` after `;` comment lines.
Format (`LoadWaveList`, `r3sound.cpp:400-471`): a **token stream**, not line-based. After `[WaveList]`:
`<id> <relative path> [loop]`. The id is decimal or `0x` hex; the path is lower-cased, at most 58
characters; an optional third token `loop` sets the loop flag. Tokens that are neither decimal nor hex are
skipped (this is how comments and separators disappear); malformed lines produce bogus entries exactly as
in the original. Lookup returns the **first** entry with a given id. There are no volume, priority or 3D
fields — the legacy `WaveTable` column model (`id file vol loop`) is wrong.
Id ranges seen: force skills 100+, weapons 8000s, monsters 12000–14212, attacks 260000+, UI 273000–273017,
plus hex ids `0x6F00000F`, `0xF0000000 + n`.

## 3. `Snd\BGMList.spt` — text
CP949, header `[BGMList]`, rows `id <path> ;comment`, 8 entries (Elan zones). How 4.15 maps a zone to a row
is not in the decompile. 2.15 used a hard-coded per-map table of field / battle / town tracks
(`effectutil.cpp:558-578`): town when the avatar is inside a `-music` box of `<Map>EXT.spt`, battle on
combat, back to field after 18 s, cross-fade 0.1 s into battle and 4.0 s out.
Login screen: `.\Snd\BGM\Title.mp3` (`.c:304413`).

Settings (`R3Engine.ini`, 2.15 `core.cpp:70-174`): `[Path] SoundPath` (default `.\Snd\`), `[Sound] Sound`,
`Music`, `MusicVol`, `SoundVol`.

## 4. Resolution and loading
Samples load lazily on first play through a 128-slot cache; paths in the list are used verbatim relative to
the working directory; missing files are skipped with a warning. `.sfk` files are editor peak caches — ignore.

## 5. 3D
2.15 software attenuation: full volume within 75 units of the **camera**, linear to zero at 300; identical
ids within 0.2 s are dropped. Map sound entities (`.ebp` sections, see `R-ASSET-01` §7) carry their own
`scale` (full-volume radius) and `attn` (cut-off), sphere or box, loop or timed event. 4.15 has true 3D
calls; their distance constants are not readable from the decompile.

## 6. Who triggers sounds (2.15 reference)
UI (`SND_ID_*` 273000–273017) · item boards · weapon swings (`260000 + meshId*50 + rand`) · impacts by
material (`material*72 + damageIndex*4 + base`) · skills/force (roots 100 / 70000) · monster voices and
steps (95000, `276000 + material*3`) · map ambience (BSP/EBP sound entities) · BGM zones.

## 7. Movies
Title movies come from `DataTable\<locale>\CcrLogo.dat` (INI `[PlayAvi]`: `Logo`, `PlayedNum`, `Play%d`;
defaults `./Snd/Bgm/ccrinc.avi`, `./Snd/Bgm/Prologue.avi`, `.c:315264-315398`). Played through COM objects
created by CLSID (DirectShow-style, volume in hundredths of dB). Files present: `.avi` and `.wmv` under
`Snd\BGM\`.

## 8. Open questions
1. The 4.15 list-loader and init bodies (only in the disassembly).
2. 4.15 voice cap and 3D distance constants.
3. Zone -> BGM row mapping in 4.15.
4. The material -> sound index table for footsteps and impacts.
