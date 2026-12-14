# SC2 Editor Acceleration V16 preview

Unpack into a fresh writable folder and keep V15 separately. Install Python 3.13 x64 with Tk and the Windows py launcher. Run **setup-v16.cmd** once. If needed, set SC2_INSTALL to the StarCraft II folder containing Support64.

Close other Editor instances, start **SC2 Editor Acceleration.exe**, select a disposable copy of a map and open modules normally. The extension requires a matching SHA-256 for Blizzard Editor 5.0.17.98745 x64. No installation files are replaced. Close the launched instance and use the original shortcut for rollback.

V16 temporarily raises the UI thread priority by one step while handling supported menu commands. It reuses empty selection checks and row rectangles during Data refreshes. Native rows and first-column notifications remain in place. SC2_V16_COMMANDS=0 and SC2_V16_GRID=0 disable each change. Experimental initial tree reads and duplicate Data text checks are off by default following regressions in the first two pairs. To test them separately use SC2_V16_TREE=1 or SC2_V16_CELLS=1. SC2_ACCEL_CATALOG=0 disables the control extension. SC2_V14_DISK=0 disables the Cutscenes disk index containing local asset names.

**Compare Data.cmd** starts Text and Data and exercises Actors, Effects, Abilities, Units, Marine search, clearing, selection, XML View and Table View. Use an unfiltered Units tab, English menus and a map with nonempty categories and matching units. Some localized menus can interrupt the test. **Compare All Windows.cmd** measures the main module sequence. **Compare Cutscenes.cmd** measures Text to Cutscenes. **Compare Original vs V16.cmd** measures startup with one module and a map.

Confirm each of the four runs in original, V16, V16, original order. Keep the Editor in front without input until notified. Close without saving before continuing. Reports stay in **V16 Reports**. The first stable reply and sampled list contents do not prove final viewport readiness. No claim is made for edited XML, saving, FPS or performance on another map. Some tree workloads can regress.
