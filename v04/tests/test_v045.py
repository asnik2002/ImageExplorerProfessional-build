from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from iep.album_tools import find_similar_to_asset
from iep.db import Database
from iep.workflow_tools import build_search, translate_local_query


class SearchAndIndexV045Tests(unittest.TestCase):
    def _asset(self, db: Database, path: str, metadata: dict | None = None, phash: str = "0000000000000000") -> int:
        return db.upsert_asset({
            "path": path, "root": str(Path(path).parent), "name": Path(path).name,
            "extension": Path(path).suffix.lower(), "size": 100, "mtime_ns": 100,
            "width": 1200, "height": 800, "format": "JPEG", "mode": "RGB",
            "frames": 1, "bit_depth": 8, "sha256": None, "phash": phash,
            "dhash": None, "metadata_json": json.dumps(metadata or {}, ensure_ascii=False),
            "status": "ok", "error": None,
        })

    def test_natural_language_categories_and_ocr_intent(self):
        self.assertEqual(translate_local_query("Найди чеки за март 2026"),
                         "smartcategory:receipts date:2026-03")
        self.assertEqual(translate_local_query("документы с подписью"),
                         "smartcategory:documents ocr:подпис")
        self.assertEqual(translate_local_query("покажи скриншоты с ошибкой"),
                         "smartcategory:screenshots ocr:ошиб")
        self.assertEqual(translate_local_query("фото с животными"),
                         "smartcategory:animals")
        self.assertEqual(translate_local_query("find animal photos"),
                         "smartcategory:animals")
        self.assertEqual(translate_local_query("search for documents with signature"),
                         "smartcategory:documents ocr:signature")

    def test_categories_search_against_annotation_tags_and_fts_ocr(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "catalog.sqlite3")
            receipt = self._asset(db, str(Path(tmp) / "receipt.jpg"), {
                "EXIF": {"DateTimeOriginal": "2026:03:12 10:00:00"}
            })
            document = self._asset(db, str(Path(tmp) / "signed.jpg"), {
                "EXIF": {"DateTimeOriginal": "2026:04:12 10:00:00"}
            })
            screenshot = self._asset(db, str(Path(tmp) / "error.png"))
            db.set_annotation(receipt, tags=["category:receipts", "category:documents"])
            db.set_annotation(document, tags=["category:documents"])
            db.set_annotation(screenshot, tags=["category:screenshots"])
            db.save_recognition_result(receipt, 100, "Tesseract", "rus+eng", {"psm": 6}, "Кассовый чек Итого 1250", {}, [])
            db.save_recognition_result(document, 100, "Tesseract", "rus+eng", {"psm": 6}, "Документ с подписью директора", {}, [])
            db.save_recognition_result(screenshot, 100, "Tesseract", "rus+eng", {"psm": 6}, "Ошибка подключения", {}, [])
            self.assertEqual([x["id"] for x in db.list_assets(search="найди чеки за март 2026")], [receipt])
            self.assertEqual([x["id"] for x in db.list_assets(search="документы с подписью")], [document])
            self.assertEqual([x["id"] for x in db.list_assets(search="скриншоты с ошибкой")], [screenshot])

    def test_ocr_fts_index_tracks_insert_replace_and_delete(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "catalog.sqlite3")
            asset_id = self._asset(db, str(Path(tmp) / "document.jpg"))
            self.assertTrue(db._fts_available)
            with db.connection() as conn:
                marker = conn.execute("SELECT value FROM app_settings WHERE key='ocr_fts_built'").fetchone()
            self.assertEqual(marker[0], "1")
            db.save_recognition_result(asset_id, 100, "Tesseract", "rus", {"psm": 6}, "Документ подписан Ивановым", {}, [])
            self.assertEqual(len(db.search_ocr("подпис")), 1)
            db.save_recognition_result(asset_id, 100, "Tesseract", "rus", {"psm": 6}, "Новый текст без нужного слова", {}, [])
            self.assertEqual(len(db.search_ocr("подпис")), 0)
            self.assertEqual(len(db.search_ocr("новый")), 1)
            with db.connection() as conn:
                conn.execute("DELETE FROM recognition_results WHERE asset_id=?", (asset_id,))
            self.assertEqual(len(db.search_ocr("новый")), 0)

    def test_fts_index_rebuilds_existing_ocr_after_interrupted_initialization(self):
        with tempfile.TemporaryDirectory() as tmp:
            db_path = Path(tmp) / "catalog.sqlite3"
            db = Database(db_path)
            asset_id = self._asset(db, str(Path(tmp) / "existing.jpg"))
            db.save_recognition_result(asset_id, 100, "Tesseract", "rus", {"psm": 6}, "Архивный документ 7654321", {}, [])
            with db.connection() as conn:
                for trigger in ("recognition_results_fts_ai", "recognition_results_fts_ad", "recognition_results_fts_au"):
                    conn.execute(f"DROP TRIGGER IF EXISTS {trigger}")
                conn.execute("DROP TABLE IF EXISTS recognition_fts")
                conn.execute("DELETE FROM app_settings WHERE key='ocr_fts_built'")
            reopened = Database(db_path)
            self.assertTrue(reopened._fts_available)
            self.assertEqual(len(reopened.search_ocr("7654321")), 1)
            with reopened.connection() as conn:
                marker = conn.execute("SELECT value FROM app_settings WHERE key='ocr_fts_built'").fetchone()
            self.assertEqual(marker[0], "1")

    def test_ocr_search_keeps_like_fallback_when_fts_is_disabled(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "catalog.sqlite3")
            asset_id = self._asset(db, str(Path(tmp) / "legacy.jpg"))
            db.save_recognition_result(asset_id, 100, "Tesseract", "eng", {"psm": 6}, "Legacy invoice number 4455", {}, [])
            db._fts_available = False
            self.assertEqual([row["id"] for row in db.search_ocr("invoice")], [asset_id])

    def test_metadata_filters_camera_lens_iso_aperture_focal_and_gps(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "catalog.sqlite3")
            metadata = {
                "EXIF": {
                    "Make": "Canon", "Model": "Canon EOS R5", "LensModel": "RF50mm F1.8",
                    "ISOSpeedRatings": 800, "FNumber": 2.8, "FocalLength": 50,
                },
                "GPS": {"LatitudeDecimal": 55.75, "LongitudeDecimal": 37.61},
            }
            asset_id = self._asset(db, str(Path(tmp) / "camera.jpg"), metadata)
            self.assertEqual([x["id"] for x in db.list_assets(search="camera:canon")], [asset_id])
            self.assertEqual([x["id"] for x in db.list_assets(search="lens:rf50mm")], [asset_id])
            self.assertEqual([x["id"] for x in db.list_assets(search="iso>=800")], [asset_id])
            self.assertEqual([x["id"] for x in db.list_assets(search="iso:800")], [asset_id])
            self.assertEqual([x["id"] for x in db.list_assets(search="aperture:2.8")], [asset_id])
            self.assertEqual([x["id"] for x in db.list_assets(search="focal>=35")], [asset_id])
            self.assertEqual([x["id"] for x in db.list_assets(search="gps:1")], [asset_id])
            self.assertEqual(db.list_assets(search="gps:0"), [])

    def test_phash_iterator_is_keyset_paginated_and_compact(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "catalog.sqlite3")
            expected = []
            for index in range(205):
                root = Path(tmp) / ("a" if index < 103 else "b")
                root.mkdir(exist_ok=True)
                asset_id = self._asset(db, str(root / f"{index:03}.jpg"),
                                       {"LargeMetadata": "x" * 5000}, f"{index:016x}")
                expected.append(asset_id)
            rows = list(db.iter_assets_with_phash(batch_size=100))
            self.assertEqual(len(rows), 205)
            self.assertEqual(rows[0]["id"], expected[0])
            self.assertNotIn("metadata_json", rows[0])
            root_rows = list(db.iter_assets_with_phash(str(Path(tmp) / "a"), batch_size=100))
            self.assertEqual(len(root_rows), 103)
            reference = {"id": rows[0]["id"], "phash": rows[0]["phash"]}
            matches = find_similar_to_asset(reference, iter(rows), threshold=50)
            self.assertTrue(all(item["id"] != reference["id"] for item in matches))

    def test_metadata_and_ocr_query_values_are_bound_parameters(self):
        where, params, _ = build_search('camera:Canon ocr:"foo OR bar"', fts_available=True)
        sql = " ".join(where)
        self.assertIn("json_tree", sql)
        self.assertIn("recognition_fts MATCH ?", sql)
        self.assertNotIn("Canon", sql)
        self.assertNotIn("foo", sql)
        self.assertTrue(any("canon" in str(value).casefold() for value in params))
        self.assertTrue(any('"foo"*' in str(value) and '"bar"*' in str(value) for value in params))


if __name__ == "__main__":
    unittest.main()
