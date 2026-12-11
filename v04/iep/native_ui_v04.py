from __future__ import annotations

import csv
import json
import os
import shutil
import subprocess
import sys
import threading
import traceback
from datetime import datetime
from pathlib import Path
from typing import Any

from PIL import Image, ImageOps, ImageEnhance, ImageFilter, ImageDraw, ImageFont

from PySide6.QtCore import Qt, QThread, Signal, QTimer, QSize, QRectF, QUrl, QMimeData, QFile, QPoint, QObject, QEvent
from PySide6.QtGui import (
    QAction, QDesktopServices, QImage, QKeySequence, QPainter, QColor,
    QPixmap, QShortcut, QIcon, QPainterPath, QPen, QMovie, QTransform
)
from PySide6.QtWidgets import (
    QApplication, QWidget, QDialog, QMainWindow, QVBoxLayout, QHBoxLayout,
    QFormLayout, QTabWidget, QTreeWidget, QTreeWidgetItem, QTextEdit,
    QPlainTextEdit, QTextBrowser, QLineEdit, QLabel, QPushButton, QCheckBox,
    QComboBox, QSpinBox, QDoubleSpinBox, QDialogButtonBox, QFileDialog,
    QMessageBox, QTableWidget, QTableWidgetItem, QHeaderView, QMenu,
    QInputDialog, QToolButton, QStyle, QAbstractItemView, QGroupBox,
    QGridLayout, QProgressBar, QSlider, QGraphicsView, QGraphicsScene,
    QGraphicsPixmapItem, QScrollBar, QScrollArea, QListWidget, QListWidgetItem, QSplitter, QSizePolicy, QAbstractButton
)

from . import __version__
from .config import APP_NAME, DATA_DIR, EXPORT_DIR, THUMB_DIR
from .native_app import DB
from .native_ui_v03 import MainWindow as MainWindowV03, PreviewCanvas
from .ocr import recognize_image, OcrUnavailableError, silent_tesseract
from .pro_media import register_formats, export_word
from .pro_dialogs import CompressionDialog, LayerDialog, pixmap, Task
from .help_catalog import HELP, SETTINGS_HELP, describe
from .session_log import install_journal, JournalDialog, log
from .workflow_tools import BatchQueue, image_difference, format_probe, translate_local_query, render_edit
from PySide6.QtCore import QLockFile
from .ultimate_tools import FORMATS, FILTERS, apply_filters, reference_matches, compose_images, configure_tesseract
from .analysis_tools import find_similar_images, find_exact_duplicates
from .p1_tools import (create_contact_sheet, process_batch, apply_color_adjustments,
                      read_exif_fields, write_exif_copy, histogram_channels)
from .album_workspace import AlbumWorkspaceMixin
from .album_tools import categories_from_recognition


HELP_TOPICS = [
    ("Сжатие по размеру", "Инструменты → Уменьшить размер файла. Выберите формат, качество, разрешение и лимит КБ. Таблица показывает фактические байты, полученные кодированием. Выберите вариант и сохраните копию. PNG/WebP lossless сохраняют растр без потерь при неизменном разрешении. JPEG сжимает с потерями."),
    ("Слои и ретушь", "Инструменты → Слои и ретушь. ORA сохраняет растровые слои, положение и непрозрачность. PSD/PSB импортируются как растровые слои; сложные группы, маски и эффекты могут быть сведены. ЛКМ — кисть, ПКМ — исходная точка штампа. Экспортируйте ORA или PNG."),
    ("Внешние плагины", "Используйте только доверенные локальные программы. JSON-манифест API 1 содержит executable (абсолютный путь) и args (массив аргументов с {input} и {output}). После подтверждения плагин получает временный PNG выбранного слоя. Плагины запускаются как внешние приложения, а не бинарные 8BF."),
    ("Несколько рабочих областей", "Инструменты → Разделить рабочую область, выберите 1–4. В каждой дополнительной области выберите отдельное фото или закрепите текущее. Колесо меняет масштаб, перетаскивание перемещает фото. Разделители изменяют ширину областей."),
    ("Быстрая коррекция просмотра", "Нажмите ☀ Яркость или ◐ Контраст и выберите число от 0 до 200%. 100% — без изменения. ↻ поворачивает вправо на 90°, ⇆ отражает, ↺ отменяет все поправки. Изменяется только экран, исходный файл не записывается. Для сохранения копии используйте редактор."),
    ("Склеить изображения", "Откройте Инструменты → Склеить изображения. Перетащите файлы из списка библиотеки справа, измените порядок кнопками Выше/Ниже или мышью, задайте столбцы. Сохраняется PNG до 40 млн пикселей, не более 200 файлов. В GIF используется первый кадр."),
    ("GIF", "Анимированный GIF воспроизводится при выборе миниатюры. При конвертации оставьте «Сохранять все кадры»; GIF/APNG/WebP сохраняют кадры и задержки. В слои и коллаж импортируется первый кадр."),
    ("Начало работы", "Добавьте одну или несколько папок через «Добавить папку». Папки сохраняются между запусками. После сканирования выберите «Все изображения», чтобы просматривать общий каталог."),
    ("Главное окно", "Слева находится библиотека папок, в центре — просмотр, снизу или справа — миниатюры. Справа находятся свойства, группы совпадений и результаты распознавания. Панели можно перемещать и изменять их размеры."),
    ("Файл → Добавить папку", "Добавляет каталог изображений в библиотеку. Добавление не удаляет ранее зарегистрированные папки. После добавления выполняется сканирование выбранного каталога."),
    ("Сканирование", "Повторное сканирование проверяет размер и время изменения файла. Неизменившиеся файлы пропускаются. Недоступные каталоги не очищают библиотеку."),
    ("Поиск", "Ищет по имени, пути, метаданным и сохранённому OCR-тексту. Поддерживаются фильтры fav:1, rating:4+, tag:invoice, album:2026, ext:png и ocr:1. Нажмите крестик или используйте «Показать всё», чтобы снять фильтр."),
    ("Миниатюры", "Выберите изображение щелчком. Ctrl/Shift позволяют выбрать несколько файлов. Размер и расстояние регулируются ползунками в заголовке панели."),
    ("Положение миниатюр", "Кнопка показывает следующее действие: если панель справа — предлагает переместить её вниз; если снизу — вправо. Расположение сохраняется."),
    ("Назад и Вперёд", "Переходят к предыдущему или следующему изображению текущей выборки. Также доступны клавиши стрелок влево и вправо, если фокус не находится в поле ввода."),
    ("Автопросмотр", "Кнопка ▶ между «Назад» и «Вперёд» запускает автоматический просмотр. Повторное нажатие ставит его на паузу или продолжает. Интервал задаётся в настройках от 1 до 25 секунд."),
    ("Масштаб", "Колесо мыши изменяет масштаб изображения. Перетаскивание левой или средней кнопкой перемещает изображение. Двойной щелчок переключает масштаб."),
    ("Полноэкранный режим", "Полноэкранный режим показывает только изображение без панелей и элементов управления. Для выхода нажмите Esc. Предыдущее состояние главного окна восстанавливается."),
    ("Точные дубликаты", "Сравнивает SHA-256 файлов и показывает группы побайтно одинаковых файлов. Удаляйте только копии, предварительно проверив оригинал."),
    ("Похожие изображения", "Сравнивает перцептивные хеши. Порог сходства задаётся перед запуском. Результат зависит от размера, поворота, кадрирования и качества изображения."),
    ("Группы совпадений", "Двойной щелчок по файлу открывает его. «Показать всё» возвращает полную библиотеку. «Очистить фильтр» снимает строку поиска. «Назад к библиотеке» скрывает панель групп."),
    ("Сравнение", "Выберите два изображения и нажмите «Сравнить». Для точного визуального сравнения используйте одинаковый масштаб и позицию."),
    ("Редактор", "Редактор сохраняет обработанную копию и не перезаписывает оригинал. Доступны поворот, отражение, обрезка, размер, яркость, контраст, цвет, резкость, размытие, автоконтраст, чёрно-белый режим и водяной знак."),
    ("Последнее действие редактора", "Нижняя строка редактора показывает последнее изменение параметров и напоминает, что оригинал остаётся нетронутым. Сохранение выполняется отдельной командой."),
    ("Распознавание OCR", "OCR выполняется локально через Tesseract. Требуется установленный Tesseract и языковые данные rus/eng. Если движок отсутствует, программа показывает конкретную причину."),
    ("Автоподбор OCR", "Автоподбор проверяет несколько предобработок изображения и режимов сегментации Tesseract. Выбирается вариант с наибольшим числом распознанных слов; число строк и уверенность используются как дополнительные критерии."),
    ("Результаты OCR", "В окне результатов отображаются текст, слова, координаты и уверенность. Можно копировать весь текст, сохранять TXT/CSV/JSON/XLSX и открыть найденную область двойным щелчком по строке."),
    ("Распознавание объектов", "Распознавание лиц, людей и документов использует OpenCV. Результаты зависят от модели и качества изображения; они являются подсказкой, а не экспертным заключением."),
    ("Контекстное меню миниатюр", "Щёлкните правой кнопкой по миниатюре, чтобы открыть команды: копирование, переименование, удаление, редактирование, конвертация, метаданные, OCR, рейтинги, теги, альбомы и другие операции."),
    ("Удаление", "Обычное удаление отправляет файл в корзину Windows. Безвозвратное удаление требует отдельного подтверждения. Перед удалением дубликатов убедитесь, что оставляете нужный оригинал."),
    ("Конвертация", "Пакетная конвертация сохраняет результат в выбранную папку. Исходные файлы не перезаписываются. Доступные форматы зависят от реально установленных кодировщиков."),
    ("Метаданные", "Панель свойств показывает основные параметры и метаданные, извлечённые декодером. Наличие тега не гарантирует, что все производители камер используют одинаковое представление."),
    ("Расширенный поиск", "Поддерживаются фильтры fav:1, rating:4+, tag:invoice, album:2026, ext:png и ocr:1. Фильтры можно сочетать с обычным поисковым текстом."),
    ("Пакетная обработка", "Выберите файлы и задайте формат, максимальные размеры, поворот, отражение, автоконтраст, grayscale, водяной знак и шаблон имени. Результаты создаются в отдельной папке; оригиналы не перезаписываются."),
    ("Контактные листы", "Создаёт лист миниатюр с настройкой числа столбцов, размеров, расстояния и подписей. Можно обрабатывать выделенные изображения или текущую библиотеку."),
    ("Сравнение до четырёх изображений", "Открывает до четырёх изображений в сетке 2×2. Поддерживаются синхронный масштаб, перемещение и наложение второго изображения с регулировкой прозрачности."),
    ("Гистограмма", "Показывает распределение интенсивности каналов RGB для выбранного изображения."),
    ("Редактирование EXIF", "Позволяет изменить описание, автора, copyright, дату/время и название программы. Результат сохраняется в отдельную копию; исходник не перезаписывается."),
    ("Форматы", "Реестр показывает расширение, описание, доступность чтения/записи и декодер. Формат не считается поддерживаемым только потому, что он присутствует в списке."),
    ("Избранное и рейтинг", "В контекстном меню можно отметить файл избранным, назначить рейтинг от 1 до 5, цветовую метку, тег и альбом. Эти аннотации сохраняются в локальной базе."),
    ("Настройки интерфейса", "В настройках выберите язык, тему и режим панели инструментов: только иконки, только текст или иконки с текстом."),
    ("Производительность", "Миниатюры и предпросмотр загружаются в фоне. Кеш ускоряет повторное открытие. Размер кеша ограничивает число изображений, хранящихся в памяти."),
    ("Резервное копирование", "Перед обновлением схемы базы программа создаёт резервную копию SQLite. Для дополнительной защиты можно копировать каталог данных из %LOCALAPPDATA%\\ImageExplorerProfessional."),
    ("Горячие клавиши", "← / → — предыдущее/следующее изображение; F11 — полноэкранный режим; Esc — выход из полноэкранного режима; F1 — справка; Ctrl+O — добавить папку; Ctrl+Q — выход."),
    ("Устранение неисправностей", "Если OCR недоступен, проверьте установку Tesseract и языковые пакеты. Если файл не открывается, проверьте его доступность и декодер. Для отчёта об ошибке сохраните журнал и точный текст сообщения."),
    ("Папки фотоальбомов", "В левой панели откройте вкладку «Альбомы». Выберите корневую папку, затем нужную подпапку. «Новая папка» создаёт каталог внутри выбранной папки. «Копировать фото сюда» оставляет исходник на месте и регистрирует копию в библиотеке. «Переместить фото сюда» просит подтверждение, переносит файл и обновляет его путь в каталоге. При совпадении имён файл не перезаписывается — подбирается свободное имя."),
    ("Поиск по категориям", "Во вкладке «Поиск» можно сочетать обычный текст, категорию, формат, рейтинг и область поиска. Дополнительно поддерживаются date:2026-03, month:03, size>1mb, width>=2000, ocr:текст и tag:тег. «Похожие на текущее фото» сравнивает pHash выбранного изображения с файлами библиотеки и сортирует результаты по сходству."),
    ("Категории изображений", "Документы, портреты, люди и таблицы могут автоматически добавляться после локального распознавания OCR/OpenCV. Животные, транспорт, пейзажи, интерьеры, еда и другие категории пока назначаются вручную: выберите категорию и нажмите «Назначить категорию текущему фото». Программа не выдаёт неподтверждённую AI-классификацию за факт; автоматическое распознавание этих классов требует локальной модели."),
]

HELP_TOPICS_EN = [
    ("Getting started", "Add one or more folders using Add folder. Folders are retained between sessions. Select All images to browse the combined library."),
    ("Main window", "The library tree is on the left, the preview is in the center, thumbnails are docked at the bottom or right, and properties and analysis panels are on the right."),
    ("Add folder", "Adds a folder to the library and starts scanning it. Existing registered folders are preserved."),
    ("Scanning", "Incremental scanning checks file size and modification time. Unchanged files are skipped. An unavailable folder does not erase the catalog."),
    ("Search", "Searches file names, paths, metadata and saved OCR text. Filter tokens: fav:1, rating:4+, tag:invoice, album:2026, ext:png and ocr:1. Clear the search field or choose Show all to remove the filter."),
    ("Thumbnails", "Select an image with a click. Use Ctrl or Shift for multiple selection. Thumbnail size and spacing are adjusted in the dock title bar."),
    ("Thumbnail position", "The button describes the next action: a right dock offers Bottom; a bottom dock offers Right. The position is saved."),
    ("Previous and Next", "Navigate through the current result set. Left and Right arrow keys are also available when an input field does not have focus."),
    ("Slideshow", "The Play button between Previous and Next starts or pauses the slideshow. The interval is configurable from 1 to 25 seconds."),
    ("Zoom and pan", "Use the mouse wheel to zoom. Drag with the left or middle mouse button to pan. Double-click toggles the zoom level."),
    ("Full screen", "Full-screen mode displays only the image, without panels or controls. Press Esc to exit; the previous main-window state is restored."),
    ("Exact duplicates", "Groups byte-identical files by SHA-256. Check the original before deleting any duplicate."),
    ("Similar images", "Groups visually similar images using perceptual hashes. Results depend on image quality, crop, rotation and threshold."),
    ("Duplicate groups", "Double-click a file to open it. Show all returns to the full library; Clear filter removes the search filter; Back to library hides the groups dock."),
    ("Compare", "Select two images and choose Compare. Use the same zoom and pan position for visual inspection."),
    ("Editor", "The editor saves a processed copy and never overwrites the original. It provides rotation, flip, crop, resize, tone and watermark controls."),
    ("Last editor action", "The editor status line describes the latest parameter changes and reminds you that the original remains unchanged."),
    ("OCR", "OCR runs locally through Tesseract. Tesseract and the requested language data must be installed."),
    ("OCR auto-tune", "Auto-tune tries several preprocessing variants and Tesseract page segmentation modes. It selects the most detected words, then uses line count and confidence as tie-breakers."),
    ("OCR results", "The results window shows text, word boxes and confidence. Copy text or export TXT, CSV, JSON or XLSX. Double-click a word to view its image region."),
    ("Object recognition", "Face, person and document detection uses OpenCV. Results are suggestions and are not an expert assessment."),
    ("Thumbnail context menu", "Right-click a thumbnail for copy, rename, delete, edit, convert, metadata, OCR, rating, tags, albums and other actions."),
    ("Delete", "Normal delete sends a file to the Windows Recycle Bin. Permanent deletion requires a separate confirmation."),
    ("Conversion", "Batch conversion writes copies to a selected folder. Source files are not overwritten. Available formats depend on installed encoders."),
    ("Metadata", "The properties panel shows image information and metadata extracted by the installed decoder."),
    ("Advanced search", "Supported filters: fav:1, rating:4+, tag:invoice, album:2026, ext:png and ocr:1. Tokens can be combined with regular search text."),
    ("Batch processing", "Select files and configure format, maximum dimensions, rotation, flips, autocontrast, grayscale, watermark and rename template. Results are written to a separate folder; originals are preserved."),
    ("Contact sheets", "Creates a thumbnail sheet with configurable columns, image dimensions, spacing and labels. It can process selected images or the current library."),
    ("Compare up to four images", "Displays up to four images in a 2×2 grid with synchronized zoom, pan and an adjustable-opacity overlay of the first two images."),
    ("Histogram", "Displays the intensity distribution of the RGB channels for the selected image."),
    ("EXIF editing", "Edits description, artist, copyright, date/time and software fields. The result is saved as a separate copy; the source is not overwritten."),
    ("Formats", "The registry lists read/write capability and the detected decoder. A format is not considered supported merely because it appears in the list."),
    ("Favorites and rating", "Use the context menu to mark favorites, assign a 1–5 rating, color label, tag or album. Annotations are saved in the local database."),
    ("Interface settings", "Choose language, theme and toolbar mode: icons only, text only, or icons and text."),
    ("Performance", "Thumbnails and previews are loaded in the background. The preview cache speeds up repeated viewing."),
    ("Database backup", "A SQLite backup is created before a schema migration. For extra protection, copy the data folder under %LOCALAPPDATA%\\ImageExplorerProfessional."),
    ("Keyboard shortcuts", "Left/Right navigate; F11 toggles full-screen; Esc exits full-screen; F1 opens help; Ctrl+O adds a folder; Ctrl+Q exits."),
    ("Troubleshooting", "If OCR is unavailable, check Tesseract and language packs. If an image cannot be opened, check file access and decoder availability."),
    ("Photo album folders", "Open the Albums tab in the lower-left workspace. Choose a root folder and then a destination subfolder. New folder creates a directory inside the selected folder. Copy photo here preserves the original and registers a copy in the library. Move photo here asks for confirmation, moves the file and updates its catalog path. Existing files are never overwritten; a free name is generated."),
    ("Category search", "The Search tab combines free text, category, format, rating and search scope. It also supports date:2026-03, month:03, size>1mb, width>=2000, ocr:text and tag:tag. Similar to current photo compares the selected image pHash with the library and sorts matches by similarity."),
    ("Image categories", "Documents, portraits, people and tables can be populated after local OCR/OpenCV analysis. Animals, vehicles, landscapes, interiors, food and other categories are currently assigned manually: choose a category and click Assign category to current photo. Automatic recognition of these classes requires an optional local model; the application does not pretend an unverified classification is a fact."),
]

ACTION_HELP_EN = {
    "Add folder": "Add a folder to the persistent library and scan it.",
    "Scan": "Incrementally indexes the selected folder.",
    "Exact duplicates": "Finds byte-identical files using SHA-256.",
    "Similar photos": "Finds visually similar images using perceptual hashes.",
    "Compare": "Compares two selected images.",
    "Editor": "Opens a non-destructive editor; the original file is preserved.",
    "Recognition": "Runs local OCR and image analysis.",
    "Quarantine": "Moves selected files to a reversible local quarantine.",
    "Convert": "Creates converted copies of selected images.",
    "Previous": "Displays the previous image.",
    "Next": "Displays the next image.",
    "Slideshow": "Starts or pauses automatic image navigation.",
    "Full screen": "Shows only the image. Press Esc to return.",
    "Thumbnail size": "Changes thumbnail dimensions.",
    "Thumbnail spacing": "Changes the distance between thumbnails.",
    "Thumbnail position": "Moves the thumbnail dock between right and bottom.",
    "Settings": "Opens interface, library, OCR and performance settings.",
    "Help": "Opens the searchable user guide.",
    "Batch processing": "Runs non-destructive batch conversion, resizing, rotation, watermarking and renaming.",
    "Contact sheet": "Creates a labelled thumbnail sheet from selected images or the current library.",
    "Compare": "Compares two to four images with synchronized zoom and pan.",
    "Batch processing": "Runs non-destructive batch conversion, resizing, rotation, watermarking and renaming.",
    "Contact sheet": "Creates a labelled thumbnail sheet from selected images or the current library.",
    "Histogram": "Displays the RGB channel histogram for the selected image.",
    "Edit EXIF metadata": "Edits basic EXIF fields and saves copies without overwriting originals.",
    "Copy photo here": "Copies the current image into the selected album folder. The original remains unchanged.",
    "Move photo here": "Moves the current image into the selected album folder after confirmation and updates the library path.",
    "New folder": "Creates a subfolder inside the selected album directory.",
    "Similar to current photo": "Finds images whose perceptual hash is within the selected similarity threshold.",
    "Assign category to current photo": "Adds the selected category tag to the current image for later category searches.",
}

ACTION_HELP = {
    "Добавить папку": "Выберите каталог. Он добавится к сохранённым корням библиотеки и будет просканирован.",
    "Сканировать": "Повторно индексирует выбранную папку, пропуская неизменившиеся файлы.",
    "Точные дубликаты": "Ищет файлы с одинаковым SHA-256.",
    "Похожие фото": "Ищет визуально похожие изображения по перцептивному хешу.",
    "Сравнить": "Сравнивает два выделенных изображения.",
    "Редактор": "Открывает редактор копии изображения. Оригинал не изменяется.",
    "Распознавание": "Запускает локальное OCR и анализ объектов для выбранных изображений или текущей библиотеки.",
    "Карантин": "Перемещает выбранные файлы в локальный карантин, не удаляя их безвозвратно.",
    "Конвертация": "Создаёт копии выбранных изображений в другом формате.",
    "Назад": "Переходит к предыдущему изображению.",
    "Вперёд": "Переходит к следующему изображению.",
    "Автопросмотр": "Запускает или приостанавливает автоматическую смену изображений.",
    "Полный экран": "Показывает только изображение; Esc возвращает в главное окно.",
    "Размер миниатюр": "Изменяет размер эскизов в библиотеке.",
    "Интервал миниатюр": "Изменяет расстояние между эскизами.",
    "Положение миниатюр": "Перемещает панель миниатюр между правой и нижней областями.",
    "Настройки": "Открывает параметры интерфейса, просмотра, OCR, кеша и автопросмотра.",
    "Справка": "Открывает руководство пользователя с поиском по темам.",
    "Пакетная обработка": "Пакетно конвертирует, изменяет размер, поворачивает, отражает, добавляет водяные знаки и переименовывает копии.",
    "Создать контактный лист": "Создаёт лист миниатюр с подписями из выбранных изображений или всей библиотеки.",
    "Гистограмма": "Показывает гистограмму каналов RGB выбранного изображения.",
    "Редактировать EXIF": "Изменяет базовые EXIF-поля и сохраняет копии, не перезаписывая оригиналы.",
    "Копировать фото сюда": "Копирует текущее изображение в выбранную папку альбома, не изменяя оригинал.",
    "Переместить фото сюда": "После подтверждения перемещает текущее изображение и обновляет путь в библиотеке.",
    "Новая папка": "Создаёт подпапку внутри выбранной папки альбома.",
    "Похожие на текущее фото": "Ищет изображения в пределах заданного порога pHash-сходства.",
    "Назначить категорию текущему фото": "Добавляет выбранную категорию к текущему изображению для последующего поиска.",
}


class FullscreenViewer(QWidget):
    closed = Signal()

    def __init__(self, image: QImage, parent=None):
        super().__init__(parent, Qt.WindowType.Window | Qt.WindowType.FramelessWindowHint | Qt.WindowType.WindowStaysOnTopHint)
        self._image = image.copy()
        self.setStyleSheet("background:black;")
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self._esc_requested = False

    def close_from_parent(self):
        self._esc_requested = True
        self.close()

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor(0, 0, 0))
        if self._image.isNull():
            return
        scaled = self._image.scaled(self.size(), Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.SmoothTransformation)
        x = (self.width() - scaled.width()) // 2
        y = (self.height() - scaled.height()) // 2
        painter.drawImage(x, y, scaled)

    def keyPressEvent(self, event):
        if event.key() == Qt.Key.Key_Escape:
            self._esc_requested = True
            self.close()
            event.accept()
            return
        super().keyPressEvent(event)

    def closeEvent(self, event):
        if not self._esc_requested:
            event.ignore()
            return
        self.closed.emit()
        event.accept()


class RecognitionResultsDialog(QDialog):
    def __init__(self, results: list[dict[str, Any]], parent=None):
        super().__init__(parent)
        self.results = results
        self.current: dict[str, Any] = results[0] if results else {}
        self.setWindowTitle("Результаты распознавания")
        self.resize(1000, 700)
        root = QVBoxLayout(self)
        self.file_list = QTreeWidget()
        self.file_list.setHeaderLabels(["Файл", "Слова", "Строки", "Уверенность", "Объекты"])
        self.file_list.header().setSectionResizeMode(0, QHeaderView.ResizeMode.Stretch)
        self.file_list.itemSelectionChanged.connect(self._select_result)
        root.addWidget(self.file_list, 1)
        self.text = QTextEdit()
        self.text.setReadOnly(True)
        self.text.setPlaceholderText("Распознанный текст появится здесь. Выделите фрагмент и нажмите Ctrl+C или кнопку копирования.")
        root.addWidget(self.text, 2)
        self.regions = QTableWidget(0, 7)
        self.regions.setHorizontalHeaderLabels(["Текст", "Уверенность", "X", "Y", "Ширина", "Высота", "Строка"])
        self.regions.horizontalHeader().setSectionResizeMode(0, QHeaderView.ResizeMode.Stretch)
        self.regions.cellDoubleClicked.connect(self._show_region)
        root.addWidget(self.regions, 2)
        buttons = QHBoxLayout()
        for title, callback in [
            ("Копировать весь текст", self.copy_all),
            ("Копировать выделенный фрагмент", self.copy_selected),
            ("Сохранить TXT", self.save_txt),
            ("Сохранить CSV", self.save_csv),
            ("Сохранить JSON", self.save_json),
            ("Сохранить Excel", self.save_xlsx),
            ("Сохранить Word", self.save_word),
        ]:
            button = QPushButton(title)
            button.clicked.connect(callback)
            buttons.addWidget(button)
        close = QPushButton("Закрыть")
        close.clicked.connect(self.accept)
        buttons.addWidget(close)
        root.addLayout(buttons)
        more=QHBoxLayout()
        for title,fn in [("Все области OCR",self.show_overlay),("Найти текст в библиотеке",self.find_text),("Повторить OCR",self.repeat_ocr),("Варианты OCR",self.show_trials)]:
            button=QPushButton(title);button.clicked.connect(fn);more.addWidget(button)
        root.addLayout(more)
        for result in results:
            metrics = result.get("metrics", {})
            item = QTreeWidgetItem([
                result.get("name", Path(result.get("path", "")).name),
                str(metrics.get("words", 0)),
                str(metrics.get("lines", 0)),
                f"{metrics.get('mean_confidence', 0):.1f}%",
                ", ".join(result.get("tags", [])) + (" · Ошибка: " + result["error"] if result.get("error") else ""),
            ])
            item.setData(0, Qt.ItemDataRole.UserRole, result)
            self.file_list.addTopLevelItem(item)
        if self.file_list.topLevelItemCount():
            self.file_list.setCurrentItem(self.file_list.topLevelItem(0))
        else:
            self._display_result({})

    def show_overlay(self):
        if not self.current.get("path"):return
        try:
            with Image.open(self.current["path"]) as raw:
                image=ImageOps.exif_transpose(raw).convert("RGB");ow,oh=image.size;image.thumbnail((1100,760))
            draw=ImageDraw.Draw(image);sx,sy=image.width/ow,image.height/oh
            for r in self.current.get("regions",[]):
                x,y,w,h=r["left"],r["top"],r["width"],r["height"]
                draw.rectangle((x*sx,y*sy,(x+w)*sx,(y+h)*sy),outline="lime" if r.get("confidence",0)>=70 else "red",width=2)
            dlg=QDialog(self);dlg.setWindowTitle("Распознанные области — зелёные: уверенность ≥70%");lay=QVBoxLayout(dlg);label=QLabel();label.setPixmap(pixmap(image));lay.addWidget(label);dlg.exec()
        except Exception as exc:QMessageBox.warning(self,APP_NAME,str(exc))

    def find_text(self):
        parent=self.parent()
        text=self.text.textCursor().selectedText().strip() or self.text.toPlainText().splitlines()[0] if self.text.toPlainText() else ""
        if text and parent and hasattr(parent,"search_edit"):
            parent.search_edit.setText('ocr:"'+text[:160].replace('"','').replace("\n"," ")+'"');self.accept()

    def repeat_ocr(self):
        parent=self.parent();asset=DB.get_asset(self.current.get("asset_id",0))
        if asset and parent and hasattr(parent,"_start_ocr"):
            options={**self.current.get("options",{}),"force_refresh":True};self.accept();QTimer.singleShot(0,lambda:parent._start_ocr([asset],options))

    def show_trials(self):
        trials=self.current.get("trials",[])
        dlg=QDialog(self);dlg.setWindowTitle("Оценки вариантов OCR");lay=QVBoxLayout(dlg);table=QTableWidget(len(trials),6);table.setHorizontalHeaderLabels(["Вариант","PSM","Баллы","Уверенность","Слова","Время, с"])
        for i,trial in enumerate(trials):
            for j,key in enumerate(("variant","psm","score","mean_confidence","words","seconds")):table.setItem(i,j,QTableWidgetItem(str(trial.get(key,""))))
        lay.addWidget(table);dlg.resize(850,450);dlg.exec()

    def _select_result(self):
        items = self.file_list.selectedItems()
        if items:
            self.current = items[0].data(0, Qt.ItemDataRole.UserRole) or {}
            self._display_result(self.current)

    def _display_result(self, result: dict[str, Any]):
        self.text.setPlainText(result.get("text", ""))
        self.text.setPlaceholderText(result.get("error") or "; ".join(result.get("details", [])) or "Текст не обнаружен. Попробуйте автоподбор или другой язык.")
        rows = result.get("regions", [])
        self.regions.setRowCount(len(rows))
        for row, region in enumerate(rows):
            values = [
                region.get("text", ""), region.get("confidence", 0), region.get("left", 0),
                region.get("top", 0), region.get("width", 0), region.get("height", 0),
                region.get("line_num", 0),
            ]
            for col, value in enumerate(values):
                cell = QTableWidgetItem(str(value))
                cell.setData(Qt.ItemDataRole.UserRole, region)
                self.regions.setItem(row, col, cell)

    def copy_all(self):
        QApplication.clipboard().setText(self.text.toPlainText())

    def copy_selected(self):
        if self.text.textCursor().hasSelection():
            self.text.copy()
        else:
            QMessageBox.information(self, APP_NAME, "Сначала выделите фрагмент текста.")

    def save_txt(self):
        path, _ = QFileDialog.getSaveFileName(self, "Сохранить распознанный текст", "ocr-result.txt", "Text (*.txt)")
        if path:
            Path(path).write_text(self.text.toPlainText(), encoding="utf-8")

    def save_csv(self):
        path, _ = QFileDialog.getSaveFileName(self, "Экспорт результатов OCR", "ocr-result.csv", "CSV (*.csv)")
        if not path:
            return
        with open(path, "w", encoding="utf-8-sig", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=["file", "text", "confidence", "left", "top", "width", "height", "line_num"], extrasaction="ignore")
            writer.writeheader()
            for result in self.results:
                for region in result.get("regions", []):
                    writer.writerow({"file": result.get("path", ""), **region})

    def save_json(self):
        path, _ = QFileDialog.getSaveFileName(self, "Сохранить результаты OCR", "ocr-result.json", "JSON (*.json)")
        if path:
            Path(path).write_text(json.dumps(self.results, ensure_ascii=False, indent=2), encoding="utf-8")

    def save_word(self):
        path,_=QFileDialog.getSaveFileName(self,"Экспорт OCR в Word","ocr-result.docx","Word (*.docx)")
        if path:
            try: export_word(path,self.results)
            except Exception as exc: QMessageBox.warning(self,APP_NAME,str(exc))

    def save_xlsx(self):
        path, _ = QFileDialog.getSaveFileName(self, "Экспорт OCR в Excel", "ocr-result.xlsx", "Excel (*.xlsx)")
        if not path:
            return
        try:
            from openpyxl import Workbook
        except Exception as exc:
            QMessageBox.warning(self, APP_NAME, f"Экспорт Excel недоступен: {exc}. Установите openpyxl.")
            return
        workbook = Workbook()
        sheet = workbook.active
        sheet.title = "OCR"
        sheet.append(["Файл", "Текст", "Уверенность", "X", "Y", "Ширина", "Высота", "Строка"])
        for result in self.results:
            for region in result.get("regions", []):
                sheet.append([
                    result.get("path", ""), region.get("text", ""), region.get("confidence", 0),
                    region.get("left", 0), region.get("top", 0), region.get("width", 0),
                    region.get("height", 0), region.get("line_num", 0),
                ])
        workbook.save(path)

    def _show_region(self, row: int, column: int):
        if not self.current or row < 0 or row >= len(self.current.get("regions", [])):
            return
        region = self.current["regions"][row]
        path = self.current.get("path", "")
        try:
            with Image.open(path) as source:
                image = ImageOps.exif_transpose(source).convert("RGB")
                pad = 12
                x0 = max(0, region["left"] - pad)
                y0 = max(0, region["top"] - pad)
                x1 = min(image.width, region["left"] + region["width"] + pad)
                y1 = min(image.height, region["top"] + region["height"] + pad)
                crop = image.crop((x0, y0, x1, y1))
                crop.thumbnail((900,600))
            dialog = QDialog(self)
            dialog.setWindowTitle("Распознанная область")
            layout = QVBoxLayout(dialog)
            label = QLabel()
            label.setPixmap(pixmap(crop))
            label.setAlignment(Qt.AlignmentFlag.AlignCenter)
            layout.addWidget(label)
            text = QLabel(region.get("text", ""))
            layout.addWidget(text)
            dialog.resize(min(900, crop.width + 40), min(700, crop.height + 100))
            dialog.exec()
        except Exception as exc:
            QMessageBox.warning(self, APP_NAME, f"Не удалось показать область: {exc}")


class OCRWorker(QThread):
    result = Signal(list)
    failed = Signal(str)
    progress = Signal(int, int, str, dict)

    def __init__(self, assets: list[dict[str, Any]], options: dict[str, Any]):
        super().__init__()
        self.assets = assets
        self.force_refresh=bool(options.get("force_refresh",False)); self.options={k:v for k,v in options.items() if k!="force_refresh"}
        self.cancel_event = threading.Event()

    def cancel(self):
        self.cancel_event.set()

    def run(self):
        results = []
        cv2 = None
        face_cascade = None
        hog = None
        if any(self.options.get(k) for k in ("faces","people","documents","qr","barcode","tables")):
            try:
                import cv2 as _cv2
                cv2 = _cv2
                face_cascade = cv2.CascadeClassifier(str(Path(cv2.data.haarcascades) / "haarcascade_frontalface_default.xml"))
                hog = cv2.HOGDescriptor()
                hog.setSVMDetector(cv2.HOGDescriptor_getDefaultPeopleDetector())
            except Exception:
                cv2 = None
        try:
            for index, asset in enumerate(self.assets, 1):
                if self.cancel_event.is_set():
                    break
                result = {
                    "path": asset.get("path", ""), "name": asset.get("name", ""),
                    "asset_id": asset.get("id"), "mtime_ns": asset.get("mtime_ns", 0),
                    "root": asset.get("root", ""), "text": "", "regions": [],
                    "metrics": {"words": 0, "lines": 0, "blocks": 0, "mean_confidence": 0, "score": 0},
                    "tags": [], "details": [], "options": dict(self.options),
                }
                self.progress.emit(index,len(self.assets),asset.get("name",""),{"trial":0,"trials":1,"phase":"running"})
                try:
                    if self.options.get("ocr", True):
                        try:
                            current_mtime = Path(asset["path"]).stat().st_mtime_ns
                            cached=None
                            if asset.get("id") and not self.force_refresh:
                                cached=DB.get_recognition_result(asset["id"],current_mtime,self.options.get("language","rus+eng"),self.options)
                            if cached:
                                ocr={k:cached[k] for k in ("engine","language","text","metrics","regions")}
                                ocr["best_config"]=cached["metrics"].get("best_config",{});ocr["trials"]=cached["metrics"].get("trials",[]);ocr["cached"]=True
                            else:
                                ocr = recognize_image(
                                    asset["path"],
                                    language=self.options.get("language", "rus+eng"),
                                    psm=int(self.options.get("psm", 6)),
                                    auto_tune=bool(self.options.get("auto_tune", False)),
                                    cancel_event=self.cancel_event,
                                    progress=lambda i, n, name, metrics, current=index, total=len(self.assets):
                                        self.progress.emit(current, total, f"{asset.get('name', '')}: {name}", {**metrics,"trial":i,"trials":n}),
                                )
                            result.update(ocr)
                            result["asset_id"] = asset.get("id")
                            result["mtime_ns"] = current_mtime
                            result["root"] = asset.get("root", "")
                            result["options"] = dict(self.options)
                            result["metrics"].update(best_config=result.get("best_config",{}),trials=result.get("trials",[]))
                            if result.get("text", "").strip():
                                result["tags"].append("Текст обнаружен")
                        except OcrUnavailableError as exc:
                            result["error"] = str(exc)
                    if any(self.options.get(k) for k in ("faces","people","documents","qr","barcode","tables")):
                        if cv2 is None:
                            result["details"].append("OpenCV недоступен для распознавания объектов.")
                        else:
                            import numpy as np
                            image = cv2.imdecode(np.fromfile(asset["path"], dtype=np.uint8), cv2.IMREAD_COLOR)
                            if image is None:
                                raise ValueError("OpenCV не смог декодировать изображение")
                            h, w = image.shape[:2]
                            max_edge = int(self.options.get("max_edge", 1800))
                            scale = min(1.0, max_edge / max(w, h))
                            if scale < 1:
                                image = cv2.resize(image, (max(1, int(w * scale)), max(1, int(h * scale))))
                            gray = cv2.cvtColor(image, cv2.COLOR_BGR2GRAY)
                            if self.options.get("qr"):
                                value, _, _ = cv2.QRCodeDetector().detectAndDecode(image)
                                if value: result["tags"].append("QR: " + value)
                            if self.options.get("barcode"):
                                if hasattr(cv2, "barcode_BarcodeDetector"):
                                    found, decoded, types, _ = cv2.barcode_BarcodeDetector().detectAndDecodeWithType(image)
                                    if found: result["tags"].extend("Штрихкод: " + x for x in decoded if x)
                                else: result["details"].append("Модуль штрихкодов недоступен.")
                            if self.options.get("tables"):
                                binary = cv2.adaptiveThreshold(gray,255,cv2.ADAPTIVE_THRESH_MEAN_C,cv2.THRESH_BINARY_INV,15,10)
                                horizontal = cv2.morphologyEx(binary,cv2.MORPH_OPEN,cv2.getStructuringElement(cv2.MORPH_RECT,(max(12,gray.shape[1]//20),1)))
                                vertical = cv2.morphologyEx(binary,cv2.MORPH_OPEN,cv2.getStructuringElement(cv2.MORPH_RECT,(1,max(12,gray.shape[0]//20))))
                                intersections = cv2.bitwise_and(horizontal,vertical)
                                if cv2.connectedComponents(intersections)[0] >= 7: result["tags"].append("Возможная табличная сетка")
                            if self.options.get("faces") and face_cascade is not None and not face_cascade.empty():
                                faces = face_cascade.detectMultiScale(gray, scaleFactor=1.1, minNeighbors=int(self.options.get("min_neighbors", 5)), minSize=(24, 24))
                                if len(faces):
                                    result["tags"].append(f"Лица: {len(faces)}")
                            if self.options.get("people") and hog is not None:
                                rects, weights = hog.detectMultiScale(image, winStride=(8, 8), padding=(8, 8), scale=1.05)
                                count = sum(1 for weight in weights if float(weight) >= float(self.options.get("confidence", 0.35)))
                                if count:
                                    result["tags"].append(f"Люди: {count}")
                            if self.options.get("documents"):
                                edges = cv2.Canny(gray, 60, 180)
                                contours, _ = cv2.findContours(edges, cv2.RETR_LIST, cv2.CHAIN_APPROX_SIMPLE)
                                area_total = gray.shape[0] * gray.shape[1]
                                for contour in sorted(contours, key=cv2.contourArea, reverse=True)[:30]:
                                    if cv2.contourArea(contour) < area_total * 0.12:
                                        continue
                                    perimeter = cv2.arcLength(contour, True)
                                    polygon = cv2.approxPolyDP(contour, 0.02 * perimeter, True)
                                    if len(polygon) == 4:
                                        result["tags"].append("Документ/лист")
                                        break
                except OcrUnavailableError as exc:
                    result["error"] = str(exc)
                except Exception as exc:
                    result["error"] = str(exc)
                if not result.get("cancelled"): results.append(result)
                self.progress.emit(index, len(self.assets), asset.get("name", ""), result.get("metrics", {}))
            self.result.emit(results)
        except Exception as exc:
            self.failed.emit(f"{exc}\n{traceback.format_exc(limit=5)}")


class ImageEditDialogV04(QDialog):
    ocrRequested = Signal(dict)

    def __init__(self, asset: dict[str, Any], parent=None):
        super().__init__(parent)
        self.asset = asset
        self._history=[];self._redo=[];self._restoring=False;self._proof_worker=None
        with Image.open(asset["path"]) as opened:
            if opened.width * opened.height > 40_000_000:
                raise ValueError("Редактор поддерживает изображения до 40 мегапикселей.")
            self.source = ImageOps.exif_transpose(opened).convert("RGBA")
        self.last_action = "Оригинал загружен; исходный файл не изменяется."
        self.setWindowTitle("Редактор изображения — 0.4.3")
        self.resize(820, 720)
        root = QVBoxLayout(self)
        form = QFormLayout()
        self.rotate = QComboBox()
        self.rotate.addItems(["0°", "90°", "180°", "270°"])
        self.flip_h = QCheckBox("Отразить по горизонтали")
        self.flip_v = QCheckBox("Отразить по вертикали")
        self.width_box = QSpinBox(); self.width_box.setRange(1, 30000); self.width_box.setValue(self.source.width)
        self.height_box = QSpinBox(); self.height_box.setRange(1, 30000); self.height_box.setValue(self.source.height)
        self.keep_ratio = QCheckBox("Сохранять пропорции"); self.keep_ratio.setChecked(True)
        self.crop_left = QSpinBox(); self.crop_left.setRange(0, self.source.width); self.crop_left.setValue(0)
        self.crop_top = QSpinBox(); self.crop_top.setRange(0, self.source.height); self.crop_top.setValue(0)
        self.crop_right = QSpinBox(); self.crop_right.setRange(1, self.source.width); self.crop_right.setValue(self.source.width)
        self.crop_bottom = QSpinBox(); self.crop_bottom.setRange(1, self.source.height); self.crop_bottom.setValue(self.source.height)
        self.brightness = QSpinBox(); self.brightness.setRange(25, 200); self.brightness.setValue(100)
        self.contrast = QSpinBox(); self.contrast.setRange(25, 200); self.contrast.setValue(100)
        self.saturation = QSpinBox(); self.saturation.setRange(0, 200); self.saturation.setValue(100)
        self.sharpness = QSpinBox(); self.sharpness.setRange(0, 300); self.sharpness.setValue(100)
        self.gamma = QSpinBox(); self.gamma.setRange(25, 300); self.gamma.setValue(100)
        self.exposure = QSpinBox(); self.exposure.setRange(-300, 300); self.exposure.setValue(0)
        self.temperature = QSpinBox(); self.temperature.setRange(-100, 100); self.temperature.setValue(0)
        self.blur = QSpinBox(); self.blur.setRange(0, 10); self.blur.setValue(0)
        self.auto_contrast = QCheckBox("Автоконтраст")
        self.grayscale = QCheckBox("Чёрно-белое изображение")
        self.watermark = QLineEdit(); self.watermark.setPlaceholderText("Необязательно")
        for label, widget in [
            ("Поворот", self.rotate), ("Отражение", self.flip_h), ("", self.flip_v),
            ("Ширина", self.width_box), ("Высота", self.height_box), ("", self.keep_ratio),
            ("Обрезка слева", self.crop_left), ("Обрезка сверху", self.crop_top),
            ("Обрезка справа", self.crop_right), ("Обрезка снизу", self.crop_bottom),
            ("Яркость", self.brightness), ("Контраст", self.contrast),
            ("Насыщенность", self.saturation), ("Резкость", self.sharpness),
            ("Гамма", self.gamma), ("Экспозиция (сотые доли EV)", self.exposure),
            ("Цветовая температура", self.temperature), ("Размытие", self.blur), ("", self.auto_contrast), ("", self.grayscale),
            ("Водяной знак", self.watermark),
        ]:
            if widget in (self.brightness,self.contrast):
                slider=QSlider(Qt.Orientation.Horizontal);slider.setRange(25,200);slider.setValue(100);slider.valueChanged.connect(widget.setValue);widget.valueChanged.connect(slider.setValue)
                h=QHBoxLayout();h.addWidget(slider);h.addWidget(widget);form.addRow(label,h)
            else: form.addRow(label, widget)
        self.dim_label=QLabel();form.addRow("Итоговое разрешение",self.dim_label)
        self.dimension_preview=QLabel();self.dimension_preview.setAlignment(Qt.AlignmentFlag.AlignCenter);self.dimension_preview.setMaximumHeight(100);form.addRow("Форма фото",self.dimension_preview)
        self.width_box.valueChanged.connect(lambda v:self._dimensions("w"));self.height_box.valueChanged.connect(lambda v:self._dimensions("h"))
        for c in (self.crop_left,self.crop_top,self.crop_right,self.crop_bottom):c.valueChanged.connect(lambda v:self._dimensions("w"))
        self.rotate.currentTextChanged.connect(lambda v:self._dimensions("w"));self.keep_ratio.toggled.connect(lambda v:self._dimensions("w"))
        self._dimensions("w")
        root.addLayout(form)
        filters = QHBoxLayout()
        self.filter_list = QListWidget(); self.filter_list.setMaximumHeight(110)
        self.filter_combo = QComboBox(); self.filter_combo.addItems(list(FILTERS))
        add_filter = QPushButton("Добавить эффект"); add_filter.clicked.connect(lambda: self.filter_list.addItem(self.filter_combo.currentText()))
        undo_filter = QPushButton("Убрать последний"); undo_filter.clicked.connect(lambda: self.filter_list.takeItem(self.filter_list.count()-1) if self.filter_list.count() else None)
        clear_filter = QPushButton("Очистить эффекты"); clear_filter.clicked.connect(self.filter_list.clear)
        self.filter_combo.currentTextChanged.connect(lambda name: self.filter_combo.setToolTip(FILTERS[name][0]))
        self.filter_combo.setToolTip(FILTERS[self.filter_combo.currentText()][0])
        for item in (self.filter_combo, add_filter, undo_filter, clear_filter): filters.addWidget(item)
        root.addLayout(filters); root.addWidget(self.filter_list)
        self.filter_list.model().rowsInserted.connect(self._update_action); self.filter_list.model().rowsRemoved.connect(self._update_action)
        actions = QHBoxLayout()
        self.ocr_button = QPushButton("Распознать текст")
        self.ocr_button.clicked.connect(lambda: self.ocrRequested.emit(self.asset))
        actions.addWidget(self.ocr_button)
        for title,fn in [("Отменить параметр",self.undo_edit),("Повторить параметр",self.redo_edit),("Сбросить редактор",self.reset_edit),("До / после",self.preview_edit)]:
            b=QPushButton(title);b.clicked.connect(fn);actions.addWidget(b)
        layers_btn=QPushButton("Слои и ретушь…");layers_btn.clicked.connect(lambda:LayerDialog(self.asset["path"],self).exec());actions.addWidget(layers_btn)
        root.addLayout(actions)
        self.status_line = QLabel(self.last_action)
        self.status_line.setWordWrap(True)
        self.status_line.setStyleSheet("color:#7db7ef;padding:5px;border-top:1px solid #475569;")
        root.addWidget(self.status_line)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Save | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(self.accept); buttons.rejected.connect(self.reject)
        root.addWidget(buttons)
        for control in (self.rotate, self.flip_h, self.flip_v, self.width_box, self.height_box,
                        self.crop_left, self.crop_top, self.crop_right, self.crop_bottom,
                        self.brightness, self.contrast, self.saturation, self.sharpness,
                        self.gamma, self.exposure, self.temperature, self.blur,self.keep_ratio,
                        self.auto_contrast, self.grayscale, self.watermark):
            if hasattr(control, "currentTextChanged"):
                control.currentTextChanged.connect(self._update_action)
            elif hasattr(control, "textChanged"):
                control.textChanged.connect(self._update_action)
            elif hasattr(control, "valueChanged"):
                control.valueChanged.connect(self._update_action)
            elif hasattr(control, "toggled"):
                control.toggled.connect(self._update_action)
        self._initial_state=self.edit_state();self._history=[self._initial_state]

    def edit_state(self):
        result={}
        for k in ("rotate","flip_h","flip_v","width_box","height_box","keep_ratio","crop_left","crop_top","crop_right","crop_bottom","brightness","contrast","saturation","sharpness","gamma","exposure","temperature","blur","auto_contrast","grayscale","watermark"):
            w=getattr(self,k);result[k]=w.currentText() if isinstance(w,QComboBox) else w.isChecked() if isinstance(w,QCheckBox) else w.value() if isinstance(w,QSpinBox) else w.text()
        result["filters"]=[self.filter_list.item(i).text() for i in range(self.filter_list.count())];return result

    def restore_edit(self,state):
        self._restoring=True
        try:
            for k,value in state.items():
                if k=="filters":self.filter_list.clear();self.filter_list.addItems(value);continue
                w=getattr(self,k);w.blockSignals(True)
                if isinstance(w,QComboBox):w.setCurrentText(value)
                elif isinstance(w,QCheckBox):w.setChecked(value)
                elif isinstance(w,QSpinBox):w.setValue(value)
                else:w.setText(value)
                w.blockSignals(False)
            self._dimensions("w");self._update_action()
        finally:self._restoring=False

    def undo_edit(self):
        if len(self._history)>1:self._redo.append(self._history.pop());self.restore_edit(self._history[-1]);log("Редактор","Отмена параметра")
    def redo_edit(self):
        if self._redo:state=self._redo.pop();self._history.append(state);self.restore_edit(state);log("Редактор","Повтор параметра")
    def reset_edit(self):
        self._history.append(self._initial_state);self._redo.clear();self.restore_edit(self._initial_state);log("Редактор","Сброс параметров")
    def preview_edit(self):
        if self._proof_worker and self._proof_worker.isRunning():return
        state=self.edit_state();src=self.source
        self._proof_worker=Task(lambda:render_edit(src,state,900),self);self._proof_worker.ready.connect(self.show_edit_preview);self._proof_worker.failed.connect(lambda err:QMessageBox.warning(self,APP_NAME,err));self._proof_worker.start()
    def show_edit_preview(self,after):
        dlg=QDialog(self);dlg.setWindowTitle("До / после");row=QHBoxLayout(dlg)
        before=self.source.copy();before.thumbnail((500,600));after.thumbnail((500,600))
        for title,img in (("До",before),("После",after)):
            col=QVBoxLayout();col.addWidget(QLabel(title));label=QLabel();label.setPixmap(pixmap(img));col.addWidget(label);row.addLayout(col)
        dlg.exec()
    def reject(self):
        if self._proof_worker and self._proof_worker.isRunning():return
        super().reject()
    def accept(self):
        if self._proof_worker and self._proof_worker.isRunning():return
        super().accept()

    def _dimensions(self,axis):
        sw=max(1,self.crop_right.value()-self.crop_left.value());sh=max(1,self.crop_bottom.value()-self.crop_top.value())
        if self.rotate.currentText() in ("90°","270°"):sw,sh=sh,sw
        if self.keep_ratio.isChecked():
            w=self.height_box if axis=="w" else self.width_box
            value=round(self.width_box.value()*sh/sw) if axis=="w" else round(self.height_box.value()*sw/sh)
            w.blockSignals(True);w.setValue(max(1,value));w.blockSignals(False)
        width,height=self.width_box.value(),self.height_box.value()
        self.dim_label.setText(f"{self.source.width} × {self.source.height} → {width} × {height} пикс. ({width*height/1e6:.2f} Мп)")
        image=self.source.crop((self.crop_left.value(),self.crop_top.value(),max(self.crop_left.value()+1,self.crop_right.value()),max(self.crop_top.value()+1,self.crop_bottom.value())));angle=int(self.rotate.currentText().replace("°",""));image=image.rotate(-angle,expand=True) if angle else image;ratio=min(210/width,95/height);image=image.resize((max(1,int(width*ratio)),max(1,int(height*ratio))),Image.Resampling.BILINEAR);self.dimension_preview.setPixmap(pixmap(image))

    def _update_action(self, *_):
        actions = []
        if self.rotate.currentText() != "0°": actions.append(f"поворот {self.rotate.currentText()}")
        if self.flip_h.isChecked() or self.flip_v.isChecked(): actions.append("отражение")
        if (self.crop_left.value(), self.crop_top.value(), self.crop_right.value(), self.crop_bottom.value()) != (0, 0, self.source.width, self.source.height):
            actions.append("кадрирование")
        if (self.width_box.value(), self.height_box.value()) != (self.source.width, self.source.height): actions.append("изменение размера")
        if self.brightness.value() != 100: actions.append("яркость")
        if self.contrast.value() != 100: actions.append("контраст")
        if self.saturation.value() != 100: actions.append("насыщенность")
        if self.sharpness.value() != 100: actions.append("резкость")
        if self.gamma.value() != 100: actions.append("гамма")
        if self.exposure.value(): actions.append("экспозиция")
        if self.temperature.value(): actions.append("цветовая температура")
        if self.blur.value(): actions.append("размытие")
        if self.auto_contrast.isChecked(): actions.append("автоконтраст")
        if self.grayscale.isChecked(): actions.append("чёрно-белый режим")
        if self.watermark.text().strip(): actions.append("водяной знак")
        if hasattr(self,"filter_list") and self.filter_list.count(): actions.append("эффекты: "+", ".join(self.filter_list.item(i).text() for i in range(self.filter_list.count())))
        self.last_action = "Последнее действие: " + (", ".join(actions) if actions else "изменения не внесены")
        self.status_line.setText(self.last_action)
        if self._history and not self._restoring:
            state=self.edit_state()
            if state!=self._history[-1]:self._history.append(state);self._history=self._history[-51:];self._redo.clear()

    def export_image(self, target: Path, fmt: str = "PNG"):
        image=render_edit(self.source,self.edit_state())
        if target.resolve() == Path(self.asset["path"]).resolve(): raise ValueError("Нельзя заменить оригинал.")
        if fmt.upper() in ("JPEG", "JPG"): image = image.convert("RGB")
        from io import BytesIO
        from .pro_media import write_new
        buffer=BytesIO();image.save(buffer,format=fmt.upper(),**({"quality":93} if fmt.upper() in ("JPEG","WEBP") else {}));write_new(target,buffer.getvalue())
        log("Редактор","Сохранена копия",str(target.name))
        self.last_action = "Изображение обработано и сохранено в новую копию: " + ", ".join(
            part for part in self.last_action.replace("Последнее действие: ", "").split(", ") if part
        )


class SettingsDialog(QDialog):
    def __init__(self, settings, parent=None):
        super().__init__(parent)
        self.settings = settings
        self.setWindowTitle("Настройки Image Explorer Professional")
        self.resize(900, 760)
        root = QVBoxLayout(self)
        scroll = QScrollArea(); scroll.setWidgetResizable(True)
        page_all = QWidget(); sections = QVBoxLayout(page_all)
        scroll.setWidget(page_all); root.addWidget(scroll, 1)
        self.controls = {};self.groups=[]
        search=QLineEdit();search.setPlaceholderText("Поиск настроек…");root.insertWidget(0,search)
        def add_tab(title, fields):
            page = QGroupBox(title)
            form = QFormLayout(page)
            form.setFieldGrowthPolicy(QFormLayout.FieldGrowthPolicy.FieldsStayAtSizeHint)
            form.setLabelAlignment(Qt.AlignmentFlag.AlignLeft)
            for key, label, kind, default, choices, minimum, maximum in fields:
                if kind == "combo":
                    widget = QComboBox()
                    for text, value in choices: widget.addItem(text, value)
                    current = self.settings.value(key, default)
                    idx = widget.findData(current)
                    widget.setCurrentIndex(max(0, idx))
                elif kind == "spin":
                    widget = QSpinBox(); widget.setRange(minimum, maximum); widget.setValue(int(self.settings.value(key, default)))
                elif kind == "check":
                    widget = QCheckBox(); widget.setChecked(str(self.settings.value(key, str(default))).lower() in ("1","true","yes"))
                else:
                    continue
                if isinstance(widget,QComboBox): widget.setMaximumWidth(210); widget.setMinimumWidth(155)
                elif isinstance(widget,QSpinBox): widget.setFixedWidth(100)
                elif isinstance(widget,QCheckBox): widget.setSizePolicy(QSizePolicy.Policy.Fixed,QSizePolicy.Policy.Fixed)
                widget.setAccessibleName(label)
                widget.setToolTip(SETTINGS_HELP[key])
                self.controls[key] = widget
                form.addRow(label, widget)
            sections.addWidget(page);self.groups.append((page,[label for key,label,*_ in fields]))
        add_tab("Интерфейс", [
            ("language","Язык","combo","ru",[("Русский","ru"),("English","en")],0,0),
            ("theme","Тема","combo","system",[("Системная","system"),("Тёмная","dark"),("Светлая","light")],0,0),
            ("toolbar_mode","Панель инструментов","combo","icons_text",[("Иконки и текст","icons_text"),("Только иконки","icons"),("Только текст","text")],0,0),
        ])
        add_tab("Просмотр", [
            ("slideshow_interval","Интервал автопросмотра (сек.)","spin",3,None,1,25),
            ("slideshow_scope","Область автопросмотра","combo","current",[("Текущая папка","current"),("Выбранные миниатюры","selected"),("Вся библиотека","all")],0,0),
            ("slideshow_loop","Зацикливать автопросмотр","check",True,None,0,0),
            ("slideshow_random","Случайный порядок","check",False,None,0,0),
            ("default_zoom","Начальный масштаб (%)","spin",100,None,10,1000),
        ])
        add_tab("Библиотека", [
            ("auto_scan_on_add","Сканировать папку после добавления","check",True,None,0,0),
            ("show_missing_roots","Показывать недоступные папки","check",True,None,0,0),
        ])
        add_tab("Производительность", [
            ("preview_cache_size","Кеш предпросмотра (изображений)","spin",12,None,2,100),
            ("preview_cache_mb","Лимит кеша предпросмотра (МиБ)","spin",128,None,16,1024),
            ("preview_prefetch","Предзагрузка соседних изображений","check",True,None,0,0),
        ])
        add_tab("Распознавание", [
            ("ocr_language","Языки OCR","combo","rus+eng",[("Русский + английский","rus+eng"),("Русский","rus"),("English","eng"),("Немецкий + английский","deu+eng"),("Французский + английский","fra+eng")],0,0),
            ("ocr_psm","Режим страницы Tesseract","combo","6",[("Автоматически","3"),("Единый блок","6"),("Разреженный текст","11"),("Разреженный текст OSD","12")],0,0),
            ("ocr_auto_tune","Автоподбор параметров OCR","check",True,None,0,0),
        ])
        search.textChanged.connect(lambda term:[page.setVisible(not term or term.casefold() in (page.title()+" "+" ".join(labels)).casefold()) for page,labels in self.groups])
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Save | QDialogButtonBox.StandardButton.Cancel | QDialogButtonBox.StandardButton.RestoreDefaults)
        for role, label in [(QDialogButtonBox.StandardButton.Save, "Сохранить настройки"),
                            (QDialogButtonBox.StandardButton.Cancel, "Закрыть без сохранения"),
                            (QDialogButtonBox.StandardButton.RestoreDefaults, "Восстановить настройки по умолчанию")]:
            buttons.button(role).setText(label)
        buttons.accepted.connect(self.accept); buttons.rejected.connect(self.reject)
        buttons.button(QDialogButtonBox.StandardButton.RestoreDefaults).clicked.connect(self._defaults)
        root.addWidget(buttons)

    def _defaults(self):
        defaults = {
            "language":"ru","theme":"system","toolbar_mode":"icons_text",
            "slideshow_interval":3,"slideshow_scope":"current","slideshow_loop":True,"slideshow_random":False,
            "default_zoom":100,"auto_scan_on_add":True,"show_missing_roots":True,
            "preview_cache_size":12,"preview_cache_mb":128,"preview_prefetch":True,"ocr_language":"rus+eng",
            "ocr_psm":"6","ocr_auto_tune":True,
        }
        for key, value in defaults.items():
            widget = self.controls.get(key)
            if isinstance(widget, QComboBox):
                index = widget.findData(value)
                if index >= 0: widget.setCurrentIndex(index)
            elif isinstance(widget, QSpinBox): widget.setValue(value)
            elif isinstance(widget, QCheckBox): widget.setChecked(value)

    def values(self):
        result = {}
        for key, widget in self.controls.items():
            if isinstance(widget, QComboBox): result[key] = widget.currentData()
            elif isinstance(widget, QSpinBox): result[key] = widget.value()
            elif isinstance(widget, QCheckBox): result[key] = widget.isChecked()
        return result


class HelpDialog(QDialog):
    def __init__(self, language="ru", parent=None):
        super().__init__(parent)
        self.language = language
        self.setWindowTitle("Help — Image Explorer Professional" if language == "en" else "Справка — Image Explorer Professional")
        self.resize(1000, 700)
        root = QVBoxLayout(self)
        self.search = QLineEdit(); self.search.setPlaceholderText("Search help topics…" if language == "en" else "Поиск по справке…")
        root.addWidget(self.search)
        body = QHBoxLayout()
        self.tree = QTreeWidget(); self.tree.setHeaderHidden(True); self.tree.setMinimumWidth(210);self.tree.setMaximumWidth(300)
        self.browser = QTextBrowser();nav=QHBoxLayout();back=QPushButton("Назад по справке");forward=QPushButton("Вперёд по справке");self._help_history=[];self._help_index=-1;self._help_nav=False;back.clicked.connect(lambda:self.navigate_help(-1));forward.clicked.connect(lambda:self.navigate_help(1));nav.addWidget(back);nav.addWidget(forward);root.addLayout(nav)
        body.addWidget(self.tree, 1); body.addWidget(self.browser, 3)
        root.addLayout(body, 1)
        topics = HELP_TOPICS_EN if language == "en" else HELP_TOPICS
        action_help = ACTION_HELP_EN if language == "en" else ACTION_HELP
        for title, description in topics:
            item = QTreeWidgetItem([title]); item.setData(0, Qt.ItemDataRole.UserRole, description); self.tree.addTopLevelItem(item)
        actions = QTreeWidgetItem(["Button and command reference" if language == "en" else "Описание кнопок и команд"])
        for title, description in action_help.items():
            child = QTreeWidgetItem([title]); child.setData(0, Qt.ItemDataRole.UserRole, description); actions.addChild(child)
        self.tree.addTopLevelItem(actions); actions.setExpanded(True)
        if parent and hasattr(parent,"_actions"):
            from PySide6.QtCore import QByteArray, QBuffer, QIODevice
            from html import escape
            live=QTreeWidgetItem(["Кнопки главного окна (из интерфейса)"])
            for action in parent._actions.values():
                if not action.text(): continue
                icon=action.icon()
                widget=QToolButton(); widget.setDefaultAction(action); widget.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonTextBesideIcon); widget.resize(widget.sizeHint())
                pix=widget.grab(); payload=QByteArray(); buffer=QBuffer(payload); buffer.open(QIODevice.OpenModeFlag.WriteOnly); pix.save(buffer,"PNG")
                desc=escape(describe(action.text(),action.toolTip()))
                child=QTreeWidgetItem([action.text()]); child.setData(0,Qt.ItemDataRole.UserRole,f'<img src="data:image/png;base64,{bytes(payload.toBase64()).decode()}"><p>{desc}</p>'); live.addChild(child)
            self.tree.addTopLevelItem(live)
        from PySide6.QtCore import QByteArray,QBuffer,QIODevice
        from html import escape
        catalog=QTreeWidgetItem(["Иллюстрированный справочник диалогов"])
        def add_control(group, title, description, widget=None):
            if widget is None:
                widget=QPushButton(title);widget.resize(widget.sizeHint())
            payload=QByteArray(); buffer=QBuffer(payload); buffer.open(QIODevice.OpenModeFlag.WriteOnly); widget.grab().save(buffer,"PNG")
            child=QTreeWidgetItem([title]); child.setData(0,Qt.ItemDataRole.UserRole,f'<img src="data:image/png;base64,{bytes(payload.toBase64()).decode()}"><p>{escape(description)}</p>');group.addChild(child)
        for title,desc in HELP.items():add_control(catalog,title,desc)
        self.tree.addTopLevelItem(catalog)
        if isinstance(parent, SettingsDialog):
            fields = QTreeWidgetItem(["Поля настроек этого окна"])
            for key, field in parent.controls.items():
                add_control(fields, field.accessibleName(), SETTINGS_HELP[key], field)
            self.tree.addTopLevelItem(fields)
        if parent:
            current=QTreeWidgetItem(["Кнопки открытого окна"])
            for w in parent.findChildren(QAbstractButton):
                if w.text().strip() and w.isVisible():add_control(current,w.text(),describe(w.text(),w.toolTip()),w)
            if current.childCount():self.tree.addTopLevelItem(current)
        effects=QTreeWidgetItem(["Эффекты редактора"])
        for name,(desc,_) in FILTERS.items():
            item=QTreeWidgetItem([name]); item.setData(0,Qt.ItemDataRole.UserRole,desc+" В редакторе выберите эффект и нажмите «Добавить эффект». Убрать его можно до сохранения. Оригинал не меняется."); effects.addChild(item)
        self.tree.addTopLevelItem(effects)
        self.tree.itemSelectionChanged.connect(self._show_topic)
        self.search.textChanged.connect(self._filter)
        if self.tree.topLevelItemCount(): self.tree.setCurrentItem(self.tree.topLevelItem(0))
        close = QPushButton("Close" if language == "en" else "Закрыть"); close.clicked.connect(self.accept); root.addWidget(close)

    def navigate_help(self,delta):
        index=self._help_index+delta
        if 0<=index<len(self._help_history):
            self._help_index=index;self._help_nav=True;self.tree.setCurrentItem(self._help_history[index]);self._help_nav=False

    def _show_topic(self):
        selected = self.tree.selectedItems()
        if not selected: return
        item = selected[0]
        if not self._help_nav and (self._help_index<0 or self._help_history[self._help_index] is not item):
            self._help_history=self._help_history[:self._help_index+1]+[item];self._help_index=len(self._help_history)-1
        title = item.text(0)
        description = item.data(0, Qt.ItemDataRole.UserRole) or "Выберите подраздел справки."
        footer = "Use the button tooltip for command-specific help. Press F1 to open this guide." if self.language == "en" else "Для конкретной команды используйте контекстную подсказку кнопки. Горячая клавиша F1 открывает эту справку."
        self.browser.setHtml(f"<h2>{title}</h2><p>{description}</p><hr><p>{footer}</p>")

    def _filter(self, text):
        needle = text.casefold().strip()
        for i in range(self.tree.topLevelItemCount()):
            parent = self.tree.topLevelItem(i)
            visible_parent = not needle or needle in parent.text(0).casefold() or needle in str(parent.data(0,Qt.ItemDataRole.UserRole)).casefold()
            any_child = False
            for j in range(parent.childCount()):
                child = parent.child(j)
                visible = not needle or needle in child.text(0).casefold() or needle in str(child.data(0, Qt.ItemDataRole.UserRole)).casefold()
                child.setHidden(not visible); any_child = any_child or visible
            parent.setHidden(not (visible_parent or any_child))




class BatchWorker(QThread):
    progress = Signal(int, int, str, str)
    finished_result = Signal(dict)
    failed = Signal(str)

    def __init__(self, paths, output_dir, options, queue=None):
        super().__init__();self.queue=queue
        self.paths = list(paths)
        self.output_dir = output_dir
        self.options = dict(options)
        self.cancel_event = threading.Event()

    def cancel(self):
        self.cancel_event.set()

    def run(self):
        try:
            if self.queue:
                result=self.queue.run(self.cancel_event,lambda *args:self.progress.emit(*args));self.finished_result.emit(result);return
            result = process_batch(
                self.paths, self.output_dir, self.options,
                cancel_event=self.cancel_event,
                progress=lambda current, total, name, message:
                    self.progress.emit(current, total, name, message),
            )
            self.finished_result.emit(result)
        except Exception as exc:
            self.failed.emit(f"{exc}\n{traceback.format_exc(limit=5)}")


class BatchProcessingDialog(QDialog):
    def __init__(self, paths: list[str], settings, parent=None):
        super().__init__(parent)
        self.paths = list(paths)
        self.settings = settings
        self.worker = None
        self.queue=BatchQueue(DATA_DIR/"batch_queue.json");self.queue_lock=QLockFile(str(DATA_DIR/"batch_queue.lock"));self.queue_lock.setStaleLockTime(0);self.queue_owned=self.queue_lock.tryLock(0)
        self.setWindowTitle("Пакетная обработка изображений")
        self.resize(720, 640)
        root = QVBoxLayout(self)
        root.addWidget(QLabel(f"Изображений в очереди: {len(self.paths)}"))
        form = QFormLayout()
        self.output_edit = QLineEdit(str(settings.value("batch_output_dir", str(EXPORT_DIR / "batch"))))
        browse = QPushButton("Обзор…")
        browse.clicked.connect(self._browse_output)
        output_row = QHBoxLayout(); output_row.addWidget(self.output_edit, 1); output_row.addWidget(browse)
        output_widget = QWidget(); output_widget.setLayout(output_row)
        form.addRow("Папка результата", output_widget)
        self.format_combo = QComboBox()
        register_formats()
        for value in FORMATS:
            if value == "ORIGINAL" or value in Image.SAVE: self.format_combo.addItem(value, value)
        form.addRow("Формат", self.format_combo)
        description = QLabel(); description.setWordWrap(True)
        self.format_combo.currentIndexChanged.connect(lambda: description.setText(FORMATS[self.format_combo.currentData()]))
        description.setText(FORMATS[self.format_combo.currentData()]); form.addRow("Описание", description)
        self.width_box = QSpinBox(); self.width_box.setRange(0, 30000); self.width_box.setSpecialValueText("Без ограничения"); self.width_box.setValue(0)
        self.height_box = QSpinBox(); self.height_box.setRange(0, 30000); self.height_box.setSpecialValueText("Без ограничения"); self.height_box.setValue(0)
        size_row = QHBoxLayout(); size_row.addWidget(QLabel("Ширина")); size_row.addWidget(self.width_box); size_row.addWidget(QLabel("Высота")); size_row.addWidget(self.height_box)
        size_widget = QWidget(); size_widget.setLayout(size_row)
        form.addRow("Максимальный размер", size_widget)
        self.rotate_combo = QComboBox()
        for value in (0, 90, 180, 270): self.rotate_combo.addItem(f"{value}°", value)
        form.addRow("Поворот", self.rotate_combo)
        self.flip_h = QCheckBox("По горизонтали")
        self.flip_v = QCheckBox("По вертикали")
        self.autocontrast = QCheckBox("Автоконтраст")
        self.grayscale = QCheckBox("Чёрно-белое")
        self.preserve_exif = QCheckBox("Сохранять EXIF, если формат поддерживает")
        self.preserve_exif.setChecked(True)
        for widget in (self.flip_h, self.flip_v, self.autocontrast, self.grayscale, self.preserve_exif):
            form.addRow("", widget)
        self.quality = QSpinBox(); self.quality.setRange(1, 100); self.quality.setValue(92)
        form.addRow("Качество JPEG/WebP", self.quality)
        self.keep_frames=QCheckBox("Сохранять все кадры");self.keep_frames.setChecked(True);form.addRow(self.keep_frames)
        self.max_kb=QSpinBox();self.max_kb.setRange(0,1000000);self.max_kb.setSpecialValueText("Без ограничения");self.max_kb.setSuffix(" КБ");form.addRow("Размер файла не более",self.max_kb)
        self.allow_resize=QCheckBox("Разрешить уменьшение разрешения для лимита");form.addRow(self.allow_resize)
        self.lossless=QCheckBox("Без потерь (PNG или WebP)");form.addRow(self.lossless)
        self.watermark = QLineEdit(); self.watermark.setPlaceholderText("Необязательно")
        form.addRow("Водяной знак", self.watermark)
        self.rename_template = QLineEdit("{name}_{index}")
        form.addRow("Шаблон имени", self.rename_template)
        self.ocr_after=QCheckBox("OCR после преобразования (TXT)");form.addRow(self.ocr_after)
        root.addLayout(form)
        self.progress_bar = QProgressBar(); self.progress_bar.setRange(0, max(1, len(self.paths)))
        root.addWidget(self.progress_bar)
        self.status = QLabel("Оригиналы не изменяются. Результаты будут сохранены в отдельной папке.")
        self.status.setWordWrap(True)
        root.addWidget(self.status)
        buttons = QHBoxLayout()
        self.start_button = QPushButton("Запустить")
        self.start_button.clicked.connect(self.start_batch)
        buttons.addWidget(self.start_button)
        self.cancel_button = QPushButton("Отмена")
        self.cancel_button.clicked.connect(self.cancel_batch)
        buttons.addWidget(self.cancel_button)
        close = QPushButton("Закрыть")
        close.clicked.connect(self.reject)
        buttons.addWidget(close)
        root.addLayout(buttons)
        more=QHBoxLayout()
        for title,fn in [("Продолжить сохранённую очередь",self.resume_queue),("Сбросить очередь",self.reset_queue),("Сохранить профиль",self.save_profile),("Загрузить профиль",self.load_profile)]:
            b=QPushButton(title);b.clicked.connect(fn);more.addWidget(b);b.setEnabled(self.queue_owned)
        root.addLayout(more)
        self.start_button.setEnabled(self.queue_owned)
        if not self.queue_owned:self.status.setText("Очередь занята другим экземпляром программы.")
        else:
            try:
                if self.queue.load():self.status.setText("Найдена сохранённая очередь. Продолжите или сбросьте её.")
            except Exception as exc:self.status.setText("Очередь повреждена: "+str(exc)+". Сбросьте её явно.")
    def _browse_output(self):
        folder = QFileDialog.getExistingDirectory(self, "Папка результата", self.output_edit.text())
        if folder: self.output_edit.setText(folder)

    def start_batch(self):
        if not self.queue_owned or (self.worker and self.worker.isRunning()):return
        if not self.paths:
            QMessageBox.information(self, APP_NAME, "Очередь пуста.")
            return
        output = self.output_edit.text().strip()
        if not output:
            QMessageBox.warning(self, APP_NAME, "Укажите папку результата.")
            return
        options=self.batch_options()
        try:self.queue.create(self.paths,output,options)
        except Exception as exc:QMessageBox.warning(self,APP_NAME,str(exc));return
        self.settings.setValue("batch_output_dir",output);self.launch_queue()

    def batch_options(self):
        return {
            "ocr_after":self.ocr_after.isChecked(),"ocr_language":self.settings.value("ocr_language","rus+eng"),
            "format": self.format_combo.currentData(),
            "keep_frames":self.keep_frames.isChecked(),"max_kb":self.max_kb.value(),"allow_resize":self.allow_resize.isChecked(),"lossless":self.lossless.isChecked(),
            "quality": self.quality.value(),
            "width": self.width_box.value(),
            "height": self.height_box.value(),
            "rotate": self.rotate_combo.currentData(),
            "flip_h": self.flip_h.isChecked(),
            "flip_v": self.flip_v.isChecked(),
            "autocontrast": self.autocontrast.isChecked(),
            "grayscale": self.grayscale.isChecked(),
            "preserve_exif": self.preserve_exif.isChecked(),
            "watermark": self.watermark.text(),
            "rename_template": self.rename_template.text().strip() or "{name}_{index}",
        }
    def launch_queue(self):
        if not self.queue_owned or (self.worker and self.worker.isRunning()):return
        try:data=self.queue.load()
        except Exception as exc:QMessageBox.warning(self,APP_NAME,str(exc));return
        if not data:return
        self.start_button.setEnabled(False);self.progress_bar.setValue(0)
        self.worker=BatchWorker([],data["output"],data["options"],self.queue)
        self.worker.progress.connect(self._progress);self.worker.finished_result.connect(self._done);self.worker.failed.connect(self._failed);self.worker.start()
        self.status.setText("Пакетная очередь выполняется…");log("Пакет","Очередь запущена",f"{len(data['items'])} файлов")

    def resume_queue(self):self.launch_queue()
    def reset_queue(self):
        if not self.queue_owned or (self.worker and self.worker.isRunning()):return
        if QMessageBox.question(self,APP_NAME,"Сбросить сохранённую очередь? Созданные файлы остаются.")==QMessageBox.StandardButton.Yes:
            self.queue.reset();self.status.setText("Очередь сброшена.")
    def save_profile(self):
        self.settings.setValue("batch_profile",json.dumps(self.batch_options(),ensure_ascii=False));self.status.setText("Профиль сохранён.")
    def load_profile(self):
        try:o=json.loads(self.settings.value("batch_profile","{}"))
        except Exception:return
        for key,w in [("quality",self.quality),("width",self.width_box),("height",self.height_box),("max_kb",self.max_kb),("keep_frames",self.keep_frames),("allow_resize",self.allow_resize),("lossless",self.lossless),("flip_h",self.flip_h),("flip_v",self.flip_v),("autocontrast",self.autocontrast),("grayscale",self.grayscale),("preserve_exif",self.preserve_exif),("ocr_after",self.ocr_after),("watermark",self.watermark),("rename_template",self.rename_template),("format",self.format_combo),("rotate",self.rotate_combo)]:
            if key not in o:continue
            if isinstance(w,QCheckBox):w.setChecked(bool(o[key]))
            elif isinstance(w,QSpinBox):w.setValue(int(o[key]))
            elif isinstance(w,QComboBox):w.setCurrentIndex(max(0,w.findData(o[key])))
            elif isinstance(w,QLineEdit):w.setText(str(o[key]))
        self.status.setText("Профиль загружен.")

    def reject(self):
        if self.worker and self.worker.isRunning():self.cancel_batch();return
        if self.queue_owned:self.queue_lock.unlock();self.queue_owned=False
        super().reject()

    def _progress(self, current, total, name, message):
        self.progress_bar.setMaximum(max(1, total))
        self.progress_bar.setValue(current)
        self.status.setText(f"{current}/{total}: {name} — {message}");log("Пакет","Файл обработан",f"{name}: {message}")

    def _done(self, result):
        self.start_button.setEnabled(True)
        self.status.setText(
            f"Готово: обработано {result.get('processed', 0)}, "
            f"ошибок {len(result.get('errors', []))}, отменено {result.get('cancelled', False)}. "
            f"Папка: {result.get('output_dir', '')}"
        )
        QMessageBox.information(self, APP_NAME, self.status.text())

    def _failed(self, message):
        self.start_button.setEnabled(True)
        QMessageBox.critical(self, APP_NAME, message)

    def cancel_batch(self):
        if self.worker and self.worker.isRunning():
            self.worker.cancel()
            self.status.setText("Отмена запрошена; текущий файл будет завершён безопасно.")

    def closeEvent(self, event):
        if self.worker and self.worker.isRunning():
            self.cancel_batch()
            event.ignore()
            return
        if self.queue_owned:self.queue_lock.unlock();self.queue_owned=False
        event.accept()


class ContactSheetDialog(QDialog):
    def __init__(self, paths: list[str], parent=None):
        super().__init__(parent)
        self.paths = list(paths)
        self.setWindowTitle("Создание контактного листа")
        self.resize(540, 420)
        root = QVBoxLayout(self)
        root.addWidget(QLabel(f"Изображений: {len(self.paths)}"))
        form = QFormLayout()
        self.columns = QSpinBox(); self.columns.setRange(1, 10); self.columns.setValue(4)
        self.thumb_width = QSpinBox(); self.thumb_width.setRange(64, 1200); self.thumb_width.setValue(240)
        self.thumb_height = QSpinBox(); self.thumb_height.setRange(64, 1200); self.thumb_height.setValue(180)
        self.spacing = QSpinBox(); self.spacing.setRange(0, 100); self.spacing.setValue(16)
        self.font_size = QSpinBox(); self.font_size.setRange(8, 48); self.font_size.setValue(14)
        self.labels = QCheckBox("Показывать имена файлов"); self.labels.setChecked(True)
        form.addRow("Количество столбцов", self.columns)
        form.addRow("Ширина миниатюры", self.thumb_width)
        form.addRow("Высота миниатюры", self.thumb_height)
        form.addRow("Расстояние", self.spacing)
        form.addRow("Размер подписи", self.font_size)
        form.addRow("", self.labels)
        root.addLayout(form)
        self.output_edit = QLineEdit(str(EXPORT_DIR / "contact_sheet.png"))
        browse = QPushButton("Обзор…"); browse.clicked.connect(self._browse)
        row = QHBoxLayout(); row.addWidget(self.output_edit, 1); row.addWidget(browse)
        widget = QWidget(); widget.setLayout(row)
        root.addWidget(widget)
        buttons = QHBoxLayout()
        create = QPushButton("Создать"); create.clicked.connect(self.create)
        buttons.addWidget(create)
        close = QPushButton("Закрыть"); close.clicked.connect(self.reject)
        buttons.addWidget(close)
        root.addLayout(buttons)

    def _browse(self):
        path, _ = QFileDialog.getSaveFileName(self, "Сохранить контактный лист", self.output_edit.text(), "PNG (*.png);;JPEG (*.jpg);;PDF (*.pdf)")
        if path: self.output_edit.setText(path)

    def create(self):
        try:
            result = create_contact_sheet(
                self.paths, self.output_edit.text(),
                columns=self.columns.value(), thumb_width=self.thumb_width.value(),
                thumb_height=self.thumb_height.value(), spacing=self.spacing.value(),
                show_labels=self.labels.isChecked(), font_size=self.font_size.value(),
            )
            QMessageBox.information(self, APP_NAME, f"Контактный лист создан:\n{result['output']}\nИзображений: {result['created']}\nОшибок: {len(result['errors'])}")
            self.accept()
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, f"Не удалось создать контактный лист: {exc}")


class CompareGraphicsView(QGraphicsView):
    def __init__(self, owner, scene, parent=None):
        super().__init__(scene, parent)
        self.owner = owner
        self.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform)
        self.setDragMode(QGraphicsView.DragMode.ScrollHandDrag)
        self.setTransformationAnchor(QGraphicsView.ViewportAnchor.AnchorUnderMouse)
        self.setResizeAnchor(QGraphicsView.ViewportAnchor.AnchorViewCenter)
        self.setBackgroundBrush(QColor("#111827"))
        self.setMinimumSize(260, 190)

    def wheelEvent(self, event):
        if event.angleDelta().y() > 0:
            self.owner.zoom_by(1.15, self)
        else:
            self.owner.zoom_by(1 / 1.15, self)
        event.accept()


class CompareFourDialog(QDialog):
    def __init__(self, assets: list[dict[str, Any]], parent=None):
        super().__init__(parent)
        self.assets = assets[:4]
        self.views: list[CompareGraphicsView] = []
        self.scenes: list[QGraphicsScene] = []
        self.pixmaps: list[QPixmap] = []
        self._syncing = False
        self._zoom = 100
        self.setWindowTitle("Сравнение изображений — до четырёх")
        self.resize(1400, 900)
        root = QVBoxLayout(self)
        grid_widget = QWidget()
        grid = QGridLayout(grid_widget)
        grid.setSpacing(6)
        for index, asset in enumerate(self.assets):
            scene = QGraphicsScene(self)
            scene.setSceneRect(0, 0, 1200, 900)
            pixmap = QPixmap(asset["path"])
            if pixmap.isNull():
                raise ValueError(f"Не удалось открыть изображение: {asset['path']}")
            pixmap = pixmap.scaled(1100, 800, Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.SmoothTransformation)
            item = scene.addPixmap(pixmap)
            item.setPos((1200 - pixmap.width()) / 2, (900 - pixmap.height()) / 2)
            view = CompareGraphicsView(self, scene)
            view.setToolTip(asset.get("name", Path(asset["path"]).name))
            grid.addWidget(view, index // 2, index % 2)
            self.scenes.append(scene); self.pixmaps.append(pixmap); self.views.append(view)
        root.addWidget(grid_widget, 1)
        controls = QHBoxLayout()
        self.sync_pan = QCheckBox("Синхронное перемещение"); self.sync_pan.setChecked(True)
        controls.addWidget(self.sync_pan)
        self.sync_zoom = QCheckBox("Синхронный масштаб"); self.sync_zoom.setChecked(True)
        controls.addWidget(self.sync_zoom)
        controls.addWidget(QLabel("Масштаб"))
        self.zoom_slider = QSlider(Qt.Orientation.Horizontal); self.zoom_slider.setRange(25, 400); self.zoom_slider.setValue(100)
        self.zoom_slider.valueChanged.connect(self._set_zoom_percent)
        controls.addWidget(self.zoom_slider, 1)
        self.zoom_label = QLabel("100%"); controls.addWidget(self.zoom_label)
        root.addLayout(controls)
        if len(self.assets) >= 2:
            overlay_row = QHBoxLayout()
            self.overlay_enabled = QCheckBox("Наложить второе изображение на первое")
            self.overlay_enabled.toggled.connect(self._toggle_overlay)
            overlay_row.addWidget(self.overlay_enabled)
            overlay_row.addWidget(QLabel("Прозрачность"))
            self.overlay_slider = QSlider(Qt.Orientation.Horizontal); self.overlay_slider.setRange(0, 100); self.overlay_slider.setValue(50)
            self.overlay_slider.valueChanged.connect(self._set_overlay_opacity)
            overlay_row.addWidget(self.overlay_slider, 1)
            root.addLayout(overlay_row)
            overlay = self.scenes[0].addPixmap(self.pixmaps[1])
            overlay.setPos((1200 - self.pixmaps[1].width()) / 2, (900 - self.pixmaps[1].height()) / 2)
            overlay.setZValue(10); overlay.setOpacity(0.5); overlay.setVisible(False)
            self.overlay_item = overlay
        else:
            self.overlay_item = None
        for view in self.views:
            view.horizontalScrollBar().valueChanged.connect(lambda value, source=view: self._sync_scroll(source))
            view.verticalScrollBar().valueChanged.connect(lambda value, source=view: self._sync_scroll(source))
        diff=QPushButton("Карта различий первых двух фото");diff.clicked.connect(self.show_difference);root.addWidget(diff)
        close = QPushButton("Закрыть"); close.clicked.connect(self.accept); root.addWidget(close)
        QTimer.singleShot(0, self._fit_views)

    def show_difference(self):
        if len(self.assets)<2:return
        try:
            im,stats=image_difference(self.assets[0]["path"],self.assets[1]["path"])
            dlg=QDialog(self);dlg.setWindowTitle("Карта различий");lay=QVBoxLayout(dlg)
            label=QLabel(f"Изменено: {stats['changed_percent']}% · средняя разница RGB: {stats['mean_difference']} · размеры: {stats['size_a']} / {stats['size_b']} (сравнение масштабированных копий)");label.setWordWrap(True);lay.addWidget(label)
            im.thumbnail((1050,720));view=QLabel();view.setPixmap(pixmap(im));lay.addWidget(view);dlg.exec()
        except Exception as exc:QMessageBox.warning(self,APP_NAME,str(exc))

    def _fit_views(self):
        for view in self.views:
            view.fitInView(view.scene().sceneRect(), Qt.AspectRatioMode.KeepAspectRatio)

    def zoom_by(self, factor: float, source=None):
        if not self.sync_zoom.isChecked():
            targets = [source or self.views[0]]
        else:
            targets = self.views
        for view in targets:
            view.scale(factor, factor)
        self._zoom = max(25, min(400, int(self._zoom * factor)))
        self._syncing = True
        self.zoom_slider.blockSignals(True); self.zoom_slider.setValue(self._zoom); self.zoom_slider.blockSignals(False)
        self.zoom_label.setText(f"{self._zoom}%")
        self._syncing = False

    def _set_zoom_percent(self, value: int):
        if self._syncing: return
        value = max(25, min(400, int(value)))
        factor = value / max(1, self._zoom)
        targets = self.views if self.sync_zoom.isChecked() else self.views[:1]
        for view in targets: view.scale(factor, factor)
        self._zoom = value
        self.zoom_label.setText(f"{value}%")

    def _sync_scroll(self, source):
        if self._syncing or not self.sync_pan.isChecked(): return
        self._syncing = True
        h = source.horizontalScrollBar().value()
        v = source.verticalScrollBar().value()
        for view in self.views:
            if view is not source:
                view.horizontalScrollBar().setValue(h)
                view.verticalScrollBar().setValue(v)
        self._syncing = False

    def _toggle_overlay(self, checked: bool):
        if self.overlay_item:
            self.overlay_item.setVisible(checked)
            self._set_overlay_opacity(self.overlay_slider.value())

    def _set_overlay_opacity(self, value: int):
        if self.overlay_item:
            self.overlay_item.setOpacity(max(0, min(100, int(value))) / 100.0)




class HistogramWidget(QWidget):
    def __init__(self, image: Image.Image, parent=None):
        super().__init__(parent)
        self.channels = histogram_channels(image)
        self.setMinimumSize(520, 300)

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor("#111827"))
        plot = self.rect().adjusted(36, 16, -16, -30)
        painter.setPen(QPen(QColor("#64748b"), 1))
        painter.drawRect(plot)
        colors = {
            "red": QColor("#ef4444"),
            "green": QColor("#22c55e"),
            "blue": QColor("#3b82f6"),
        }
        max_value = max(max(values) for values in self.channels.values()) or 1
        for name, values in self.channels.items():
            path = QPainterPath()
            for index, value in enumerate(values):
                x = plot.left() + index / 255.0 * plot.width()
                y = plot.bottom() - (value / max_value) * plot.height()
                if index == 0: path.moveTo(x, y)
                else: path.lineTo(x, y)
            painter.setPen(QPen(colors[name], 1.4))
            painter.drawPath(path)
        painter.setPen(QPen(QColor("#cbd5e1"), 1))
        painter.drawText(8, 18, "RGB")
        painter.drawText(plot.left(), self.height() - 8, "0")
        painter.drawText(plot.right() - 12, self.height() - 8, "255")
        painter.end()


class HistogramDialog(QDialog):
    def __init__(self, asset: dict[str, Any], parent=None):
        super().__init__(parent)
        self.setWindowTitle(f"Гистограмма — {asset.get('name', '')}")
        self.resize(720, 420)
        root = QVBoxLayout(self)
        with Image.open(asset["path"]) as opened:
            image = ImageOps.exif_transpose(opened).convert("RGB")
        root.addWidget(HistogramWidget(image, self), 1)
        stats = image.resize((1, 1)).getpixel((0, 0))
        root.addWidget(QLabel(f"RGB средний цвет-проба: R={stats[0]}  G={stats[1]}  B={stats[2]}"))
        close = QPushButton("Закрыть"); close.clicked.connect(self.accept); root.addWidget(close)


class MetadataEditorDialog(QDialog):
    def __init__(self, assets: list[dict[str, Any]], parent=None):
        super().__init__(parent)
        self.assets = list(assets)
        self.setWindowTitle("Редактор EXIF-метаданных")
        self.resize(700, 500)
        root = QVBoxLayout(self)
        root.addWidget(QLabel(
            f"Изображений: {len(self.assets)}. Изменения будут записаны в копии; исходные файлы останутся без изменений."
        ))
        initial = {}
        try:
            initial = read_exif_fields(self.assets[0]["path"]) if self.assets else {}
        except Exception:
            initial = {}
        form = QFormLayout()
        self.fields = {}
        labels = {
            "description": "Описание",
            "artist": "Автор",
            "copyright": "Авторские права",
            "datetime": "Дата/время EXIF",
            "software": "Программа",
        }
        for key, label in labels.items():
            edit = QLineEdit(initial.get(key, ""))
            self.fields[key] = edit
            form.addRow(label, edit)
        root.addLayout(form)
        self.output_edit = QLineEdit(str(EXPORT_DIR / "metadata"))
        browse = QPushButton("Обзор…"); browse.clicked.connect(self._browse)
        row = QHBoxLayout(); row.addWidget(self.output_edit, 1); row.addWidget(browse)
        widget = QWidget(); widget.setLayout(row)
        root.addWidget(QLabel("Папка для копий"))
        root.addWidget(widget)
        note = QLabel("Поддерживаются базовые EXIF-поля Description, Artist, Copyright, DateTime и Software. IPTC/XMP/GPS/ICC требуют отдельного ExifTool-интегратора.")
        note.setWordWrap(True); root.addWidget(note)
        buttons = QHBoxLayout()
        save = QPushButton("Сохранить копии"); save.clicked.connect(self.save_copies); buttons.addWidget(save)
        close = QPushButton("Закрыть"); close.clicked.connect(self.reject); buttons.addWidget(close)
        root.addLayout(buttons)

    def _browse(self):
        folder = QFileDialog.getExistingDirectory(self, "Папка для копий", self.output_edit.text())
        if folder: self.output_edit.setText(folder)

    def save_copies(self):
        output = Path(self.output_edit.text().strip())
        if not str(output):
            QMessageBox.warning(self, APP_NAME, "Укажите папку для копий.")
            return
        fields = {key: widget.text() for key, widget in self.fields.items()}
        successes, errors = [], []
        for asset in self.assets:
            source = Path(asset["path"])
            target = output / f"{source.stem}_metadata{source.suffix}"
            try:
                successes.append(write_exif_copy(source, target, fields))
            except Exception as exc:
                errors.append(f"{source.name}: {exc}")
        message = f"Создано копий: {len(successes)}. Ошибок: {len(errors)}."
        if errors: message += "\n" + "\n".join(errors[:10])
        QMessageBox.information(self, APP_NAME, message)
        if successes: self.accept()


class SimilarWorker(QThread):
    result=Signal(dict); failed=Signal(str)
    def __init__(self, root, threshold, reference, exact=False):
        super().__init__(); self.root=root; self.threshold=threshold; self.reference=reference;self.exact=exact
    def run(self):
        try:
            assets=DB.get_all_ok(self.root)
            if self.exact:
                if self.reference:
                    sha=self.reference.get("sha256")
                    if not sha:raise ValueError("Для текущего файла отсутствует SHA-256. Выполните сканирование.")
                    assets=[a for a in assets if a.get("sha256")==sha]
                    if not any(a.get("id")==self.reference.get("id") for a in assets):assets.append(self.reference)
                self.result.emit(find_exact_duplicates(assets))
            else:self.result.emit(reference_matches(assets,self.reference,self.threshold) if self.reference else find_similar_images(assets,self.threshold))
        except Exception as exc: self.failed.emit(str(exc))


class CollageSource(QListWidget):
    def mimeData(self, items):
        mime=QMimeData()
        mime.setUrls([QUrl.fromLocalFile(item.data(Qt.ItemDataRole.UserRole)) for item in items])
        return mime


class CollageQueue(QListWidget):
    def dragEnterEvent(self,event):
        if event.source()==self or event.mimeData().hasUrls(): event.acceptProposedAction()
        else: event.ignore()
    def dragMoveEvent(self,event):
        if event.source()==self or event.mimeData().hasUrls(): event.acceptProposedAction()
        else: event.ignore()
    def dropEvent(self,event):
        if event.source()==self: super().dropEvent(event); return
        if event.mimeData().hasUrls():
            for url in event.mimeData().urls():
                if url.isLocalFile(): self.add_path(url.toLocalFile())
            event.setDropAction(Qt.DropAction.CopyAction); event.accept()
    def add_path(self,path):
        if self.count()>=200 or not Path(path).is_file(): return
        item=QListWidgetItem(Path(path).name); item.setToolTip(path); item.setData(Qt.ItemDataRole.UserRole,path)
        self.addItem(item)


class CollageWorker(QThread):
    ready=Signal(tuple); failed=Signal(str)
    def __init__(self, paths, target, columns, gap, cell, rows=None, vertical=False):
        super().__init__(); self.args=(paths,target,columns,gap,cell,"#ffffff",rows,vertical)
    def run(self):
        try: self.ready.emit(compose_images(*self.args))
        except Exception as exc: self.failed.emit(str(exc))


class CollageDialog(QDialog):
    def __init__(self, assets, selected, parent=None):
        super().__init__(parent); self.worker=None
        self.setWindowTitle("Склейка изображений / Image collage"); self.resize(880,660)
        root=QVBoxLayout(self)
        root.addWidget(QLabel("Перетащите файлы из библиотеки в правый список. Меняйте порядок перетаскиванием. Оригиналы не изменяются."))
        self.search=QLineEdit(); self.search.setPlaceholderText("Поиск в библиотеке")
        root.addWidget(self.search)
        lists=QHBoxLayout(); left=QVBoxLayout(); right=QVBoxLayout()
        left.addWidget(QLabel("Библиотека")); right.addWidget(QLabel("Порядок в коллаже"))
        self.source=CollageSource(); self.source.setDragEnabled(True); self.source.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.queue=CollageQueue(); self.queue.setDragDropMode(QAbstractItemView.DragDropMode.DragDrop); self.queue.setDefaultDropAction(Qt.DropAction.MoveAction); self.queue.setAcceptDrops(True)
        left.addWidget(self.source); right.addWidget(self.queue)
        lists.addLayout(left); lists.addLayout(right); root.addLayout(lists,1)
        for asset in assets:
            path=asset["path"]; item=QListWidgetItem(asset.get("name") or Path(path).name)
            item.setData(Qt.ItemDataRole.UserRole,path); item.setToolTip(path)
            if parent and int(asset["id"]) in parent.thumb_items: item.setIcon(parent.thumb_items[int(asset["id"])].icon())
            self.source.addItem(item)
        for asset in selected: self.queue.add_path(asset["path"])
        self.search.textChanged.connect(lambda text:[self.source.item(i).setHidden(text.casefold() not in self.source.item(i).toolTip().casefold()) for i in range(self.source.count())])
        row=QHBoxLayout()
        for name,fn in [("Добавить выбранные",lambda:[self.queue.add_path(i.data(Qt.ItemDataRole.UserRole)) for i in self.source.selectedItems()]),("Удалить из списка",lambda:self.queue.takeItem(self.queue.currentRow()) if self.queue.currentRow()>=0 else None),("Выше",lambda:self.move_item(-1)),("Ниже",lambda:self.move_item(1)),("Очистить список",self.queue.clear)]:
            button=QPushButton(name); button.clicked.connect(fn); row.addWidget(button)
        root.addLayout(row)
        form=QFormLayout()
        self.cols=QSpinBox(); self.cols.setRange(1,20); self.cols.setValue(2)
        self.rows=QSpinBox();self.rows.setRange(0,200);self.rows.setSpecialValueText("Автоматически");self.rows.setValue(0)
        self.order=QComboBox();self.order.addItems(["По строкам (слева направо)","По столбцам (сверху вниз)"])
        self.gap=QSpinBox(); self.gap.setRange(0,100); self.gap.setValue(8)
        self.cell=QSpinBox(); self.cell.setRange(64,2048); self.cell.setValue(512)
        form.addRow("Столбцы",self.cols);form.addRow("Строки",self.rows);form.addRow("Порядок заполнения",self.order); form.addRow("Промежуток, пикс.",self.gap); form.addRow("Размер ячейки, пикс.",self.cell)
        root.addLayout(form)
        self.status=QLabel("PNG; до 200 файлов; до 40 млн пикселей. GIF — первый кадр."); root.addWidget(self.status)
        self.preview_button=QPushButton("Предварительный просмотр");self.preview_button.clicked.connect(self.preview_collage);root.addWidget(self.preview_button)
        self.preview_label=QLabel();self.preview_label.setAlignment(Qt.AlignmentFlag.AlignCenter);root.addWidget(self.preview_label)
        self.saved_path=None
        self.save=QPushButton("Создать PNG…"); self.save.clicked.connect(self.create); root.addWidget(self.save)
        close=QPushButton("Закрыть"); close.clicked.connect(self.close); root.addWidget(close)
    def move_item(self,delta):
        index=self.queue.currentRow(); end=index+delta
        if index>=0 and 0<=end<self.queue.count():
            item=self.queue.takeItem(index); self.queue.insertItem(end,item); self.queue.setCurrentRow(end)
    def preview_collage(self):
        paths=[self.queue.item(i).data(Qt.ItemDataRole.UserRole) for i in range(self.queue.count())]
        try:
            im=compose_images(paths,None,self.cols.value(),min(8,self.gap.value()),min(128,self.cell.value()),rows=self.rows.value() or None,vertical=self.order.currentIndex()==1,preview=True)
            im.thumbnail((700,280));self.preview_label.setPixmap(pixmap(im));self.status.setText("Предварительный просмотр матрицы.")
        except Exception as exc:self.status.setText(str(exc))
    def create(self):
        paths=[self.queue.item(i).data(Qt.ItemDataRole.UserRole) for i in range(self.queue.count())]
        if len(paths)<2: self.status.setText("Добавьте минимум два файла."); return
        target,_=QFileDialog.getSaveFileName(self,"Сохранить коллаж",str(EXPORT_DIR/"collage.png"),"PNG (*.png)")
        if not target: return
        self.save.setEnabled(False); self.status.setText("Создание…")
        self.worker=CollageWorker(paths,target,self.cols.value(),self.gap.value(),self.cell.value(),self.rows.value() or None,self.order.currentIndex()==1)
        self.worker.ready.connect(lambda size:self.collage_done(target,size))
        self.worker.failed.connect(lambda error:self.status.setText("Ошибка: "+error))
        self.worker.finished.connect(lambda:self.save.setEnabled(True)); self.worker.start()
    def collage_done(self,target,size):
        self.saved_path=target;self.status.setText(f"Готово: {size[0]} × {size[1]} · {target}")
        if self.worker and self.worker.isRunning():self.worker.finished.connect(self.accept)
        else:self.accept()
    def reject(self):
        if self.worker and self.worker.isRunning(): return
        super().reject()
    def closeEvent(self,event):
        if self.worker and self.worker.isRunning(): event.ignore(); return
        super().closeEvent(event)


class DialogHelpFilter(QObject):
    def eventFilter(self,widget,event):
        if event.type()==QEvent.Type.Show and isinstance(widget,QDialog) and not isinstance(widget,(HelpDialog,QFileDialog,QInputDialog,QMessageBox)) and not getattr(widget,"_iep_help_installed",False):
            widget._iep_help_installed=True
            shortcut=QShortcut(QKeySequence("F1"),widget);shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut);shortcut.activated.connect(lambda w=widget:HelpDialog("ru",w).exec());widget._iep_help_shortcut=shortcut
            for btn in widget.findChildren(QAbstractButton):
                if btn.text():btn.setWhatsThis(describe(btn.text(),btn.toolTip()))
        return False

class MainWindow(AlbumWorkspaceMixin, MainWindowV03):
    def __init__(self):
        self.journal=install_journal()
        self._group_preview_serial=0
        self._extra_panes=[]
        self.current_asset = None
        self._movie = None
        self._quick_source = QImage()
        self._quick_ops = {"brightness":100,"contrast":100,"angle":0,"mirror":False}
        self._fullscreen_window = None
        self._ocr_worker = None
        self._editor_dialog = None
        self._slideshow_timer = None
        self._slideshow_active = False;self._slideshow_sequence=[];self._slideshow_index=-1
        self._context_asset = None
        self._custom_search_results = None
        self._preserve_custom_search = False
        super().__init__()
        self._install_album_workspace()
        self.setWindowTitle(f"{APP_NAME} — {__version__} Ultimate")
        self.toolbar.setObjectName("IEPMainToolbar")
        self._slideshow_timer = QTimer(self)
        self._slideshow_timer.timeout.connect(self._slideshow_advance)
        self.thumb_dock.dockLocationChanged.connect(self._update_thumb_position_button)
        self.thumb_list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.thumb_list.customContextMenuRequested.connect(self._thumbnail_context_menu)
        self._install_group_controls()
        self._update_thumb_position_button()
        self._apply_toolbar_mode()
        self._install_help_shortcut()
        self._apply_tooltips()
        self.ocr_cancel=QPushButton("Отменить OCR");self.ocr_cancel.hide();self.ocr_cancel.clicked.connect(lambda:self._ocr_worker.cancel() if self._ocr_worker else None);self.statusBar().addPermanentWidget(self.ocr_cancel)

    def _build_ui(self):
        super()._build_ui()
        self.zoom_slider.setRange(10,1000)
        self.thumb_dock.setMinimumHeight(100);self.thumb_dock.setMinimumWidth(120)
        self.setStyleSheet(self.styleSheet()+" QMainWindow::separator {width:9px;height:9px;background:#526275;} QMainWindow::separator:hover {background:#459ce2;}")
        self.slide_btn = QToolButton()
        self.slide_btn.setText("▶")
        self.slide_btn.setToolTip("Автопросмотр: запуск / пауза")
        self.slide_btn.clicked.connect(self.toggle_slideshow)
        center_layout = self.prev_btn.parentWidget().layout()
        header_layout = center_layout.itemAt(0).layout()
        for label,tip,callback in [
            ("☀ Яркость","Яркость только в просмотре",lambda: self._quick_adjust("brightness")),
            ("◐ Контраст","Контраст только в просмотре",lambda: self._quick_adjust("contrast")),
            ("↻ 90°","Поворот направо на 90°",lambda: self._quick_adjust("angle")),
            ("⇆ Отразить","Отражение по горизонтали",lambda: self._quick_adjust("mirror")),
            ("↺ Сброс","Сброс визуальных поправок",lambda: self._quick_adjust("reset"))]:
            button=QToolButton(); button.setText(label); button.setToolTip(tip); button.clicked.connect(callback)
            header_layout.insertWidget(header_layout.indexOf(self.prev_btn),button)
        next_index = header_layout.indexOf(self.next_btn)
        header_layout.insertWidget(next_index, self.slide_btn)
        self.search_edit.setPlaceholderText("Поиск по библиотеке… Например: найди чеки за март")
        self.search_edit.setToolTip("Можно искать по имени, тегам или ранее распознанному тексту. Например: покажи чеки в марте 2026 года, ext:png, rating:4+, ocr:смета.")

    def _build_menus_v03(self):
        super()._build_menus_v03()
        for text,fn in [("Уменьшить размер файла…",self.open_compression),("Слои и ретушь…",self.open_layers),("Разделить рабочую область…",self.split_workspace)]:
            action=QAction(text,self);action.triggered.connect(fn);self.menu_tools.addAction(action)
        for text,fn in [("Остановить автопросмотр",self.stop_slideshow),("Журнал действий сеанса…",self.open_journal),("Проверить графические форматы…",self.probe_formats),("Хронологическая лента",self.timeline)]:
            action=QAction(text,self);action.triggered.connect(fn);self.menu_tools.addAction(action)
        self.settings_menu = self.menuBar().addMenu("Настройки")
        self.settings_action = QAction("Открыть настройки…", self)
        self.settings_action.setToolTip("Настройки интерфейса, просмотра, библиотеки, OCR и производительности.")
        self.settings_action.triggered.connect(self.open_settings)
        self.settings_menu.addAction(self.settings_action)
        self.menu_tools.addSeparator()
        self.batch_action = QAction("Пакетная обработка", self)
        self.batch_action.setToolTip("Пакетно конвертирует, изменяет размер, поворачивает, отражает и маркирует копии изображений.")
        self.batch_action.triggered.connect(self.open_batch_processing)
        self.menu_tools.addAction(self.batch_action)
        self.contact_sheet_action = QAction("Создать контактный лист…", self)
        self.contact_sheet_action.setToolTip("Создаёт лист миниатюр с подписями файлов.")
        self.contact_sheet_action.triggered.connect(self.create_contact_sheet)
        self.menu_tools.addAction(self.contact_sheet_action)
        collage_action = QAction("Склеить изображения…", self); collage_action.triggered.connect(self.open_collage); self.menu_tools.addAction(collage_action)
        self.histogram_action = QAction("Гистограмма…", self)
        self.histogram_action.triggered.connect(self.show_histogram)
        self.menu_tools.addAction(self.histogram_action)
        self.metadata_edit_action = QAction("Редактировать EXIF…", self)
        self.metadata_edit_action.triggered.connect(self.edit_metadata)
        self.menu_tools.addAction(self.metadata_edit_action)

    def _install_group_controls(self):
        container = QWidget()
        layout = QVBoxLayout(container); layout.setContentsMargins(4, 4, 4, 4)
        row = QHBoxLayout()
        self.groups_status = QLabel("Фильтр: нет · Выбрано: 0")
        row.addWidget(self.groups_status, 1)
        self.groups_tree.itemSelectionChanged.connect(self._update_group_status)
        self._group_buttons = []
        for title, callback in [
            ("Показать всё", self.show_all_images),
            ("Очистить фильтр", self.clear_library_filter),
            ("Назад к библиотеке", self.return_to_library),
        ]:
            button = QPushButton(title); button.clicked.connect(callback); row.addWidget(button); self._group_buttons.append(button)
        layout.addLayout(row);self.group_thumbs=QCheckBox("Отображать миниатюры");self.group_thumbs.setChecked(True);self.group_thumbs.toggled.connect(self._update_group_thumbnails);layout.addWidget(self.group_thumbs);layout.addWidget(self.groups_tree, 1)
        self.groups_dock.setWidget(container)
        self._update_group_status();self._update_group_thumbnails(True)

    def _install_help_shortcut(self):
        self.journal_shortcut=QShortcut(QKeySequence("Ctrl+Shift+L"),self);self.journal_shortcut.activated.connect(self.open_journal)
        self.help_shortcut = QShortcut(QKeySequence("F1"), self)
        self.help_shortcut.activated.connect(self.show_help)

    def _apply_tooltips(self):
        for action in self._actions.values():
            label = action.text()
            for key, description in ACTION_HELP.items():
                if key.casefold() in label.casefold():
                    action.setToolTip(description)
                    break
        self.prev_btn.setToolTip(ACTION_HELP["Назад"])
        self.next_btn.setToolTip(ACTION_HELP["Вперёд"])
        self.slide_btn.setToolTip(ACTION_HELP["Автопросмотр"])
        self.full_btn.setToolTip(ACTION_HELP["Полный экран"])
        self.thumb_size_slider.setToolTip(ACTION_HELP["Размер миниатюр"])
        self.thumb_spacing_slider.setToolTip(ACTION_HELP["Интервал миниатюр"])
        self.thumb_position_btn.setToolTip(ACTION_HELP["Положение миниатюр"])

    def _apply_toolbar_mode(self):
        mode = self.settings.value("toolbar_mode", "icons_text")
        if mode == "icons":
            self.toolbar.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonIconOnly)
        elif mode == "text":
            self.toolbar.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonTextOnly)
        else:
            self.toolbar.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonTextBesideIcon)
        standard = QApplication.style()
        icons = {
            "add": QStyle.StandardPixmap.SP_DirOpenIcon,
            "scan": QStyle.StandardPixmap.SP_BrowserReload,
            "exact": QStyle.StandardPixmap.SP_FileDialogDetailedView,
            "similar": QStyle.StandardPixmap.SP_FileDialogContentsView,
            "compare": QStyle.StandardPixmap.SP_FileDialogInfoView,
            "edit": QStyle.StandardPixmap.SP_FileDialogContentsView,
            "recognition": QStyle.StandardPixmap.SP_MessageBoxInformation,
            "quarantine": QStyle.StandardPixmap.SP_TrashIcon,
            "convert": QStyle.StandardPixmap.SP_DriveHDIcon,
        }
        for key, pixmap in icons.items():
            action = self._actions.get(key)
            if action: action.setIcon(standard.standardIcon(pixmap))

    def _set_language(self, language: str):
        super()._set_language(language)
        if hasattr(self, "settings_menu"):
            self.settings_menu.setTitle("Settings" if language == "en" else "Настройки")
            self.settings_action.setText("Open settings…" if language == "en" else "Открыть настройки…")
        if hasattr(self, "batch_action"):
            self.batch_action.setText("Batch processing…" if language == "en" else "Пакетная обработка")
            self.contact_sheet_action.setText("Create contact sheet…" if language == "en" else "Создать контактный лист…")
            self.histogram_action.setText("Histogram…" if language == "en" else "Гистограмма…")
            self.metadata_edit_action.setText("Edit EXIF metadata…" if language == "en" else "Редактировать EXIF…")
        if hasattr(self, "slide_btn"):
            self.slide_btn.setToolTip("Start / pause slideshow" if language == "en" else "Автопросмотр: запуск / пауза")
        if hasattr(self, "search_edit"):
            self.search_edit.setPlaceholderText("Search… fav:1 rating:4+ tag:invoice album:2026 ext:png ocr:1" if language == "en" else "Поиск… fav:1 rating:4+ tag:invoice album:2026 ext:png ocr:1")
        if hasattr(self, "thumb_position_btn"):
            self._update_thumb_position_button()
        self._update_album_language(language)

    def _update_thumb_position_button(self, *_):
        if not hasattr(self, "thumb_position_btn"): return
        area = self.dockWidgetArea(self.thumb_dock)
        english = self.settings.value("language", "ru") == "en"
        if area == Qt.DockWidgetArea.RightDockWidgetArea:
            self.thumb_position_btn.setText("Bottom ▾" if english else "Снизу ▾")
            self.thumb_position_btn.setToolTip("Move thumbnails to the bottom" if english else "Переместить миниатюры вниз")
            try: self.thumb_position_btn.clicked.disconnect()
            except Exception: pass
            self.thumb_position_btn.clicked.connect(self.move_thumbnails_bottom)
        else:
            self.thumb_position_btn.setText("Right ▸" if english else "Справа ▸")
            self.thumb_position_btn.setToolTip("Move thumbnails to the right" if english else "Переместить миниатюры вправо")
            try: self.thumb_position_btn.clicked.disconnect()
            except Exception: pass
            self.thumb_position_btn.clicked.connect(self.move_thumbnails_right)

    def move_thumbnails_right(self):
        super().move_thumbnails_right()
        self.settings.setValue("thumbnail_dock_area", "right")
        self._update_thumb_position_button()
        self.settings.setValue("window_state", self.saveState())

    def move_thumbnails_bottom(self):
        super().move_thumbnails_bottom()
        self.settings.setValue("thumbnail_dock_area", "bottom")
        self._update_thumb_position_button()
        self.settings.setValue("window_state", self.saveState())

    def _toggle_fullscreen(self):
        if self._fullscreen_window is not None:
            self._fullscreen_window.close()
            return
        image = self.preview.image
        if image.isNull():
            return
        self._fullscreen_was_maximized = self.isMaximized()
        self._fullscreen_window = FullscreenViewer(image)
        self._fullscreen_window.closed.connect(self._restore_main_after_fullscreen)
        self.hide()
        self._fullscreen_window.showFullScreen()
        self._fullscreen_window.setFocus()

    def _restore_main_after_fullscreen(self):
        self._fullscreen_window = None
        if self._fullscreen_was_maximized:
            self.showMaximized()
        else:
            self.showNormal()
        self.raise_()
        self.activateWindow()

    def start_scan(self,root):
        log("Библиотека","Запущено сканирование",str(root))
        return super().start_scan(root)

    def _analysis_done(self,result,mode):
        log("Поиск","Анализ завершён",f"{mode}: групп {result.get('group_count',0)}")
        return super()._analysis_done(result,mode)

    def _analysis_failed(self,message):
        log("Ошибка","Анализ",str(message));return super()._analysis_failed(message)

    def _scan_done(self, result: dict):
        log("Библиотека","Сканирование завершено",f"Найдено: {result.get('scanned',0)}, обновлено: {result.get('indexed',0)}, ошибок: {result.get('errors',0)}")
        self._set_busy(False)
        self._restore_roots()
        self.current_root = ""
        self.settings.setValue("last_root", "")
        if self.roots_tree.topLevelItemCount():
            self.roots_tree.setCurrentItem(self.roots_tree.topLevelItem(0))
        self.reload_assets(reset=True)
        self.status_label.setText(
            f"Сканирование завершено: просмотрено {result.get('scanned', 0)}, "
            f"добавлено {result.get('indexed', 0)}, пропущено {result.get('skipped', 0)}, "
            f"ошибок {result.get('errors', 0)}. Показана вся библиотека."
        )

    def choose_folder(self):
        start = self.current_root or str(Path.home())
        folder = QFileDialog.getExistingDirectory(self, "Выберите папку с изображениями", start)
        if not folder:
            return
        self._add_root(folder)
        auto_scan = str(self.settings.value("auto_scan_on_add", "true")).lower() in ("1", "true", "yes")
        if auto_scan:
            self.start_scan(folder)
        else:
            self.status_label.setText("Папка добавлена в библиотеку. Сканирование можно запустить вручную.")

    def _release_movie(self):
        if self._movie:
            movie=self._movie; self._movie=None
            movie.stop()
            movie.setFileName("")  # release Windows file handle immediately, not at next event loop
            movie.deleteLater()

    def _show_asset(self, asset: dict[str, Any]):
        self.current_asset=asset
        log("Просмотр","Открыто изображение",str(asset.get("name") or Path(asset["path"]).name))
        self._release_movie()
        self._quick_source=QImage(); self._quick_ops={"brightness":100,"contrast":100,"angle":0,"mirror":False}
        super()._show_asset(asset)
        if Path(asset["path"]).suffix.lower()==".gif":
            movie = QMovie(asset["path"], parent=self)
            if movie.isValid():
                w,h=int(asset.get("width") or 0),int(asset.get("height") or 0)
                if max(w,h)>2200: movie.setScaledSize(QSize(max(1,int(w*2200/max(w,h))),max(1,int(h*2200/max(w,h)))))
                self._preview_token += 1  # invalidate static preview in flight
                self._movie=movie; movie.frameChanged.connect(self._gif_frame); movie.start()
            else: movie.deleteLater()
        if not self.preview.image.isNull():
            if self._quick_source.isNull(): self._quick_source=self.preview.image.copy()
            zoom = max(10, min(1000, int(self.settings.value("default_zoom", 100))))
            self.zoom_slider.setValue(zoom)
        self._update_album_actions()

    def _preview_ready(self, token: int, asset_id: int, data: bytes, error: str):
        super()._preview_ready(token, asset_id, data, error)
        if token == self._preview_token and data:
            self._quick_source=self.preview.image.copy()
            zoom = max(10, min(1000, int(self.settings.value("default_zoom", 100))))
            self.zoom_slider.setValue(zoom)
            cache_limit = max(2, min(100, int(self.settings.value("preview_cache_size", 12))))
            byte_limit=max(16,int(self.settings.value("preview_cache_mb",128)))*1024*1024
            while self._preview_cache and (len(self._preview_cache)>cache_limit or sum(im.sizeInBytes() for im in self._preview_cache.values())>byte_limit):self._preview_cache.popitem(last=False)

    def _gif_frame(self, *_):
        if not self._movie: return
        self._quick_source=self._movie.currentImage()
        self._apply_quick()

    def _quick_adjust(self, name):
        if self.preview.image.isNull(): return
        if self._quick_source.isNull(): self._quick_source=self.preview.image.copy()
        if name in ("brightness","contrast"):
            dialog=QDialog(self);dialog.setWindowTitle("Яркость" if name=="brightness" else "Контраст")
            layout=QVBoxLayout(dialog);old=self._quick_ops[name];slider=QSlider(Qt.Orientation.Horizontal);slider.setRange(0,200);slider.setValue(old);label=QLabel(f"{old}%");layout.addWidget(label);layout.addWidget(slider)
            def change(value):self._quick_ops[name]=value;label.setText(f"{value}%");self._apply_quick()
            slider.valueChanged.connect(change);buttons=QDialogButtonBox(QDialogButtonBox.StandardButton.Ok|QDialogButtonBox.StandardButton.Cancel);buttons.accepted.connect(dialog.accept);buttons.rejected.connect(dialog.reject);layout.addWidget(buttons)
            if dialog.exec()!=QDialog.DialogCode.Accepted:self._quick_ops[name]=old
        elif name=="angle": self._quick_ops[name]=(self._quick_ops[name]+90)%360
        elif name=="mirror": self._quick_ops[name]=not self._quick_ops[name]
        else:
            self._quick_ops={"brightness":100,"contrast":100,"angle":0,"mirror":False};self.preview.offset=QPoint(0,0);self.zoom_slider.setValue(100);self.preview.set_zoom(100)
        self._apply_quick()

    def _apply_quick(self):
        q=self._quick_source.convertToFormat(QImage.Format.Format_RGBA8888)
        if q.isNull(): return
        ops=self._quick_ops
        if ops["brightness"]!=100 or ops["contrast"]!=100:
            im=Image.frombytes("RGBA",(q.width(),q.height()),bytes(q.constBits()),"raw","RGBA",q.bytesPerLine())
            im=ImageEnhance.Brightness(im).enhance(ops["brightness"]/100)
            im=ImageEnhance.Contrast(im).enhance(ops["contrast"]/100)
            raw=im.tobytes(); q=QImage(raw,im.width,im.height,im.width*4,QImage.Format.Format_RGBA8888).copy()
        if ops["mirror"]: q=q.mirrored(True,False)
        if ops["angle"]: q=q.transformed(QTransform().rotate(ops["angle"]))
        self.preview.image=q; self.preview.update()
        if self._fullscreen_window:
            self._fullscreen_window._image=q; self._fullscreen_window.update()

    def run_analysis(self,mode,threshold=88):
        if mode=="exact":return self._ask_matches(True)
        return super().run_analysis(mode,threshold)

    def ask_similar(self):return self._ask_matches(False)

    def _ask_matches(self,exact):
        dialog=QDialog(self); dialog.setWindowTitle("Точные дубликаты" if exact else "Похожие изображения")
        form=QFormLayout(dialog)
        mode=QComboBox(); mode.addItems(["Все фото","Только текущее фото"])
        scope=QComboBox(); scope.addItems(["Вся библиотека","Текущая папка"])
        threshold=QSpinBox(); threshold.setRange(50,99); threshold.setValue(88); threshold.setSuffix("%")
        form.addRow("Режим",mode);form.addRow("Область",scope)
        if not exact:form.addRow("Сходство",threshold)
        thumbs=QCheckBox("Отображать миниатюры");thumbs.setChecked(True);form.addRow(thumbs)
        buttons=QDialogButtonBox(QDialogButtonBox.StandardButton.Ok|QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(dialog.accept); buttons.rejected.connect(dialog.reject); form.addRow(buttons)
        if dialog.exec()!=QDialog.DialogCode.Accepted: return
        ref=self.current_asset if mode.currentIndex()==1 else None
        if mode.currentIndex()==1 and not ref:
            QMessageBox.warning(self,APP_NAME,"Сначала выберите изображение."); return
        if self.analysis_worker and self.analysis_worker.isRunning(): return
        self.group_thumbs.setChecked(thumbs.isChecked());self._set_busy(True,"Поиск совпадений…")
        self.analysis_worker=SimilarWorker(self.current_root if scope.currentIndex()==1 else "",threshold.value(),ref,exact)
        self.analysis_worker.result.connect(lambda result:self._analysis_done(result,"exact" if exact else "similar"))
        self.analysis_worker.failed.connect(self._analysis_failed); self.analysis_worker.start()

    def convert_selected(self):
        mode,ok=QInputDialog.getItem(self,"Конвертация","Какие изображения обработать?",["Выборочная — отмеченные миниатюры","Пакетная — текущая папка","Пакетная — вся библиотека"],0,False)
        if not ok: return
        assets=(self.selected_assets() or ([self.current_asset] if self.current_asset else [])) if mode.startswith("Выборочная") else DB.get_all_ok(self.current_root if "текущая" in mode else "")
        if not assets: QMessageBox.information(self,APP_NAME,"Нет изображений для конвертации."); return
        BatchProcessingDialog([a["path"] for a in assets],self.settings,self).exec()

    def open_journal(self):
        log("Сеанс","Просмотр журнала")
        dialog = JournalDialog(self.journal, self)
        try:
            dialog.exec()
        finally:
            dialog.deleteLater()

    def timeline(self):
        self.search_edit.setText("sort:date");self.reload_assets(reset=True);log("Библиотека","Хронологическая лента")

    def probe_formats(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            rows=format_probe(tmp)
        dialog=QDialog(self);dialog.setWindowTitle("Реальная проверка кодеков")
        layout=QVBoxLayout(dialog);table=QTableWidget(len(rows),4);table.setHorizontalHeaderLabels(["Формат","Запись","Чтение","Ошибка"])
        for i,r in enumerate(rows):
            for j,v in enumerate((r["format"],"Да" if r["write"] else "Нет","Да" if r["read"] else "Нет",r.get("error",""))):table.setItem(i,j,QTableWidgetItem(v))
        table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.Stretch);layout.addWidget(table);button=QPushButton("Закрыть");button.clicked.connect(dialog.accept);layout.addWidget(button);dialog.resize(850,550);dialog.exec()

    def open_compression(self):
        if self.current_asset:CompressionDialog(self.current_asset["path"],self).exec()
        else:QMessageBox.information(self,APP_NAME,"Выберите изображение.")

    def open_layers(self):
        if not self.current_asset:return
        try:LayerDialog(self.current_asset["path"],self).exec()
        except Exception as exc:QMessageBox.warning(self,APP_NAME,str(exc))

    def split_workspace(self):
        count,ok=QInputDialog.getItem(self,"Рабочие области","Число независимых областей",["1","2","3","4"],0,False)
        if not ok:return
        n=int(count)
        if not hasattr(self,"preview_split"):
            layout=self.preview.parentWidget().layout();layout.removeWidget(self.preview);self.preview_split=QSplitter(Qt.Orientation.Horizontal);layout.insertWidget(1,self.preview_split,1);self.preview_split.addWidget(self.preview)
        for pane in self._extra_panes:pane.setParent(None);pane.deleteLater()
        self._extra_panes=[]
        for _ in range(n-1):
            pane=QWidget();v=QVBoxLayout(pane);title=QLabel("Независимое фото");v.addWidget(title);canvas=PreviewCanvas();v.addWidget(canvas,1)
            row=QHBoxLayout();pin=QPushButton("Закрепить текущее");open_file=QPushButton("Открыть фото…")
            def load(path,canvas=canvas,title=title):
                from PySide6.QtGui import QImageReader
                reader=QImageReader(path);reader.setAutoTransform(True);size=reader.size()
                if size.isValid() and max(size.width(),size.height())>2200:size.scale(2200,2200,Qt.AspectRatioMode.KeepAspectRatio);reader.setScaledSize(size)
                im=reader.read()
                if im.isNull():
                    try:
                        from .image_engine import render_image
                        im=QImage.fromData(render_image(Path(path),2200,"PNG"))
                    except Exception:pass
                if im.isNull():canvas.set_message("Не удалось открыть изображение.")
                else:canvas.set_image(im);title.setText(Path(path).name)
            pin.clicked.connect(lambda checked=False,load=load:load(self.current_asset["path"]) if self.current_asset else None)
            open_file.clicked.connect(lambda checked=False,load=load:load(path) if (path:=QFileDialog.getOpenFileName(self,"Открыть фото")[0]) else None)
            row.addWidget(pin);row.addWidget(open_file);v.addLayout(row);self.preview_split.addWidget(pane);self._extra_panes.append(pane)
        self.preview_split.setSizes([1000]*n)

    def open_collage(self):
        assets=DB.get_all_ok("")
        dialog=CollageDialog(assets,self.selected_assets(),self);dialog.exec()
        if dialog.saved_path:self._register_generated(dialog.saved_path)

    def _register_generated(self,path):
        from .scanner import normalize_path
        from .image_engine import inspect_file,calculate_hashes
        p=Path(path);root=normalize_path(p.parent);st=p.stat();meta=inspect_file(p);hashes=calculate_hashes(p)
        self._add_root(root)
        DB.upsert_asset({"path":normalize_path(p),"root":root,"name":p.name,"extension":p.suffix.lower(),"size":st.st_size,"mtime_ns":st.st_mtime_ns,"width":meta.get("width"),"height":meta.get("height"),"format":meta.get("format"),"mode":meta.get("mode"),"frames":meta.get("frames",1),"bit_depth":meta.get("bit_depth"),**hashes,"metadata_json":json.dumps(meta.get("metadata",{}),ensure_ascii=False,default=str),"status":"ok","error":None})
        self.search_edit.setText(p.name);self.reload_assets(reset=True);self._select_by_path(normalize_path(p));self.status_label.setText("Коллаж добавлен в библиотеку: "+p.name)

    def show_all_images(self):
        self.current_root = ""
        self.settings.setValue("last_root", "")
        self.search_edit.clear()
        if self.roots_tree.topLevelItemCount():
            self.roots_tree.setCurrentItem(self.roots_tree.topLevelItem(0))
        self.reload_assets(reset=True)
        self.thumb_dock.show()
        self.status_label.setText("Показана вся библиотека изображений.")

    def clear_library_filter(self):
        self.search_edit.clear()
        self.reload_assets(reset=True)
        self.status_label.setText("Фильтр поиска очищен.")

    def return_to_library(self):
        self.show_all_images()
        self.groups_dock.hide()

    def _populate_groups(self, result: dict, show: bool = True):
        super()._populate_groups(result, show)
        if hasattr(self, "groups_status"):
            self._update_group_status(result);self._update_group_thumbnails(self.group_thumbs.isChecked())

    def _update_group_thumbnails(self,enabled):
        self._group_preview_serial+=1;token=self._group_preview_serial
        self.groups_tree.setIconSize(QSize(96,64));items=[]
        for i in range(self.groups_tree.topLevelItemCount()):
            group=self.groups_tree.topLevelItem(i)
            for j in range(group.childCount()):
                child=group.child(j);child.setIcon(0,QIcon());items.append(child)
        if not enabled:return
        from PySide6.QtGui import QImageReader
        def step(index=0):
            if token!=self._group_preview_serial:return
            for child in items[index:index+12]:
                asset=child.data(0,Qt.ItemDataRole.UserRole)
                reader=QImageReader(str(asset.get("path","")));size=reader.size()
                if size.isValid():size.scale(96,64,Qt.AspectRatioMode.KeepAspectRatio);reader.setScaledSize(size)
                im=reader.read()
                if im.isNull():
                    try:
                        from .image_engine import render_image
                        im=QImage.fromData(render_image(Path(asset.get("path","")),96,"PNG"))
                    except Exception:pass
                if not im.isNull():child.setIcon(0,QIcon(QPixmap.fromImage(im)))
                if "similarity" in asset:child.setText(1,f"{asset['similarity']}%")
            if index+12<len(items):QTimer.singleShot(10,lambda:step(index+12))
        step()

    def _update_group_status(self, result=None):
        if not hasattr(self, "groups_status"):
            return
        selected = len(self.groups_tree.selectedItems()) if hasattr(self, "groups_tree") else 0
        filter_text = self.search_edit.text().strip() if hasattr(self, "search_edit") else ""
        group_count = result.get("group_count", len(result.get("groups", []))) if isinstance(result, dict) else self.groups_tree.topLevelItemCount()
        filter_label = filter_text if filter_text else "нет"
        self.groups_status.setText(f"Групп: {group_count} · Фильтр: {filter_label} · Выбрано: {selected}")

    def _select_asset_from_result(self, asset: dict):
        asset_id = int(asset.get("id", 0))
        item = self.thumb_items.get(asset_id)
        if item:
            self.thumb_list.setCurrentItem(item)
            self.thumb_list.scrollToItem(item)
            return
        self.current_root = ""
        self.search_edit.setText(Path(asset.get("path", "")).name)
        self.reload_assets(reset=True)
        QTimer.singleShot(350, lambda: self._select_by_path(asset.get("path", "")))

    def _slideshow_interval(self):
        try: return max(1, min(25, int(self.settings.value("slideshow_interval", 3))))
        except Exception: return 3

    def stop_slideshow(self):
        self._slideshow_timer.stop();self._slideshow_active=False;self._slideshow_sequence=[];self._slideshow_index=-1
        self.slide_btn.setText("▶");self.status_label.setText("Автопросмотр остановлен.");log("Просмотр","Автопросмотр остановлен")
    def toggle_slideshow(self):
        if self._slideshow_active:
            self._slideshow_timer.stop();self._slideshow_active=False;self.slide_btn.setText("▶");self.status_label.setText("Автопросмотр приостановлен.");log("Просмотр","Автопросмотр — пауза");return
        if not self._slideshow_sequence:
            scope=self.settings.value("slideshow_scope","current")
            self._slideshow_sequence=self.selected_assets() if scope=="selected" else DB.get_all_ok(self.current_root if scope=="current" else "")
            if str(self.settings.value("slideshow_random","false")).lower() in ("1","true","yes"):
                import random;random.shuffle(self._slideshow_sequence)
            self._slideshow_index=-1
        if not self._slideshow_sequence:QMessageBox.information(self,APP_NAME,"Нет изображений в выбранной области.");return
        self._slideshow_active=True;self.slide_btn.setText("Ⅱ");self._slideshow_timer.start(self._slideshow_interval()*1000);log("Просмотр","Автопросмотр запущен",str(len(self._slideshow_sequence)))
        if self._slideshow_index<0:self._slideshow_advance()
    def _slideshow_advance(self):
        if not self._slideshow_active:return
        seq=self._slideshow_sequence
        for _ in range(len(seq)):
            self._slideshow_index+=1
            if self._slideshow_index>=len(seq):
                if str(self.settings.value("slideshow_loop","true")).lower() not in ("1","true","yes"):self.stop_slideshow();return
                self._slideshow_index=0
            asset=seq[self._slideshow_index]
            if not Path(asset["path"]).is_file():continue
            item=self.thumb_items.get(asset["id"])
            if item and self.thumb_list.currentItem()!=item:self.thumb_list.setCurrentItem(item)
            else:self._show_asset(asset)
            self.status_label.setText(f"Автопросмотр {self._slideshow_index+1}/{len(seq)}");return
        self.stop_slideshow()

    def compare_selected(self):
        assets = self.selected_assets()
        if len(assets) < 2:
            queue = self._compare_queue()
            assets = [DB.get_asset(value) for value in queue]
            assets = [item for item in assets if item and item.get("status") == "ok"]
        if len(assets) < 2:
            QMessageBox.information(self, APP_NAME, "Выберите от двух до четырёх изображений или добавьте их в группу сравнения через контекстное меню.")
            return
        if len(assets) > 4:
            assets = assets[:4]
        try:
            CompareFourDialog(assets, self).exec()
            self.settings.setValue("compare_queue", "[]")
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, f"Не удалось открыть сравнение: {exc}")

    def show_histogram(self):
        assets = self.selected_assets()
        if not assets and hasattr(self, "current_asset") and self.current_asset:
            assets = [self.current_asset]
        if not assets:
            QMessageBox.information(self, APP_NAME, "Выберите изображение для построения гистограммы.")
            return
        try:
            HistogramDialog(assets[0], self).exec()
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, f"Не удалось построить гистограмму: {exc}")

    def edit_metadata(self):
        assets = self.selected_assets()
        if not assets and hasattr(self, "current_asset") and self.current_asset:
            assets = [self.current_asset]
        if not assets:
            QMessageBox.information(self, APP_NAME, "Выберите изображения для редактирования EXIF.")
            return
        MetadataEditorDialog(assets, self).exec()

    def open_batch_processing(self):
        assets = self.selected_assets()
        if not assets:
            assets = DB.get_all_ok(self.current_root)
        BatchProcessingDialog([item["path"] for item in assets], self.settings, self).exec()

    def create_contact_sheet(self):
        assets = self.selected_assets()
        if not assets:
            assets = DB.get_all_ok(self.current_root)
        if not assets:
            QMessageBox.information(self, APP_NAME, "Нет изображений для контактного листа.")
            return
        ContactSheetDialog([item["path"] for item in assets], self).exec()

    def open_settings(self):
        dialog = SettingsDialog(self.settings, self)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return
        for key, value in dialog.values().items():
            self.settings.setValue(key, value)
        self._apply_theme(self.settings.value("theme", "system"))
        self._set_language(self.settings.value("language", "ru"))
        self._apply_toolbar_mode()
        self._apply_thumbnail_settings()
        if self._slideshow_active:
            self._slideshow_timer.start(self._slideshow_interval() * 1000)
        self.status_label.setText("Настройки сохранены.")

    def show_help(self):
        HelpDialog(self.settings.value("language", "ru"), self).exec()

    def show_about(self):
        QMessageBox.about(
            self, f"О программе — {APP_NAME}",
            f"<b>{APP_NAME}</b><br>Версия 0.4.3 Ultimate<br><br>Нативное приложение Windows. Qt Widgets. Локальная обработка без браузера и localhost."
        )

    def edit_selected(self):
        assets = self.selected_assets()
        if not assets:
            QMessageBox.information(self, APP_NAME, "Выберите изображение для редактирования.")
            return
        asset = assets[0]
        try:
            dialog = ImageEditDialogV04(asset, self)
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, f"Не удалось открыть редактор:\n{exc}\n{traceback.format_exc(limit=4)}")
            return
        dialog.ocrRequested.connect(self._editor_ocr)
        self._editor_dialog = dialog
        if dialog.exec() == QDialog.DialogCode.Accepted:
            source = Path(asset["path"])
            target, _ = QFileDialog.getSaveFileName(
                self, "Сохранить обработанную копию",
                str(EXPORT_DIR / f"{source.stem}_edited.png"),
                "PNG (*.png);;JPEG (*.jpg *.jpeg);;TIFF (*.tif *.tiff);;WebP (*.webp)"
            )
            if target:
                fmt = Path(target).suffix.lstrip(".").upper()
                fmt = "JPEG" if fmt in ("JPG", "JPEG") else fmt
                try:
                    dialog.export_image(Path(target), fmt)
                    self.status_label.setText(dialog.last_action)
                    QMessageBox.information(self, APP_NAME, f"Копия сохранена:\n{target}")
                except Exception as exc:
                    QMessageBox.critical(self, APP_NAME, f"Ошибка сохранения: {exc}")
        self._editor_dialog = None

    def _start_ocr(self, assets: list[dict[str, Any]], options: dict[str, Any]):
        if self._ocr_worker and self._ocr_worker.isRunning():
            QMessageBox.information(self, APP_NAME, "OCR уже выполняется.")
            return
        log("OCR","Распознавание запущено",f"Файлов: {len(assets)}")
        self._set_busy(True, "Распознавание текста OCR…");self.progress.setRange(0,1000);self.progress.setValue(0);self.ocr_cancel.show()
        self._ocr_worker = OCRWorker(assets, {**options,"ocr_cache_version":2})
        self._ocr_worker.progress.connect(self._ocr_progress)
        self._ocr_worker.result.connect(self._ocr_done)
        self._ocr_worker.failed.connect(self._ocr_failed)
        self._ocr_worker.start()

    def _editor_ocr(self, asset: dict[str, Any]):
        options = {
            "language": self.settings.value("ocr_language", "rus+eng"),
            "psm": int(self.settings.value("ocr_psm", 6)),
            "auto_tune": str(self.settings.value("ocr_auto_tune", "true")).lower() in ("1","true","yes"),
        }
        self._start_ocr([asset], options)

    def open_recognition(self):
        dialog = QDialog(self)
        dialog.setWindowTitle("Распознавание содержимого изображений")
        dialog.resize(560, 400)
        root = QVBoxLayout(dialog)
        root.addWidget(QLabel("Обработка выполняется локально. Для OCR требуется установленный Tesseract и языковые данные."))
        ocr_enabled = QCheckBox("Распознавать текст (OCR)")
        ocr_enabled.setChecked(True)
        faces_enabled = QCheckBox("Обнаруживать лица")
        people_enabled = QCheckBox("Обнаруживать людей")
        documents_enabled = QCheckBox("Обнаруживать документы / листы")
        root.addWidget(ocr_enabled)
        root.addWidget(faces_enabled)
        root.addWidget(people_enabled)
        root.addWidget(documents_enabled)
        qr = QCheckBox("QR-коды"); barcode = QCheckBox("Штрихкоды"); tables = QCheckBox("Табличные сетки (приблизительно)")
        for box in (qr,barcode,tables): root.addWidget(box)
        status = QLabel(); status.setWordWrap(True)
        try:
            engine=silent_tesseract()
            status.setText("OCR готов: "+engine.get_tesseract_version()+" · языки: "+", ".join(engine.get_languages()))
        except Exception as exc: status.setText("OCR недоступен: " + str(exc))
        root.addWidget(status)
        form = QFormLayout()
        language = QComboBox()
        for label, value in [("Русский + английский","rus+eng"),("Русский","rus"),("English","eng"),("Немецкий + английский","deu+eng"),("Французский + английский","fra+eng")]:
            language.addItem(label, value)
        idx = language.findData(self.settings.value("ocr_language","rus+eng"))
        language.setCurrentIndex(max(0,idx))
        psm = QComboBox()
        for value in ("3","6","11","12"): psm.addItem(value, value)
        psm.setCurrentIndex(max(0, psm.findData(str(self.settings.value("ocr_psm","6")))))
        auto = QCheckBox("Автоматически подобрать лучшие параметры OCR")
        auto.setChecked(str(self.settings.value("ocr_auto_tune","true")).lower() in ("1","true","yes"))
        selected = QComboBox(); selected.addItems(["Текущее изображение","Выбранные миниатюры","Текущая папка","Вся библиотека"])
        form.addRow("Язык OCR", language)
        form.addRow("PSM", psm)
        root.addLayout(form)
        root.addWidget(auto)
        root.addWidget(selected)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(dialog.accept); buttons.rejected.connect(dialog.reject)
        root.addWidget(buttons)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return
        if not any(box.isChecked() for box in (ocr_enabled, faces_enabled, people_enabled, documents_enabled, qr, barcode, tables)):
            QMessageBox.information(self, APP_NAME, "Выберите хотя бы один вид распознавания.")
            return
        self.settings.setValue("ocr_language", language.currentData())
        self.settings.setValue("ocr_psm", psm.currentData())
        self.settings.setValue("ocr_auto_tune", auto.isChecked())
        assets = ([self.current_asset] if self.current_asset else []) if selected.currentIndex()==0 else self.selected_assets() if selected.currentIndex()==1 else DB.get_all_ok(self.current_root if selected.currentIndex()==2 else "")
        if not assets:
            QMessageBox.information(self, APP_NAME, "Нет изображений для распознавания.")
            return
        self._start_ocr(assets, {
            "qr": qr.isChecked(), "barcode": barcode.isChecked(), "tables": tables.isChecked(),
            "ocr": ocr_enabled.isChecked(), "faces": faces_enabled.isChecked(),
            "people": people_enabled.isChecked(), "documents": documents_enabled.isChecked(),
            "language": language.currentData(), "psm": int(psm.currentData()),
            "auto_tune": auto.isChecked(), "min_neighbors": 5, "confidence": 0.35,
        })

    def _ocr_progress(self, current, total, name, metrics):
        trial=metrics.get("trial",1);trials=max(1,metrics.get("trials",1));pct=min(100,(current-1+trial/trials)/max(1,total)*100)
        self.progress.setValue(round(pct*10));self.status_label.setText(f"OCR {pct:.0f}% · файл {current}/{total} · этап {min(trial+1,trials)}/{trials}: {name}")

    def _ocr_done(self, results):
        self._set_busy(False);self.ocr_cancel.hide()
        log("OCR","Распознавание завершено",f"Результатов: {len(results)}")
        cancelled=bool(self._ocr_worker and self._ocr_worker.cancel_event.is_set())
        valid = []
        for result in results:
            if result.get("asset_id") and result.get("engine") and not result.get("error") and not result.get("cancelled") and not result.get("cached") and hasattr(DB, "save_recognition_result"):
                DB.save_recognition_result(
                    int(result["asset_id"]), int(result.get("mtime_ns",0)),
                    result.get("engine","Tesseract"), result.get("language",""),
                    result.get("options",{}), result.get("text",""),
                    result.get("metrics",{}), result.get("regions",[])
                )
            if result.get("asset_id") and not result.get("error"):
                categories = categories_from_recognition(result)
                if categories:
                    annotation = DB.get_annotation(int(result["asset_id"]))
                    tags = list(annotation.get("tags", []))
                    for category in categories:
                        tag = "category:" + category
                        if tag not in tags:
                            tags.append(tag)
                    DB.set_annotation(int(result["asset_id"]), tags=tags)
                    log("Категории", "Автоматически добавлены категории", f"{result.get('name','')}: {', '.join(categories)}")
            valid.append(result)
        self.status_label.setText(f"OCR {'отменён' if cancelled else 'завершён'}. Файлов с результатами: {len(valid)}")
        if valid:
            RecognitionResultsDialog(valid, self).exec()
        else:
            QMessageBox.information(self, APP_NAME, "Текст не обнаружен. Проверьте язык OCR, качество изображения и установку Tesseract.")

    def _ocr_failed(self, message):
        log("Ошибка","OCR",str(message))
        self._set_busy(False);self.ocr_cancel.hide()
        QMessageBox.critical(self, APP_NAME, message)

    def _thumbnail_context_menu(self, position):
        item = self.thumb_list.itemAt(position)
        if item is None:
            return
        asset = item.data(Qt.ItemDataRole.UserRole)
        if not asset:
            return
        self._context_asset = asset
        if not item.isSelected():
            self.thumb_list.clearSelection()
            item.setSelected(True)
            self.thumb_list.setCurrentItem(item)
        menu = QMenu(self)
        def add(title, callback, enabled=True):
            action = menu.addAction(title); action.setEnabled(enabled); action.triggered.connect(callback); return action
        add("Открыть", lambda: self._select_context_asset())
        add("Открыть во внешней программе", lambda: QDesktopServices.openUrl(QUrl.fromLocalFile(asset["path"])))
        add("Открыть в новом окне", lambda: self._open_in_new_window(asset))
        menu.addSeparator()
        add("Полноэкранный просмотр", self._toggle_fullscreen)
        add("Редактировать", self.edit_selected)
        add("Сравнить", lambda: self._compare_context_asset(asset))
        add("Копировать изображение в буфер обмена", lambda: self._copy_image(asset))
        add("Копировать путь", lambda: QApplication.clipboard().setText(asset["path"]))
        add("Копировать файл", lambda: self._put_file_clipboard(asset, False))
        add("Вырезать файл", lambda: self._put_file_clipboard(asset, True))
        add("Вставить файлы в папку…", self._paste_files)
        menu.addSeparator()
        add("Переименовать", lambda: self._rename_asset(asset))
        add("Удалить в корзину Windows", lambda: self._delete_asset(asset, False))
        add("Удалить безвозвратно…", lambda: self._delete_asset(asset, True))
        add("Переместить в папку…", lambda: self._copy_or_move_asset(asset, True))
        add("Копировать в папку…", lambda: self._copy_or_move_asset(asset, False))
        add("Конвертировать", self.convert_selected)
        add("Уменьшить размер файла",self.open_compression)
        add("Слои и ретушь",self.open_layers)
        add("Пакетная обработка", self.open_batch_processing)
        add("Создать контактный лист", self.create_contact_sheet)
        add("Склеить изображения…", self.open_collage)
        add("Гистограмма", self.show_histogram)
        add("Редактировать EXIF", self.edit_metadata)
        add("Сравнить до четырёх изображений", self.compare_selected)
        add("Изменить размер / обрезать", self.edit_selected)
        add("Повернуть на 90° (копия)", lambda: self._transform_copy(asset, "rotate"))
        add("Отразить по горизонтали (копия)", lambda: self._transform_copy(asset, "mirror"))
        add("Отразить по вертикали (копия)", lambda: self._transform_copy(asset, "flip"))
        wallpaper = menu.addMenu("Сделать фоновым рисунком рабочего стола")
        for label, style in [("Заполнение","fill"),("По размеру","fit"),("Растянуть","stretch"),("По центру","center"),("Замостить","tile")]:
            action = wallpaper.addAction(label); action.triggered.connect(lambda _=False, s=style: self._set_wallpaper(asset, s))
        menu.addSeparator()
        add("Открыть расположение файла", lambda: self._open_folder(asset))
        add("Свойства файла", lambda: self._show_asset_properties(asset))
        add("Метаданные", self._show_asset_metadata)
        add("Распознать текст (OCR)", lambda: self._editor_ocr(asset))
        add("Добавить в группу сравнения", lambda: self._add_to_compare_group(asset))
        add("Добавить / убрать избранное", lambda: self._toggle_favorite(asset))
        add("Назначить рейтинг 1–5", lambda: self._set_rating(asset))
        add("Цветовая метка", lambda: self._set_color_label(asset))
        add("Добавить тег", lambda: self._set_tag(asset))
        add("Добавить в альбом", lambda: self._set_album(asset))
        add("Найти похожие изображения", self.ask_similar)
        add("Найти точные дубликаты", lambda: self.run_analysis("exact"))
        menu.exec(self.thumb_list.mapToGlobal(position))

    def _select_context_asset(self):
        if self._context_asset:
            self._select_asset_from_result(self._context_asset)

    def _copy_image(self, asset):
        try:
            with Image.open(asset["path"]) as source:
                image = ImageOps.exif_transpose(source).convert("RGBA")
                from PySide6.QtGui import QImage
                data = image.tobytes("raw", "RGBA")
                qimage = QImage(data, image.width, image.height, image.width * 4, QImage.Format.Format_RGBA8888).copy()
                QApplication.clipboard().setImage(qimage)
            self.status_label.setText("Изображение скопировано в буфер обмена.")
        except Exception as exc:
            QMessageBox.warning(self, APP_NAME, f"Не удалось скопировать изображение: {exc}")

    def _put_file_clipboard(self, asset, cut):
        mime = QMimeData()
        mime.setUrls([QUrl.fromLocalFile(asset["path"])])
        if cut:
            mime.setData("application/x-qt-windows-mime;value=\"Preferred DropEffect\"", bytes([2,0,0,0]))
        QApplication.clipboard().setMimeData(mime)
        self.status_label.setText("Файл помещён в буфер обмена для вырезания." if cut else "Файл помещён в буфер обмена для копирования.")

    def _paste_files(self):
        urls = QApplication.clipboard().mimeData().urls()
        sources = [Path(url.toLocalFile()) for url in urls if url.isLocalFile()]
        if not sources:
            QMessageBox.information(self, APP_NAME, "В буфере обмена нет файлов.")
            return
        target = QFileDialog.getExistingDirectory(self, "Папка назначения", str(Path.home()))
        if not target: return
        move = QApplication.clipboard().mimeData().data("application/x-qt-windows-mime;value=\"Preferred DropEffect\"")[:1] == bytes([2])
        done = 0
        for source in sources:
            try:
                dest = Path(target) / source.name
                if dest.exists(): dest = Path(target) / f"{source.stem}_{datetime.now().strftime('%H%M%S%f')}{source.suffix}"
                shutil.move(str(source), str(dest)) if move else shutil.copy2(source, dest)
                done += 1
            except Exception as exc:
                self.status_label.setText(f"Не удалось обработать {source.name}: {exc}")
        self.status_label.setText(f"Файлов обработано: {done}. Просканируйте папку назначения для обновления библиотеки.")

    def _rename_asset(self, asset):
        path = Path(asset["path"])
        name, ok = QInputDialog.getText(self, "Переименовать", "Новое имя файла:", text=path.name)
        if not ok or not name.strip(): return
        target = path.with_name(name.strip())
        if target.exists():
            QMessageBox.warning(self, APP_NAME, "Файл с таким именем уже существует."); return
        try:
            path.rename(target)
            DB.update_asset_path(int(asset["id"]), str(target), str(target.parent))
            self.reload_assets(reset=True)
            self.status_label.setText(f"Файл переименован: {target.name}")
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, f"Не удалось переименовать файл: {exc}")

    def _delete_asset(self, asset, permanent):
        path = Path(asset["path"])
        mode = "безвозвратно удалить" if permanent else "переместить в корзину"
        if QMessageBox.question(self, APP_NAME, f"Вы действительно хотите {mode} файл «{path.name}»?") != QMessageBox.StandardButton.Yes:
            return
        try:
            if self._movie and self.current_asset and Path(self.current_asset["path"]).resolve()==path.resolve(): self._release_movie()
            if permanent:
                path.unlink()
            else:
                file = QFile(os.path.normpath(str(path.absolute())))
                if not file.moveToTrash():
                    raise OSError("Корзина недоступна для этого файла/диска. Файл не удалён. " + file.errorString())
                if path.exists():
                    raise OSError("Не удалось подтвердить перемещение в корзину. Запись сохранена.")
            with DB.connection() as conn:
                conn.execute("UPDATE assets SET status='missing', error=? WHERE id=?", ("Удалён пользователем", int(asset["id"])))
            self.reload_assets(reset=True)
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, f"Не удалось удалить файл: {exc}")

    def _copy_or_move_asset(self, asset, move):
        source = Path(asset["path"])
        folder = QFileDialog.getExistingDirectory(self, "Папка назначения", str(source.parent))
        if not folder: return
        target = Path(folder) / source.name
        if target.exists():
            QMessageBox.warning(self, APP_NAME, "Файл с таким именем уже существует."); return
        try:
            shutil.move(str(source), str(target)) if move else shutil.copy2(source, target)
            if move: DB.update_asset_path(int(asset["id"]), str(target), str(target.parent))
            self.status_label.setText(f"Файл {'перемещён' if move else 'скопирован'}: {target}")
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, str(exc))

    def _transform_copy(self, asset, operation):
        source = Path(asset["path"])
        target, _ = QFileDialog.getSaveFileName(self, "Сохранить преобразованную копию", str(EXPORT_DIR / f"{source.stem}_{operation}.png"), "PNG (*.png);;JPEG (*.jpg)")
        if not target: return
        try:
            with Image.open(source) as original:
                image = ImageOps.exif_transpose(original).copy()
                if operation == "rotate": image = image.rotate(-90, expand=True)
                elif operation == "mirror": image = ImageOps.mirror(image)
                elif operation == "flip": image = ImageOps.flip(image)
                if Path(target).suffix.lower() in (".jpg",".jpeg"): image = image.convert("RGB")
                image.save(target)
            self.status_label.setText(f"Создана копия: {target}")
        except Exception as exc:
            QMessageBox.critical(self, APP_NAME, str(exc))

    def _set_wallpaper(self, asset, style):
        if os.name != "nt":
            QMessageBox.information(self, APP_NAME, "Установка обоев доступна только в Windows.")
            return
        try:
            import winreg
            styles = {"fill": ("10","0"), "fit": ("6","0"), "stretch": ("2","0"), "center": ("0","0"), "tile": ("0","1")}
            wallpaper_style, tile = styles[style]
            key = winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Control Panel\Desktop", 0, winreg.KEY_SET_VALUE)
            winreg.SetValueEx(key, "WallpaperStyle", 0, winreg.REG_SZ, wallpaper_style)
            winreg.SetValueEx(key, "TileWallpaper", 0, winreg.REG_SZ, tile)
            winreg.CloseKey(key)
            import ctypes
            if not ctypes.windll.user32.SystemParametersInfoW(20, 0, str(asset["path"]), 3):
                raise OSError("SystemParametersInfoW вернул ошибку.")
            self.status_label.setText("Фоновый рисунок рабочего стола обновлён.")
        except Exception as exc:
            QMessageBox.warning(self, APP_NAME, f"Не удалось установить обои: {exc}")

    def _open_folder(self, asset):
        QDesktopServices.openUrl(QUrl.fromLocalFile(str(Path(asset["path"]).parent)))

    def _show_asset_properties(self, asset):
        text = "\n".join(f"{key}: {value}" for key, value in asset.items() if key not in ("metadata_json",))
        QMessageBox.information(self, "Свойства файла", text)

    def _show_asset_metadata(self):
        self.info_dock.show()
        self.info_tabs.setCurrentIndex(1)

    def _open_in_new_window(self, asset):
        try:
            args = ["--open", str(asset["path"])]
            if getattr(sys, "frozen", False):
                command = [sys.executable, *args]
            else:
                entry = Path(__file__).resolve().parent.parent / "run.py"
                command = [sys.executable, str(entry), *args]
            subprocess.Popen(command, close_fds=True)
        except Exception as exc:
            QMessageBox.warning(self, APP_NAME, f"Не удалось открыть новое окно: {exc}")

    def _compare_context_asset(self, asset):
        queue = self._compare_queue()
        asset_id = int(asset["id"])
        if asset_id not in queue:
            queue.append(asset_id)
        queue = queue[-4:]
        self.settings.setValue("compare_queue", json.dumps(queue))
        if len(queue) < 2:
            self.status_label.setText("Добавлено в сравнение. Выберите ещё одно изображение.")
            return
        assets = [DB.get_asset(value) for value in queue]
        assets = [item for item in assets if item and item.get("status") == "ok"]
        if len(assets) >= 2:
            self.compare_selected()

    def _compare_queue(self):
        raw = self.settings.value("compare_queue", "[]")
        try: return json.loads(raw) if isinstance(raw, str) else list(raw)
        except Exception: return []

    def _add_to_compare_group(self, asset):
        queue = self._compare_queue()
        asset_id = int(asset["id"])
        if asset_id not in queue: queue.append(asset_id)
        queue = queue[-4:]
        self.settings.setValue("compare_queue", json.dumps(queue))
        self.status_label.setText(f"В группе сравнения: {len(queue)} изображений (максимум 4).")

    def _toggle_favorite(self, asset):
        current = DB.get_annotation(int(asset["id"])) if hasattr(DB, "get_annotation") else {}
        DB.set_annotation(int(asset["id"]), favorite=not bool(current.get("favorite", False)))
        self.status_label.setText("Избранное обновлено.")

    def _set_rating(self, asset):
        rating, ok = QInputDialog.getInt(self, "Рейтинг", "Оценка от 1 до 5:", 5, 1, 5)
        if ok:
            DB.set_annotation(int(asset["id"]), rating=rating)
            self.status_label.setText(f"Рейтинг установлен: {rating}/5.")

    def _set_color_label(self, asset):
        choices = ["Без метки", "Красная", "Оранжевая", "Жёлтая", "Зелёная", "Синяя", "Фиолетовая"]
        value, ok = QInputDialog.getItem(self, "Цветовая метка", "Выберите метку:", choices, 0, False)
        if ok:
            DB.set_annotation(int(asset["id"]), color_label="" if value == choices[0] else value)
            self.status_label.setText(f"Цветовая метка: {value}.")

    def _set_tag(self, asset):
        value, ok = QInputDialog.getText(self, "Тег", "Добавить тег:")
        if ok and value.strip():
            current = DB.get_annotation(int(asset["id"]))
            tags = list(current.get("tags", []))
            if value.strip() not in tags: tags.append(value.strip())
            DB.set_annotation(int(asset["id"]), tags=tags)
            self.status_label.setText(f"Добавлен тег: {value.strip()}.")

    def _set_album(self, asset):
        value, ok = QInputDialog.getText(self, "Альбом", "Название альбома:")
        if ok and value.strip():
            current = DB.get_annotation(int(asset["id"]))
            albums = list(current.get("albums", []))
            if value.strip() not in albums: albums.append(value.strip())
            DB.set_annotation(int(asset["id"]), albums=albums)
            self.status_label.setText(f"Добавлено в альбом: {value.strip()}.")

    def closeEvent(self, event):
        if self._slideshow_timer and self._slideshow_timer.isActive(): self._slideshow_timer.stop()
        if self._ocr_worker and self._ocr_worker.isRunning():
            self._ocr_worker.cancel()
            self.status_label.setText("Остановка OCR. Закройте окно после завершения текущего варианта.")
            event.ignore(); return
        if self.analysis_worker and self.analysis_worker.isRunning():
            event.ignore(); return
        self._release_movie()
        if self._fullscreen_window is not None:
            self._fullscreen_window.closed.disconnect(self._restore_main_after_fullscreen)
            self._fullscreen_window.close_from_parent()
            self._fullscreen_window = None
        super().closeEvent(event)


def main() -> int:
    from PySide6.QtWidgets import QApplication, QMessageBox
    from PySide6.QtCore import QTimer
    args = list(sys.argv[1:])
    open_path = None
    if "--open" in args:
        index = args.index("--open")
        if index + 1 < len(args): open_path = args[index + 1]
        del args[index:index + 2]
    qt_args = [sys.argv[0], *[arg for arg in args if arg != "--smoke-test"]]
    register_formats()
    app = QApplication(qt_args)
    app.setApplicationName(APP_NAME)
    install_journal(app)
    help_filter=DialogHelpFilter(app);app.installEventFilter(help_filter)
    icon_path = Path(__file__).resolve().parent.parent / "app.ico"
    if icon_path.is_file(): app.setWindowIcon(QIcon(str(icon_path)))
    app.setOrganizationName("IEP")
    try:
        if os.environ.get("IEP_REQUIRE_BUNDLED_OCR") == "1":
            import pytesseract
            engine=configure_tesseract(pytesseract)
            if not engine or "ocr_runtime" not in engine or not {"rus","eng"} <= set(silent_tesseract().get_languages()):
                raise RuntimeError("Bundled OCR runtime validation failed")
            import tempfile
            with tempfile.TemporaryDirectory() as tmp:
                sample=Path(tmp)/"smoke.png"
                image=Image.new("RGB",(600,180),"white")
                font=ImageFont.truetype(str(Path(os.environ.get("WINDIR","C:/Windows"))/"Fonts"/"arial.ttf"),48)
                ImageDraw.Draw(image).text((20,50),"Тест 12345",fill="black",font=font); image.save(sample)
                if "12345" not in recognize_image(sample,language="rus+eng",psm=6)["text"]: raise RuntimeError("Bundled OCR failed on text")
                from .workflow_tools import preview_document
                pdf = sample.with_suffix(".pdf")
                image.save(pdf)
                if preview_document(pdf)[2] != 1:
                    raise RuntimeError("Bundled PDF preview failed")
                svg = sample.with_suffix(".svg")
                svg.write_text('<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20"><rect width="20" height="20"/></svg>', encoding="utf-8")
                if preview_document(svg)[1] != (20, 20):
                    raise RuntimeError("Bundled SVG preview failed")

        window = MainWindow()
        geometry = window.settings.value("geometry")
        if geometry: window.restoreGeometry(geometry)
        window.show()
        if open_path:
            QTimer.singleShot(600, lambda: window._select_by_path(open_path))
        if "--smoke-test" in sys.argv or os.environ.get("IEP_SMOKE_TEST") == "1":
            QTimer.singleShot(1800, app.quit)
        code = app.exec()
        if "--smoke-test" in sys.argv or os.environ.get("IEP_SMOKE_TEST") == "1":
            marker = Path(os.environ.get("IEP_SMOKE_MARKER", str(Path(os.environ.get("TEMP", str(Path.home()))) / "iep-native-smoke.txt")))
            marker.parent.mkdir(parents=True, exist_ok=True)
            marker.write_text(f"ok|{__version__}|native-qt-window|no-http-server", encoding="utf-8")
        return int(code)
    except Exception:
        error = traceback.format_exc()
        if "--smoke-test" in sys.argv or os.environ.get("IEP_SMOKE_TEST") == "1":
            path = Path(os.environ.get("IEP_SMOKE_ERROR", str(Path(os.environ.get("TEMP", str(Path.home()))) / "iep-native-smoke-error.txt")))
            path.parent.mkdir(parents=True, exist_ok=True); path.write_text(error, encoding="utf-8")
            return 2
        QMessageBox.critical(None, APP_NAME, error)
        return 2
