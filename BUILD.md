# Сборка и проверка Windows x64

## Зафиксированная среда CI

- Windows Server 2022 runner.
- Visual Studio 2022 / MSVC x64.
- C++20.
- Qt 6.12.1, MSVC 2022 x64.
- CMake и Ninja из runner.
- vcpkg baseline: dc0f219e397cea305777b0f86782fbcdb7ac8850.
- Triplet: x64-windows-static-md.
- Python 3 для CI governance scripts.
- QtTest + CTest.

Точный compiler version, Qt, vcpkg baseline, commit, file hashes и результаты тестов записываются в build manifests.

## Локальная сборка

Используйте чистый clone candidate branch. Не собирайте поверх старого build directory.

PowerShell:

    $env:VCPKG_ROOT = "C:\tools\vcpkg"
    $env:QT_ROOT_DIR = "C:\Qt\6.12.1\msvc2022_64"
    $env:VCPKG_INSTALLED_DIR = "$PWD\build\native\vcpkg_installed"
    git checkout cpp20-migration-0.4.6-safeops-governance
    git status --short
    python -m unittest discover -s native/tests -p "test_*.py" -v
    python native/tools/source_manifest.py --check-only
    & "$env:VCPKG_ROOT\vcpkg.exe" install --triplet x64-windows-static-md --x-manifest-root=native --x-install-root="$env:VCPKG_INSTALLED_DIR"
    cmake -S native -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static-md -DVCPKG_INSTALLED_DIR="$env:VCPKG_INSTALLED_DIR" -DVCPKG_MANIFEST_INSTALL=OFF -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR" -DIEP_BUILD_TESTS=ON
    cmake --build build/native --config Release --parallel
    $env:PATH = "$env:QT_ROOT_DIR\bin;$env:PATH"
    ctest --test-dir build/native -C Release --output-on-failure --verbose

Если локальные пути отличаются, измените только переменные окружения. Не меняйте pinned baseline и dependency versions без отдельного review.

## Governance tests и provenance

    python -m unittest discover -s native/tests -p "test_*.py" -v
    python native/tools/source_manifest.py --check-only

После успешной сборки workflow генерирует:

- source-provenance/SOURCE_MANIFEST.json — все Git-tracked source/config/test/reference files, size, Git blob SHA и SHA-256.
- source-provenance/SHA256SUMS.txt — SHA-256 source tree и source manifest.
- licenses/vcpkg и vcpkg-license-inventory.json — notices установленных runtime dependencies.
- RELEASE_GATE.json — automated evidence, unresolved license items, Windows 10/11 manual acceptance, UI parity и production eligibility.
- NATIVE_BUILD_MANIFEST.json, BUILD_MANIFEST.json, acceptance_latest.json, SHA256SUMS.txt.

Внутренние manifests source ZIP проверяются, если они присутствуют. Для архивов без внутреннего manifest это явно записывается как warning; внешний sidecar SHA проверяется отдельно.

## CI / clean clone

GitHub Actions выполняет checkout в чистом runner, dependency install, CMake configure, Release build, QtTest, CTest, SafeFileOps gate, реальный EXE smoke, shutdown, close-during-indexing, startup benchmark, 100k catalogue benchmark, UI screenshot comparison, package и SHA-256 validation.

PASS одного workflow run относится только к точному HEAD SHA этого запуска. Не переносите статус PASS на более поздний commit.

## Release Gate

Кандидатный пакет может быть собран для внутренней проверки, даже если Release Gate показывает UI_COMPARISON_ONLY. Production eligibility требует одновременно:

- automated CI PASS;
- source manifest и package hashes PASS;
- все runtime dependency notices присутствуют;
- Qt / Microsoft runtime / DXC provenance и redistribution terms закрыты;
- ручная Windows 10 acceptance PASS;
- ручная Windows 11 acceptance PASS;
- UI parity review PASS;
- явное release approval.

Этот workflow не создаёт tags, GitHub Releases или MASTER. Production publication остаётся отдельным ручным действием после полного Gate.
