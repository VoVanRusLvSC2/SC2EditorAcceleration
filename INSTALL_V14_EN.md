# SC2 Editor Acceleration V14 preview

Unpack the verified archive into a new writable directory. Keep V13.1 separately. Install Python 3.13 x64 with Tk and the Windows py launcher. Run setup-v14.cmd once. If detection fails, set SC2_INSTALL to the StarCraft II directory containing Support64.

Close other editors and launch **SC2 Editor Acceleration.exe**. Use File → Open with a disposable copy and open Cutscenes normally. The regular launcher does not open modules in advance. The native extension requires the verified x64 Editor 5.0.17.98745. Check V14 Reports for asset-tree, asset-table and index events. A hook registration alone does not establish that the tree was accelerated.

**Compare Cutscenes.cmd** measures Text → Cutscenes. **Compare All Windows.cmd** measures a sequence, so those results have a different starting state. **Compare Original vs V14.cmd** measures startup with one module. Each comparison uses four separate processes in original, V14, V14, original order. Confirm each run, leave the editor in front without input until notified, then close without saving. The two window tests require a responsive active window and stable control and row counts. The 150 ms confirmation interval is excluded. They cannot establish final rendering or every tool's readiness. Reports stay in V14 Reports.

The index contains local resource names, parent positions and sort order. Set SC2_V14_DISK=0 to prevent disk use. After closing the editor you can remove %LOCALAPPDATA%\SC2EditorAcceleration\assets-98745-v14.dat. Set SC2_V14_ASSETS=0 for the previous registration path. For full rollback close the launched editor and use Blizzard's original shortcut. No files in the installation are replaced.

This preview targets first opening of Cutscenes. Native tree handles and the editor's own rebuild requests remain live. Only collapsed presentation and the hidden list are deferred. Editing a map, rendering, saving, undo and performance on other maps require separate validation.
