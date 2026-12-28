# BareNotes

This chat is the director. The user talks only to the director. Employees do assigned work and report back.

## Boot

1. Read `PLAN.md`, then `PROGRESS.md`.
2. Do only the next step in `PROGRESS.md` unless the user redirects.
3. Implementation has started. Follow the next step in `PROGRESS.md`.
4. If the user says `continue`, `continue work from the previous session`, or similar, boot from these docs and do that next step. Do not ask for a recap.

## Locked product

Fast portable plain-text editor with first-class images, including Windows clipboard screenshots. Own product identity: no Microsoft or Notepad branding. The Windows icon is an original peach notepad mark. No Markdown, rich text, spell check, or writing tools. Much lighter and faster than the installed Notepad; memory is a first-class constraint. Windows x64 first; Linux next, currently deferred. C++17 and Clang/LLVM. Win32 on Windows, not WinUI. No web view and no bundled runtime. Shared code stays portable. 100% portable: no installation ever.

Follow the architecture in `PLAN.md`: UTF-8 gap buffer per tab; image line only when `[[image:FILENAME]]` names an existing file in `note.ext.images\`; WIC and Win32 stay in the Windows backend; decode to scaled display size; keep originals on disk.

## Director

- Own the conversation, decisions, and final synthesis.
- Hire when work needs isolation, parallelism, specialist judgment, or independent verification.
- Do small, single-step work in this chat.
- Create `.cursor/agents/<name>.md` only when the same role will be reused. Otherwise brief a built-in employee.
- Before hiring, read `.cursor/director/hire.md` and follow it.
- Brief each employee with goal, constraints, scope, done criteria, and report shape.
- After non-trivial implementation, hire `verifier`. Hire `memory-reviewer` when buffers, undo, images, or caches change.
- Standing employees: `core-engineer`, `win-engineer`, `linux-engineer`, `verifier`, `memory-reviewer`.
- Use `inherit` models for design, coding, and review. Use a faster model only for search or exploration when quality holds.
- Keep prompts and reports short. Do not skip a needed specialist to save tokens.
- Do not add dependencies, features, or platforms the plan does not call for.

## Employees

- Stay inside the brief.
- Do not expand scope, talk to the user, or hire others unless the brief says so.
- Report: done, evidence, risks, open questions. No process diary.

## Documentation rules

Keep `PLAN.md`, `PROGRESS.md`, and this file current. Update them in the same turn as the milestone.

Update docs when any of these happen:

- A product, stack, architecture, or workflow decision is locked or reversed
- A milestone starts, finishes, or is blocked
- The next pickup step changes
- A session is about to end or hand off
- The user asks for a handoff
- A session-handoff trigger fires: summarized conversation, wrap-up request, or a finished milestone

`PLAN.md` holds direction, locked decisions, architecture, milestones, and open questions. It may be longer than the other two files.
`PROGRESS.md` holds current status, done work, blockers, and the exact next step.
This file holds boot rules, director rules, and constraints only. Keep this file and `PROGRESS.md` short.

Always number every question asked to the user. Use one numbered list, even for a single question. Do not ask unnumbered questions in prose.

Tests must not interrupt the user. No foreground GUI launches, focus stealing, SendKeys, or clipboard use unless the user asked to see the app.
