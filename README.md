# ImageExplorerProfessional Windows build

This repository builds the Image Explorer Professional desktop executable for Windows x64 using GitHub Actions.

The project source archive is stored as base64 text parts under `source-parts/`. The workflow reconstructs the source archive, verifies its SHA-256, runs tests, builds a one-file Windows executable with PyInstaller, performs a startup smoke test, and uploads the EXE and checksum as a workflow artifact.

The EXE is not considered a production release until it has also been validated on a clean Windows 11 machine.
