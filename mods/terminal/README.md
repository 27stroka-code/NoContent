# Terminal

Independent NoContent Lua mod for session files and C++ scenarios.
Enable Terminal in the session's mod list, then Q → ⋮ → Terminal.

Files live at `<userdata>/sessions/<session-id>/terminal/`. Closing a window,
unloading the mod or restarting a session does not remove saved files.
Ctrl+S saves; Refresh/F5 rereads disk; Esc leaves text focus so Q toggles Workspace.
New C++ also accepts .hpp and other text filenames.
Drag dividers to adjust the three panels. Right-click a file row for actions.
Drag any window edge or corner to resize. Double-click the title to maximize or
restore. Ctrl+Alt+M toggles Workspace animations.

With the Windows Scenario SDK installed, choose New C++ → Example and press Run.
The scenario keeps running after Q closes. Use Apply to replace it in the open
session and Stop to remove its demo objects. Diagnostics opens compiler and
runtime error messages. C++ scenarios use the NoContent v1 API in nc_scenario.h.
See `docs/TERMINAL.md` in the source project or `tools/TERMINAL.md` in the package.

New C++ → Music demo installs an editable C++ score and synthesizer in the
session. Press Run, close the Terminal window, then click the in-world graph
while Q Workspace is active. Click again to stop, and once more to restart.
