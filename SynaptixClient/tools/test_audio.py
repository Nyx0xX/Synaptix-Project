"""Focused audio checks. Run: python -B tools/test_audio.py (no Godot)."""
import base64
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import tempfile
import unittest
import wave

DROP = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(DROP / "tools"))
from convert_rf_assets import DEFAULT_CLIENT_ROOT as CLIENT
from rf_asset_pipeline.audio import export_audio, _wav, _mp3

MANIFEST = DROP / ("audio_manifest.json" if DROP.name == "_astra_perfect_pipeline_drop"
                   else "godot/assets/generated/audio_manifest.json")


def chunk(name, body):
    return name + struct.pack("<I", len(body)) + body + b"\0" * (len(body) % 2)


def riff(payload, bits=8, tag=1):
    align = bits // 8
    fmt = struct.pack("<HHIIHH", tag, 1, 8000, 8000 * align, align, bits)
    body = (b"WAVE" + chunk(b"JUNK", b"xyz") + chunk(b"fmt ", fmt)
            + chunk(b"data", payload) + chunk(b"LIST", b"other"))
    return b"RIFF" + struct.pack("<I", len(body)) + body


class AudioFixtures(unittest.TestCase):
    def test_pcm_silence_odd_padding_and_metadata(self):
        self.assertTrue(_wav(riff(b"\x80" * 3))["silent"])
        self.assertFalse(_wav(riff(b"\x80\x80\0"))["silent"])
        silent = _wav(riff(b"\0" * 6, 16))
        self.assertTrue(silent["silent"])
        self.assertEqual(silent["frames"], 3)
        self.assertEqual(silent["data_sha256"], hashlib.sha256(bytes(6)).hexdigest())
        self.assertEqual(_wav(riff(b"data", 32, 3))["status"], "unsupported")
        for bad in (riff(b"\0", 16), riff(b""), riff(b"abc")[:-1], b"not audio"):
            with self.assertRaises(ValueError):
                _wav(bad)

    def test_mp3_bounds_not_just_id3(self):
        tag = b"ID3\x03\0\0\0\0\0\x02xx"
        frame = b"\xff\xfb\x90\x04" + bytes(413)
        meta = _mp3(tag + frame * 2 + b"TAG" + bytes(125))
        self.assertEqual((meta["first_frame"], meta["mpeg_frames"], meta["sample_rate"]), (12, 2, 44100))
        for bad in (tag, frame[:-1], frame + b"garbage", b"ID3", b"\xff\xfb\xfc\0"):
            with self.assertRaises(ValueError):
                _mp3(bad)

    def test_export_preserves_rows_and_rejects_unsafe_paths(self):
        with tempfile.TemporaryDirectory(prefix="audio_test_") as work:
            root = Path(work) / "Client"
            snd = root / "Snd"
            out = Path(work) / "out"
            (snd / "BGM").mkdir(parents=True)
            (snd / "Black.WAV").write_bytes(riff(b"\x80"))
            (snd / "bad.wav").write_bytes(b"RIFF")
            # Same name as a real decoded asset, different bytes: no evidence reuse.
            (snd / "BGM" / "Title.mp3").write_bytes(b"\xff\xfb\x90\x04" + bytes(413))
            raw = (b"[WaveList]\r\n0x10 .\\snd\\black.wav 1 ;\xc0\xcc\r\n16 .\\Snd\\lost.wav\r\n"
                   b"17 ..\\Snd\\Black.WAV\n18 .\\Snd\\bad.wav\n19.\\Snd\\black.wav\n")
            (snd / "WaveList.spt").write_bytes(raw)
            result = export_audio(root, out)
            table = result["tables"]["wavelist.spt"]
            self.assertEqual(base64.b64decode(table["raw_base64"]), raw)
            self.assertEqual(table["duplicate_ids"], {"16": 2})
            self.assertEqual([r["resolution"] for r in table["rows"]],
                             ["casefold", "missing", "invalid_path", "exact", "malformed"])
            self.assertTrue(table["rows"][0]["silent"])
            self.assertEqual(table["rows"][0]["loop"], 1)
            self.assertEqual(table["rows"][3]["status"], "unsupported")
            self.assertIsNone(result["decode_evidence"])
            self.assertEqual(result["summary"]["silence_unknown"], 2)
            self.assertEqual([x.name for x in out.iterdir()], ["audio_manifest.json"])
            first = (out / "audio_manifest.json").read_bytes()
            export_audio(root, out)
            self.assertEqual((out / "audio_manifest.json").read_bytes(), first)
            with self.assertRaises(ValueError):
                export_audio(root, snd / "nested")


@unittest.skipUnless((CLIENT / "Snd").is_dir() and MANIFEST.is_file(),
                     "shipped 415 Client and evidence manifest required")
class StockAudio(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.manifest = json.loads(MANIFEST.read_bytes())
        cls.assets = {a["path"]: a for a in cls.manifest["assets"]}

    def test_all_shipped_hashes_and_pcm_frames(self):
        seen = set()
        silent = set()
        for p in (CLIENT / "Snd").rglob("*"):
            if p.suffix.lower() not in (".wav", ".mp3"):
                continue
            key = p.relative_to(CLIENT).as_posix()
            seen.add(key)
            row = self.assets[key]
            self.assertEqual(p.stat().st_size, row["bytes"], key)
            with p.open("rb") as stream:
                digest = hashlib.sha256()
                while block := stream.read(262144):
                    digest.update(block)
            self.assertEqual(digest.hexdigest(), row["sha256"], key)
            if p.suffix.lower() != ".wav":
                continue
            with wave.open(str(p), "rb") as reader:
                self.assertEqual((reader.getnchannels(), reader.getframerate(), reader.getnframes()),
                                 (row["channels"], row["sample_rate"], row["frames"]), key)
                zero = b"\x80" if reader.getsampwidth() == 1 else b"\0"
                if all(block == zero * len(block) for block in iter(lambda: reader.readframes(32768), b"")):
                    silent.add(key)
        self.assertEqual(seen, self.assets.keys())
        self.assertEqual(len(seen), 2514)
        self.assertEqual(len(silent), 5)
        self.assertEqual(silent, {k for k, a in self.assets.items() if a["silent"]})

    def test_original_tables_and_map_sections(self):
        tables = self.manifest["tables"]
        for source in [*tables.values(), *self.manifest["map_ext"]]:
            self.assertEqual(base64.b64decode(source["raw_base64"]), (CLIENT / source["path"]).read_bytes())
        self.assertEqual([r["id"] for r in tables["bgmlist.spt"]["rows"]], list(range(1, 10)))
        arena = next(e for e in self.manifest["map_ext"] if e["path"] == "Map/Etherfall/EtherfallEXT.spt")
        self.assertEqual(arena["helpers"][0]["bgm_rows"], [18])
        self.assertEqual(arena["helpers"][0]["node_tm"][3], [-88, 0, -1653, 1])
        for record in self.manifest["map_ebp"]:
            data = (CLIENT / record["path"]).read_bytes()
            # Check against the STORED offsets, not the sequential export calculation.
            for section, field in [(28, "names_base64"), (29, "placements_base64")]:
                start, size = struct.unpack_from("<II", data, 4 + 8 * section)
                self.assertEqual(data[start:start + size], base64.b64decode(record[field]), record["path"])
            self.assertEqual(record["invalid_indices"], 0)

    def test_director_literal_paths_and_table_bindings(self):
        text = (DROP / "godot/scripts/audio/audio_director.gd").read_text(encoding="utf8")
        paths = re.findall(r"\x22([^\x22\n]+\.(?:mp3|wav))\x22", text)
        for name in paths:
            self.assertIn("Snd/" + name, self.assets)
        self.assertIn("\"Etherfall\": \"BGM/Etherfall_00.mp3\"", text)
        self.assertNotIn("\"Elan\": \"BGM/Etherfall_00.mp3\"", text)
        for event, name in [(273002, "Interface/Button_00.wav"), (277110, "Interface/Trackthing_00.wav")]:
            line = next(x for x in (CLIENT / "Snd/waveList.spt").read_bytes().splitlines()
                        if x.split()[:1] == [str(event).encode()])
            self.assertEqual(line.split()[1].replace(b"\\", b"/"), ("./Snd/" + name).encode())
            self.assertIn(name, paths)


if __name__ == "__main__":
    unittest.main(verbosity=2)
