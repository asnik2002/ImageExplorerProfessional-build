# Image Explorer Professional 0.4.6 — известные ограничения

**Текущая контрольная сборка:** Actions #259 PASS, exact source commit 2c684cb6d1669c71db7710b93c2166d5c3b01f0a; Windows x64 / MSVC 2022 / Qt 6.12.1 / C++20 Release.  
**Final artifact:** 107 007 505 bytes; SHA-256 632755e462dbce3411a8ca5926dcda1dd0eabd9a6b52bed9f9a116aefa8b26d2.  
**EXE:** 7 333 888 bytes; SHA-256 1d21d8622ea5c566bd039bab4177bf4afef7ab86d59881ba335753dc0d9d22c0.  
**Тесты:** 50 core + 9 UI + 3 CTest; SafeFileOps 10/10; 0 failed / 0 skipped.  
**Performance:** startup median 129.05 ms / observed P95 235.81 ms; 100k catalogue insert 4.508 s, 100 pages query 81 ms.  
**UI comparison:** 92.4922% exact pixels, MAE 5.98486, SSIM 0.962206; UI parity не завершена.  
**Эталон:** Python/PySide6 0.4.5, branch professional-0.4.5-search-index.  
**Статус:** UI_COMPARISON_ONLY; не production release.

## Текущие blockers

- Ручная Windows 10 acceptance не приложена.
- Ручная Windows 11 acceptance не приложена.
- UI parity не принята: остаются измеримые отличия панелей и отдельных областей.
- Qt 6.12.1 license mode и соответствующие notices не подтверждены в runtime package.
- Microsoft VC++ runtime и DXC runtime требуют точной provenance/redistribution evidence.
- Tesseract traineddata Apache-2.0 notice добавлен; package должен подтвердить его наличие и SHA.
- В репозитории не объявлена собственная project license.
- Исторический ZIP 0.1.2 имеет неполный внутренний manifest: .gitignore указан в SHA256SUMS/BUILD_MANIFEST, но отсутствует в архиве. Он не используется как активная база.
- Не все функции Python 0.4.5 перенесены в C++20.
- WIC, RAW, HEIC/HEIF, AVIF, JPEG XL, PDF/PSD, fuzzing и decoder worker isolation остаются открытыми.
- Startup P95 измерен на warm OS cache и CI runner; это не обещание времени запуска на пользовательском ПК.
- Benchmark 100k не заменяет стресс-тестирование реальных каталогов, дисков и памяти.

## Исторические сведения

Все сведения ниже относятся к более ранним commit/run и не заменяют checkpoint #259.

## Что исторически проходило автоматические проверки

Следующие результаты получены на более раннем commit b1fdec3 (run #179). Они не подтверждают текущий HEAD и не заменяют повторный CI после последующих изменений.

- Windows x64 Release build.
- Основные нативные тесты, включая миграции и операции с файлами.
- Декодирование PNG, JPEG, TIFF и WebP.
- Проверки повреждённых и чрезмерно больших изображений.
- Сканирование вложенных каталогов с запретом обхода reparse points.
- Защита атомарной записи и копирования от перезаписи существующих файлов.
- UI layout test для основных панелей.
- Запуск EXE без HTTP-сервера.
- Отдельный smoke test OCR с языками rus/eng.

## Дополнительные результаты предыдущего CI (не подтверждают текущий HEAD)

- Полноэкранный просмотр скрывает главное окно и все элементы управления; выход выполняется по Esc.
- Полноэкранное изображение декодируется в фоне с целевым размером по геометрии экрана.
- Справка расширена описаниями команд и честно помечает временные заглушки.
- Навигация «Назад/Вперёд» в справке ведёт собственную историю просмотренных разделов.
- Для декодирования превью глобальный лимит Qt на выделение памяти настраивается однократно на 128 МиБ.

## Реализовано в текущем исходном коде; ожидает подтверждения CI на актуальном commit

- SQLite schema v4: FTS5-индексы по имени/пути файлов, тегам и сохранённому OCR.
- Общий поиск с Unicode/кириллицей, AND-prefix запросами и безопасной параметризацией SQL.
- Фильтры API: расширение, корень библиотеки, рейтинг, избранное, диапазон размера и времени изменения.
- Панель поиска подключена к каталожному поиску; поддерживаются ext:, rating:, fav: и size>.
- Поиск из панели альбомов использует выбранные формат, рейтинг и область.
- Добавлены тесты поиска по кириллице, тегам, OCR, фильтрам и миграции схемы v3 → v4.

Эти изменения не считаются прошедшими Release Gate до успешной сборки и выполнения тестов для текущего HEAD.

## Что ещё не разрешено считать завершённым

- Полное функциональное соответствие Python 0.4.5.
- Полный перенос всех команд и диалогов.
- Производительность на больших реальных библиотеках относительно 0.4.5.
- Полноценный UX-аудит всех сценариев, клавиатурных команд и диалогов.
- Финальная проверка установщика и чистой Windows-машины.
- Подписание релиза и production Release Gate.

## Реализовано в исходном коде текущего кандидата; ожидает повторного CI

- Безопасное пакетное копирование одного или нескольких выбранных изображений в папку альбома через SafeFileOps с проверкой актуальности записей, SHA-256 и запретом перезаписи.
- Пакетное ручное назначение категории всем выделенным изображениям с сохранением существующих аннотаций.
- Редактирование избранного и рейтинга 1–5 с сохранением в SQLite.
- Общий поиск по имени/пути, тегам и актуальному OCR с фильтрами ext:, rating:, fav: и size.
- UI-интеграционный тест копирования, назначения категории и редактирования аннотаций.

## Временные заглушки

В этой сравнительной сборке визуально восстановлены, но ещё не реализованы полностью следующие группы функций:

- глобальные группы дубликатов и расширенные отчёты качества; базовый поиск похожих/точных дубликатов от выбранного изображения и сравнение пары реализованы;
- редактор: экспорт и долговременная история правок. Пять быстрых поправок предпросмотра подключены к обработке пикселей;
- карантин, пакетная конвертация и пакетная обработка;
- расширенная защита файловых операций от TOCTOU через handle-based Windows API и полный fault-injection набор; базовое проверяемое перемещение с обновлением SQLite реализовано;
- фильтры по EXIF, автоматические/интеллектуальные категории и естественные даты (ручное назначение категории уже реализовано);
- голосовое управление;
- уменьшение размера файлов и слои/ретушь. Реестр кодеков показывает доступные Qt-плагины и результат пробы в памяти;
- независимые рабочие области, контактные листы, коллажи и гистограммы;
- редактирование EXIF/IPTC/XMP и хронологическая лента.

Нажатие на соответствующие команды может открывать информационную заглушку вместо выполнения операции. Это сделано намеренно: сборка предназначена для сравнения интерфейса, а не для имитации готовой функциональности.

## Правило выпуска

Версия 0.4.5 остаётся контрольной рабочей версией. Кандидат C++20 не получает статус замены до подтверждения функциональной паритетности, успешного полного Release Gate и ручной приёмки.


## Дополнительный кандидат исправления поиска — 12.12.2026

- Исправлено представление активной верхней границы размера, включая 0 байт (size<1b).
- Реализовано фактическое исключение избранного для fav:0 / favorite:false.
- Добавлена проверка конфликтующих диапазонов и противоречивых фильтров.
- Добавлены регрессионные тесты SQLite.

Изменения ожидают CI на текущем commit; пока не считать их прошедшими Release Gate.


## Уточнение по run #182 — 12.12.2026

Последний C++20 Release run остановился на compile-time ошибке C2280 в MainWindow.cpp: QByteArray передавался в QString-параметр журнала без явного преобразования. Следовательно, перечисленные выше результаты run #179 — исторические, а новые функции (копирование в альбом, категория, избранное/рейтинг) ожидают повторного подтверждения тестами на актуальном commit. До успешного полного CI версия 0.4.6 не является готовым релизом.


## Дополнительный этап после run #194

- Добавлена команда пакетного применения избранного и рейтинга ко всем выделенным изображениям.
- Существующие теги, категории, цветовые метки и альбомы должны сохраняться.
- Добавлен UI regression на два выбранных изображения.
- Результат пока не подтверждён CI; сборка остаётся UI_COMPARISON_ONLY.


## Run #195 — уточнение статуса пакетных меток

Пакетное применение избранного и рейтинга добавлено в исходный код, но run #195 остановился на компиляции из-за некорректного смешанного вызова `QString::arg()`. Исправление компиляции, независимая обработка выделения, точность ошибок журнала и дополнительные проверки сохранения метаданных подготовлены. Функция остаётся **неподтверждённой CI**, пока новый полный Windows Release Gate не завершится успешно.


## Ограничения безопасного перемещения (новый этап P0-03)

- Перемещаются только изображения, зарегистрированные в SQLite; файл, открытый напрямую вне каталога, не перемещается, поскольку у него нет стабильной записи каталога.
- При совпадении имени в папке назначения операция для этого файла пропускается; перезаписи нет.
- Если исходник изменился после копирования или его нельзя безопасно удалить, каталог остаётся на проверенной копии, а исходник не удаляется. При наличии исходника пользователь увидит предупреждение о двух копиях.
- Если обновление SQLite не удалось, исходник остаётся на месте, а проверенная копия удаляется только после повторной проверки.
- Перемещение использует копирование с SHA-256, поэтому может занимать время для больших файлов и сетевых папок. Это намеренный компромисс в пользу сохранности оригинала.
- Новый сценарий требует успешного полного Windows Release Gate перед публикацией.


## Windows file-handle behaviour during move

Windows may deny deletion while another process still holds the source file without delete sharing. This is treated as a safe partial move: SQLite remains pointed at the verified destination, the source is not forcibly removed, and the UI reloads to reflect the committed database path. The user can close the process holding the source and retry cleanup later.


## Metadata reader coverage and limits (P0-04)

- Uses Windows Imaging Component; actual tag availability depends on the image container and installed WIC codec.
- WIC provides EXIF/IPTC/XMP metadata query support for common JPEG/TIFF containers; other formats may expose only their format-specific metadata or none.
- RAW vendor-specific MakerNotes may be absent, opaque or codec-dependent. No claim of complete proprietary RAW metadata support is made.
- Metadata is read-only in this stage. Editing, writing tags back into image files and conflict-safe metadata export remain future work.
- Metadata extraction is bounded by explicit item/depth/size limits to prevent oversized or deeply nested metadata from consuming unbounded memory.
- Scan-time performance impact and real-world coverage across the user's image corpus must be measured before enabling a final release gate.


## Similarity-search implementation status

- SHA-256, pHash and dHash calculation/cache are implemented and covered by core tests in P0-05.
- The user-facing search button, background progress/results workflow and pair comparison are implemented and covered by UI regression tests. Search is relative to the selected image; global duplicate-group browsing and richer quality reports remain future work.
- Cached hashes are invalidated when the indexed file modification timestamp changes. Files whose on-disk mtime differs from the catalog are not safe candidates for matching until re-indexed.


## Duplicate and visual-similarity search

- The user-facing button is connected. It searches relative to the currently selected image, not all duplicate groups globally.
- First search may read every indexed image to compute missing SHA-256/pHash/dHash; it runs in the background, reports progress and can be cancelled. Completed hash batches remain cached.
- Exact matches require equal SHA-256. Visual matches use a weighted pHash/dHash score and the user-selected threshold.
- Results are capped at 500 exact and 500 visual matches per query. Files with stale on-disk mtime are skipped until the library is re-indexed.
- The score is a perceptual similarity heuristic, not a semantic AI image-understanding score.

- CI #203 did not produce a candidate: the Release target failed to compile due to missing QSpinBox include and missing UTF-8 path conversion helper. Both fixes are committed; validate with CI #204 before claiming the similarity UI is released.


## Search modes

The toolbar exposes separate exact-only (SHA-256) and visual-only (pHash/dHash) searches; the album action combines both. Exact byte copies are excluded from the visual-only list. Exact-only mode skips perceptual preview decoding and preserves cached pHash/dHash values. This refinement is committed; CI #205 is pending.


## Image comparison

- The comparison dialog is implemented for two selected library images, with side-by-side, overlay (opacity slider), and amplified RGB difference modes.
- A shared zoom control is provided. The inputs are bounded previews up to 1600×1600, not full-resolution source images. The difference view is intended for visual inspection; do not treat it as a forensic or lossless pixel audit.
- Full-resolution tiled comparison and synchronized scroll-position/pan are not yet implemented.
- Slideshow timer and playback controls remain pending.

## P0-03 — Windows handle-based file-operation candidate

Кандидатная реализация вынесена в отдельную ветку cpp20-migration-0.4.6-safeops, основанную на проверенном коммите 6bfe4c6. Основная ветка 0.4.6 и подтверждённые артефакты не изменяются.

В кандидате:
- открытие исходного файла с запретом совместного доступа на запись и удаление; проверка обычного файла, reparse-point и стабильного File ID;
- последовательное открытие и удержание дескрипторов всех компонентов родительского пути без FILE_SHARE_DELETE;
- потоковое копирование через ReadFile/WriteFile с SHA-256, проверкой размера и повторным чтением источника;
- сохранение LastWriteTime;
- создание временного файла через CREATE_NEW и атомарное переименование по дескриптору через SetFileInformationByHandle(FileRenameInfo), без перезаписи назначения;
- удаление источника только через проверенный handle;
- для перемещения — повторная проверка File ID исходника, SHA-256 источника и назначения непосредственно перед запросом удаления;
- тестовые точки fault injection для частичной записи, отказа перед commit и отказа перед удалением.

Статус: **IMPLEMENTED IN CANDIDATE — NOT YET CI-VERIFIED**. Пакет P0-03 нельзя считать закрытым до полного Windows Release Gate, проверки всех новых fault-injection тестов и ревью журнала CI. Отказ файловой системы при удалении временного файла может оставить временный файл для ручной диагностики; финальный файл назначения при этом не публикуется.


## Дополнительное исправление кандидата после CI #221

Обнаруженная ошибка компиляции MSVC в тесте Q_OS_WIN устранена в следующем кандидатном коммите. Кроме того, рабочие буферы SafeFileOps уменьшены до 64 KiB для снижения риска переполнения стандартного стека потока Windows. Fault injection теперь выполняется только на Windows, где реализованы соответствующие тестовые точки. Это исправления в кандидатной ветке; до успешного полного CI они не считаются принятыми.


## CI gate for SafeFileOps P0-03

The latest candidate workflow includes a dedicated Windows acceptance step requiring all ten SafeFileOps file-operation tests to report PASS. It writes SAFEFILEOPS_P0_03_GATE.json and records the result in acceptance_latest.json and BUILD_MANIFEST.json. The gate is not considered passed until a complete CI run for the exact current commit uploads those reports and artifacts.


## Album move source-hash consistency

If the library catalog already contains a SHA-256 for an image, the move workflow now compares it with the hash produced during the handle-locked copy. A mismatch cancels the move and preserves the original instead of silently updating the catalog to changed bytes. This check is conditional when no cached hash exists.


## Win32 rename correction pending verification

The first runtime test run exposed Windows error 87 from the handle-based same-directory rename. The candidate now uses RootDirectory=NULL with a fully qualified target path, while holding the validated parent-directory handles to prevent directory substitution. The rename remains no-overwrite. This correction is pending a new Windows CI run.


## Animated GIF — bounded atomic output

The GIF encoder now writes into a bounded QBuffer (maximum encoded payload 256 MiB) and commits the completed byte array through SafeFileOps::writeNewAtomically. It no longer reopens its own QTemporaryFile through an exclusive Windows source handle. A failed decode, cancellation, or encoding error leaves no partial output; existing destinations are never overwritten. The memory cap is intentional and must be reflected in the UI help.


## P0-04 decoder test hardening — candidate

The next candidate expands tests to dynamically round-trip every installed Qt format that supports both reading and writing, reject malformed payloads for every installed reader format, verify magic/content detection when the file extension is wrong, and decode SVG/GIF through the shared ImageDecoder path. This does not yet add WIC, RAW, HEIC/HEIF, AVIF, JPEG XL, PDF or PSD decoders. Dedicated positive fixtures for read-only formats, fuzzing, worker-process isolation and full-file integrity verification remain open.


## P0-04 read-only codec fixtures — next candidate

CI #255 verified 17 read/write Qt codecs by round-trip and rejected malformed payloads for all 21 installed reader formats. Positive GIF and SVG fixtures also passed. The next candidate adds positive fixtures for the remaining read-only TGA and SVGZ codecs. Full P0-04 remains open for WIC, RAW, HEIC/HEIF, AVIF, JPEG XL, PDF/PSD, fuzzing, decoder worker-process isolation and memory/RSS stress.


## Проверка CI #259

На точном commit 2c684cb6d1669c71db7710b93c2166d5c3b01f0a подтверждены 50 native tests, 9 UI tests, SafeFileOps 10/10, CTest 3/3, EXE/OCR smoke, shutdown, close-during-indexing и 100k catalogue benchmark. UI comparison остаётся частичным: exact pixels 92.4922%, MAE 5.98486, SSIM 0.962206. Автоматический PASS не заменяет ручную Windows 10/11 acceptance и UI parity review.

## Release blockers

До production release обязательны: ручная Windows 10 и Windows 11 acceptance, UI parity sign-off, полный vcpkg/Qt/Microsoft/DXC license audit, project license decision и explicit release approval. Пока любое из этих условий не PASS, productionReleaseEligible=false.
