# Third-party components and licensing status

Pinned vcpkg baseline: dc0f219e397cea305777b0f86782fbcdb7ac8850; triplet x64-windows-static-md.

## vcpkg runtime/link dependencies

- SQLite 3.55.0 — SQLite blessing / public domain.
- Tesseract 5.5.5 — Apache-2.0.
- Leptonica 1.87.0#1 — upstream two-condition BSD-style license.
- GIFLIB 6.1.3 — MIT.
- libjpeg-turbo 3.2.1#1 — BSD-3-Clause AND IJG.
- libpng 1.6.59#1 — libpng-2.0.
- TIFF 4.7.2 — libtiff license.
- zlib 1.4 — Zlib license.
- OpenJPEG 2.5.4 — BSD-2-Clause.
- libwebp 1.6.0#3 — BSD-3-Clause.

Tesseract optional curl/libarchive features are disabled in the manifest. Leptonica default image features remain enabled. The workflow copies available vcpkg copyright files into licenses/vcpkg and records missing notices in vcpkg-license-inventory.json.

## Qt and Microsoft runtime

- Qt 6.12.1 Core/Gui/Widgets/Concurrent/Test and deployed plugins: license mode is not recorded in the build provenance. Applicable LGPL/GPL/commercial terms and the matching Qt third-party notices must be verified and included.
- MSVC 2022 compiler runtime is deployed through windeployqt --compiler-runtime. The exact redistributable provenance and Microsoft redistribution evidence must be retained.
- dxcompiler.dll and dxil.dll are present in the package, but the current build record does not identify the exact source/version/license. Do not treat their redistribution as approved until this is resolved.
- Tesseract language data uses pinned tessdata_fast commit 87416418657359cb625c412a48b6e1d6d41c29bd; its Apache-2.0 license text is bundled as licenses/tessdata_fast_LICENSE.txt.

## Project license

The repository does not declare a project license. No license is implied by this inventory.

**Current result: BLOCKED for production distribution.** See DEPENDENCIES_AND_LICENSES.md, license-audit.json and the run-specific RELEASE_GATE.json. The candidate package may be used only for controlled internal evaluation.
