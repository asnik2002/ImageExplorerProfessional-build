# Image Explorer Professional — C++20 candidate 0.4.6

Репозиторий содержит несколько поколений Image Explorer Professional. Версии не считаются взаимозаменяемыми только по имени ZIP или дате.

## Линия исходников

| Назначение | Источник | Зафиксированный commit |
|---|---|---|
| Сохранённая legacy линия 0.1.2 | main | 8ab45f08d8ea85e48a2bcd3e5eebd23051b8561b |
| Функциональный и визуальный reference 0.4.5 | professional-0.4.5-search-index | ad479b05b87c9c12e8e8101f2072b7212906279f |
| C++20 candidate 0.4.6 | cpp20-migration-0.4.6-safeops | 2c684cb6d1669c71db7710b93c2166d5c3b01f0a |
| Governance candidate | cpp20-migration-0.4.6-safeops-governance | Отдельная ветка от точного SHA предыдущей строки |

main, reference 0.4.5 и исходная candidate branch не изменяются этим набором изменений. PR #6 остаётся Draft. Эта ветка предназначена для отдельного Draft PR в cpp20-migration-0.4.6-safeops.

## Текущий статус

**0.4.6 — UI_COMPARISON_ONLY. Не production release и не MASTER.**

Последняя подтверждённая Windows-сборка — Actions run #259 на commit 2c684cb6d1669c71db7710b93c2166d5c3b01f0a.

- Native QtTest: 50/50.
- UI QtTest: 9/9.
- SafeFileOps P0-03: 10/10.
- CTest: 3/3.
- Реальный Windows EXE smoke, OCR smoke, shutdown и close-during-indexing: PASS.
- Каталог 100 000 записей: PASS.
- UI comparison с Python 0.4.5: 92,4922% exact RGB pixels, MAE 5,98486, SSIM 0,962206. Это измеренное сравнение, а не подтверждение полной UI parity.
- Ручная приёмка Windows 10/11 не зарегистрирована.
- Лицензионная проверка полного runtime-пакета не закрыта.

См. native/REFERENCE_SOURCES.json, native/STATUS_0.4.6_CPP20_RU.md, native/KNOWN_LIMITATIONS_0.4.6_RU.md и run-specific RELEASE_GATE.json в CI artifact.

## Состав

- native/src/app — Qt Widgets UI, модели списка, главное окно и preview.
- native/src/core — SQLite catalog, scanner, decoder, OCR, GIF, metadata, similarity, cache и SafeFileOps.
- native/include/iep — публичные интерфейсы application/core.
- native/tests — C++ regression tests и test fixtures.
- native/tools — CI smoke, shutdown, source provenance, license notices и Release Gate.
- v04/ — сохранённые Python/PySide6 reference-исходники; это не runtime-база C++20.

## Документы

- ARCHITECTURE.md — архитектура и границы модулей.
- BUILD.md — воспроизводимая сборка Windows x64.
- SECURITY.md — модель угроз и безопасные файловые операции.
- CHANGELOG.md — изменения и ограничения candidate.
- DEPENDENCIES_AND_LICENSES.md — версии зависимостей и лицензионный статус.
- native/REFERENCE_SOURCES.json — архивы, исходные commits, размеры, SHA и состояние внутренних manifests.

## Политика

- Исторические MASTER/reference и исходные candidate archives не перезаписывать.
- Работать только в новой candidate branch; не force-push и не изменять main.
- Не добавлять пользовательские БД, фото, документы, логи, caches, секреты, сертификаты, build outputs и vendor binaries.
- Все tracked source files и исторические source archives должны попадать в CI-generated SHA-256 source manifest.
- Runtime package допускается только как внутренний candidate artifact.
- Tag, GitHub Release, MASTER и production publication запрещены до полного automated PASS, закрытия лицензий, ручной Windows 10/11 acceptance и принятия UI parity.
