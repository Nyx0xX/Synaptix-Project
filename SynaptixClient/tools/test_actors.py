"""Focused actor lookup, rejection and single real NPC export checks."""
from pathlib import Path
import json
import struct
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from convert_rf_assets import DEFAULT_CLIENT_ROOT
from rf_asset_pipeline import RfsDirectoryResolver, actors
from rf_asset_pipeline.gltf_writer import unpack_glb


DROP = Path(__file__).resolve().parents[1]
RAW = DEFAULT_CLIENT_ROOT


def pack(path, *members):
    table = bytearray(struct.pack("<I", len(members)))
    payload = bytearray()
    for name, data in members:
        table.extend(struct.pack("<56sII", name, 4 + 64 * len(members) + len(payload), len(data)))
        payload.extend(data)
    path.write_bytes(table + payload)


class Actors(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory(prefix="actors_test_")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def test_selected_order_and_loose_fallback(self):
        (self.root / "RFSInfo.dat").write_text("; skip\nsecond\nFIRST.RFS\nsecond\n")
        pack(self.root / "First.rfs", (b"hero.MSH", b"first"))
        pack(self.root / "second.rfs", (b"HERO.msh\x03", b"chosen"), (b"hero.MSH", b"shadow"))
        pack(self.root / "unused.rfs", (b"other.msh", b"unused"))
        (self.root / "hero.msh").write_bytes(b"loose")
        (self.root / "other.msh").write_bytes(b"not packed")
        original = RfsDirectoryResolver(self.root)
        index = actors.Directory(self.root).index
        for key, expected in (("hero.msh", b"chosen"), ("other.msh", b"not packed")):
            self.assertEqual(original.resolve_bytes(key), expected)
            self.assertEqual(index[key].read(), expected)

    def test_data_gap_and_texture_alias(self):
        pack(self.root / "DATA0.RFS", (b"face.RFT", b"x" * 128))
        pack(self.root / "DATA2.RFS", (b"face.dds", b"y" * 128))
        source = actors.Directory(self.root).texture(r"D:\mesh\Face.DDS")
        self.assertEqual(source.name, "face.RFT")
        self.assertEqual(source.read(2), b"xx")

    def test_malformed_archives_rejected(self):
        path = self.root / "broken.RFS"
        for data in (b"", struct.pack("<I", 1), struct.pack("<I56sII", 1, b"x", 0, 1),
                     struct.pack("<I56sII", 1, b"x", 68, 1)):
            path.write_bytes(data)
            with self.assertRaises(ValueError):
                list(actors.entries(path))

    def test_output_guard_precedes_input_scan(self):
        with self.assertRaises(PermissionError):
            actors.export_npcs(self.root, self.root / "out")
        self.assertFalse((self.root / "out").exists())

    def test_malformed_or_missing_bundles_not_dispatched(self):
        npc = self.root / "input/Character/Npc"
        for d in ("Bone", "Ani", "Mesh", "Tex"):
            (npc / d).mkdir(parents=True)
        pack(npc / "Mesh/DATA0.RFS", (b"../bad.msh", b"?"), (b"orphan.msh", b"?"))
        out = self.root / "out"
        with self.assertRaisesRegex(ValueError, "No exportable"):
            actors.export_npcs(self.root / "input", out)
        self.assertEqual(json.loads((out / "npcs/coverage.json").read_text())["skipped"],
                         {"../bad": "Unsupported NPC stem", "orphan": "No same-stem BN"})
        self.assertFalse((out / "manifest.json").exists())

    def test_exact_ani_stem_and_bind_gate(self):
        # One 140-byte header followed by four zero key counts.
        track = struct.pack("<H100sHH36x4H", 1, b"root", 0, 160, 0, 0, 0, 0)
        pack(self.root / "DATA0.RFS", (b"shop_001_peacestand_01_00.ani", track))
        directory = actors.Directory(self.root)
        with self.assertRaisesRegex(ValueError, "No matching ANI"):
            actors._clips("shop", directory, {"root"})
        with self.assertRaisesRegex(ValueError, "Unbound ANI"):
            actors._clips("shop_001", directory, {"root"})

    @unittest.skipUnless((RAW / "Character/Npc").is_dir(), "RF 4.15 client not present")
    def test_installed_slice(self):
        # Scope the mesh list, not the parsing, texture translation, writer or manifest.
        original = actors.Directory
        def subset(folder):
            directory = original(folder)
            if folder.name == "Mesh":
                key = "accgsd_guildstore_000.msh"
                directory.index = {key: directory.index[key]}
            return directory

        with patch.object(actors, "Directory", subset):
            row, = actors.export_npcs(RAW, self.root)
        self.assertEqual(row["stats"]["vertices"], 7494)
        self.assertEqual(row["stats"]["animations"], 3)
        self.assertEqual(row["sources"]["bbx"]["size"], 280)
        self.assertEqual(row["sources"]["mesh"]["file"].upper(), "NPCGRS.RFS")
        path = self.root / row["glb_file"]
        doc, _ = unpack_glb(path.read_bytes())
        self.assertEqual(len(doc["skins"][0]["joints"]), 44)
        self.assertEqual({clip["name"] for clip in doc["animations"]},
                         {"Idle", "peaceidle_02_00", "peaceidle_02_01"})
        self.assertTrue(doc["images"])
        self.assertTrue(all((path.parent / img["uri"]).is_file() for img in doc["images"]))
        manifest = json.loads((self.root / "manifest.json").read_text(encoding="utf8"))
        self.assertEqual(manifest["assets"][0]["glb_sha256"], row["glb_sha256"])


if __name__ == "__main__":
    unittest.main()
