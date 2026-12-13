import hashlib
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import source_manifest


class SourceManifestTests(unittest.TestCase):
    def test_manifest_rejects_wrong_commit_and_dirty_tracked_files(self):
        import subprocess
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            def git(*args):
                return subprocess.check_output(["git", "-C", temp, *args], text=True).strip()
            git("init")
            git("config", "user.email", "test@example.invalid")
            git("config", "user.name", "Fixture")
            (root / "README.md").write_text("original", encoding="utf-8")
            git("add", "README.md")
            git("commit", "-m", "fixture")
            actual = git("rev-parse", "HEAD")
            manifest, errors = source_manifest.build_manifest(root, actual)
            self.assertEqual(errors, [])
            self.assertEqual(manifest["sourceCommit"], actual)
            _, errors = source_manifest.build_manifest(root, "0" * 40)
            self.assertTrue(any("actual Git HEAD" in item for item in errors))
            (root / "README.md").write_text("changed", encoding="utf-8")
            _, errors = source_manifest.build_manifest(root, actual)
            self.assertTrue(any("working tree differs" in item for item in errors))

    def test_forbidden_secret_and_build_paths(self):
        self.assertTrue(source_manifest.forbidden_reasons(".env"))
        self.assertTrue(source_manifest.forbidden_reasons(".env.production"))
        self.assertTrue(source_manifest.forbidden_reasons("native/config/.env.local"))
        self.assertTrue(source_manifest.forbidden_reasons("certs/signing.pfx"))
        self.assertTrue(source_manifest.forbidden_reasons("native/build/app.exe"))
        self.assertTrue(source_manifest.forbidden_reasons("native/tests/__pycache__/test.pyc"))

    def test_source_and_fixture_classification(self):
        self.assertEqual(source_manifest.classify_file("native/src/core/SafeFileOps.cpp"), "source")
        self.assertEqual(source_manifest.classify_file("native/tests/test_core.cpp"), "test")
        self.assertEqual(source_manifest.classify_file("native/tests/fixtures/ocr_en.png"), "test-fixture")
        self.assertEqual(source_manifest.classify_file("IEP_0.1.2_WINDOWS_EXE_BUILDKIT.zip"), "historical-reference-archive")

    def test_known_legacy_manifest_omission_is_explicitly_classified(self):
        self.assertTrue(source_manifest.is_known_reference_manifest_omission(
            "IEP_0.1.2_WINDOWS_EXE_BUILDKIT.zip",
            "SHA256SUMS.txt:1: missing entry .gitignore",
        ))
        self.assertFalse(source_manifest.is_known_reference_manifest_omission(
            "IEP_0.4.5_NATIVE_SOURCE.zip",
            "SHA256SUMS.txt:1: missing entry .gitignore",
        ))
        self.assertFalse(source_manifest.is_known_reference_manifest_omission(
            "IEP_0.1.2_WINDOWS_EXE_BUILDKIT.zip",
            "SHA256SUMS.txt:1: SHA-256 mismatch for source.cpp",
        ))

    def test_historical_source_zip_without_binaries_is_allowed(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "reference.zip"
            with zipfile.ZipFile(path, "w") as archive:
                archive.writestr("src/main.cpp", "int main() {}")
                archive.writestr("README.md", "reference")
            result = source_manifest.inspect_zip_archive(path)
            self.assertEqual(result["binaryEntries"], [])
            self.assertEqual(result["internalManifestStatus"], "NOT_PRESENT")

    def test_zip_with_vendor_binary_is_reported(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "bad.zip"
            with zipfile.ZipFile(path, "w") as archive:
                archive.writestr("bin/vendor.dll", b"binary")
            result = source_manifest.inspect_zip_archive(path)
            self.assertEqual(result["binaryEntries"], ["bin/vendor.dll"])

    def test_internal_sha256_manifest_is_verified(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "source.zip"
            payload = b"hello"
            digest = hashlib.sha256(payload).hexdigest()
            with zipfile.ZipFile(path, "w") as archive:
                archive.writestr("src/data.txt", payload)
                archive.writestr("SHA256SUMS.txt", f"{digest}  src/data.txt\n")
            result = source_manifest.inspect_zip_archive(path)
            self.assertEqual(result["internalManifestStatus"], "PASS")
            self.assertEqual(result["internalManifestErrors"], [])


if __name__ == "__main__":
    unittest.main()
