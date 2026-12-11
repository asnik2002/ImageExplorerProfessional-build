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
    # Confidence-weighted alphanumeric evidence; short low-confidence noise cannot dominate.
    evidence=sum(min(20,sum(c.isalnum() for c in word["text"]))*(max(0.0,word["confidence"]-30)/70)**2 for word in regions)
    metrics["score"]=round(evidence+metrics["mean_confidence"]*0.05,4)
    return text, regions, metrics


def _variants(image: Image.Image) -> list[tuple[str, Image.Image]]:
    gray = ImageOps.grayscale(image)
    contrast = ImageOps.autocontrast(gray)
    sharpened = ImageEnhance.Sharpness(contrast).enhance(1.8)
    threshold = contrast.point(lambda value: 255 if value >= 170 else 0)
    from PIL import ImageFilter
    adaptive=contrast.filter(ImageFilter.MedianFilter(3))
    return [
        ("original-gray", gray),
        ("autocontrast", contrast),
        ("sharpened", sharpened),
        ("threshold-170", threshold),
        ("denoise-median",adaptive),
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
    It scores confidence-weighted alphanumeric evidence, then confidence and word count.
    This is a useful unsupervised proxy, not a substitute for an OCR ground-truth benchmark.
    """
    if tesseract_module is None:
        try:
            tesseract_module = silent_tesseract(cancel_event)
        except Exception as exc:
            raise OcrUnavailableError(f"pytesseract недоступен: {exc}") from exc
    try:
        if hasattr(tesseract_module, "pytesseract"):
            configure_tesseract(tesseract_module)
            available = set(tesseract_module.get_languages(config=""))
            missing = set(language.split("+")) - available
            if missing: raise RuntimeError("Отсутствуют языки: " + ", ".join(sorted(missing)))
        if isinstance(tesseract_module, SilentTesseract):
            missing=set(language.split("+"))-set(tesseract_module.get_languages())
            if missing: raise RuntimeError("Отсутствуют языки: "+", ".join(sorted(missing)))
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
    trials = [(name, candidate, page_mode) for page_mode in psm_values for name, candidate in candidates]
    trials = trials[:max(1, int(max_variants))]
    results: list[dict[str, Any]] = []

    for index, (variant_name, candidate, page_mode) in enumerate(trials, 1):
        if cancel_event is not None and cancel_event.is_set():
            break
        config = f"--oem 3 --psm {int(page_mode)}"
        if progress: progress(index-1,len(trials),variant_name,{"phase":"running"})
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
            if cancel_event is not None and cancel_event.is_set(): break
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
            result["metrics"]["score"],
            result["metrics"]["mean_confidence"],
            result["metrics"]["words"],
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
        "cancelled": bool(cancel_event and cancel_event.is_set()),
    }


def result_to_plain_text(result: dict[str, Any]) -> str:
    return str(result.get("text", "")).strip()

class SilentTesseract:
    """Direct, console-free Tesseract adapter with cancellable child process."""
    class Output:
        DICT="dict"
    def __init__(self, executable, cancel_event=None):
        self.executable=executable; self.cancel_event=cancel_event
    def _run(self,args,timeout=45):
        import subprocess, os, time
        flags=subprocess.CREATE_NO_WINDOW if os.name=="nt" else 0
        with subprocess.Popen([self.executable,*args],stdout=subprocess.PIPE,stderr=subprocess.PIPE,creationflags=flags) as p:
            deadline=time.monotonic()+timeout
            while True:
                try:
                    out,err=p.communicate(timeout=.2);break
                except subprocess.TimeoutExpired:
                    if (self.cancel_event and self.cancel_event.is_set()) or time.monotonic()>deadline:
                        p.kill();p.communicate();raise RuntimeError("Распознавание отменено или истёк тайм-аут")
            if p.returncode:raise RuntimeError(err.decode("utf-8","replace"))
            return out.decode("utf-8","replace")
    def get_languages(self,config=""):
        return self._run(["--list-langs"]).splitlines()[1:]
    def get_tesseract_version(self):return self._run(["--version"]).splitlines()[0]
    def image_to_data(self,image,lang,config,output_type,**kwargs):
        import tempfile,csv,shlex,io
        with tempfile.TemporaryDirectory() as tmp:
            source=Path(tmp)/"input.png";image.save(source)
            base=Path(tmp)/"result"
            self._run([str(source),str(base),"-l",lang,*shlex.split(config),"-c","tessedit_create_tsv=1"])
            result=base.with_suffix(".tsv")
            if not result.is_file():raise RuntimeError("Tesseract не создал TSV")
            text=result.read_text(encoding="utf-8-sig")
        reader=csv.DictReader(io.StringIO(text),delimiter="\t",quoting=csv.QUOTE_NONE)
        result={k:[] for k in (reader.fieldnames or [])}
        for row in reader:
            for key in result:result[key].append(row.get(key) or "")
        return result

def silent_tesseract(cancel_event=None):
    import pytesseract
    executable=configure_tesseract(pytesseract)
    if not executable: raise OcrUnavailableError("Tesseract не найден.")
    return SilentTesseract(executable,cancel_event)
