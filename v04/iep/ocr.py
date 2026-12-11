from __future__ import annotations

from collections import defaultdict
from pathlib import Path
from statistics import mean
from typing import Any
import threading
import time
from .ultimate_tools import configure_tesseract

from PIL import Image, ImageEnhance, ImageFilter, ImageOps


class OcrUnavailableError(RuntimeError):
    """Raised when the Python wrapper or the Tesseract executable is unavailable."""


def _normalise_tesseract_data(data: dict[str, Any]) -> tuple[str, list[dict[str, Any]], dict[str, Any]]:
    grouped: dict[tuple[int, int, int], list[dict[str, Any]]] = defaultdict(list)
    regions: list[dict[str, Any]] = []
    count = len(data.get("text", []))
    for i in range(count):
        word = str(data["text"][i]).strip()
        if not word:
            continue
        try:
            confidence = float(data.get("conf", ["-1"] * count)[i])
        except (TypeError, ValueError, IndexError):
            confidence = -1.0
        if confidence < 0:
            continue
        item = {
            "text": word,
            "confidence": round(confidence, 2),
            "left": int(data.get("left", [0] * count)[i]),
            "top": int(data.get("top", [0] * count)[i]),
            "width": int(data.get("width", [0] * count)[i]),
            "height": int(data.get("height", [0] * count)[i]),
            "block_num": int(data.get("block_num", [0] * count)[i]),
            "par_num": int(data.get("par_num", [0] * count)[i]),
            "line_num": int(data.get("line_num", [0] * count)[i]),
            "word_num": int(data.get("word_num", [0] * count)[i]),
        }
        regions.append(item)
        grouped[(item["block_num"], item["par_num"], item["line_num"])].append(item)

    lines = []
    for key in sorted(grouped):
        words = grouped[key]
        lines.append(" ".join(x["text"] for x in words))
    text = "\n".join(lines)
    metrics = {
        "words": len(regions),
        "lines": len(lines),
        "blocks": len({x["block_num"] for x in regions}),
        "mean_confidence": round(mean([x["confidence"] for x in regions]), 2) if regions else 0.0,
    }
    metrics["score"] = round(metrics["words"] * 1000 + metrics["lines"] * 10 + metrics["mean_confidence"], 2)
    return text, regions, metrics


def _variants(image: Image.Image) -> list[tuple[str, Image.Image]]:
    gray = ImageOps.grayscale(image)
    contrast = ImageOps.autocontrast(gray)
    sharpened = ImageEnhance.Sharpness(contrast).enhance(1.8)
    threshold = contrast.point(lambda value: 255 if value >= 170 else 0)
    return [
        ("original-gray", gray),
        ("autocontrast", contrast),
        ("sharpened", sharpened),
        ("threshold-170", threshold),
    ]


def recognize_image(
    path: str | Path,
    *,
    language: str = "rus+eng",
    psm: int = 6,
    auto_tune: bool = False,
    cancel_event: threading.Event | None = None,
    progress=None,
    max_variants: int = 12,
    tesseract_module=None,
) -> dict[str, Any]:
    """Run local Tesseract OCR and return text, word boxes, confidence and tuning metrics.

    Auto-tune is a deterministic search over preprocessing variants and PSM values.
    It maximises detected word count, using line count and mean confidence as tie-breakers.
    This is a useful unsupervised proxy, not a substitute for an OCR ground-truth benchmark.
    """
    if tesseract_module is None:
        try:
            import pytesseract as tesseract_module
        except Exception as exc:
            raise OcrUnavailableError(f"pytesseract недоступен: {exc}") from exc
    try:
        if hasattr(tesseract_module, "pytesseract"):
            configure_tesseract(tesseract_module)
            available = set(tesseract_module.get_languages(config=""))
            missing = set(language.split("+")) - available
            if missing: raise RuntimeError("Отсутствуют языки: " + ", ".join(sorted(missing)))
        version = str(tesseract_module.get_tesseract_version())
    except Exception as exc:
        raise OcrUnavailableError(
            "Не найден исполняемый файл Tesseract OCR или он недоступен. "
            f"Проверьте Tesseract и языковые данные rus/eng. Подробности: {exc}"
        ) from exc

    source_path = Path(path)
    with Image.open(source_path) as original:
        image = ImageOps.exif_transpose(original).convert("RGB")
    candidates = _variants(image) if auto_tune else [("original-gray", ImageOps.grayscale(image))]
    psm_values = [3, 6, 11, 12] if auto_tune else [int(psm)]
    trials = [(name, candidate, page_mode) for name, candidate in candidates for page_mode in psm_values]
    trials = trials[:max(1, int(max_variants))]
    results: list[dict[str, Any]] = []

    for index, (variant_name, candidate, page_mode) in enumerate(trials, 1):
        if cancel_event is not None and cancel_event.is_set():
            break
        config = f"--oem 3 --psm {int(page_mode)}"
        started = time.monotonic()
        try:
            data = tesseract_module.image_to_data(
                candidate,
                lang=language,
                config=config,
                output_type=tesseract_module.Output.DICT,
                **({"timeout": 45} if hasattr(tesseract_module, "pytesseract") else {}),
            )
        except Exception as exc:
            raise OcrUnavailableError(
                f"Tesseract не смог обработать файл «{source_path.name}» "
                f"(язык {language}, PSM {page_mode}): {exc}"
            ) from exc
        text, regions, metrics = _normalise_tesseract_data(data)
        metrics["seconds"] = round(time.monotonic()-started,3)
        metrics["characters"] = len(text)
        results.append({
            "variant": variant_name,
            "psm": int(page_mode),
            "config": config,
            "text": text,
            "regions": regions,
            "metrics": metrics,
        })
        if progress:
            progress(index, len(trials), variant_name, metrics)

    if not results:
        return {
            "path": str(source_path), "name": source_path.name, "engine": "Tesseract",
            "language": language, "text": "", "regions": [], "metrics": {
                "words": 0, "lines": 0, "blocks": 0, "mean_confidence": 0.0, "score": 0.0
            }, "best_config": {}, "trials": [], "cancelled": True,
        }

    best = max(
        results,
        key=lambda result: (
            result["metrics"]["words"],
            result["metrics"]["lines"],
            result["metrics"]["mean_confidence"],
        ),
    )
    return {
        "path": str(source_path),
        "name": source_path.name,
        "engine": f"Tesseract {version}",
        "language": language,
        "text": best["text"],
        "regions": best["regions"],
        "metrics": best["metrics"],
        "best_config": {
            "variant": best["variant"],
            "psm": best["psm"],
            "config": best["config"],
            "auto_tune": bool(auto_tune),
        },
        "trials": [
            {"variant": item["variant"], "psm": item["psm"], **item["metrics"]}
            for item in results
        ],
        "cancelled": False,
    }


def result_to_plain_text(result: dict[str, Any]) -> str:
    return str(result.get("text", "")).strip()
