# Статус миграции 0.4.5 → C++20 / 0.4.6

Обновляется по фактически проверенным commit и CI. Наличие исходного кода или тестового сценария само по себе не означает PASS.

## Актуальная контрольная точка — 13.12.2026

- Сохранённый legacy MASTER: main, commit 8ab45f08d8ea85e48a2bcd3e5eebd23051b8561b (0.1.2).
- Functional/UI reference: professional-0.4.5-search-index, commit ad479b05b87c9c12e8e8101f2072b7212906279f.
- Проверенный C++20 candidate: cpp20-migration-0.4.6-safeops, commit 2c684cb6d1669c71db7710b93c2166d5c3b01f0a.
- Windows CI #259: PASS на exact HEAD; run 49086596591.
- Native QtTest 50/50; UI QtTest 9/9; CTest 3/3; SafeFileOps P0-03 10/10.
- Реальный EXE/OCR smoke, штатное и аварийное закрытие, close-during-indexing: PASS.
- 100k catalogue: 100000 rows / 100 pages / insert 4508 ms / query 81 ms / initial model 500.
- Startup: 20 processes / median 129.05 ms / observed P95 235.81 ms.
- UI comparison с 0.4.5: 92.4922% exact RGB pixels / MAE 5.98486 / SSIM 0.962206. Полная parity не подтверждена.
- Final artifact: 107007505 bytes; SHA-256 632755e462dbce3411a8ca5926dcda1dd0eabd9a6b52bed9f9a116aefa8b26d2; BUILD_MANIFEST 49/49, SHA256SUMS 51/51.
- Архив main 0.1.2: внешний SHA/sidecar подтверждены, внутренний manifest INCOMPLETE — в ZIP отсутствует .gitignore, указанный в двух внутренних списках; архив остаётся только историческим reference.
- Статус: UI_COMPARISON_ONLY; Windows 10/11 manual acceptance, UI parity и полный license clearance остаются открытыми.
- PR #6 остаётся Draft; эта governance ветка создана отдельно от exact candidate HEAD.

### Текущая матрица приёмки

| Пакет | Состояние на exact HEAD #259 | Что подтверждено | Что остаётся |
|---|---|---|---|
| P0-01 | PASS | Windows x64 Release, MSVC 2022, Qt 6.12.1, pinned vcpkg, EXE package, manifests | Повторяемость на чистой пользовательской Windows 10/11 |
| P0-02 | PASS для automated slice | Native 50/50, UI 9/9, CTest 3/3, EXE/OCR smoke | Полная функциональная parity с 0.4.5 |
| P0-03 | PASS | SafeFileOps gate 10/10, no-overwrite, atomic create, reparse-point и handle-based проверки | Дополнительные fault-injection/crash-recovery сценарии на реальной Windows |
| P0-04 | PARTIAL | Qt decoder, content probing, dimension/pixel guards, PNG/JPEG/TIFF/WebP и базовые malformed-file tests | WIC, RAW, HEIC/HEIF, AVIF, JPEG XL, PDF/PSD, fuzzing и decoder process isolation |
| P0-05 | PARTIAL | Release build, EXE lifecycle, startup benchmark | Cold-start и размер на целевых ПК |
| P0-06 | PASS для 100k benchmark | Keyset paging, 100k rows, 100 pages, 4508 ms insert, 81 ms query, initial model 500 | Реальные большие папки, RSS/memory и UI responsiveness на целевых ПК |
| P0-07 | PARTIAL | Local-only base flow, RAM-only journal, no local HTTP server | Полная network/privacy audit и diagnostic export |
| P1 | PARTIAL | OCR RU/EN, catalog, preview, edit, GIF и базовые workflows | Полная матрица 0.4.5 и acceptance каждого P1 requirement |
| P2 | NOT STARTED / PARTIAL | Архитектурная дорожная карта | AI, video, cloud adapters, SDK и расширенные домены |

### Run #259 evidence

- Run: https://github.com/asnik2002/ImageExplorerProfessional-build/actions/runs/49086596591
- Source commit: 2c684cb6d1669c71db7710b93c2166d5c3b01f0a.
- EXE SHA-256: 1d21d8622ea5c566bd039bab4177bf4afef7ab86d59881ba335753dc0d9d22c0.
- Final artifact: 107007505 bytes; SHA-256 632755e462dbce3411a8ca5926dcda1dd0eabd9a6b52bed9f9a116aefa8b26d2.
- Source branch и exact commit фиксируются в CI manifest; PASS не переносится на более поздний commit.

### Governance status

SOURCE_MANIFEST.json должен содержать SHA-256 каждого tracked source/config/test/reference file и audit внутренних manifests/sidecars архивов. RELEASE_GATE.json объединяет automated CI, notices, Qt/MSVC/DXC provenance, Windows 10/11 manual acceptance, UI parity и явное approval. Tag/release/MASTER не создаются.


## Историческая базовая точка (до safeops candidate)

- Функциональная база: 0.4.5, commit `84c558cd7c6d41088021aded8d95838e84a1e634`.
- Нативная ветка: `cpp20-migration-0.4.6`.
- PR: #2, Draft, target `professional-0.4.5-search-index`.
- Исходная реализация 0.4.5 остаётся нетронутой и должна сохраняться как fallback.

## Историческая таблица пакетов (до run #259; не текущий статус)

| Пакет | Состояние | Что реально реализовано в ветке | Что остаётся до закрытия |
|---|---|---|---|
| P0-01 | PASS на контрольном native commit b477; текущая OCR-ветка проверяется | C++20, CMake, Qt 6.8.3, pinned vcpkg, MSVC 2022, deployment, smoke и SHA-256 pipeline | Полный повторный gate для OCR/UI commit bf007b8 и reproducibility package |
| P0-02 | Частично / контрольная база PASS | На b477: 20 QtTest passed, CTest 2/2 и 100k benchmark PASS. В OCR-пакете добавлены проверки stale-index, FTS query escaping, invalid OCR options и timestamp roles; новый CI ожидается | Полная parity-матрица 0.4.5 и acceptance на чистой Windows 11 |
| P0-03 | Частично | Проверяемое копирование, SHA-256, atomic no-replace, транзакционный batch upsert, 8-writer race test; OCR save/search сверяет индексированный mtime с фактическим временем файла | Fault injection, symlink/path traversal, source mutation and crash-recovery tests |
| P0-04 | Частично | Qt decoder, content probing, dimension/pixel guards, corrupt-file test, PNG/JPEG/TIFF/WebP; OCR дополнительно ограничивает 12M пикселей и отказывает, если decoder не умеет предварительное масштабирование | Все codec fixtures, multi-frame, full-read integrity и decoder isolation |
| P0-05 | Не закрыт | Release linker options и smoke-test pipeline | Сравнительные EXE/package size и cold-start benchmark |
| P0-06 | Частично / benchmark PASS | Keyset paging, background scan, SQLite batch indexing (256 rows/transaction), async preview, thumbnail grid (2 workers / 64 queued), shared 128 MiB RAM LRU cache; 100k CTest PASS (2.15 s) | RSS/memory budget, scan throughput and UI responsiveness gate on large real folders |
| P0-07 | Частично | Local-only base flow, RAM-only timestamped journal | Network audit, archive/path hardening, explicit diagnostic export |
| P1-01—P1-12 | Частично | Реализован первый OCR vertical slice: локальное распознавание выбранного изображения, русский/английский, отображение текста, word regions, SQLite/FTS5 поиск и открытие результата | Batch OCR, язык/PSM settings, полный перенос 0.4.5, редактор, сравнение, дубликаты, альбомы и расширенный поиск |
| P2-01—P2-09 | Не начаты | Архитектурная дорожная карта | AI-анализ, видео, workflow, облачные адаптеры, SDK и comparative native benchmarks; базовый OCR не считать AI-функцией |

## Исторические результаты CI — 2026-12-11 (не текущий HEAD)

### Нативная контрольная база b477b6f

- C++20 workflow #48850643706: SUCCESS; Windows Server 2022, MSVC 2022 x64, Qt 6.8.3, CMake configure/build, CTest, windeployqt, EXE smoke, SHA-256 и upload.
- Native QtTest: 20 passed, 0 failed, 0 skipped; CTest 2/2, 100k benchmark 2.15 s.
- Native smoke marker: `ok|0.4.6|cpp20-native-qt|no-http-server`.
- EXE SHA-256: `60f6d8213639f0f5747182059552e82a1232f85e67efd33ed85dfbd18e63d10b`.
- ZIP SHA-256: `65794a6c42f0e2f465638f68f9480f74d391411d095f45bc4fdc7a009189f226`.
- Эти контрольные суммы относятся только к commit b477b6f, не к текущему OCR кандидату.

### OCR-core commit 5db07c3

- Legacy 0.4.5 workflow #48853606832: SUCCESS.
- C++20 build дошёл до компиляции тестов, но остановился на C++23-only `std::string::contains` в тестовом assertion; C++20 engine и UI файлы скомпилировались.
- Несовместимое assertion заменено на C++20-compatible `find` в следующем development commit.

### OCR/UI candidate bf007b8

- Legacy 0.4.5 workflow #48856315383: SUCCESS; 77 тестов за 21.458 s, OCR tests/benchmark, single-file EXE, Qt startup smoke и upload.
- Legacy smoke marker: `ok|0.4.5|native-qt-window|no-http-server`.
- Legacy EXE SHA-256: `68d20404b7bbad2f1c213db30ed7f92b8d34c0b823e5dc7cfb60aa9882aa2d57`.
- Legacy artifact digest: `sha256:32c09b671c301744e17170f7c0353f30c12840a5c2c8dc100e558341faa6a3c8`.
- Native C++20 workflow #48856315417 для commit bf007b8: CMake configure и C++20 Release build прошли; pinned OCR data скачаны. QtTest: 22 passed, 1 failed — OCR fixture зависел от Arial/Qt font directory, отсутствовавшего на runner. Исправлено в development PR #4 предварительно отрисованными PNG-fixture без системных шрифтов; повторный полный gate ожидается.

CI PASS относится только к указанному commit и пройденным gate. Это не доказывает feature parity или интерактивную приёмку на Windows 11.

## CI и Release Gate

Не присваивать статус PASS до получения результата для одного и того же commit:
1. C++20 configure/build;
2. полный native test suite;
3. 100,000-row catalogue benchmark;
4. legacy 0.4.5 regression suite;
5. windeployqt deployment;
6. фактический запуск собранного EXE с отдельным временным каталогом;
7. SHA-256 EXE и архива;
8. отсутствие P0 дефектов.

Если workflow падает на настройке runner или DLL search path, это исправление CI, а не автоматическое доказательство ошибки/исправности прикладного кода. Сохранять исходные логи.

## Следующий приоритет

1. Получить независимую повторную сборку и проверить детерминированность manifest/архива.
2. Добавить RSS, p50/p95 каталога и throughput scanner в benchmark JSON.
3. Завершить fault-injection, symlink/path traversal, source mutation and crash-recovery tests P0-03.
4. Добавить codec fixture matrix, multi-frame и full-read integrity tests P0-04.
5. Завершить native CI для OCR/UI, затем добавить пакетное OCR с отменой и прогрессом.
6. Закрыть fault-injection и codec fixture matrix до следующего release candidate.


## Дополнительный аудит каталожного поиска — кандидат 12.12.2026

В ветке добавлены исправления двух граничных случаев, выявленных статическим ревью:

- верхняя граница размера теперь имеет отдельный флаг активности, поэтому фильтр size<1b может корректно выразить верхнюю границу 0 байт;
- fav:0 / favorite:false теперь формирует SQL-условие исключения избранных файлов;
- конфликтующие фильтры избранного и пустые диапазоны размера отклоняются явно;
- добавлены SQLite-регрессии для нулевого размера, исключения избранного и конфликтующих условий.

**Статус:** исходный код изменён; результаты сборки и тестов на новом commit ожидаются. До успешного CI эти исправления не считаются подтверждёнными.


## UI smoke-test findings and correction candidate — 12.12.2026

Диагностический артефакт прерванного запуска 48954222011 восстановлен и изучен:

- C++20 Release compilation на commit 54a909d завершилась успешно.
- Core QtTest: 31 passed, 0 failed.
- UI test выявил расхождение: QDockWidget свойств имел ширину 127 px при ожидаемом диапазоне 120–124 px. По эталонному скриншоту 0.4.5 видимая область правой панели составляет около 124 px; ширина UI ограничена 124 px.
- Полноэкранный UI-тест использовал одноразовый таймер, который мог сработать до фактического появления модального окна. Тест переведён на опрос видимого диалога и watchdog 5 секунд, чтобы CI не зависал при регрессии.

**Статус:** изменения подготовлены отдельным кандидатом; требуется полный повторный C++20 и UI CI.


## Оптимизация нативного CI — 12.12.2026

Анализ полного лога run 48954222011 показал двойную установку зависимостей vcpkg: явная команда vcpkg install устанавливала Tesseract, затем CMake toolchain повторно запускал manifest install. Повторная установка Tesseract занимала ещё около 2,9 минуты; весь этап CMake configure завершался примерно за 365 секунд.

В workflow добавлена проверка наличия SQLite и Tesseract для целевого triplet и параметр VCPKG_MANIFEST_INSTALL=OFF при CMake configure. Это должно использовать уже установленные пакеты и исключить повторную установку.

**Статус:** изменение CI отправлено; экономия времени и корректность конфигурации должны быть подтверждены новым run. Это оптимизация CI, а не результат сборки приложения.


## Исправление ложного отказа vcpkg verification — 12.12.2026

Run #178 подтвердил, что установка SQLite и Tesseract завершалась успешно, однако дополнительная проверка вызывала команду vcpkg list без указания install root. В manifest mode эта команда читала классическую директорию Visual Studio и возвращала "No packages are installed", хотя зависимости находились в manifest install tree.

В workflow устранена ошибочная проверка:
- задан единый абсолютный install root: build/native/vcpkg_installed;
- vcpkg install получает этот путь через --x-install-root;
- наличие SQLite и Tesseract проверяется по фактическим заголовкам и share metadata в triplet-каталоге;
- тот же путь передаётся CMake через VCPKG_INSTALLED_DIR;
- VCPKG_MANIFEST_INSTALL=OFF сохраняется, чтобы CMake не запускал вторую установку.

**Статус:** изменение CI подготовлено и отправляется; успешность подтверждается только новым полным run.


## Рабочая область альбомов — функциональный этап

В кандидате подключены реальные операции вместо двух UI-заглушек:

- «Копировать фото сюда» выполняет проверенное копирование через SafeFileOps: исходник остаётся неизменным, SHA-256/размер сверяются, перезапись существующего файла запрещена, reparse/symlink-пути отклоняются.
- «Переместить фото сюда» явно отключено до реализации отдельной атомарной операции перемещения. Кнопка больше не имитирует выполнение.
- Назначение категории записывает специальный тег category:<категория> в аннотацию, сохраняя существующие избранное, рейтинг, цветовую метку, теги и альбомы.
- Фильтр категорий использует точное совпадение JSON-тега в SQLite.
- Добавлен безопасный read API для аннотаций и тесты сохранения/чтения.
- Добавлен UI-интеграционный тест: копирование файла в альбом, сохранность оригинала, назначение категории и сохранение ранее существовавших аннотаций.

**Статус:** реализация и тесты добавлены в кандидат. Ожидается полный C++20 CI; до его завершения пакет не считается подтверждённым.


## Run #179 — первый подтверждённый нативный Release build

На commit b1fdec3 CI прошёл следующие этапы:
- MSVC 2022 x64 Release compilation — PASS;
- Qt 6.12.1, SQLite 3.55.0 (FTS5/JSON1) и Tesseract 5.5.5 — PASS;
- core QtTest — 31 passed / 0 failed;
- UI QtTest — 4 passed / 0 failed;
- CTest — 3/3 passed;
- тест каталога на 100 000 записей — PASS (9,35 с);
- запуск настоящего C++20 Qt EXE в smoke mode — PASS;
- 20 запусков обычного режима — PASS; медиана 157,89 мс, p95 175,56 мс.

Run получил итоговый статус failure только на отдельном сборщике метрик: PowerShell Get-Content вернул null для файла, в который был направлен stdout/stderr QtTest при запуске с -v1. Сам CTest benchmark прошёл. Скрипт заменён на штатный QtTest report file (-v2 -o report,txt), с резервным чтением stdout/stderr и проверкой на пустой отчёт.

Добавлены обязательная генерация NATIVE_BUILD_MANIFEST.json с размером и SHA-256 каждого файла и upload native candidate artifact до UI screenshot step, чтобы собранный EXE не терялся из-за ошибки последующего benchmark-репортинга.


## Run #180 — compile regression and correction

После включения операций альбомов run #180 остановился на компиляции MainWindow.cpp: MSVC C2027, incomplete type QFileSystemModel на строках вызова filePath() и rootPath(). Причина — файл использовал методы QFileSystemModel через указатель, но не включал полный заголовок типа. В кандидат добавлен явный #include <QFileSystemModel>. Это исправление compile-time зависимости, поведение функций не меняет. Повторный Release build и тесты обязательны; до их завершения кандидат остаётся неподтверждённым.


## Этап: редактирование избранного и рейтинга

В рабочей области альбомов добавлены реальные элементы редактирования текущего изображения:
- флажок «Избранное»;
- рейтинг от 1 до 5 звёзд и вариант «Без оценки»;
- команда «Сохранить метки».

При выборе изображения значения загружаются из SQLite. Сохранение обновляет только favorite/rating и сохраняет цветовую метку, теги, категории и альбомы. Свойства выбранного изображения показывают избранное и рейтинг. Справка обновлена, прежнее описание заглушек копирования заменено актуальным состоянием.

UI-интеграционный тест расширен: он проверяет загрузку исходного рейтинга, изменение favorite/rating, сохранение, последующее назначение категории и сохранность всех полей аннотации.


## Run #182 — точная причина compile failure и исправление

На commit 7c61b4d84d9956a6aaacfc31eb0a691efd0420e0:
- MSVC x64, Qt 6.12.1, pinned vcpkg bootstrap и CMake configure прошли успешно.
- Release compilation остановилась на MainWindow.cpp:889, MSVC C2280: удалённый конструктор QString(const QByteArray&).
- Причина: QByteArray sourceTags передавался в SessionJournal::log(), где ожидается QString. В Qt 6 неявное преобразование QByteArray в QString запрещено.
- Исправление: явное QString::fromUtf8(sourceTags.constData(), sourceTags.size()).
- Unit/UI tests, EXE smoke, startup benchmark и UI comparison в этом run не выполнялись, так как компиляция остановилась.
- Артефакт C++20-кандидата не создан; run #182 не является успешной сборкой 0.4.6.

## Почему в CI видна версия 0.4.5

Run #286 (тот же исходный commit 7c61b4d) — отдельная Python/PySide6 0.4.5 reference-сборка. Workflow извлекает закреплённый IEP_0.2.0_NATIVE_SOURCE.zip, применяет старые Python-патчи и создаёт эталонный UI_REFERENCE_0.4.5.png. C++20 workflow скачивает этот снимок для сравнения интерфейса. Это не checkout ветки 0.4.5 и не откат C++20-кода.

Артефакт run #286: 181225443 bytes; SHA-256 ff1afc7a96a3a1679063329446264dedb3c7ae4ab8d45c03824de131f922f100. Он содержит Python 0.4.5 reference package и служит только контрольной базой; не считать его результатом разработки C++20.

## Исправление прозрачности CI и справки

- Legacy workflow и его artifact переименованы, чтобы явно обозначать Python 0.4.5 UI reference.
- C++20 workflow использует новое имя reference artifact.
- Генерация native build manifest и upload промежуточного C++20 candidate теперь выполняются только при успешности предыдущих шагов; отсутствие файлов считается ошибкой, а не успешной загрузкой.
- Диагностические логи по-прежнему загружаются при отказе сборки.
- Исправлены устаревшие пункты справки: копирование в альбом, назначение категории, избранное/рейтинг и общий поиск уже подключены; перемещение оригинала остаётся отключённым.

**Статус:** исправления внесены в исходный кандидат. Требуется новый полный C++20 CI; до него сборка, тесты и EXE остаются неподтверждёнными.


## CI orchestration review — reuse reference baseline and avoid cancellation churn

Runs #183, #184 and #185 were cancelled when newer commits (#004bade, #d1b4e55 and #9d5ede2) reached the same branch while their builds were active. This is the configured cancel-in-progress behaviour, not a compiler/test failure. The 0.4.5 Python reference was also rebuilt for every C++ source change because the legacy workflow watched native/** and build-cpp20-windows.yml.

Pipeline correction:
- The 0.4.5 Python reference workflow now runs only when its pinned Python source archive, patch scripts, v04/** or build-payload/** changes (or by manual dispatch). It no longer rebuilds on every native C++ commit.
- The C++20 workflow reuses the latest successful, unexpired Python 0.4.5 reference artifact on the same branch, regardless of the C++ commit SHA.
- The final manifest and acceptance report record the reference workflow run, source commit, artifact ID/digest and screenshot SHA-256.
- C++20 concurrency no longer cancels the active build on every new commit. One active verification can finish while newer commits replace the pending run.

The currently running Python baseline run #290 is expected to create the first reusable artifact with the explicit reference name. The next full C++20 run must validate artifact lookup, compilation, QtTest, CTest, EXE smoke, benchmarks, UI comparison and SHA-256. No Release Gate PASS is inferred from the workflow changes alone.


## Этап: пакетное копирование выбранных изображений

В существующей модели миниатюр уже включён ExtendedSelection; команда «Копировать фото сюда» теперь обрабатывает все выбранные элементы, а не только текущий файл. Для каждого indexed asset перед копированием сверяется mtime с записью SQLite. Файлы с устаревшей записью пропускаются. Каждый допустимый файл проходит SafeFileOps::copyVerified с проверкой целостности и запретом перезаписи. Прямо открытый файл вне каталога по-прежнему можно скопировать как одиночный.

UI-тест расширен до двух разных изображений: оба выбираются одновременно, копируются в папку альбома, побайтно сравниваются с оригиналами; исходники должны остаться на месте. Проверяется итог «успешно 2 из 2». Новый этап ожидает C++20 CI.


## Этап: пакетное назначение категории

Назначение категории теперь обрабатывает все выделенные в панели миниатюр изображения. Для каждого asset ID аннотация читается отдельно, JSON-теги проверяются, старая category:<...> метка заменяется новой. Избранное, рейтинг, цветовая метка, пользовательские теги и альбомы сохраняются. Ошибка чтения/JSON/записи одного файла не прерывает обработку остальных; итог показывает успешное число и ошибки.

UI regression использует два выделенных изображения, проверяет наличие категории у обоих и сохранность исходных полей первой аннотации. Изменение ожидает полного Windows CI.


## Run #186 — первый полный C++20 Release PASS

Run #186 на коммите 9d5ede2 завершился успешно: QtTest 32/32, CTest 3/3, Windows EXE smoke PASS, OCR rus/eng PASS, startup median 155 ms / P95 176.61 ms, каталог 100 000 записей: insert 6.57 s, query 89 ms. UI empty-state screenshot exact pixels 87.29%, global per-channel SSIM 0.9194. Это сравнение пустого состояния окна, не полная визуальная приёмка populated UI. EXE: 7,006,720 bytes; SHA-256 8e6061498fc1ac72e23e4477c2d6c9b7f33819b8afa5314657d0e011b146d45f. Python 0.4.5 reference EXE: 181,883,643 bytes. C++ EXE примерно в 25.96 раза меньше; дистрибутив по-прежнему включает Qt/Tesseract runtime.

## Run #190 — UI test finding and correction

Run #190 failed one UI integration assertion: the second selected image was not copied. Root cause: selected rows with expectedMtime <= 0 were discarded. Zero is a valid "unknown timestamp" sentinel and must not silently remove a selected asset. The copy path now includes all selected indexed assets, compares mtime only when a nonzero baseline exists, and still requires SafeFileOps in-copy source stability and SHA-256 verification. Partial-copy summaries now include the first failure reason. The UI test explicitly sets the second asset's mtime baseline to zero and includes the status-bar message in its failure diagnostic. Re-run required; no PASS is claimed yet.


## UI comparison geometry calibration

Run #186's 87.29% exact-pixel result compared the empty-library shell. Visual inspection showed the C++ bottom thumbnails dock started at y=570 while the 0.4.5 reference started at y=548. The comparator also used stale region rectangles and incorrectly included the right dock in the thumbnail region. Corrected the reference geometry to main bottom y=538, thumbnail top y=548, right properties width 136px, and separated the right dock from the thumbnail region. C++ UI snapshot mode now clears saved window state and applies the measured 220px thumbnail dock / 120px properties width after resizing to 1280x800. The next UI comparison must be reviewed visually; this does not yet constitute populated-state parity.


## Run #191 — test diagnostic macro correction

Run #191 reached the Release build but failed compiling the UI test because QTRY_VERIFY2_WITH_TIMEOUT was called with the wrong QtTest argument order for Qt 6.12. Replaced it with the already-used QTRY_VERIFY_WITH_TIMEOUT and a preceding qInfo status diagnostic. This was a test-source compile error, not a product-code or runtime failure. The next run must compile and execute the unknown-mtime batch-copy regression.


## Run #193 — актуальный кандидат прошёл полный CI

Run #193 завершился SUCCESS на коммите 04ae6aeb2056ad39b0d3a7268a1263a1a593bd86. QtTest 32/32, CTest 3/3, EXE smoke PASS, OCR rus/eng PASS, UI layout PASS, startup median 142.17 ms / P95 145.37 ms (20 процессов), каталог 100 000 записей: insert 6077 ms, query 91 ms. Пакетное копирование с mtime=0 и пакетное назначение категории двум изображениям прошли UI regression. EXE 7,018,496 bytes; SHA-256 2a8adfc69b54f8af45c0e2c68fd731887e37859cf8119503a68ad84ef5f018b8. Сравнение пустого UI состояния: exact RGB 87.2936%, MAE 11.779, global SSIM 0.919407.

Визуальная инспекция выявила, что dock-resize, вызванный до показа окна, не применился: screenshot hash остался идентичным run #186. Перенесено применение высоты thumbnail dock на 80ms после show() и добавлена запись фактической геометрии в CI log. Это изменение ожидает следующего UI screenshot CI. Полная populated-state parity пока не измерена.


## Run #194 — полный контрольный C++20 build, 12.12.2026

Коммит `b8230638dfd97de3146b08ca8373eddcc1daa769`, Windows Server 2022 / MSVC 14.44 / Qt 6.12.1:
- Core QtTest: 32 passed, 0 failed, 0 skipped.
- UI QtTest: 5 passed, 0 failed, 0 skipped.
- CTest: 3/3, включая 100 000 записей.
- EXE smoke, OCR rus/eng и UI screenshot capture: PASS.
- Запуск (20 свежих процессов): median 127.24 ms, P95 142.18 ms.
- Каталог: insert 5068 ms, keyset query 61 ms, начальная загрузка модели 500 строк.
- EXE: 7,019,008 bytes; SHA-256 `3263f3809a5652f0a82acdac7369c71dae7fea701cbe24bcee751b452437d29b`.
- Пустой UI screenshot: exact RGB 92.0402%, MAE 8.072843, SSIM 0.941674.

Артефакт run #194 сохранён в GitHub Actions: ID 16620750105 (срок хранения до 11.01.2027). Сборка остаётся UI_COMPARISON_ONLY, productionReleaseEligible=false. Пустое состояние не подтверждает populated-state parity.


## Run #195 — пакетное избранное/рейтинг: исправление compile failure

12.12.2026. Run #195 (`f70188359ebd99c023de1e99ee9982a0e6432a33`) завершился FAILED на этапе Build C++20 Release. Qt 6.12 / MSVC указал на два некорректных вызова `QString::arg(id, QString)` в `MainWindow.cpp`: смешанный тип аргументов не соответствует многопараметрической перегрузке Qt. Последующие сообщения о `SessionJournal::log` были каскадными ошибками разбора выражения.

В исправлении:
- заменены смешанные вызовы на цепочки `.arg(static_cast<qlonglong>(id)).arg(error)`;
- разрешена обработка действительного выделения без обязательного currentAssetId; текущая запись используется только как fallback при пустом выделении;
- журналирование чтения теперь содержит фактическую ошибку конкретного asset;
- UI-тест расширен проверкой сохранности пользовательского тега, цветовой метки и альбома второго изображения, а также fallback-режима для одного текущего изображения.

**Статус:** исправление подготовлено в следующем коммите; до завершения нового Windows CI результат не подтверждён. Run #195 остаётся неуспешным.


## P0-03 — безопасное перемещение с обновлением SQLite

Добавлен сценарий перемещения изображений, зарегистрированных в каталоге: подтверждение пользователя → проверенная копия без перезаписи → транзакционное обновление пути/имени/расширения/размера/mtime по существующему asset_id → проверка и удаление оригинала.

Идентификатор записи не меняется, поэтому рейтинги, избранное, теги, альбомы и OCR остаются связанными с тем же изображением. Обновление имени/пути автоматически проходит через FTS-триггеры SQLite.

Если обновление SQLite не удалось, исходник остаётся на месте, а созданная копия удаляется только после проверки SHA-256. Если же после обновления SQLite удалить исходник не удалось, каталог остаётся привязан к проверенной копии; обе копии сохраняются, если исходник ещё существует. Это исключает опасный откат каталога к файлу, который мог измениться или исчезнуть.

Добавлены тесты SafeFileOps, проверки транзакции SQLite/конфликта пути/FTS и UI-сценарий перемещения двух выделенных изображений. **Статус CI: ожидается новая сборка; функция пока не объявляется подтверждённой.**


### CI #198 — результат анализа регрессии перемещения

Компиляция и линковка Release прошли. UI-тест обнаружил не дефект операции копирования, а блокировку удаления: тестовый код сам оставлял исходные изображения открытыми через QFile. На Windows это корректно препятствует удалению файла. Исправлена тестовая фикстура — дескрипторы закрываются до перемещения.

Дополнительно исправлено обновление интерфейса: если SQLite уже переключена на проверенную копию, но удалить исходник не удалось, модель всё равно перечитывается из базы и не показывает старый путь. Следующая контрольная сборка должна подтвердить исправления.


## P0-04 — чтение EXIF/IPTC/XMP

Добавлен модуль чтения метаданных через встроенный Windows Imaging Component (WIC). Внешние DLL и сторонняя GPL-библиотека не добавлялись. Модуль рекурсивно обходит вложенные блоки WIC, сохраняет результат в существующее поле metadata_json SQLite и заполняет уже имеющееся дерево метаданных справа.

Новые файлы получают метаданные при индексировании. Для старых записей используется ленивое чтение; результат записывается в SQLite только при совпадении времени изменения файла с временем в индексе.

Защитные ограничения: глубина 8, максимум 4 096 тегов, 1 МиБ суммарного текста, 8 КиБ на значение, 64 КиБ на бинарное значение. Добавлены понятные подписи для распространённых тегов камеры, выдержки, диафрагмы, ISO, фокусного расстояния, IPTC и XMP; исходный путь тега WIC доступен в подсказке.

Добавлен JPEG-тестовый файл с EXIF, IPTC и XMP, тест сохранения метаданных с проверкой mtime и проверка отображения дерева в UI. **Редактирование метаданных пока не реализовано — текущий этап только читает и показывает данные. CI ожидается.**


## P0-05 — движок точных и визуальных хэшей

Добавлен потоковый SHA-256 и два 64-битных перцептивных хэша: pHash на основе низкочастотного двумерного DCT и dHash на основе сравнения соседних пикселей уменьшенного изображения 9×8.

Используются уже существующие поля SQLite sha256/phash/dhash. Добавлено пакетное сохранение хэшей с проверкой времени изменения файла. При повторном сканировании неизменённого файла кэш сохраняется; при изменении mtime все старые хэши очищаются.

Перцептивные хэши рассчитываются по ограниченному предпросмотру, а SHA-256 читается потоками по 1 МиБ. Полноразмерное изображение для pHash/dHash не декодируется.

Добавлены тесты точной копии, одинакового изображения в PNG/BMP, сохранения хэшей и автоматической инвалидации после изменения mtime. **Кнопка поиска в интерфейсе пока не подключена** — это следующий этап. CI ожидается.


## P0-05 — поиск дубликатов подключён к интерфейсу

Кнопка «Дубликаты и похожие» теперь запускает фоновый поиск по выбранному изображению. Точные копии определяются по SHA-256, визуально похожие — по взвешенному расстоянию pHash/dHash с порогом из существующего поля интерфейса. Каталог читается страницами по 500 записей; кэш хэшей сохраняется пакетами по 100.

Пользователь видит прогресс и может отменить операцию. Уже завершённые пакеты хэшей остаются в SQLite. Перед использованием кэша и после вычисления проверяется mtime. Результаты ограничены 500 точными и 500 визуальными совпадениями; двойной щелчок открывает файл.

Обычная загрузка миниатюр снова использует облегчённый keyset-запрос без дополнительных столбцов хэшей. Для поиска добавлен отдельный запрос с SHA-256/pHash/dHash. Добавлен UI-тест: одна точная копия и одна визуально идентичная пара PNG/BMP. CI ожидается.


## CI #203 — обнаруженные ошибки компиляции

Сборка #203 остановилась на компиляции MainWindow.cpp: отсутствовал полный тип QSpinBox и не была добавлена функция преобразования UTF-8 пути в std::filesystem::path. Исправлено: добавлен include QSpinBox и локальный адаптер pathFromUtf8 на базе существующего pathFromQString. Тесты #203 не запускались, поскольку Release-цель не собралась. Повторная проверка — CI #204.


## Контрольная точка CI #204

CI #204 завершился SUCCESS: Release build, 37/37 core и 6/6 UI-тестов. Сквозной UI-тест подтвердил один точный и один визуальный результат. Архив кандидата и EXE проверены по CRC/манифесту/SHA-256. Следующий пакет разделяет режимы «только SHA-256», «только визуальное сходство» и комбинированный поиск. Для него ожидается CI #205.


## Следующий функциональный этап — сравнение изображений

CI #205: SUCCESS, 37/37 core и 6/6 UI. Кандидат №205 собран и проверен по манифесту/SHA-256. Далее подключено сравнение двух выбранных изображений: рядом, наложение с регулировкой прозрачности, режим разницы пикселей и общий масштаб. Для этой функции добавлен сквозной UI-тест; Release Gate новой функции ожидает CI #206.


## Обновление 13.12.2026 — UI и интеграция P0-03

Активная линия разработки: `cpp20-migration-0.4.6`. Последняя полностью успешная контрольная сборка перед интеграцией SafeFileOps — CI #251.

- CI #251: 42 основных теста, 9 UI-тестов, CTest 3/3; фактический EXE smoke, OCR smoke, штатное/аварийное завершение и закрытие во время индексации — PASS.
- Проверка изменения размеров панелей мышью: PASS для главного разделителя, левой библиотеки, миниатюр и правых док-панелей.
- UI parity с Python 0.4.5: 92.4922% точных RGB-пикселей, MAE 5.984862, SSIM 0.962206. Снимки и карта различий включены в отдельный UI-comparison artifact.
- EXE: 7 306 240 байт; SHA-256 `dad6fc3b0f18af078da7f42415a432fc66a265d293385dd956f6ef75892dbc63`.
- Запуск: медиана 128.56 мс; наблюдаемый P95 652.43 мс (есть два выброса из 20 запусков). Каталог 100 000 записей: вставка 6 734 мс, keyset-запрос 83 мс.

P0-03 SafeFileOps прошёл отдельную полную Windows-проверку в CI #241 на кандидатной ветке: 45 core, 8 UI, 3/3 CTest и 10 обязательных проверок файловых операций. Реализация, тесты и Release Gate переносятся на активную линию `cpp20-migration-0.4.6`; интегрированный статус будет подтверждён только новым полным CI после переноса. Текущая сборка остаётся `UI_COMPARISON_ONLY`, не production-релиз.


## 13.12.2026 — устранение GIF file-lock regression

CI #253: CMake и MSVC Release build прошли, но QtTest завершился с 45 PASS / 1 FAIL / 0 SKIP. Ошибка: `animatedGifEncodesTransitions`, Windows error 32 при попытке открыть временный GIF через эксклюзивный SafeFileOps handle. SafeFileOps P0-03 не был повторно принят в этом запуске, поскольку общий тестовый шаг остановился раньше отдельного Release Gate.

Исправление кандидата: AnimatedGif пишет GIF в QBuffer с ограничением 256 МиБ и атомарно создаёт итоговый файл через SafeFileOps::writeNewAtomically. Тест дополнен проверкой неизменности существующего файла и отсутствия частичного результата при ошибке декодирования. Статус: IMPLEMENTED IN CANDIDATE / WINDOWS CI PENDING.


## 13.12.2026 — current candidate verification and next P0-04 slice

CI #254 on candidate `36d487db32c10606fde654753fd256e9e86f9394` completed successfully:
- MSVC x64 Release: PASS; core 46/46, UI 9/9, CTest 3/3.
- SafeFileOps P0-03 Release Gate: 10/10 PASS; no failed or skipped tests.
- GIF core transitions, no-overwrite and no-partial-output checks: PASS; UI animated GIF export: PASS.
- EXE/OCR smoke, normal/emergency shutdown and close-during-indexing: PASS.
- UI parity: 92.4922% exact RGB pixels, SSIM 0.962206.
- Startup: median 157.80 ms, observed p95 313.45 ms. Catalogue 100k: insert 6,101 ms, keyset query 101 ms.
- EXE SHA-256: `ce1eb704e4cf46ce7a99d9c619e445dcf073edca17edc8da87e59ca98ead229c`.
- Run: https://github.com/asnik2002/ImageExplorerProfessional-build/actions/runs/49082924069

P0-03 is verified on this candidate and ready for manual acceptance. The package remains UI_COMPARISON_ONLY and is not a production release.

Next candidate slice: P0-04 expands decoder regression coverage to every installed read/write codec, malformed payloads for every installed reader, content-vs-extension detection, SVG and GIF positive fixtures. WIC, RAW/HEIC/AVIF/JXL/PDF and process isolation remain separate open work.


## CI #255 — P0-04 decoder matrix slice

Windows CI #255 on `940f42d0359dd2477c676ee0d9b0fe830ddf08cf` completed successfully:
- Core QtTest 49/49, UI QtTest 9/9, CTest 3/3; no failed or skipped tests.
- 17 installed read/write Qt codecs round-tripped successfully.
- All 21 installed reader formats rejected malformed payloads in both probe and preview paths.
- PNG bytes with a .jpg extension were detected as PNG; SVG and GIF positive fixtures passed.
- SafeFileOps P0-03 gate: 10/10 PASS.
- EXE/OCR smoke, shutdown, close-during-indexing, startup and 100k catalogue checks: PASS.
- UI parity: 92.4922% exact pixels, SSIM 0.962206.
- EXE SHA-256: `ccc94e6116248cf9e7ccb95aa9e1c8b7143a83f076134ba9551c934ed184f778`.
- Package ZIP SHA-256: `6eab4383a2819db4ee361b17fdaff997ca1eff535d6c6154cdf119ba13d94a28`.
- Run: https://github.com/asnik2002/ImageExplorerProfessional-build/actions/runs/49083733911

The next candidate adds positive TGA and SVGZ fixtures; WIC/RAW/HEIC/AVIF/JPEG XL/PDF and decoder isolation remain open.
