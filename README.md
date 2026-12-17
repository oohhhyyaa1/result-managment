# Student Result Management System

A full-screen terminal application for managing student results, written in C++17
with [FTXUI](https://github.com/ArthurSonzogni/FTXUI). Developed by RAYYAN.

## Download

Get the archive for your system from the
[latest release](https://github.com/oohhhyyaa1/result-managment/releases/latest),
extract it and run `srms` in a terminal. On Windows, Windows Terminal looks best.

The builds are not code-signed, so Windows SmartScreen or macOS Gatekeeper may warn
on first launch.

## First login

Username `admin`, password `admin123`. Change it under **Accounts** straight away.

## Keys

| Key | Action |
| --- | --- |
| Arrows | Move |
| Enter | Select |
| Tab / Shift+Tab | Next or previous control |
| Esc | Back to the menu, or close a dialog |
| F2 | Change theme (the last one, Classic, suits basic terminals) |
| Ctrl+C | Quit |

## Features

- Add, edit, search, deactivate and delete students; roll numbers are automatic
- Result cards as text files, CSV export
- Toppers, group, grade and enrollment reports
- Backup and restore, activity log, multiple admin accounts

## Data

Files are kept in the current folder, or in the folder given with `--data-dir`.
`students.dat` holds the records and `system_config.dat` the salted password hashes.
Student data is not encrypted, so keep the folder private.

## Build from source

Needs CMake 3.20+, Git and a C++17 compiler. FTXUI is downloaded automatically.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Publishing a release

Update the version in `CMakeLists.txt` and `docs/release-notes.md`, then push a tag:

```sh
git tag v0.0.5
git push origin v0.0.5
```

GitHub Actions builds and tests all three platforms and publishes the release.
