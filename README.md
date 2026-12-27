# BareNotes

BareNotes is a fast, portable plain-text editor. Images are as important as text, including Windows clipboard screenshots.

There is no Markdown, rich text, spell check, or writing tools. Memory is a first-class constraint. BareNotes is an independent project and is not affiliated with Microsoft.

Windows x64 comes first; Linux later. The stack is C++17 and Clang/LLVM. The Windows UI is Win32, not WinUI. There is no web view and no bundled runtime. BareNotes is 100% portable: no installation ever.

## Build

```
powershell -File tools\build-windows.ps1 -Config Release
```

The Windows build needs `clang-cl`, `cmake`, `ninja`, and MSVC/Windows SDK libraries.

## Status

Milestones 1–9 are done: classic text editing, inline images, print, session restore, recent files, command-line open, and file drop. Speed work is in progress so BareNotes can beat the installed Notepad. Linux is later.

See `PLAN.md` for architecture.

## License

MIT. You may fork, copy, modify, and redistribute BareNotes. The official project is maintained at [h2mCoreAi/BareNotes](https://github.com/h2mCoreAi/BareNotes).
