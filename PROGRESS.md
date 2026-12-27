# BareNotes progress

## Status

Milestone 9 is done. Milestone 10 is in progress: BareNotes is not yet faster than the installed Notepad. Linux is deferred.

## Done

- Product, architecture, and director/employee workflow locked
- Public GitHub repo `h2mCoreAi/BareNotes`, MIT license, independent BareNotes identity
- Milestone 6: gap buffer, encoding, line endings, tabs, open, save
- Milestone 7: classic text editing
- Milestone 8: image markers, sidecars, scaled display, mixed clipboard, sidecar cleanup
- Milestone 9: print, page setup, session restore, recent files, command-line open, text-file drop, mixed drop
- Session restore keeps unsaved text. Discard reverts only that tab
- Speed pass: persist_session only marks dirty; restore_after_show runs after the window is shown; caret line/column are cached; UTF-8 LF open is bulk; open_path no longer flushes the session
- Headless Release remeasure after that pass: 2000-line decode median 0.056 ms; 8000-line / 600 KB decode median 0.245 ms; `open_path` medians 4.982 ms and 5.303 ms. Decode is no longer the open bottleneck. `open_path` still tracks a flushed `save_settings` write from `remember_recent`
- Tests stay in the background: no foreground GUI, focus stealing, SendKeys, or clipboard use while the user is on the machine
- Milestones 7–9 and the first speed pass are committed and pushed to `h2mCoreAi/BareNotes` on `main`
- Session handoff rule locked: wrap up on a summarized conversation, a wrap-up request, or a finished milestone. A new session can start with `continue`

## Next step

Continue milestone 10 speed work. Stop `remember_recent` from flushing settings on open. `drop_paths` and `new_tab` still flush the session immediately. Then finish the Notepad comparison. Tests stay in the background. Do not start Linux.

Build: `powershell -File tools\build-windows.ps1 -Config Release`

## Blockers

None.

## Resume checklist

1. A new session can start with `continue`
2. Read `AGENTS.md`, `PLAN.md`, and this file
3. Read `.cursor/director/hire.md` before hiring
4. Confirm `clang-cl`, `cmake`, and `ninja` are on PATH
5. Do not start milestone 10 GUI measurement while the user is on the machine
6. Do not start Linux
7. Update these docs in the same turn as each locked decision or milestone change
