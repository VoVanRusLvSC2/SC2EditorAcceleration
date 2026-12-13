# SC2 Editor Acceleration V12

[Windows x64 preview](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v12) · [Install and roll back](INSTALL_V12_EN.md) · [Инструкция и результаты на русском](V12_RU.md) · [Benchmark data](evidence-v12/README.md)

Open a map directly in one of nine modules, including Cutscenes. V12 overlaps verification with the file dialog, reads a bounded part of the selected local archive in the background and postpones search indexing. New native paths target flat UI and Triggers trees and asset branch expansion.

**Preview limits.** Benchmarks cover launch preparation and Windows controls. End-to-end map loading and first actions in Galaxy Editor are unverified. Keep V11 and test on copies.

## Quick start

Install 64-bit Python 3.13 with Tk, unpack the release ZIP in a new directory and run setup-v12.cmd. Open **SC2 First Open.cmd** to pick the first module. For the shortest route, leave all extra boxes empty. Optional preparation opens the chosen modules visibly in sequence.

~~~powershell
& '.\SC2 Editor Acceleration.exe' --module Cutscenes 'D:\Maps\Example.SC2Map'
~~~

If StarCraft II is installed elsewhere, set SC2_INSTALL to the directory containing Support64. The binary ZIP includes two project DLLs and Unicode StormLib. GitHub source archives require a native build.

[Previous V11 release and evidence](README_V11.md) · [Toolkit source](https://github.com/VoVanRusLvSC2/SC2EditorToolkit) · [License](third_party/SC2EditorToolkit/LICENSE) · [Notices](third_party/SC2EditorToolkit/NOTICE).
