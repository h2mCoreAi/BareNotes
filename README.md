# BareNotes

BareNotes is a fast, portable plain-text editor. Images are as important as text, including Windows clipboard screenshots.

There is no Markdown, rich text, spell check, or writing tools. Memory is a first-class constraint. BareNotes is an independent project and is not affiliated with Microsoft.

Windows x64 comes first; Linux x86-64 is next. The stack is C++17 and Clang/LLVM. The Windows UI is Win32, not WinUI. The Linux UI is native X11. There is no web view and no bundled runtime. BareNotes is 100% portable: no installation ever.

## Build

```
powershell -File tools\build-windows.ps1 -Config Release
```

The Windows build needs `clang-cl`, `cmake`, `ninja`, and MSVC/Windows SDK libraries.

Linux:

```
bash tools/build-linux.sh Release
```

The Linux build needs `clang++`, `cmake`, and `ninja`.

## Status

Milestones 1–10 are done: classic text editing, inline images, print, session restore, recent files, command-line open, file drop, and the Notepad speed and memory checks. The Windows app uses an original peach notepad icon. Windows finish is done. The current Windows x64 portable release is [v1.0.5](https://github.com/h2mCoreAi/BareNotes/releases/tag/v1.0.5). Linux is deferred. The Linux window is not started.

See `PLAN.md` for architecture.

## License

MIT. You may fork, copy, modify, and redistribute BareNotes. The official project is maintained at [h2mCoreAi/BareNotes](https://github.com/h2mCoreAi/BareNotes).
