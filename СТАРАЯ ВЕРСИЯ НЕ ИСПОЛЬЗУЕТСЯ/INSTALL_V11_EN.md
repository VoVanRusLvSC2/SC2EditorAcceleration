# SC2 Editor Acceleration 0.11 for Windows x64

V11 starts your installed Galaxy Editor and limits the catalog extension's work to selected controls. It also improves navigation to an item by its full path. The most useful measurements for judging the build are the **first UI opening**, the other first openings and the sum of all four waits on the primary desktop. Results below are preliminary. This is an experimental release.

## Install from the ZIP

1. Install the StarCraft II Editor and 64-bit Python **3.13** with Tk and the Windows Python launcher. Verify with `py -3.13 -c "import tkinter, struct; print(struct.calcsize('P') * 8)"`. Expect 64.
2. Open the [V11 release](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.11). Download the Windows x64 ZIP and its SHA-256 file. GitHub's automatic source archives require a separate native build.
3. Check the ZIP with `Get-FileHash .\SC2-Editor-Acceleration-V11-x64.zip -Algorithm SHA256` in PowerShell. Extract it into a **new writable folder**. Keep V10 and your original maps in their existing locations.
4. Open PowerShell in the extracted folder containing `setup-v11.cmd`. Run `.\setup-v11.cmd` once. It creates a local Python 3.13 environment and uses pip to install Pillow, comtypes and pywin32. Internet access is required for installation.
5. For a non-default game installation, set `$env:SC2_INSTALL = 'D:\Games\StarCraft II'` in that shell before starting. Use the directory containing `Support64\SC2Editor_x64.exe`.

## Start with a map copy

Save any edits and close other editor instances. Use a copy for initial testing. To start in the Text module and choose a map in the file dialog, run the following command.

```powershell
& '.\SC2 Editor Acceleration.exe' --module Text
```

To select a module and a document directly, replace the example path with the path to your copy.

```powershell
& '.\SC2 Editor Acceleration.exe' --module UI 'D:\Maps\Example.SC2Map'
```

The normal launcher defaults to Terrain if you omit `--module`. Use **Text** explicitly to avoid starting in Terrain. Open UI, Triggers and Data from the editor's Modules menu. Check the first opening separately from switching back. Try selecting an element, expanding a branch and returning to the same selection. Do not save over your original map during a test.

- `SC2 Editor Acceleration.exe` starts the editor with the helper. The native control extension checks the executable path and SHA-256 against the supported 5.0.17 executable (Windows version resource 5.0.17.33209, build 98745 in the project notes). If the check fails, the editor can still start without that extension.
- `SC2 Editor Warm Start.exe` opts into additional module preparation. It increases work during startup. Leave it off when comparing first openings.
- `SC2EditorAccelerator.exe` opens the separate search panel. It is not the regular editor launcher.
- A temporary Above Normal priority boost is available. Pass `--no-boost-open` before `--module` to opt out. The package does not change game priority or GPU settings.

## Troubleshooting and rollback

Use one setting at a time in the same PowerShell window, then start a **new** editor process. Closing that shell clears these changes. An existing editor keeps the settings it started with.

| Setting | Effect |
|---|---|
| `$env:SC2_ACCEL_CATALOG = '0'` | Skip the editor control extension |
| `$env:SC2_V11_DISPATCH = '0'` | Use the previous message observer and previous navigation strategy inside V11 |
| `$env:SC2_V11_UI = '0'` or `$env:SC2_V11_TRIGGERS = '0'` | Skip the selected module in the new observer |
| `$env:SC2_V11_DATA = '0'` or `$env:SC2_V11_ASSETS = '0'` | Skip the corresponding table or asset control group |
| `$env:SC2_V11_NATIVE_PATH = '0'` | Disable the new path verification |
| `$env:SC2_V11_QUERY_WIDE = '0'` | Restore the previous navigation index limits |
| `$env:SC2_ACCEL_PREFETCH = '0'` | Disable the initial map read |

Batch redraw remains **off**. It made some mixed or complex trees slower. To return to the stock editor, close the accelerated instance and run your installed editor normally. To return to V10, use its separate installation and compatible Python environment. No files need to be copied into the game directory. Stop testing if graphics reset, a window hangs, or a map behaves unexpectedly.

For source builds, use the x64 Visual Studio C++ toolchain and Windows SDK, run `.\build.cmd`, supply a Unicode x64 StormLib at `bin\StormLib.dll` or via `SC2_STORMLIB`, and run the Python setup above. Keep personal dependency paths out of Git.

## What was measured on the primary desktop

The regular installed editor opened a fresh copy of DustlineJunction for each run. These figures are **individual observations** from this computer, in seconds from command to first successful window response. Each accelerated run starts with the same Python 3.13 entry point the launcher uses. This excludes the EXE bootstrap and file dialog. First response does not establish that every control is ready to edit.

| Action | Stock | V10 | V11 | V11 time saved vs V10 |
|---|---:|---:|---:|---:|
| Start with map in Text | 23.325 | 19.912 | 21.266 | −1.354 |
| First UI opening | 1.800* | 6.541 | 1.517 | 5.024 |
| First Triggers opening | — | 1.845 | 1.227 | 0.617 |
| First Data opening | — | 2.244 | 2.015 | 0.229 |
| Sum of first four waits | — | 30.542 | 26.024 | 4.517 |

**Limitations.** The stock observation stopped during UI and its first response (*) could not be confirmed. V10 completed normally. V11 confirmed all nine steps, then the supervisor detected an unidentified dialog on exit and ended the test job. That run was excluded from accepted comparisons. No driver event was detected during the attempt and map hashes were unchanged. The V11 numbers describe the completed steps only. The five return switches took 189 ms in total in V11 and 139 ms in V10. Background load, cache state and test order varied. This does not establish a general speedup over stock or a reliable percentage. Terrain and Cutscenes were not launched.

For more detail see the [primary desktop records](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/tree/v0.11/evidence-v11/primary) and the [technical report in Russian](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/blob/v0.11/V11_REPORT_RU.md).

## Optional components

The binary ZIP includes a Unicode x64 build of StormLib 9.40 with its license for reading saved archives. Optional asset workflows also use [SC2EditorMCP](https://github.com/VoVanRusLvSC2/SC2EditorMCP) and Node.js. Set `SC2_TOOLKIT` to that project's built root if needed. The separate compilation and preview tools may require [SC2EditorToolkit](https://github.com/VoVanRusLvSC2/SC2EditorToolkit). Set `SC2_NATIVE_TOOLKIT` to its binary directory. External toolkits, game files and maps are not included.
