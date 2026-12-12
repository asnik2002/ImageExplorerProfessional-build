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
