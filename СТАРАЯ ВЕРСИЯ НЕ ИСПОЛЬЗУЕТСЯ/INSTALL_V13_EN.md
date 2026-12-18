# 0.13.1 first-window comparison

After setup, run **Compare All Windows.cmd** on a local map copy. Confirm each run individually. Leave the Editor in front without input until notified, then close without saving. The test visibly opens available modules in sequence using the Editor menu. Normal launcher behavior remains manual.

The first pair starts in Text (Original then V13.1). In the development build the second starts in Triggers (V13.1 then Original). Complete four launches to time Text separately. See V13 Reports/Windows-*.txt. Start includes launching with the map. Window times span command dispatch through first responsive active document with 150 ms follow-up confirmation excluded. Polling interval is 25 ms plus checks. The development build verifies stable control and row counts. Terrain and AI may omit the filename and require an existing confirmed document in this process. This cannot prove content readiness. Already visible windows and unavailable commands are skipped. The comparison excludes mismatched prior module sequences. Activity can interrupt the run. OS caches are retained.

SC2_V131_EARLY=0 restores V13 batching. Small trees can regress. [All control measurements](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/tree/v0.13.1/evidence-v131). Full live sessions remain unverified.

# SC2 Editor Acceleration 0.13 preview

Use a copy of your map and keep the previous version separately. V13 has no live Editor timing or shutdown validation yet. A previous V11 run stopped at an unidentified exit dialog.

1. Install 64-bit Python 3.13 with Tk and the Windows py launcher. Verify the release SHA-256, extract to a fresh writable folder and run setup-v13.cmd once.
2. If necessary set SC2_INSTALL to the installation directory containing Support64. The native extension requires the verified 5.0.17.98745 Editor executable.
3. Close other Editors. Run **SC2 Editor Acceleration.exe** with no arguments, use File → Open and choose modules normally. The extension stays with this process. No game files are replaced. Exit and use the original shortcut for rollback.

For direct map read-ahead and search, drop a map onto the executable or use **SC2 First Open.cmd**. Optional warm-up opens extra windows visibly. Normal File → Open has no map read-ahead.

## Compare with the original

Open **Compare Original vs V13.cmd**, choose an initial module and select a local map copy. Confirm each run individually. Leave the Editor in front until loaded and close without saving. The order is Original, V13, V13, Original. Repeat for each module under the same settings. The original process gets the same arguments with no extension or preloading. The accelerated run includes executable verification, installation and map preloading and native extension registration. Neither arm starts the search picker. A missing target reply or unconfirmed V13 registration invalidates that run.

See V13 Reports/Compare-*.txt for individual times and ratios of medians over completed pairs. Timing starts after selection and before launch preparation and ends on the first responsive foreground window matching the document name and module. Polling is approximate (90–300 ms intervals). This includes startup, excludes Python startup and does not measure a manual click or prove all controls are usable. The OS cache remains warm. Only recognized English and Russian captions work.

Ordinary sessions save local reports in V13 Reports. SC2_V13_REPORT=0 disables those reports. SC2_V13_PRELOAD=0 disables parallel installation reads. SC2_V12_MAP_READ=0 disables direct launcher map reads. SC2_V13_DENSE=0 restores flat-only batching. SC2_ACCEL_CATALOG=0 disables the native extension.

[Benchmarks and limitations](https://github.com/VoVanRusLvSC2/SC2EditorAcceleration/tree/v0.13/evidence-v13)
