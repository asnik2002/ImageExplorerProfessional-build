from __future__ import annotations

import json
import statistics
import sys
import tempfile
import time
import sqlite3
from pathlib import Path

from iep.db import Database


def run_benchmark(count: int = 10_000, repeats: int = 25) -> dict:
    with tempfile.TemporaryDirectory(prefix="iep-ocr-bench-") as tmp:
        db = Database(Path(tmp) / "benchmark.sqlite3")
        with db.connection() as conn:
            conn.executemany(
                "INSERT INTO assets(path,root,name,extension,size,mtime_ns,status) VALUES(?,?,?,?,?,?,?)",
                [
                    (f"/benchmark/{i:06}.jpg", "/benchmark", f"{i:06}.jpg", ".jpg", 1000, 1, "ok")
                    for i in range(count)
                ],
            )
            rows = []
            for i in range(count):
                text = (
                    f"Invoice needle document reference {i:06}"
                    if i % 100 == 0 else
                    f"Photograph description and OCR sample text {i:06}"
                )
                rows.append((i + 1, 1, "Tesseract", "eng", "{}", text, "{}"))
            conn.executemany(
                "INSERT INTO recognition_results(asset_id,source_mtime_ns,engine,language,options_json,text,metrics_json) VALUES(?,?,?,?,?,?,?)",
                rows,
            )
        samples = []
        found = []
        for _ in range(max(5, int(repeats))):
            started = time.perf_counter()
            result = db.search_ocr("invoice needle", limit=5000)
            samples.append((time.perf_counter() - started) * 1000)
            found = result
        ordered = sorted(samples)
        p95 = ordered[min(len(ordered) - 1, int(len(ordered) * 0.95))]
        return {
            "benchmark": "IEP local OCR search",
            "catalogue_rows": int(count),
            "query": "invoice needle",
            "fts5_available": bool(db._fts_available),
            "result_count": len(found),
            "repeats": len(samples),
            "median_ms": round(statistics.median(samples), 3),
            "p95_ms": round(p95, 3),
            "sqlite_version": sqlite3.sqlite_version,
        }


if __name__ == "__main__":
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("OCR_BENCHMARK.json")
    report = run_benchmark()
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))
