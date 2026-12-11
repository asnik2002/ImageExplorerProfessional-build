# Статус миграции 0.4.5 → C++20 / 0.4.6

Обновляется по фактически проверенным commit и CI. Наличие исходного кода или тестового сценария само по себе не означает PASS.

## Базовая точка

- Функциональная база: 0.4.5, commit `84c558cd7c6d41088021aded8d95838e84a1e634`.
- Нативная ветка: `cpp20-migration-0.4.6`.
- PR: #2, Draft, target `professional-0.4.5-search-index`.
- Исходная реализация 0.4.5 остаётся нетронутой и должна сохраняться как fallback.

## Пакеты

| Пакет | Состояние | Что реально реализовано в ветке | Что остаётся до закрытия |
|---|---|---|---|
| P0-01 | Частично | C++20, CMake, Qt 6.8.3, pinned vcpkg baseline, Windows Server 2022 runner, compiler provenance и SHA-256 workflow | Успешная чистая сборка на последнем commit и повторяемость полного deployment |
| P0-02 | Частично / native foundation PASS | 20 QtTest: 20 passed, 0 failed; CTest 2/2; отдельный 100k catalogue benchmark PASS; legacy 0.4.5 CI PASS на том же commit | Полная parity-матрица функций 0.4.5 и acceptance на чистой Windows 11 |
| P0-03 | Частично | Проверяемое копирование, SHA-256, atomic no-replace commit, транзакционный batch upsert с rollback, конкурентный тест 8 writers | Fault injection, symlink/path traversal, source mutation and crash-recovery tests |
| P0-04 | Частично | Qt decoder, content probing, dimension/pixel guards, corrupt-file test, runtime format registry, PNG/JPEG/TIFF/WebP, deployed imageformats plugins | Все codec fixtures, multi-frame, full-read integrity и decoder isolation |
| P0-05 | Не закрыт | Release linker options и smoke-test pipeline | Сравнительные EXE/package size и cold-start benchmark |
| P0-06 | Частично / benchmark PASS | Keyset paging, background scan, SQLite batch indexing (256 rows/transaction), async preview, thumbnail grid (2 workers / 64 queued), shared 128 MiB RAM LRU cache; 100k CTest PASS (2.15 s) | RSS/memory budget, scan throughput and UI responsiveness gate on large real folders |
| P0-07 | Частично | Local-only base flow, RAM-only timestamped journal | Network audit, archive/path hardening, explicit diagnostic export |
| P1-01—P1-12 | Не начаты | Архитектурная дорожная карта | Полный перенос функций 0.4.5 и новые редакторские возможности |
| P2-01—P2-09 | Не начаты | Архитектурная дорожная карта | Локальный AI/OCR, видео, workflow, облачные адаптеры, SDK и comparative native benchmarks |

## Подтверждённые результаты CI — 2026-12-11

Один и тот же HEAD: `b477b6ffcc037df056b25b2201557f9cd3fe9245`.

- C++20 workflow #48850643706: SUCCESS; Windows Server 2022, MSVC 2022 x64, Qt 6.8.3, CMake configure/build, test, windeployqt deployment, EXE smoke test, SHA-256 и upload.
- Legacy 0.4.5 workflow #48850643624: SUCCESS; unit/migration/OCR/Qt tests, OCR search benchmark, single-file Windows EXE, Qt startup smoke test, SHA-256 и upload.
- Native QtTest: 20 passed, 0 failed, 0 skipped (874 ms).
- CTest: 2/2 passed; `iep_native_core` 0.96 s; `iep_catalog_100k` 2.15 s.
- 100k fixture: полный обход 100 000 записей через keyset pagination, начальная модель ограничена 500 строками.
- Native smoke marker: `ok|0.4.6|cpp20-native-qt|no-http-server`.
- Native EXE SHA-256: `60f6d8213639f0f5747182059552e82a1232f85e67efd33ed85dfbd18e63d10b`.
- Native ZIP SHA-256: `65794a6c42f0e2f465638f68f9480f74d391411d095f45bc4fdc7a009189f226`.
- Native EXE size: 1,601,536 bytes; uploaded deployment artifact: 90,777,159 bytes.
- Legacy 0.4.5 EXE SHA-256: `0d4bb3664fe373ca9eb029c3031a2304f675f1ed6f16546169acf2deeeae93f8`.
- Legacy 0.4.5 uploaded artifact: 181,175,623 bytes.
- C++20 artifact digest: `sha256:1b74ff1a8ea5ca5384a9d149ceb24cd35363c8ac262caf1e4c0f37b8d679b3f5`.
- Native diagnostics artifact: `IEP-0.4.6-native-test-diagnostics`.

CI PASS is limited to automated build/test/smoke contract. It does not prove feature parity or interactive acceptance on the user's Windows 11 desktop.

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
5. Начать функциональные вертикальные срезы parity: OCR, поиск, сравнение, альбомы и редактор.
