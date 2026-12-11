from __future__ import annotations

import os
import sqlite3
import tempfile
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PIL import Image

from iep.db import Database
from iep.ocr import _normalise_tesseract_data, recognize_image
from iep.scanner import scan_folder


class FakeOutput:
    DICT = "dict"


class FakeTesseract:
    Output = FakeOutput

    @staticmethod
    def get_tesseract_version():
        return "fake-5.0"

    @staticmethod
    def image_to_data(image, lang, config, output_type):
        words = ["one", "two", "three"] if "--psm 6" in config else ["one"]
        n = len(words)
        return {
            "text": words, "conf": ["95"] * n, "left": list(range(n)),
            "top": [2] * n, "width": [20] * n, "height": [10] * n,
            "block_num": [1] * n, "par_num": [1] * n,
            "line_num": [1] * n, "word_num": list(range(1, n + 1)),
        }


class IEP040CoreTests(unittest.TestCase):
    def test_ocr_normalises_word_boxes_and_text(self):
        data = {
            "text": ["Hello", "world", ""], "conf": ["91", "87", "-1"],
            "left": [1, 30, 0], "top": [2, 2, 0], "width": [20, 25, 0],
            "height": [10, 10, 0], "block_num": [1, 1, 0],
            "par_num": [1, 1, 0], "line_num": [1, 1, 0], "word_num": [1, 2, 0],
        }
        text, regions, metrics = _normalise_tesseract_data(data)
        self.assertEqual(text, "Hello world")
        self.assertEqual(len(regions), 2)
        self.assertEqual(metrics["words"], 2)
        self.assertEqual(regions[0]["left"], 1)

    def test_ocr_auto_tune_selects_max_word_count(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "ocr.png"
            Image.new("RGB", (120, 80), "white").save(path)
            result = recognize_image(path, auto_tune=True, tesseract_module=FakeTesseract)
            self.assertEqual(result["metrics"]["words"], 3)
            self.assertEqual(result["best_config"]["psm"], 6)
            self.assertEqual(result["language"], "rus+eng")

    def test_database_migration_preserves_existing_assets_and_creates_backup(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "old.sqlite3"
            conn = sqlite3.connect(path)
            conn.executescript("""
                CREATE TABLE assets (
                    id INTEGER PRIMARY KEY AUTOINCREMENT, path TEXT NOT NULL UNIQUE,
                    root TEXT NOT NULL, name TEXT NOT NULL, extension TEXT NOT NULL,
                    size INTEGER NOT NULL DEFAULT 0, mtime_ns INTEGER NOT NULL DEFAULT 0,
                    width INTEGER, height INTEGER, format TEXT, mode TEXT,
                    frames INTEGER NOT NULL DEFAULT 1, bit_depth INTEGER, sha256 TEXT,
                    phash TEXT, dhash TEXT, metadata_json TEXT NOT NULL DEFAULT '{}',
                    status TEXT NOT NULL DEFAULT 'ok', error TEXT,
                    indexed_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
                    last_seen TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
                );
                INSERT INTO assets(path,root,name,extension,size,status)
                VALUES('/photos/a.png','/photos','a.png','.png',10,'ok');
            """)
            conn.close()
            db = Database(path)
            self.assertEqual(db.counts()["assets"], 1)
            with db.connection() as check:
                version = check.execute("PRAGMA user_version").fetchone()[0]
                tables = {r[0] for r in check.execute("SELECT name FROM sqlite_master WHERE type='table'")}
            self.assertEqual(version, 1)
            self.assertIn("recognition_results", tables)
            self.assertIn("recognition_regions", tables)
            self.assertIn("asset_annotations", tables)
            self.assertTrue(list(Path(tmp).glob("old.sqlite3.pre_0_4_0_*.bak")))

    def test_annotation_round_trip_and_ocr_persistence(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "db.sqlite3")
            asset_id = db.upsert_asset({
                "path": str(Path(tmp) / "a.png"), "root": tmp, "name": "a.png",
                "extension": ".png", "size": 10, "mtime_ns": 20, "width": 4, "height": 4,
                "format": "PNG", "mode": "RGBA", "frames": 1, "bit_depth": 8,
                "sha256": "a" * 64, "phash": "b" * 16, "dhash": "c" * 16,
                "metadata_json": "{}", "status": "ok", "error": None,
            })
            db.set_annotation(asset_id, favorite=True, rating=5, tags=["invoice"], albums=["2026"])
            annotation = db.get_annotation(asset_id)
            self.assertTrue(annotation["favorite"])
            self.assertEqual(annotation["rating"], 5)
            self.assertEqual(annotation["tags"], ["invoice"])
            filtered = db.list_assets(search="fav:1 rating:5 tag:invoice album:2026 ext:png")
            self.assertEqual(len(filtered), 1)
            result_id = db.save_recognition_result(
                asset_id, 20, "Tesseract fake", "rus+eng", {"psm": 6}, "Счёт 123",
                {"words": 2}, [{"text": "Счёт", "confidence": 90, "left": 1, "top": 2,
                                "width": 20, "height": 10, "line_num": 1}],
            )
            saved = db.get_recognition_result(asset_id, 20, "rus+eng")
            self.assertEqual(saved["id"], result_id)
            self.assertEqual(saved["text"], "Счёт 123")
            self.assertEqual(saved["regions"][0]["left"], 1)
            self.assertEqual(len(db.search_ocr("123")), 1)

    def test_root_filter_does_not_match_sibling_prefix(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            root_a = base / "photos"
            root_b = base / "photos_extra"
            root_a.mkdir(); root_b.mkdir()
            Image.new("RGB", (20, 20), "red").save(root_a / "a.png")
            Image.new("RGB", (20, 20), "blue").save(root_b / "b.png")
            db = Database(base / "db.sqlite3")
            scan_folder(db, str(root_a))
            scan_folder(db, str(root_b))
            from iep.scanner import normalize_path
            rows = db.get_all_ok(normalize_path(root_a))
            self.assertEqual([Path(x["path"]).name for x in rows], ["a.png"])


    def test_scanner_relinks_renamed_file_without_creating_duplicate_asset(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "photos"
            root.mkdir()
            first = root / "before.png"
            Image.new("RGB", (30, 30), "purple").save(first)
            db = Database(Path(tmp) / "db.sqlite3")
            scan_folder(db, str(root))
            before = db.get_all_ok()[0]
            first.rename(root / "after.png")
            scan_folder(db, str(root))
            after = db.get_all_ok()
            self.assertEqual(len(after), 1)
            self.assertEqual(after[0]["id"], before["id"])
            self.assertEqual(after[0]["name"], "after.png")

    def test_scanner_keeps_original_catalog_after_new_folder_scan(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            first = base / "first"; second = base / "second"
            first.mkdir(); second.mkdir()
            Image.new("RGB", (24, 24), "red").save(first / "first.png")
            Image.new("RGB", (24, 24), "blue").save(second / "second.png")
            db = Database(base / "db.sqlite3")
            scan_folder(db, str(first))
            scan_folder(db, str(second))
            self.assertEqual(len(db.get_all_ok()), 2)


class IEP040ArchitectureTests(unittest.TestCase):
    def test_entrypoint_uses_v04_native_ui(self):
        root = Path(__file__).resolve().parents[1]
        source = (root / "run.py").read_text(encoding="utf-8")
        self.assertIn("iep.native_ui_v04", source)
        self.assertNotIn("iep.server", source)

    def test_help_system_has_at_least_30_topics(self):
        from iep.native_ui_v04 import HELP_TOPICS
        self.assertGreaterEqual(len(HELP_TOPICS), 30)

    def test_native_fullscreen_is_a_frameless_image_only_widget(self):
        from PySide6.QtGui import QImage
        from PySide6.QtCore import Qt
        from iep.native_ui_v04 import FullscreenViewer
        app = __import__("PySide6.QtWidgets", fromlist=["QApplication"]).QApplication.instance()
        if app is None:
            app = __import__("PySide6.QtWidgets", fromlist=["QApplication"]).QApplication([])
        viewer = FullscreenViewer(QImage(16, 16, QImage.Format.Format_RGB32))
        self.assertTrue(viewer.windowFlags() & Qt.WindowType.FramelessWindowHint)
        viewer.close()


    def test_fullscreen_ignores_close_until_escape(self):
        from PySide6.QtGui import QImage
        from PySide6.QtCore import Qt
        from PySide6.QtTest import QTest
        from PySide6.QtWidgets import QApplication
        from iep.native_ui_v04 import FullscreenViewer
        app = QApplication.instance() or QApplication([])
        viewer = FullscreenViewer(QImage(20, 20, QImage.Format.Format_RGB32))
        closed = []
        viewer.closed.connect(lambda: closed.append(True))
        viewer.show()
        viewer.close()
        self.assertEqual(closed, [])
        self.assertTrue(viewer.isVisible())
        viewer.setFocus()
        QTest.keyClick(viewer, Qt.Key.Key_Escape)
        QTest.qWait(30)
        self.assertEqual(closed, [True])

    def test_main_window_restores_saved_duplicate_groups_safely(self):
        import json
        from PySide6.QtCore import QSettings
        from PySide6.QtWidgets import QApplication
        from iep.native_ui_v04 import MainWindow
        app = QApplication.instance() or QApplication([])
        settings = QSettings("IEP", "ImageExplorerProfessional")
        settings.clear()
        settings.setValue("last_duplicate_groups", json.dumps({
            "group_count": 1,
            "groups": [{"count": 1, "similarity": 100, "items": [
                {"id": 987654, "name": "saved.png", "path": "C:/saved.png"}
            ]}],
        }))
        window = MainWindow()
        try:
            self.assertEqual(window.groups_tree.topLevelItemCount(), 1)
            self.assertTrue(hasattr(window, "groups_status"))
            self.assertIn("Групп:", window.groups_status.text())
        finally:
            window.close()
            settings.clear()


    def test_contact_sheet_creates_labeled_output(self):
        from iep.p1_tools import create_contact_sheet
        with tempfile.TemporaryDirectory() as tmp:
            paths = []
            for index, color in enumerate(("red", "green", "blue")):
                path = Path(tmp) / f"image_{index}.png"
                Image.new("RGB", (80, 60), color).save(path)
                paths.append(path)
            output = Path(tmp) / "contact.png"
            result = create_contact_sheet(paths, output, columns=2, thumb_width=100, thumb_height=80)
            self.assertTrue(output.exists())
            self.assertEqual(result["created"], 3)
            with Image.open(output) as sheet:
                self.assertEqual(sheet.size, (2 * 100 + 3 * 16, 2 * (80 + 24) + 3 * 16))

    def test_batch_processing_converts_copies_without_touching_original(self):
        from iep.p1_tools import process_batch
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "source.png"
            Image.new("RGB", (200, 100), "orange").save(source)
            output = Path(tmp) / "out"
            result = process_batch(
                [source], output,
                {"format": "JPEG", "width": 50, "height": 50, "quality": 85,
                 "rename_template": "{name}_processed", "preserve_exif": True},
            )
            self.assertEqual(result["processed"], 1)
            self.assertTrue(source.exists())
            created = Path(result["results"][0]["output"])
            self.assertTrue(created.exists())
            self.assertEqual(created.suffix, ".jpg")
            with Image.open(created) as image:
                self.assertLessEqual(max(image.size), 50)

    def test_compare_four_dialog_loads_images_and_overlay(self):
        from PySide6.QtWidgets import QApplication
        from iep.native_ui_v04 import CompareFourDialog
        app = QApplication.instance() or QApplication([])
        with tempfile.TemporaryDirectory() as tmp:
            assets = []
            for index, color in enumerate(("red", "blue", "green", "yellow")):
                path = Path(tmp) / f"compare_{index}.png"
                Image.new("RGB", (100 + index * 10, 80 + index * 5), color).save(path)
                assets.append({"path": str(path), "name": path.name})
            dialog = CompareFourDialog(assets, None)
            self.assertEqual(len(dialog.views), 4)
            self.assertIsNotNone(dialog.overlay_item)
            dialog._toggle_overlay(True)
            self.assertTrue(dialog.overlay_item.isVisible())
            dialog.zoom_by(1.1)
            self.assertGreater(dialog._zoom, 100)
            dialog.close()


    def test_color_adjustments_change_pixels_and_preserve_dimensions(self):
        from iep.p1_tools import apply_color_adjustments
        source = Image.new("RGB", (32, 24), (100, 120, 140))
        adjusted = apply_color_adjustments(source, {
            "brightness": 130, "contrast": 120, "saturation": 80,
            "sharpness": 100, "gamma": 120, "exposure": 25, "temperature": 20,
        })
        self.assertEqual(adjusted.size, source.size)
        self.assertNotEqual(adjusted.getpixel((0, 0)), source.getpixel((0, 0)))

    def test_exif_editor_writes_metadata_copy_and_preserves_source(self):
        import hashlib
        from iep.p1_tools import read_exif_fields, write_exif_copy
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "original.jpg"
            Image.new("RGB", (60, 40), "white").save(source, quality=95)
            before = hashlib.sha256(source.read_bytes()).hexdigest()
            output = Path(tmp) / "metadata" / "edited.jpg"
            result = Path(write_exif_copy(source, output, {
                "description": "Test description", "artist": "QA",
                "copyright": "Copyright 2026", "datetime": "2026:12:11 10:00:00",
                "software": "IEP QA",
            }))
            self.assertTrue(result.exists())
            self.assertEqual(hashlib.sha256(source.read_bytes()).hexdigest(), before)
            fields = read_exif_fields(result)
            self.assertEqual(fields["description"], "Test description")
            self.assertEqual(fields["artist"], "QA")
            self.assertEqual(fields["software"], "IEP QA")

    def test_histogram_returns_three_256_value_channels(self):
        from iep.p1_tools import histogram_channels
        data = histogram_channels(Image.new("RGB", (10, 10), (20, 40, 60)))
        self.assertEqual(set(data), {"red", "green", "blue"})
        self.assertTrue(all(len(values) == 256 for values in data.values()))
        self.assertEqual(data["red"][20], 100)
        self.assertEqual(data["green"][40], 100)
        self.assertEqual(data["blue"][60], 100)

    def test_editor_initializes_using_pillow_width_height_properties(self):
        from PySide6.QtWidgets import QApplication
        from iep.native_ui_v04 import ImageEditDialogV04
        app = QApplication.instance() or QApplication([])
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "editor.png"
            Image.new("RGBA", (321, 123), "white").save(path)
            dialog = ImageEditDialogV04({"path": str(path), "name": path.name}, None)
            self.assertEqual(dialog.width_box.value(), 321)
            self.assertEqual(dialog.height_box.value(), 123)
            dialog.close()


if __name__ == "__main__":
    unittest.main(verbosity=2)
