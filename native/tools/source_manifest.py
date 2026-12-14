#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
import zipfile
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath
from typing import Any

FORBIDDEN_DIRS = {
    ".git", ".venv", "venv", "__pycache__", ".pytest_cache", ".mypy_cache",
    ".ruff_cache", "node_modules", "build", "dist", "out", "cmakefiles",
    ".vs", "cache", "caches", "logs", "log", "user-data", "user_data",
    "userdata", "uploads", "personal-data", "personal_data", "private-data",
    "private_data", "user-photos", "user_photos", "user-documents",
    "user_documents",
}
FORBIDDEN_BINARY_EXTENSIONS = {
    ".exe", ".dll", ".pdb", ".obj", ".lib", ".exp", ".ilk", ".pch",
    ".msi", ".sys", ".so", ".dylib", ".a", ".o", ".ocx",
}
FORBIDDEN_DATA_EXTENSIONS = {
    ".sqlite", ".sqlite3", ".db", ".db3", ".log", ".tmp", ".bak",
    ".pyc", ".pyo", ".cache",
}
SECRET_EXTENSIONS = {".pem", ".key", ".p12", ".pfx", ".p7b", ".p7c", ".cer", ".crt", ".der", ".token"}
SECRET_NAME = re.compile(r"(^|/)(\.env(?:\..*)?|[^/]*(?:secret|token|credential|private[-_]?key)[^/]*)$", re.I)
DOC_EXTENSIONS = {".md", ".txt", ".rst", ".adoc"}
SOURCE_EXTENSIONS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".py"}
CONFIG_EXTENSIONS = {".json", ".yml", ".yaml", ".toml", ".ini", ".cmake", ".bat", ".ps1"}
CACHE_ENTRY = re.compile(r"(^|/)(__pycache__|\.pytest_cache|\.mypy_cache|node_modules)(/|$)|\.py[co]$", re.I)
LOG_ENTRY = re.compile(r"\.(log|out|err)$", re.I)
KNOWN_REFERENCE_ARCHIVE_OMISSIONS = {
    "IEP_0.1.2_WINDOWS_EXE_BUILDKIT.zip": (".gitignore",),
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def forbidden_reasons(relative_path: str) -> list[str]:
    normalized = relative_path.replace("\\", "/")
    while normalized.startswith("./"):
        normalized = normalized[2:]
    normalized = normalized.lstrip("/")
    parts = [part.lower() for part in PurePosixPath(normalized).parts]
    suffix = PurePosixPath(normalized).suffix.lower()
    reasons: list[str] = []
    if any(part in FORBIDDEN_DIRS for part in parts):
        reasons.append("forbidden directory/cache/build/user-data path")
    if SECRET_NAME.search(normalized):
        reasons.append("secret or environment file name")
    if suffix in SECRET_EXTENSIONS:
        reasons.append("credential/certificate/private-key extension")
    if suffix in FORBIDDEN_BINARY_EXTENSIONS:
        reasons.append("vendor/build binary extension")
    if suffix in FORBIDDEN_DATA_EXTENSIONS:
        reasons.append("database/log/cache/temporary extension")
    return reasons


def classify_file(relative_path: str) -> str:
    p = PurePosixPath(relative_path.replace("\\", "/"))
    suffix = p.suffix.lower()
    normalized = p.as_posix().lower()
    if suffix == ".zip":
        return "historical-reference-archive"
    if normalized.startswith("native/tests/fixtures/"):
        return "test-fixture"
    if "/tests/" in f"/{normalized}" or normalized.startswith("tests/"):
        return "test"
    if suffix in DOC_EXTENSIONS:
        return "documentation"
    if normalized.startswith(".github/") or suffix in CONFIG_EXTENSIONS or p.name.lower() in {"cmakelists.txt", ".gitignore"}:
        return "build-config"
    if suffix in SOURCE_EXTENSIONS:
        return "source"
    if suffix in {".ico", ".png", ".tif", ".tiff", ".jpg", ".jpeg", ".webp"}:
        return "resource"
    return "other"


def _find_zip_member(names: set[str], relative_name: str) -> str | None:
    normalized = relative_name.replace("\\", "/").lstrip("./")
    if normalized in names:
        return normalized
    prefixed = "ImageExplorerProfessional/" + normalized
    if prefixed in names:
        return prefixed
    matches = [name for name in names if name.endswith("/" + normalized)]
    if len(matches) == 1:
        return matches[0]
    return None


def _verify_zip_checksums(zf: zipfile.ZipFile, names: set[str], manifest_name: str) -> list[str]:
    errors: list[str] = []
    try:
        content = zf.read(manifest_name).decode("utf-8-sig", errors="replace")
    except Exception as exc:
        return [f"{manifest_name}: cannot read: {exc}"]
    for line_number, line in enumerate(content.splitlines(), 1):
        match = re.match(r"^\s*([0-9a-fA-F]{64})\s+[* ]?(.+?)\s*$", line)
        if not match:
            continue
        expected, relative = match.group(1).lower(), match.group(2).strip()
        member = _find_zip_member(names, relative)
        if member is None:
            errors.append(f"{manifest_name}:{line_number}: missing entry {relative}")
            continue
        actual = sha256_bytes(zf.read(member))
        if actual != expected:
            errors.append(f"{manifest_name}:{line_number}: SHA-256 mismatch for {relative}")
    return errors


def _verify_build_manifest(zf: zipfile.ZipFile, names: set[str], manifest_name: str) -> list[str]:
    errors: list[str] = []
    try:
        manifest = json.loads(zf.read(manifest_name).decode("utf-8-sig"))
    except Exception as exc:
        return [f"{manifest_name}: invalid JSON: {exc}"]
    rows = manifest.get("files") or manifest.get("entries") or []
    if not isinstance(rows, list):
        return [f"{manifest_name}: files/entries is not an array"]
    for row in rows:
        if not isinstance(row, dict):
            continue
        relative = row.get("path") or row.get("file") or row.get("name")
        expected = row.get("sha256")
        if not relative or not expected:
            continue
        member = _find_zip_member(names, str(relative))
        if member is None:
            errors.append(f"{manifest_name}: missing entry {relative}")
            continue
        data = zf.read(member)
        actual = sha256_bytes(data)
        expected_size = row.get("bytes", row.get("sizeBytes", row.get("size")))
        if actual.lower() != str(expected).lower():
            errors.append(f"{manifest_name}: SHA-256 mismatch for {relative}")
        if expected_size is not None and len(data) != int(expected_size):
            errors.append(f"{manifest_name}: size mismatch for {relative}")
    return errors


def is_known_reference_manifest_omission(archive_name: str, error: str) -> bool:
    allowed = KNOWN_REFERENCE_ARCHIVE_OMISSIONS.get(archive_name, ())
    return any(f"missing entry {name}" in error for name in allowed)


def inspect_zip_archive(path: Path) -> dict[str, Any]:
    result: dict[str, Any] = {
        "entryCount": 0,
        "binaryEntries": [],
        "cacheEntries": [],
        "logEntries": [],
        "internalManifestFiles": [],
        "internalManifestStatus": "NOT_PRESENT",
        "internalManifestErrors": [],
    }
    with zipfile.ZipFile(path) as zf:
        infos = [info for info in zf.infolist() if not info.is_dir()]
        names = {info.filename.replace("\\", "/") for info in infos}
        result["entryCount"] = len(infos)
        for name in sorted(names):
            p = PurePosixPath(name)
            if p.is_absolute() or ".." in p.parts:
                result["internalManifestErrors"].append(f"unsafe archive path: {name}")
            if p.suffix.lower() in FORBIDDEN_BINARY_EXTENSIONS:
                result["binaryEntries"].append(name)
            if CACHE_ENTRY.search(name):
                result["cacheEntries"].append(name)
            if LOG_ENTRY.search(name):
                result["logEntries"].append(name)

        sha_files = [n for n in names if PurePosixPath(n).name.lower() in {"sha256sums.txt", "checksums.sha256"}]
        build_manifests = [n for n in names if PurePosixPath(n).name.lower() in {"build_manifest.json", "manifest.json"}]
        result["internalManifestFiles"] = sorted(sha_files + build_manifests)
        if result["internalManifestFiles"]:
            for name in sha_files:
                result["internalManifestErrors"].extend(_verify_zip_checksums(zf, names, name))
            for name in build_manifests:
                result["internalManifestErrors"].extend(_verify_build_manifest(zf, names, name))
            result["internalManifestStatus"] = "PASS" if not result["internalManifestErrors"] else "FAIL"
    return result


def _git(root: Path, *args: str) -> str:
    completed = subprocess.run(
        ["git", *args], cwd=root, check=True, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace"
    )
    return completed.stdout.strip()


def tracked_paths(root: Path) -> list[str]:
    completed = subprocess.run(
        ["git", "ls-files", "-z"], cwd=root, check=True,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE
    )
    return sorted(item.decode("utf-8", errors="surrogateescape").replace("\\", "/")
                  for item in completed.stdout.split(b"\0") if item)


def _sidecar_status(root: Path, archive: Path, archive_hash: str) -> dict[str, Any]:
    candidates = [
        root / f"{archive.stem}_SHA256.txt",
        root / f"{archive.stem}_SHA256(1).txt",
        archive.with_suffix(archive.suffix + ".sha256"),
        archive.with_suffix(".sha256"),
    ]
    for sidecar in candidates:
        if not sidecar.is_file():
            continue
        text = sidecar.read_text(encoding="utf-8-sig", errors="replace")
        match = re.search(r"\b([0-9a-fA-F]{64})\b", text)
        if not match:
            return {"status": "INVALID", "path": sidecar.relative_to(root).as_posix()}
        expected = match.group(1).lower()
        return {
            "status": "PASS" if expected == archive_hash else "FAIL",
            "path": sidecar.relative_to(root).as_posix(),
            "expectedSha256": expected,
        }
    return {"status": "NOT_FOUND"}


def os_branch(root: Path) -> str | None:
    try:
        return _git(root, "branch", "--show-current") or None
    except Exception:
        return None


def build_manifest(root: Path, source_commit: str | None = None, source_branch: str | None = None) -> tuple[dict[str, Any], list[str]]:
    root = root.resolve()
    errors: list[str] = []
    records: list[dict[str, Any]] = []
    hash_groups: dict[str, list[str]] = defaultdict(list)
    paths = tracked_paths(root)
    commit = _git(root, "rev-parse", "HEAD")
    if source_commit and source_commit != commit:
        errors.append("Requested source commit does not match actual Git HEAD.")
    # Ignore untracked build/cache files, but reject staged or unstaged tracked edits.
    diff = subprocess.run(["git", "-C", str(root), "diff", "--quiet", "HEAD", "--"],
                          capture_output=True, check=False)
    if diff.returncode != 0:
        errors.append("Tracked working tree differs from Git HEAD or cannot be verified.")
    branch = source_branch or os_branch(root)
    try:
        commit_date = _git(root, "show", "-s", "--format=%cI", "HEAD")
        tree_sha = _git(root, "rev-parse", "HEAD^{tree}")
    except Exception:
        commit_date, tree_sha = None, None

    for relative in paths:
        reasons = forbidden_reasons(relative)
        if reasons:
            errors.append(f"{relative}: {', '.join(reasons)}")
            continue
        path = root / Path(relative)
        if not path.is_file():
            errors.append(f"{relative}: tracked file is missing from working tree")
            continue
        data = path.read_bytes()
        digest = sha256_bytes(data)
        hash_groups[digest].append(relative)
        record: dict[str, Any] = {
            "path": relative,
            "sizeBytes": len(data),
            "sha256": digest,
            "gitBlobSha": _git(root, "rev-parse", f"HEAD:{relative}"),
            "classification": classify_file(relative),
        }
        if path.suffix.lower() == ".zip":
            try:
                archive_audit = inspect_zip_archive(path)
                record["archiveAudit"] = archive_audit
                if archive_audit["binaryEntries"]:
                    errors.append(f"{relative}: contains vendor/build binary entries: {archive_audit['binaryEntries'][:8]}")
                known_omissions = [
                    item for item in archive_audit["internalManifestErrors"]
                    if is_known_reference_manifest_omission(path.name, item)
                ]
                unresolved_manifest_errors = [
                    item for item in archive_audit["internalManifestErrors"]
                    if item not in known_omissions
                ]
                if known_omissions:
                    archive_audit["knownManifestOmissions"] = known_omissions
                    if not unresolved_manifest_errors:
                        archive_audit["internalManifestStatus"] = "INCOMPLETE"
                if unresolved_manifest_errors:
                    errors.extend(f"{relative}: {item}" for item in unresolved_manifest_errors)
                sidecar = _sidecar_status(root, path, digest)
                if sidecar["status"] in {"FAIL", "INVALID"}:
                    errors.append(f"{relative}: external SHA-256 sidecar verification failed: {sidecar}")
                record["sidecarAudit"] = sidecar
            except Exception as exc:
                errors.append(f"{relative}: ZIP audit failed: {exc}")
                record["archiveAudit"] = {"internalManifestStatus": "AUDIT_ERROR", "error": str(exc)}
        records.append(record)

    duplicate_groups = [
        {"sha256": digest, "paths": sorted(group)}
        for digest, group in sorted(hash_groups.items()) if len(group) > 1
    ]
    manifest: dict[str, Any] = {
        "schemaVersion": 1,
        "sourceRepository": "asnik2002/ImageExplorerProfessional-build",
        "sourceBranch": branch,
        "sourceCommit": commit,
        "sourceCommitDateUtc": commit_date,
        "sourceTreeSha": tree_sha,
        "generatedAtUtc": datetime.now(timezone.utc).isoformat(),
        "trackedFileCount": len(records),
        "totalBytes": sum(row["sizeBytes"] for row in records),
        "duplicateGroups": duplicate_groups,
        "files": records,
        "auditErrors": errors,
    }
    return manifest, errors


def write_outputs(manifest: dict[str, Any], output_dir: Path) -> None:
    output_dir.mkdir(parents=True, exist_ok=True)
    manifest_path = output_dir / "SOURCE_MANIFEST.json"
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    rows = [f'{row["sha256"]}  {row["path"]}' for row in manifest["files"]]
    rows.append(f'{sha256_bytes(manifest_path.read_bytes())}  SOURCE_MANIFEST.json')
    (output_dir / "SHA256SUMS.txt").write_text("\n".join(rows) + "\n", encoding="ascii")


def main() -> int:
    parser = argparse.ArgumentParser(description="Audit Git-tracked source files and generate SHA-256 provenance.")
    parser.add_argument("--root", default=".")
    parser.add_argument("--source-commit")
    parser.add_argument("--source-branch")
    parser.add_argument("--output-dir")
    parser.add_argument("--check-only", action="store_true")
    args = parser.parse_args()
    root = Path(args.root)
    try:
        manifest, errors = build_manifest(root, args.source_commit, args.source_branch)
    except Exception as exc:
        print(f"ERROR: source manifest could not be generated: {exc}", file=sys.stderr)
        return 2
    if errors:
        for error in errors:
            print(f"ERROR: {error}", file=sys.stderr)
        return 2
    if args.check_only:
        print(f"PASS: {manifest['trackedFileCount']} tracked files; {manifest['totalBytes']} bytes; no forbidden tracked files or archive hash errors.")
        return 0
    if not args.output_dir:
        parser.error("--output-dir is required unless --check-only is used")
    output_dir = Path(args.output_dir)
    if not output_dir.is_absolute():
        output_dir = root / output_dir
    write_outputs(manifest, output_dir)
    print(f"PASS: wrote SOURCE_MANIFEST.json for {manifest['trackedFileCount']} files ({manifest['totalBytes']} bytes).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
