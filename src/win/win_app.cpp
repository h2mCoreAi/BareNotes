#include "win/win_app.hpp"

#include "core/app.hpp"
#include "core/document.hpp"
#include "core/gap_buffer.hpp"
#include "win/resource.h"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "comctl32.lib")

namespace bn {
namespace {

constexpr wchar_t kClassName[] = L"BareNotesWindow";
constexpr wchar_t kTitle[] = L"BareNotes";
constexpr wchar_t kFilter[] =
    L"Text Documents (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
constexpr DWORD kDialogPathChars = 32768;

std::wstring utf8_to_wide(std::string_view utf8, bool strict) {
  if (utf8.empty()) {
    return {};
  }
  const DWORD flags = strict ? MB_ERR_INVALID_CHARS : 0;
  const int size = MultiByteToWideChar(
      CP_UTF8, flags, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  if (size <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(size), L'\0');
  if (MultiByteToWideChar(
          CP_UTF8, flags, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size) != size) {
    return {};
  }
  return wide;
}

std::string wide_to_utf8(std::wstring_view wide) {
  if (wide.empty()) {
    return {};
  }
  const int size = WideCharToMultiByte(
      CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
  if (size <= 0) {
    return {};
  }
  std::string utf8(static_cast<std::size_t>(size), '\0');
  if (WideCharToMultiByte(
          CP_UTF8,
          0,
          wide.data(),
          static_cast<int>(wide.size()),
          utf8.data(),
          size,
          nullptr,
          nullptr) != size) {
    return {};
  }
  return utf8;
}

std::wstring utf8_path_to_wide(std::string_view path) {
  std::wstring wide = utf8_to_wide(path, true);
  for (wchar_t& ch : wide) {
    if (ch == L'/') {
      ch = L'\\';
    }
  }
  return wide;
}

std::string module_path_utf8() {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD written = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (written == 0) {
      return {};
    }
    if (written < path.size() - 1) {
      path.resize(written);
      return wide_to_utf8(path);
    }
    path.resize(path.size() * 2);
  }
}

std::string parent_dir(std::string_view path) {
  const auto slash = path.find_last_of("\\/");
  if (slash == std::string_view::npos) {
    return {};
  }
  return std::string(path.substr(0, slash));
}

bool path_is_directory(const std::wstring& path) {
  const DWORD attrs = GetFileAttributesW(path.c_str());
  return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool ensure_directory(const std::wstring& path) {
  if (path.empty()) {
    return false;
  }
  if (path_is_directory(path)) {
    return true;
  }
  if (CreateDirectoryW(path.c_str(), nullptr)) {
    return true;
  }
  return GetLastError() == ERROR_ALREADY_EXISTS && path_is_directory(path);
}

bool directory_is_writable(const std::wstring& dir) {
  if (!ensure_directory(dir)) {
    return false;
  }
  std::wstring probe = dir;
  if (!probe.empty() && probe.back() != L'\\') {
    probe.push_back(L'\\');
  }
  probe += L".bn-write-test";
  const HANDLE file = CreateFileW(
      probe.c_str(),
      GENERIC_WRITE,
      0,
      nullptr,
      CREATE_ALWAYS,
      FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
      nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  CloseHandle(file);
  DeleteFileW(probe.c_str());
  return true;
}

std::string temp_dir_utf8() {
  std::wstring path(MAX_PATH + 1, L'\0');
  const DWORD written = GetTempPathW(static_cast<DWORD>(path.size()), path.data());
  if (written == 0 || written >= path.size()) {
    return {};
  }
  path.resize(written);
  while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) {
    path.pop_back();
  }
  return wide_to_utf8(path);
}

char span_at(std::string_view first, std::string_view second, std::size_t index) {
  if (index < first.size()) {
    return first[index];
  }
  return second[index - first.size()];
}

bool mb_to_wide(
    UINT code_page,
    DWORD flags,
    std::string_view input,
    std::wstring& wide) {
  wide.clear();
  if (input.empty()) {
    return true;
  }
  const int size = MultiByteToWideChar(
      code_page, flags, input.data(), static_cast<int>(input.size()), nullptr, 0);
  if (size <= 0) {
    return false;
  }
  wide.resize(static_cast<std::size_t>(size));
  return MultiByteToWideChar(
             code_page, flags, input.data(), static_cast<int>(input.size()), wide.data(), size) ==
         size;
}

bool wide_to_mb(
    UINT code_page,
    DWORD flags,
    std::wstring_view wide,
    std::string& bytes,
    bool* used_default) {
  bytes.clear();
  if (used_default) {
    *used_default = false;
  }
  if (wide.empty()) {
    return true;
  }
  BOOL default_used = FALSE;
  const int size = WideCharToMultiByte(
      code_page,
      flags,
      wide.data(),
      static_cast<int>(wide.size()),
      nullptr,
      0,
      nullptr,
      used_default ? &default_used : nullptr);
  if (size <= 0) {
    return false;
  }
  bytes.resize(static_cast<std::size_t>(size));
  default_used = FALSE;
  const int written = WideCharToMultiByte(
      code_page,
      flags,
      wide.data(),
      static_cast<int>(wide.size()),
      bytes.data(),
      size,
      nullptr,
      used_default ? &default_used : nullptr);
  if (written != size) {
    return false;
  }
  if (used_default) {
    *used_default = default_used != FALSE;
  }
  return true;
}

}  // namespace

WinPlatform::WinPlatform(HINSTANCE instance, int show_command)
    : instance_(instance), show_command_(show_command) {}

WinPlatform::~WinPlatform() {
  destroy_font();
  if (accel_) {
    DestroyAcceleratorTable(accel_);
    accel_ = nullptr;
  }
}

int WinPlatform::dpi() const {
  if (hwnd_) {
    const UINT value = GetDpiForWindow(hwnd_);
    if (value != 0) {
      return static_cast<int>(value);
    }
  }
  return 96;
}

int WinPlatform::tab_bar_height() const {
  return MulDiv(26, dpi(), 96);
}

void WinPlatform::ensure_font() {
  destroy_font();
  const int height = -MulDiv(11, dpi(), 72);
  font_ = CreateFontW(
      height,
      0,
      0,
      0,
      FW_NORMAL,
      FALSE,
      FALSE,
      FALSE,
      DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS,
      CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY,
      FIXED_PITCH | FF_MODERN,
      L"Consolas");
  if (!font_) {
    font_ = reinterpret_cast<HFONT>(GetStockObject(ANSI_FIXED_FONT));
  }
  if (tab_ && font_) {
    SendMessageW(tab_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
  }
}

void WinPlatform::destroy_font() {
  if (font_ && font_ != GetStockObject(ANSI_FIXED_FONT)) {
    DeleteObject(font_);
  }
  font_ = nullptr;
}

int WinPlatform::run(App& app) {
  app_ = &app;

  INITCOMMONCONTROLSEX icc{};
  icc.dwSize = sizeof(icc);
  icc.dwICC = ICC_TAB_CLASSES | ICC_STANDARD_CLASSES;
  InitCommonControlsEx(&icc);

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = window_proc;
  wc.hInstance = instance_;
  wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  wc.lpszClassName = kClassName;
  wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAINMENU);
  if (!RegisterClassExW(&wc)) {
    return 1;
  }

  accel_ = LoadAcceleratorsW(instance_, MAKEINTRESOURCEW(IDR_MAINACCEL));

  HWND hwnd = CreateWindowExW(
      0,
      kClassName,
      kTitle,
      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
      CW_USEDEFAULT,
      CW_USEDEFAULT,
      800,
      600,
      nullptr,
      nullptr,
      instance_,
      this);
  if (!hwnd) {
    return 1;
  }

  ShowWindow(hwnd, show_command_);
  UpdateWindow(hwnd);
  refresh_chrome();

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (!accel_ || !TranslateAcceleratorW(hwnd_, accel_, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  hwnd_ = nullptr;
  tab_ = nullptr;
  app_ = nullptr;
  return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK WinPlatform::window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  WinPlatform* self = nullptr;
  if (msg == WM_NCCREATE) {
    const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<WinPlatform*>(create->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  } else {
    self = reinterpret_cast<WinPlatform*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (self) {
    return self->handle_message(hwnd, msg, wparam, lparam);
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT WinPlatform::handle_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_CREATE: {
      hwnd_ = hwnd;
      ensure_font();
      tab_ = CreateWindowExW(
          0,
          WC_TABCONTROLW,
          L"",
          WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_TABS | TCS_SINGLELINE | TCS_FOCUSNEVER,
          0,
          0,
          0,
          0,
          hwnd,
          nullptr,
          instance_,
          nullptr);
      if (tab_ && font_) {
        SendMessageW(tab_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
      }
      sync_tabs();
      layout();
      return 0;
    }
    case WM_SIZE:
      layout();
      return 0;
    case WM_DPICHANGED: {
      const auto* suggested = reinterpret_cast<RECT*>(lparam);
      SetWindowPos(
          hwnd,
          nullptr,
          suggested->left,
          suggested->top,
          suggested->right - suggested->left,
          suggested->bottom - suggested->top,
          SWP_NOZORDER | SWP_NOACTIVATE);
      ensure_font();
      layout();
      InvalidateRect(hwnd, nullptr, TRUE);
      return 0;
    }
    case WM_COMMAND: {
      if (!app_) {
        break;
      }
      const int id = LOWORD(wparam);
      switch (id) {
        case IDM_FILE_NEW:
          app_->new_tab();
          refresh_chrome();
          return 0;
        case IDM_FILE_OPEN:
          app_->open_dialog();
          refresh_chrome();
          return 0;
        case IDM_FILE_SAVE:
          app_->save_active();
          refresh_chrome();
          return 0;
        case IDM_FILE_SAVEAS:
          app_->save_active_as_dialog();
          refresh_chrome();
          return 0;
        case IDM_FILE_EXIT:
          PostMessageW(hwnd, WM_CLOSE, 0, 0);
          return 0;
        default:
          break;
      }
      break;
    }
    case WM_NOTIFY: {
      const auto* header = reinterpret_cast<NMHDR*>(lparam);
      if (app_ && tab_ && header && header->hwndFrom == tab_ && header->code == TCN_SELCHANGE) {
        const int selected = TabCtrl_GetCurSel(tab_);
        if (selected >= 0) {
          app_->select_tab(selected);
        }
        refresh_chrome();
        return 0;
      }
      break;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT client{};
      GetClientRect(hwnd, &client);
      paint(hdc, client);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_DESTROY:
      hwnd_ = nullptr;
      tab_ = nullptr;
      PostQuitMessage(0);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void WinPlatform::layout() {
  if (!hwnd_ || !tab_) {
    return;
  }
  RECT client{};
  GetClientRect(hwnd_, &client);
  MoveWindow(tab_, 0, 0, client.right, tab_bar_height(), TRUE);
}

void WinPlatform::sync_tabs() {
  if (!tab_ || !app_) {
    return;
  }
  TabCtrl_DeleteAllItems(tab_);
  const int count = app_->tab_count();
  for (int i = 0; i < count; ++i) {
    std::wstring title = utf8_to_wide(app_->tab_title(i), false);
    if (title.empty()) {
      title = L"Untitled";
    }
    TCITEMW item{};
    item.mask = TCIF_TEXT;
    item.pszText = title.data();
    TabCtrl_InsertItem(tab_, i, &item);
  }
  int active = app_->active_tab();
  if (active < 0 || active >= count) {
    active = count > 0 ? 0 : -1;
  }
  if (active >= 0) {
    TabCtrl_SetCurSel(tab_, active);
  }
}

void WinPlatform::refresh_chrome() {
  if (!hwnd_ || !app_) {
    return;
  }
  std::wstring title = utf8_to_wide(app_->window_title(), false);
  if (title.empty()) {
    title = kTitle;
  }
  SetWindowTextW(hwnd_, title.c_str());
  sync_tabs();
  layout();
  InvalidateRect(hwnd_, nullptr, TRUE);
}

void WinPlatform::paint(HDC hdc, const RECT& client) {
  RECT area = client;
  FillRect(hdc, &area, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));

  const int bar = tab_bar_height();
  area.top += bar;
  if (area.top >= area.bottom) {
    return;
  }

  HFONT old_font = nullptr;
  if (font_) {
    old_font = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));

  TEXTMETRICW tm{};
  GetTextMetricsW(hdc, &tm);
  const int line_height = tm.tmHeight > 0 ? tm.tmHeight : MulDiv(16, dpi(), 96);
  const int pad_x = MulDiv(4, dpi(), 96);
  const int pad_y = MulDiv(2, dpi(), 96);

  if (!app_ || app_->tab_count() <= 0) {
    if (old_font) {
      SelectObject(hdc, old_font);
    }
    return;
  }

  const GapBuffer& text = app_->active_document().text();
  const std::string_view first = text.first();
  const std::string_view second = text.second();
  const std::size_t total = first.size() + second.size();

  RECT line_rect{
      area.left + pad_x,
      area.top + pad_y,
      area.right - pad_x,
      area.top + pad_y + line_height};

  std::string line;
  line.reserve(128);

  auto draw_line = [&]() {
    if (line_rect.top >= area.bottom) {
      return false;
    }
    if (line_rect.bottom > area.top) {
      std::wstring wide = utf8_to_wide(line, false);
      DrawTextW(
          hdc,
          wide.c_str(),
          static_cast<int>(wide.size()),
          &line_rect,
          DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_EXPANDTABS);
    }
    line.clear();
    line_rect.top += line_height;
    line_rect.bottom += line_height;
    return line_rect.top < area.bottom;
  };

  for (std::size_t i = 0; i < total; ++i) {
    const char ch = span_at(first, second, i);
    if (ch == '\n') {
      if (!draw_line()) {
        break;
      }
      continue;
    }
    if (ch == '\r') {
      continue;
    }
    line.push_back(ch);
  }
  if (line_rect.top < area.bottom) {
    draw_line();
  }

  if (old_font) {
    SelectObject(hdc, old_font);
  }
}

std::string WinPlatform::executable_dir() const {
  return parent_dir(module_path_utf8());
}

std::string WinPlatform::session_dir() const {
  const std::string exe_dir = executable_dir();
  if (!exe_dir.empty()) {
    const std::string beside = exe_dir + "\\BareNotes.state";
    if (directory_is_writable(utf8_path_to_wide(beside))) {
      return beside;
    }
  }
  const std::string temp = temp_dir_utf8();
  if (temp.empty()) {
    return {};
  }
  const std::string fallback = temp + "\\BareNotes.state";
  directory_is_writable(utf8_path_to_wide(fallback));
  return fallback;
}

bool WinPlatform::read_file(std::string_view path, std::vector<std::uint8_t>& out) const {
  out.clear();
  const std::wstring wide = utf8_path_to_wide(path);
  if (wide.empty() && !path.empty()) {
    return false;
  }
  const HANDLE file = CreateFileW(
      wide.c_str(),
      GENERIC_READ,
      FILE_SHARE_READ,
      nullptr,
      OPEN_EXISTING,
      FILE_ATTRIBUTE_NORMAL,
      nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }

  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart < 0) {
    CloseHandle(file);
    return false;
  }
  if (static_cast<unsigned long long>(size.QuadPart) > static_cast<unsigned long long>(SIZE_MAX)) {
    CloseHandle(file);
    return false;
  }

  out.resize(static_cast<std::size_t>(size.QuadPart));
  std::size_t offset = 0;
  while (offset < out.size()) {
    const std::size_t remaining = out.size() - offset;
    const DWORD chunk = remaining > 1024 * 1024 ? 1024 * 1024 : static_cast<DWORD>(remaining);
    DWORD read = 0;
    if (!ReadFile(file, out.data() + offset, chunk, &read, nullptr) || read == 0) {
      CloseHandle(file);
      out.clear();
      return false;
    }
    offset += read;
  }
  CloseHandle(file);
  return true;
}

bool WinPlatform::write_file(std::string_view path, const std::uint8_t* data, std::size_t size) const {
  if (size > 0 && data == nullptr) {
    return false;
  }
  const std::wstring wide = utf8_path_to_wide(path);
  if (wide.empty() && !path.empty()) {
    return false;
  }
  const HANDLE file = CreateFileW(
      wide.c_str(),
      GENERIC_WRITE,
      0,
      nullptr,
      CREATE_ALWAYS,
      FILE_ATTRIBUTE_NORMAL,
      nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }

  std::size_t offset = 0;
  while (offset < size) {
    const std::size_t remaining = size - offset;
    const DWORD chunk = remaining > 1024 * 1024 ? 1024 * 1024 : static_cast<DWORD>(remaining);
    DWORD written = 0;
    if (!WriteFile(file, data + offset, chunk, &written, nullptr) || written == 0) {
      CloseHandle(file);
      return false;
    }
    offset += written;
  }
  const BOOL flushed = FlushFileBuffers(file);
  CloseHandle(file);
  return flushed != FALSE;
}

bool WinPlatform::replace_file(std::string_view temp_path, std::string_view dest_path) const {
  const std::wstring temp = utf8_path_to_wide(temp_path);
  const std::wstring dest = utf8_path_to_wide(dest_path);
  if ((temp.empty() && !temp_path.empty()) || (dest.empty() && !dest_path.empty())) {
    return false;
  }

  const DWORD dest_attrs = GetFileAttributesW(dest.c_str());
  if (dest_attrs != INVALID_FILE_ATTRIBUTES && (dest_attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    if (ReplaceFileW(dest.c_str(), temp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) {
      return true;
    }
  }
  return MoveFileExW(
             temp.c_str(),
             dest.c_str(),
             MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH) != FALSE;
}

bool WinPlatform::file_exists(std::string_view path) const {
  const std::wstring wide = utf8_path_to_wide(path);
  if (wide.empty() && !path.empty()) {
    return false;
  }
  const DWORD attrs = GetFileAttributesW(wide.c_str());
  return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool WinPlatform::create_directories(std::string_view path) const {
  const std::wstring wide = utf8_path_to_wide(path);
  if (wide.empty()) {
    return false;
  }
  if (path_is_directory(wide)) {
    return true;
  }

  std::wstring current;
  current.reserve(wide.size());
  for (std::size_t i = 0; i < wide.size(); ++i) {
    const wchar_t ch = wide[i];
    current.push_back(ch);
    const bool slash = ch == L'\\';
    const bool last = i + 1 == wide.size();
    if (!slash && !last) {
      continue;
    }
    std::wstring component = current;
    if (!component.empty() && component.back() == L'\\') {
      component.pop_back();
    }
    if (component.empty()) {
      continue;
    }
    if (component.size() == 2 && component[1] == L':') {
      continue;
    }
    if (component.size() >= 2 && component[0] == L'\\' && component[1] == L'\\') {
      const auto next = component.find(L'\\', 2);
      if (next == std::wstring::npos) {
        continue;
      }
      if (component.find(L'\\', next + 1) == std::wstring::npos) {
        continue;
      }
    }
    if (!ensure_directory(component)) {
      return false;
    }
  }
  return path_is_directory(wide);
}

bool WinPlatform::show_open_dialog(std::string& path) const {
  std::vector<wchar_t> file(kDialogPathChars, L'\0');
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = hwnd_;
  ofn.lpstrFilter = kFilter;
  ofn.lpstrFile = file.data();
  ofn.nMaxFile = kDialogPathChars;
  ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
              OFN_ENABLESIZING | OFN_NOCHANGEDIR;
  ofn.lpstrDefExt = L"txt";
  if (!GetOpenFileNameW(&ofn)) {
    return false;
  }
  path = wide_to_utf8(file.data());
  return !path.empty();
}

bool WinPlatform::show_save_dialog(std::string_view suggested_name, std::string& path) const {
  std::vector<wchar_t> file(kDialogPathChars, L'\0');
  const std::wstring suggested = utf8_to_wide(suggested_name, true);
  if (!suggested.empty()) {
    const std::size_t copy = suggested.size() < kDialogPathChars - 1 ? suggested.size() : kDialogPathChars - 1;
    std::memcpy(file.data(), suggested.data(), copy * sizeof(wchar_t));
  }
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = hwnd_;
  ofn.lpstrFilter = kFilter;
  ofn.lpstrFile = file.data();
  ofn.nMaxFile = kDialogPathChars;
  ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY |
              OFN_ENABLESIZING | OFN_NOCHANGEDIR;
  ofn.lpstrDefExt = L"txt";
  if (!GetSaveFileNameW(&ofn)) {
    return false;
  }
  path = wide_to_utf8(file.data());
  return !path.empty();
}

void WinPlatform::show_error(std::string_view message) const {
  std::wstring wide = utf8_to_wide(message, false);
  if (wide.empty() && !message.empty()) {
    wide = L"An error occurred.";
  }
  MessageBoxW(hwnd_, wide.c_str(), L"BareNotes", MB_OK | MB_ICONERROR);
}

bool WinPlatform::ansi_to_utf8(std::string_view ansi, std::string& utf8) const {
  utf8.clear();
  std::wstring wide;
  if (!mb_to_wide(CP_ACP, MB_ERR_INVALID_CHARS, ansi, wide)) {
    return false;
  }
  return wide_to_mb(CP_UTF8, 0, wide, utf8, nullptr);
}

bool WinPlatform::utf8_to_ansi(std::string_view utf8, std::string& ansi, bool& lossy) const {
  ansi.clear();
  lossy = false;
  std::wstring wide;
  if (!mb_to_wide(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, wide)) {
    return false;
  }
  bool used_default = false;
  if (!wide_to_mb(CP_ACP, WC_NO_BEST_FIT_CHARS, wide, ansi, &used_default)) {
    return false;
  }
  if (used_default) {
    lossy = true;
    ansi.clear();
    return false;
  }
  return true;
}

ClipboardPayload WinPlatform::read_clipboard() const {
  return {};
}

bool WinPlatform::write_clipboard_text(std::string_view) const {
  return false;
}

bool WinPlatform::decode_image_scaled(std::string_view, int, ScaledBitmap&) const {
  return false;
}

bool WinPlatform::encode_png(const ScaledBitmap&, std::vector<std::uint8_t>&) const {
  return false;
}

}  // namespace bn
