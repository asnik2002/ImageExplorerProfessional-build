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
7. **Database concurrency and batch writes.** The UI and scanner use separate SQLite connections. Each connection uses FULLMUTEX, a busy timeout, WAL and foreign keys. New upsertAssets() writes batches of 256 records in a single BEGIN IMMEDIATE/COMMIT transaction; any bind/step failure rolls the entire batch back. A trigger-based regression test verifies no partial batch survives.
8. **Session journal.** The UI exposes a timestamped session journal backed by a bounded, thread-safe RAM buffer. No file-writing or persistence API exists; tests verify timestamps, capacity trimming, clear and no filesystem output.
9. **Preview cache and asynchronous decoding.** The LRU cache is byte-bounded (128 MiB), thread-safe and memory-only. Cache keys include normalized path, file size and last-write timestamp. Preview decoding runs through QtConcurrent; request IDs prevent stale results replacing a newer selection. Cache eviction, size cap and key invalidation have tests.
10. **Thumbnail grid.** The catalogue uses an icon grid and a dedicated QThreadPool capped at two workers; at most 64 thumbnail requests can be pending. Thumbnails share the byte-bounded LRU cache, are decoded off the GUI thread, and emit DecorationRole updates only after successful completion. An asynchronous thumbnail regression test is included.
11. **Catalogue scale.** A dedicated 100,000-row fixture test uses the same batch upsert API as the scanner, verifies the model only materializes its first 500 rows, and measures keyset pagination across the full dataset. Insert and query durations are reported separately.
12. **Atomic file race test.** Eight concurrent writers attempt to create the same destination; exactly one may succeed, and the final file must match one complete payload. The pre-migration backup test opens the backup read-only, runs SQLite integrity_check, and verifies a legacy row.
13. **CI runtime.** Qt's bin directory is explicitly added to PATH before launching the test executable. The workflow emits per-test QtTest diagnostics. The native build is not accepted until tests, deployment and actual EXE smoke test pass.

## Native regression tests

- PNG probe and scaled preview.
- Runtime image format registry: PNG, JPEG, TIFF and WebP; deployed Qt imageformats plugin checks.
- Runtime decoder registry contains PNG.
- Cache key changes after file content/size changes.
- Corrupt image rejection.
- Recursive scan including nested directories, JPEG alias and corrupt file.
- Scan cancellation.
- SQLite FTS5 availability.
- Fresh database create/upsert/read.
- Legacy schema migration without losing existing rows.
- Pre-migration backup creation, integrity_check and legacy-row preservation.
- Keyset-paged asset model with multiple pages and stable id progression.
- Asynchronous thumbnail loading into the QListView decoration role.
- Byte-bounded LRU preview cache eviction and oversized-entry rejection.
- 100,000-row catalogue fixture and keyset pagination benchmark.
- Verified copy leaves the original unchanged and rejects overwrite.
- Transactional batch upsert rolls back all rows when a trigger rejects one row.
- Atomic creation of a new file and rejection of overwrite.
- Eight concurrent atomic writers: one winner, no overwrite or partial payload.
- Volatile session journal timestamp, capacity, clear and no-persistence behavior.

## Verified Windows CI review — 2026-12-11

Reviewed against native source commit `b477b6ffcc037df056b25b2201557f9cd3fe9245` and the corresponding successful Windows CI run.

- MSVC 14.44.35207 / Visual Studio 2022 Enterprise / x64; Qt 6.8.3; pinned vcpkg baseline.
- Build, CTest, windeployqt, smoke test and artifact upload all passed.
- QtTest: 20 passed, 0 failed, 0 skipped, 874 ms.
- CTest: 2/2 passed; native core 0.96 s, 100k catalogue benchmark 2.15 s.
- Smoke marker: `ok|0.4.6|cpp20-native-qt|no-http-server`.
- EXE SHA-256: `60f6d8213639f0f5747182059552e82a1232f85e67efd33ed85dfbd18e63d10b`.
- Portable ZIP SHA-256: `65794a6c42f0e2f465638f68f9480f74d391411d095f45bc4fdc7a009189f226`.
- Legacy 0.4.5 CI on the same source commit: 77 tests passed, OCR benchmark, one-file EXE build and Qt startup smoke test passed.

This is an automated CI/code-path review, not a substitute for interactive Windows 11 acceptance or full 0.4.5 feature parity. The status-only documentation commit that records these results has not itself been rebuilt; application source is unchanged from the tested commit above.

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
- The UI model still retains fetched records; the 100k benchmark verifies page access, not a strict process RSS budget. The thumbnail queue is bounded, but memory/RSS and real-folder UI latency still require dedicated profiling.
- Physical interactive acceptance on a Windows 11 workstation remains necessary after CI.
