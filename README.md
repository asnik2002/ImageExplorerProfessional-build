# ImageExplorerProfessional Windows build

This repository contains the Windows x64 GitHub Actions build workflow for Image Explorer Professional 0.1.2.

## Start a build

1. Upload `IEP_0.1.2_WINDOWS_EXE_BUILDKIT.zip` to the repository root using **Add file → Upload files**.
2. Commit the uploaded archive to the `main` branch. This triggers `.github/workflows/build-windows.yml`.
3. Open the **Actions** tab, select the latest **Build Windows EXE** run, and wait for it to finish.
4. Download the artifact `ImageExplorerProfessional-0.1.2-Windows-x64`. It contains the EXE and SHA-256 evidence.

The workflow runs unit tests on Windows and builds a PyInstaller one-file executable. A successful CI build does not replace acceptance testing on a clean Windows 11 x64 computer; until that is done, the executable is a build candidate, not a fully verified production release.
