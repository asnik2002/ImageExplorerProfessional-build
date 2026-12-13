# Security policy

## Scope

This policy applies to the C++20 Windows candidate and its CI/package workflow. The repository must contain source code, tests, build configuration and explicitly permitted test resources only.

## Data that must never be committed

- .env, API tokens, credentials, private keys, certificates and signing material.
- User SQLite databases, backups, thumbnails, photos, scans, documents or personal datasets.
- Logs, caches, __pycache__, .pyc, node_modules, temporary files and build outputs.
- EXE/DLL/OBJ/LIB/PDB or other vendor/build binaries unless their origin, license and redistribution rights are explicitly approved.
- Local acceptance evidence containing usernames, machine identifiers, personal paths or user data.

The root and native .gitignore files block common local outputs. The CI source-manifest audit independently rejects forbidden tracked paths and binary files; historical source ZIPs are inspected and reported rather than silently unpacked.

## Image and filesystem threat model

Treat every image file, metadata block, path and directory entry as untrusted input.

- Decoder limits must be applied before large allocations where possible.
- Reject invalid dimensions, overflow and malformed payloads.
- Do not follow reparse points as ordinary directories.
- Do not overwrite existing destination files.
- Use handle-based identity checks for source/destination operations.
- Commit new output atomically; discard temporary output on error/cancellation.
- Do not delete the source if identity changed during copy/move.
- Keep indexing and preview work outside the GUI thread.
- Bound thumbnail queue and in-memory cache.

## User data

The normal data directory is the Windows AppLocalDataLocation, typically %LOCALAPPDATA%\ImageExplorerProfessional. IEP_DATA_DIR is intended for isolated test runs. CI must use runner-temporary directories and must not access real user data.

Original image files are not modified by catalog indexing or preview generation. Database migrations require a timestamped backup and regression coverage.

## Network and OCR

The native smoke marker confirms that the application starts without a local HTTP server. OCR uses local Tesseract and local eng/rus traineddata. Do not add remote OCR, analytics, telemetry, cloud upload or network-dependent features without a separate threat model, explicit user consent and license/security review.

## Reporting

Report a suspected vulnerability privately through the repository's GitHub Security Advisories feature when available. Do not publish exploit details or private user data in public issues.

## Release restrictions

The 0.4.6 line remains UI_COMPARISON_ONLY. No production release until the Windows 10/11 manual acceptance, UI parity, source provenance, full dependency licensing and explicit approval all pass.
