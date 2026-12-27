# BareNotes progress

## Status

Milestone 5 is done. Milestone 6 is in progress: core and Windows implementations are integrated; verifier and memory-reviewer are checking the result.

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
- Local git repo, README, and private GitHub remote (`h2mCoreAi/BareNotes-app`; name `BareNotes` was already taken)

## Next step

Wait for `verifier` and `memory-reviewer`. Then record the real milestone 6 result and the next step. Do not start milestone 7.

Build: `powershell -File tools\build-windows.ps1 -Config Release`

## Blockers

None.

## Resume checklist

1. Read `AGENTS.md`, `PLAN.md`, and this file
2. Read `.cursor/director/hire.md` before hiring
3. Confirm `clang-cl`, `cmake`, and `ninja` are on PATH
4. If verifier or memory-reviewer have not reported, wait for them; otherwise update this file with the milestone 6 result and next step
5. Update these docs in the same turn as each locked decision or milestone change
