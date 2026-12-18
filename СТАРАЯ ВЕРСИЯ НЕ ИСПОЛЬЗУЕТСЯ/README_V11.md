# SC2 Editor Acceleration 0.11

Windows x64 launcher and native extensions for the installed StarCraft II Galaxy Editor. Open a map directly in a module, search saved data, and navigate to matching elements. V11 reduces the work performed by the earlier catalog observer when the editor creates its windows.

**[Download the experimental V11 build](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.11)** · **[English installation and rollback guide](INSTALL_V11_EN.md)** · [Russian technical report](V11_REPORT_RU.md)

## Quick start

1. Install the StarCraft II Editor and 64-bit Python 3.13 with Tk and the Windows Python launcher.
2. Download `SC2-Editor-Acceleration-V11-x64.zip` from the V11 release, check the SHA-256 file and extract to a new folder. Keep your previous version.
3. In PowerShell, open the extracted folder and run the commands below. Pick a **copy** of your map. Without a module argument, the standard launcher defaults to Terrain.

```powershell
.\setup-v11.cmd
& '.\SC2 Editor Acceleration.exe' --module Text
```

If StarCraft II is installed elsewhere, set `$env:SC2_INSTALL` to the directory containing `Support64` in the same shell before launching. The binary ZIP includes two project DLLs and the Unicode StormLib dependency. GitHub's automatic source archives require [building from source](INSTALL_V11_EN.md#troubleshooting-and-rollback).

## What changed on one primary desktop

Observed time to first window response on DustlineJunction. Each column represents one run.

| Action | Stock | V10 | V11 |
|---|---:|---:|---:|
| Start in Text | 23.325 s | 19.912 s | 21.266 s |
| Open UI | 1.800 s* | 6.541 s | 1.517 s |
| Open Triggers | — | 1.845 s | 1.227 s |
| Open Data | — | 2.244 s | 2.015 s |

**The two partial attempts do not establish an overall speedup over stock.** The stock UI response (*) lacked a second confirmation. V11 passed all nine window response checks, but an unidentified dialog prevented verification of a normal exit. The supervisor stopped the run. Startup and the total time for five return switches increased compared with V10. Use copies for testing. If graphics reset or an unexpected dialog appears, stop testing and check the editor before continuing.

[Raw primary desktop observations](evidence-v11/primary) · [Window coverage and timings](V11_WINDOWS.csv) · [UI investigation](V11_UI_RU.md) · [Verification and build information](V11_REPORT_RU.md)

## По-русски

[Сборка V11](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.11) экспериментальная. Для установки распакуйте ZIP в новую папку и выполните команды выше. Проверяйте на копии карты. Для возврата к обычному редактору закройте V11 и запустите установленный Galaxy Editor напрямую.

[Отчёт V11](V11_REPORT_RU.md) · [Документация предыдущих версий](README_V10_RU.md) · [Исходники V10](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/tree/811ccf451a532da2b983cd36836b6946270d7008) · [V9](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.09)

Uses SC2 Native Toolkit by VoVanRusLvSC2. [Source](https://github.com/VoVanRusLvSC2/SC2EditorToolkit) · [License](third_party/SC2EditorToolkit/LICENSE) · [Notices](third_party/SC2EditorToolkit/NOTICE).
