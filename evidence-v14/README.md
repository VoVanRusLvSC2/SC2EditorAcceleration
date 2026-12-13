# Cutscenes first opening in 5.0.17.98745

First Cutscenes opening after Text took **16.45 s → 12.93 s** by median, saving 3.52 s (21.4%, 1.27×) across three matched pairs in the isolated Editor test.

|Run|Launch through Text, s|First reply, s|Through row check, s|
|---|---:|---:|---:|
|index14f|20.9111|12.6014|13.0837|
|plain14f|24.3689|16.0275|16.4482|
|plain14g|19.929|16.2913|16.7192|
|index14g|20.2304|12.4987|12.9266|
|index14h|20.3999|12.0981|12.1022|
|plain14h|20.3166|15.5401|15.5432|

[Session data](sessions.json) · [Validation](../evidence14.py) · [Harness](../live132.py)

Windows x64 preview for the verified SC2 Editor 5.0.17.98745. Use setup-v14.cmd once, then SC2 Editor Acceleration.exe for manual opening. Compare Cutscenes.cmd runs a separate, visible four-launch comparison on a map copy.

The real Editor opened Cutscenes through its menu on disposable DustlineJunction copies. Both arms used EditorToolkit offscreen Vulkan. The extension was connected after Text in the accelerated arm. This measures the combined catalog changes in a laboratory build. It does not establish a desktop speedup, a disk-cache-only gain or faster startup, rendering or editing. The editor still creates native handles and issues all four refreshes. The extension coalesces its own index work and defers presentation.

The local disk index contains resource names. Set SC2_V14_DISK=0 to disable persistence. Close the editor and use the original shortcut for rollback.

## Scope and reproducibility

Same fixture digest and SDK layout as [the exploratory runs](../evidence-live132/README.md). Run build-live132.cmd index. For each row in order, use live132.py with the run name followed by assets for index rows or plain for control rows. Use a fresh lab cache for the first index run, then retain it. Run evidence14.py with assertions enabled. OS caches remain intact. Other processes were not controlled. The first plain run overlapped build work during startup. The measured transition starts after Text.

The lab DLL uses a distinct enable variable to keep the SDK catalog disabled in both arms. Every run used a new process and verified the absence of a pre-existing Cutscenes frame. The interval ends on a visible enabled responding window with 65 controls and matching row counts, confirmed again after 160 ms. Confirmation time and subsequent selection are excluded. The tree contained 12,182 nodes and the list 10,142 rows. A previously collapsed folder expanded and the same leaf path digest was selected on every run. Only this one selection was exercised. The copied map matched its source after shutdown.

The first index run built once and reused three times. Both later runs used the saved order and reused the index four times. No host tree deletion notifications are suppressed. Handles are session-local. The hidden table, pending labels, child links and index were tested together. The timings do not separate their effects. Synthetic tests cover duplicate labels, rename, subtree deletion, shifted positions and malformed order. No live map edits were performed.
