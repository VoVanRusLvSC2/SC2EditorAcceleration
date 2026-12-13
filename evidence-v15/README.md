# Cutscenes first opening in 5.0.17.98745

**First opening of Cutscenes after Text** took 18.40 s without the extension and 14.26 s with V15 by median across five paired trials. The difference between the two medians is 4.14 s (22.5%, 1.29×). The median of the five individual time savings was 3.04 s. V15 was faster in 4/5 pairs.

Two of these trials also included a V14 reference. The two comparisons using the released V14 DLL and the V15 DLL measured 14.91 s and 13.13 s respectively by median. These runs used the saved index.

|Run|Launch through Text, s|First reply, s|Through row check, s|
|---|---:|---:|---:|
|plain15e|22.5617|18.5211|19.0292|
|final15e|21.539|15.4093|15.987|
|final15f|21.8709|13.8263|14.2603|
|plain15f|21.9894|16.4359|16.8626|
|plain15g|23.1626|16.9291|17.3609|
|final15gc|21.2372|17.8351|18.3108|
|ref14x|22.8372|15.1871|15.6224|
|new15x|26.939|12.3855|12.8398|
|plain15x|21.8015|18.0243|18.4516|
|plain15y|20.5452|17.941|18.4028|
|new15y|22.718|12.9124|13.4293|
|ref14y|23.4439|13.7667|14.1893|

Positive values indicate shorter elapsed time with V15.

|Control|V15|Seconds saved|Time reduction|
|---|---|---:|---:|
|plain15e|final15e|+3.0422|+15.99%|
|plain15f|final15f|+2.6023|+15.43%|
|plain15g|final15gc|-0.9499|-5.47%|
|plain15x|new15x|+5.6118|+30.41%|
|plain15y|new15y|+4.9735|+27.03%|

[Session data](sessions.json) · [Validation](../evidence15.py) · [Harness](../live132.py) · [Win32 tests](../test_scene15.cpp)

Windows x64 preview for Editor 5.0.17.98745. Run setup-v15.cmd once, then SC2 Editor Acceleration.exe for manual opening. Compare Cutscenes.cmd offers a separate visible four-run comparison on a map copy.

Each of the five V15 trials created 30 native rows per pass for 12,182 logical tree items before expanding another folder. The Editor still requested four passes. V15 reused matching hierarchy edges across passes, created children on demand and preserved the full index during filtering. A Marine filter check matched the control's 161 labels and branch flags in traversal order. Clearing it restored 12,182 entries.

The timings cover real menu commands in separate isolated EditorToolkit processes with offscreen Vulkan, a single copied map and a DLL attached after Text. They exclude the subsequent selection test and do not measure startup performance, full rendering, other modules or desktop speed. Loading hidden rows shifts some work to expansion. Sorting or unusual updates can materialize the full tree. Resource names are stored locally unless SC2_V14_DISK=0. Set SC2_SCENE15=0 for V14 tree handling. Use the original shortcut for full rollback.

## Scope

All twelve timing runs use the same verified editor and DustlineJunction fixture as [the exploratory runs](../evidence-live132/README.md). Each started a new process and checked that Cutscenes was absent before the menu command. The primary endpoint is the first visible and enabled window that responds to a message with the same control and row counts at a second check 160 ms later. Verification time is excluded. We required 65 controls, a tree with 12,182 logical entries and a list with 10,142 rows. After timing, each run expanded an initially closed branch, checked the path digest and confirmed selection. The header of a frame cannot establish a rendered preview. The six-run series used original/V15, V15/original and original/V15. OS caches and unrelated background load were not controlled. The first V15 run had no usable saved index. The next four loaded it. The initial six sessions measured medians of 17.3609 s and 15.9870 s. After observing the slowdown in the third pair we added two blocks, V14 / V15 / plain and plain / V15 / V14, without dropping any of the original pairs. Individual timings varied and both sample sizes are small. This series tests the combined extension, without isolating the speedup from any one part.

The filter comparison used the final V15 trial of the first three pairs and an additional control (plain15c). A preliminary build's full traversal exceeded a 20 s diagnostic limit. The final traversal allowed 180 s independently of opening time. The comparison hashes labels and branch flags in depth-first order, checks selection and then counts the restored tree. It cannot verify every model's content. No live map edits, saves or undo operations were attempted. A prior control (plain15d, 25.7352 s) overlapped compilation, before the final test series. That run and preliminary candidate DLL results are outside both aggregates.

## Reproduction

Use an isolated checkout with the private SDK layout above. Run build-lab15.ps1 once to copy the SDK and rename just its catalog enable variable. This keeps SDK catalog acceleration disabled in both arms. Use the V15 binary release in the project directory and its ZIP in .work/dist15, with the V14 release extracted under .work/unpacked14. Use fresh run directories with no assets15final.dat. Set SC2_LAB_RELEASE=1 for all processes. Run live132.py with each run label followed by plain for plain labels and assets otherwise. Run plain15c with SC2_TEST_FILTER=1 and use that flag only for plain15c and final15gc. Set SC2_LAB_REFERENCE=14 only for ref14x and ref14y. Run evidence15.py to check the DLL against the packaged bytes and generate the session file.

## What was checked

* The first pass captured the topology. All 12,182 edges matched on each of three replays. Native creation and selection remained on the UI thread.
* The first trial built the index once. Three identical requests reused it. With an existing file all four reused it. Saved names and order are subject to validation.
* Large batches prepare paths and sort two partitions on background workers. The native Win32 owner keeps its item data. Sorting and unsupported inserts can fall back to a complete tree.
* Direct common-control tests exercise native-origin selection, expansion, duplicate paths, deletion notifications and stale logical IDs. The index tests cover changed subtrees, shifted indices and corrupt files. The live tests cover actual opening, expansion, selection and filtering.
