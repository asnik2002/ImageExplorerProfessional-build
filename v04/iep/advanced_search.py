"""Deterministic, offline natural-language and FTS query helpers."""
from __future__ import annotations
import re

_MONTHS = (
    ("январь", "январе", "января"), ("февраль", "феврале", "февраля"),
    ("март", "марте", "марта"), ("апрель", "апреле", "апреля"),
    ("май", "мае", "мая"), ("июнь", "июне", "июня"),
    ("июль", "июле", "июля"), ("август", "августе", "августа"),
    ("сентябрь", "сентябре", "сентября"), ("октябрь", "октябре", "октября"),
    ("ноябрь", "ноябре", "ноября"), ("декабрь", "декабре", "декабря"),
)
_MONTH_NUMBER = {form: number for number, forms in enumerate(_MONTHS, 1) for form in forms}

_CATEGORY_TERMS = {
    "документ": "documents", "документы": "documents", "документа": "documents",
    "документов": "documents", "договор": "documents", "договоры": "documents",
    "счет": "documents", "счёт": "documents", "счета": "documents",
    "чек": "receipts", "чеки": "receipts", "чека": "receipts", "чеков": "receipts",
    "квитанция": "receipts", "квитанции": "receipts", "квитанций": "receipts",
    "портрет": "portraits", "портреты": "portraits", "портретов": "portraits",
    "лицо": "portraits", "лица": "portraits", "лиц": "portraits",
    "человек": "people", "люди": "people", "людей": "people", "человека": "people",
    "животное": "animals", "животные": "animals", "животных": "animals", "животными": "animals",
    "собака": "animals", "собаки": "animals", "собак": "animals", "собаками": "animals", "dog": "animals", "dogs": "animals",
    "кошка": "animals", "кошки": "animals", "кошек": "animals", "кошками": "animals", "cat": "animals", "cats": "animals",
    "питомец": "animals", "питомцы": "animals", "питомцев": "animals", "питомцами": "animals",
    "машина": "vehicles", "машины": "vehicles", "автомобиль": "vehicles",
    "автомобили": "vehicles", "транспорт": "vehicles", "машин": "vehicles", "car": "vehicles", "cars": "vehicles",
    "пейзаж": "landscapes", "пейзажи": "landscapes", "природа": "landscapes",
    "горы": "landscapes", "море": "landscapes",
    "интерьер": "interiors", "интерьеры": "interiors", "комната": "interiors", "комнаты": "interiors",
    "скриншот": "screenshots", "скриншоты": "screenshots", "скриншотов": "screenshots",
    "чертеж": "drawings", "чертёж": "drawings", "чертежи": "drawings",
    "схема": "drawings", "схемы": "drawings", "чертежей": "drawings",
    "еда": "food", "блюдо": "food", "блюда": "food", "продукты": "food",
    "таблица": "tables", "таблицы": "tables", "таблиц": "tables",
    "qr": "codes", "qr-код": "codes", "qr-коды": "codes",
    "штрихкод": "codes", "штрихкоды": "codes", "штрихкодов": "codes",
    "document": "documents", "documents": "documents", "receipt": "receipts", "receipts": "receipts",
    "portrait": "portraits", "portraits": "portraits", "people": "people", "person": "people",
    "animal": "animals", "animals": "animals", "vehicle": "vehicles", "vehicles": "vehicles",
    "landscape": "landscapes", "landscapes": "landscapes", "interior": "interiors", "interiors": "interiors",
    "screenshot": "screenshots", "screenshots": "screenshots", "drawing": "drawings", "drawings": "drawings",
    "food": "food", "table": "tables", "tables": "tables", "barcode": "codes", "codes": "codes",
}


def query_tokens(value: str) -> list[str]:
    """Keep quoted values attached to optional field operators."""
    return re.findall(r'(?:[\w-]+:)?"[^"]*"|"[^"]*"|[^\s]+', value, flags=re.UNICODE)


def translate_local_query(query: str) -> str:
    """Translate common Russian/English requests into local-index operators."""
    original = str(query or "").strip()
    if not original:
        return original
    phrase = re.sub(
        r"^(?:найди|покажи|ищи|find|show|search(?:\s+for)?)\s+",
        "", original, flags=re.I,
    ).casefold().strip()
    tokens = query_tokens(phrase)
    skip = {
        "все", "мне", "с", "со", "по", "на", "за", "в", "фотографии",
        "фотография", "фото", "снимки", "снимок", "года", "году",
        "изображения", "изображение", "найди", "покажи", "ищи", "photo", "photos", "image", "images", "picture", "pictures",
        "and", "the", "with", "for", "in", "during",
    }
    aliases = {
        "ошибкой": "ocr:ошиб", "ошибка": "ocr:ошиб", "ошибки": "ocr:ошиб",
        "подписью": "ocr:подпис", "подпись": "ocr:подпис", "подписи": "ocr:подпис",
        "signature": "ocr:signature", "error": "ocr:error",
        "избранные": "fav:1", "избранное": "fav:1", "избранный": "fav:1",
    }
    result: list[str] = []
    consumed: set[int] = set()
    for index, raw_token in enumerate(tokens):
        if index in consumed:
            continue
        token = raw_token.strip('"')
        if not token:
            continue
        month = _MONTH_NUMBER.get(token)
        previous = tokens[index - 1].strip('"') if index else ""
        if month and previous in {"в", "за", "during", "in", "for"}:
            year = tokens[index + 1].strip('"') if index + 1 < len(tokens) else ""
            if re.fullmatch(r"[12]\d{3}", year):
                result.append(f"date:{year}-{month:02}")
                consumed.add(index + 1)
            else:
                result.append(f"month:{month:02}")
            continue
        if re.fullmatch(r"[12]\d{3}", token) and previous in {"за", "в", "in", "during"}:
            result.append(f"date:{token}")
            continue
        category = _CATEGORY_TERMS.get(token)
        if category:
            result.append(f"smartcategory:{category}")
        elif token in aliases:
            result.append(aliases[token])
        elif token not in skip:
            result.append(raw_token)
    return " ".join(result) if result else original


def fts_match_expression(value: str) -> str | None:
    """Build a safely quoted FTS5 prefix-AND expression from user text."""
    terms = re.findall(r"[\w]+", str(value or ""), flags=re.UNICODE)
    if not terms or any(len(term) < 2 for term in terms):
        return None
    return " AND ".join('"' + term.replace('"', '""') + '"*' for term in terms)
