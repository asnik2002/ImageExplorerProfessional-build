from __future__ import annotations

import shutil
import sys
from pathlib import Path

repo = Path(__file__).resolve().parent
project = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(repo / "v04"))
from apply_db_patch import apply as apply_database_patch

apply_database_patch(project)

for relative in ("bench_catalog.py", "bench_ocr_search.py", "REVIEW_0.4.4_RU.md", "REVIEW_0.4.5_RU.md", "app.ico", "iep/native_ui_v04.py", "iep/advanced_search.py", "iep/album_tools.py", "iep/album_workspace.py", "iep/ocr.py", "iep/p1_tools.py", "iep/ultimate_tools.py", "iep/pro_media.py", "iep/pro_dialogs.py", "iep/help_catalog.py", "iep/session_log.py", "iep/fast_hash.py", "iep/workflow_tools.py", "tests/test_v04.py", "tests/test_v041.py", "tests/test_v042.py", "tests/test_v043.py", "tests/test_v044.py", "tests/test_v045.py"):
    source = repo / "v04" / relative
    target = project / relative
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)


def replace_once(path: Path, old: str, new: str, label: str) -> None:
    text = path.read_text(encoding="utf-8")
    if text.count(old) != 1:
        raise SystemExit(f"{label}: expected one anchor in {path}")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")


ui03 = project / "iep" / "native_ui_v03.py"
replace_once(
    ui03,
    "while len(self._preview_cache)>12: self._preview_cache.popitem(last=False)",
    "while len(self._preview_cache)>max(2,min(100,int(self.settings.value('preview_cache_size',12)))): self._preview_cache.popitem(last=False)",
    "preview cache setting",
)
replace_once(
    ui03,
    """        # Prefetch adjacent previews in the background so arrow-key navigation is immediate.
        row=self.thumb_list.currentRow()
        for neighbour in (row-1,row+1):
            if 0<=neighbour<self.thumb_list.count():
                other=self.thumb_list.item(neighbour).data(Qt.ItemDataRole.UserRole)
                if other:
                    prefetch=PreviewTask(-1,other,1800); prefetch.signals.ready.connect(self._preview_ready); self.thread_pool.start(prefetch)
""",
    """        # Optional adjacent-image prefetch, controlled in Settings.
        row=self.thumb_list.currentRow()
        if str(self.settings.value("preview_prefetch","true")).lower() in ("1","true","yes"):
            for neighbour in (row-1,row+1):
                if 0<=neighbour<self.thumb_list.count():
                    other=self.thumb_list.item(neighbour).data(Qt.ItemDataRole.UserRole)
                    if other:
                        prefetch=PreviewTask(-1,other,1800); prefetch.signals.ready.connect(self._preview_ready); self.thread_pool.start(prefetch)
""",
    "preview prefetch setting",
)

test_entry = project / "tests" / "test_native_entry.py"
replace_once(test_entry, 'self.assertIn("iep.native_ui_v03", source)', 'self.assertIn("iep.native_ui_v04", source)', "native v04 entry test")
replace_once(test_entry, 'self.assertIn(\'"0.3.0"\', source)', 'self.assertIn(\'"0.4.4"\', source)', "native v04 version test")

(project / "requirements-build.txt").write_text(
    "pyinstaller==6.22.3\nPillow>=11.0.0\nPySide6-Essentials>=6.8,<7\n"
    "opencv-contrib-python-headless>=4.10,<5\npytesseract>=0.3.13\n"
    "openpyxl>=3.1,<4\nsend2trash>=1.8,<2\npsd-tools>=1.10,<2\npillow-heif>=0.18,<2\npypdfium2>=4.30,<6\nvosk>=0.3.45\nsounddevice>=0.5.1\n",
    encoding="utf-8",
)
(project / "requirements.txt").write_text(
    "Pillow>=11.0.0\nPySide6-Essentials>=6.8,<7\nopencv-contrib-python-headless>=4.10,<5\n"
    "pytesseract>=0.3.13\nopenpyxl>=3.1,<4\nsend2trash>=1.8,<2\npsd-tools>=1.10,<2\npillow-heif>=0.18,<2\npypdfium2>=4.30,<6\n",
    encoding="utf-8",
)

spec = project / "ImageExplorerProfessional.spec"
spec_text = spec.read_text(encoding="utf-8")
spec_text = spec_text.replace(
    '("cv2", "pytesseract", "vosk", "sounddevice")',
    '("cv2", "pytesseract", "openpyxl", "send2trash", "vosk", "sounddevice")',
)
spec_text = spec_text.replace('datas = []','datas = [(str(ROOT / "app.ico"), ".")]')
spec_text = spec_text.replace('a = Analysis(', 'if (ROOT / "ocr_runtime").is_dir():\n    datas.append((str(ROOT / "ocr_runtime"), "ocr_runtime"))\n\na = Analysis(')
spec_text = spec_text.replace('"vosk", "sounddevice"):', '"vosk", "sounddevice", "psd_tools", "pillow_heif", "pypdfium2", "pypdfium2_raw"):')
spec.write_text(spec_text, encoding="utf-8")
ui03_text=ui03.read_text(encoding="utf-8").replace("min(800, int(value))","min(1000, int(value))").replace("min(500,self.zoom_slider.value()+25)","min(1000,self.zoom_slider.value()+25)").replace("setRange(25,500)","setRange(10,1000)")
ui03_text=ui03_text.replace('image=self._preview_cache[cache_key]; self.preview.set_image(image)', 'image=self._preview_cache[cache_key]; self._preview_cache.move_to_end(cache_key); self.preview.set_image(image)')
ui03_text=ui03_text.replace('prefetch=PreviewTask(-1,other,1800)', 'prefetch=PreviewTask(-1,other,2200)')
ui03_text=ui03_text.replace('p=Path(root); count=counts.get(root,0); exists=p.exists()', 'p=Path(root); count=counts.get(root,0); exists=p.exists()\n            if not exists and str(self.settings.value("show_missing_roots","true")).lower() not in ("1","true","yes"):continue')
ui03_text=ui03_text.replace("while len(self._preview_cache)>max(2,min(100,int(self.settings.value('preview_cache_size',12)))): self._preview_cache.popitem(last=False)", 'while self._preview_cache and (len(self._preview_cache)>max(2,min(100,int(self.settings.value("preview_cache_size",12)))) or sum(im.sizeInBytes() for im in self._preview_cache.values())>max(16,int(self.settings.value("preview_cache_mb",128)))*1024*1024): self._preview_cache.popitem(last=False)')
ui03.write_text(ui03_text,encoding="utf-8")
engine=project/"iep"/"image_engine.py"
engine_text=engine.read_text(encoding="utf-8").replace("Image.MAX_IMAGE_PIXELS = MAX_IMAGE_PIXELS","Image.MAX_IMAGE_PIXELS = MAX_IMAGE_PIXELS\nfrom .pro_media import register_formats\nregister_formats()")
engine_text=engine_text.replace('def _open_image(path: Path, max_size: int = 1800) -> Image.Image:\n    try:', 'def _open_image(path: Path, max_size: int = 1800) -> Image.Image:\n    if path.suffix.lower() in (".pdf",".svg",".svgz"):\n        from .workflow_tools import preview_document\n        return preview_document(path,max_size)[0]\n    try:')
engine_text=engine_text.replace('def inspect_file(path: Path) -> dict[str, Any]:\n    stat = path.stat()', 'def inspect_file(path: Path) -> dict[str, Any]:\n    stat = path.stat()\n    if path.suffix.lower() in (".pdf",".svg",".svgz"):\n        from .workflow_tools import preview_document\n        im,size,pages,decoder=preview_document(path,256)\n        return {"width":size[0],"height":size[1],"format":path.suffix[1:].upper(),"mode":im.mode,"frames":pages,"bit_depth":8,"metadata":{},"decoder":decoder}')
engine.write_text(engine_text,encoding="utf-8")

for relative in ("iep/__init__.py", "iep/config.py"):
    version_file = project / relative
    version_file.write_text(version_file.read_text(encoding="utf-8").replace('"0.4.0"', '"0.4.4"'), encoding="utf-8")


(project / "CHANGELOG_RU.md").write_text("""# Изменения Image Explorer Professional 0.4.0 Ultimate

## P0 — реализованные изменения исходного кандидата
- Исправлена первопричина ошибки редактора: свойства Pillow Image.width/height больше не вызываются как методы.
- Добавлен отдельный полноэкранный просмотрщик без элементов интерфейса; выход по Esc; главное окно восстанавливается.
- После сканирования новой папки отображается объединённая библиотека ранее найденных и новых файлов.
- Добавлены команды Показать всё, Очистить фильтр и Назад к библиотеке для панели групп.
- Кнопка расположения миниатюр показывает следующее действие и реагирует на изменение dock area.
- Добавлен общий локальный OCR-движок для главного окна и редактора, координаты слов, confidence и автоподбор PSM/preprocessing.
- Добавлено окно результатов OCR с копированием и экспортом TXT/CSV/JSON/XLSX.
- Результаты OCR и пользовательские аннотации сохраняются в SQLite.
- Добавлена миграция SQLite с резервной копией до изменения схемы.
- Добавлено контекстное меню миниатюр с копированием, переименованием, удалением, перемещением/копированием, редактором, конвертацией, обоями, метаданными, OCR, рейтингами, тегами и альбомами.
- Добавлен автоматический просмотр с интервалом 1–25 секунд.
- Добавлен раздел настроек и режим панели инструментов Иконки / Текст / Иконки и текст.
- Добавлена поисковая справочная система RU/EN с описанием основных разделов и команд.
- Добавлено повторное связывание перемещённого/переименованного файла по SHA-256, если прежний путь больше не существует.
- Исправлено сравнение корневых путей, чтобы каталог photos не захватывал соседний photos_extra.

## P1 — добавленные функции
- Добавлен менеджер пакетной обработки: конвертация, ограничение размера, поворот, отражение, автоконтраст, grayscale, водяной знак, шаблон имени, сохранение EXIF при поддерживаемом формате; оригиналы остаются неизменными.
- Добавлено создание контактных листов с настраиваемой сеткой, размерами миниатюр, интервалом и подписями.
- Добавлено сравнение до четырёх изображений с синхронным масштабом/перемещением и наложением первых двух изображений с регулировкой прозрачности.
- Расширен поиск по библиотеке: fav:1, rating:4+, tag:..., album:..., ext:... и ocr:1.

## Ограничения, требующие отдельной проверки
- Для OCR нужен внешний исполняемый файл Tesseract и соответствующие языковые данные; pytesseract сам по себе не содержит движок.
- Vosk-модель речи остаётся отдельной загрузкой пользователя.
- Объектное распознавание через OpenCV основано на классических детекторах и не заменяет современные обученные модели.
- Профессиональное RAW-развитие, многослойные PSD/PSB и специализированные CAD/DICOM-декодеры не заявляются как полностью поддерживаемые без отдельных тестовых файлов.
- Приёмка интерактивной работы на чистом Windows 11 компьютере остаётся обязательной.
""", encoding="utf-8")

(project / "PROJECT_STATE_0.4.0.md").write_text("""# PROJECT_STATE — Image Explorer Professional 0.4.0 Ultimate

- Parent branch: professional-0.3.0
- Parent commit: c33a66051ebc6e9266904574bbced43a21833434
- Release branch: professional-0.4.0
- Target: Windows 11 x64, native Qt Widgets, one-file EXE.
- Entry point: run.py -> iep.native_ui_v04.main.
- Persistent catalog: existing SQLite database in LOCALAPPDATA/ImageExplorerProfessional.
- Settings: QSettings.
- Database migration: PRAGMA user_version=1; online backup before migration.
- New DB tables: recognition_results, recognition_regions, asset_annotations.
- OCR: local Tesseract via pytesseract; word boxes, confidence, deterministic auto-tune.
- Recognition: OCR plus OpenCV face/person/document detectors.
- Full-screen: separate frameless image-only window, Esc exit.
- Slideshow: configurable 1–25 seconds.
- Help: searchable RU/EN guide with 30+ topics and command reference.
- P1: batch processing, contact sheets, 2–4 image compare, synchronized zoom/pan/overlay, advanced annotation search, RGB histogram, basic EXIF-copy editing, gamma/exposure/temperature controls.
- Build: PyInstaller one-file Windows x64.

Only tests and CI steps explicitly recorded in QA_REPORT_RU.md may be considered verified. Clean Windows 11 interactive acceptance is separate from CI smoke testing.
""", encoding="utf-8")

(project / "RELEASE_NOTES_RU.md").write_text("""# Image Explorer Professional 0.4.0 Ultimate — Release Candidate

Нативная редакция Windows x64 расширяет 0.3.0: исправляет ошибку открытия редактора, добавляет полноэкранный просмотр только изображения, объединённую библиотеку, команды возврата из групп совпадений, автоматический просмотр, настройки, справку, контекстное меню и общий OCR с координатами распознанных слов. Дополнительно реализованы пакетная обработка, контактные листы, сравнение до четырёх изображений, фильтры библиотеки по аннотациям, RGB-гистограмма, базовое редактирование EXIF в копиях и дополнительные цветовые настройки.

Оригинальные изображения не перезаписываются редактором. Перед миграцией SQLite создаётся резервная копия. OCR выполняется локально при наличии Tesseract и языковых данных.

Статус сборки, тестов, SHA-256 и ограничения указываются в QA_REPORT_RU.md и в CI evidence. Версия является кандидатом до интерактивной проверки на чистой Windows 11 x64.
""", encoding="utf-8")

(project / "SUPPORTED_FORMATS_RU.md").write_text("""# Реестр графических форматов

Фактический статус чтения/записи определяется установленными декодерами Pillow и обнаруженными внешними декодерами. Не считайте расширение поддерживаемым только по наличию его имени в этом документе.

Основные растровые форматы: JPEG/JPG, PNG, BMP, GIF, TIFF, WEBP, ICO, TGA, PCX, DDS, JPEG 2000 и форматы, доступные через установленные плагины Pillow.

Специализированные форматы: AVIF, HEIF/HEIC, JPEG XL, SVG/SVGZ, PSD/PSB, RAW/DNG, PDF, EXR/HDR и DICOM требуют отдельных декодеров и проверки на реальных образцах. Для каждого такого формата статус должен отражать обнаруженный декодер и результат тестового открытия/сохранения.

Окончательная таблица runtime-реестра находится в приложении: Инструменты → Реестр графических форматов.
""", encoding="utf-8")

(project / "DEPENDENCIES_AND_LICENSES.md").write_text("""# Зависимости и лицензии

| Компонент | Назначение | Лицензия / примечание |
|---|---|---|
| Python | Runtime | PSF |
| PySide6 / Qt for Python | Нативный GUI | LGPLv3/GPLv3 или коммерческая лицензия Qt; соблюдать условия выбранного дистрибутива |
| Pillow | Декодирование и обработка | HPND |
| OpenCV headless | Локальная детекция объектов | Apache-2.0 |
| pytesseract | Python wrapper OCR | Apache-2.0; не содержит Tesseract executable |
| Tesseract OCR | Внешний OCR engine | Apache-2.0; устанавливается отдельно, если не включён в пакет |
| openpyxl | Экспорт XLSX | MIT |
| send2trash | Перемещение файлов в корзину | BSD |
| Vosk | Офлайн распознавание речи | Apache-2.0; языковая модель распространяется отдельно |
| sounddevice | Захват аудио | MIT |
| PyInstaller | Упаковка приложения | GPL with exception |

Перед коммерческим распространением следует включить полные тексты лицензий фактически упакованных бинарных зависимостей и проверить лицензионные условия Qt для выбранного способа распространения.
""", encoding="utf-8")

(project / "PHASE0_INVENTORY_RU.md").write_text("""# Фаза 0 — инвентаризация Image Explorer Professional

## Исходная точка
- Репозиторий: asnik2002/ImageExplorerProfessional-build
- Родительская ветка: professional-0.3.0
- Базовый SHA: c33a66051ebc6e9266904574bbced43a21833434
- Целевая ветка: professional-0.4.0
- Целевая архитектура: Windows x64, PySide6/Qt Widgets, PyInstaller one-file.
- Нативная точка входа: run.py → iep.native_ui_v04.main.

## Карта модулей
- iep/config.py — пути данных, каталоги кеша/экспорта, параметры приложения и версия.
- iep/db.py — SQLite, подключение, транзакции, каталог assets, scan_runs и app_settings; в 0.4 добавлены recognition_results, recognition_regions и asset_annotations.
- iep/scanner.py — обход каталогов, инкрементальная проверка размера/mtime, извлечение метаданных и хешей, обновление записей.
- iep/image_engine.py — чтение/проверка форматов, метаданные, хеши, миниатюры и базовые преобразования.
- iep/analysis_tools.py — поиск точных и визуально похожих изображений.
- iep/compare.py — сравнение изображений и утилиты сравнения.
- iep/native_app.py — исходные Qt workers, задачи миниатюр/предпросмотра, диалоги и базовый MainWindow.
- iep/native_ui_v03.py — подтверждённый native UI слой 0.3.0, сохранён как родительский слой совместимости.
- iep/native_ui_v04.py — новые диалоги, панели, OCR, настройки, справка, пакетная обработка, контактные листы, сравнение до четырёх изображений и EXIF/гистограмма.
- iep/ocr.py — единый OCR-движок, предобработка, метрики и координаты текстовых областей.
- iep/p1_tools.py — контактные листы, пакетная обработка, цветовые корректировки, гистограмма и EXIF-копирование.
- run.py — нативный запуск приложения.
- tests/test_core.py — базовые тесты данных и движка.
- tests/test_native_entry.py — проверка нативной точки входа и отсутствия локального HTTP.
- tests/test_v04.py — миграция, OCR, Qt, библиотека, редактор и P1-регрессии.

## База данных
SQLite сохраняет прежнюю таблицу assets и scan_runs. Миграция 0.4 использует PRAGMA user_version=1 и создаёт резервную копию перед изменением старой базы. Новые таблицы:
- recognition_results — текст OCR, язык, параметры и метрики;
- recognition_regions — отдельные слова/области, confidence и координаты;
- asset_annotations — избранное, рейтинг, цветовая метка, теги и альбомы.

## Потоки и сигналы
- ScanWorker — фоновое сканирование; сигналы прогресса, завершения и ошибки.
- AnalysisWorker — фоновый анализ дубликатов/похожих изображений.
- ThumbnailTask/PreviewTask — QRunnable-задачи миниатюр и предпросмотра.
- OCRWorker — QThread для OCR и OpenCV-детекции; сигналы progress/result/failed.
- BatchWorker — QThread для пакетной обработки; progress/result/failed.
- Qt-контролы связываются с обработчиками через clicked, valueChanged, textChanged и QThread-сигналы. Тяжёлые операции не выполняются в GUI-потоке.

## Найденные дефекты и первопричины
1. Редактор: iep/native_ui_v03.py, строки 194–200 родительского снимка вызывали self.source.width() и self.source.height(). self.source — объект PIL.Image, width/height у него целочисленные свойства, а не методы. В 0.4 заменено на self.source.width и self.source.height; добавлен тест инициализации редактора.
2. Сохранённые группы: базовый _restore_duplicate_groups вызывает _populate_groups во время инициализации родительского окна. Новый UI добавляет groups_status позже. В 0.4 добавлена защита от обращения к ещё не созданной строке состояния и обновление после создания панели.
3. Полноэкранный просмотр: обработка ESC теперь реализована непосредственно в keyPressEvent отдельного frameless image-only окна; остальные попытки закрытия игнорируются, кроме закрытия родительского приложения.
4. Корневые папки: фильтр вида path LIKE root% допускал совпадение соседних каталогов с общим префиксом (например photos и photos_extra). Заменён на сравнение границы каталога.
5. Переименование/перемещение: при полном сканировании новый путь связывается с существующей записью по SHA-256, если прежний путь уже отсутствует; ID записи сохраняется.
6. Группы совпадений: добавлены команды возврата к полной библиотеке, очистки фильтра и отображения всех изображений; строка состояния показывает группы, фильтр и выбор.
7. Панель миниатюр: надпись переключателя показывает следующее действие и обновляется при перемещении dock.
8. OCR: единый локальный движок используется главным окном и редактором; результаты сохраняются в SQLite, доступны для копирования и экспорта.

## План миграции
- Перед миграцией SQLite создать backup через sqlite3 backup API.
- Сохранить assets, scan_runs и app_settings.
- Добавить новые таблицы без удаления старых.
- Выставить user_version=1 после создания схемы.
- При проверке на пользовательской машине сначала сделать отдельную копию папки данных.
""", encoding="utf-8")

(project / "PHASE1_P0_REPORT_RU.md").write_text("""# Фаза 1 — P0: критические исправления

## Реализовано в исходном кандидате 0.4.0
- Исправлены Pillow width/height свойства в редакторе.
- Добавлено отдельное полноэкранное image-only окно с выходом по Esc.
- Сохранена единая библиотека и инкрементальное сканирование.
- Добавлено связывание переименованных/перемещённых файлов по SHA-256 при отсутствии старого пути.
- Добавлены Показать всё, Очистить фильтр и Назад к библиотеке для групп совпадений.
- Исправлено динамическое название кнопки расположения миниатюр.
- Реализован единый OCR из просмотрщика и редактора, окно результатов, копирование и экспорт.
- Добавлена строка последнего действия редактора.
- Добавлено контекстное меню файлов.
- Добавлен автоматический просмотр 1–25 секунд.
- Добавлены настройки, компактный режим и справка RU/EN.

## Тестирование
- Проверка editor constructor и Pillow property types.
- Qt fullscreen widget и Escape-only close.
- Восстановление сохранённых групп при старте.
- Миграция SQLite и резервная копия.
- Сохранение каталога при сканировании новых папок.
- Перепривязка переименованного файла.
- OCR normalization и auto-tune на fake engine.
- Копирование/экспорт OCR проверяются на уровне реализации; реальные действия Windows требуют ручной приёмки.
- Итоговые статусы и число тестов — в QA_REPORT_RU.md.

## Ограничения P0
- Реальный Tesseract executable и русско-английские traineddata не включены в EXE и не проверены end-to-end в CI.
- Не все пункты справки автоматически сверяются с каждым виджетом.
- Контекстные действия Windows (Recycle Bin, wallpaper, clipboard) требуют пользовательской интерактивной проверки.
""", encoding="utf-8")

(project / "PHASE2_P1_REPORT_RU.md").write_text("""# Фаза 2 — P1: расширение Professional-функций

## Реализовано в текущем кандидате
- Менеджер пакетной обработки: конвертация, максимальный размер, поворот, отражение, автоконтраст, grayscale, водяной знак, шаблон переименования, EXIF при поддерживаемом формате; исходники не перезаписываются.
- Контактные листы с настраиваемой сеткой, размерами, интервалом и подписями.
- Сравнение 2–4 изображений, синхронный масштаб/панорамирование и наложение второго изображения с прозрачностью.
- Поиск по fav:1, rating:4+, tag:, album:, ext: и ocr:1.
- RGB-гистограмма.
- Базовый редактор EXIF-копий: description, artist, copyright, datetime и software.
- Цветовые корректировки в редакторе: gamma, exposure и temperature.

## Осталось в P1
- Полноценное редактирование IPTC/XMP/GPS/ICC и интеграция ExifTool.
- Сохранение/восстановление очередей пакетной обработки и цепочки действий.
- Расширение декодеров и реальная проверка RAW, HEIC/AVIF/JXL, PSD/PSB, PDF/DICOM.
- Расширенный профессиональный редактор: curves/levels, локальные корректировки, healing/clone, red-eye и перспективная коррекция.
- Эталонная проверка OCR и CV на большом размеченном наборе.

## P2
Не начинался в этом цикле.
""", encoding="utf-8")

(project / "QA_REPORT_RU.md").write_text("""# QA Report — Image Explorer Professional 0.4.0 Ultimate

## Статус
Отчёт заполняется CI-процессом после тестов и сборки. До получения успешного workflow run функции не считаются проверенными.

## Обязательные проверки
- Unit tests и DB migration tests.
- Editor construction regression test.
- OCR normalization и auto-tune tests с fake engine.
- SQLite migration backup and data-preservation tests.
- Root path boundary and rename-relink tests.
- Help topic coverage.
- Fullscreen image-only widget architecture test.
- Windows PyInstaller one-file build.
- Windows offscreen Qt startup smoke test.

## P1 — автоматические проверки
- Создание контактного листа с заданной сеткой и подписями.
- Пакетная конвертация и изменение размера с сохранением оригинала.
- Сравнение четырёх изображений, overlay и синхронизация масштаба.
- Поиск по избранному, рейтингу, тегам, альбомам, расширению и OCR.
- RGB-гистограмма и базовые EXIF-поля в копии.
- Цветовые корректировки: gamma, exposure и temperature.
- Регрессионные тесты для изменения пикселей цветокоррекцией, чтения/записи EXIF-копии и 256-бинных каналов RGB.

## Не проверено / ограничения
- Автоматические OCR-тесты используют fake Tesseract API и проверяют разбор координат/метрик и алгоритм автоподбора. Реальный Tesseract executable и языковые данные rus/eng в CI не устанавливались; end-to-end OCR на реальных фотографиях не проверен.
- OpenCV face/person/document detectors включены, но точность на эталонном наборе объектов и документов не измерялась.
- Vosk-модель речи не включена; голосовое управление требует отдельной модели и не проверено в этой сборке.
- Полноэкранное окно и Escape проверяются Qt regression test; интерактивная приёмка на физическом Windows 11 мониторе не выполнена.
- Контекстные команды файловой системы, установка обоев и работа с Windows Recycle Bin требуют ручной проверки на ПК пользователя.
- Справка содержит 30+ тем и справочник основных команд; автоматическая сверка каждой кнопки и поля интерфейса со справкой ещё не реализована.
- P1 реализован частично. Не завершены полноценное редактирование IPTC/XMP/GPS/ICC, дополнительные декодеры RAW/HEIC/AVIF/JXL и сохранение/восстановление очередей пакетных процессов.
- P2 не начинался.
- Чистая интерактивная приёмка на Windows 11 пользователем не заменяется CI smoke test.
""", encoding="utf-8")

readme = project / "README_RU.md"
if readme.exists():
    readme.write_text(readme.read_text(encoding="utf-8") + """

## Версия 0.4.0 Ultimate
Нативное приложение Qt Widgets. Новые функции: image-only fullscreen (Esc), единая библиотека, группы совпадений, автопросмотр, настройки, справка RU/EN, контекстное меню, SQLite persistence для OCR и аннотаций. OCR требует установленного Tesseract; голосовой режим требует отдельную Vosk-модель.
Подробности: RELEASE_NOTES_RU.md, CHANGELOG_RU.md, QA_REPORT_RU.md.
""", encoding="utf-8")

licenses = project / "LICENSES_AND_NOTICES.md"
if licenses.exists():
    licenses.write_text(licenses.read_text(encoding="utf-8") + "\n\nСм. DEPENDENCIES_AND_LICENSES.md для списка runtime/build зависимостей и лицензионных замечаний версии 0.4.0.\n", encoding="utf-8")

for cache in project.rglob("__pycache__"):
    shutil.rmtree(cache, ignore_errors=True)
for pyc in project.rglob("*.pyc"):
    try:
        pyc.unlink()
    except OSError:
        pass

print("IEP 0.4.4 patch applied to", project)

(project / "CHANGELOG_RU.md").write_text((project / "CHANGELOG_RU.md").read_text(encoding="utf-8")+"\n## 0.4.4 candidate\n"+(repo / "v04" / "HOTFIX_RU.md").read_text(encoding="utf-8"),encoding="utf-8")

(project / "QA_REPORT_RU.md").write_text((repo / "v04" / "REVIEW_0.4.4_RU.md").read_text(encoding="utf-8"), encoding="utf-8")
version_file = project / "VERSION.txt"
version_lines = version_file.read_text(encoding="utf-8").splitlines()
version_file.write_text("\n".join("Version: 0.4.4" if line.startswith("Version:") else line for line in version_lines) + "\n", encoding="utf-8")
(project / "RELEASE_NOTES_RU.md").write_text("# Image Explorer Professional 0.4.4\n\n" + (repo / "v04/HOTFIX_RU.md").read_text(encoding="utf-8").split("## 0.4.4\n")[-1], encoding="utf-8")

replace_once(engine, "return min(_phash_single(variant) for variant in variants)",
             "from .fast_hash import fingerprint\n    return min(fingerprint(variant) for variant in variants)",
             "compatible native perceptual hash")
render_entry = 'def render_image(path: Path, max_size: int = PREVIEW_SIZE, output: str = "JPEG") -> bytes:'
replace_once(engine, render_entry, render_entry + """
    if path.suffix.lower() in (".pdf", ".svg", ".svgz"):
        from .workflow_tools import preview_document
        image = preview_document(path, max_size)[0]
        if output.upper() in ("JPEG", "JPG"):
            background = Image.new("RGB", image.size, "white")
            background.paste(image, mask=image.getchannel("A") if "A" in image.getbands() else None)
            image = background
        buffer = io.BytesIO()
        image.save(buffer, format="JPEG" if output.upper() == "JPG" else output.upper())
        return buffer.getvalue()
""", "document thumbnail and viewer entry point")


state_file = project / "PROJECT_STATE_0.4.0.md"
state_file.write_text(state_file.read_text(encoding="utf-8") + """

## 0.4.4 — рабочая область альбомов и категорийный поиск
- Левая панель разделена вертикальным splitter на библиотеку и рабочую область альбомов/поиска.
- Добавлены дерево папок назначения, выбор корневой папки, создание подпапок, копирование и подтверждаемое перемещение текущего фото.
- Файловые операции проверяют размер, избегают перезаписи и пытаются откатить перенос при ошибке каталога.
- Добавлены фильтры по категориям, формату, рейтингу, области, OCR-тексту и параметрам изображения; прямой pHash-поиск похожих на текущее фото.
- Документы и портреты могут получать категории из локального OCR/OpenCV; прочие классы доступны для ручного назначения без ложных обещаний автоматического AI.
- Новые действия записываются в существующий временный журнал сеанса; схема SQLite не меняется.
""", encoding="utf-8")


# 0.4.5 release identity and notes.
for relative in ("iep/__init__.py", "iep/config.py"):
    version_path = project / relative
    version_text = version_path.read_text(encoding="utf-8").replace('"0.4.4"', '"0.4.5"')
    version_path.write_text(version_text, encoding="utf-8")
test_entry_text = test_entry.read_text(encoding="utf-8").replace('"0.4.4"', '"0.4.5"')
test_entry.write_text(test_entry_text, encoding="utf-8")
version_file = project / "VERSION.txt"
version_lines = version_file.read_text(encoding="utf-8").splitlines()
version_file.write_text("\n".join("Version: 0.4.5" if line.startswith("Version:") else line for line in version_lines) + "\n", encoding="utf-8")
review_path = project / "REVIEW_0.4.5_RU.md"
review_text = review_path.read_text(encoding="utf-8")
(project / "QA_REPORT_RU.md").write_text(review_text + "\n\nCI evidence is appended by the Windows workflow after tests, benchmark, EXE build and smoke test.\n", encoding="utf-8")
(project / "CHANGELOG_RU.md").write_text(
    (project / "CHANGELOG_RU.md").read_text(encoding="utf-8") +
    "\n## 0.4.5 — интеллектуальный локальный поиск и производительность\n" +
    "- Добавлен необязательный SQLite FTS5 индекс OCR с триггерами INSERT/UPDATE/DELETE и автоматическим первоначальным заполнением.\n" +
    "- При отсутствии FTS5 сохраняется совместимый поиск OCR через LIKE; база данных продолжает открываться.\n" +
    "- Добавлен поиск на естественном языке: чеки за месяц, документы с подписью, скриншоты с ошибкой, животные, портреты, чертежи и другие категории.\n" +
    "- Добавлены EXIF-фильтры camera, lens, ISO, aperture, focal и gps.\n" +
    "- Поиск pHash переведён на компактные keyset-пагинированные выборки без загрузки metadata_json всей библиотеки.\n" +
    "- Добавлены регрессионные тесты и 10 000-строчный OCR benchmark.\n",
    encoding="utf-8",
)
(project / "RELEASE_NOTES_RU.md").write_text(
    "# Image Explorer Professional 0.4.5 Ultimate — Search & Index Candidate\n\n" +
    "- Быстрый локальный поиск по OCR на SQLite FTS5, с автоматическим LIKE fallback.\n" +
    "- Естественные запросы по категориям и содержимому: «чеки за март 2026», «документы с подписью», «скриншоты с ошибкой».\n" +
    "- Поиск по метаданным EXIF: камера, объектив, ISO, диафрагма, фокусное расстояние и наличие GPS.\n" +
    "- Более экономичный поиск похожих изображений в больших библиотеках за счёт постраничной выборки pHash.\n" +
    "- Все операции поиска локальные; фотографии и OCR-текст не отправляются в облако.\n\n" +
    "Кандидат не заявляет семантическое распознавание объектов. Автоматическая классификация животных/транспорта/сцен требует отдельной локальной модели. Статус тестов и сборки публикуется в QA_REPORT_RU.md.\n",
    encoding="utf-8",
)
readme_path = project / "README_RU.md"
if readme_path.exists():
    readme_path.write_text(
        readme_path.read_text(encoding="utf-8") +
        "\n## Версия 0.4.5 — локальный интеллектуальный поиск\n" +
        "Добавлены FTS5-индексация OCR, естественные запросы по категориям, EXIF-фильтры и компактный потоковый поиск похожих изображений. FTS5 необязателен: при его отсутствии программа использует LIKE fallback.\n",
        encoding="utf-8",
    )
state_path = project / "PROJECT_STATE_0.4.0.md"
if state_path.exists():
    state_path.write_text(
        state_path.read_text(encoding="utf-8") +
        "\n## 0.4.5 — локальный поиск и индекс OCR\n" +
        "- Добавлена FTS5 virtual table recognition_fts с внешним содержимым recognition_results и триггерами insert/update/delete.\n" +
        "- FTS5 индекс строится один раз при первом создании; существующие OCR-данные не удаляются.\n" +
        "- Встроен LIKE fallback для SQLite без FTS5.\n" +
        "- Добавлены категории естественного языка и фильтры EXIF camera/lens/ISO/aperture/focal/GPS.\n" +
        "- pHash поиск использует компактные keyset-пагинированные выборки.\n",
        encoding="utf-8",
    )
