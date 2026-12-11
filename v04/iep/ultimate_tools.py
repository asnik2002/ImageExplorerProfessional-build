"""Additive tools for IEP 0.4.1; no original image is modified."""
from pathlib import Path
from PIL import Image, ImageOps, ImageFilter, ImageEnhance
import os, shutil, sys

FORMATS = {
    "ORIGINAL": "Сохранение исходного формата (только первый кадр).",
    "JPEG": "Фотографии, небольшой размер; сжатие с потерями, без прозрачности.",
    "PNG": "Схемы и скриншоты; без потерь, прозрачность.",
    "WEBP": "Компактные изображения для сайта; прозрачность; в этой операции один кадр.",
    "TIFF": "Печать и архив; большой размер; в этой операции одна страница.",
    "BMP": "Простой растровый формат; большой размер, обычно без сжатия.",
    "GIF": "До 256 цветов на кадр; при конвертации создаётся только один кадр.",
    "ICO": "Значки Windows; размеры ограничены кодировщиком.",
    "PDF": "Документ для печати; растровая страница, не редактируемый текст.",
    "JPEG2000": "Сжатие изображений; поддержка зависит от кодека.",
    "AVIF": "Современное эффективное сжатие; поддержка зависит от кодека.",
}
FILTERS = {
    "Автоуровни": ("Растягивает диапазон яркости; может усилить шум.", lambda x: ImageOps.autocontrast(x)),
    "Эквализация": ("Выравнивает гистограмму; возможны неестественные цвета.", ImageOps.equalize),
    "Негатив": ("Инвертирует цвета; полезно для просмотра негатива.", ImageOps.invert),
    "Сепия": ("Добавляет тёплый оттенок.", lambda x: ImageOps.colorize(ImageOps.grayscale(x), "#302015", "#fff0d0")),
    "Медианный фильтр": ("Уменьшает точечный шум, может сгладить мелкие детали.", lambda x: x.filter(ImageFilter.MedianFilter(3))),
    "Резкие контуры": ("Подчёркивает границы; может усилить шум.", lambda x: x.filter(ImageFilter.UnsharpMask(2, 150, 3))),
    "Тиснение": ("Имитирует рельеф.", lambda x: x.filter(ImageFilter.EMBOSS)),
    "Поиск границ": ("Показывает контуры объектов.", lambda x: x.filter(ImageFilter.FIND_EDGES)),
    "Сглаживание": ("Смягчает мелкие детали.", lambda x: x.filter(ImageFilter.SMOOTH_MORE)),
    "Контур": ("Стилизует изображение под контурный рисунок.", lambda x: x.filter(ImageFilter.CONTOUR)),
    "Постеризация": ("Уменьшает число оттенков до 16 на канал.", lambda x: ImageOps.posterize(x, 4)),
    "Соляризация": ("Инверсия ярких областей.", lambda x: ImageOps.solarize(x, 128)),
    "Детализация": ("Акцент на мелких деталях.", lambda x: x.filter(ImageFilter.DETAIL)),
    "Пикселизация": ("Укрупняет пиксели по всему изображению, не гарантирует анонимность.", lambda x: x.resize((max(1,x.width//12),max(1,x.height//12)), Image.Resampling.BOX).resize(x.size, Image.Resampling.NEAREST)),
}
def apply_filters(image, names):
    alpha = image.getchannel("A") if "A" in image.getbands() else None
    out = image.convert("RGB")
    for name in names:
        out = FILTERS[name][1](out).convert("RGB")
    if alpha is not None: out.putalpha(alpha)
    return out

def reference_matches(assets, reference, threshold=88):
    from .analysis_tools import HASH_BITS, _public_asset
    threshold = max(50,min(99,int(threshold)))
    try: value = int(reference["phash"],16)
    except (KeyError,TypeError,ValueError): raise ValueError("У выбранного изображения нет pHash; выполните сканирование.")
    hits = []
    for asset in assets:
        if asset.get("id")==reference.get("id"): continue
        try: distance = (value ^ int(asset["phash"],16)).bit_count()
        except (KeyError,TypeError,ValueError): continue
        similarity = 100*(1-distance/HASH_BITS)
        if similarity >= threshold: hits.append((similarity,asset))
    hits.sort(key=lambda pair: -pair[0])
    groups=[]
    if hits:
        items=[dict(_public_asset(reference), similarity=100.0)]+[dict(_public_asset(a), similarity=round(s,1)) for s,a in hits]
        groups=[dict(key=f"reference-{reference['id']}",type="similar",similarity=round(hits[-1][0],1),count=len(items),items=items)]
    return dict(groups=groups,group_count=len(groups),similar_files=sum(g["count"] for g in groups),algorithm="Direct pHash reference (no chaining)",threshold=threshold)

def compose_images(paths, output, columns, gap=8, cell=512, background="#ffffff"):
    if not 2 <= len(paths) <= 200: raise ValueError("Выберите от 2 до 200 изображений.")
    columns=max(1,min(int(columns),len(paths)))
    cell=max(64,min(2048,int(cell))); gap=max(0,min(100,int(gap)))
    rows=(len(paths)+columns-1)//columns
    width=columns*cell+(columns-1)*gap; height=rows*cell+(rows-1)*gap
    if width*height>40_000_000: raise ValueError("Слишком большой коллаж: уменьшите размер ячейки или число файлов.")
    target=Path(output)
    if target.exists(): raise FileExistsError("Выберите новое имя файла.")
    if any(target.resolve()==Path(p).resolve() for p in paths): raise ValueError("Нельзя заменять оригиналы.")
    canvas=Image.new("RGB",(width,height),background)
    for i,path in enumerate(paths):
        with Image.open(path) as original:
            image=ImageOps.exif_transpose(original).convert("RGBA")
            image.thumbnail((cell,cell),Image.Resampling.LANCZOS)
        row,col=divmod(i,columns)
        canvas.paste(image,(col*(cell+gap)+(cell-image.width)//2,row*(cell+gap)+(cell-image.height)//2),image)
    with target.open("xb") as file: canvas.save(file,format="PNG")
    return canvas.size

def configure_tesseract(module):
    """Resolve the bundled engine first, then explicit/local installed executable."""
    candidates = [Path(getattr(sys,"_MEIPASS",Path(__file__).resolve().parents[1]))/"ocr_runtime"/"tesseract.exe"]
    explicit=os.environ.get("IEP_TESSERACT_EXE")
    if explicit: candidates.insert(0,Path(explicit))
    for key in ("ProgramFiles","ProgramFiles(x86)","LOCALAPPDATA"):
        if os.environ.get(key): candidates.append(Path(os.environ[key])/"Tesseract-OCR"/"tesseract.exe")
    found=shutil.which("tesseract")
    if found: candidates.append(Path(found))
    for candidate in candidates:
        if candidate.is_file():
            module.pytesseract.tesseract_cmd=str(candidate)
            data=candidate.parent/"tessdata"
            if data.is_dir(): os.environ["TESSDATA_PREFIX"]=str(data)
            return str(candidate)
    return None
