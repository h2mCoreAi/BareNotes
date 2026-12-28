# BareNotes progress

## Status

Milestone 10 is done. Linux is deferred. Windows finish is in progress. The peach Windows icon is in the Release build. Window placement restore is next.

## Done

- Product, architecture, and director/employee workflow locked
- Public GitHub repo `h2mCoreAi/BareNotes`, MIT license, independent BareNotes identity
- Milestones 6–10: classic editing, images, print, session restore, recent files, command-line open, drop, and the Notepad speed and memory checks
- Speed pass: session and settings writes stay off the open path
- Durable-file Notepad comparison:
  - Empty launch median: BareNotes 70.886 ms, Notepad 252.636 ms
  - Empty working set median: BareNotes 28151808 bytes, Notepad 135786496 bytes
  - Open `measure-open.txt` median: BareNotes 126.217 ms, Notepad 615.731 ms
  - Working set after open median: BareNotes 28069888 bytes, Notepad 137703424 bytes
  - Paste of a 1920x1080 screenshot: BareNotes median 6.502 ms, working set 37523456 bytes. Notepad refused the image in 3/3 samples
  - Tab switch median: BareNotes 8.540 ms across 4 tabs, Notepad 98.870 ms
  - Check 1 timed until the empty window title was ready, not a typed key
- On-disk check: saved notes stay plain text; image lines are `[[image:FILENAME]]`; sidecars use `note.ext.images\`
- Linux backend plan locked. Portable CMake and a Linux compile stub are in the tree, unbuilt
- Ubuntu 24.04 WSL install stopped. Virtual Machine Platform is still disabled. Firmware virtualization is on
- Linux deferred on 2026-12-27 evening. Leave WSL and Virtual Machine Platform for later
- Windows icon: original peach notepad mark, Crayola Peach `#FFCBA4`, files `src/win/barenotes.ico` and `src/win/barenotes-icon.png`. Not a Microsoft Notepad icon. Release rebuilt. User declined launching the app to inspect it
- Tests stay in the background: no foreground GUI, focus stealing, SendKeys, or clipboard use unless the user allows it
- Linux stub, portable CMake, Windows icon, and these docs are ready to commit with the Windows finish handoff

## Next step

Restore window placement from `BareNotes.state` settings. Then limit layout to visible lines. Then repeat the cold-launch check until an empty document accepts typing.

Windows build: `powershell -File tools\build-windows.ps1 -Config Release`

Icon rebuild: `powershell -File tools\make-icon.ps1`

## Blockers

None for Windows. Linux compile still needs Ubuntu WSL later. Virtual Machine Platform is still disabled on this machine.

## Resume checklist

1. A new session can start with `continue`
2. Read `AGENTS.md`, `PLAN.md`, and this file
3. Read `.cursor/director/hire.md` before hiring
4. Confirm `clang-cl`, `cmake`, and `ninja` are on PATH
5. Do not steal focus. Use the desktop clipboard only when the user allows it
6. Linux is deferred. Do not resume WSL or the Linux window unless asked
7. Restore window placement, then the other Windows finish items in `PLAN.md`
8. Update these docs in the same turn as each locked decision or milestone change
