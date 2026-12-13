# Image Explorer Professional 0.4.6 C++20 — ревью кода

**Область ревью:** изменения P0 по безопасным файловым операциям, декодированию изображений, сканированию каталогов, геометрии UI и автоматизации Release Gate.

## Проверенные участки

- `SafeFileOps.cpp`: отсутствие перезаписи существующих файлов, атомарная запись через временный файл, SHA-256 временного файла, повторная проверка SHA-256 источника перед фиксацией копии, повторная канонизация каталога назначения.
- `FileScanner.cpp`: запрет обхода reparse points и символических ссылок.
- `ImageDecoder.cpp`: проверка размеров изображения и числа пикселей до полного декодирования.
- `MainWindowUi.cpp`: фиксированная ширина левой панели для соответствия геометрии интерфейса 0.4.5.
- `test_core.cpp`: проверка PNG/JPEG/TIFF/WebP, искусственно завышенных заголовков PNG, ссылок на каталоги и файлы, безопасных файловых операций.
- `main.cpp`: отдельный режим измерения обычного запуска без предварительной инициализации OCR.
- `.github/workflows/build-cpp20-windows.yml`: сборка, тесты, smoke tests, startup benchmark, сравнение UI и SHA-256.

## Дополнительный проход ревью — 12.12.2026

### Дополнительно проверено

- Полноэкранный режим: главное окно скрывается; диалог без рамки содержит только изображение; Esc закрывает режим. Сначала отображается кэшированный preview, затем фоновая задача загружает изображение в размере, рассчитанном по геометрии экрана.
- `ImageDecoder::decodePreview`: глобальный лимит `QImageReader` в 128 МиБ устанавливается через `std::call_once`, чтобы параллельные потоки не выполняли конкурентную повторную настройку.
- `test_ui.cpp`: добавлен интеграционный тест, который создаёт изображение и локальную БД, выбирает изображение, открывает полноэкранный режим и проверяет отсутствие панелей/кнопок, скрытие главного окна и выход по Esc.
- `MainWindowUi.cpp`: справка расширена разделами по ключевым кнопкам и режимам. Команды, которые в UI Comparison Build не реализованы, явно помечены как заглушки. Навигация «Назад/Вперёд» использует собственную историю HTML-разделов.
- `CMakeLists.txt` и workflow: добавлена опциональная Release IPO/LTO; в CI включается явно и фиксируется в манифесте. Это эксперимент оптимизации, а не доказанное улучшение размера/скорости до завершения замеров.
- `build-cpp20-windows.yml`: манифест включает список файлов пакета с SHA-256, отдельный `SHA256SUMS.txt`, метрики сравнения скриншотов и startup benchmark.

### Статус проверки

- Статическое ревью выполнено до следующей контрольной сборки.
- Окончательный статус новых тестов, LTO и упаковки должен подтверждаться только CI-запуском на текущем HEAD.
- Успешный старый запуск на предыдущем commit не считается подтверждением новых изменений.

## Дополнительный проход ревью — каталоговый поиск и миграция SQLite v4

### Проверенные изменения

- Database::initializeSchema: FTS5-таблицы asset_catalog_fts и annotation_fts создаются после гарантированного наличия исходных колонок; при первом создании индексы перестраиваются из существующих таблиц.
- Триггеры синхронизируют FTS при insert/update/delete активов и insert/update/delete тегов. Индекс OCR остаётся связанным с source_mtime_ns, поэтому устаревший OCR не участвует в каталожном поиске.
- Миграция повышает user_version до 4; для схемы v3 создаётся резервная копия до добавления новых индексов.
- Database::searchAssets использует подготовленный SQL, ограничивает длину входных строк, проверяет диапазоны фильтров и экранирует пользовательские FTS-термы кавычками. Поиск поддерживает Unicode/кириллицу, имя, путь, теги и при включённой опции OCR.
- upsertAnnotation проверяет id, рейтинг, длины и NUL-байты; запись выполняется транзакционно.
- UI поддерживает ext:, rating:, fav:, size> и size<; результат повторно проверяется по времени изменения файла перед открытием.
- Добавлены тесты по кириллице, тегам, OCR, комбинированным фильтрам, обновлению тегов и миграции v3 → v4.

### Риски, оставшиеся после ревью

1. Фильтры EXIF/IPTC/XMP и естественные диапазоны дат пока не реализованы; нельзя трактовать подсказки Python 0.4.5 как уже перенесённую функциональность.
2. Текущая форма поиска показывает до 500 результатов; для больших выдач нужен отдельный keyset-поток результатов и виртуализированный диалог.
3. SQL-поиск выполняется синхронно в UI-потоке. После проверки фактической производительности на 100k+ записей следует перенести длительные запросы в отменяемую фоновую задачу.
4. rootUtf8 фильтруется точным совпадением сохранённого корня. Нормализация регистронезависимых Windows-путей и объединение вложенных корней остаются отдельной задачей.
5. Новые тесты, компиляция MSVC, миграция и упаковка ещё должны быть подтверждены CI на актуальном HEAD.

## Результаты ревью

- Критических ошибок в рассмотренных изменениях не обнаружено.
- Существующие файлы не должны перезаписываться: финальная фиксация выполняется через операцию без замены существующего назначения.
- Проверки источника и каталога назначения повторяются непосредственно перед финальной фиксацией.
- Временный файл проверяется по SHA-256 до публикации.
- Ограничения размеров изображения проверяются до выделения памяти для полного декодирования.
- Сканер не должен переходить по reparse points.
- Автоматические тесты проверяют не только успешные сценарии, но и отказ небезопасных операций.

## Остаточные риски и ограничения

1. Файловые операции остаются основанными на путях. Между последней проверкой и системным вызовом фиксации теоретически остаётся очень узкое окно гонки. Полное устранение требует отдельной реализации на Windows handle-based API с контролем идентичности файлов и каталогов.
2. Startup benchmark измеряет 20 отдельных запусков на одной CI-машине с прогретым системным файловым кэшем; это не эквивалентно холодной загрузке Windows.
3. Глобальный SSIM и точное совпадение пикселей предназначены для количественного сравнения скриншотов; окончательное UX-соответствие требует визуального просмотра.
4. Функциональный перенос версии 0.4.5 ещё не завершён. Команды-заглушки перечислены в `KNOWN_LIMITATIONS_RU.md`.

## Решение ревью

**Ревью исходного кода выполнено.** Автоматические тесты и сборка должны быть подтверждены текущим успешным CI. Документ не является разрешением на production-релиз. Версия 0.4.5 остаётся контрольной до полного функционального Release Gate.


## Дополнительный аудит — границы фильтров каталожного поиска, 12.12.2026

Статически выявлены и исправлены в кандидате два дефекта:

1. Значение maxSizeBytes == 0 одновременно обозначало «нет верхней границы» и допустимый нулевой размер. Добавлен отдельный hasMaxSize; для совместимости старые вызовы с положительным maxSizeBytes продолжают работать.
2. UI принимал fav:0, но не передавал отрицательное условие в SQL. Добавлен явный excludeFavorites, условие COALESCE(an.favorite,0)=0 и отклонение взаимоисключающих фильтров.

Добавлены тесты на zero-byte верхнюю границу, исключение избранного, противоречивые флаги и невозможный диапазон. Проверка исходного кода выполнена; сборка и тесты нового commit должны подтвердить результат до присвоения PASS.


## UI regression follow-up — 12.12.2026

Диагностический пакет run 48954222011 показал: C++20 Release build прошёл, core QtTest завершился с 31 passed / 0 failed. UI parity test остановился на проверке ширины dock свойств (фактически 127 px при ожидании 120–124 px), а fullscreen test не завершился. В эталоне 0.4.5 ширина видимой области правой панели составляет около 124 px; UI dock ограничен 124 px. Одноразовый timer в fullscreen test заменён polling видимого диалога и watchdog, чтобы исключить преждевременный timer и бесконечное ожидание.

Результат этих исправлений считается предварительным до полного CI на соответствующем commit.


## CI pipeline review — устранение повторной установки vcpkg

В логах C++20 workflow зафиксировано, что Tesseract устанавливался дважды: в bootstrap step и повторно внутри CMake toolchain manifest install. Повторная установка занимала около 2,9 минуты. В workflow добавлены проверки наличия sqlite3 и tesseract в целевом triplet, а CMake получает VCPKG_MANIFEST_INSTALL=OFF для использования уже установленных пакетов. Проверить по новому run, что CMake configure сокращён и targets корректно находят оба пакета.


## vcpkg manifest install-root correction — 12.12.2026

Run #178 failed after vcpkg had successfully installed both dependencies. The verification command used vcpkg list without the manifest install root and therefore inspected a different classic-mode directory. The workflow now specifies a shared absolute build/native/vcpkg_installed path for both vcpkg install --x-install-root and CMake VCPKG_INSTALLED_DIR. Verification checks actual SQLite/Tesseract headers and package metadata under the selected triplet. CMake manifest auto-install remains disabled to avoid repeating installation.

Await a new complete run before marking this CI correction as validated.


## Code review — альбомы и категории

Проверена граница файловых операций: копирование разрешено только через SafeFileOps::copyVerified, который не перезаписывает назначения, отклоняет символические ссылки/reparse points и проверяет целостность копии. Перемещение оставлено выключенным, потому что безопасная атомарная операция перемещения ещё не реализована; удаление исходника после обычного копирования не используется.

Назначение категории читает существующую аннотацию, проверяет JSON-массив тегов и сохраняет остальные поля без сброса favorite/rating/colorLabel/albums. Категория хранится как отдельный category:<label> тег. SQL-фильтр использует параметр и json_quote(?), а не конкатенацию пользовательского текста в SQL.

Добавлены тесты Database annotation lookup, точного фильтра категории, удаления категории из поиска после замены тега и UI-интеграция копирования/назначения категории. Требуется подтверждение MSVC/Qt CI перед Release Gate.


## CI review — run #179

Первый полный C++20 Release pipeline на commit b1fdec3 подтвердил: MSVC compilation, 31/31 core tests, 4/4 UI tests, CTest 3/3, 100k catalogue test 9.35 s, real EXE smoke pass, startup median 157.89 ms and p95 175.56 ms. Pipeline завершился failure только из-за пустого benchmark output file: PowerShell Get-Content вернул null, и .NET Regex.Match бросил ArgumentNullException. Исправлен захват вывода через QtTest -v2 -o report,txt плюс stdout/stderr fallback. Добавлены NATIVE_BUILD_MANIFEST.json (per-file size/SHA-256) и upload native package с if: always(), чтобы артефакт не терялся при отказе отдельного шага метрик.


## Дополнительное ревью run #180

CI показал две ошибки MSVC C2027 в MainWindow.cpp: вызовы QFileSystemModel::filePath() и QFileSystemModel::rootPath() при неполном типе. Проверено, что MainWindowUi.cpp включал QFileSystemModel, но это не распространяется на отдельную единицу трансляции MainWindow.cpp. Добавлено прямое подключение <QFileSystemModel> в файл-потребитель. Повторная сборка MSVC x64 Release обязательна; тесты после этого compile fix ещё не подтверждены.


## Review: annotation editing

Добавлено редактирование favorite/rating через отдельную операцию saveCurrentAnnotation(). Перед записью читается существующая аннотация; меняются только favorite и rating. Поля colorLabel/tagsJson/albumsJson остаются нетронутыми. Сохранение использует существующую транзакционную Database::upsertAnnotation() с валидацией диапазона рейтинга. Контролы сбрасываются и отключаются для файлов, не связанных с записью каталога; ошибка чтения не маскируется значениями по умолчанию. UI-тест проверяет начальную загрузку и сохранение изменений вместе с категорией.


## CI failure review — run #182

Проверен полный log run #182 на commit 7c61b4d. Настройка MSVC, Qt 6.12.1, pinned vcpkg и CMake configure завершились успешно. Компиляция остановилась на одной диагностике MSVC C2280 в MainWindow.cpp:889: удалённый QString::QString(const QByteArray&). Ошибка вызвана передачей QByteArray sourceTags в SessionJournal::log(QString, QString, ...). Добавлено явное UTF-8 преобразование QString::fromUtf8(sourceTags.constData(), sourceTags.size()).

После compile failure тесты и запуск EXE не выполнялись, поэтому исправление не считается подтверждённым до нового полного run. Артефакт C++20-кандидата run #182 отсутствует.

## Release artifact gate review

Ранее Generate native build manifest и Upload native C++20 candidate package имели if: always(). При отказе компиляции manifest корректно обнаруживал отсутствие EXE и завершался без пакета, но upload step мог отображаться как success при отсутствии файлов (if-no-files-found: warn). Изменено на if: success() и if-no-files-found: error. Benchmark diagnostics остаются always(), чтобы не терять причины отказа.

## Проверка ясности 0.4.5 reference / 0.4.6 candidate

Legacy Python/PySide6 workflow запускается на ветке cpp20-migration-0.4.6 намеренно: он собирает Python 0.4.5 из закреплённого source archive + патчей для эталонного UI screenshot. C++20 workflow использует screenshot для visual comparison. Это не сборка текущего C++20-кода. Имена workflow и artifact обновлены, чтобы исключить трактовку как откат версии.


## CI orchestration review — reusable 0.4.5 baseline

The Python 0.4.5 UI baseline is immutable with respect to native C++ source changes. Rebuilding it on every C++ commit caused redundant work and, together with cancel-in-progress, repeatedly canceled both the reference and C++ jobs. The legacy workflow now watches only its own Python source archive/patch inputs; the C++20 workflow finds the latest successful, unexpired reference artifact and records run ID, reference commit, artifact ID/digest and screenshot SHA-256 in the acceptance manifest. The active C++20 run is allowed to finish while only the newest pending run is retained. Verify this behaviour in the next full CI before marking the pipeline correction PASS.


## Code review — batch album copy

Команда копирования использует selectedIndexes только для текущего indexed asset и работает по всем выбранным строкам. Перед файловой операцией сверяется фактический mtime с mtime из модели/SQLite; устаревшие и недоступные записи пропускаются. Каждая операция независимо вызывает SafeFileOps::copyVerified: исходник не открывается для записи, назначение не перезаписывается, целостность копии проверяется. Ошибка одного файла не прерывает остальные копии; итоговая сводка содержит количество успешных и пропущенных элементов. Если открыто изображение вне каталога, сохраняется прежний single-file сценарий.

UI regression расширен двумя разными исходниками, Ctrl/Shift-подобным множественным выделением через QItemSelectionModel, побайтовой проверкой обеих копий и проверкой сохранности оригиналов. Ожидает Windows CI на актуальном HEAD.


## Code review — bulk category assignment

Пакетная операция получает уникальные положительные asset ID из selectedIndexes, а при отсутствии множественного выделения использует текущий asset. Для каждого ID отдельно читает аннотацию, проверяет JSON-массив тегов, удаляет прежнюю category:* метку и записывает выбранную. Другие поля AssetAnnotationRecord не изменяются. Ошибка одной записи не останавливает остальные; журнал фиксирует ID и причину. UI regression проверяет две выбранные записи и поиск по категории, ожидает CI.


## Review correction — unknown mtime in batch copy

Run #190 exposed a correctness issue in the new multi-select copy path: selected rows with mtime baseline 0 were excluded before copy. Treat 0 as "unknown", not "invalid"; include the row, require the source to be readable, and let SafeFileOps validate stability and SHA-256 during copy. Compare timestamps only when the catalogue has a nonzero baseline. The UI test now exercises this sentinel and includes the current status message in its failure diagnostic. Pending full CI rerun.


## UI comparison review — dock geometry

The first C++20 screenshot was visually close but the bottom thumbnail dock began 22px too low. The old comparator's hard-coded regions were also inaccurate: thumbnails included the right properties dock, and right-properties metrics covered only the upper main area. The comparator now uses measured 0.4.5 coordinates (98px top chrome, main bottom 538px, thumbnails top 548px, 136px right dock) and emits the reference geometry in JSON. Screenshot mode clears persisted dock state and applies deterministic target sizes after the 1280x800 resize. Still only empty-state comparison; populated preview/metadata scenario remains future work.


## Review correction — QtTest diagnostic macro

Qt 6.12 rejected the added QTRY_VERIFY2_WITH_TIMEOUT invocation because its timeout/message argument order differs from the assumed signature. The test now emits the current copy status with qInfo and uses the established QTRY_VERIFY_WITH_TIMEOUT macro. Product code is unchanged by this correction; rerun required.


## Review follow-up — apply dock size after show

Run #193 passed all tests and build steps, but the screenshot SHA-256 was identical to run #186, proving the pre-show resizeDocks call did not affect the active QMainWindow layout. The snapshot-only geometry adjustment now runs 80ms after show(), sets a 220px minimum for the bottom thumbnail dock in snapshot mode, applies resizeDocks again, and logs actual dock geometries. This is intentionally limited to UI snapshot mode; user-resized production layouts remain governed by saved QSettings. Verify screenshot hash and measured dock y-position in the next CI run.


## Code review — batch favorite/rating application

Добавлена отдельная команда массового применения favorite/rating к выбранным изображениям. Она собирает уникальные положительные asset ID из selectedIndexes, при пустом выделении использует текущий asset, перед изменением читает существующую аннотацию и меняет только favorite/rating. Теги, категории, цветовая метка и альбомы сохраняются. Ошибки чтения/записи учитываются по каждому изображению отдельно и журналируются; UI показывает количество успешных операций и ошибок. UI test проверяет применение к двум выбранным изображениям после пакетного копирования и назначения категории. Ожидает полного MSVC/Qt CI.


## Run #195 — compiler failure review and corrective patch (12.12.2026)

**Finding CR-195-01 — build blocker.** MSVC/Qt 6.12 rejected two mixed-type multi-argument calls to `QString::arg()` in the new batch-annotation handler. The calls supplied an `int64_t` and a `QString` to the variadic string-view overload. Replaced them with explicit `qlonglong` conversion and chained `.arg(...).arg(...)` calls. The accompanying `SessionJournal::log()` diagnostics were compiler fallout from the invalid argument expression, not a changed journal API.

**Finding CR-195-02 — selection handling.** The batch operation previously required `currentAssetId_ > 0` before it inspected selected rows. It now accepts a valid multi-selection independently; the current asset is used only as the documented single-item fallback when no rows are selected. If neither exists, the operation exits with a clear status message.

**Finding CR-195-03 — diagnostic accuracy.** A failed read previously logged the first failure text for later failed assets. Each failed read now captures and logs its own error while retaining the first error only for the user-facing summary.

**Regression expansion.** The UI integration test now seeds distinct metadata on both selected assets and verifies that batch favorite/rating updates preserve the second asset's color label, custom tag and album membership. It also verifies the no-selection/current-asset fallback changes exactly one record.

**Verification status:** source and tests updated; Windows MSVC Release build and all subsequent tests are pending the new CI run. Run #195 remains FAILED and is not retroactively treated as passing.


## P0-03 — verified move with SQLite identity preservation (12.12.2026)

Implemented a guarded move workflow for indexed library assets:

1. Require explicit user confirmation and reject unindexed direct-open files.
2. Create a no-overwrite temporary copy and verify source stability, size and SHA-256.
3. Preserve the source modification timestamp on the destination when the target filesystem permits it; store the actual destination timestamp in SQLite.
4. Update the existing asset row by `asset_id` and expected old path in one SQLite transaction. The asset ID is retained, so annotation, album membership and OCR rows remain attached; FTS triggers update the path/name index.
5. Remove the original only after the database update and a second size/time/SHA-256 verification.
6. If original removal fails, the catalogue remains attached to the verified destination and neither copy is deleted. This avoids rolling the catalogue back to a source that may have changed or disappeared.

Destination collisions are never overwritten. Added core tests for hash-gated deletion (including same-size/same-timestamp content replacement), symlink rejection, SQLite path-conflict handling, FTS update and metadata/OCR identity preservation, plus a UI integration test moving two selected images.

**Verification:** implementation committed; Windows Release Gate is pending. No claim of successful move is made until the new CI run passes.


### CI #198 — review of the first move integration test

The Release build and link succeeded. The UI integration test initially failed at source deletion because the test itself kept two source files open through QFile handles; Windows correctly denied deletion while those handles remained open. The fixture now closes its read handles before exercising move. The UI also now reloads whenever SQLite has changed, including the safe partial case where the destination is committed but the source cannot be deleted. This avoids displaying a stale source path. A follow-up Release Gate is required.


## P0-04 — native EXIF/IPTC/XMP metadata reading

Added a Windows Imaging Component (WIC) metadata reader. It uses the native WIC query-reader interface and recursively traverses nested metadata blocks; no external metadata DLL or GPL library was added. Metadata is stored as bounded JSON in the existing SQLite metadata_json column and displayed in the existing metadata tree. New scans extract metadata in the scan worker; older rows are read lazily and persisted only if the file modification timestamp still matches the indexed timestamp.

Safety limits: maximum nesting depth 8, 4,096 metadata items, 1 MiB aggregate text, 8 KiB per value and 64 KiB per binary value. Binary XMP is decoded as text when it is a recognizable XMP packet; IPTC binary values are retained as bounded Latin-1 text. Common camera, exposure, ISO, focal length, IPTC caption/keywords and XMP title/description/creator tags receive readable labels; the original WIC query path remains available in the tooltip.

Added a synthetic JPEG fixture containing EXIF camera data, an IPTC caption and an XMP title, plus an SQLite mtime-guarded metadata persistence test and a UI tree assertion. Metadata editing is not implemented by this stage; this is a read-only extraction/display stage.

**Verification:** Windows Release Gate is pending. Scan-time overhead and coverage across installed RAW codecs still require measurement.


## P0-05 — exact and perceptual image hash engine

Added a streaming SHA-256 implementation plus 64-bit perceptual hashes: pHash (low-frequency 2D DCT) and dHash (9×8 grayscale difference). The existing SQLite sha256/phash/dhash columns are now populated through a guarded batch API. Hash updates are conditional on the indexed mtime; rescanning a changed file clears all old hashes, while a same-mtime rescan preserves the cache.

The hash engine uses the existing bounded ImageDecoder preview path, so perceptual hashing does not decode full-resolution pixels. Exact hashes are streamed in 1 MiB chunks. The UI search action is not wired yet; this commit establishes and tests the engine/cache only.

Tests cover byte-identical exact copies, identical pixels stored in PNG and BMP producing the same perceptual hashes, batched cache persistence and mtime-based invalidation. Windows Release Gate pending.


## P0-05 — user-facing duplicate and visual similarity search

Connected the former similarity placeholder to a background search workflow. The selected image is hashed first; the library is then paged in batches of 500. Exact copies are matched by SHA-256; visual matches use the weighted pHash/dHash Hamming score and the existing similarity threshold control. Hashes are cached in SQLite in batches of 100, with mtime checks before and after hashing. The normal thumbnail keyset query remains lightweight; a separate hash query loads the extra columns only for this operation.

The operation reports progress and supports cancellation. Completed hash batches are retained on cancellation. Results are capped at 500 exact and 500 visual matches per search; double-click opens the selected file. A UI integration test seeds a byte-identical copy and a visually identical BMP/PNG pair and verifies one exact plus one visual match.

**Verification:** Windows Release Gate pending.


## CI #203 — compile review and correction

The first UI integration build caught two compile-time omissions in the new workflow: MainWindow.cpp used QSpinBox methods while only the forward declaration was visible, and the UTF-8 filesystem path conversion helper had not been added to this translation unit. Both are corrected by including QSpinBox and routing UTF-8 paths through the existing pathFromQString conversion. No runtime/test result is claimed for #203 because the Release target did not compile. Re-run is #204.


## P0-05 refinement — separate exact-only and visual-only modes

Toolbar actions now invoke separate modes: exact-only uses SHA-256 and skips perceptual preview decoding; visual-only uses pHash/dHash and excludes byte-identical files from the visual-only list; the album action continues to show both categories. The SHA-only update path preserves already cached pHash/dHash values through SQL COALESCE. Core tests verify SHA-only operation and cache preservation; UI test exercises all three modes. CI #205 pending.


## P1 — image comparison workspace

Replaced the compare placeholder with a working two-image comparison dialog. It requires two selected thumbnails (Ctrl/Shift) and offers side-by-side, opacity-controlled overlay, and amplified RGB difference modes. One zoom slider controls both images. Inputs are decoded through the bounded preview decoder at up to 1600×1600; the comparison is visual inspection, not a full-resolution forensic pixel-diff. A UI integration test checks all three modes, opacity control, and synchronized zoom range. CI #206 pending.


## P0-04 review — dynamic codec matrix and malformed payloads

The previous decoder matrix asserted only PNG/JPEG/TIFF/WebP positive fixtures, while the runtime registry could expose additional Qt codecs. The new candidate iterates the runtime read/write capability list and requires every bidirectional codec to round-trip a 16x16 sample. It also tests malformed payload rejection for every installed reader extension, content-based detection when a PNG is named .jpg, and positive SVG/GIF decoding through ImageDecoder. This is still not a complete decoder security boundary: Qt plugin enumeration is not equivalent to WIC coverage, read-only codecs need dedicated positive fixtures, and process isolation/fuzzing remain open.


## P0-04 follow-up — positive fixtures for read-only codecs

CI #255 showed 21 runtime formats: 17 read/write codecs passed round-trip, while GIF/SVG/SVGZ/TGA were read-only. All 21 rejected malformed payloads; GIF and SVG positive fixtures passed. The next candidate adds a minimal uncompressed TGA fixture and a standards-compliant gzip-wrapped SVGZ fixture so the currently installed read-only formats all have positive coverage. The gzip test helper emits one stored DEFLATE block and computes the trailer CRC32/ISIZE; it does not add a runtime dependency.
