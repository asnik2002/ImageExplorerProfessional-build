"""Measure catalogue queries and thumbnail decoding, independently of desktop UI latency."""
import json
import platform
import statistics
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image
from iep.db import Database
from iep.image_engine import _phash_single
from iep.fast_hash import fingerprint
from iep.workflow_tools import format_probe


def median_ms(action):
    samples = []
    for _ in range(7):
        start = time.perf_counter()
        action()
        samples.append((time.perf_counter() - start) * 1000)
    return round(statistics.median(samples), 2)


def measure(root):
    db = Database(root / "bench.sqlite")
    with db.connection() as connection:
        connection.executemany(
            "INSERT INTO assets (path,root,name,extension,size,format) VALUES (?, ?, ?, ?, ?, ?)",
            ((f"/bench/{i}.jpg", "/bench", f"Фото {i}", ".jpg", 40000 + i, "JPEG") for i in range(10000)),
        )
    pages = db.list_assets(limit=200)
    assert len(pages) == 200
    paths = []
    for i in range(1000):
        path = root / f"thumb-{i}.jpg"
        Image.new("RGB", (256, 192), (i % 251, 25, 70)).save(path)
        paths.append(path)
    start = time.perf_counter()
    for path in paths:
        with Image.open(path) as image:
            image.thumbnail((128, 128))
    decode_ms = round((time.perf_counter() - start) * 1000, 2)
    with Image.open(paths[199]) as sample:
        assert fingerprint(sample) == _phash_single(sample)
        old_hash_ms = median_ms(lambda: _phash_single(sample))
        new_hash_ms = median_ms(lambda: fingerprint(sample))
    return {
        "platform": platform.platform(),
        "synthetic_catalog_size": 10000,
        "first_200_median_ms": median_ms(lambda: db.list_assets(limit=200)),
        "filtered_page_median_ms": median_ms(lambda: db.list_assets(search="Фото ext:jpg size>45kb", limit=200)),
        "thumbnail_decode_1000_ms": decode_ms,
        "legacy_single_orientation_hash_ms": old_hash_ms,
        "optimized_single_orientation_hash_ms": new_hash_ms,
        "codecs": format_probe(root / "codecs"),
    }


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        data = measure(Path(directory))
    Path(sys.argv[1]).write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")
