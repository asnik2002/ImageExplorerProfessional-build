# Dependency and license inventory

Audit scope: source branch cpp20-migration-0.4.6-safeops, C++20 candidate, Windows x64 runtime package. Versions below come from the pinned vcpkg baseline or the exact build manifest; this is an engineering inventory, not legal advice.

Pinned vcpkg baseline: dc0f219e397cea305777b0f86782fbcdb7ac8850. Triplet: x64-windows-static-md.

## vcpkg dependencies

| Component | Version | Declared license | Role | Package notice |
|---|---:|---|---|---|
| SQLite | 3.55.0 | SQLite blessing / public domain | Static catalog and FTS5 | Collected from vcpkg |
| Tesseract | 5.5.5 | Apache-2.0 | Local OCR engine | Collected from vcpkg |
| Leptonica | 1.87.0#1 | BSD-style two-condition license | OCR/image processing | Collected from vcpkg |
| GIFLIB | 6.1.3 | MIT | GIF encode/decode | Collected from vcpkg |
| libjpeg-turbo | 3.2.1#1 | BSD-3-Clause AND IJG | Leptonica codec | Collected from vcpkg |
| libpng | 1.6.59#1 | libpng-2.0 | Leptonica codec | Collected from vcpkg |
| TIFF | 4.7.2 | libtiff | Leptonica codec | Collected from vcpkg |
| zlib | 1.4 | Zlib | Compression | Collected from vcpkg |
| OpenJPEG | 2.5.4 | BSD-2-Clause | Leptonica codec | Collected from vcpkg |
| libwebp | 1.6.0#3 | BSD-3-Clause | Leptonica codec | Collected from vcpkg |

Tesseract is declared with default-features: false; its optional curl/libarchive features are not intentionally enabled. Leptonica's pinned default features include GIF, OpenJPEG and WebP support.

The workflow collects the actual vcpkg share/<package>/copyright files into the candidate package and writes vcpkg-license-inventory.json. Missing notices are recorded and block production eligibility.

## Other runtime components

| Component | Version / origin | License / terms | Current audit |
|---|---|---|---|
| Qt Core, Gui, Widgets, Concurrent, Test and deployed plugins | Qt 6.12.1 MSVC 2022 x64 | Qt open-source modules may be LGPL/GPL; commercial terms also exist | **BLOCKED** — license mode not recorded; Qt license/third-party notice bundle not verified in package |
| Microsoft Visual C++ runtime | MSVC 2022; deployed by windeployqt --compiler-runtime | Microsoft Visual Studio redistributable terms | **BLOCKED** — exact redistributable provenance and applicable redistribution evidence must be recorded |
| DXC runtime (dxcompiler.dll, dxil.dll) | Present in candidate package; exact source/version not recorded | Must be established from the actual binary source and its matching license/notices | **BLOCKED** |
| Tesseract eng/rus traineddata | Pinned tessdata_fast commit recorded in build manifest | Apache-2.0 | License text/attribution must be present in final package |
| Project source | Repository owner | No project LICENSE file is declared | **REVIEW REQUIRED** — do not infer an open-source license |

Qt licensing reference: https://doc.qt.io/qt-6/licensing.html  
Tesseract source/license: https://github.com/tesseract-ocr/tesseract  
Leptonica license: https://github.com/DanBloomberg/leptonica  
SQLite copyright: https://sqlite.org/copyright.html  
Microsoft redistribution guidance: https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution

## Git policy

No EXE, DLL, PDB, object file, import/static library, signing material or vendor runtime binary is permitted as a tracked source file. The CI source audit rejects these extensions and checks ZIP entries for binary payloads. Historical source archives are retained as references only; they are not unpacked into the active C++ source tree.

The final candidate package is not a production distribution while any item above remains BLOCKED or REVIEW REQUIRED. The RELEASE_GATE.json records the exact blockers for each run.
