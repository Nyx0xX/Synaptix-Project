"""No converter command may write resources.glb or resources_environment.json."""

from __future__ import annotations

import hashlib
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import convert_rf_assets as cra
import test_geometry
from rf_asset_pipeline import gltf_writer
from rf_asset_pipeline.native_portals import export_native_portals_all


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


class ProtectedFileTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.client = self.root / "client"
        for name in ("resources", "Other"):
            (self.client / "Map" / name).mkdir(parents=True)
            (self.client / "Map" / name / f"{name}.bsp").write_bytes(b"not a bsp")
        self.out = self.root / "out"
        maps = self.out / "maps"
        maps.mkdir(parents=True)
        self.glb = maps / "resources.glb"
        self.env = maps / "resources_environment.json"
        self.glb.write_bytes(b"remastered mesh")
        self.env.write_text('{"spawn_hint_godot": [1, 2, 3]}', encoding="utf-8")
        (maps / "Other_environment.json").write_text("{}", encoding="utf-8")
        self.before = (digest(self.glb), digest(self.env))

    def assert_untouched(self):
        self.assertEqual((digest(self.glb), digest(self.env)), self.before)

    def run_cli(self, *flags: str) -> list[str]:
        """Runs the command line with map conversion replaced by one that would overwrite."""
        converted: list[str] = []
        real = cra.convert_single_map

        def fake(client_root, out_dir, name):
            if name.casefold() == "resources":
                return real(client_root, out_dir, name)
            converted.append(name)

        with mock.patch.object(cra, "convert_single_map", fake):
            cra.main(["--client-root", str(self.client), "--out-dir", str(self.out), *flags])
        return converted

    def test_named_map_is_refused_in_any_spelling(self):
        for name in ("resources", "Resources", "RESOURCES."):
            with self.subTest(name=name), self.assertRaises(PermissionError):
                cra.convert_single_map(self.client, self.out, name)
        self.assert_untouched()

    def test_batches_skip_the_map_and_convert_the_others(self):
        self.assertEqual(self.run_cli("--convert-all-maps"), ["Other"])
        for flag, table in (("--convert-m7-maps", "M7_MAPS"), ("--convert-core-maps", "CORE_MAPS"),
                            ("--convert-war-maps", "WAR_MAPS")):
            with self.subTest(flag=flag), mock.patch.object(cra, table, ("resources", "Other")):
                self.assertEqual(self.run_cli(flag), ["Other"])
        self.assert_untouched()

    def test_portal_only_mode_leaves_the_sidecar(self):
        graph = export_native_portals_all(self.client, self.out)
        self.assert_untouched()
        self.assertIn("resources", graph["maps"])
        self.assertIn("portals", (self.out / "maps" / "Other_environment.json").read_text(encoding="utf-8"))

    def test_glb_writers_refuse_the_protected_name(self):
        square = [(0.0, 0.0, 0.0), (10.0, 0.0, 0.0), (10.0, 10.0, 0.0), (0.0, 10.0, 0.0)]
        with mock.patch.object(test_geometry.Sink, "name", "Resources.glb", create=True):
            with self.assertRaises(PermissionError):
                test_geometry.render(square, [[0, 1, 2, 3]])
        test_geometry.render(square, [[0, 1, 2, 3]])  # any other name is written
        # The other writers need whole actor or effect files; each final write must be guarded.
        source = Path(gltf_writer.__file__).read_text(encoding="utf-8")
        self.assertEqual(source.count("refuse(out_path)\n    out_path.write_bytes("), source.count("out_path.write_bytes("))


if __name__ == "__main__":
    unittest.main()
