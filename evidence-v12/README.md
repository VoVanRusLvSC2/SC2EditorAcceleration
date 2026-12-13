# V12 measurements

All times in milliseconds. One file contains one run with alternating arms.
The workloads exclude a live Editor. Do not combine these times into an Editor speedup.
Use the x64 Visual Studio C++ toolchain, Python 3.13 and the dependencies installed by setup-v12.cmd.

- tree12.json records ten pairs from bench_v12.cmd. Each key is row count × siblings per group.
  The array contains fill time, expansion time, native child or sibling visits, and the sum of the two times.
  The baseline disables the grouped branch list and parent hint. Verification reads back labels, images, parents and item data.
- flat12.json comes from bench_v12_flat.py after bench_v12.cmd. First eight pairs use UI and the next eight use Triggers.
  Each arm contains time to first verified use for the flat case followed by a nested control. Both use 2,000 rows.
  The harness verifies a selection, its dependent field, item bounds and final tree contents.
  Run test_v12_flat.py after the same build to exercise policy boundaries, mixed shapes and complex Unicode.
- launch12.json comes from bench_v12_launch.py with a 384,122-byte local map copy and the supported installed executable.
  Build with build.cmd first. Pass a path to the archive as the only argument. Eight pairs in each mode compare
  SC2_V12_PIPELINE off (0) and on (1). Each pair of values gives time after choice and total time from Python main.
  The chooser is simulated with a 650 ms wait. The direct case has no dialog. The test stops before process creation.

Run test-catalog.cmd for native checks and test_v11_launchers.py for the three versioned wrappers with stand-in scripts.
Make the release with package_v12.py followed by a fresh destination and the directory containing Unicode x64 StormLib.dll and LICENSE.
