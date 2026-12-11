from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from PIL import Image

from iep.album_tools import (
    categories_from_recognition,
    category_query,
    create_album_folder,
    find_similar_to_asset,
    transfer_file,
)
from iep.db import Database


class AlbumToolTests(unittest.TestCase):
    def test_category_query_combines_search_parameters(self):
        query = category_query("animals", "summer", ".JPG", "4+")
        self.assertEqual(query, "summer tag:category:animals ext:jpg rating:4+")

    def test_categories_are_added_only_from_explicit_local_detections(self):
        result = {
            "tags": ["Документ/лист", "Лица: 2", "Люди: 1", "Возможная табличная сетка"],
            "options": {"documents": True, "faces": True, "people": True, "tables": True},
            "text": "Кассовый чек. Итого 1250 руб.",
        }
        self.assertEqual(
            categories_from_recognition(result),
            ("documents", "portraits", "people", "tables", "receipts"),
        )
        self.assertNotIn("animals", categories_from_recognition({"tags": [], "options": {}, "text": ""}))

    def test_similar_to_current_uses_phash_distance_and_excludes_reference(self):
        reference = {"id": 1, "name": "reference.jpg", "phash": "0000000000000000"}
        assets = [
            reference,
            {"id": 2, "name": "near.jpg", "phash": "0000000000000001"},
            {"id": 3, "name": "far.jpg", "phash": "0000000000000003"},
        ]
        matches = find_similar_to_asset(reference, assets, threshold=98)
        self.assertEqual([item["id"] for item in matches], [2])
        self.assertGreaterEqual(matches[0]["similarity"], 98)

    def test_copy_move_and_collision_never_overwrite_existing_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source_dir = root / "source"
            target_dir = root / "album"
            source_dir.mkdir()
            target_dir.mkdir()
            source = source_dir / "photo.png"
            Image.new("RGB", (16, 12), (20, 30, 40)).save(source)
            first = transfer_file(source, target_dir, move=False)
            second = transfer_file(source, target_dir, move=False)
            self.assertTrue(source.is_file())
            self.assertTrue(first.is_file())
            self.assertTrue(second.is_file())
            self.assertNotEqual(first, second)
            moved = transfer_file(source, target_dir, move=True)
            self.assertFalse(source.exists())
            self.assertTrue(moved.is_file())
            with self.assertRaises(ValueError):
                transfer_file(moved, target_dir, move=True)

    def test_create_album_folder_validates_names(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            created = create_album_folder(root, "Отпуск 2026")
            self.assertTrue(created.is_dir())
            with self.assertRaises(ValueError):
                create_album_folder(root, "bad/name")
            with self.assertRaises(FileExistsError):
                create_album_folder(root, "Отпуск 2026")

    def test_category_tag_is_searchable_in_existing_library_index(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "catalog.sqlite3")
            image_path = Path(tmp) / "animal.jpg"
            Image.new("RGB", (8, 8)).save(image_path)
            asset_id = db.upsert_asset({
                "path": str(image_path), "root": tmp, "name": image_path.name,
                "extension": ".jpg", "size": image_path.stat().st_size,
                "mtime_ns": image_path.stat().st_mtime_ns, "width": 8, "height": 8,
                "format": "JPEG", "mode": "RGB", "frames": 1, "bit_depth": 8,
                "sha256": "abc", "phash": "0000000000000000", "dhash": "0000000000000000",
                "metadata_json": "{}", "status": "ok", "error": None,
            })
            db.set_annotation(asset_id, tags=["category:animals"])
            found = db.list_assets(20, 0, category_query("animals"), "")
            self.assertEqual([row["id"] for row in found], [asset_id])


class AlbumWorkspaceQtTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from PySide6.QtWidgets import QApplication
        except ImportError:
            raise unittest.SkipTest("PySide6 отсутствует в локальном окружении; Qt UI проверяется в Windows CI.")
        cls.app = QApplication.instance() or QApplication([])

    def test_left_panel_has_album_and_search_tabs(self):
        from iep.native_ui_v04 import MainWindow
        from PySide6.QtWidgets import QSplitter
        window = MainWindow()
        self.assertIsInstance(window.album_splitter, QSplitter)
        self.assertEqual(window.album_tabs.count(), 2)
        self.assertIsNotNone(window.album_tree.model())
        self.assertFalse(window.album_copy_button.isEnabled())
        self.assertFalse(window.album_move_button.isEnabled())
        from PySide6.QtCore import Qt
        from PySide6.QtTest import QTest
        before = window.journal.count()
        QTest.keyClick(window.album_tree, Qt.Key.Key_Down)
        self.app.processEvents()
        self.assertGreater(window.journal.count(), before)
        window._set_language("en")
        self.assertEqual(window.album_tabs.tabText(0), "Albums")
        self.assertEqual(window.album_copy_button.text(), "Copy photo here")
        window._set_language("ru")
        self.assertEqual(window.album_tabs.tabText(0), "Альбомы")
        window.close()


if __name__ == "__main__":
    unittest.main()
