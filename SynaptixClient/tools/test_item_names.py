"""Item names must be found by server table and row, with nothing shifted."""

from __future__ import annotations

import json
import os
import struct
import tempfile
import unittest
from pathlib import Path

import build_item_names as names

# ITEM_NAMES_FILE points the tests at a file built into a staging folder.
SHIPPED = Path(os.environ.get("ITEM_NAMES_FILE", names.DEFAULT_OUT))


def table(rows, stride: int) -> bytes:
    body = b""
    for number, code, text in rows:
        record = struct.pack("<I64s", number, code) + text
        body += record.ljust(stride, b"\0")
    return struct.pack("<III", len(rows), 0, stride) + body


class ShippedFileTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.doc = json.loads(SHIPPED.read_text(encoding="utf-8"))
        cls.tables = cls.doc["tables"]

    def test_every_server_item_has_one_name(self):
        self.assertEqual(self.doc["version"], 1)
        self.assertEqual(sorted(self.tables, key=int), [str(i) for i in range(37)])
        self.assertEqual(sum(map(len, self.tables.values())), 72846)
        self.assertEqual([t for t, rows in self.tables.items() if "" in rows], [])

    def test_known_rows(self):
        self.assertEqual(self.tables["13"][0], "Bless HP Potion 100")
        self.assertEqual(self.tables["17"][23], "Event Gold Box")
        self.assertEqual(len(self.tables["22"]), 277)
        self.assertTrue(self.tables["22"][276])
        self.assertEqual(len(self.tables["23"]), 61)
        self.assertTrue(self.tables["23"][60])
        self.assertNotIn("\ufffd", SHIPPED.read_text(encoding="utf-8"))

    def test_translation_rows_take_the_client_name_where_there_is_one(self):
        rows = [name for table_rows in self.tables.values() for name in table_rows]
        self.assertEqual(sum(map(names.is_placeholder, rows)), 1381 - 92)
        self.assertEqual(self.tables["7"][34], "Bellato Mantle35")

    @unittest.skipUnless(names.DEFAULT_SCRIPT_DIR.is_dir() and names.DEFAULT_CLIENT_ROOT.is_dir(),
                         "server or client tables not present")
    def test_file_matches_the_source_tables(self):
        self.assertEqual(names.build(names.DEFAULT_SCRIPT_DIR, names.DEFAULT_CLIENT_ROOT), self.doc)


class BuilderTests(unittest.TestCase):
    def test_only_a_translation_row_with_a_real_client_name_changes(self):
        server = ["Translation", "translation", "Translation", "Translation", "Sword"]
        client = ["Cloak", "Translation", "??? Ring", "", "Blade"]
        self.assertEqual(names.fill_placeholders(server, client),
                         ["Cloak", "translation", "Translation", "Translation", "Sword"])
        self.assertEqual(names.fill_placeholders(server, client[:4]), server)

    def read(self, data_rows, string_rows):
        with tempfile.TemporaryDirectory() as folder:
            data, strings = Path(folder, "a.dat"), Path(folder, "a_str.dat")
            data.write_bytes(table(data_rows, 68))
            strings.write_bytes(table(string_rows, 132))
            return names.read_table(data, strings, 68)

    def test_a_row_without_a_name_keeps_its_place(self):
        self.assertEqual(self.read([(0, b"a", b""), (1, b"b", b""), (2, b"c", b"")],
                                   [(0, b"a", b"One"), (1, b"b", b""), (2, b"c", b"Three")]),
                         ["One", "", "Three"])

    def test_shifted_or_mismatched_rows_stop_the_build(self):
        rows = [(0, b"a", b""), (1, b"b", b"")]
        for data_rows, string_rows in (
            (rows, [(0, b"a", b"One")]),
            (rows, [(0, b"a", b"One"), (1, b"x", b"Two")]),
            ([(0, b"a", b""), (2, b"b", b"")], rows),
        ):
            with self.subTest(data=data_rows, strings=string_rows), self.assertRaises(ValueError):
                self.read(data_rows, string_rows)


if __name__ == "__main__":
    unittest.main()
