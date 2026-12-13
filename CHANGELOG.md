# Changelog

## 0.4.6 C++20 candidate — 2026-12-13

Status: UI_COMPARISON_ONLY; not a production release.

### Verified on source commit 2c684cb6d1669c71db7710b93c2166d5c3b01f0a / Actions #259

- Windows x64 Release build with MSVC 2022, Qt 6.12.1 and pinned vcpkg baseline.
- Native QtTest 50/50, UI QtTest 9/9, CTest 3/3.
- SafeFileOps P0-03 gate 10/10.
- Actual EXE smoke, OCR smoke, normal/emergency shutdown and close-during-indexing.
- 100k catalogue benchmark: 100,000 rows, 100 pages, 4,508 ms insert, 81 ms query, 500 initial model rows.
- Startup benchmark: 20 fresh processes, median 129.05 ms, observed P95 235.81 ms.
- UI comparison against font-verified Python 0.4.5: 92.4922% exact pixels, MAE 5.98486, global SSIM 0.962206.
- Candidate artifact and internal SHA manifests verified.

### Governance work in this branch

- Added architecture, build, security, changelog and dependency/license documentation.
- Added source-tree manifest generation with SHA-256, Git blob SHA, archive manifest/sidecar checks and forbidden-file audit.
- Added vcpkg license-notice collection and machine-readable dependency inventory.
- Added a Release Gate requiring Windows 10/11 manual acceptance, UI parity, license compliance and explicit approval.
- Harmonized NATIVE_BUILD_MANIFEST.json, BUILD_MANIFEST.json, acceptance_latest.json and RELEASE_GATE.json.
- Added unit tests for source provenance, license-notice collection and Release Gate.

### Still open

- Full UI parity and manual Windows 10/11 acceptance.
- Qt license mode and Qt notices in the runtime package.
- Microsoft VC++ redistributable and DXC runtime provenance/redistribution evidence.
- Project license declaration.
- Remaining 0.4.5 feature parity, including domains not yet ported to C++20.
- Additional decoder coverage, fuzzing and process isolation.

No tag, release or MASTER is created by this branch.
