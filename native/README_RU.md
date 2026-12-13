# Image Explorer Professional — нативный C++20 candidate 0.4.6

Это инженерный кандидат Windows x64 на C++20 / Qt 6.12.1. Он не заменяет Python/PySide6 0.4.5 до завершения функциональной и визуальной parity.

## Проверенная конфигурация

- Windows Server 2022 CI / MSVC 2022 x64.
- Qt 6.12.1.
- vcpkg baseline dc0f219e397cea305777b0f86782fbcdb7ac8850.
- Triplet x64-windows-static-md.
- SQLite 3.55.0 / Tesseract 5.5.5 / Leptonica 1.87.0 / GIFLIB 6.1.3.
- C++20, CMake, QtTest и CTest.

Не использовать старые инструкции, в которых указана Qt 6.8.3: они относятся к предыдущему поколению конфигурации.

## Архитектура и сборка

См. корневые документы ARCHITECTURE.md и BUILD.md. Кратко:

- UI: Qt Widgets, MainWindow, AssetListModel, PreviewCanvas.
- Core: SQLite catalog, scanner, decoder, metadata, OCR, SafeFileOps, preview cache, GIF, similarity и edit projects.
- Данные: AppLocalDataLocation, база iep.sqlite3; тесты используют отдельный IEP_DATA_DIR.
- Сканирование, OCR и preview не должны блокировать GUI thread.

## Проверенный CI baseline #259

На commit 2c684cb6d1669c71db7710b93c2166d5c3b01f0a:

- Native 50/50, UI 9/9, CTest 3/3.
- SafeFileOps P0-03: 10/10.
- EXE/OCR smoke, shutdown, close-during-indexing: PASS.
- 100k catalog: insert 4,508 ms, page query 81 ms.
- Startup: median 129.05 ms, observed P95 235.81 ms.
- UI: 92.4922% exact pixels, MAE 5.98486, SSIM 0.962206.

Результат: UI_COMPARISON_ONLY, не production release.

## Package provenance

Финальный candidate package должен содержать:

- NATIVE_BUILD_MANIFEST.json
- BUILD_MANIFEST.json
- acceptance_latest.json
- RELEASE_GATE.json
- source-provenance/SOURCE_MANIFEST.json
- source-provenance/SHA256SUMS.txt
- vcpkg-license-inventory.json
- SHA256SUMS.txt

Release Gate обязан оставаться заблокированным, пока не подтверждены Windows 10/11 manual acceptance, UI parity, лицензии всех runtime компонентов и явное approval.

## Ограничения

Не считать перенесёнными функции, для которых нет подтверждённых сценариев и тестов. Не тестировать единственную копию пользовательской БД. Не выполнять destructive file operations без подтверждения пользователя. Не публиковать tag/release/MASTER из candidate branch.
