# ФАЗА 0 — Инвентаризация Image Explorer Professional 0.4.0

## Исходная точка
- Репозиторий: https://github.com/asnik2002/ImageExplorerProfessional-build
- Исходная ветка: `professional-0.3.0`
- Базовый commit: `c33a66051ebc6e9266904574bbced43a21833434`
- Целевая ветка: `professional-0.4.0`
- CI artifact run: https://github.com/asnik2002/ImageExplorerProfessional-build/actions/runs/48638503691
- CI artifact: `ImageExplorerProfessional-0.3.0-Professional-Windows-x64`
- SHA-256 извлечённого исходного архива 0.3.0: `e3bbc4c9980b4f36742ac56749bc0651a7f830d22262f864ba059c12e994b2ce`
- Источник: `IEP_0.3.0_NATIVE_SOURCE.zip`, извлечённый из artifact успешной сборки.

## Карта модулей
| Файл | Назначение |
|---|---|
| `run.py` | Нативная точка входа в Qt Widgets |
| `iep/native_app.py` | Базовое окно, QSettings, потоки сканирования/анализа/миниатюр, навигация, карантин, сравнение |
| `iep/native_ui_v03.py` | UI 0.3.0: QDockWidget, PreviewCanvas, панель групп, редактор, распознавание, Vosk, темы/языки |
| `iep/db.py` | SQLite: assets, scan_runs, app_settings |
| `iep/scanner.py` | Инкрементальное сканирование по path/size/mtime_ns, отметка missing |
| `iep/image_engine.py` | Декодирование, метаданные, хеши, миниатюры, реестр форматов |
| `iep/analysis_tools.py` | Точные и похожие изображения, BK-tree, UnionFind |
| `iep/compare.py` | Метрики и разностное изображение |
| `iep/config.py` | Пути LOCALAPPDATA, SQLite, кеш, карантин, экспорты |
| `tests/test_core.py` | Шесть core-тестов |
| `tests/test_native_entry.py` | Четыре статических теста архитектуры/entry point |
| `ImageExplorerProfessional.spec` | PyInstaller one-file Windows |
| `requirements-build.txt` | Qt, Pillow, OpenCV, pytesseract, Vosk, sounddevice, PyInstaller |

## Точки входа и хранение
- Entry point: `run.py -> iep.native_ui_v03.main()`.
- Основное окно: `native_ui_v03.MainWindow`, наследуется от `native_app.MainWindow`.
- Persistent settings: `QSettings("IEP", "ImageExplorerProfessional")`.
- DB: `%LOCALAPPDATA%\\ImageExplorerProfessional\\iep.sqlite3` для frozen build.
- Базовые таблицы: `assets`, `scan_runs`, `app_settings`.
- В БД нет версии схемы (`PRAGMA user_version` не используется).
- Список корневых папок и расположение dock-панелей сохраняются в QSettings.
- Группы совпадений хранятся JSON в QSettings; результаты OCR в 0.3.0 не сохраняются структурированно.

## Карта сигналов/слотов
- `ScanWorker.progress/result/failed` -> `_scan_progress/_scan_done/_scan_failed`.
- `AnalysisWorker.result/failed` -> `_analysis_done/_analysis_failed`.
- `ThumbnailTask.ready` -> `_thumbnail_ready`.
- `PreviewTask.ready` -> `_preview_ready`.
- `QListWidget.itemSelectionChanged` -> `_selection_changed`.
- `QListWidget.itemDoubleClicked` -> `_open_external`.
- `QTreeWidget.itemDoubleClicked` группы -> `_group_item_open`.
- `RecognitionWorker.progress/result/failed` -> `_recognition_progress/_recognition_done/_recognition_failed`.
- `VoiceWorker.recognized/status/finished` -> `_voice_command/status_label/_voice_finished`.
- Toolbar QAction -> choose/scan/duplicates/similar/compare/edit/recognition/quarantine/convert.
- QShortcuts Left/Right/F11 -> навигация и fullscreen.

## Найденные дефекты и подтверждённые причины
1. **Редактор, `'int' object is not callable`** — подтверждённая первопричина: `PIL.Image.width` и `PIL.Image.height` являются целочисленными свойствами, но в `iep/native_ui_v03.py:194-200` вызываются как методы: `self.source.width()`, `self.source.height()`. Исправить на свойства и добавить unit/regression тест создания редактора.
2. **Fullscreen не соответствует ТЗ** — `native_ui_v03.py:782-783` только вызывает `showFullScreen()` у главного окна; меню, toolbar, docks, preview header и status bar остаются видимыми. ESC вызывает `showNormal()`, но нет отдельного image-only window и надёжного восстановления maximized state.
3. **Новые папки не показывают всю библиотеку** — `_scan_done` базового окна восстанавливает список корней, но устанавливает текущим именно просканированный root. После сканирования список фильтруется этим root; нет режима автоматического возврата к объединённому представлению «Все изображения».
4. **Группы совпадений** — `_populate_groups` только наполняет дерево; нет команд возврата к полной библиотеке/снятия фильтра. Выбор членов группы работает только для уже загруженных миниатюр. Нет явного состояния фильтра.
5. **Кнопка положения миниатюр** — `_build_thumb_title:573` всегда устанавливает текст «Справа ▸» и подключает только `move_thumbnails_right`; методы перемещения не обновляют подпись и не синхронизируются с ручным перемещением dock.
6. **OCR** — `RecognitionWorker:365-374` использует только `image_to_string`; не возвращает bounding boxes/word confidence и не создаёт отдельного окна результатов. Основной viewer не имеет общего OCR API с редактором. Доступность Tesseract проверяется, но ошибки отдельных файлов остаются только в details.
7. **Результаты распознавания** — `_recognition_done:912-919` выводит усечённый текст в дереве; нет копирования, экспорта, координат и визуализации областей.
8. **Редактор** — `ImageEditDialog` содержит простые фильтры, но нет статуса последнего действия/истории/общего OCR. Оригинал не перезаписывается, что необходимо сохранить.
9. **Контекстное меню миниатюр** — у `thumb_list` не задан CustomContextMenu; команды миниатюр отсутствуют.
10. **Автопросмотр** — отсутствуют slideshow timer, кнопка между Назад/Вперёд и настройки интервала.
11. **Настройки** — отдельного Settings dialog нет; часть настроек находится в title bar миниатюр, часть в QSettings без пользовательского окна.
12. **Справка** — `show_help` показывает один QMessageBox с кратким текстом; нет оглавления, поиска, F1 и документации элементов.
13. **Компактный режим иконок** — toolbar установлен в ToolButtonTextOnly, переключателя режима нет.
14. **Дополнительная ошибка безопасности/данных** — `scanner.scan_folder` корректно отмечает missing только после полного обхода без walk errors; это поведение сохранить. `DB.list_assets` фильтрует path через LIKE с корнем без обязательного разделителя, что может захватить соседние папки с общим префиксом; исправить граничное сравнение.
15. **Версионная несогласованность** — `iep/__init__.py` и окно 0.3.0, но `config.APP_VERSION` и `VERSION.txt` остались 0.2.0. Синхронизировать при релизе.

## План БД
- Для P0 требуется сохраняемое структурированное OCR: добавить `recognition_results` и `recognition_regions`.
- Для контекстного меню/избранного/рейтингов/цветовых меток/тегов/альбомов: добавить `asset_annotations` с FK на assets.
- Ввести `PRAGMA user_version` и миграцию с версий 0 -> 1.
- До миграции существующей БД сделать SQLite online backup в timestamped `.bak`; новую БД не копировать.
- Не менять и не удалять существующие строки assets/scan_runs/app_settings.
- Миграция должна быть идемпотентной и транзакционной; при ошибке восстановление из backup.

## Базовые тесты
- Локально на Python 3.13.5: `python -m unittest discover -s tests -v` — 10/10 PASS.
- Установлены: Pillow, OpenCV, pytesseract, pytest.
- Не установлены в текущем контейнере: PySide6, Vosk, sounddevice.
- Поэтому локальный Qt GUI test пока заблокирован отсутствием PySide6; целевая Windows GUI проверка должна выполняться в GitHub Actions.
- Успешный Windows CI 0.3.0: build, unit tests, PyInstaller one-file и Qt offscreen smoke test — PASS; это не заменяет интерактивную приёмку на ПК пользователя.

## Фаза 0 — результат
Инвентаризация выполнена по реально скачанному артефакту ветки 0.3.0. P0 дефекты локализованы. Изменения схемы БД запланированы с обязательным резервным копированием. Следующий этап — исправление P0.
