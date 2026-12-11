# Code review before native candidate build — 0.4.6 C++20

## Review scope

- CMake/C++20 toolchain and dependency pinning.
- Qt 6 application entry point and background scanner.
- SQLite compatibility/migration.
- Decoder safety limits.
- File copy/write integrity.
- Unit tests and CI packaging.

## Findings and resolutions

1. **Build reproducibility.** C++ standard is explicitly C++20; CMake generator is Visual Studio 2022 x64; Qt 6.8.3 is pinned; vcpkg baseline is fixed to dc0f219e397cea305777b0f86782fbcdb7ac8850; SQLite triplet is x64-windows-static-md. FTS5 is enabled to preserve the existing 0.4.5 OCR search index.
2. **Legacy data preservation.** The database migration is additive. Existing assets, settings, OCR result/region tables, annotations, FTS5 virtual tables and triggers are not dropped. A SQLite online backup is created before schema version changes. If the backup cannot be inspected or completed, migration is blocked.
3. **Unicode paths.** Windows filesystem paths are converted using UTF-16/UTF-8 APIs; database strings are stored as UTF-8. Regression tests include Cyrillic asset names.
4. **Scanner traversal.** Recursive traversal skips symbolic links and Windows reparse points. The selected root is also checked. Permission and per-file errors are counted rather than terminating the scan.
5. **Decoder limits.** The initial decoder checks image readability and dimensions before preview allocation, with maximum dimension and pixel-count guards. Corrupt image tests verify that malformed content does not terminate the process.
6. **Original protection.** Copy operations use a same-directory temporary file, compare file size and SHA-256, and rename only after verification. Existing destinations are rejected. Atomic project writes use QSaveFile and a final no-overwrite rename. Source files are never opened for writing.
7. **Database concurrency.** The UI and scanner use separate SQLite connections. Each connection uses FULLMUTEX, a busy timeout, WAL and foreign keys.
8. **Session journal.** The UI exposes a timestamped session journal backed by a bounded, thread-safe RAM buffer. No file-writing or persistence API exists; tests verify timestamps, capacity trimming, clear and no filesystem output.
9. **Smoke test.** The native executable must initialize an isolated temporary data directory, create a Qt window, exit and produce the exact smoke marker. No HTTP server or localhost listener is present.

## Native regression tests

- PNG probe and scaled preview.
- Corrupt image rejection.
- Recursive scan including nested directories, JPEG alias and corrupt file.
- Scan cancellation.
- SQLite FTS5 availability.
- Fresh database create/upsert/read.
- Legacy schema migration without losing existing rows.
- Pre-migration backup creation.
- Verified copy leaves the original unchanged and rejects overwrite.
- Atomic creation of a new file and rejection of overwrite.
- Volatile session journal timestamp, capacity, clear and no-persistence behavior.
- Keyset-paged asset model with multiple pages and stable id progression.

## Release gate

- Native C++20 compile succeeds on Windows x64.
- All CTest cases pass.
- Legacy 0.4.5 Python/Qt regression workflow remains green on this branch.
- Actual deployed Qt EXE smoke test passes.
- EXE and deployment archive SHA-256 are recorded.
- No release is marked MASTER until functional parity tests and clean Windows 11 acceptance are complete.

## Known limitations — not release blockers for the foundation prototype, but prevent a MASTER claim

- This is not yet a full feature port of 0.4.5. The current window only scans, lists and previews images.
- OCR UI/engine, editing, compare, duplicates, albums, full-text search UI, batch jobs, voice, advanced settings and the complete help system are not yet ported.
- Header probing does not guarantee full-file integrity for every codec; P0-04 requires a broader decode corpus and decoder isolation.
- The UI now uses QListView/QAbstractListModel with SQLite keyset pagination by asset id; the full 100,000-file benchmark, bounded thumbnail cache and memory-budget proof remain part of P0-06.
- Physical interactive acceptance on a Windows 11 workstation remains necessary after CI.
