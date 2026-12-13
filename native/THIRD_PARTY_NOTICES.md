# Third-party components and licensing notes

The native build currently depends on:

- Qt 6.8.3 (Core, Gui, Widgets, Concurrent, Test): Qt is distributed under LGPLv3/GPLv3 and commercial terms depending on modules and build configuration. The release package must include the applicable Qt license texts, notices, and LGPL compliance materials. Do not statically link Qt in a way that violates the selected license.
- SQLite 3 via the pinned vcpkg baseline: SQLite is public domain; retain upstream notices and record the exact version and source hash in the build manifest.
- GIFLIB via the pinned vcpkg baseline: animated GIF encoding. The Windows package includes the upstream notice in `licenses/giflib.txt`.
- Microsoft Visual C++ runtime: deployment follows Microsoft's redistribution terms.

Before adding LibRaw, Exiv2, OpenCV, FFmpeg, ONNX Runtime, PDF libraries or other decoders, record exact versions, license identifiers, required notices, patent considerations and whether the selected build configuration is redistributable.

This file is a dependency inventory starting point, not a substitute for legal review of a release package.
