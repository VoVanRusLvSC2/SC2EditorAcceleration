# V13 control benchmarks

These measurements use Win32 controls with synthetic data. They exclude Galaxy Editor, maps, graphics and engine initialization. No desktop switch. In particular, stock means an unextended Windows tree, not the unmodified Editor. flat12 is the previous policy in the same fixture. Native session reports are off during timing.

Build with Visual Studio x64 C++ tools using bench_v13.cmd. From the project root run the following in the configured Python environment.

~~~powershell
.\.venv\Scripts\python.exe bench_v13_manual.py
.\.venv\Scripts\python.exe bench_v13.py
.\.venv\Scripts\python.exe bench_v13_assets.py
~~~

[manual13.json](manual13.json) contains all six orders of three configurations for the Triggers fixture with 4,000 rows. Each process runs the following shapes in table order. Time spans creation through first selection and confirmation in a dependent field. Each insertion has three interleaved checks. Ratios divide medians.

|Rows per root × depth|stock ms|flat12 ms|dense13 ms|stock / dense13|
|---|---:|---:|---:|---:|
|1×1|2192.48|216.98|217.00|10.10×|
|5×1|395.59|425.44|103.45|3.82×|
|10×2|245.17|250.90|114.89|2.13×|

The flat result already existed with flat12. V13 extends batching to short nested groups. Real tree shapes, labels and redraw ownership can prevent activation.

[dense13.json](dense13.json) contains eight alternating pairs per module, 2,500 rows. Keys 8 and 0 mean Triggers and UI. Arrays follow shape order below.

|Fixture|Shape|flat12 ms|dense13 ms|dense13 wins|
|---|---|---:|---:|---:|
|Triggers|10×2|207.53|119.95|8/8|
|Triggers|5×1|227.64|89.78|8/8|
|Triggers|25×1|106.88|108.24|3/8|
|UI|10×2|207.40|113.86|8/8|
|UI|5×1|254.20|81.61|8/8|
|UI|25×1|103.51|89.95|7/8|

Neither arm batches 25×1. Treat that difference as uncontrolled variation. Extra assertions cover localized captions, both Triggers IDs, mixed shapes, Unicode and redraw ownership.

[list13.json](list13.json) contains ten alternating pairs for 8,192 text-only asset rows. Values are fill and cumulative time through filtering and display in milliseconds. Retaining 169 rows took 260.18 → 20.27 ms (10 wins). Retaining all took 131.65 → 80.98 ms (9 wins). old13 disables the V13 hidden-list text path. Frequency of this message pattern in an Editor session is unknown.

For a separate live comparison see [installation](../INSTALL_V13_EN.md). No live comparison is included here.
