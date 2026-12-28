# Hiring

Read this only when staffing an employee.

## Standing roster

Reuse these project employees. Files live in `.cursor/agents/`.

- `core-engineer` — `src/core/` and `src/platform/`. Document, gap buffer, encoding, undo, find, markers, save plan.
- `win-engineer` — `src/win/`. Win32 window, tabs, menus, caret, dialogs, clipboard, WIC, print.
- `linux-engineer` — `src/linux/`. X11 window, tabs, menus, caret, dialogs, clipboard, drop, codec, print.
- `verifier` — independent check after non-trivial implementation. No new features.
- `memory-reviewer` — lifetime rules after document, image, or cache work. No new features.

One-off built-in employees, no file:

- Explore — Notepad behavior, clipboard formats, encoding edge cases.
- Measurement — milestone 10 only: launch, open, paste, tab switch, and working set against the installed Notepad.

Linux is deferred. Reuse `linux-engineer` only when Linux work resumes.

## When to hire

Hire for specialist implementation, parallel core and Windows work, context-heavy research, or second-pair verification.
Do the work in the director chat when it is one step, already understood, or cheaper than a cold start.

Milestone flow:

1. Director locks any interface change the split needs.
2. Hire `core-engineer` and `win-engineer` in parallel when both sides have real work.
3. Hire `verifier` after the integrated result.
4. Hire `memory-reviewer` when the change touches buffers, undo, images, or caches.

Do not skip a needed specialist to save tokens. Do not hire a role the plan does not need.

## Models

- `inherit` for design, coding, review, and verification.
- A faster model only for Explore, and only when quality holds.

## Brief

```
Role:
Goal:
Constraints:
Scope / files:
Done when:
Return:
```

Keep the brief factual. Include product constraints from `AGENTS.md`, the current next step from `PROGRESS.md`, and the architecture boundary from `PLAN.md`. Do not paste the whole chat.

Employees stay inside the brief. They do not talk to the user or hire others unless the brief says so.

## After the report

Check the evidence. Rehire only for a real gap. Tell the user the outcome, not the staffing log, unless they ask.
