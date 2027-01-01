# BareNotes plan

## Goal

Be a fast, portable plain-text editor with first-class images, including Windows clipboard screenshots. Cover the classic text-editor jobs people expect, and stay much lighter and faster than the Notepad installed on the same machine.

BareNotes is its own product. It is not Microsoft Notepad, not affiliated with Microsoft, and must not copy Microsoft branding, icons, code, or help text. Shared editing commands such as Open, Save, Find, and Word Wrap are ordinary editor functions.

Memory is a first-class constraint. Note files and image files stay simple on disk so a person or a coding agent can read them directly.

## Non-goals

- Windows 11 Markdown, spell check, writing tools, rich text, or any other note interpretation
- Interpreting image marker lines as Markdown
- A heavyweight GUI stack, web view, WinUI, Electron, or bundled runtime
- Windows-only architecture or Windows-exclusive libraries in shared code
- An installer, registry writes, or AppData as the home of notes
- Assembly
- Invented performance budgets
- Microsoft Notepad branding, icons, copied UI assets, or any claim that BareNotes is Notepad or a Microsoft product

## Classic editing target

BareNotes must do this classic text-editing set:

- Plain text editing
- New, open, save, and save as
- Tabs; each tab is its own document. The tab bar has a + that opens a new tab. Hovering a tab shows a small red x that closes that tab. File > New, Ctrl+N, File > Close Tab, and Ctrl+W still work.
- Cut, copy, and paste
- Undo and redo
- Find and replace
- Go to line
- Encoding: open and save ANSI, UTF-8, UTF-8 with BOM, UTF-16 LE, and UTF-16 BE; new notes default to UTF-8
- Line endings: detect and keep CRLF, LF, and CR; the user can change them
- Word wrap
- Line numbers, toggled from View > Line Numbers
- Status bar: line, column, encoding, line endings, and zoom
- Font and zoom
- Time/Date insert
- Print and page setup, including inline images
- Unsaved-change prompts
- Session restore and recent files
- Command-line open of a file path
- File associations the user can set; the app never installs them and never requires installation
- `.LOG` first-line timestamp on open
- Drag and drop of text files onto the window

## What changed in this architecture pass

Earlier locks that were too weak, and the replacement:

- `notes.images\` used only the file stem. `notes.txt` and `notes.md` would share one folder. Images now live in `notes.txt.images\`, named from the full note file name.
- A line `[[image:filename.ext]]` was always treated as an image. A typed or pasted line with that shape would vanish into a missing picture. A line is an image only when the sidecar file exists. Otherwise it is ordinary text.
- Unsaved images were kept as bytes in the session with no disk rule. Unsaved and in-edit image bytes now live in a writable session folder and are memory-mapped or read on demand. The document holds names, not pixel buffers.
- Clipboard-bitmap-to-PNG did not say who encodes. The Windows backend encodes with WIC. Shared code never calls WIC.
- Decode-at-window-width was unspecified. The backend produces a scaled display bitmap for the current content width. Full-resolution pixels are not kept after that.
- Save-beside-the-app conflicted with opening arbitrary Notepad files. Opened and saved files use the path the user chooses. Only app state, session, and still-unsaved notes default beside the executable.
- Architecture was a four-line sketch. This file now specifies document model, storage, clipboard, memory lifetime, file I/O, and the Windows boundary.

## Architecture

Static C++17 binary. Shared core has no HWND, no COM, no WIC, no Win32 clipboard formats. The Windows backend owns the window, message loop, clipboard, drag-drop, WIC, printing, and file dialogs. The Linux backend implements the same platform interface.

```
src/core/       document, undo, find, encoding conversion, markers, save plan
src/platform/   abstract window, input, clipboard, image codec, print, dialogs, paths
src/win/        Win32 + WIC + GDI/DirectWrite backend
src/linux/      X11 + Xft + system image libraries + CUPS backend
```

Build: Clang/LLVM, CMake, Ninja. One executable. No DLL payload.

### Platform interface

Core talks to the backend only through these jobs:

- Create the main window, tabs, menus, status bar, and caret
- Deliver key, mouse, menu, drop, and clipboard events as portable commands
- Read and write files and directories by UTF-8 path
- Report the executable directory and a writable session directory
- Open, read, and write the clipboard as typed payloads
- Decode an image file to a scaled BGRA bitmap for a given pixel width, or fail. That width is the shown display width, not always the content width
- Encode a clipboard bitmap to PNG bytes
- Print a laid-out page
- Show open, save, font, and page-setup dialogs

The backend may keep native handles. Core never stores them.

## Document model

Each tab owns one `Document`.

In memory the document is UTF-8 text plus metadata:

- Path, or empty if never saved
- Encoding and BOM flag used for the next save
- Line-ending style: CRLF, LF, or CR
- Dirty flag
- Caret and selection as UTF-8 byte offsets
- Undo and redo stacks
- Sidecar directory path, once known

The text buffer is a gap buffer. One buffer per tab. No second full copy of the file for display. `GapBuffer` keeps private storage in the header because the implementation owns one allocation per buffer.

A line is a maximal run of UTF-8 ending at the document line break, or at end of file.

A line is an image line only when all of these are true:

- The whole line is exactly `[[image:FILENAME]]` or `[[image:FILENAME|WIDTH]]`
- `FILENAME` is a single path segment: no slash, no backslash, no `..`
- If `|WIDTH` is present, `WIDTH` is a positive decimal integer. Display then clamps that width to 16 through the current editor content width. `WIDTH` may be larger than the image's natural pixel width
- The file `FILENAME` exists in that document's sidecar directory
- If the sidecar also has a file whose name is exactly the whole inner text, including a `|WIDTH` suffix, that exact file wins and the line has no stored width

Otherwise the line is ordinary text, even if it looks like a marker. The editor does not parse Markdown. It only recognizes those two whole-line forms.

Parse prefers an existing sidecar file named by the whole inner text. Only when that file is absent does the parser treat a trailing `|` plus digits as a stored display width.

Image lines occupy one logical line for caret, go-to-line, and the status bar. Layout gives that line the height of the scaled image, or of a placeholder.

In the editor, an image line is an atomic image, not editable marker text. Clicking or double-clicking the image selects the whole image line, including the line break when present. The caret does not land inside the image marker from mouse hit-testing. Left and Right, including Ctrl+Left and Ctrl+Right, move the caret across the image as one unit. A selection that only partly covers an image line expands to the whole image line. Typing or Enter with no selection while the caret is inside the marker, or at the marker end before the line break, inserts after the image line. A selected image is replaced as a unit. Backspace and Delete remove the whole image line when the caret is at its start, inside it, or immediately after it, or when the image line is selected. Find still searches the marker text; after a find, the editor selects the image line if the match lies on that line. Replace may still change marker text. The on-disk note stores `[[image:FILENAME]]`, or `[[image:FILENAME|WIDTH]]` after the user resizes that image.

A selected image shows eight resize handles: four corners and four edge midpoints. Dragging a handle changes the displayed size and keeps the original aspect ratio. The sidecar original stays unchanged. Resize is display-only. Minimum display width is 16 pixels, or the natural width when that is smaller. Maximum display width is the current editor content width. A resize may scale above the image's natural pixel width, up to that editor width. The shown width is the stored width, or the default fit when no width is stored, then clamped to the current content width. Images never extend past the editor, and image overflow never turns on horizontal scrolling. Zoom still scales text only. Image display size does not follow zoom.

A handle drag previews the new size immediately and writes one marker change on mouse-up, so undo restores the previous size in one step. Clicking the image body still selects it. Dragging from the image body still extends the selection.

Sidecar directory:

- Saved note `C:\work\notes.txt` uses `C:\work\notes.txt.images\`
- The folder name is the note file name plus `.images`
- Unsaved tab uses the session sidecar for that tab until first save

Image file names created by BareNotes are `img-0001.png`, `img-0002.jpg`, and so on. Dropped files keep their original extension. Names never contain path separators.

## Image storage

Accepting images is as important as text editing.

Intake:

- Paste or drop any picture type, including a Windows clipboard screenshot
- If original file bytes or PNG bytes exist, store those bytes unchanged
- If the clipboard holds only a bitmap, the backend encodes PNG; that PNG is the stored original
- Dropped image files are copied into the sidecar; original bytes and extension stay
- Unknown types are stored; if decode fails, the image line shows a placeholder with the file name

Display:

- Images draw inline. With no stored width, they use the current default: natural width, or the content width when the image is wider than the editor
- After a resize, they draw at the stored width, clamped to the current content width, with height following the original aspect ratio. That stored width may be larger than the natural pixel width
- Decode only to that shown display size. Do not keep a larger decoded buffer
- The sidecar file is the source of truth for pixels after the bytes have been written. Resize never rewrites those pixels

On-disk rules:

- A saved note is a text file at the user-chosen path
- Referenced images live only in that note's sidecar folder
- The note records an image as one plain-text line `[[image:FILENAME]]`, or `[[image:FILENAME|WIDTH]]` after a resize
- A coding agent reads the text file and the sidecar files directly
- Moving a note requires moving its sidecar folder with it

Unsaved tabs:

- Image bytes go to the session sidecar immediately
- First save creates `name.ext.images\` beside the chosen note path and moves the referenced files there
- Session copies of those files are then removed

## Clipboard

Windows formats the backend must read, in this order:

1. `CF_HDROP` when every dropped or pasted path is an image file
2. Registered `PNG`
3. `CF_DIBV5`
4. `CF_DIB`
5. `CF_BITMAP`
6. `CF_UNICODETEXT`
7. `CF_TEXT`

Paste:

- If an image payload wins, insert image lines at the caret and do not also paste a text fallback from the same clipboard
- Otherwise paste text
- Text paste uses the document encoding rules only after the text is in the UTF-8 buffer; clipboard text arrives as Unicode from the backend

Copy or cut from BareNotes:

- Always put Unicode text on the clipboard
- Image lines in the selection are copied as their `[[image:FILENAME]]` lines
- If the selection is exactly one image line, also put PNG and DIB so Paint and similar apps can paste the picture
- If the selection covers several images and the note is saved, also put `CF_HDROP` of those sidecar files

Drop:

- Text files open in tabs
- Image files insert into the current note
- A mixed drop opens the text files and inserts the images into the current note. Text-file drop and mixed drop land in milestone 9.

Linux maps its own clipboard and drop types onto the same image-or-text payloads.

## Memory lifetime

Rules that implementation must keep:

- One UTF-8 gap buffer per tab. No extra full-document copy for undo, layout, or save.
- Undo records are operations: inserted or deleted UTF-8 slices, caret, and image file identity. Undo does not store decoded pixels.
- After an image is written to the sidecar or session folder, the document keeps the file name, not the compressed bytes, unless a save or undo still needs those bytes. Pixel size may be read from the sidecar on demand.
- Decode only to the scaled display size for the current shown width.
- Keep scaled bitmaps only for image lines that intersect the visible client area, plus one screen of margin. Cache at most one scaled bitmap per visible path, at that image's current shown width.
- Hidden tabs drop every scaled bitmap. They keep the text buffer and metadata.
- Clipboard intake may hold a native bitmap only until PNG or original bytes are written; then release it.
- A 4K screenshot must not remain as a full-size decoded buffer after the scaled view exists.
- Session restore stores paths and unsaved text, not decoded images.
- Exit still prompts per dirty tab. Save writes the file. Discard reverts that tab only. Cancel aborts exit.
- After a completed exit, the session keeps any remaining unsaved text. Session is also written during editing so a crash can restore unsaved text.
- Window placement restore is not required to close milestone 9. It is a Windows finish item and stores the restored rect and maximized flag in `BareNotes.state` settings.

Working-set comparisons against Notepad happen in milestone 10. This plan states the lifetime rules, not numeric budgets.

## File I/O

Read:

- Detect BOM first: UTF-8 BOM, UTF-16 LE BOM, UTF-16 BE BOM
- Else if the bytes are valid UTF-8, treat as UTF-8
- Else treat as ANSI in the system code page on Windows
- Convert to UTF-8 in the gap buffer
- Detect line endings from the first line break; mixed files keep that first style on save unless the user changes it
- UTF-16 LE and UTF-16 BE saves write a BOM so a later open can detect the encoding
- If the first line is `.LOG`, append the classic date-time stamp and a line break, then mark dirty

Write:

- Convert UTF-8 back to the document encoding
- Write the chosen line endings
- Atomic save: write a temp file in the same directory, then replace the note file
- Write or refresh referenced sidecar files
- After a successful save, delete sidecar files that the saved text no longer references, unless an undo record still needs those bytes; those files stay until that undo record is gone
- If ANSI cannot represent a character, warn and do not silently replace it

Paths:

- Command line: each path argument opens in a tab
- Opened files keep their paths
- New notes stay untitled until save as
- App settings, recent files, session, and unsaved session files live in `BareNotes.state\` beside the executable when that directory is writable
- If the executable directory is not writable, that state folder falls back to the OS temp directory
- Notes themselves are never forced into AppData

`.LOG`, recent files, wrap, line numbers, font, zoom, and window placement are state-file settings, not registry keys.

## Editing, layout, and print

- Word wrap is display-only
- Line numbers are display-only. Default off. View > Line Numbers toggles them. Persist the choice in `settings.txt` as `line_numbers=0` or `1`. Numbers are 1-based logical lines and match the status bar and Go To. With wrap on, only the first visual row of a logical line shows the number. An image line gets one number. The gutter stays fixed while text scrolls horizontally. Print does not draw line numbers. Linux drawing of line numbers waits until the Linux backend resumes
- Font and zoom apply to the whole editor, not to ranges
- Find and replace search the UTF-8 buffer, including marker lines as text
- Layout walks visible lines only. Wrap and width measurement cover the visible lines, one screen of margin, and the caret line. Offscreen lines may keep cheap estimates for scrollbar range
- Print uses page setup margins; text wraps to the printable width; images use their stored display width when present, otherwise natural width, then clamp to the printable width and page height as they do now
- Unsaved close or exit prompts per dirty tab
- Undo or redo back to the last saved text, encoding, and line endings clears the dirty flag
- Layout walking the document for wrap and scrollbars was accepted in milestone 7. Windows finish now limits wrap and width measurement to visible lines plus one screen of margin and the caret line
- Session is not rewritten on every keystroke. Write it on idle, tab change, save, exit, and shutdown
- `persist_session()` only marks the session dirty. Windows idle, exit, and shutdown call `flush_session()`
- `open_path` marks the session dirty. `new_tab`, `drop_paths`, tab change, save, exit, and shutdown still flush immediately
- `remember_recent` updates the in-memory recent list and marks settings dirty. It does not write `settings.txt` on open
- Pending settings flush on the same idle, exit, and shutdown path as the session. Wrap, font, zoom, a missing recent-file cleanup, and exit may still write settings immediately
- Launch must show a usable window before restoring a large previous session

## Windows boundary

Allowed only in `src/win/`:

- Win32 window, menus, common controls, message loop
- Clipboard, OLE or WM_DROPFILES drag-drop
- WIC decode and PNG encode
- GDI or DirectWrite text drawing
- Common item dialogs
- Printing
- System code page conversion

Forbidden in `src/core/` and `src/platform/`:

- `windows.h`, COM, WIC, HWND, Win32 clipboard format constants
- X11, Xft, CUPS, and Linux clipboard atoms
- Any GUI toolkit

WIC is a Windows component, not a bundled runtime. Shared code stays portable so the Linux backend can supply its own codec later.

## Linux backend

Linux implements the same `Platform` interface as Windows. Core still never stores native handles, never includes Linux GUI headers, and never talks to X11, Xft, CUPS, or image libraries directly.

### Locked Linux stack

- Linux x86-64 first
- Clang/LLVM, CMake, and Ninja. Compiler is `clang++`, not `clang-cl`
- Native X11 window. The same binary runs on a Wayland desktop through XWayland
- Native Wayland is later and is not required to close milestone 11
- Drawing uses Xlib and Xft/fontconfig. Menus, tabs, caret, status bar, find, replace, and go-to-line stay in-process
- File, font, save-prompt, page-setup, and print dialogs stay in-process. No GTK, Qt, wxWidgets, Electron, or helper process
- One executable. Link the distro's system libraries. Do not bundle `.so` files or a runtime
- 100% portable: no installation, no package, no desktop-file write, no `~/.config` home for notes
- No extra third-party source drop

System libraries the Linux backend may use:

- `libX11`, `libXft`, `libfontconfig`, `libXrender`
- `libpng`, `libjpeg`
- `libcups`
- `iconv` from libc

### Linux paths and state

- Paths use `/`
- Core `join_path` already accepts `\` or `/`. A path with no separator must join with `/` on Linux
- Saved note `/work/notes.txt` uses `/work/notes.txt.images/`
- State folder is `BareNotes.state/` beside the executable when that directory is writable
- If the executable directory is not writable, state falls back to `$TMPDIR/BareNotes.state/`, or `/tmp/BareNotes.state/` when `TMPDIR` is empty
- Notes themselves are never forced into XDG config, XDG data, or a home directory
- Command-line path arguments open in tabs, same as Windows

### Linux defaults

- New notes stay UTF-8
- New Linux notes default to LF. Windows new notes stay CRLF
- Default font is the fontconfig `monospace` face at 11 pt. If settings name a missing family such as Consolas, fall back to `monospace`
- `ANSI` means the current locale encoding from `nl_langinfo(CODESET)`, converted with `iconv`
- If the locale encoding is UTF-8, `ANSI` save and open still use that locale path only when the file is not valid UTF-8; UTF-8 files stay UTF-8
- If ANSI cannot represent a character, warn and do not silently replace it

### Linux clipboard and drop

Map Linux selections onto the same `ClipboardPayload` kinds. Paste order:

1. `text/uri-list` when every path is an image file
2. `image/png`
3. `image/bmp`, `image/x-bmp`, or `image/x-MS-bmp`
4. `image/jpeg`
5. `UTF8_STRING`, `text/plain;charset=utf-8`, or `STRING`

Rules:

- If an image payload wins, insert image lines and do not also paste a text fallback from the same clipboard
- A clipboard bitmap or JPEG is encoded to PNG in the Linux backend before core stores it. Shared code never keeps the full decoded screenshot after that PNG exists
- `CLIPBOARD` is the copy and paste selection. `PRIMARY` middle-click paste is not required to close milestone 11
- Copy always puts UTF-8 text on the clipboard. Image marker lines stay `[[image:FILENAME]]` or `[[image:FILENAME|WIDTH]]`
- If the selection is exactly one image line, also put `image/png`
- If the selection covers several images and the note is saved, also put `text/uri-list` of those sidecar files
- Drop uses XDND `text/uri-list`. Text files open in tabs. Image files insert into the current note. A mixed drop does both

### Linux images, print, and session

- Decode sidecar files to a scaled BGRA bitmap for the current content width. Keep originals on disk
- PNG and JPEG decode through the system libraries. BMP may decode in the backend. Other types stay stored; a failed decode shows the placeholder with the file name
- Print and page setup use CUPS. Text wraps to the printable width. Images scale to that width. Page setup stores margins in process memory for the session, matching Windows
- Session restore, recent files, idle session flush, launch-before-large-restore, and dirty-tab prompts follow the same core rules as Windows
- The app never installs file associations. A user may point a desktop file at the portable binary

### Linux work split

- `src/core/` and `src/platform/`: portable defaults and CMake only. No X11 types
- `src/linux/`: window, input, clipboard, drop, codec, print, dialogs, paths, and locale encoding
- Windows behavior and the Windows build stay intact
- Standing employee `linux-engineer` owns `src/linux/`
- Linux compile, run, and measurement need a Linux x86-64 machine or a WSL distro. Ubuntu 24.04 is the chosen WSL distro for this Windows machine
- Linux implementation is deferred. Finish the Windows version first. Do not resume WSL, Virtual Machine Platform repair, or the Linux window unless the user asks

### Milestone 11 steps

1. Write this Linux plan — done
2. Portable CMake: Windows still builds; Linux target compiles core plus `src/linux/` — deferred
3. Linux window, file I/O, dialogs, open, save, encoding, and line endings
4. Classic editing parity with the Windows command set
5. Image intake, sidecar storage, scaled display, clipboard, and drop
6. Print, session restore, recent files, and command-line open
7. Speed, memory, and on-disk checks against a simple native text editor on that Linux machine

Linux speed checks use the same seven comparisons as Windows, against a simple native text editor on that machine. Record the raw numbers. Do not invent budgets.

## Windows finish

Milestones 1–10 closed the Windows editor, images, print, session restore, and the Notepad checks. Linux is deferred. Windows finish is done:

1. Restore window placement from `BareNotes.state` settings. Wrap, font, and zoom already persist. Placement is a state-file setting, not a registry key — done
2. Limit wrap and scrollbar layout to visible lines. Milestone 7 accepted a full-document walk — done
3. Repeat the cold-launch check until an empty document accepts typing. Milestone 10 timed until the empty window title was ready — done

The Windows icon is done: `src/win/barenotes.ico`, original peach notepad mark, Crayola Peach `#FFCBA4`. Do not copy the Microsoft Notepad icon. The user declined a GUI launch to inspect it.

The first Windows x64 portable release is `v1.0.0` on GitHub. The asset is the portable executable. There is no installer.

Image lines stay atomic in the editor: click selects the image, and the marker text is not an ordinary caret target. Selected images can be resized from corners and edges. Handle drag must stay alive through preview and commit on mouse-up. Resize may enlarge past the original pixel width, up to the editor width, and never past that width. The current Windows x64 portable release is `v1.0.5`.

In-tree Windows tab bar: + opens a new tab. Hovering a tab shows a small red x that closes that tab through the existing dirty-tab prompt. The hovered x is painted after the tab. This is in published `v1.0.4`.

View > Line Numbers toggles a left gutter of 1-based logical line numbers. The choice starts off and is saved in `settings.txt`. This is in published `v1.0.5`.

## Portable auto-update

Windows portable auto-update is locked. Linux stays deferred.

- The Windows binary carries its own version. The in-tree version for this work is `1.0.5`. About shows that version.
- Help > Check for Updates always checks the latest GitHub release of `h2mCoreAi/BareNotes` and reports the result.
- After the window is usable, BareNotes checks that same release asynchronously. Launch stays independent of the network.
- If a newer Windows x64 asset exists, BareNotes prompts. A launch-time decline stores that version in `BareNotes.state\update.txt` and stays quiet until a still-newer release. Help > Check for Updates still offers that declined version.
- After the user confirms, BareNotes downloads `BareNotes-vX.Y.Z-windows-x64.exe`, replaces the running portable executable, and restarts that same path. Notes, sidecars, and `BareNotes.state` stay where they are.
- Dirty tabs use the existing save prompts before restart. Cancel leaves the current process running.
- If the executable directory is not writable, BareNotes reports the newer version and does not replace the file.
- The check and download use HTTPS and GitHub hosts only. Verify the PE header, the asset size when GitHub reports it, and SHA-256 when the release publishes a digest. Stream the download to disk beside the executable.
- WinHTTP and BCrypt stay in `src/win/`. No installer, registry write, background service, bundled runtime, or second product.
- Published `v1.0.1` cannot update itself. The user downloads `v1.0.2` or later once. Later releases can replace that copy.
- The current Windows x64 portable release is `v1.0.5`, which includes this updater.

## Speed and memory checks

BareNotes must beat the Notepad installed on the same machine. Measure both apps on that machine. Do not use invented budgets.

On Windows, compare BareNotes with the installed Notepad for:

1. Cold launch until an empty document accepts typing
2. Working set of that empty window after it sits idle
3. Open the same text file in both apps
4. Working set after that file is open
5. Paste the same clipboard screenshot into both apps, if Notepad accepts it; if Notepad refuses the image, record that and still measure BareNotes paste time and working set
6. Working set with the pasted image visible
7. Tab switch time with several notes open

BareNotes passes when launch, open, paste, and tab switch are faster than Notepad, and when each measured working set is lower than Notepad. Record the raw numbers. Linux uses the same checks against a simple native text editor on that machine.

## Locked stack and product rules

- Windows x64 first; Linux x86-64 next. The Windows version is finished. Linux stays deferred until the user asks
- Linux UI is native X11, including XWayland. No GTK, Qt, or other heavyweight toolkit
- Linux links system libraries and never bundles a runtime
- Shared code stays portable; no Windows-exclusive libraries outside the Windows backend
- 100% portable: no installation ever
- Public GitHub repo: `h2mCoreAi/BareNotes`
- Own name, icon, About text, and window identity. No Microsoft or Notepad branding in the product UI. The Windows icon is an original peach notepad mark in Crayola Peach `#FFCBA4`
- MIT license: people may fork, copy, modify, and redistribute; the official project stays maintained here
- C++17 and Clang/LLVM on Windows and Linux
- Win32 on Windows, not WinUI
- No web view, no bundled runtime, no assembly
- Static, self-contained binaries
- One process; tabs in a window; a second window is allowed
- Handoff docs stay current at milestones
- Session handoff uses only checkable triggers: summarized conversation, wrap-up request, or a finished milestone
- A new session can start with `continue` and resume from the handoff docs
- This chat is the director; employees do assigned work and report back
- Standing employees: core-engineer, win-engineer, linux-engineer, verifier, memory-reviewer

## Milestones

1. Documentation and handoff rules — done
2. Confirm recommendations and lock remaining product decisions — done
3. Rewrite the plan for classic Notepad plus images — done
4. Architecture pass: document, storage, clipboard, memory, I/O, Windows boundary — done
5. Project skeleton and Windows build — done
6. Document model, gap buffer, Win32 window, tabs, open, save, encoding, line endings — done
7. Classic editing: caret, selection, cut/copy/paste, undo/redo, find/replace, go to line, wrap, status bar, font, zoom, Time/Date, `.LOG`, dirty prompts — done
8. Image intake, sidecar storage, markers, display scaling, image memory lifetime, mixed clipboard — done
9. Print, session restore, recent files, command-line open, text-file drop — done
10. Verify speed, memory, and on-disk files against Notepad — done
11. Plan and add the Linux backend — deferred

## Open questions

None.
