# Архитектура Image Explorer Professional 0.4.6

## Архитектурная граница

Текущий нативный candidate — C++20 / Qt 6.12.1 / Windows x64. Python/PySide6 0.4.5 остаётся функциональным и визуальным reference. Каталог v04/ сохранён как исторический источник поведения и сценариев; он не является runtime-слоем нового приложения.

## Слои

### UI / application

- native/src/app/main.cpp — запуск приложения и изолированные smoke/benchmark режимы.
- MainWindow / MainWindowUi — главное окно, команды и композиция панелей.
- AssetListModel — Qt item model каталога.
- PreviewCanvas — отображение выбранного изображения.
- ImageTools — команды обработки и экспортные действия.

UI вызывает core services; файловые операции и SQL не должны дублироваться в виджетах.

### Core

- Database — SQLite schema, миграции, транзакции, keyset paging и FTS.
- FileScanner — обход дерева каталогов и формирование asset records.
- ImageDecoder — probing, декодирование, ограничения размера/пикселей и preview.
- ImageMetadataReader — метаданные изображения.
- OcrEngine — локальный Tesseract OCR; языковые данные eng/rus.
- SafeFileOps — проверяемое копирование/перемещение, no-overwrite, атомарное создание и проверки reparse-point/source replacement.
- PreviewCache — ограниченный RAM LRU cache.
- ImageSimilarity — сравнение изображений.
- AnimatedGif — GIF encoding с ограничением размера результата.
- ImageSheet, EditProject, PreviewAdjustments — контактные листы, проект коррекции и преобразования preview.
- SessionJournal — ограниченный журнал текущего сеанса в памяти.

## Хранение и потоки

- Каталог по умолчанию: Windows AppLocalDataLocation, обычно %LOCALAPPDATA%\ImageExplorerProfessional.
- База: iep.sqlite3.
- IEP_DATA_DIR переопределяет каталог для тестов и изолированных запусков.
- Перед миграцией схемы создаётся резервная копия; миграции не должны удалять пользовательские строки.
- Индексация и preview выполняются вне GUI thread.
- Keyset paging не загружает весь каталог в UI-модель; начальная модель ограничена 500 строками в benchmark.
- Preview LRU ограничен 128 MiB; очередь миниатюр ограничена 64 заданиями и использует два фоновых worker.
- Оригиналы не изменяются при индексировании и preview.

## Безопасные файловые операции

Core должен соблюдать следующие инварианты:

1. Не перезаписывать существующее назначение.
2. Перед destructive move подтвердить идентичность source и destination через открытые handles и хеш/метаданные конкретной операции.
3. Не обходить reparse points как обычные каталоги.
4. Создавать новый результат атомарно; при ошибке удалять временный файл.
5. Не удалять исходник, если после копирования изменилась его идентичность.
6. Отмена не должна оставлять частичный итоговый файл.

Эти правила проверяются в NativeCoreTests и отдельном SafeFileOps P0-03 gate.

## Зависимости

- Qt 6.12.1: Core, Gui, Widgets, Concurrent, Test; runtime plugins включаются в portable package.
- SQLite 3.55.0 с FTS5.
- Tesseract 5.5.5 и Leptonica 1.87.0.
- GIFLIB 6.1.3.
- Transitive image codecs из pinned vcpkg baseline.
- Windows APIs: Windows Imaging Component (windowscodecs), COM (ole32) и property system (propsys).

Точные версии, licenses и unresolved distribution issues перечислены в DEPENDENCIES_AND_LICENSES.md.

## Тестовая архитектура

- test_core.cpp — core, DB, decoder, OCR, SafeFileOps, GIF и data-integrity regressions.
- test_ui.cpp — Qt UI acceptance и screenshot capture.
- test_catalog_benchmark.cpp — 100k catalogue benchmark.
- check_shutdown.py — реальный EXE lifecycle.
- check_scan_close.py — закрытие UI во время indexing.
- ui_compare.cpp — сравнение Python 0.4.5 и C++20.
- source_manifest.py — tracked-source inventory, SHA-256 и архивные manifests.
- release_gate.py — единая проверка automated evidence, licenses, manual Windows acceptance и UI parity.

## Не реализовано как завершённая parity

Наличие классов/файлов не означает, что функции 0.4.5 перенесены полностью. OCR workflow, расширенный редактор, сравнение, дубликаты, альбомы, smart search, video/RAW/AI и другие домены остаются предметом отдельной feature matrix и acceptance. Не объявлять их готовыми без проверенных сценариев.
