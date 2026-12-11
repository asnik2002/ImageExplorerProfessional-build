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
    if width*height>40_000_000:raise ValueError("Контактный лист превышает 40 Мп; уменьшите размер или количество фото.")
    target=Path(output_path)
    if any(target.resolve()==Path(p).resolve() for p in paths):raise ValueError("Нельзя заменять исходное изображение.")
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
                    label = label[:-2] + "…" if len(label) > 2 else label[:-1]
                tx = spacing + col * (thumb_width + spacing)
                ty = spacing + row * (cell_height + spacing) + thumb_height + 3
                draw.text((tx, ty), label, font=font, fill="#f1f5f9")
            succeeded.append(str(path))
        except Exception as exc:
            errors.append({"path": str(path), "error": str(exc)})
    target = Path(output_path)
    target.parent.mkdir(parents=True, exist_ok=True)
    from io import BytesIO
    from .pro_media import write_new
    fmt=Image.registered_extensions().get(target.suffix.lower())
    if fmt not in ("PNG","JPEG","PDF"):raise ValueError("Выберите PNG, JPEG или PDF.")
    buf=BytesIO();sheet.save(buf,format=fmt);write_new(target,buf.getvalue())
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
            from .pro_media import encode_frames, compression_candidate, FORMAT_SUFFIX, write_new, register_formats
            register_formats()
            def transform(image):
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
                return image
            with Image.open(source) as opened:
                source_format=opened.format
            actual_fmt=source_format if fmt=="ORIGINAL" else fmt
            suffix=source.suffix.lower() if fmt=="ORIGINAL" else FORMAT_SUFFIX.get(fmt,"."+fmt.lower())
            name = template.format(name=source.stem,index=index,ext=source.suffix.lstrip("."))
            safe_name = "".join(ch for ch in name if ch not in '<>:"/\\|?*').strip(" .") or f"image_{index}"
            target=_unique_target(output,safe_name,suffix)
            if options.get("max_kb"):
                if any((width,height,rotate,watermark,options.get("flip_h"),options.get("flip_v"),options.get("autocontrast"),options.get("grayscale"))):
                    raise ValueError("Для целевого размера отключите дополнительные геометрические/цветовые операции.")
                candidate=compression_candidate(source,actual_fmt,quality,options["max_kb"],100,options.get("allow_resize",False),options.get("lossless",False),options.get("preserve_exif",True),options.get("keep_frames",True))
                if not candidate["meets_target"]:raise ValueError("Не удалось уложиться в заданный размер без изменения ограничений качества.")
                data=candidate["data"]
            else:
                data,_,_,_=encode_frames(source,actual_fmt,transform,quality,options.get("preserve_exif",True),options.get("keep_frames",True),options.get("lossless",False))
            write_new(target,data)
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


def apply_color_adjustments(image: Image.Image, options: dict[str, Any]) -> Image.Image:
    result = image.convert("RGB").copy()
    brightness = max(0, min(300, int(options.get("brightness", 100)))) / 100.0
    contrast = max(0, min(300, int(options.get("contrast", 100)))) / 100.0
    saturation = max(0, min(300, int(options.get("saturation", 100)))) / 100.0
    sharpness = max(0, min(300, int(options.get("sharpness", 100)))) / 100.0
    gamma = max(25, min(300, int(options.get("gamma", 100)))) / 100.0
    exposure = max(-300, min(300, int(options.get("exposure", 0)))) / 100.0
    temperature = max(-100, min(100, int(options.get("temperature", 0))))
    result = ImageEnhance.Brightness(result).enhance(brightness * (2.0 ** exposure))
    result = ImageEnhance.Contrast(result).enhance(contrast)
    result = ImageEnhance.Color(result).enhance(saturation)
    if abs(gamma - 1.0) > 0.001:
        lut = [max(0, min(255, int(round(255 * ((value / 255.0) ** (1.0 / gamma)))))) for value in range(256)]
        result = result.point(lut * 3)
    if temperature:
        red, green, blue = result.split()
        red_gain = 1.0 + temperature / 200.0
        blue_gain = 1.0 - temperature / 200.0
        red = red.point([max(0, min(255, int(value * red_gain))) for value in range(256)])
        blue = blue.point([max(0, min(255, int(value * blue_gain))) for value in range(256)])
        result = Image.merge("RGB", (red, green, blue))
    result = ImageEnhance.Sharpness(result).enhance(sharpness)
    return result


EXIF_EDITABLE_TAGS = {
    "description": 270,
    "software": 305,
    "datetime": 306,
    "artist": 315,
    "copyright": 33432,
}


def read_exif_fields(path: str | Path) -> dict[str, str]:
    with Image.open(path) as image:
        exif = image.getexif()
        return {name: str(exif.get(tag, "")) for name, tag in EXIF_EDITABLE_TAGS.items()}


def write_exif_copy(
    source_path: str | Path,
    output_path: str | Path,
    fields: dict[str, str],
) -> str:
    source = Path(source_path)
    target = Path(output_path)
    if target.resolve() == source.resolve():
        raise ValueError("Запись поверх оригинала запрещена.")
    supported = {".jpg", ".jpeg", ".tif", ".tiff", ".png", ".webp"}
    if source.suffix.lower() not in supported:
        raise ValueError(f"Формат {source.suffix} не поддерживает эту операцию в текущем EXIF-редакторе.")
    with Image.open(source) as opened:
        image = ImageOps.exif_transpose(opened).copy()
        exif = opened.getexif()
    for name, tag in EXIF_EDITABLE_TAGS.items():
        value = str(fields.get(name, "")).strip()
        if value:
            exif[tag] = value
        elif tag in exif:
            del exif[tag]
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.exists():
        target = _unique_target(target.parent, target.stem, target.suffix)
    kwargs = {"exif": exif.tobytes()}
    if target.suffix.lower() in (".jpg", ".jpeg"):
        image = image.convert("RGB")
        kwargs["quality"] = 95
    image.save(target, **kwargs)
    return str(target)


def histogram_channels(image: Image.Image) -> dict[str, list[int]]:
    rgb = image.convert("RGB")
    hist = rgb.histogram()
    return {
        "red": hist[0:256],
        "green": hist[256:512],
        "blue": hist[512:768],
    }
