# BareNotes progress

## Status

Milestone 10 is done. Linux is deferred. Windows finish is done. Windows x64 portable release v1.0.5 is published.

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
- Window placement restore: `settings.txt` stores `x`, `y`, `width`, `height`, and `maximized`. The Windows backend restores that rect, clamps an off-screen title bar, and writes placement on idle, close, and shutdown. Release rebuilt. Live window restore was not launched.
- Visible-line layout: wrap and width measurement cover visible lines, one screen of margin, and the caret line. Offscreen lines keep cheap estimates. The idle full-document metrics pass is gone. Release rebuilt. Live wrap and scrollbar behavior was not launched.
- Cold launch until an empty document accepts typing, private desktop, 5 samples:
  - BareNotes median: 34.411 ms (59.850, 39.491, 32.950, 34.411, 33.248)
  - Notepad median: 144.728 ms (156.150, 124.805, 144.728, 145.908, 124.940)
  - BareNotes accepted `x` and marked the empty Untitled document dirty. Notepad `RichEditD2DPT` text became `x`. The user's existing Notepad was left alone.
- GitHub release `v1.0.0`: https://github.com/h2mCoreAi/BareNotes/releases/tag/v1.0.0 with portable asset `BareNotes-v1.0.0-windows-x64.exe`.
- Atomic image lines: click or double-click selects the whole image. Hit-testing, Left/Right, and typing do not edit `[[image:FILENAME]]` as ordinary text. Backspace and Delete remove the whole image line. Find still searches marker text. Release rebuilt. Live click and delete were not launched.
- GitHub release `v1.0.1`: https://github.com/h2mCoreAi/BareNotes/releases/tag/v1.0.1 with portable asset `BareNotes-v1.0.1-windows-x64.exe`.
- Portable auto-update locked: Help > Check for Updates, launch-time prompt, replace this portable exe, and restart. Declined launch versions stay in `BareNotes.state\update.txt`.
- In-tree Windows 1.0.2 implements that updater. About shows 1.0.2. Launch check runs after the window is usable. Discarded dirty tabs stay until replace succeeds or the helper starts. Release rebuilt. `BareNotesUpdateTest` passed with no windows and no network. Live GUI update, download, and restart were not launched.
- GitHub release `v1.0.2`: https://github.com/h2mCoreAi/BareNotes/releases/tag/v1.0.2 with portable asset `BareNotes-v1.0.2-windows-x64.exe`.
- Tab bar: + opens a new tab. Hovering a tab shows a small x that closes that tab through the dirty-tab prompt. File > New, Ctrl+N, File > Close Tab, and Ctrl+W still work. Release rebuilt. Live hover, +, and close clicks were not launched.
- Image resize: click an image, then drag a corner or edge handle. Aspect ratio stays locked. Original sidecar pixels stay. Display width persists as `[[image:FILENAME|WIDTH]]`. Undo restores the previous size in one step. Decode stays at the shown size. Release rebuilt. `BareNotesImageTest` passed. Live click-and-drag was not launched.
- GitHub release `v1.0.3`: https://github.com/h2mCoreAi/BareNotes/releases/tag/v1.0.3 with portable asset `BareNotes-v1.0.3-windows-x64.exe`.
- Image resize drag fix: handle drag was cancelled as soon as preview started, because cache drop and scrollbar `WM_SIZE` aborted the resize. Cache drop now only clears bitmaps. Preview no longer refreshes scrollbars. Handle hits use the painted image rect. Double-click on a handle can start a drag. Release rebuilt. `BareNotesImageTest` passed. The user launched the local Release build and confirmed handle drag works.
- Image enlarge cap: resize may scale past the original pixel width, up to the editor content width. Images never extend past the editor. Decode scales to the shown size. Release rebuilt. `BareNotesImageTest` passed. The user launched the local Release build and confirmed enlarge works.
- Tab close x: hovering a tab draws a red x so the close mark stays visible. The first custom-draw paint did not show a red x in the opened Release build. The hovered x is now drawn after the tab `WM_PAINT`. Release rebuilt. The user opened the local Release build and confirmed the hovered x is red.
- GitHub release `v1.0.4`: https://github.com/h2mCoreAi/BareNotes/releases/tag/v1.0.4 with portable asset `BareNotes-v1.0.4-windows-x64.exe`.
- Line numbers: View > Line Numbers toggles a left gutter. Default off. `settings.txt` stores `line_numbers`. Numbers are 1-based logical lines. Wrap shows a number on the first visual row only. Image lines get one number. Print is unchanged. Release rebuilt. The user launched the local Release build and confirmed line numbers work.
- GitHub release `v1.0.5`: https://github.com/h2mCoreAi/BareNotes/releases/tag/v1.0.5 with portable asset `BareNotes-v1.0.5-windows-x64.exe`.

## Next step

Linux stays deferred. Do not resume WSL, Virtual Machine Platform repair, or the Linux window unless the user asks.

Wait for the user before another version bump or GitHub release.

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
7. Linux is deferred. Wait for the user before any Linux or WSL work
8. Update these docs in the same turn as each locked decision or milestone change
