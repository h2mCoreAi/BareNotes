# BareNotes progress

## Status

Milestone 6 is done. Milestone 7 has not started.

## Done

- Product, architecture, and director/employee workflow locked
- Toolchain: LLVM/Clang 23.1.7, Kitware CMake 4.5.2, Ninja 1.13.2
- User PATH includes `C:\Program Files\LLVM\bin`, `C:\Program Files\CMake\bin`, and official Ninja
- Clang Windows skeleton builds and launches `BareNotes.exe`
- Standing employees: `core-engineer`, `win-engineer`, `verifier`, `memory-reviewer`
- Milestone 6 headers locked: `GapBuffer`, `Document`, encoding, `App`, expanded `Platform`
- Untitled default locked for milestone 6: UTF-8, CRLF
- Fresh `core-engineer` and `win-engineer` hired in parallel for milestone 6. Do not resume the stopped prior hires.
- Milestone 6 core and Windows code landed. `gap_buffer.hpp` gained private storage because the locked header had none.
- Integrated Release rebuild succeeded: `build\windows-clang-release\bin\BareNotes.exe`
- Local git repo, README, MIT license, and public GitHub remote `h2mCoreAi/BareNotes`
- Milestone 6: real gap buffer, encoding, line endings, tabs, open, save, Win32 menus and tabs, paint from gap-buffer spans
- `gap_buffer.hpp` private storage locked; UTF-16 saves write a BOM
- Independent Release rebuild, launch, and open/save round-trips passed for UTF-8, UTF-8 BOM, UTF-16 LE/BE, ANSI, CRLF, LF, and CR
- Memory review: one gap buffer per tab; load/save/paint copies are temporaries

## Next step

Milestone 7 is the next product step: classic editing. Milestone 6 is verified, so that is appropriate. Do not start images, print, session restore, or Linux.

Build: `powershell -File tools\build-windows.ps1 -Config Release`

## Blockers

None.

## Resume checklist

1. Read `AGENTS.md`, `PLAN.md`, and this file
2. Read `.cursor/director/hire.md` before hiring
3. Confirm `clang-cl`, `cmake`, and `ninja` are on PATH
4. Start milestone 7 only after the director confirms it; do not start later milestones
5. Update these docs in the same turn as each locked decision or milestone change
