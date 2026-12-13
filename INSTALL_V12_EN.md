# SC2 Editor Acceleration V12 for Windows x64

Experimental build for the installed Galaxy Editor. Keep V11 in its own folder.
Use a map copy. Live Editor startup, normal shutdown and first actions in all nine modules
have not been validated in this build. A previous V11 run stopped at an unidentified exit dialog.

1. Install 64-bit Python 3.13 with Tk and the Windows Python launcher.
2. Verify the release ZIP with Get-FileHash and the published SHA-256. Extract to a new writable directory.
3. Run setup-v12.cmd there once. It creates a local virtual environment and installs the Python dependencies.
4. For a custom installation, set SC2_INSTALL to the directory containing Support64.
5. Open **SC2 First Open.cmd** and select a starting module. Leave optional boxes empty for direct startup.
   Extra modules open visibly in sequence. Input interrupts preparation. Module detection uses English names.

~~~powershell
& '.\SC2 Editor Acceleration.exe' --module Cutscenes 'D:\Maps\Example.SC2Map'
~~~

Supported names are Terrain, Triggers, Data, Text, Import, AI, UI, Cutscenes and "Overview Manager".
The regular launcher opens Terrain by default. Indexing starts on the first search.
Only a matching Editor executable can use the catalog extension. No installed game files are replaced.

Set SC2_V12_MAP_READ=0 to skip local read-ahead, SC2_V12_PIPELINE=0 to restore the previous regular
launch policy or SC2_V12_FLAT=0 to turn off flat-tree batching. Set SC2_ACCEL_CATALOG=0 to disable the
catalog DLL. To roll back, close the Editor and start the stock executable or use your separate V11 directory.

The Windows control benchmarks use synthetic data. They exclude actual map parsing, 3D rendering and
the Cutscenes timeline. See V12_RU.md for measured comparisons and limitations.
