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
| P0-01 | Частично | C++20, CMake, Qt 6.8.3, pinned vcpkg baseline, Windows Server 2022 runner, build manifest и SHA-256 workflow | Успешная чистая сборка и повторяемость полного deployment |
| P0-02 | Частично | Нативные unit/integration tests, QtTest подробный вывод, отдельный 100k catalogue benchmark test | Полная матрица функционального parity 0.4.5 и acceptance JSON |
| P0-03 | Частично | Проверяемое копирование, SHA-256, atomic new-file write, Windows no-replace final move, отказ overwrite | Fault injection, rollback, symlink/path traversal и race tests |
| P0-04 | Частично | Qt decoder, content probing, dimension/pixel guards, corrupt-file test, runtime format registry, preview bound validation | Все codec fixtures, multi-frame, full-read integrity и decoder isolation |
| P0-05 | Не закрыт | Release linker options и smoke-test pipeline | Сравнительные EXE/package size и cold-start benchmark |
| P0-06 | Частично | Keyset paging, background scan, async preview, 128 MiB RAM LRU cache, 100k benchmark harness | CI benchmark result, RSS/memory budget, thumbnail queue и UI responsiveness gate |
| P0-07 | Частично | Local-only base flow, RAM-only timestamped journal | Network audit, archive/path hardening, explicit diagnostic export |
| P1-01—P1-12 | Не начаты | Архитектурная дорожная карта | Полный перенос функций 0.4.5 и новые редакторские возможности |
| P2-01—P2-09 | Не начаты | Архитектурная дорожная карта | Локальный AI/OCR, видео, workflow, облачные адаптеры, SDK и comparative native benchmarks |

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

1. Получить зелёный Windows C++20 CI на текущем коде и устранить все найденные ошибки.
2. Проверить benchmark 100k и профилировать RSS/UI latency на Windows.
3. Завершить fault-injection для P0-03.
4. Перенести из 0.4.5 поиск/OCR/альбомы/сравнение как отдельные вертикальные срезы, не создавая фиктивную feature parity.
