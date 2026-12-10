# Image Explorer Professional 0.2.0 — Native Windows build

This branch converts IEP from the 0.1.2 browser-based local server into a native Windows desktop application using PySide6 / Qt Widgets.

## Upload the source archive

Upload `IEP_0.2.0_NATIVE_SOURCE.zip` to the root of this branch:

`https://github.com/asnik2002/ImageExplorerProfessional-build/upload/native-desktop-0.2.0`

Commit the upload. The `Build Native Windows EXE` workflow starts automatically.

Expected source archive SHA-256:

`c72267d3c842ba721d43945a1ccb2bd77f8d5012dd98e3f2b385a173c674442f`

## Get the EXE

After the workflow completes successfully, open the Actions tab, choose the latest `Build Native Windows EXE` run, and download artifact:

`ImageExplorerProfessional-0.2.0-Native-Windows-x64`

The artifact contains the one-file EXE and SHA-256 evidence.

## Architecture requirements

- PySide6 / Qt Widgets main window.
- No local HTTP server.
- No browser launch.
- No localhost URL or port.
- Data persisted under `%LOCALAPPDATA%\ImageExplorerProfessional`.

The CI build is a release candidate. Final acceptance still requires launching it on a clean Windows 11 x64 computer.
