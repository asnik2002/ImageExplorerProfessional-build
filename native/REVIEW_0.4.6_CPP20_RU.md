# Code review before native candidate build — 0.4.6 C++20

## Review scope

- CMake/C++20 toolchain and dependency pinning.
- Qt 6 application entry point and background scanner.
- SQLite compatibility/migration.
- Decoder safety limits and runtime format discovery.
- File copy/write integrity and no-overwrite commit.
- Asynchronous preview lifetime and cache memory bounds.
- Unit tests and CI packaging.

## Findings and resolutions

1. **Build reproducibility.** C++ standard is explicitly C++20; CI uses Windows Server 2022 with Visual Studio 2022; Qt 6.8.3 is pinned; vcpkg baseline is fixed to dc0f219e397cea305777b0f86782fbcdb7ac8850; SQLite triplet is x64-windows-static-md. FTS5 is enabled to preserve the existing 0.4.5 OCR search index.
2. **Legacy data preservation.** The database migration is additive. Existing assets, settings, OCR result/region tables, annotations, FTS5 virtual tables and triggers are not dropped. A SQLite online backup is created before schema version changes. If the backup cannot be inspected or completed, migration is blocked.
3. **Unicode paths.** Windows filesystem paths are converted using UTF-16/UTF-8 APIs; database strings are stored as UTF-8. Regression tests include Cyrillic asset names.
4. **Scanner traversal.** Recursive traversal skips symbolic links and Windows reparse points. The selected root is also checked. Permission and per-file errors are counted rather than terminating the scan.
5. **Decoder limits.** The decoder checks readability and dimensions before preview allocation, validates requested preview bounds and verifies that the decoder did not return an oversized preview. The format list is queried from installed Qt image plugins. This is not yet full-file integrity verification for every codec; a broad fixture corpus and process isolation remain open.
6. **Original protection.** Copy operations use a same-directory temporary file, compare file size and SHA-256, and commit only after verification. Windows final commit uses MoveFileW, which fails instead of replacing an existing destination; destination checks use symlink_status so dangling links are not treated as absent. Atomic project writes use QSaveFile for the temporary content and the same no-replace final commit. Source files are never opened for writing.
7. **Database concurrency.** The UI and scanner use separate SQLite connections. Each connection uses FULLMUTEX, a busy timeout, WAL and foreign keys.
8. **Session journal.** The UI exposes a timestamped session journal backed by a bounded, thread-safe RAM buffer. No file-writing or persistence API exists; tests verify timestamps, capacity trimming, clear and no filesystem output.
9. **Preview cache and asynchronous decoding.** The LRU cache is byte-bounded (128 MiB), thread-safe and memory-only. Cache keys include normalized path, file size and last-write timestamp. Preview decoding runs through QtConcurrent; request IDs prevent stale results replacing a newer selection. Cache eviction, size cap and key invalidation have tests.
10. **Catalogue scale.** A dedicated 100,000-row fixture test seeds SQLite in a transaction, verifies the model only materializes its first 500 rows, and measures keyset pagination across the full dataset. The benchmark result must still be obtained on Windows CI before claiming the performance target.
11. **CI runtime.** Qt's bin directory is explicitly added to PATH before launching the test executable. The workflow emits per-test QtTest diagnostics. The native build is not accepted until tests, deployment and actual EXE smoke test pass.

## Native regression tests

- PNG probe and scaled preview.
- Runtime decoder registry contains PNG.
- Cache key changes after file content/size changes.
- Corrupt image rejection.
- Recursive scan including nested directories, JPEG alias and corrupt file.
- Scan cancellation.
- SQLite FTS5 availability.
- Fresh database create/upsert/read.
- Legacy schema migration without losing existing rows.
- Pre-migration backup creation.
- Keyset-paged asset model with multiple pages and stable id progression.
- Byte-bounded LRU preview cache eviction and oversized-entry rejection.
- 100,000-row catalogue fixture and keyset pagination benchmark.
- Verified copy leaves the original unchanged and rejects overwrite.
- Atomic creation of a new file and rejection of overwrite.
- Volatile session journal timestamp, capacity, clear and no-persistence behavior.

## Release gate

- Native C++20 compile succeeds on Windows x64.
- All CTest cases, including the 100k benchmark, pass.
- Legacy 0.4.5 Python/Qt regression workflow remains green.
- Actual deployed Qt EXE smoke test passes.
- EXE and deployment archive SHA-256 are recorded.
- No release is marked MASTER until functional parity tests and clean Windows 11 acceptance are complete.

## Known limitations — prevent a MASTER claim

- This is not yet a full feature port of 0.4.5. The current window scans, lists and previews images.
- OCR UI/engine, editing, compare, duplicates, albums, full-text search UI, batch jobs, voice, advanced settings and the complete help system are not yet ported.
- Header probing does not guarantee full-file integrity for every codec; P0-04 requires a broader decode corpus and decoder isolation.
- The UI model still retains fetched records; the 100k benchmark verifies page access, not a strict process RSS budget. A bounded thumbnail generation queue and memory-budget proof remain part of P0-06.
- Physical interactive acceptance on a Windows 11 workstation remains necessary after CI.
