from __future__ import annotations

from pathlib import Path
from typing import Any, Callable
from PIL import Image, ImageOps, ImageDraw, ImageFont, ImageEnhance
import threading


def _unique_target(folder: Path, stem: str, suffix: str) -> Path:
    candidate = folder / f"{stem}{suffix}"
    index = 1
    while candidate.exists():
        candidate = folder / f"{stem}_{index}{suffix}"
        index += 1
    return candidate


def create_contact_sheet(
    paths: list[str | Path],
    output_path: str | Path,
    *,
    columns: int = 4,
    thumb_width: int = 240,
    thumb_height: int = 180,
    spacing: int = 16,
    show_labels: bool = True,
    background: str = "#20242d",
    font_size: int = 14,
) -> dict[str, Any]:
    if not paths:
        raise ValueError("Нет изображений для контактного листа.")
    columns = max(1, min(int(columns), 10))
    thumb_width = max(64, min(int(thumb_width), 1200))
    thumb_height = max(64, min(int(thumb_height), 1200))
    spacing = max(0, min(int(spacing), 100))
    label_height = max(22, int(font_size) + 10) if show_labels else 0
    cell_height = thumb_height + label_height
    rows = (len(paths) + columns - 1) // columns
    width = columns * thumb_width + (columns + 1) * spacing
    height = rows * cell_height + (rows + 1) * spacing
    sheet = Image.new("RGB", (width, height), background)
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("arial.ttf", int(font_size))
    except Exception:
        font = ImageFont.load_default()
    succeeded, errors = [], []
    for index, raw_path in enumerate(paths):
        path = Path(raw_path)
        try:
            with Image.open(path) as opened:
                image = ImageOps.exif_transpose(opened).convert("RGB")
                image.thumbnail((thumb_width, thumb_height), Image.Resampling.LANCZOS)
            row, col = divmod(index, columns)
            x = spacing + col * (thumb_width + spacing) + (thumb_width - image.width) // 2
            y = spacing + row * (cell_height + spacing) + (thumb_height - image.height) // 2
            sheet.paste(image, (x, y))
            if show_labels:
                label = path.name
                max_width = thumb_width
                while label and draw.textbbox((0, 0), label, font=font)[2] > max_width:
                    label = label[:-4] + "…" if len(label) > 4 else label[:-1]
                tx = spacing + col * (thumb_width + spacing)
                ty = spacing + row * (cell_height + spacing) + thumb_height + 3
                draw.text((tx, ty), label, font=font, fill="#f1f5f9")
            succeeded.append(str(path))
        except Exception as exc:
            errors.append({"path": str(path), "error": str(exc)})
    target = Path(output_path)
    target.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(target)
    return {"output": str(target), "width": width, "height": height, "created": len(succeeded), "errors": errors}


def process_batch(
    paths: list[str | Path],
    output_dir: str | Path,
    options: dict[str, Any],
    *,
    cancel_event: threading.Event | None = None,
    progress: Callable[[int, int, str, str], None] | None = None,
) -> dict[str, Any]:
    output = Path(output_dir)
    output.mkdir(parents=True, exist_ok=True)
    results, errors = [], []
    fmt = str(options.get("format", "ORIGINAL")).upper()
    quality = max(1, min(100, int(options.get("quality", 92))))
    width = max(0, int(options.get("width", 0)))
    height = max(0, int(options.get("height", 0)))
    rotate = int(options.get("rotate", 0)) % 360
    watermark = str(options.get("watermark", "")).strip()
    template = str(options.get("rename_template", "{name}_{index}"))
    for index, raw_path in enumerate(paths, 1):
        if cancel_event is not None and cancel_event.is_set():
            break
        source = Path(raw_path)
        try:
            with Image.open(source) as opened:
                image = ImageOps.exif_transpose(opened).copy()
                exif = opened.getexif()
            if rotate:
                image = image.rotate(-rotate, expand=True)
            if options.get("flip_h"):
                image = ImageOps.mirror(image)
            if options.get("flip_v"):
                image = ImageOps.flip(image)
            if width or height:
                bound_w = width or image.width
                bound_h = height or image.height
                image.thumbnail((bound_w, bound_h), Image.Resampling.LANCZOS)
            if options.get("autocontrast"):
                image = ImageOps.autocontrast(image.convert("RGB"))
            if options.get("grayscale"):
                image = ImageOps.grayscale(image)
            if watermark:
                if image.mode not in ("RGB", "RGBA"):
                    image = image.convert("RGBA")
                draw = ImageDraw.Draw(image)
                try:
                    font = ImageFont.truetype("arial.ttf", max(14, image.width // 45))
                except Exception:
                    font = ImageFont.load_default()
                bbox = draw.textbbox((0, 0), watermark, font=font)
                margin = max(8, image.width // 50)
                x = margin
                y = max(0, image.height - (bbox[3] - bbox[1]) - margin)
                draw.rectangle((x - 4, y - 3, x + bbox[2] + 4, y + bbox[3] - bbox[1] + 3), fill=(0, 0, 0, 120))
                draw.text((x, y), watermark, font=font, fill=(255, 255, 255, 230))
            if fmt == "ORIGINAL":
                suffix = source.suffix.lower() or ".png"
                save_format = None
            else:
                suffix = {"JPG": ".jpg", "JPEG": ".jpg", "PNG": ".png", "WEBP": ".webp", "TIFF": ".tif", "BMP": ".bmp"}.get(fmt, "." + fmt.lower())
                save_format = "JPEG" if fmt in ("JPG", "JPEG") else fmt
            name = template.format(name=source.stem, index=index, ext=source.suffix.lstrip("."))
            safe_name = "".join(ch for ch in name if ch not in '<>:"/\\|?*').strip(" .") or f"image_{index}"
            target = _unique_target(output, safe_name, suffix)
            save_kwargs = {}
            if save_format == "JPEG" or suffix.lower() in (".jpg", ".jpeg"):
                image = image.convert("RGB")
                if fmt in ("JPEG", "JPG"):
                    save_kwargs["quality"] = quality
            elif save_format == "WEBP":
                save_kwargs["quality"] = quality
            if options.get("preserve_exif") and exif and suffix.lower() in (".jpg", ".jpeg", ".tif", ".tiff", ".webp"):
                try:
                    save_kwargs["exif"] = exif.tobytes()
                except Exception:
                    pass
            image.save(target, format=save_format, **save_kwargs)
            results.append({"source": str(source), "output": str(target), "status": "ok"})
            if progress:
                progress(index, len(paths), source.name, "OK")
        except Exception as exc:
            errors.append({"source": str(source), "error": str(exc)})
            if progress:
                progress(index, len(paths), source.name, f"Ошибка: {exc}")
    return {
        "processed": len(results),
        "errors": errors,
        "cancelled": bool(cancel_event and cancel_event.is_set()),
        "results": results,
        "output_dir": str(output),
    }
