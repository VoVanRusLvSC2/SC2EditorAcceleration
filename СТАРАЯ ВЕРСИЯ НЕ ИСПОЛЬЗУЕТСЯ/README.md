# SC2 Editor Acceleration 0.17 Preview

[0.18 Preview · автономные измерения, IDA и ограничения](evidence-018/CPU_RU.md). [Продолжение исследования CPU, профили пяти окон, сборка и диагностика](evidence-018/CPU_NEXT_RU.md). [Запуск, карта и 25 действий в редакторе](evidence-018/STARTUP_RU.md). Ветка исследования, выпуск пока не подтверждён.

**GitHub releases**  [0.15](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.15) · [0.14](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.14) · [0.13.1](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.13.1) · [0.13](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.13) · [0.12](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.12) · [0.11](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.11) · [0.09](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.09) · [0.08](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.08)

Archive names, checksums and commands retain their original version labels. For example, release 0.15 uses the V15 package.

[Запуск и проверка](STABLE_RU.md) · [Карта, Cutscenes и Models](evidence-v17/CUTMAP_RU.md)

# SC2 Editor Acceleration 0.16 · experimental branch

[Инструкция](V16_RU.md) · [Setup](INSTALL_V16_EN.md) · [Сравнение с исходным редактором](evidence-v16/README.md)

**0.16 Jump** adds Ctrl + right-click on the Data name filter. On one map the first six matches for Marine took 0.570 s with the built-in filter and 0.081 s with the new dialog. Reaching the selected object's fields took 1.411 s and 1.199 s respectively. These are medians from [two isolated pairs](evidence-v16/jump.csv). Quick jump searches the current list and preserves the filter.

Before adding this dialog, after Text the first Triggers, UI and Data openings took 21.68 s combined without the extension and 21.79 s with 0.16 at normal process priority. Each variant won one of two pairs. Data took 12.5% longer by median. These isolated trials do not support upgrading from 0.15 for faster window opening. Keep this preview separate.

# SC2 Editor Acceleration 0.15

[Windows preview](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.15) · [Measurements](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/tree/v0.15/evidence-v15) · [Инструкция](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/blob/v0.15/V15_RU.md) · [Setup](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/blob/v0.15/INSTALL_V15_EN.md)

**First opening of Cutscenes after Text** took 18.40 s without the extension and 14.26 s with 0.15 by median across five paired trials. The difference between the two medians is 4.14 s (22.5%, 1.29×). The median of the five individual time savings was 3.04 s. 0.15 was faster in 4/5 pairs. These are isolated offscreen Editor tests with one fixture. Launch **Compare Cutscenes.cmd** to measure your map.

# SC2 Editor Acceleration 0.14

[Windows preview](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.14) · [Measurements](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/tree/v0.14/evidence-v14) · [Инструкция](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/blob/v0.14/V14_RU.md) · [Setup](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/blob/v0.14/INSTALL_V14_EN.md)

First Cutscenes opening after Text took **16.45 s → 12.93 s** by median, saving 3.52 s (21.4%, 1.27×) across three matched pairs in the isolated Editor test. Use **Compare Cutscenes.cmd** to test on your own map. The lab test used an offscreen Toolkit worker and verified one selected path. Results for other modules and normal desktop rendering are unconfirmed.

# SC2 Editor Acceleration 0.13.1

[Windows x64 preview](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.13.1) · [Инструкция](V13_RU.md) · [Setup](INSTALL_V13_EN.md) · [Measurements](evidence-v131/README.md)

Run **Compare All Windows.cmd** to compare first module openings after map load in two matched pairs. Only this explicit test opens the sequence. 0.13.1 batches eligible hidden trees earlier and supports groups of up to 24 rows. Some small trees regress. Results below and in the evidence directory concern isolated controls. Live Editor performance remains unverified.

# SC2 Editor Acceleration 0.13

[Windows x64 preview](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/releases/tag/v0.13) · [Install and compare](INSTALL_V13_EN.md) · [Инструкция на русском](V13_RU.md) · [Raw benchmarks](evidence-v13/README.md) · [0.12](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/tree/v0.12)

Launch **SC2 Editor Acceleration.exe** to use Galaxy Editor normally. Open maps and modules yourself. 0.13 adds parallel reads of installed index and runtime files, extends redraw batching to short nested Triggers and UI groups and handles more text operations in hidden asset lists.

Use **Compare Original vs V13.cmd** to time the original and accelerated Editor with the same map and initial module. Each run needs your confirmation. Results stay in V13 Reports.

**Preview limits** — Live startup, map loading and first use in the Editor remain unverified. In isolated Windows controls with 4,000 synthetic rows, the original tree took 2.13–3.82 times as long for two nested shapes and 10.10 times as long for a flat tree. The flat case performed similarly in 0.12. Other shapes can show no gain. Test on copies.

## Build and test

Use Windows x64, Visual Studio C++ tools, Python 3.13 x64 and Tk. Run setup-v13.cmd then build.cmd. See [measurements](evidence-v13/README.md) for reproduction. Run test-catalog.cmd and use the virtual environment to run python -m unittest test_v13 test_compare13 test_v12 test_catalog_launch. Package with package_v13.py supplying an empty output folder and a folder containing StormLib 9.40 Unicode x64 DLL and LICENSE.
