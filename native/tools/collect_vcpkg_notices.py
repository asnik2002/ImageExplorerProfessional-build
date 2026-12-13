#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
import shutil
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

VCPKG_BASELINE = "dc0f219e397cea305777b0f86782fbcdb7ac8850"
TRIPLET = "x64-windows-static-md"
PACKAGES = [
    ("giflib", "6.1.3", "MIT"),
    ("sqlite3", "3.55.0", "blessing / public domain"),
    ("tesseract", "5.5.5", "Apache-2.0"),
    ("leptonica", "1.87.0#1", "BSD-style two-condition license"),
    ("libjpeg-turbo", "3.2.1#1", "BSD-3-Clause AND IJG"),
    ("libpng", "1.6.59#1", "libpng-2.0"),
    ("tiff", "4.7.2", "libtiff"),
    ("zlib", "1.4", "Zlib"),
    ("openjpeg", "2.5.4", "BSD-2-Clause"),
    ("libwebp", "1.6.0#3", "BSD-3-Clause"),
]


def collect_notices(installed_root: Path, output_dir: Path) -> dict[str, Any]:
    installed_root = installed_root.resolve()
    if not installed_root.exists():
        raise FileNotFoundError(f"vcpkg installed root does not exist: {installed_root}")
    output_dir.mkdir(parents=True, exist_ok=True)
    rows = []
    for name, version, license_id in PACKAGES:
        candidates = [
            path for path in installed_root.rglob("copyright")
            if path.is_file() and path.parent.name.lower() == name.lower()
        ]
        candidates.sort(key=lambda path: ("x64-windows-static-md" not in path.parts, len(path.parts)))
        if candidates:
            source = candidates[0]
            target = output_dir / f"{name}.txt"
            shutil.copyfile(source, target)
            rows.append({
                "name": name,
                "version": version,
                "license": license_id,
                "noticeStatus": "PRESENT",
                "noticeFile": target.name,
                "sourceRelativePath": source.relative_to(installed_root).as_posix()
                if source.is_relative_to(installed_root) else source.name,
            })
        else:
            rows.append({
                "name": name,
                "version": version,
                "license": license_id,
                "noticeStatus": "MISSING",
                "noticeFile": None,
                "sourceRelativePath": None,
            })
    return {
        "schemaVersion": 1,
        "generatedAtUtc": datetime.now(timezone.utc).isoformat(),
        "vcpkgBaseline": VCPKG_BASELINE,
        "triplet": TRIPLET,
        "packages": rows,
        "noticeCount": sum(row["noticeStatus"] == "PRESENT" for row in rows),
        "missingNotices": [row["name"] for row in rows if row["noticeStatus"] != "PRESENT"],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Copy vcpkg runtime dependency copyright notices into the package.")
    parser.add_argument("--installed-root", required=True)
    parser.add_argument("--output-dir", required=True)
    parser.add_argument("--inventory-output", required=True)
    args = parser.parse_args()
    try:
        inventory = collect_notices(Path(args.installed_root), Path(args.output_dir))
        out = Path(args.inventory_output)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(inventory, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    except Exception as exc:
        print(f"ERROR: cannot collect vcpkg notices: {exc}", file=sys.stderr)
        return 2
    print(f"Collected {inventory['noticeCount']}/{len(inventory['packages'])} vcpkg notices.")
    if inventory["missingNotices"]:
        print("Missing notices: " + ", ".join(inventory["missingNotices"]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
