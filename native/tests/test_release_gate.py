import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import release_gate


class ReleaseGateTests(unittest.TestCase):
    def _fixtures(self, temp):
        root = Path(temp)
        source = root / "SOURCE_MANIFEST.json"
        source.write_text(json.dumps({"schemaVersion": 1, "trackedFileCount": 5, "totalBytes": 100, "sourceCommit": "abc"}), encoding="utf-8")
        ui = {"global": {"exactPixelPercent": 100.0, "meanAbsoluteErrorRgb": 0.0, "ssimGlobal": 1.0}}
        audit = {"runtimeDependencies": [{"name": "SQLite", "status": "PASS"}], "projectLicense": {"status": "PASS"}}
        inventory = {"packages": [{"name": "sqlite3", "noticeStatus": "PRESENT"}]}
        evidence = {
            "windows10": {"status": "PASS"},
            "windows11": {"status": "PASS"},
            "uiParity": {"status": "PASS"},
            "licenseCompliance": {"status": "PASS"},
            "releaseApproval": {"status": "APPROVED"},
        }
        return source, ui, audit, inventory, evidence

    def test_pending_manual_acceptance_keeps_candidate_ui_only(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, _ = self._fixtures(temp)
            pending = {
                "windows10": {"status": "PENDING"},
                "windows11": {"status": "PENDING"},
                "uiParity": {"status": "PENDING"},
                "licenseCompliance": {"status": "PENDING"},
                "releaseApproval": {"status": "PENDING"},
            }
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, pending)
            self.assertTrue(report["candidateArtifactEligible"])
            self.assertEqual(report["status"], "UI_COMPARISON_ONLY")
            self.assertFalse(report["productionReleaseEligible"])
            self.assertTrue(report["blockers"])

    def test_all_evidence_and_approval_are_required(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, evidence = self._fixtures(temp)
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence)
            self.assertEqual(report["status"], "PRODUCTION_RELEASE_ELIGIBLE")
            self.assertTrue(report["productionReleaseEligible"])
            self.assertEqual(report["blockers"], [])

    def test_blocked_dependency_license_prevents_release(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, evidence = self._fixtures(temp)
            audit["runtimeDependencies"].append({"name": "Qt", "status": "BLOCKED"})
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence)
            self.assertFalse(report["productionReleaseEligible"])
            self.assertIn("Dependency license is not cleared: Qt (BLOCKED).", report["blockers"])

    def test_missing_vcpkg_notice_prevents_release(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, evidence = self._fixtures(temp)
            inventory["packages"].append({"name": "tesseract", "noticeStatus": "MISSING"})
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence)
            self.assertFalse(report["productionReleaseEligible"])
            self.assertTrue(any("tesseract" in item for item in report["blockers"]))

    def test_external_runtime_component_blocks_release(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, evidence = self._fixtures(temp)
            audit["externalRuntimeComponents"] = [{"name": "Qt", "status": "BLOCKED"}]
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence)
            self.assertFalse(report["productionReleaseEligible"])
            self.assertIn("Dependency license is not cleared: Qt (BLOCKED).", report["blockers"])

    def test_required_license_notice_file_is_checked(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, evidence = self._fixtures(temp)
            audit["runtimeDependencies"][0]["noticeRequired"] = True
            audit["runtimeDependencies"][0]["noticeFile"] = "licenses/test_LICENSE.txt"
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence, package_root=temp)
            self.assertFalse(report["productionReleaseEligible"])
            self.assertTrue(any("test_LICENSE.txt" in item for item in report["blockers"]))

    def test_wrong_commit_or_branch_blocks_candidate(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, evidence = self._fixtures(temp)
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence, source_commit="other")
            self.assertFalse(report["candidateArtifactEligible"])
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence, source_branch="other")
            self.assertFalse(report["candidateArtifactEligible"])

    def test_required_package_notice_cannot_be_omitted_or_escape_root(self):
        with tempfile.TemporaryDirectory() as temp:
            source, ui, audit, inventory, evidence = self._fixtures(temp)
            item = audit["runtimeDependencies"][0]
            item.update(noticeRequired=True, noticePackage="sqlite3")
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence, package_root=temp)
            self.assertFalse(report["productionReleaseEligible"])
            notice = Path(temp) / "licenses/vcpkg/sqlite3.txt"
            notice.parent.mkdir(parents=True)
            notice.write_text("notice", encoding="utf-8")
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence, package_root=temp)
            self.assertTrue(report["productionReleaseEligible"])
            notice.write_text("", encoding="utf-8")
            report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence, package_root=temp)
            self.assertFalse(report["productionReleaseEligible"])
            with tempfile.TemporaryDirectory() as outside:
                external_notice = Path(outside) / "notice.txt"
                external_notice.write_text("notice", encoding="utf-8")
                item["noticeFile"] = str(external_notice)
                report = release_gate.evaluate_release_gate("PASS", source, ui, audit, inventory, evidence, package_root=temp)
                self.assertFalse(report["productionReleaseEligible"])

    def test_missing_source_manifest_prevents_candidate(self):
        with tempfile.TemporaryDirectory() as temp:
            _, ui, audit, inventory, evidence = self._fixtures(temp)
            missing = Path(temp) / "missing.json"
            report = release_gate.evaluate_release_gate("PASS", missing, ui, audit, inventory, evidence)
            self.assertFalse(report["candidateArtifactEligible"])
            self.assertEqual(report["status"], "BLOCKED")


if __name__ == "__main__":
    unittest.main()
