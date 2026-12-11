from __future__ import annotations

import json
import statistics
import sys
import tempfile
import time
import sqlite3
from pathlib import Path

from iep.db import Database


def _measure(db: Database, query: str, repeats: int, use_fts: bool) -> tuple[list[float], int]:
    previous = db._fts_available
    db._fts_available = bool(use_fts and previous)
    samples = []
    found = []
    try:
        for _ in range(max(5, int(repeats))):
            started = time.perf_counter()
            found = db.search_ocr(query, limit=5000)
            samples.append((time.perf_counter() - started) * 1000)
    finally:
        db._fts_available = previous
    return samples, len(found)


def _percentile95(samples: list[float]) -> float:
    ordered = sorted(samples)
    return ordered[min(len(ordered) - 1, max(0, int((len(ordered) * 0.95 + 0.999999)) - 1))]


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
        fts_samples, fts_count = _measure(db, "invoice needle", repeats, use_fts=True)
        like_samples, like_count = _measure(db, "invoice needle", repeats, use_fts=False)
        fts_median = statistics.median(fts_samples)
        like_median = statistics.median(like_samples)
        return {
            "benchmark": "IEP local OCR search",
            "catalogue_rows": int(count),
            "query": "invoice needle",
            "fts5_available": bool(db._fts_available),
            "fts_result_count": fts_count,
            "like_result_count": like_count,
            "repeats_per_mode": len(fts_samples),
            "fts_median_ms": round(fts_median, 3),
            "fts_p95_ms": round(_percentile95(fts_samples), 3),
            "like_median_ms": round(like_median, 3),
            "like_p95_ms": round(_percentile95(like_samples), 3),
            "like_to_fts_speedup": round(like_median / fts_median, 2) if db._fts_available and fts_median > 0 else None,
            "sqlite_version": sqlite3.sqlite_version,
        }


if __name__ == "__main__":
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("OCR_BENCHMARK.json")
    report = run_benchmark()
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))
