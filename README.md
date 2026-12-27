# BareNotes

BareNotes is a classic text Notepad replacement. Images are as important as text, including Windows clipboard screenshots.

There is no Markdown, rich text, spell check, or writing tools. The app is much lighter and faster than Notepad. Memory is a first-class constraint.

Windows x64 comes first; Linux later. The stack is C++17 and Clang/LLVM. The Windows UI is Win32, not WinUI. There is no web view and no bundled runtime. BareNotes is 100% portable: no installation ever.

## Build

```
powershell -File tools\build-windows.ps1 -Config Release
```

The Windows build needs `clang-cl`, `cmake`, `ninja`, and MSVC/Windows SDK libraries.

## Status

Milestones 1–6 are done: document model, gap buffer, window, tabs, open, save, encoding, and line endings. Classic editing is next.

See `PLAN.md` for architecture.

## License

MIT. You may fork, copy, modify, and redistribute BareNotes. The official project is maintained at [h2mCoreAi/BareNotes](https://github.com/h2mCoreAi/BareNotes).
