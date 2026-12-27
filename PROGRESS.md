# BareNotes progress

## Status

Milestone 10 is done. BareNotes beat the installed Notepad on launch, open, paste, tab switch, and working set. On-disk note and sidecar files match the plan. Linux is next.

## Done

- Product, architecture, and director/employee workflow locked
- Public GitHub repo `h2mCoreAi/BareNotes`, MIT license, independent BareNotes identity
- Milestones 6–9: document model, classic editing, images, print, session restore, recent files, command-line open, drop
- Speed pass: session and settings writes stay off the open path
- Earlier Notepad numbers that restored missing temp files are invalid
- Durable-file comparison, private desktop, Notepad session restored afterward, clipboard restored after paste:
  - Empty launch median: BareNotes 70.886 ms, Notepad 252.636 ms
  - Empty working set median: BareNotes 28151808 bytes, Notepad 135786496 bytes
  - Open `measure-open.txt` median: BareNotes 126.217 ms, Notepad 615.731 ms
  - Working set after open median: BareNotes 28069888 bytes, Notepad 137703424 bytes
  - Paste of a 1920x1080 screenshot: BareNotes median 6.502 ms, working set 37523456 bytes. Notepad refused the image in 3/3 samples; character count stayed 28
  - Tab switch median: BareNotes 8.540 ms across 4 tabs, Notepad 98.870 ms
  - Check 1 timed until the empty window title was ready, not a typed key
- On-disk check: saved notes stay plain text; image lines are `[[image:FILENAME]]`; sidecars use `note.ext.images\`; original image bytes stay; a marker with no sidecar file stays text
- Durable test files remain in `%TEMP%\bn-m10-keep`
- Tests stay in the background: no foreground GUI, focus stealing, SendKeys, or clipboard use unless the user allows it
- Session handoff rule locked: wrap up on a summarized conversation, a wrap-up request, or a finished milestone. A new session can start with `continue`

## Next step

Plan the Linux backend. Do not start Linux implementation until that plan is written.

Build: `powershell -File tools\build-windows.ps1 -Config Release`

## Blockers

None.

## Resume checklist

1. A new session can start with `continue`
2. Read `AGENTS.md`, `PLAN.md`, and this file
3. Read `.cursor/director/hire.md` before hiring
4. Confirm `clang-cl`, `cmake`, and `ninja` are on PATH
5. Do not steal focus. Use the desktop clipboard only when the user allows it
6. Do not start Linux implementation before the Linux plan
7. Update these docs in the same turn as each locked decision or milestone change
