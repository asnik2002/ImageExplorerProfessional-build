"""Pure album transfer, category and perceptual-search helpers."""
from __future__ import annotations

import os
import shutil
from pathlib import Path
from typing import Any, Iterable

from .analysis_tools import HASH_BITS


CATEGORY_CHOICES = (
    ("", "Все категории", "All categories"),
    ("documents", "Документы", "Documents"),
    ("receipts", "Чеки и счета", "Receipts and invoices"),
    ("portraits", "Портреты", "Portraits"),
    ("people", "Люди", "People"),
    ("animals", "Животные", "Animals"),
    ("vehicles", "Транспорт", "Vehicles"),
    ("landscapes", "Пейзажи", "Landscapes"),
    ("interiors", "Интерьеры", "Interiors"),
    ("screenshots", "Скриншоты", "Screenshots"),
    ("drawings", "Чертежи и схемы", "Drawings and diagrams"),
    ("food", "Еда", "Food"),
    ("tables", "Таблицы", "Tables"),
    ("codes", "QR и штрихкоды", "QR and barcodes"),
)


def category_query(category: str = "", text: str = "", extension: str = "", rating: str = "") -> str:
    """Build a query using the existing parameterized library-search grammar."""
    parts = [text.strip()] if text and text.strip() else []
    if category:
        parts.append(f"tag:category:{category}")
    if extension:
        parts.append(f"ext:{extension.lstrip('.').lower()}")
    if rating:
        parts.append(f"rating:{rating}")
    return " ".join(parts)


def categories_from_recognition(result: dict[str, Any]) -> tuple[str, ...]:
    """Map explicit local OCR/OpenCV detections to conservative category tags."""
    tags = [str(value).casefold() for value in result.get("tags", [])]
    options = result.get("options", {}) or {}
    ocr_text = str(result.get("text") or "")
    text = ocr_text.casefold()
    categories: list[str] = []
    if options.get("documents") and any("документ/лист" in tag for tag in tags):
        categories.append("documents")
    if options.get("faces") and any("лица:" in tag for tag in tags):
        categories.append("portraits")
    if options.get("people") and any("люди:" in tag for tag in tags):
        categories.append("people")
    if options.get("tables") and any("табличная сетка" in tag for tag in tags):
        categories.append("tables")
    if options.get("qr") and any(tag.startswith("qr:") for tag in tags):
        categories.append("codes")
    if options.get("barcode") and any("штрихкод:" in tag for tag in tags):
        categories.append("codes")
    strong_receipt_terms = ("кассовый чек", "приходный кассовый", "receipt", "tax invoice")
    supporting_receipt_terms = ("итого", "сумма к оплате", "инн", "subtotal", "total due")
    receipt_detected = any(term in text for term in strong_receipt_terms) or sum(term in text for term in supporting_receipt_terms) >= 2
    if ocr_text.strip() and receipt_detected:
        categories.append("receipts")
        if "documents" not in categories:
            categories.append("documents")
    return tuple(dict.fromkeys(categories))


def find_similar_to_asset(reference: dict[str, Any], assets: Iterable[dict[str, Any]], threshold: int = 88) -> list[dict[str, Any]]:
    """Find direct pHash matches for one reference image, ordered by similarity."""
    threshold = max(50, min(99, int(threshold)))
    ref_hash = reference.get("phash")
    if not ref_hash:
        raise ValueError("У текущего изображения нет pHash. Повторно просканируйте файл.")
    try:
        ref_value = int(str(ref_hash), 16)
    except (TypeError, ValueError):
        raise ValueError("Перцептивный хеш текущего изображения повреждён.")
    max_distance = int((100 - threshold) * HASH_BITS / 100)
    ref_id = reference.get("id")
    matches: list[dict[str, Any]] = []
    for asset in assets:
        if ref_id is not None and asset.get("id") == ref_id:
            continue
        value = asset.get("phash")
        if not value:
            continue
        try:
            distance = (ref_value ^ int(str(value), 16)).bit_count()
        except (TypeError, ValueError):
            continue
        if distance <= max_distance:
            item = dict(asset)
            item["similarity"] = round((1 - distance / HASH_BITS) * 100, 1)
            item["hash_distance"] = distance
            matches.append(item)
    matches.sort(key=lambda item: (-item["similarity"], item.get("name", "").casefold(), item.get("path", "")))
    return matches


def unique_destination_path(folder: str | Path, filename: str) -> Path:
    folder = Path(folder)
    source_name = Path(filename)
    candidate = folder / source_name.name
    if not candidate.exists():
        return candidate
    for index in range(1, 100000):
        candidate = folder / f"{source_name.stem}_копия_{index}{source_name.suffix}"
        if not candidate.exists():
            return candidate
    raise FileExistsError("Не удалось подобрать свободное имя файла.")


def transfer_file(source: str | Path, target_folder: str | Path, move: bool = False) -> Path:
    source = Path(source)
    target_folder = Path(target_folder)
    if not source.is_file():
        raise FileNotFoundError(f"Исходное изображение не найдено: {source}")
    if not target_folder.is_dir():
        raise NotADirectoryError(f"Папка назначения недоступна: {target_folder}")
    if move and source.resolve().parent == target_folder.resolve():
        raise ValueError("Файл уже находится в выбранной папке.")
    source_size = source.stat().st_size
    for _ in range(1000):
        target = unique_destination_path(target_folder, source.name)
        try:
            if move:
                try:
                    os.link(source, target)
                except OSError:
                    with source.open("rb") as input_file, target.open("xb") as output_file:
                        shutil.copyfileobj(input_file, output_file, length=1024 * 1024)
                    shutil.copystat(source, target)
                source.unlink()
            else:
                with source.open("rb") as input_file, target.open("xb") as output_file:
                    shutil.copyfileobj(input_file, output_file, length=1024 * 1024)
                shutil.copystat(source, target)
            if not target.is_file() or target.stat().st_size != source_size:
                raise OSError("Файл назначения не прошёл проверку размера после операции.")
            return target
        except FileExistsError:
            continue
        except Exception:
            try:
                if move and target.exists() and not source.exists():
                    source.parent.mkdir(parents=True, exist_ok=True)
                    shutil.move(str(target), str(source))
                elif target.exists():
                    target.unlink()
            except OSError:
                pass
            raise
    raise FileExistsError("Не удалось подобрать свободное имя файла.")

def create_album_folder(parent: str | Path, name: str) -> Path:
    parent = Path(parent)
    name = str(name or "").strip()
    if not parent.is_dir():
        raise NotADirectoryError(f"Родительская папка недоступна: {parent}")
    if not name or name in {".", ".."}:
        raise ValueError("Введите непустое имя новой папки.")
    if any(char in name for char in '<>:"/\\|?*') or name.endswith((".", " ")):
        raise ValueError("Имя папки содержит недопустимые для Windows символы.")
    reserved = {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)), *(f"LPT{i}" for i in range(1, 10))}
    if name.split(".", 1)[0].upper() in reserved:
        raise ValueError("Это имя зарезервировано Windows и не может быть именем папки.")
    target = parent / name
    target.mkdir(parents=False, exist_ok=False)
    return target
