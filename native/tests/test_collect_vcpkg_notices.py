import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import collect_vcpkg_notices


class CollectVcpkgNoticesTests(unittest.TestCase):
    def test_collects_present_notice_and_reports_missing_packages(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "installed"
            output = Path(temp) / "licenses"
            package_share = root / "x64-windows-static-md" / "share" / "giflib"
            package_share.mkdir(parents=True)
            (package_share / "copyright").write_text("GIFLIB MIT NOTICE", encoding="utf-8")

            inventory = collect_vcpkg_notices.collect_notices(root, output)
            gif = next(item for item in inventory["packages"] if item["name"] == "giflib")
            sqlite = next(item for item in inventory["packages"] if item["name"] == "sqlite3")

            self.assertEqual(gif["noticeStatus"], "PRESENT")
            self.assertTrue((output / "giflib.txt").is_file())
            self.assertEqual(sqlite["noticeStatus"], "MISSING")
            self.assertIn("sqlite3", inventory["missingNotices"])

    def test_inventory_contains_pinned_baseline(self):
        self.assertEqual(
            collect_vcpkg_notices.VCPKG_BASELINE,
            "dc0f219e397cea305777b0f86782fbcdb7ac8850",
        )


if __name__ == "__main__":
    unittest.main()
