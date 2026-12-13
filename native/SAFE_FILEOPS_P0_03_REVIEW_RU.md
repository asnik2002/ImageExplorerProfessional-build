# P0-03 — SafeFileOps handle-based review

## Scope

Candidate branch: cpp20-migration-0.4.6-safeops  
Base: 6bfe4c6cde776c6ba57b7fd25db9e8189832e977  
Target: Windows x64 / MSVC 2022 / Qt 6.12.1 / C++20.

## Changes

1. Open every parent directory component with FILE_FLAG_OPEN_REPARSE_POINT; reject reparse points and hold directory handles without FILE_SHARE_DELETE for the duration of the operation.
2. Open source files with FILE_FLAG_OPEN_REPARSE_POINT, request stable file identity (FileIdInfo with legacy handle-information fallback), and omit write/delete sharing.
3. Stream copy from the locked source handle to a same-directory CREATE_NEW temporary file; hash source bytes while copying, flush, preserve last-write time, then re-read and compare source and temporary SHA-256.
4. Commit the temporary file with SetFileInformationByHandle(FileRenameInfo), using the held destination directory handle and ReplaceIfExists=FALSE. No path-based overwrite is permitted.
5. Delete through SetFileInformationByHandle(FileDispositionInfo) on the already verified source handle.
6. Add removeSourceAfterVerifiedCopy: it locks both paths, checks the copied source File ID, checks source and destination sizes/timestamps/SHA-256, and only then marks the source handle for deletion.
7. Add thread-local, test-only failure injection, compiled only when IEP_BUILD_TESTS=ON.

## Regression coverage added

- Attempt to open a locked source for write/delete while the copy operation is active.
- Inject failure after temporary-file creation, during a partial stream write, and immediately before destination commit.
- Inject failure before standalone source deletion and before move source deletion.
- Verify that no injected failure exposes a final destination or deletes the original.
- Tamper with destination bytes while preserving size and timestamp; move must refuse to delete source.
- Replace source with a same-content, same-size, same-timestamp file while retaining the old object; File ID mismatch must refuse deletion.
- Positive move test: verified destination remains and source is removed.

## Review notes / release blockers

- This is a candidate implementation, not a release certification. It must pass MSVC compilation and all CI tests before use on user data.
- Windows sharing locks prevent ordinary concurrent opens for write/delete and path replacement while handles are held. They do not claim protection against kernel-mode filesystem filters or hostile kernel code.
- A successful disposition request marks the file for deletion; actual disappearance occurs when the handle is closed and Windows completes deletion.
- On unsupported filesystems, inability to obtain stable identity or lock a parent component fails closed.
- Disk-full and real power-loss recovery still require dedicated runner/VM tests; current deterministic hooks cover operation boundaries and partial writes, not physical media failure.
- The existing album move workflow updates SQLite before source deletion. If the final handle-based move check fails, both files are preserved; manual reconciliation of the catalog may still be needed. This is explicitly not treated as a successful move.
- Do not merge the candidate branch or publish an installer until CI is green and the generated acceptance report has been inspected.


## Build-definition consistency

IEP_ENABLE_TEST_HOOKS is propagated PUBLIC from iep_core only when IEP_BUILD_TESTS=ON. This keeps the conditional SafeFileOps test declarations identical in the application, core library and test translation units, avoiding an ODR mismatch. Production configurations with tests disabled do not define the macro.


## Follow-up review after Windows CI #221

- Fixed the MSVC C2059/C2143/C2660 compilation failure at test_core.cpp:1844. Q_OS_WIN is a presence-only Qt preprocessor macro and must not be used as a C++ boolean expression; the stable File ID assertion now uses #ifdef _WIN32.
- Guarded deterministic fault-injection execution with both _WIN32 and IEP_ENABLE_TEST_HOOKS. The portable backend does not implement the Windows-only injected fault points and must skip this test rather than falsely fail on non-Windows.
- Reduced both SafeFileOps streaming/hash stack buffers from 1 MiB to 64 KiB. This avoids consuming the default Windows thread-stack reserve while retaining block-based streaming.
- Expanded temporary-file cleanup assertions to recognize both Windows prefix names and portable suffix names; added cleanup checks after failed copy/write attempts and confirmed the original destination bytes remain unchanged.
- Added an explicit QFileInfo include rather than relying on transitive Qt includes.

Status remains **IMPLEMENTED IN CANDIDATE / CI PENDING**. Run #221 only reached successful CMake configuration and failed while compiling test_core.cpp; it did not execute QtTest, CTest, package smoke tests, or acceptance generation. The corrections above are not considered verified until a fresh Windows run for the new HEAD completes every required step.


## Synchronization with the latest 0.4.6 feature base

The candidate is now based on the current migration branch head 3995aa7ae96bf570b928d30a132c3f97de300515. The merge preserves the intervening project-editing, undo/redo, TIFF page navigation, multi-page OCR and sheet-indexing changes, including their CMake entries, fixtures, and core/UI tests. SafeOps-specific tests and the handle-based MainWindow move call were reapplied to the latest versions of test_core.cpp and MainWindow.cpp rather than replacing those files wholesale.


## Explicit CI acceptance gate

The Windows workflow now has a dedicated Release Gate — SafeFileOps P0-03 step. It requires PASS lines for all ten file-operation regression tests, including source locking, deterministic fault injection, destination tampering, source replacement, and successful verified move. The acceptance report and build manifest record safeFileOpsP003=PASS, the required test names, and a separate SAFEFILEOPS_P0_03_GATE.json. A missing test, skipped test, or failure blocks packaging and artifact upload. This gate is a technical candidate gate only; the package remains UI_COMPARISON_ONLY and is not a production release.


## Indexed-hash precondition for album moves

Before updating SQLite or deleting the source, MainWindow now compares the SHA-256 produced by SafeFileOps with the SHA-256 already stored in the catalog when that cached hash exists. If they differ, the move is cancelled, the original is retained, and the just-created copy is removed only through verified cleanup; if cleanup cannot be verified, the copy is left for recovery. This catches a source file replaced with different bytes while keeping the same path, size, and timestamp since the last scan.


## Win32 rename correction after CI #227

CI #227 compiled the candidate but exposed ERROR_INVALID_PARAMETER (87) for every positive copy/write path at SetFileInformationByHandle(FileRenameInfo). The failure was isolated to the same-directory rename call. The temporary file is created in the destination directory, so the Win32 common form now uses RootDirectory=NULL and the fully qualified destination path. The destination parent directory chain remains held open without FILE_SHARE_DELETE, and the rename remains atomic with ReplaceIfExists=FALSE. The FILE_RENAME_INFO buffer now uses sizeof(FILE_RENAME_INFO) plus the UTF-16 path bytes and a trailing NUL; FileNameLength remains the path byte count excluding the terminator. This follows the documented Win32 structure contract. A fresh Windows CI run must confirm the fix.


## Complete Windows CI verification — run #241 (2026-12-13)

The handle-based implementation completed a full Windows x64 CI run on the candidate branch:

- MSVC 2022 / Qt 6.12.1 / C++20 compilation: PASS.
- Core tests: 45 passed, 0 failed.
- UI tests: 8 passed, 0 failed.
- CTest: 3/3 passed.
- SafeFileOps P0-03 required regression tests: 10/10 PASS.
- Actual EXE smoke test, OCR smoke test, normal exit, emergency exit and close-during-indexing checks: PASS.
- 100,000-record catalogue benchmark: PASS.

Run: https://github.com/asnik2002/ImageExplorerProfessional-build/actions/runs/49075263381

## Integration into the active migration line

The SafeFileOps implementation is now present in the active `cpp20-migration-0.4.6` branch. At base commit `c47a981da405846099dac3bf8bb039f586d1f9ca`, the contents of `native/src/core/SafeFileOps.cpp`, `native/include/iep/core/SafeFileOps.h`, and the album-move integration in `native/src/app/MainWindow.cpp` are byte-identical to the candidate version that passed CI #241. The active line also contains the P0-03 workflow gate and the ten required regression tests.

The candidate branch was synchronized by a two-parent merge with the current main-line head, preserving the 21 intervening UI/GIF/documentation commits. Its graph is now 11 commits ahead and 0 behind the active migration branch. CI #241 proves the P0-03 implementation on its candidate SHA; CI #253 confirms all ten SafeFileOps test cases still report PASS on the newer main line, but the overall core suite has one unrelated GIF file-lock failure. The separate P0-03 gate was consequently skipped in #253. The current candidate fixes the GIF failure and must pass a new full Windows run before the combined candidate can be handed over.


## Follow-up regression found on the integrated main line — CI #253

After SafeFileOps was integrated into the current migration branch, CI #253 exposed a separate animated-GIF regression: the encoder wrote to a QTemporaryFile, closed it, then immediately reopened that same path using SafeFileOps' exclusive Windows source handle. The Windows runner returned sharing violation 32. This is not a SafeFileOps test failure; it is a caller-side temporary-file lifetime/locking conflict.

The GIF encoder now writes to a bounded QBuffer (256 MiB maximum) and commits the completed payload with SafeFileOps::writeNewAtomically. Regression coverage verifies all four transitions, no-overwrite preservation of existing GIFs, and no partial output when a later source image cannot be decoded. The full Windows CI must rerun on the new merged candidate before acceptance.
