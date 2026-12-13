#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any


def read_json(path: str | Path | None, default: dict[str, Any] | None = None) -> dict[str, Any]:
    if not path:
        return default or {}
    target = Path(path)
    if not target.is_file():
        return default or {}
    return json.loads(target.read_text(encoding="utf-8-sig"))


def _status(evidence: dict[str, Any], key: str) -> str:
    value = evidence.get(key) or {}
    return str(value.get("status", "PENDING")).upper()


def evaluate_release_gate(
    automated_ci_status: str,
    source_manifest_path: str | Path,
    ui_metrics: dict[str, Any],
    license_audit: dict[str, Any],
    license_inventory: dict[str, Any],
    manual_evidence: dict[str, Any],
    source_commit: str | None = None,
    source_branch: str | None = None,
    package_root: str | Path | None = None,
) -> dict[str, Any]:
    blockers: list[str] = []
    source_path = Path(source_manifest_path)
    source_manifest: dict[str, Any] = {}
    source_valid = False
    source_hash = None
    if source_path.is_file():
        raw = source_path.read_bytes()
        source_hash = hashlib.sha256(raw).hexdigest()
        try:
            source_manifest = json.loads(raw.decode("utf-8-sig"))
            source_valid = (
                source_manifest.get("schemaVersion") == 1
                and int(source_manifest.get("trackedFileCount", 0)) > 0
                and not source_manifest.get("auditErrors")
            )
        except Exception:
            source_valid = False
    if source_commit and source_manifest.get("sourceCommit") != source_commit:
        source_valid = False
        blockers.append("Source manifest commit does not match the requested commit.")
    if source_branch and source_manifest.get("sourceBranch") != source_branch:
        source_valid = False
        blockers.append("Source manifest branch does not match the requested branch.")
    if not source_valid:
        blockers.append("Source manifest is missing, invalid or contains audit errors.")

    automated = str(automated_ci_status).upper()
    if automated != "PASS":
        blockers.append("Automated Windows build/test evidence is not PASS.")

    audit_items = list(license_audit.get("runtimeDependencies", [])) + list(license_audit.get("externalRuntimeComponents", []))
    package_root_path = Path(package_root) if package_root else None
    for item in audit_items:
        if str(item.get("status", "PENDING")).upper() != "PASS":
            blockers.append(f"Dependency license is not cleared: {item.get('name', 'unknown')} ({item.get('status', 'PENDING')}).")
        notice_file = item.get("noticeFile")
        if item.get("noticeRequired"):
            if not notice_file and item.get("noticePackage"):
                notice_file = f"licenses/vcpkg/{item['noticePackage']}.txt"
            valid_notice = False
            if notice_file and package_root_path is not None:
                root = package_root_path.resolve()
                target = (root / str(notice_file)).resolve()
                valid_notice = (target.is_relative_to(root) and target.is_file()
                                and target.stat().st_size > 0)
            if not valid_notice:
                blockers.append(f"Required license notice file is missing from package: {item.get('name', 'unknown')} ({notice_file}).")
    project_license = license_audit.get("projectLicense", {})
    if str(project_license.get("status", "UNDECLARED")).upper() != "PASS":
        blockers.append("Project license is not declared/approved.")

    inventory_packages = license_inventory.get("packages", [])
    missing_notices = [
        str(item.get("name", "unknown"))
        for item in inventory_packages
        if str(item.get("noticeStatus", "MISSING")).upper() != "PRESENT"
    ]
    if missing_notices:
        blockers.append("Missing vcpkg notices: " + ", ".join(missing_notices))
    if not inventory_packages:
        blockers.append("vcpkg license inventory is missing or empty.")

    windows10 = _status(manual_evidence, "windows10")
    windows11 = _status(manual_evidence, "windows11")
    ui_parity = _status(manual_evidence, "uiParity")
    license_signoff = _status(manual_evidence, "licenseCompliance")
    approval = _status(manual_evidence, "releaseApproval")

    if windows10 != "PASS":
        blockers.append("Manual Windows 10 acceptance is not PASS.")
    if windows11 != "PASS":
        blockers.append("Manual Windows 11 acceptance is not PASS.")
    if ui_parity != "PASS":
        blockers.append("UI parity has not been manually accepted.")
    if license_signoff != "PASS":
        blockers.append("Manual license compliance sign-off is not PASS.")
    if approval != "APPROVED":
        blockers.append("Explicit release approval is not recorded.")

    global_metrics = ui_metrics.get("global", {}) if isinstance(ui_metrics, dict) else {}
    candidate_eligible = automated == "PASS" and source_valid
    release_eligible = candidate_eligible and not blockers
    status = "PRODUCTION_RELEASE_ELIGIBLE" if release_eligible else (
        "UI_COMPARISON_ONLY" if candidate_eligible else "BLOCKED"
    )

    return {
        "schemaVersion": 1,
        "generatedAtUtc": datetime.now(timezone.utc).isoformat(),
        "sourceCommit": source_commit or source_manifest.get("sourceCommit"),
        "sourceBranch": source_branch or source_manifest.get("sourceBranch"),
        "automatedCiStatus": automated,
        "candidateArtifactEligible": candidate_eligible,
        "status": status,
        "releaseGateStatus": "PASS" if release_eligible else "BLOCKED",
        "productionReleaseEligible": release_eligible,
        "sourceManifest": {
            "path": str(source_path).replace("\\", "/"),
            "sha256": source_hash,
            "trackedFileCount": source_manifest.get("trackedFileCount", 0),
            "totalBytes": source_manifest.get("totalBytes", 0),
            "valid": source_valid,
        },
        "manualAcceptance": {
            "windows10": windows10,
            "windows11": windows11,
            "uiParity": ui_parity,
            "licenseCompliance": license_signoff,
            "releaseApproval": approval,
        },
        "uiComparison": {
            "exactPixelPercent": global_metrics.get("exactPixelPercent"),
            "meanAbsoluteErrorRgb": global_metrics.get("meanAbsoluteErrorRgb"),
            "ssimGlobal": global_metrics.get("ssimGlobal"),
            "interpretation": "Metrics are recorded evidence only; they do not replace manual UI parity acceptance.",
        },
        "licenseCompliance": {
            "auditItems": len(audit_items),
            "blockedItems": [
                item.get("name", "unknown") for item in audit_items
                if str(item.get("status", "PENDING")).upper() != "PASS"
            ],
            "missingVcpkgNotices": missing_notices,
            "projectLicenseStatus": project_license.get("status", "UNDECLARED"),
        },
        "blockers": blockers,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Evaluate the candidate Release Gate; never publishes a release.")
    parser.add_argument("--automated-ci-status", default="PENDING")
    parser.add_argument("--source-manifest", required=True)
    parser.add_argument("--ui-metrics", required=True)
    parser.add_argument("--license-audit", required=True)
    parser.add_argument("--license-inventory", required=True)
    parser.add_argument("--manual-evidence", required=True)
    parser.add_argument("--source-commit")
    parser.add_argument("--source-branch")
    parser.add_argument("--package-root", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    try:
        report = evaluate_release_gate(
            args.automated_ci_status,
            args.source_manifest,
            read_json(args.ui_metrics),
            read_json(args.license_audit),
            read_json(args.license_inventory),
            read_json(args.manual_evidence),
            args.source_commit,
            args.source_branch,
            args.package_root,
        )
        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    except Exception as exc:
        print(f"ERROR: Release Gate could not be evaluated: {exc}", file=sys.stderr)
        return 2
    print(f"Release Gate: {report['status']}; productionReleaseEligible={report['productionReleaseEligible']}")
    for blocker in report["blockers"]:
        print(f"BLOCKER: {blocker}")
    return 0 if report["candidateArtifactEligible"] else 2


if __name__ == "__main__":
    raise SystemExit(main())
