#include "win/win_app.hpp"

#include "core/app.hpp"
#include "core/document.hpp"
#include "core/encoding.hpp"
#include "core/gap_buffer.hpp"
#include "core/image_marker.hpp"
#include "win/resource.h"
#include "win/win_file.hpp"
#include "win/win_image.hpp"
#include "win/win_image_resize.hpp"
#include "win/win_update.hpp"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#pragma comment(lib, "comctl32.lib")

namespace bn {
namespace {

constexpr wchar_t kClassName[] = L"BareNotesWindow";
constexpr wchar_t kTitle[] = L"BareNotes";
constexpr wchar_t kFilter[] =
    L"Text Documents (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
constexpr DWORD kDialogPathChars = 32768;
constexpr int kPadX96 = 4;
constexpr int kPadY96 = 2;
constexpr int kMinLineNumberDigits = 3;
constexpr int kTabSpaces = 8;
constexpr int kRecentMenuMax = IDM_FILE_RECENT_LAST - IDM_FILE_RECENT_FIRST + 1;
constexpr LONG kDefaultMarginHmm = 2540;
constexpr UINT_PTR kSessionTimerId = 1;
constexpr UINT kSessionIdleMs = 1500;
constexpr UINT kUpdateCheckMsg = WM_APP + 41;
constexpr UINT kUpdateDownloadMsg = WM_APP + 42;
constexpr int kMinTitleGrabPx = 80;

bool show_command_minimizes(int show_command) {
  return show_command == SW_SHOWMINIMIZED || show_command == SW_MINIMIZE ||
         show_command == SW_SHOWMINNOACTIVE || show_command == SW_FORCEMINIMIZE;
}

void workspace_origin(int& origin_x, int& origin_y) {
  RECT work{};
  if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
    origin_x = work.left;
    origin_y = work.top;
    return;
  }
  origin_x = 0;
  origin_y = 0;
}

void workspace_rect_to_screen(RECT& rect) {
  int origin_x = 0;
  int origin_y = 0;
  workspace_origin(origin_x, origin_y);
  OffsetRect(&rect, origin_x, origin_y);
}

void screen_rect_to_workspace(RECT& rect) {
  int origin_x = 0;
  int origin_y = 0;
  workspace_origin(origin_x, origin_y);
  OffsetRect(&rect, -origin_x, -origin_y);
}

void virtual_screen_rect(RECT& out) {
  out.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
  out.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
  out.right = out.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
  out.bottom = out.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
}

void clamp_saved_placement(int& x, int& y, int& width, int& height) {
  const int min_w = GetSystemMetrics(SM_CXMINTRACK);
  const int min_h = GetSystemMetrics(SM_CYMINTRACK);
  if (min_w > 0 && width < min_w) {
    width = min_w;
  }
  if (min_h > 0 && height < min_h) {
    height = min_h;
  }
  if (width < 1) {
    width = 800;
  }
  if (height < 1) {
    height = 600;
  }

  RECT rect{x, y, x + width, y + height};
  RECT area{};
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  const HMONITOR monitor = MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
  if (monitor && GetMonitorInfoW(monitor, &info)) {
    area = info.rcWork;
  } else {
    virtual_screen_rect(area);
  }

  int caption = GetSystemMetrics(SM_CYCAPTION);
  if (caption < 1) {
    caption = 20;
  }
  int grab = kMinTitleGrabPx;
  const int min_track_w = min_w > 0 ? min_w : grab;
  if (grab > min_track_w) {
    grab = min_track_w;
  }

  if (rect.top + caption <= area.top) {
    const int dy = area.top - rect.top;
    rect.top += dy;
    rect.bottom += dy;
  }
  if (rect.top >= area.bottom) {
    const int dy = rect.top - (area.bottom - caption);
    rect.top -= dy;
    rect.bottom -= dy;
  }
  if (rect.right <= area.left + grab) {
    const int dx = (area.left + grab) - rect.right;
    rect.left += dx;
    rect.right += dx;
  }
  if (rect.left >= area.right - grab) {
    const int dx = rect.left - (area.right - grab);
    rect.left -= dx;
    rect.right -= dx;
  }

  x = rect.left;
  y = rect.top;
  width = rect.right - rect.left;
  height = rect.bottom - rect.top;
}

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

struct TextView {
  std::string_view first;
  std::string_view second;

  std::size_t size() const { return first.size() + second.size(); }

  char at(std::size_t index) const { return span_at(first, second, index); }
};

TextView view_of(const GapBuffer& text) {
  return TextView{text.first(), text.second()};
}

std::size_t utf8_len_at(const TextView& text, std::size_t pos) {
  if (pos >= text.size()) {
    return 0;
  }
  const auto b = static_cast<unsigned char>(text.at(pos));
  if (b < 0x80) {
    return 1;
  }
  if ((b & 0xE0) == 0xC0) {
    return 2;
  }
  if ((b & 0xF0) == 0xE0) {
    return 3;
  }
  if ((b & 0xF8) == 0xF0) {
    return 4;
  }
  return 1;
}

std::size_t utf8_next(const TextView& text, std::size_t pos) {
  if (pos >= text.size()) {
    return text.size();
  }
  const std::size_t len = utf8_len_at(text, pos);
  if (pos + len > text.size()) {
    return text.size();
  }
  return pos + len;
}

std::size_t utf8_prev(const TextView& text, std::size_t pos) {
  if (pos == 0) {
    return 0;
  }
  std::size_t i = pos - 1;
  while (i > 0 && (static_cast<unsigned char>(text.at(i)) & 0xC0) == 0x80) {
    --i;
  }
  return i;
}

std::size_t logical_line_start(const TextView& text, std::size_t pos) {
  if (pos > text.size()) {
    pos = text.size();
  }
  while (pos > 0 && text.at(pos - 1) != '\n') {
    --pos;
  }
  return pos;
}

std::size_t logical_line_end(const TextView& text, std::size_t pos) {
  const std::size_t n = text.size();
  if (pos > n) {
    pos = n;
  }
  while (pos < n && text.at(pos) != '\n') {
    ++pos;
  }
  return pos;
}

void copy_range(const TextView& text, std::size_t start, std::size_t end, std::string& out) {
  out.clear();
  if (end > text.size()) {
    end = text.size();
  }
  if (start >= end) {
    return;
  }
  out.reserve(end - start);
  for (std::size_t i = start; i < end; ++i) {
    const char ch = text.at(i);
    if (ch != '\r') {
      out.push_back(ch);
    }
  }
}

struct SidecarLookup {
  const Platform* platform = nullptr;
  std::string dir;
};

bool sidecar_name_exists(void* user, std::string_view filename) {
  const auto* lookup = static_cast<const SidecarLookup*>(user);
  if (!lookup || !lookup->platform || lookup->dir.empty() || filename.empty()) {
    return false;
  }
  std::string path = lookup->dir;
  if (path.back() != '\\' && path.back() != '/') {
    path.push_back('\\');
  }
  path.append(filename);
  return lookup->platform->file_exists(path);
}

std::string sidecar_file_path(std::string_view dir, std::string_view filename) {
  std::string path(dir);
  if (!path.empty() && path.back() != '\\' && path.back() != '/') {
    path.push_back('\\');
  }
  path.append(filename);
  return path;
}

bool parse_image_marker_range(
    const Platform& platform,
    std::string_view sidecar_dir,
    const TextView& text,
    std::size_t start,
    std::size_t end,
    std::string& filename,
    int* display_width = nullptr) {
  filename.clear();
  if (display_width) {
    *display_width = 0;
  }
  if (end > text.size()) {
    end = text.size();
  }
  if (start >= end) {
    return false;
  }
  if (text.at(start) != '[') {
    return false;
  }
  std::string line;
  copy_range(text, start, end, line);
  SidecarLookup lookup{&platform, std::string(sidecar_dir)};
  return parse_image_marker(line, filename, display_width, sidecar_name_exists, &lookup);
}

int space_width(HDC hdc) {
  SIZE size{};
  GetTextExtentPoint32W(hdc, L" ", 1, &size);
  return size.cx > 0 ? size.cx : 1;
}

int decimal_digit_count(int value) {
  int count = 1;
  if (value < 1) {
    value = 1;
  }
  while (value >= 10) {
    value /= 10;
    ++count;
  }
  return count;
}

int format_line_number(int value, wchar_t* buf, int cap) {
  if (!buf || cap < 2) {
    return 0;
  }
  if (value < 1) {
    value = 1;
  }
  wchar_t tmp[16];
  int n = 0;
  int v = value;
  do {
    tmp[n++] = static_cast<wchar_t>(L'0' + (v % 10));
    v /= 10;
  } while (v > 0 && n < 16);
  if (n + 1 > cap) {
    n = cap - 1;
  }
  for (int i = 0; i < n; ++i) {
    buf[i] = tmp[n - 1 - i];
  }
  buf[n] = 0;
  return n;
}

int tab_width_px(HDC hdc) {
  return space_width(hdc) * kTabSpaces;
}

int char_width(HDC hdc, const TextView& text, std::size_t pos, int x, int tab_px) {
  if (pos >= text.size()) {
    return 0;
  }
  if (text.at(pos) == '\t') {
    const int next = ((x / tab_px) + 1) * tab_px;
    return next - x;
  }
  const std::size_t next = utf8_next(text, pos);
  std::string utf8;
  copy_range(text, pos, next, utf8);
  const std::wstring wide = utf8_to_wide(utf8, false);
  if (wide.empty()) {
    return space_width(hdc);
  }
  SIZE size{};
  GetTextExtentPoint32W(hdc, wide.c_str(), static_cast<int>(wide.size()), &size);
  return size.cx;
}

int measure_ascii_run(HDC hdc, const wchar_t* text, int count) {
  if (count <= 0) {
    return 0;
  }
  SIZE size{};
  GetTextExtentPoint32W(hdc, text, count, &size);
  return size.cx;
}

int measure_range(HDC hdc, const TextView& text, std::size_t start, std::size_t end, int tab_px) {
  int x = 0;
  std::size_t i = start;
  wchar_t ascii[128];
  while (i < end) {
    if (text.at(i) == '\r') {
      ++i;
      continue;
    }
    if (text.at(i) == '\t') {
      x += char_width(hdc, text, i, x, tab_px);
      ++i;
      continue;
    }
    if (static_cast<unsigned char>(text.at(i)) < 0x80) {
      int n = 0;
      while (i < end && n < 128) {
        const char ch = text.at(i);
        if (ch == '\r') {
          ++i;
          continue;
        }
        if (ch == '\t' || static_cast<unsigned char>(ch) >= 0x80) {
          break;
        }
        ascii[n++] = static_cast<wchar_t>(static_cast<unsigned char>(ch));
        ++i;
      }
      x += measure_ascii_run(hdc, ascii, n);
      continue;
    }
    x += char_width(hdc, text, i, x, tab_px);
    i = utf8_next(text, i);
  }
  return x;
}

std::size_t offset_at_x(
    HDC hdc,
    const TextView& text,
    std::size_t start,
    std::size_t end,
    int target_x,
    int tab_px) {
  if (target_x <= 0) {
    return start;
  }
  int x = 0;
  std::size_t i = start;
  while (i < end) {
    if (text.at(i) == '\r') {
      ++i;
      continue;
    }
    const int w = char_width(hdc, text, i, x, tab_px);
    if (target_x < x + w / 2) {
      return i;
    }
    x += w;
    i = text.at(i) == '\t' ? i + 1 : utf8_next(text, i);
    if (target_x < x) {
      return i;
    }
  }
  return end;
}

bool is_wrap_break_char(char ch) {
  return ch == ' ' || ch == '\t';
}

int estimate_text_width(std::size_t bytes, int space_px) {
  const int px = space_px > 0 ? space_px : 1;
  const long long width = static_cast<long long>(bytes) * px;
  if (width > 2000000000LL) {
    return 2000000000;
  }
  return static_cast<int>(width);
}

int estimate_wrap_height(std::size_t bytes, int wrap_w, int space_px, int lh) {
  const int line_h = lh > 0 ? lh : 1;
  if (bytes == 0) {
    return line_h;
  }
  const int width = estimate_text_width(bytes, space_px);
  const int wrap = wrap_w > 0 ? wrap_w : 1;
  int rows = (width + wrap - 1) / wrap;
  if (rows < 1) {
    rows = 1;
  }
  return rows * line_h;
}

std::size_t wrap_line_end(
    HDC hdc,
    const TextView& text,
    std::size_t start,
    std::size_t logical_end,
    int max_width,
    int tab_px) {
  if (start >= logical_end || max_width <= 0) {
    return logical_end;
  }
  int x = 0;
  std::size_t i = start;
  std::size_t last_break = start;
  while (i < logical_end) {
    if (text.at(i) == '\r') {
      ++i;
      continue;
    }
    const int w = char_width(hdc, text, i, x, tab_px);
    if (x + w > max_width && i > start) {
      if (last_break > start) {
        return last_break;
      }
      return i;
    }
    x += w;
    const std::size_t next = text.at(i) == '\t' ? i + 1 : utf8_next(text, i);
    if (is_wrap_break_char(text.at(i))) {
      last_break = next;
    }
    i = next;
  }
  return logical_end;
}

struct VisualLine {
  std::size_t start = 0;
  std::size_t end = 0;
  int height = 0;
  int y = 0;
  int logical_line = 1;
  bool image = false;
};

template <typename ImageFn, typename HeightFn, typename Fn>
void walk_visual_lines(
    HDC hdc,
    const TextView& text,
    bool wrap,
    int max_width,
    int tab_px,
    int text_lh,
    ImageFn&& image_fn,
    HeightFn&& height_fn,
    Fn&& fn,
    std::size_t start_offset = 0,
    int start_y = 0,
    int start_logical = 1) {
  const std::size_t n = text.size();
  std::size_t i = start_offset;
  int y = start_y;
  int logical = start_logical;
  if (i > n) {
    i = n;
  }
  for (;;) {
    const std::size_t logical_end = logical_line_end(text, i);
    const bool image = image_fn(logical, i, logical_end);
    const int height = height_fn(logical, i, logical_end);
    if (!wrap || image) {
      if (!fn(VisualLine{i, logical_end, height, y, logical, image})) {
        return;
      }
      y += height;
    } else {
      std::size_t vis = i;
      for (;;) {
        const std::size_t vis_end = wrap_line_end(hdc, text, vis, logical_end, max_width, tab_px);
        if (!fn(VisualLine{vis, vis_end, text_lh, y, logical, false})) {
          return;
        }
        y += text_lh;
        if (vis_end >= logical_end) {
          break;
        }
        vis = vis_end;
      }
    }
    if (logical_end >= n) {
      return;
    }
    i = logical_end + 1;
    ++logical;
    if (i == n) {
      const int last_h = height_fn(logical, n, n);
      fn(VisualLine{n, n, last_h, y, logical, image_fn(logical, n, n)});
      return;
    }
  }
}

bool key_down(int vk) {
  return (GetKeyState(vk) & 0x8000) != 0;
}

void blit_bgra(HDC hdc, int x, int y, const ScaledBitmap& bitmap) {
  if (bitmap.width <= 0 || bitmap.height <= 0 || bitmap.bgra.empty()) {
    return;
  }
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = bitmap.width;
  info.bmiHeader.biHeight = -bitmap.height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  StretchDIBits(
      hdc,
      x,
      y,
      bitmap.width,
      bitmap.height,
      0,
      0,
      bitmap.width,
      bitmap.height,
      bitmap.bgra.data(),
      &info,
      DIB_RGB_COLORS,
      SRCCOPY);
}

std::string path_file_name(std::string_view path) {
  const auto slash = path.find_last_of("\\/");
  if (slash == std::string_view::npos) {
    return std::string(path);
  }
  return std::string(path.substr(slash + 1));
}

void append_startup_path(std::vector<std::string>& paths, std::wstring_view wide) {
  if (wide.empty()) {
    return;
  }
  std::wstring full(wide);
  wchar_t resolved[32768];
  const DWORD written = GetFullPathNameW(full.c_str(), 32768, resolved, nullptr);
  if (written > 0 && written < 32768) {
    full.assign(resolved, written);
  }
  const std::string utf8 = wide_to_utf8(full);
  if (!utf8.empty()) {
    paths.push_back(utf8);
  }
}

void collect_argv_paths(LPWSTR* argv, int argc, int first, std::vector<std::string>& paths) {
  if (!argv) {
    return;
  }
  for (int i = first; i < argc; ++i) {
    if (!argv[i]) {
      continue;
    }
    if (is_internal_update_argument(argv[i])) {
      if (std::wstring_view(argv[i]) == kUpdateTargetArg && i + 1 < argc) {
        ++i;
      }
      continue;
    }
    append_startup_path(paths, argv[i]);
  }
}

std::wstring escape_menu_text(std::wstring_view text) {
  std::wstring out;
  out.reserve(text.size());
  for (wchar_t ch : text) {
    out.push_back(ch);
    if (ch == L'&') {
      out.push_back(L'&');
    }
  }
  return out;
}

int margin_hmm_to_px(LONG hundredths_mm, int dpi) {
  if (hundredths_mm < 0) {
    hundredths_mm = 0;
  }
  if (dpi <= 0) {
    dpi = 96;
  }
  return MulDiv(static_cast<int>(hundredths_mm), dpi, 2540);
}

HGLOBAL copy_global(const void* data, std::size_t size) {
  const HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, size);
  if (!mem) {
    return nullptr;
  }
  void* dest = GlobalLock(mem);
  if (!dest) {
    GlobalFree(mem);
    return nullptr;
  }
  if (data && size > 0) {
    std::memcpy(dest, data, size);
  }
  GlobalUnlock(mem);
  return mem;
}

void draw_range_text(
    HDC hdc,
    const TextView& text,
    std::size_t start,
    std::size_t end,
    int x,
    int y,
    int tab_px,
    COLORREF color) {
  SetTextColor(hdc, color);
  std::size_t i = start;
  while (i < end) {
    if (text.at(i) == '\r') {
      ++i;
      continue;
    }
    if (text.at(i) == '\t') {
      const int w = char_width(hdc, text, i, x, tab_px);
      x += w;
      ++i;
      continue;
    }
    if (static_cast<unsigned char>(text.at(i)) < 0x80) {
      wchar_t ascii[128];
      int n = 0;
      while (i < end && n < 128) {
        const char ch = text.at(i);
        if (ch == '\r') {
          ++i;
          continue;
        }
        if (ch == '\t' || static_cast<unsigned char>(ch) >= 0x80) {
          break;
        }
        ascii[n++] = static_cast<wchar_t>(static_cast<unsigned char>(ch));
        ++i;
      }
      if (n > 0) {
        TextOutW(hdc, x, y, ascii, n);
        x += measure_ascii_run(hdc, ascii, n);
      }
      continue;
    }
    const std::size_t next = utf8_next(text, i);
    std::string utf8;
    copy_range(text, i, next, utf8);
    const std::wstring wide = utf8_to_wide(utf8, false);
    if (!wide.empty()) {
      TextOutW(hdc, x, y, wide.c_str(), static_cast<int>(wide.size()));
      SIZE size{};
      GetTextExtentPoint32W(hdc, wide.c_str(), static_cast<int>(wide.size()), &size);
      x += size.cx;
    }
    i = next;
  }
}

}  // namespace

WinPlatform::WinPlatform(HINSTANCE instance, int show_command, PWSTR command_line)
    : instance_(instance), show_command_(show_command) {
  const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  com_initialized_ = SUCCEEDED(hr);
  collect_startup_paths(command_line);
}

WinPlatform::~WinPlatform() {
  drop_image_cache();
  destroy_font();
  release_page_setup();
  if (accel_) {
    DestroyAcceleratorTable(accel_);
    accel_ = nullptr;
  }
  if (com_initialized_) {
    CoUninitialize();
  }
}

bool WinPlatform::read_launch_skip_version(UpdateVersion& out) const {
  return read_skipped_update_version(session_dir(), out);
}

void WinPlatform::start_update_check(bool from_help) {
  if (!hwnd_) {
    return;
  }
  if (update_download_running_) {
    if (from_help) {
      MessageBoxW(
          hwnd_,
          L"BareNotes is already downloading an update.",
          L"BareNotes",
          MB_OK | MB_ICONINFORMATION);
    }
    return;
  }
  if (update_check_running_) {
    if (from_help) {
      update_check_from_help_ = true;
    }
    return;
  }
  update_check_running_ = true;
  update_check_from_help_ = from_help;
  const HWND hwnd = hwnd_;
  std::thread([hwnd, from_help]() {
    auto* result = new UpdateCheckResult(check_latest_windows_update());
    if (!PostMessageW(hwnd, kUpdateCheckMsg, from_help ? 1 : 0, reinterpret_cast<LPARAM>(result))) {
      delete result;
    }
  }).detach();
}

void WinPlatform::handle_update_check_result(UpdateCheckResult* result, bool from_help) {
  update_check_running_ = false;
  const bool help = from_help || update_check_from_help_;
  update_check_from_help_ = false;
  if (!result) {
    if (help) {
      show_error("Could not check for updates.");
    }
    return;
  }
  const UpdateCheckResult check = *result;
  delete result;
  if (!hwnd_) {
    return;
  }
  if (check.kind == UpdateCheckKind::Failed) {
    if (help) {
      show_error(check.error.empty() ? "Could not check for updates." : check.error);
    }
    return;
  }
  if (check.kind == UpdateCheckKind::UpToDate) {
    if (help) {
      std::wstring message = L"BareNotes ";
      message += utf8_to_wide(kBareNotesVersion, false);
      message += L" is up to date.";
      MessageBoxW(hwnd_, message.c_str(), L"BareNotes", MB_OK | MB_ICONINFORMATION);
    }
    return;
  }

  UpdateVersion current;
  UpdateVersion skipped;
  const bool have_current = parse_update_version(kBareNotesVersion, current);
  const bool have_skip = read_launch_skip_version(skipped);
  if (!help) {
    if (!have_current ||
        !launch_should_offer_update(current, check.asset.version, have_skip, skipped)) {
      return;
    }
  }
  offer_available_update(check.asset, help);
}

void WinPlatform::offer_available_update(const UpdateAsset& asset, bool from_help) {
  const std::string latest = format_update_version(asset.version);
  if (!executable_directory_writable()) {
    std::wstring message = L"BareNotes ";
    message += utf8_to_wide(latest, false);
    message += L" is available, but this folder is not writable, so BareNotes cannot replace itself.";
    MessageBoxW(hwnd_, message.c_str(), L"BareNotes", MB_OK | MB_ICONINFORMATION);
    return;
  }

  std::wstring message = L"BareNotes ";
  message += utf8_to_wide(latest, false);
  message += L" is available. Download and restart now?";
  const int answer =
      MessageBoxW(hwnd_, message.c_str(), L"BareNotes", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1);
  if (answer != IDYES) {
    if (!from_help) {
      write_skipped_update_version(session_dir(), asset.version);
    }
    return;
  }
  start_update_download(asset);
}

void WinPlatform::start_update_download(const UpdateAsset& asset) {
  if (!hwnd_ || update_download_running_) {
    return;
  }
  update_download_running_ = true;
  pending_update_ = asset;
  const HWND hwnd = hwnd_;
  const UpdateAsset copy = asset;
  std::thread([hwnd, copy]() {
    auto* result = new UpdateDownloadResult(download_update_asset(copy));
    if (!PostMessageW(hwnd, kUpdateDownloadMsg, 0, reinterpret_cast<LPARAM>(result))) {
      delete result;
    }
  }).detach();
}

void WinPlatform::handle_update_download_result(UpdateDownloadResult* result) {
  update_download_running_ = false;
  if (!result) {
    show_error("Could not download the update.");
    return;
  }
  const UpdateDownloadResult download = *result;
  delete result;
  if (!download.ok) {
    show_error(download.error.empty() ? "Could not download the update." : download.error);
    return;
  }
  if (!finish_update_restart()) {
    return;
  }
}

bool WinPlatform::finish_update_restart() {
  if (!app_ || !hwnd_) {
    return false;
  }
  std::vector<int> discarded;
  if (!app_->confirm_dirty_tabs_for_update(discarded)) {
    delete_file(update_new_path());
    return false;
  }
  remember_window_placement();
  std::string error;
  const UpdateReplaceKind replaced = replace_downloaded_update(update_new_path(), error);
  if (replaced == UpdateReplaceKind::Failed) {
    show_error(error.empty() ? "Could not install the update." : error);
    return false;
  }
  app_->revert_discarded_tabs(discarded);
  flush_session();
  if (replaced == UpdateReplaceKind::ReplacedInPlace && !launch_updated_executable(error)) {
    show_error(error.empty() ? "The update was installed, but BareNotes could not restart." : error);
    return false;
  }
  DestroyWindow(hwnd_);
  return true;
}

void WinPlatform::collect_startup_paths(PWSTR command_line) {
  startup_paths_.clear();
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv) {
    collect_argv_paths(argv, argc, 1, startup_paths_);
    LocalFree(argv);
    return;
  }
  if (!command_line || command_line[0] == L'\0') {
    return;
  }
  std::wstring fake = L"BareNotes.exe ";
  fake += command_line;
  argv = CommandLineToArgvW(fake.c_str(), &argc);
  if (!argv) {
    return;
  }
  collect_argv_paths(argv, argc, 1, startup_paths_);
  LocalFree(argv);
}

void WinPlatform::release_page_setup() {
  if (page_dev_mode_) {
    GlobalFree(page_dev_mode_);
    page_dev_mode_ = nullptr;
  }
  if (page_dev_names_) {
    GlobalFree(page_dev_names_);
    page_dev_names_ = nullptr;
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

int WinPlatform::status_bar_height() const {
  if (!show_status_ || !status_) {
    return 0;
  }
  RECT rc{};
  GetWindowRect(status_, &rc);
  const int height = rc.bottom - rc.top;
  return height > 0 ? height : MulDiv(22, dpi(), 96);
}

void WinPlatform::ensure_font() {
  destroy_font();
  int point_size = 11;
  int zoom = 100;
  std::wstring family = L"Consolas";
  if (app_) {
    if (app_->font_size() > 0) {
      point_size = app_->font_size();
    }
    if (app_->zoom() > 0) {
      zoom = app_->zoom();
    }
    const std::wstring from_app = utf8_to_wide(app_->font_family(), false);
    if (!from_app.empty()) {
      family = from_app;
    }
  }
  const int scaled = MulDiv(point_size, zoom, 100);
  const int height = -MulDiv(scaled > 0 ? scaled : 11, dpi(), 72);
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
      DEFAULT_PITCH | FF_DONTCARE,
      family.c_str());
  if (!font_) {
    font_ = reinterpret_cast<HFONT>(GetStockObject(ANSI_FIXED_FONT));
  }
  if (tab_ && font_) {
    SendMessageW(tab_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    layout();
  }
  line_number_digit_px_ = 0;
}

void WinPlatform::destroy_font() {
  if (font_ && font_ != GetStockObject(ANSI_FIXED_FONT)) {
    DeleteObject(font_);
  }
  font_ = nullptr;
  line_number_digit_px_ = 0;
}

std::vector<std::string> WinPlatform::startup_paths() const {
  return startup_paths_;
}

bool WinPlatform::show_page_setup() {
  PAGESETUPDLGW setup{};
  setup.lStructSize = sizeof(setup);
  setup.hwndOwner = hwnd_;
  setup.hDevMode = page_dev_mode_;
  setup.hDevNames = page_dev_names_;
  setup.Flags = PSD_MARGINS | PSD_INHUNDREDTHSOFMILLIMETERS;
  if (page_setup_ready_) {
    setup.rtMargin = page_margins_;
  } else {
    setup.rtMargin.left = kDefaultMarginHmm;
    setup.rtMargin.top = kDefaultMarginHmm;
    setup.rtMargin.right = kDefaultMarginHmm;
    setup.rtMargin.bottom = kDefaultMarginHmm;
  }
  if (!PageSetupDlgW(&setup)) {
    return false;
  }
  page_dev_mode_ = setup.hDevMode;
  page_dev_names_ = setup.hDevNames;
  page_margins_ = setup.rtMargin;
  page_setup_ready_ = true;
  return true;
}

HDC WinPlatform::create_printer_dc() {
  PRINTDLGW print{};
  print.lStructSize = sizeof(print);
  print.hwndOwner = hwnd_;
  print.hDevMode = page_dev_mode_;
  print.hDevNames = page_dev_names_;
  print.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE |
                PD_HIDEPRINTTOFILE;
  print.nCopies = 1;
  if (!PrintDlgW(&print)) {
    return nullptr;
  }
  page_dev_mode_ = print.hDevMode;
  page_dev_names_ = print.hDevNames;
  return print.hDC;
}

bool WinPlatform::print_document(App& app) {
  HDC hdc = create_printer_dc();
  if (!hdc) {
    return false;
  }

  const int dpi_x = GetDeviceCaps(hdc, LOGPIXELSX);
  const int dpi_y = GetDeviceCaps(hdc, LOGPIXELSY);
  const int horz_res = GetDeviceCaps(hdc, HORZRES);
  const int vert_res = GetDeviceCaps(hdc, VERTRES);
  const int phys_w = GetDeviceCaps(hdc, PHYSICALWIDTH);
  const int phys_h = GetDeviceCaps(hdc, PHYSICALHEIGHT);
  const int offset_x = GetDeviceCaps(hdc, PHYSICALOFFSETX);
  const int offset_y = GetDeviceCaps(hdc, PHYSICALOFFSETY);

  RECT margins = page_margins_;
  if (!page_setup_ready_) {
    margins.left = kDefaultMarginHmm;
    margins.top = kDefaultMarginHmm;
    margins.right = kDefaultMarginHmm;
    margins.bottom = kDefaultMarginHmm;
  }

  int left = margin_hmm_to_px(margins.left, dpi_x) - offset_x;
  int top = margin_hmm_to_px(margins.top, dpi_y) - offset_y;
  int right = horz_res - (margin_hmm_to_px(margins.right, dpi_x) - (phys_w - offset_x - horz_res));
  int bottom = vert_res - (margin_hmm_to_px(margins.bottom, dpi_y) - (phys_h - offset_y - vert_res));
  if (left < 0) {
    left = 0;
  }
  if (top < 0) {
    top = 0;
  }
  if (right > horz_res) {
    right = horz_res;
  }
  if (bottom > vert_res) {
    bottom = vert_res;
  }
  if (right <= left) {
    left = 0;
    right = horz_res;
  }
  if (bottom <= top) {
    top = 0;
    bottom = vert_res;
  }
  const int print_w = right - left;
  const int print_h = bottom - top;

  int point_size = app.font_size() > 0 ? app.font_size() : 11;
  std::wstring family = utf8_to_wide(app.font_family(), false);
  if (family.empty()) {
    family = L"Consolas";
  }
  HFONT font = CreateFontW(
      -MulDiv(point_size, dpi_y > 0 ? dpi_y : 96, 72),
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
      DEFAULT_PITCH | FF_DONTCARE,
      family.c_str());
  const bool font_owned = font != nullptr;
  if (!font) {
    font = reinterpret_cast<HFONT>(GetStockObject(ANSI_FIXED_FONT));
  }
  HFONT old_font = static_cast<HFONT>(SelectObject(hdc, font));
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(0, 0, 0));

  const int text_lh = line_height(hdc);
  const int tab_px = tab_width_px(hdc);

  DOCINFOW info{};
  info.cbSize = sizeof(info);
  std::wstring doc_name = utf8_to_wide(app.window_title(), false);
  if (doc_name.empty()) {
    doc_name = kTitle;
  }
  info.lpszDocName = doc_name.c_str();

  bool ok = StartDocW(hdc, &info) > 0;
  if (ok) {
    ok = StartPage(hdc) > 0;
  }

  int y = top;
  auto new_page = [&]() -> bool {
    if (EndPage(hdc) <= 0) {
      return false;
    }
    if (StartPage(hdc) <= 0) {
      return false;
    }
    y = top;
    return true;
  };

  if (ok && app.tab_count() > 0) {
    const int tab = app.active_tab();
    const Document& doc = app.document(tab);
    const TextView text = view_of(doc.text());
    walk_visual_lines(
        hdc,
        text,
        true,
        print_w > 8 ? print_w : 8,
        tab_px,
        text_lh,
        [&](int, std::size_t start, std::size_t end) {
          std::string filename;
          if (!parse_image_marker_range(*this, doc.sidecar_dir(), text, start, end, filename) ||
              doc.sidecar_dir().empty()) {
            return false;
          }
          return file_exists(sidecar_file_path(doc.sidecar_dir(), filename));
        },
        [&](int logical, std::size_t start, std::size_t end) {
          std::string filename;
          int stored = 0;
          if (!parse_image_marker_range(
                  *this, doc.sidecar_dir(), text, start, end, filename, &stored) ||
              doc.sidecar_dir().empty()) {
            return text_lh;
          }
          const std::string path = sidecar_file_path(doc.sidecar_dir(), filename);
          if (!file_exists(path)) {
            return text_lh;
          }
          int src_w = 0;
          int src_h = 0;
          if (!path.empty() && read_image_size(path, src_w, src_h) && src_w > 0 && src_h > 0) {
            if (stored <= 0) {
              stored = app.image_line_display_width(tab, logical);
            }
            int dst_w = stored > 0 ? stored : src_w;
            int dst_h = scaled_image_height(src_w, src_h, dst_w);
            if (dst_w > print_w) {
              dst_h = static_cast<int>((static_cast<long long>(dst_h) * print_w + dst_w / 2) / dst_w);
              dst_w = print_w;
              if (dst_h < 1) {
                dst_h = 1;
              }
            }
            if (dst_h > print_h && dst_h > 0) {
              dst_w = static_cast<int>((static_cast<long long>(dst_w) * print_h + dst_h / 2) / dst_h);
              dst_h = print_h;
              if (dst_w < 1) {
                dst_w = 1;
              }
            }
            (void)dst_w;
            return dst_h;
          }
          const int placeholder = text_lh * 2;
          return placeholder > text_lh ? placeholder : text_lh;
        },
        [&](const VisualLine& line) {
          if (!ok) {
            return false;
          }
          if (y > top && y + line.height > bottom) {
            if (!new_page()) {
              ok = false;
              return false;
            }
          }
          if (line.image) {
            std::string filename;
            int stored = 0;
            std::string path;
            if (parse_image_marker_range(
                    *this, doc.sidecar_dir(), text, line.start, line.end, filename, &stored) &&
                !doc.sidecar_dir().empty()) {
              path = sidecar_file_path(doc.sidecar_dir(), filename);
            }
            if (stored <= 0) {
              stored = app.image_line_display_width(tab, line.logical_line);
            }
            int src_w = 0;
            int src_h = 0;
            int dst_w = print_w;
            if (!path.empty() && read_image_size(path, src_w, src_h) && src_w > 0 && src_h > 0) {
              dst_w = stored > 0 ? stored : src_w;
              int dst_h = scaled_image_height(src_w, src_h, dst_w);
              if (dst_w > print_w) {
                dst_h = static_cast<int>((static_cast<long long>(dst_h) * print_w + dst_w / 2) / dst_w);
                dst_w = print_w;
                if (dst_h < 1) {
                  dst_h = 1;
                }
              }
              if (dst_h > print_h && dst_h > 0) {
                dst_w = static_cast<int>((static_cast<long long>(dst_w) * print_h + dst_h / 2) / dst_h);
                if (dst_w < 1) {
                  dst_w = 1;
                }
              }
            }
            ScaledBitmap bitmap;
            if (!path.empty() && decode_image_scaled(path, dst_w > 0 ? dst_w : print_w, bitmap) &&
                !bitmap.bgra.empty()) {
              blit_bgra(hdc, left, y, bitmap);
              bitmap = {};
            } else {
              RECT box{left, y, right, y + line.height};
              const std::string name = path_file_name(path);
              const std::wstring wide = utf8_to_wide(name.empty() ? "image" : name, false);
              DrawTextW(
                  hdc,
                  wide.c_str(),
                  static_cast<int>(wide.size()),
                  &box,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
          } else {
            draw_range_text(hdc, text, line.start, line.end, left, y, tab_px, RGB(0, 0, 0));
          }
          y += line.height;
          return true;
        });
  }

  if (ok) {
    ok = EndPage(hdc) > 0;
  }
  if (ok) {
    ok = EndDoc(hdc) > 0;
  } else {
    AbortDoc(hdc);
  }

  if (old_font) {
    SelectObject(hdc, old_font);
  }
  if (font_owned) {
    DeleteObject(font);
  }
  DeleteDC(hdc);
  if (!ok) {
    show_error("Could not print the note.");
  }
  return ok;
}

int WinPlatform::run(App& app) {
  app_ = &app;

  INITCOMMONCONTROLSEX icc{};
  icc.dwSize = sizeof(icc);
  icc.dwICC = ICC_TAB_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
  InitCommonControlsEx(&icc);

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
  wc.lpfnWndProc = window_proc;
  wc.hInstance = instance_;
  wc.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_BARENOTES));
  wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  wc.lpszClassName = kClassName;
  wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAINMENU);
  wc.hIconSm = reinterpret_cast<HICON>(LoadImageW(
      instance_,
      MAKEINTRESOURCEW(IDI_BARENOTES),
      IMAGE_ICON,
      GetSystemMetrics(SM_CXSMICON),
      GetSystemMetrics(SM_CYSMICON),
      0));
  if (!RegisterClassExW(&wc)) {
    return 1;
  }

  accel_ = LoadAcceleratorsW(instance_, MAKEINTRESOURCEW(IDR_MAINACCEL));
  find_msg_ = RegisterWindowMessageW(FINDMSGSTRINGW);

  int create_x = CW_USEDEFAULT;
  int create_y = CW_USEDEFAULT;
  int create_w = 800;
  int create_h = 600;
  const bool restore_placement = app_->window_placement_valid();
  if (restore_placement) {
    create_x = app_->window_x();
    create_y = app_->window_y();
    create_w = app_->window_width();
    create_h = app_->window_height();
    clamp_saved_placement(create_x, create_y, create_w, create_h);
  }

  HWND hwnd = CreateWindowExW(
      0,
      kClassName,
      kTitle,
      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VSCROLL | WS_HSCROLL,
      create_x,
      create_y,
      create_w,
      create_h,
      nullptr,
      nullptr,
      instance_,
      this);
  if (!hwnd) {
    return 1;
  }

  if (restore_placement) {
    last_non_minimized_maximized_ = app_->window_maximized();
    apply_saved_window_placement(
        create_x, create_y, create_w, create_h, app_->window_maximized());
  }

  int show = show_command_;
  if (restore_placement && app_->window_maximized() && !show_command_minimizes(show_command_)) {
    show = SW_SHOWMAXIMIZED;
  }
  ShowWindow(hwnd, show);
  window_shown_ = true;
  UpdateWindow(hwnd);
  SetFocus(hwnd);
  restore_visible_session();
  UpdateWindow(hwnd);
  update_window_title();
  sync_tabs();
  update_status();
  update_scrollbars();
  update_system_caret();
  invalidate_editor();
  cleanup_update_leftovers();
  start_update_check(false);

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (find_dlg_ && IsDialogMessageW(find_dlg_, &msg)) {
      continue;
    }
    if (replace_dlg_ && IsDialogMessageW(replace_dlg_, &msg)) {
      continue;
    }
    if (!accel_ || !TranslateAcceleratorW(hwnd_, accel_, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  hwnd_ = nullptr;
  tab_ = nullptr;
  status_ = nullptr;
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

INT_PTR CALLBACK WinPlatform::goto_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_INITDIALOG: {
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, lparam);
      const int line = static_cast<int>(lparam);
      SetDlgItemInt(hwnd, IDC_GOTO_EDIT, line > 0 ? static_cast<UINT>(line) : 1, FALSE);
      SendDlgItemMessageW(hwnd, IDC_GOTO_EDIT, EM_SETSEL, 0, -1);
      return TRUE;
    }
    case WM_COMMAND:
      if (LOWORD(wparam) == IDOK) {
        BOOL translated = FALSE;
        const UINT line = GetDlgItemInt(hwnd, IDC_GOTO_EDIT, &translated, FALSE);
        if (!translated || line == 0) {
          MessageBoxW(hwnd, L"Enter a line number.", L"BareNotes", MB_OK | MB_ICONINFORMATION);
          return TRUE;
        }
        EndDialog(hwnd, static_cast<INT_PTR>(line));
        return TRUE;
      }
      if (LOWORD(wparam) == IDCANCEL) {
        EndDialog(hwnd, 0);
        return TRUE;
      }
      break;
    default:
      break;
  }
  return FALSE;
}

RECT WinPlatform::editor_rect() const {
  RECT client{};
  if (hwnd_) {
    GetClientRect(hwnd_, &client);
  }
  client.top += tab_bar_height();
  client.bottom -= status_bar_height();
  if (client.bottom < client.top) {
    client.bottom = client.top;
  }
  return client;
}

int WinPlatform::line_height(HDC hdc) const {
  TEXTMETRICW tm{};
  GetTextMetricsW(hdc, &tm);
  return tm.tmHeight > 0 ? tm.tmHeight : MulDiv(16, dpi(), 96);
}

int WinPlatform::wrap_width() const {
  const RECT editor = editor_rect();
  const int pad = MulDiv(kPadX96, dpi(), 96);
  const int width = editor.right - editor.left - line_number_gutter_width() - pad * 2;
  return width > 8 ? width : 8;
}

int WinPlatform::line_number_digit_width() const {
  if (line_number_digit_px_ > 0) {
    return line_number_digit_px_;
  }
  int digit_px = MulDiv(8, dpi(), 96);
  if (hwnd_) {
    HDC hdc = GetDC(hwnd_);
    HFONT old = nullptr;
    if (font_) {
      old = static_cast<HFONT>(SelectObject(hdc, font_));
    }
    SIZE size{};
    for (wchar_t digit = L'0'; digit <= L'9'; ++digit) {
      GetTextExtentPoint32W(hdc, &digit, 1, &size);
      if (size.cx > digit_px) {
        digit_px = size.cx;
      }
    }
    if (old) {
      SelectObject(hdc, old);
    }
    ReleaseDC(hwnd_, hdc);
  }
  line_number_digit_px_ = digit_px > 0 ? digit_px : 1;
  return line_number_digit_px_;
}

int WinPlatform::line_number_gutter_width() const {
  if (!app_ || !app_->line_numbers()) {
    return 0;
  }
  int lines = 1;
  if (layout_tab_ == app_->active_tab() && !line_starts_.empty()) {
    lines = static_cast<int>(line_starts_.size());
  }
  int digits = decimal_digit_count(lines);
  if (digits < kMinLineNumberDigits) {
    digits = kMinLineNumberDigits;
  }
  const int pad = MulDiv(kPadX96, dpi(), 96);
  return digits * line_number_digit_width() + pad * 2;
}

int WinPlatform::text_origin_x() const {
  const RECT editor = editor_rect();
  const int pad = MulDiv(kPadX96, dpi(), 96);
  return editor.left + line_number_gutter_width() + pad;
}

bool WinPlatform::gutter_contains_x(int x) const {
  const int gutter = line_number_gutter_width();
  if (gutter <= 0) {
    return false;
  }
  return x < editor_rect().left + gutter;
}

std::size_t WinPlatform::gutter_line_start(int y) {
  if (!app_ || app_->tab_count() <= 0) {
    return 0;
  }
  ensure_layout();
  const RECT editor = editor_rect();
  const int pad_y = MulDiv(kPadY96, dpi(), 96);
  const int doc_y = y - editor.top - pad_y + scroll_y_;
  int logical = 1;
  for (int i = 0; i < static_cast<int>(line_ys_.size()); ++i) {
    logical = i + 1;
    const int top = line_ys_[static_cast<std::size_t>(i)];
    const int height = i < static_cast<int>(line_heights_.size())
                           ? line_heights_[static_cast<std::size_t>(i)]
                           : 0;
    if (top + height > doc_y) {
      break;
    }
  }
  if (logical < 1) {
    logical = 1;
  }
  if (logical > static_cast<int>(line_starts_.size())) {
    return view_of(app_->active_document().text()).size();
  }
  return line_starts_[static_cast<std::size_t>(logical - 1)];
}

bool WinPlatform::editor_focused() const {
  return hwnd_ && GetFocus() == hwnd_;
}

bool WinPlatform::range_is_image(std::size_t start, std::size_t end, std::string* filename) const {
  if (!app_ || app_->tab_count() <= 0) {
    return false;
  }
  const Document& doc = app_->active_document();
  const TextView text = view_of(doc.text());
  std::string name;
  if (!parse_image_marker_range(*this, doc.sidecar_dir(), text, start, end, name)) {
    return false;
  }
  if (doc.sidecar_dir().empty()) {
    return false;
  }
  if (!file_exists(sidecar_file_path(doc.sidecar_dir(), name))) {
    return false;
  }
  if (filename) {
    *filename = std::move(name);
  }
  return true;
}

bool WinPlatform::image_unit_at(
    std::size_t pos,
    std::size_t& start,
    std::size_t& marker_end,
    std::size_t& select_end) {
  start = 0;
  marker_end = 0;
  select_end = 0;
  if (!app_ || app_->tab_count() <= 0) {
    return false;
  }
  const TextView text = view_of(app_->active_document().text());
  if (pos > text.size()) {
    pos = text.size();
  }
  ensure_layout();
  const int logical = layout_logical_line_at(pos);
  logical_line_bounds(logical, start, marker_end);
  if (!range_is_image(start, marker_end, nullptr)) {
    return false;
  }
  select_end = marker_end;
  if (marker_end < text.size() && text.at(marker_end) == '\n') {
    select_end = marker_end + 1;
  }
  return pos >= start && pos <= marker_end;
}

int WinPlatform::image_display_width(std::size_t start, std::size_t end) const {
  const int content_w = wrap_width();
  std::string filename;
  if (!range_is_image(start, end, &filename)) {
    return content_w;
  }
  const Document& doc = app_->active_document();
  const std::string path = sidecar_file_path(doc.sidecar_dir(), filename);
  int src_w = 0;
  int src_h = 0;
  if (path.empty() || !read_image_size(path, src_w, src_h) || src_w < 1 || src_h < 1) {
    return content_w;
  }
  int stored = 0;
  const int logical = layout_logical_line_at(start);
  if (resizing_image_ && logical == resize_line_ && resize_preview_width_ > 0) {
    stored = resize_preview_width_;
  } else if (app_) {
    stored = app_->image_line_display_width(app_->active_tab(), logical);
  }
  return shown_image_width(stored, src_w, content_w);
}

bool WinPlatform::image_line_selected(std::size_t start, std::size_t marker_end) const {
  if (!app_ || app_->tab_count() <= 0) {
    return false;
  }
  const Document& doc = app_->active_document();
  return doc.has_selection() && doc.selection_begin() <= start && doc.selection_end() >= marker_end;
}

bool WinPlatform::image_client_rect(int logical_line, ImageRect& rect) {
  rect = {};
  if (!hwnd_ || !app_ || app_->tab_count() <= 0 || logical_line < 1) {
    return false;
  }
  ensure_layout();
  if (logical_line > static_cast<int>(line_starts_.size()) ||
      logical_line > static_cast<int>(line_ys_.size())) {
    return false;
  }
  std::size_t start = 0;
  std::size_t end = 0;
  logical_line_bounds(logical_line, start, end);
  if (!range_is_image(start, end, nullptr)) {
    return false;
  }
  const RECT editor = editor_rect();
  const int pad_y = MulDiv(kPadY96, dpi(), 96);
  const int lh = layout_line_height_ > 0 ? layout_line_height_ : 16;
  rect.x = text_origin_x() - scroll_x_;
  rect.y = editor.top + pad_y + line_ys_[static_cast<std::size_t>(logical_line - 1)] - scroll_y_;
  rect.w = image_display_width(start, end);
  rect.h = range_line_height(start, end, lh);
  return rect.w > 0 && rect.h > 0;
}

bool WinPlatform::hit_selected_image_handle(
    int x,
    int y,
    ImageHandle& handle,
    int& logical_line,
    ImageRect& rect) {
  handle = ImageHandle::None;
  logical_line = 0;
  rect = {};
  if (!app_ || app_->tab_count() <= 0) {
    return false;
  }
  ensure_layout();
  const int count = static_cast<int>(line_starts_.size());
  for (int line = 1; line <= count; ++line) {
    std::size_t start = 0;
    std::size_t end = 0;
    logical_line_bounds(line, start, end);
    if (!range_is_image(start, end, nullptr) || !image_line_selected(start, end)) {
      continue;
    }
    ImageRect image{};
    if (!image_client_rect(line, image)) {
      continue;
    }
    const ImageHandle hit = hit_image_handle(image, x, y, dpi());
    if (hit != ImageHandle::None) {
      handle = hit;
      logical_line = line;
      rect = image;
      return true;
    }
  }
  return false;
}

bool WinPlatform::begin_image_resize(int x, int y) {
  ImageHandle handle = ImageHandle::None;
  int logical = 0;
  ImageRect rect{};
  if (!hit_selected_image_handle(x, y, handle, logical, rect)) {
    return false;
  }
  std::size_t start = 0;
  std::size_t end = 0;
  logical_line_bounds(logical, start, end);
  std::string filename;
  if (!range_is_image(start, end, &filename)) {
    return false;
  }
  const std::string path = sidecar_file_path(app_->active_document().sidecar_dir(), filename);
  int src_w = 0;
  int src_h = 0;
  if (path.empty() || !read_image_size(path, src_w, src_h) || src_w < 1 || src_h < 1) {
    return false;
  }
  resizing_image_ = true;
  resize_line_ = logical;
  resize_handle_ = handle;
  resize_start_rect_ = rect;
  resize_natural_w_ = src_w;
  resize_natural_h_ = src_h;
  resize_start_width_ = image_display_width(start, end);
  resize_preview_width_ = resize_start_width_;
  dragging_ = true;
  dragging_image_ = false;
  return true;
}

void WinPlatform::update_image_resize(int x, int y) {
  if (!resizing_image_) {
    return;
  }
  ensure_layout();
  const int content_w = wrap_width();
  int max_width = content_w > 0 ? content_w : 1;
  int min_width = kMinImageDisplayWidth;
  if (resize_natural_w_ > 0 && resize_natural_w_ < min_width) {
    min_width = resize_natural_w_;
  }
  if (min_width > max_width) {
    min_width = max_width;
  }
  const int preview = preview_width_for_handle(
      resize_handle_,
      resize_start_rect_,
      x,
      y,
      resize_natural_w_,
      resize_natural_h_,
      min_width,
      max_width);
  if (preview == resize_preview_width_) {
    return;
  }
  resize_preview_width_ = preview;
  invalidate_layout();
  invalidate_editor();
}

void WinPlatform::finish_image_resize(bool commit) {
  if (!resizing_image_) {
    return;
  }
  const int line = resize_line_;
  const int preview = resize_preview_width_;
  const int start_width = resize_start_width_;
  resizing_image_ = false;
  resize_line_ = 0;
  resize_handle_ = ImageHandle::None;
  resize_preview_width_ = 0;
  resize_start_width_ = 0;
  resize_natural_w_ = 0;
  resize_natural_h_ = 0;
  resize_start_rect_ = {};
  dragging_ = false;
  if (hwnd_) {
    ReleaseCapture();
  }
  if (commit && app_ && preview > 0 && preview != start_width) {
    app_->set_image_display_width(line, preview);
    after_edit();
    std::size_t start = 0;
    std::size_t marker_end = 0;
    logical_line_bounds(line, start, marker_end);
    std::size_t select_end = marker_end;
    const TextView text = view_of(app_->active_document().text());
    if (marker_end < text.size() && text.at(marker_end) == '\n') {
      select_end = marker_end + 1;
    }
    select_image_unit(start, select_end);
    after_caret();
    return;
  }
  invalidate_layout();
  update_scrollbars();
  invalidate_editor();
}

void WinPlatform::cancel_image_resize() {
  finish_image_resize(false);
}

std::size_t WinPlatform::snap_image_hit(int doc_x, std::size_t start, std::size_t end) const {
  const int width = image_display_width(start, end);
  if (doc_x < width / 2) {
    return start;
  }
  return end;
}

void WinPlatform::select_image_unit(std::size_t start, std::size_t select_end) {
  if (!app_) {
    return;
  }
  app_->set_caret(start, false);
  app_->set_caret(select_end, true);
}

bool WinPlatform::image_unit_before(
    std::size_t pos,
    std::size_t& start,
    std::size_t& marker_end,
    std::size_t& select_end) {
  start = 0;
  marker_end = 0;
  select_end = 0;
  if (!app_ || app_->tab_count() <= 0 || pos == 0) {
    return false;
  }
  const TextView text = view_of(app_->active_document().text());
  if (pos > text.size() || text.at(pos - 1) != '\n') {
    return false;
  }
  if (!image_unit_at(pos - 1, start, marker_end, select_end)) {
    return false;
  }
  return pos == select_end;
}

void WinPlatform::expand_image_selection() {
  if (!app_ || app_->tab_count() <= 0) {
    return;
  }
  const Document& doc = app_->active_document();
  if (!doc.has_selection()) {
    return;
  }
  const TextView text = view_of(doc.text());
  const std::size_t caret = doc.caret();
  const std::size_t anchor = doc.anchor();
  std::size_t begin = doc.selection_begin();
  std::size_t end = doc.selection_end();
  const std::size_t old_begin = begin;
  const std::size_t old_end = end;
  ensure_layout();
  const int first = layout_logical_line_at(begin);
  const int last = layout_logical_line_at(end > begin ? end - 1 : begin);
  for (int line = first; line <= last; ++line) {
    std::size_t start = 0;
    std::size_t marker_end = 0;
    logical_line_bounds(line, start, marker_end);
    if (!range_is_image(start, marker_end, nullptr)) {
      continue;
    }
    std::size_t unit_end = marker_end;
    if (marker_end < text.size() && text.at(marker_end) == '\n') {
      unit_end = marker_end + 1;
    }
    const bool overlaps = begin < unit_end && end > start;
    const bool covers = begin <= start && end >= unit_end;
    if (overlaps && !covers) {
      if (begin > start) {
        begin = start;
      }
      if (end < unit_end) {
        end = unit_end;
      }
    }
  }
  if (begin == old_begin && end == old_end) {
    return;
  }
  if (caret >= anchor) {
    app_->set_caret(begin, false);
    app_->set_caret(end, true);
  } else {
    app_->set_caret(end, false);
    app_->set_caret(begin, true);
  }
}

void WinPlatform::include_image_hit(std::size_t pos) {
  if (!app_) {
    return;
  }
  std::size_t start = 0;
  std::size_t marker_end = 0;
  std::size_t select_end = 0;
  if (image_unit_at(pos, start, marker_end, select_end)) {
    const std::size_t anchor = app_->active_document().anchor();
    if (anchor <= start) {
      app_->set_caret(select_end, true);
    } else {
      app_->set_caret(start, true);
    }
  }
  expand_image_selection();
}

void WinPlatform::apply_find_image_unit(bool keep_marker) {
  if (keep_marker || !app_ || app_->tab_count() <= 0) {
    return;
  }
  const Document& doc = app_->active_document();
  if (!doc.has_selection()) {
    return;
  }
  std::size_t start = 0;
  std::size_t marker_end = 0;
  std::size_t select_end = 0;
  const std::size_t begin = doc.selection_begin();
  if (image_unit_at(begin, start, marker_end, select_end)) {
    select_image_unit(start, select_end);
    return;
  }
  const std::size_t end = doc.selection_end();
  if (end > begin && image_unit_at(end - 1, start, marker_end, select_end) && end <= select_end) {
    select_image_unit(start, select_end);
  }
}

bool WinPlatform::image_selection_hides_caret() {
  if (!app_ || app_->tab_count() <= 0) {
    return false;
  }
  const Document& doc = app_->active_document();
  if (!doc.has_selection()) {
    return false;
  }
  const TextView text = view_of(doc.text());
  const std::size_t sel_begin = doc.selection_begin();
  const std::size_t sel_end = doc.selection_end();
  const std::size_t caret = doc.caret();
  ensure_layout();
  const int count = static_cast<int>(line_starts_.size());
  for (int i = 0; i < count; ++i) {
    std::size_t start = 0;
    std::size_t end = 0;
    logical_line_bounds(i + 1, start, end);
    if (end < sel_begin || start > sel_end) {
      continue;
    }
    if (!range_is_image(start, end, nullptr) || sel_begin > start || sel_end < end) {
      continue;
    }
    std::size_t unit_end = end;
    if (end < text.size() && text.at(end) == '\n') {
      unit_end = end + 1;
    }
    if (caret >= start && caret <= unit_end) {
      return true;
    }
  }
  return false;
}

int WinPlatform::range_line_height(std::size_t start, std::size_t end, int text_lh) {
  std::string filename;
  if (!range_is_image(start, end, &filename)) {
    return text_lh;
  }
  const Document& doc = app_->active_document();
  std::string path = doc.sidecar_dir();
  if (!path.empty() && path.back() != '\\' && path.back() != '/') {
    path.push_back('\\');
  }
  path += filename;
  int src_w = 0;
  int src_h = 0;
  if (!path.empty() && read_image_size(path, src_w, src_h) && src_w > 0 && src_h > 0) {
    const int dst_w = image_display_width(start, end);
    return scaled_image_height(src_w, src_h, dst_w);
  }
  const int placeholder = text_lh * 2;
  return placeholder > text_lh ? placeholder : text_lh;
}

void WinPlatform::logical_line_bounds(int logical_line, std::size_t& start, std::size_t& end) {
  start = 0;
  end = 0;
  if (!app_ || app_->tab_count() <= 0 || logical_line < 1) {
    return;
  }
  ensure_layout();
  if (logical_line > static_cast<int>(line_starts_.size())) {
    const TextView text = view_of(app_->active_document().text());
    start = text.size();
    end = text.size();
    return;
  }
  start = line_starts_[static_cast<std::size_t>(logical_line - 1)];
  if (logical_line < static_cast<int>(line_starts_.size())) {
    end = line_starts_[static_cast<std::size_t>(logical_line)] - 1;
  } else {
    end = view_of(app_->active_document().text()).size();
  }
}

int WinPlatform::layout_logical_line_at(std::size_t pos) const {
  if (line_starts_.empty()) {
    return 1;
  }
  int lo = 0;
  int hi = static_cast<int>(line_starts_.size()) - 1;
  while (lo < hi) {
    const int mid = (lo + hi + 1) / 2;
    if (line_starts_[static_cast<std::size_t>(mid)] <= pos) {
      lo = mid;
    } else {
      hi = mid - 1;
    }
  }
  return lo + 1;
}

int WinPlatform::logical_line_at(std::size_t pos) {
  ensure_layout();
  return layout_logical_line_at(pos);
}

bool WinPlatform::logical_line_is_image(int logical_line) {
  std::size_t start = 0;
  std::size_t end = 0;
  logical_line_bounds(logical_line, start, end);
  return range_is_image(start, end, nullptr);
}

int WinPlatform::logical_line_height(int logical_line, int text_lh) {
  std::size_t start = 0;
  std::size_t end = 0;
  logical_line_bounds(logical_line, start, end);
  return range_line_height(start, end, text_lh);
}

void WinPlatform::invalidate_layout() {
  layout_valid_ = false;
}

void WinPlatform::rebuild_layout_ys() {
  int y = 0;
  const int count = static_cast<int>(line_heights_.size());
  line_ys_.resize(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    line_ys_[static_cast<std::size_t>(i)] = y;
    y += line_heights_[static_cast<std::size_t>(i)];
  }
  const int lh = layout_line_height_ > 0 ? layout_line_height_ : 1;
  if (y < lh) {
    y = lh;
  }
  const int pad_y = MulDiv(kPadY96, dpi(), 96);
  const int pad_x = MulDiv(kPadX96, dpi(), 96);
  const RECT editor = editor_rect();
  content_h_ = y + pad_y * 2;
  content_w_ = layout_wrap_ ? (editor.right - editor.left)
                            : max_line_width_ + pad_x * 2 + line_number_gutter_width();
}

void WinPlatform::invalidate_editor() {
  if (!hwnd_) {
    return;
  }
  const RECT editor = editor_rect();
  InvalidateRect(hwnd_, &editor, FALSE);
}

void WinPlatform::schedule_session_flush() {
  session_flush_pending_ = true;
  if (hwnd_) {
    SetTimer(hwnd_, kSessionTimerId, kSessionIdleMs, nullptr);
  }
}

void WinPlatform::apply_saved_window_placement(
    int x, int y, int width, int height, bool maximized) {
  if (!hwnd_) {
    return;
  }
  RECT normal{x, y, x + width, y + height};
  screen_rect_to_workspace(normal);
  WINDOWPLACEMENT placement{};
  placement.length = sizeof(placement);
  placement.rcNormalPosition = normal;
  if (show_command_minimizes(show_command_)) {
    placement.showCmd = SW_SHOWMINIMIZED;
    if (maximized) {
      placement.flags |= WPF_RESTORETOMAXIMIZED;
    }
  } else if (maximized) {
    placement.showCmd = SW_SHOWMAXIMIZED;
  } else {
    placement.showCmd = SW_SHOWNORMAL;
  }
  SetWindowPlacement(hwnd_, &placement);
}

void WinPlatform::remember_window_placement() {
  if (!hwnd_ || !app_) {
    return;
  }
  WINDOWPLACEMENT placement{};
  placement.length = sizeof(placement);
  if (!GetWindowPlacement(hwnd_, &placement)) {
    return;
  }
  RECT normal = placement.rcNormalPosition;
  workspace_rect_to_screen(normal);
  const int width = normal.right - normal.left;
  const int height = normal.bottom - normal.top;
  if (width < 1 || height < 1) {
    return;
  }
  const bool iconic =
      placement.showCmd == SW_SHOWMINIMIZED || IsIconic(hwnd_) != FALSE;
  bool maximized = last_non_minimized_maximized_;
  if (!iconic) {
    maximized = placement.showCmd == SW_SHOWMAXIMIZED || IsZoomed(hwnd_) != FALSE;
    last_non_minimized_maximized_ = maximized;
  }
  app_->set_window_placement(normal.left, normal.top, width, height, maximized);
  schedule_session_flush();
}

int WinPlatform::measure_layout_line(
    HDC hdc,
    std::size_t start,
    std::size_t end,
    bool wrap,
    int wrap_w,
    int tab_px,
    int lh,
    int* width_out) {
  const TextView text = view_of(app_->active_document().text());
  const bool image = range_is_image(start, end, nullptr);
  int height = image ? range_line_height(start, end, lh) : lh;
  if (wrap && !image) {
    height = 0;
    std::size_t vis = start;
    for (;;) {
      const std::size_t vis_end = wrap_line_end(hdc, text, vis, end, wrap_w, tab_px);
      height += lh;
      if (vis_end >= end) {
        break;
      }
      vis = vis_end;
    }
    if (height < lh) {
      height = lh;
    }
  } else if (!wrap) {
    int width = image ? image_display_width(start, end) : measure_range(hdc, text, start, end, tab_px);
    if (width_out) {
      *width_out = width;
    }
  }
  return height;
}

void WinPlatform::ensure_layout() {
  if (!hwnd_ || !app_ || app_->tab_count() <= 0) {
    line_starts_.clear();
    line_heights_.clear();
    line_ys_.clear();
    line_metrics_ok_.clear();
    content_h_ = 0;
    content_w_ = 0;
    max_line_width_ = 0;
    layout_valid_ = false;
    return;
  }

  HDC hdc = GetDC(hwnd_);
  HFONT old = nullptr;
  if (font_) {
    old = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  const int lh = line_height(hdc);
  const int wrap_w = wrap_width();
  const bool wrap = app_->wrap();
  const bool line_numbers = app_->line_numbers();
  const Document& doc = app_->active_document();
  const TextView text = view_of(doc.text());
  const int tab = app_->active_tab();
  if (layout_wrap_width_ > 0 && layout_wrap_width_ != wrap_w) {
    drop_image_cache();
  }
  const bool same_metrics = layout_tab_ == tab && layout_wrap_ == wrap &&
                            layout_line_numbers_ == line_numbers && layout_wrap_width_ == wrap_w &&
                            layout_line_height_ == lh;
  if (layout_valid_ && same_metrics && layout_text_size_ == text.size()) {
    if (old) {
      SelectObject(hdc, old);
    }
    ReleaseDC(hwnd_, hdc);
    refine_visible_metrics();
    return;
  }

  const std::vector<std::size_t> old_starts = line_starts_;
  const std::vector<int> old_heights = line_heights_;
  const std::vector<char> old_ok = line_metrics_ok_;
  const std::size_t old_text_size = layout_text_size_;
  const bool reuse_ok =
      layout_reuse_heights_ && same_metrics && layout_tab_ == tab && old_text_size != text.size();
  layout_reuse_heights_ = false;

  line_starts_.clear();
  line_heights_.clear();
  line_ys_.clear();
  line_metrics_ok_.clear();
  line_starts_.push_back(0);
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text.at(i) == '\n') {
      line_starts_.push_back(i + 1);
    }
  }

  const int space_px = space_width(hdc);
  const int count = static_cast<int>(line_starts_.size());
  const int caret_line = layout_logical_line_at(doc.caret());
  line_heights_.reserve(static_cast<std::size_t>(count));
  line_metrics_ok_.reserve(static_cast<std::size_t>(count));
  int max_width = reuse_ok ? max_line_width_ : 0;
  for (int line = 1; line <= count; ++line) {
    const std::size_t start = line_starts_[static_cast<std::size_t>(line - 1)];
    const std::size_t end =
        line < count ? line_starts_[static_cast<std::size_t>(line)] - 1 : text.size();
    const std::size_t bytes = end > start ? end - start : 0;
    int height = lh;
    char measured = 0;
    const int old_index = line - 1;
    if (reuse_ok && wrap && old_index < static_cast<int>(old_starts.size()) &&
        old_index < static_cast<int>(old_heights.size()) &&
        old_index < static_cast<int>(old_ok.size()) && old_ok[static_cast<std::size_t>(old_index)] &&
        old_starts[static_cast<std::size_t>(old_index)] == start) {
      const std::size_t old_end = old_index + 1 < static_cast<int>(old_starts.size())
                                      ? old_starts[static_cast<std::size_t>(old_index + 1)] - 1
                                      : old_text_size;
      if (old_end == end && line != caret_line) {
        height = old_heights[static_cast<std::size_t>(old_index)];
        measured = 1;
      }
    }
    if (!measured) {
      height = wrap ? estimate_wrap_height(bytes, wrap_w, space_px, lh) : lh;
      if (!wrap) {
        const int width = estimate_text_width(bytes, space_px);
        if (width > max_width) {
          max_width = width;
        }
      }
    }
    line_heights_.push_back(height);
    line_metrics_ok_.push_back(measured);
  }

  max_line_width_ = max_width;
  layout_tab_ = tab;
  layout_text_size_ = text.size();
  layout_wrap_ = wrap;
  layout_line_numbers_ = line_numbers;
  layout_wrap_width_ = wrap_w;
  layout_line_height_ = lh;
  layout_valid_ = true;

  const int wrap_w_after = wrap_width();
  if (wrap_w_after != wrap_w) {
    drop_image_cache();
    layout_wrap_width_ = wrap_w_after;
    max_width = 0;
    for (int line = 1; line <= count; ++line) {
      const std::size_t start = line_starts_[static_cast<std::size_t>(line - 1)];
      const std::size_t end =
          line < count ? line_starts_[static_cast<std::size_t>(line)] - 1 : text.size();
      const std::size_t bytes = end > start ? end - start : 0;
      int height = wrap ? estimate_wrap_height(bytes, wrap_w_after, space_px, lh) : lh;
      if (!wrap) {
        const int width = estimate_text_width(bytes, space_px);
        if (width > max_width) {
          max_width = width;
        }
      }
      line_heights_[static_cast<std::size_t>(line - 1)] = height;
      line_metrics_ok_[static_cast<std::size_t>(line - 1)] = 0;
    }
    max_line_width_ = max_width;
  }

  rebuild_layout_ys();

  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(hwnd_, hdc);
  refine_visible_metrics();
}

void WinPlatform::refine_visible_metrics() {
  if (!hwnd_ || !app_ || app_->tab_count() <= 0 || !layout_valid_) {
    return;
  }
  HDC hdc = GetDC(hwnd_);
  HFONT old = nullptr;
  if (font_) {
    old = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  const int lh = layout_line_height_ > 0 ? layout_line_height_ : line_height(hdc);
  const int tab_px = tab_width_px(hdc);
  const int wrap_w = layout_wrap_width_;
  const bool wrap = layout_wrap_;
  const TextView text = view_of(app_->active_document().text());
  const int count = static_cast<int>(line_starts_.size());
  const int caret_line = layout_logical_line_at(app_->active_document().caret());
  const RECT editor = editor_rect();
  const int page = editor.bottom - editor.top;
  const int vis_top = scroll_y_ > page ? scroll_y_ - page : 0;
  const int vis_bot = scroll_y_ + page + page;
  for (int pass = 0; pass < 8; ++pass) {
    bool changed = false;
    for (int line = 1; line <= count; ++line) {
      const int index = line - 1;
      if (index >= static_cast<int>(line_metrics_ok_.size()) ||
          line_metrics_ok_[static_cast<std::size_t>(index)]) {
        continue;
      }
      const int y =
          index < static_cast<int>(line_ys_.size()) ? line_ys_[static_cast<std::size_t>(index)] : 0;
      const int height = index < static_cast<int>(line_heights_.size())
                             ? line_heights_[static_cast<std::size_t>(index)]
                             : lh;
      const bool visible = y + height > vis_top && y < vis_bot;
      if (!visible && line != caret_line) {
        continue;
      }
      const std::size_t start = line_starts_[static_cast<std::size_t>(index)];
      const std::size_t end =
          line < count ? line_starts_[static_cast<std::size_t>(line)] - 1 : text.size();
      int width = 0;
      const int measured_h =
          measure_layout_line(hdc, start, end, wrap, wrap_w, tab_px, lh, wrap ? nullptr : &width);
      if (!wrap && width > max_line_width_) {
        max_line_width_ = width;
        changed = true;
      }
      if (measured_h != height) {
        changed = true;
      }
      line_heights_[static_cast<std::size_t>(index)] = measured_h;
      line_metrics_ok_[static_cast<std::size_t>(index)] = 1;
    }
    if (!changed) {
      break;
    }
    rebuild_layout_ys();
  }
  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(hwnd_, hdc);
}

void WinPlatform::drop_image_cache() {
  image_cache_.clear();
  image_cache_tab_ = -1;
}

void WinPlatform::prune_image_cache(const std::vector<std::string>& keep_paths) {
  if (!app_ || image_cache_tab_ != app_->active_tab()) {
    drop_image_cache();
    return;
  }
  std::vector<ImageCacheEntry> kept;
  kept.reserve(image_cache_.size());
  for (ImageCacheEntry& entry : image_cache_) {
    bool keep = false;
    for (const std::string& path : keep_paths) {
      if (entry.path == path) {
        keep = true;
        break;
      }
    }
    if (keep) {
      kept.push_back(std::move(entry));
    }
  }
  image_cache_.swap(kept);
}

const ScaledBitmap* WinPlatform::cached_scaled_image(std::string_view path, int pixel_width) {
  if (!app_ || path.empty() || pixel_width < 1) {
    return nullptr;
  }
  if (image_cache_tab_ != app_->active_tab()) {
    drop_image_cache();
    image_cache_tab_ = app_->active_tab();
  }
  for (ImageCacheEntry& entry : image_cache_) {
    if (entry.path != path) {
      continue;
    }
    if (entry.pixel_width == pixel_width && !entry.bitmap.bgra.empty()) {
      return &entry.bitmap;
    }
    entry.pixel_width = pixel_width;
    entry.bitmap = {};
    if (!decode_image_scaled(path, pixel_width, entry.bitmap)) {
      entry.bitmap = {};
      return nullptr;
    }
    return &entry.bitmap;
  }
  ImageCacheEntry entry;
  entry.path = std::string(path);
  entry.pixel_width = pixel_width;
  if (!decode_image_scaled(path, pixel_width, entry.bitmap)) {
    return nullptr;
  }
  image_cache_.push_back(std::move(entry));
  return &image_cache_.back().bitmap;
}

void WinPlatform::create_system_caret() {
  if (!hwnd_ || caret_created_) {
    return;
  }
  HDC hdc = GetDC(hwnd_);
  HFONT old = nullptr;
  if (font_) {
    old = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  const int height = line_height(hdc);
  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(hwnd_, hdc);
  CreateCaret(hwnd_, nullptr, 2, height);
  caret_created_ = true;
  ShowCaret(hwnd_);
}

void WinPlatform::destroy_system_caret() {
  if (!caret_created_) {
    return;
  }
  HideCaret(hwnd_);
  DestroyCaret();
  caret_created_ = false;
}

void WinPlatform::update_system_caret() {
  if (!hwnd_ || !app_ || app_->tab_count() <= 0 || !caret_created_) {
    return;
  }
  int x = 0;
  int y = 0;
  if (image_selection_hides_caret() || !caret_point(app_->active_document().caret(), x, y)) {
    HideCaret(hwnd_);
    return;
  }
  const RECT editor = editor_rect();
  const int text_left = editor.left + line_number_gutter_width();
  if (x < text_left || y < editor.top || y >= editor.bottom) {
    HideCaret(hwnd_);
    return;
  }
  SetCaretPos(x, y);
  ShowCaret(hwnd_);
}

bool WinPlatform::caret_point(std::size_t pos, int& x, int& y) {
  x = 0;
  y = 0;
  if (!hwnd_ || !app_ || app_->tab_count() <= 0) {
    return false;
  }
  HDC hdc = GetDC(hwnd_);
  HFONT old = nullptr;
  if (font_) {
    old = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  const int lh = line_height(hdc);
  const int tab_px = tab_width_px(hdc);
  const int pad_y = MulDiv(kPadY96, dpi(), 96);
  const RECT editor = editor_rect();
  const TextView text = view_of(app_->active_document().text());
  if (pos > text.size()) {
    pos = text.size();
  }
  const Document& doc = app_->active_document();
  if (doc.has_selection() && pos > 0 && text.at(pos - 1) == '\n') {
    std::size_t img_start = 0;
    std::size_t img_end = 0;
    std::size_t img_select = 0;
    if (image_unit_at(pos - 1, img_start, img_end, img_select) && pos == img_select &&
        doc.selection_begin() <= img_start && doc.selection_end() >= img_end) {
      pos = img_end;
    }
  }
  const bool wrap = app_->wrap();
  bool found = false;
  ensure_layout();
  const int max_width = wrap_width();
  const int logical = logical_line_at(pos);
  std::size_t start_offset = 0;
  int start_y = 0;
  if (logical >= 1 && logical <= static_cast<int>(line_starts_.size())) {
    start_offset = line_starts_[static_cast<std::size_t>(logical - 1)];
    start_y = line_ys_[static_cast<std::size_t>(logical - 1)];
  }
  walk_visual_lines(
      hdc,
      text,
      wrap,
      max_width,
      tab_px,
      lh,
      [&](int, std::size_t start, std::size_t end) { return range_is_image(start, end, nullptr); },
      [&](int, std::size_t start, std::size_t end) { return range_line_height(start, end, lh); },
      [&](const VisualLine& line) {
        const bool at_hard_end =
            pos == line.end &&
            (line.end == text.size() || (line.end < text.size() && text.at(line.end) == '\n') || !wrap);
        if ((pos >= line.start && pos < line.end) || at_hard_end) {
          const int x0 = text_origin_x() - scroll_x_;
          y = editor.top + pad_y + line.y - scroll_y_;
          if (line.image) {
            const int img_w = image_display_width(line.start, line.end);
            if (pos <= line.start) {
              x = x0;
            } else {
              x = x0 + img_w;
            }
          } else {
            const std::size_t draw_to = pos < line.end ? pos : line.end;
            x = x0 + measure_range(hdc, text, line.start, draw_to, tab_px);
          }
          found = true;
          return false;
        }
        return line.logical_line <= logical;
      },
      start_offset,
      start_y,
      logical);
  if (!found) {
    x = text_origin_x() - scroll_x_;
    y = editor.top + pad_y - scroll_y_;
    found = true;
  }
  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(hwnd_, hdc);
  return found;
}

std::size_t WinPlatform::hit_test(int x, int y) {
  if (!hwnd_ || !app_ || app_->tab_count() <= 0) {
    return 0;
  }
  HDC hdc = GetDC(hwnd_);
  HFONT old = nullptr;
  if (font_) {
    old = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  const int lh = line_height(hdc);
  const int tab_px = tab_width_px(hdc);
  const int pad_y = MulDiv(kPadY96, dpi(), 96);
  const RECT editor = editor_rect();
  const TextView text = view_of(app_->active_document().text());
  const bool wrap = app_->wrap();
  ensure_layout();
  const int max_width = wrap_width();
  if (gutter_contains_x(x)) {
    if (old) {
      SelectObject(hdc, old);
    }
    ReleaseDC(hwnd_, hdc);
    return gutter_line_start(y);
  }
  const int doc_x = x - text_origin_x() + scroll_x_;
  const int doc_y = y - editor.top - pad_y + scroll_y_;
  std::size_t result = text.size();
  bool found = false;
  int logical = 1;
  std::size_t start_offset = 0;
  int start_y = 0;
  for (int i = 0; i < static_cast<int>(line_ys_.size()); ++i) {
    if (line_ys_[static_cast<std::size_t>(i)] + line_heights_[static_cast<std::size_t>(i)] > doc_y) {
      logical = i + 1;
      start_offset = line_starts_[static_cast<std::size_t>(i)];
      start_y = line_ys_[static_cast<std::size_t>(i)];
      break;
    }
    logical = i + 1;
    start_offset = line_starts_[static_cast<std::size_t>(i)];
    start_y = line_ys_[static_cast<std::size_t>(i)];
  }
  walk_visual_lines(
      hdc,
      text,
      wrap,
      max_width,
      tab_px,
      lh,
      [&](int, std::size_t start, std::size_t end) { return range_is_image(start, end, nullptr); },
      [&](int, std::size_t start, std::size_t end) { return range_line_height(start, end, lh); },
      [&](const VisualLine& line) {
        if (doc_y < line.y) {
          result = line.start;
          found = true;
          return false;
        }
        if (doc_y < line.y + line.height) {
          if (line.image) {
            result = snap_image_hit(doc_x, line.start, line.end);
          } else {
            result = offset_at_x(hdc, text, line.start, line.end, doc_x, tab_px);
          }
          found = true;
          return false;
        }
        result = line.end;
        return true;
      },
      start_offset,
      start_y,
      logical);
  if (!found && text.size() == 0) {
    result = 0;
  }
  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(hwnd_, hdc);
  return result;
}

void WinPlatform::update_scrollbars() {
  if (!hwnd_ || !app_ || app_->tab_count() <= 0) {
    return;
  }
  ensure_layout();
  const RECT editor = editor_rect();
  const int page_y = editor.bottom - editor.top;
  const int page_x = editor.right - editor.left;
  const bool wrap = app_->wrap();
  const int content_h = content_h_ > 0 ? content_h_ : 1;
  const int content_w = wrap ? page_x : content_w_;
  if (scroll_y_ > content_h - page_y) {
    scroll_y_ = content_h - page_y;
  }
  if (scroll_y_ < 0) {
    scroll_y_ = 0;
  }
  if (wrap) {
    scroll_x_ = 0;
  } else {
    if (scroll_x_ > content_w - page_x) {
      scroll_x_ = content_w - page_x;
    }
    if (scroll_x_ < 0) {
      scroll_x_ = 0;
    }
  }

  SCROLLINFO vert{};
  vert.cbSize = sizeof(vert);
  vert.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  vert.nMin = 0;
  vert.nMax = content_h > 0 ? content_h - 1 : 0;
  vert.nPage = page_y > 0 ? static_cast<UINT>(page_y) : 0;
  vert.nPos = scroll_y_;
  SetScrollInfo(hwnd_, SB_VERT, &vert, TRUE);

  SCROLLINFO horz{};
  horz.cbSize = sizeof(horz);
  horz.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  horz.nMin = 0;
  horz.nMax = wrap ? 0 : (content_w > 0 ? content_w - 1 : 0);
  horz.nPage = wrap ? 0 : (page_x > 0 ? static_cast<UINT>(page_x) : 0);
  horz.nPos = scroll_x_;
  SetScrollInfo(hwnd_, SB_HORZ, &horz, TRUE);
  ShowScrollBar(hwnd_, SB_HORZ, wrap ? FALSE : TRUE);
}

void WinPlatform::scroll_caret_into_view() {
  if (!app_ || app_->tab_count() <= 0) {
    return;
  }
  int x = 0;
  int y = 0;
  if (!caret_point(app_->active_document().caret(), x, y)) {
    return;
  }
  const RECT editor = editor_rect();
  HDC hdc = GetDC(hwnd_);
  HFONT old = nullptr;
  if (font_) {
    old = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  const int lh = line_height(hdc);
  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(hwnd_, hdc);

  if (y < editor.top) {
    scroll_y_ -= editor.top - y;
  } else if (y + lh > editor.bottom) {
    scroll_y_ += y + lh - editor.bottom;
  }
  if (!app_->wrap()) {
    const int pad = MulDiv(kPadX96, dpi(), 96);
    const int left = text_origin_x();
    if (x < left) {
      scroll_x_ -= left - x;
    } else if (x > editor.right - pad) {
      scroll_x_ += x - (editor.right - pad);
    }
  }
  update_scrollbars();
  if (!caret_point(app_->active_document().caret(), x, y)) {
    return;
  }
  bool moved = false;
  if (y < editor.top) {
    scroll_y_ -= editor.top - y;
    moved = true;
  } else if (y + lh > editor.bottom) {
    scroll_y_ += y + lh - editor.bottom;
    moved = true;
  }
  if (!app_->wrap()) {
    const int pad = MulDiv(kPadX96, dpi(), 96);
    const int left = text_origin_x();
    if (x < left) {
      scroll_x_ -= left - x;
      moved = true;
    } else if (x > editor.right - pad) {
      scroll_x_ += x - (editor.right - pad);
      moved = true;
    }
  }
  if (moved) {
    update_scrollbars();
  }
}

void WinPlatform::move_caret_key(WPARAM key, bool shift, bool ctrl) {
  if (!app_ || app_->tab_count() <= 0) {
    return;
  }
  const Document& doc = app_->active_document();
  const TextView text = view_of(doc.text());
  std::size_t caret = doc.caret();
  if (caret > text.size()) {
    caret = text.size();
  }

  if (!shift && doc.has_selection() && (key == VK_LEFT || key == VK_RIGHT || key == VK_HOME ||
                                        key == VK_END)) {
    if (key == VK_LEFT || key == VK_HOME) {
      caret = doc.selection_begin();
    } else {
      caret = doc.selection_end();
      if (key == VK_END) {
        std::size_t img_start = 0;
        std::size_t img_end = 0;
        std::size_t img_select = 0;
        if (image_unit_before(caret, img_start, img_end, img_select)) {
          caret = img_end;
        }
      }
    }
    if (key == VK_LEFT || key == VK_RIGHT) {
      app_->set_caret(caret, false);
      preferred_x_ = -1;
      after_caret();
      return;
    }
  }

  HDC hdc = GetDC(hwnd_);
  HFONT old = nullptr;
  if (font_) {
    old = static_cast<HFONT>(SelectObject(hdc, font_));
  }
  const int tab_px = tab_width_px(hdc);
  const bool wrap = app_->wrap();
  ensure_layout();
  const int max_width = wrap_width();

  auto visual_line_bounds = [&](std::size_t pos, std::size_t& start, std::size_t& end) {
    start = 0;
    end = 0;
    bool found = false;
    const int text_lh = line_height(hdc);
    const int logical = layout_logical_line_at(pos);
    std::size_t start_offset = 0;
    int start_y = 0;
    if (logical >= 1 && logical <= static_cast<int>(line_starts_.size())) {
      start_offset = line_starts_[static_cast<std::size_t>(logical - 1)];
      if (logical - 1 < static_cast<int>(line_ys_.size())) {
        start_y = line_ys_[static_cast<std::size_t>(logical - 1)];
      }
    }
    walk_visual_lines(
        hdc,
        text,
        wrap,
        max_width,
        tab_px,
        text_lh,
        [&](int, std::size_t line_start, std::size_t line_end) {
          return range_is_image(line_start, line_end, nullptr);
        },
        [&](int, std::size_t line_start, std::size_t line_end) {
          return range_line_height(line_start, line_end, text_lh);
        },
        [&](const VisualLine& line) {
          const bool at_hard_end =
              pos == line.end &&
              (line.end == text.size() || (line.end < text.size() && text.at(line.end) == '\n') || !wrap);
          if ((pos >= line.start && pos < line.end) || at_hard_end) {
            start = line.start;
            end = line.end;
            found = true;
            return false;
          }
          return line.logical_line <= logical;
        },
        start_offset,
        start_y,
        logical);
    if (!found) {
      start = logical_line_start(text, pos);
      end = logical_line_end(text, pos);
    }
  };

  switch (key) {
    case VK_LEFT: {
      std::size_t img_start = 0;
      std::size_t img_end = 0;
      std::size_t img_select = 0;
      if (image_unit_before(caret, img_start, img_end, img_select)) {
        caret = img_start;
      } else if (image_unit_at(caret, img_start, img_end, img_select) && caret > img_start) {
        caret = img_start;
      } else if (ctrl) {
        std::size_t i = caret;
        while (i > 0) {
          const std::size_t prev = utf8_prev(text, i);
          const char ch = text.at(prev);
          i = prev;
          if (ch == '\n') {
            break;
          }
          if (ch != ' ' && ch != '\t') {
            while (i > 0) {
              const std::size_t before = utf8_prev(text, i);
              const char prev_ch = text.at(before);
              if (prev_ch == '\n' || prev_ch == ' ' || prev_ch == '\t') {
                break;
              }
              i = before;
            }
            break;
          }
        }
        caret = i;
      } else {
        caret = utf8_prev(text, caret);
      }
      if (image_unit_at(caret, img_start, img_end, img_select) && caret > img_start) {
        caret = img_start;
      }
      preferred_x_ = -1;
      break;
    }
    case VK_RIGHT: {
      std::size_t img_start = 0;
      std::size_t img_end = 0;
      std::size_t img_select = 0;
      if (image_unit_at(caret, img_start, img_end, img_select) && caret < img_select) {
        caret = img_select;
      } else if (ctrl) {
        std::size_t i = caret;
        while (i < text.size()) {
          const char ch = text.at(i);
          i = utf8_next(text, i);
          if (ch == '\n') {
            break;
          }
          if ((ch == ' ' || ch == '\t') && i < text.size() && text.at(i) != ' ' && text.at(i) != '\t') {
            break;
          }
        }
        caret = i;
      } else {
        caret = utf8_next(text, caret);
      }
      if (image_unit_at(caret, img_start, img_end, img_select) && caret > img_start &&
          caret < img_end) {
        caret = img_select;
      }
      preferred_x_ = -1;
      break;
    }
    case VK_HOME: {
      std::size_t img_start = 0;
      std::size_t img_end = 0;
      std::size_t img_select = 0;
      if (ctrl) {
        caret = 0;
      } else if (image_unit_at(caret, img_start, img_end, img_select)) {
        caret = img_start;
      } else {
        std::size_t start = 0;
        std::size_t end = 0;
        visual_line_bounds(caret, start, end);
        caret = start;
      }
      preferred_x_ = -1;
      break;
    }
    case VK_END: {
      std::size_t img_start = 0;
      std::size_t img_end = 0;
      std::size_t img_select = 0;
      if (ctrl) {
        caret = text.size();
      } else if (image_unit_at(caret, img_start, img_end, img_select)) {
        caret = img_end;
      } else {
        std::size_t start = 0;
        std::size_t end = 0;
        visual_line_bounds(caret, start, end);
        caret = end;
      }
      preferred_x_ = -1;
      break;
    }
    case VK_UP:
    case VK_DOWN:
    case VK_PRIOR:
    case VK_NEXT: {
      int caret_x = 0;
      int caret_y = 0;
      caret_point(caret, caret_x, caret_y);
      if (preferred_x_ < 0) {
        preferred_x_ = caret_x + scroll_x_;
      }
      const int text_lh = line_height(hdc);
      const int count = static_cast<int>(line_starts_.size());
      auto line_bounds_at = [&](int index, std::size_t& start, std::size_t& end) {
        start = 0;
        end = text.size();
        if (index < 0 || index >= count) {
          return;
        }
        start = line_starts_[static_cast<std::size_t>(index)];
        end = index + 1 < count ? line_starts_[static_cast<std::size_t>(index + 1)] - 1 : text.size();
      };
      auto visual_rows_for = [&](int index) {
        std::size_t start = 0;
        std::size_t end = 0;
        line_bounds_at(index, start, end);
        if (range_is_image(start, end, nullptr) || !wrap) {
          return 1;
        }
        const int height =
            index < static_cast<int>(line_heights_.size()) ? line_heights_[static_cast<std::size_t>(index)]
                                                           : text_lh;
        int rows = text_lh > 0 ? height / text_lh : 1;
        return rows > 0 ? rows : 1;
      };
      int current = 0;
      const int caret_logical = layout_logical_line_at(caret);
      for (int i = 0; i < caret_logical - 1; ++i) {
        current += visual_rows_for(i);
      }
      {
        std::size_t start = 0;
        std::size_t end = 0;
        line_bounds_at(caret_logical - 1, start, end);
        if (!range_is_image(start, end, nullptr) && wrap) {
          std::size_t vis = start;
          for (;;) {
            const std::size_t vis_end = wrap_line_end(hdc, text, vis, end, max_width, tab_px);
            const bool at_hard_end =
                caret == vis_end &&
                (vis_end == text.size() || (vis_end < text.size() && text.at(vis_end) == '\n') ||
                 vis_end >= end);
            if ((caret >= vis && caret < vis_end) || at_hard_end || vis_end >= end) {
              break;
            }
            ++current;
            vis = vis_end;
          }
        }
      }
      int total = 0;
      for (int i = 0; i < count; ++i) {
        total += visual_rows_for(i);
      }
      int dest = current;
      const RECT editor = editor_rect();
      const int lh = text_lh;
      const int page = lh > 0 ? (editor.bottom - editor.top) / lh : 1;
      if (key == VK_UP) {
        dest = current - 1;
      } else if (key == VK_DOWN) {
        dest = current + 1;
      } else if (key == VK_PRIOR) {
        dest = current - (page > 0 ? page : 1);
      } else {
        dest = current + (page > 0 ? page : 1);
      }
      if (dest < 0) {
        dest = 0;
      }
      if (dest >= total) {
        dest = total > 0 ? total - 1 : 0;
      }
      int remain = dest;
      for (int i = 0; i < count; ++i) {
        const int rows = visual_rows_for(i);
        if (remain >= rows) {
          remain -= rows;
          continue;
        }
        std::size_t start = 0;
        std::size_t end = 0;
        line_bounds_at(i, start, end);
        std::size_t vis_start = start;
        std::size_t vis_end = end;
        if (!range_is_image(start, end, nullptr) && wrap) {
          vis_start = start;
          for (int row = 0;; ++row) {
            vis_end = wrap_line_end(hdc, text, vis_start, end, max_width, tab_px);
            if (row == remain || vis_end >= end) {
              break;
            }
            vis_start = vis_end;
          }
        }
        const int target = preferred_x_ - text_origin_x();
        if (range_is_image(vis_start, vis_end, nullptr)) {
          caret = snap_image_hit(target, vis_start, vis_end);
        } else {
          caret = offset_at_x(hdc, text, vis_start, vis_end, target, tab_px);
        }
        std::size_t img_start = 0;
        std::size_t img_end = 0;
        std::size_t img_select = 0;
        if (image_unit_at(caret, img_start, img_end, img_select) && caret > img_start &&
            caret < img_end) {
          caret = snap_image_hit(target, img_start, img_end);
        }
        break;
      }
      break;
    }
    default:
      break;
  }

  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(hwnd_, hdc);

  app_->set_caret(caret, shift);
  if (shift) {
    expand_image_selection();
  }
  after_caret();
}

void WinPlatform::handle_char(wchar_t ch) {
  if (!app_) {
    return;
  }
  if (ch == L'\r' || ch == L'\n' || ch == L'\b' || ch == 127) {
    return;
  }
  if (ch < 32 && ch != L'\t') {
    return;
  }
  std::wstring wide;
  if (ch >= 0xD800 && ch <= 0xDBFF) {
    pending_high_surrogate_ = ch;
    return;
  }
  if (ch >= 0xDC00 && ch <= 0xDFFF) {
    if (pending_high_surrogate_ == 0) {
      return;
    }
    wide.push_back(pending_high_surrogate_);
    wide.push_back(ch);
    pending_high_surrogate_ = 0;
  } else {
    pending_high_surrogate_ = 0;
    wide.push_back(ch);
  }
  const std::string utf8 = wide_to_utf8(wide);
  if (!utf8.empty()) {
    app_->insert_text(utf8);
    preferred_x_ = -1;
    after_edit();
  }
}

void WinPlatform::show_find_dialog(bool replace) {
  if (!hwnd_) {
    return;
  }
  if (replace) {
    if (replace_dlg_) {
      SetFocus(replace_dlg_);
      return;
    }
    replace_state_ = {};
    replace_state_.lStructSize = sizeof(replace_state_);
    replace_state_.hwndOwner = hwnd_;
    replace_state_.hInstance = instance_;
    replace_state_.Flags = FR_DOWN | FR_HIDEUPDOWN;
    if (last_match_case_) {
      replace_state_.Flags |= FR_MATCHCASE;
    }
    replace_state_.lpstrFindWhat = find_what_;
    replace_state_.wFindWhatLen = 256;
    replace_state_.lpstrReplaceWith = replace_with_;
    replace_state_.wReplaceWithLen = 256;
    replace_dlg_ = ReplaceTextW(&replace_state_);
    return;
  }
  if (find_dlg_) {
    SetFocus(find_dlg_);
    return;
  }
  find_state_ = {};
  find_state_.lStructSize = sizeof(find_state_);
  find_state_.hwndOwner = hwnd_;
  find_state_.hInstance = instance_;
  find_state_.Flags = FR_DOWN;
  if (last_match_case_) {
    find_state_.Flags |= FR_MATCHCASE;
  }
  if (!last_search_down_) {
    find_state_.Flags &= ~FR_DOWN;
  }
  find_state_.lpstrFindWhat = find_what_;
  find_state_.wFindWhatLen = 256;
  find_dlg_ = FindTextW(&find_state_);
}

void WinPlatform::find_next_ui() {
  if (!app_) {
    return;
  }
  std::string needle = last_find_;
  if (needle.empty() && find_what_[0] != L'\0') {
    needle = wide_to_utf8(find_what_);
  }
  if (needle.empty()) {
    show_find_dialog(false);
    return;
  }
  if (!app_->find_next(needle, last_match_case_, last_search_down_)) {
    show_error("Cannot find the text.");
  } else {
    apply_find_image_unit(replace_dlg_ != nullptr);
  }
  after_caret();
}

void WinPlatform::handle_find_message(const FINDREPLACEW* find) {
  if (!find || !app_) {
    return;
  }
  if ((find->Flags & FR_DIALOGTERM) != 0) {
    if (find_dlg_ && find->hwndOwner == hwnd_) {
      if (find == &find_state_ || find_dlg_) {
        find_dlg_ = nullptr;
      }
    }
    if (replace_dlg_) {
      replace_dlg_ = nullptr;
    }
    find_dlg_ = nullptr;
    replace_dlg_ = nullptr;
    return;
  }
  last_find_ = wide_to_utf8(find->lpstrFindWhat ? find->lpstrFindWhat : L"");
  last_match_case_ = (find->Flags & FR_MATCHCASE) != 0;
  last_search_down_ = (find->Flags & FR_DOWN) != 0;
  if ((find->Flags & FR_FINDNEXT) != 0) {
    if (!app_->find_next(last_find_, last_match_case_, last_search_down_)) {
      show_error("Cannot find the text.");
    } else {
      apply_find_image_unit(find == &replace_state_ || replace_dlg_ != nullptr);
    }
    after_caret();
    return;
  }
  const std::string replacement = wide_to_utf8(find->lpstrReplaceWith ? find->lpstrReplaceWith : L"");
  if ((find->Flags & FR_REPLACE) != 0) {
    app_->replace_next(last_find_, replacement, last_match_case_);
    after_edit();
    return;
  }
  if ((find->Flags & FR_REPLACEALL) != 0) {
    app_->replace_all(last_find_, replacement, last_match_case_);
    after_edit();
  }
}

bool WinPlatform::show_goto_dialog() {
  if (!hwnd_ || !app_) {
    return false;
  }
  const INT_PTR line = DialogBoxParamW(
      instance_,
      MAKEINTRESOURCEW(IDD_GOTOLINE),
      hwnd_,
      goto_proc,
      app_->caret_line());
  if (line <= 0) {
    return false;
  }
  app_->go_to_line(static_cast<int>(line));
  after_caret();
  return true;
}

void WinPlatform::apply_zoom_delta(int delta) {
  if (!app_) {
    return;
  }
  app_->set_zoom(app_->zoom() + delta);
  ensure_font();
  after_edit();
}

LRESULT WinPlatform::handle_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  if (find_msg_ != 0 && msg == find_msg_) {
    handle_find_message(reinterpret_cast<FINDREPLACEW*>(lparam));
    return 0;
  }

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
      status_ = CreateWindowExW(
          0,
          STATUSCLASSNAMEW,
          L"",
          WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
          0,
          0,
          0,
          0,
          hwnd,
          reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS)),
          instance_,
          nullptr);
      if (tab_ && font_) {
        SendMessageW(tab_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
      }
      tab_chrome_.attach(hwnd, tab_, instance_);
      sync_tabs();
      layout();
      DragAcceptFiles(hwnd, TRUE);
      return 0;
    }
    case WM_SIZE:
      drop_image_cache();
      layout();
      layout_reuse_heights_ = false;
      invalidate_layout();
      update_scrollbars();
      update_system_caret();
      invalidate_editor();
      if (window_shown_ && !in_size_move_ &&
          (wparam == SIZE_MAXIMIZED || wparam == SIZE_RESTORED)) {
        remember_window_placement();
      }
      return 0;
    case WM_MOVE:
      if (window_shown_ && !in_size_move_) {
        remember_window_placement();
      }
      return 0;
    case WM_ENTERSIZEMOVE:
      in_size_move_ = true;
      return 0;
    case WM_EXITSIZEMOVE:
      in_size_move_ = false;
      remember_window_placement();
      return 0;
    case WM_DROPFILES:
      handle_drop_files(reinterpret_cast<HDROP>(wparam));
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
      if (resizing_image_) {
        cancel_image_resize();
      }
      drop_image_cache();
      ensure_font();
      layout();
      layout_reuse_heights_ = false;
      invalidate_layout();
      InvalidateRect(hwnd, nullptr, TRUE);
      remember_window_placement();
      return 0;
    }
    case WM_SETFOCUS:
      create_system_caret();
      update_system_caret();
      return 0;
    case WM_KILLFOCUS:
      destroy_system_caret();
      return 0;
    case WM_GETDLGCODE:
      return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTTAB | DLGC_WANTARROWS;
    case WM_SETCURSOR: {
      if (LOWORD(lparam) == HTCLIENT && hwnd_) {
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(hwnd_, &pt);
        ImageHandle handle = resize_handle_;
        if (!resizing_image_) {
          int logical = 0;
          ImageRect rect{};
          if (!hit_selected_image_handle(pt.x, pt.y, handle, logical, rect)) {
            handle = ImageHandle::None;
          }
        }
        if (handle != ImageHandle::None) {
          SetCursor(LoadCursorW(nullptr, cursor_for_image_handle(handle)));
          return TRUE;
        }
        const RECT editor = editor_rect();
        if (pt.y >= editor.top && pt.y < editor.bottom && gutter_contains_x(pt.x)) {
          SetCursor(LoadCursorW(nullptr, IDC_ARROW));
          return TRUE;
        }
      }
      break;
    }
    case WM_CAPTURECHANGED:
      if (resizing_image_ && reinterpret_cast<HWND>(lparam) != hwnd_) {
        cancel_image_resize();
      }
      return 0;
    case kTabChromeNew:
      if (app_) {
        app_->new_tab();
        refresh_chrome();
        SetFocus(hwnd);
      }
      return 0;
    case kTabChromeClose:
      if (app_) {
        app_->request_close_tab(static_cast<int>(wparam));
        refresh_chrome();
        SetFocus(hwnd);
      }
      tab_chrome_.finish_close();
      return 0;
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
        case IDM_FILE_CLOSE:
          app_->request_close_tab(app_->active_tab());
          refresh_chrome();
          return 0;
        case IDM_FILE_PRINT:
          print_document(*app_);
          return 0;
        case IDM_FILE_PAGESETUP:
          show_page_setup();
          return 0;
        case IDM_FILE_EXIT:
          PostMessageW(hwnd, WM_CLOSE, 0, 0);
          return 0;
        case IDM_EDIT_UNDO:
          app_->undo();
          after_edit();
          return 0;
        case IDM_EDIT_REDO:
          app_->redo();
          after_edit();
          return 0;
        case IDM_EDIT_CUT:
          app_->cut();
          after_edit();
          return 0;
        case IDM_EDIT_COPY:
          app_->copy();
          return 0;
        case IDM_EDIT_PASTE:
          app_->paste();
          after_edit();
          return 0;
        case IDM_EDIT_DELETE:
          app_->delete_forward();
          after_edit();
          return 0;
        case IDM_EDIT_SELECTALL:
          app_->select_all();
          after_caret();
          return 0;
        case IDM_EDIT_TIMEDATE:
          app_->insert_time_date();
          after_edit();
          return 0;
        case IDM_SEARCH_FIND:
          show_find_dialog(false);
          return 0;
        case IDM_SEARCH_FINDNEXT:
          find_next_ui();
          return 0;
        case IDM_SEARCH_REPLACE:
          show_find_dialog(true);
          return 0;
        case IDM_SEARCH_GOTO:
          show_goto_dialog();
          return 0;
        case IDM_FORMAT_WRAP:
          app_->set_wrap(!app_->wrap());
          scroll_x_ = 0;
          after_edit();
          return 0;
        case IDM_FORMAT_FONT: {
          std::string family = app_->font_family();
          int size = app_->font_size();
          if (show_font_dialog(family, size)) {
            app_->set_font(std::move(family), size);
            ensure_font();
            after_edit();
          }
          return 0;
        }
        case IDM_FORMAT_ENC_ANSI:
          app_->set_encoding(Encoding::Ansi);
          after_edit();
          return 0;
        case IDM_FORMAT_ENC_UTF8:
          app_->set_encoding(Encoding::Utf8);
          after_edit();
          return 0;
        case IDM_FORMAT_ENC_UTF8BOM:
          app_->set_encoding(Encoding::Utf8Bom);
          after_edit();
          return 0;
        case IDM_FORMAT_ENC_UTF16LE:
          app_->set_encoding(Encoding::Utf16Le);
          after_edit();
          return 0;
        case IDM_FORMAT_ENC_UTF16BE:
          app_->set_encoding(Encoding::Utf16Be);
          after_edit();
          return 0;
        case IDM_FORMAT_EOL_CRLF:
          app_->set_line_ending(LineEnding::Crlf);
          after_edit();
          return 0;
        case IDM_FORMAT_EOL_LF:
          app_->set_line_ending(LineEnding::Lf);
          after_edit();
          return 0;
        case IDM_FORMAT_EOL_CR:
          app_->set_line_ending(LineEnding::Cr);
          after_edit();
          return 0;
        case IDM_VIEW_ZOOMIN:
          apply_zoom_delta(10);
          return 0;
        case IDM_VIEW_ZOOMOUT:
          apply_zoom_delta(-10);
          return 0;
        case IDM_VIEW_ZOOMRESET:
          app_->set_zoom(100);
          ensure_font();
          after_edit();
          return 0;
        case IDM_VIEW_STATUS:
          show_status_ = !show_status_;
          if (status_) {
            ShowWindow(status_, show_status_ ? SW_SHOW : SW_HIDE);
          }
          layout();
          after_edit();
          return 0;
        case IDM_VIEW_LINENUMBERS:
          app_->set_line_numbers(!app_->line_numbers());
          drop_image_cache();
          after_edit();
          return 0;
        case IDM_HELP_CHECK_UPDATES:
          start_update_check(true);
          return 0;
        case IDM_HELP_ABOUT: {
          std::wstring about = L"BareNotes ";
          about += utf8_to_wide(kBareNotesVersion, false);
          about += L"\nIndependent plain-text editor with images.";
          MessageBoxW(hwnd, about.c_str(), L"About BareNotes", MB_OK | MB_ICONINFORMATION);
          return 0;
        }
        default:
          if (id >= IDM_FILE_RECENT_FIRST && id <= IDM_FILE_RECENT_LAST) {
            app_->open_recent(id - IDM_FILE_RECENT_FIRST);
            refresh_chrome();
            return 0;
          }
          break;
      }
      break;
    }
    case WM_INITMENUPOPUP:
      update_menus();
      break;
    case WM_NOTIFY: {
      const auto* header = reinterpret_cast<NMHDR*>(lparam);
      if (app_ && tab_ && header && header->hwndFrom == tab_ && header->code == TCN_SELCHANGE) {
        const int selected = TabCtrl_GetCurSel(tab_);
        if (selected >= 0) {
          app_->select_tab(selected);
        }
        if (resizing_image_) {
          cancel_image_resize();
        }
        drop_image_cache();
        refresh_chrome();
        SetFocus(hwnd);
        return 0;
      }
      break;
    }
    case WM_KEYDOWN: {
      if (!app_) {
        break;
      }
      const bool shift = key_down(VK_SHIFT);
      const bool ctrl = key_down(VK_CONTROL);
      if (ctrl && (wparam == VK_OEM_PLUS || wparam == VK_ADD || (wparam == VK_OEM_PLUS && shift))) {
        apply_zoom_delta(10);
        return 0;
      }
      switch (wparam) {
        case VK_BACK:
          app_->backspace();
          preferred_x_ = -1;
          after_edit();
          return 0;
        case VK_DELETE:
          app_->delete_forward();
          preferred_x_ = -1;
          after_edit();
          return 0;
        case VK_RETURN:
          app_->insert_newline();
          preferred_x_ = -1;
          after_edit();
          return 0;
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
          move_caret_key(wparam, shift, ctrl);
          return 0;
        default:
          break;
      }
      break;
    }
    case WM_CHAR:
      handle_char(static_cast<wchar_t>(wparam));
      return 0;
    case WM_LBUTTONDOWN: {
      SetFocus(hwnd);
      const int x = GET_X_LPARAM(lparam);
      const int y = GET_Y_LPARAM(lparam);
      const RECT editor = editor_rect();
      if (app_ && !key_down(VK_SHIFT) && begin_image_resize(x, y)) {
        dragging_image_ = false;
        preferred_x_ = -1;
        SetCapture(hwnd);
        after_caret();
        return 0;
      }
      if (y >= editor.top && y < editor.bottom && app_) {
        const bool shift = key_down(VK_SHIFT);
        dragging_image_ = false;
        if (!shift && begin_image_resize(x, y)) {
          preferred_x_ = -1;
          SetCapture(hwnd);
          after_caret();
          return 0;
        }
        const std::size_t pos = hit_test(x, y);
        std::size_t img_start = 0;
        std::size_t img_end = 0;
        std::size_t img_select = 0;
        if (!shift && image_unit_at(pos, img_start, img_end, img_select)) {
          select_image_unit(img_start, img_select);
          if (begin_image_resize(x, y)) {
            preferred_x_ = -1;
            SetCapture(hwnd);
            after_caret();
            return 0;
          }
          dragging_image_ = true;
          drag_image_start_ = img_start;
          drag_image_marker_end_ = img_end;
          drag_image_select_end_ = img_select;
        } else {
          app_->set_caret(pos, shift);
          if (shift) {
            include_image_hit(pos);
          }
        }
        dragging_ = true;
        preferred_x_ = -1;
        SetCapture(hwnd);
        after_caret();
      }
      return 0;
    }
    case WM_LBUTTONDBLCLK: {
      const int x = GET_X_LPARAM(lparam);
      const int y = GET_Y_LPARAM(lparam);
      const RECT editor = editor_rect();
      if (app_ && !key_down(VK_SHIFT) && begin_image_resize(x, y)) {
        dragging_image_ = false;
        preferred_x_ = -1;
        SetCapture(hwnd);
        after_caret();
        return 0;
      }
      if (y >= editor.top && y < editor.bottom && app_ && app_->tab_count() > 0) {
        if (gutter_contains_x(x)) {
          const bool shift = key_down(VK_SHIFT);
          const std::size_t pos = gutter_line_start(y);
          std::size_t img_start = 0;
          std::size_t img_end = 0;
          std::size_t img_select = 0;
          if (!shift && image_unit_at(pos, img_start, img_end, img_select)) {
            select_image_unit(img_start, img_select);
          } else {
            app_->set_caret(pos, shift);
            if (shift) {
              include_image_hit(pos);
            }
          }
          after_caret();
          return 0;
        }
        const TextView text = view_of(app_->active_document().text());
        std::size_t pos = hit_test(x, y);
        std::size_t img_start = 0;
        std::size_t img_end = 0;
        std::size_t img_select = 0;
        if (image_unit_at(pos, img_start, img_end, img_select)) {
          select_image_unit(img_start, img_select);
        } else {
          std::size_t start = pos;
          std::size_t end = pos;
          auto is_word = [](char ch) {
            const auto b = static_cast<unsigned char>(ch);
            return b > 32 && ch != '.' && ch != ',' && ch != ';' && ch != ':' && ch != '(' &&
                   ch != ')' && ch != '[' && ch != ']' && ch != '{' && ch != '}';
          };
          while (start > 0 && is_word(text.at(start - 1))) {
            start = utf8_prev(text, start);
          }
          while (end < text.size() && is_word(text.at(end))) {
            end = utf8_next(text, end);
          }
          app_->set_caret(start, false);
          app_->set_caret(end, true);
        }
        after_caret();
      }
      return 0;
    }
    case WM_MOUSEMOVE:
      if (resizing_image_ && app_) {
        update_image_resize(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        return 0;
      }
      if (dragging_ && app_) {
        const int x = GET_X_LPARAM(lparam);
        const int y = GET_Y_LPARAM(lparam);
        const std::size_t pos = hit_test(x, y);
        if (dragging_image_) {
          if (pos < drag_image_start_) {
            app_->set_caret(drag_image_select_end_, false);
            app_->set_caret(pos, true);
          } else if (pos > drag_image_marker_end_) {
            app_->set_caret(drag_image_start_, false);
            app_->set_caret(pos < drag_image_select_end_ ? drag_image_select_end_ : pos, true);
          } else {
            select_image_unit(drag_image_start_, drag_image_select_end_);
          }
          std::size_t land_start = 0;
          std::size_t land_end = 0;
          std::size_t land_select = 0;
          if (image_unit_at(pos, land_start, land_end, land_select) &&
              land_start != drag_image_start_) {
            include_image_hit(pos);
          } else {
            expand_image_selection();
          }
        } else {
          app_->set_caret(pos, true);
          include_image_hit(pos);
        }
        after_caret();
      }
      return 0;
    case WM_LBUTTONUP:
      if (resizing_image_) {
        finish_image_resize(true);
        return 0;
      }
      if (dragging_) {
        dragging_ = false;
        ReleaseCapture();
        if (dragging_image_ && app_) {
          const Document& doc = app_->active_document();
          const std::size_t begin = doc.selection_begin();
          const std::size_t end = doc.selection_end();
          if (begin >= drag_image_start_ && end <= drag_image_select_end_) {
            select_image_unit(drag_image_start_, drag_image_select_end_);
            after_caret();
          }
        }
        dragging_image_ = false;
      }
      return 0;
    case WM_MOUSEWHEEL: {
      const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
      HDC hdc = GetDC(hwnd);
      HFONT old = nullptr;
      if (font_) {
        old = static_cast<HFONT>(SelectObject(hdc, font_));
      }
      const int lh = line_height(hdc);
      if (old) {
        SelectObject(hdc, old);
      }
      ReleaseDC(hwnd, hdc);
      scroll_y_ -= (delta / WHEEL_DELTA) * lh * 3;
      update_scrollbars();
      update_system_caret();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_VSCROLL: {
      SCROLLINFO info{};
      info.cbSize = sizeof(info);
      info.fMask = SIF_ALL;
      GetScrollInfo(hwnd, SB_VERT, &info);
      int pos = info.nPos;
      switch (LOWORD(wparam)) {
        case SB_LINEUP:
          pos -= 16;
          break;
        case SB_LINEDOWN:
          pos += 16;
          break;
        case SB_PAGEUP:
          pos -= static_cast<int>(info.nPage);
          break;
        case SB_PAGEDOWN:
          pos += static_cast<int>(info.nPage);
          break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
          pos = info.nTrackPos;
          break;
        default:
          break;
      }
      scroll_y_ = pos;
      update_scrollbars();
      update_system_caret();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_HSCROLL: {
      SCROLLINFO info{};
      info.cbSize = sizeof(info);
      info.fMask = SIF_ALL;
      GetScrollInfo(hwnd, SB_HORZ, &info);
      int pos = info.nPos;
      switch (LOWORD(wparam)) {
        case SB_LINELEFT:
          pos -= 16;
          break;
        case SB_LINERIGHT:
          pos += 16;
          break;
        case SB_PAGELEFT:
          pos -= static_cast<int>(info.nPage);
          break;
        case SB_PAGERIGHT:
          pos += static_cast<int>(info.nPage);
          break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
          pos = info.nTrackPos;
          break;
        default:
          break;
      }
      scroll_x_ = pos;
      update_scrollbars();
      update_system_caret();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_TIMER:
      if (wparam == kSessionTimerId) {
        flush_session();
      }
      return 0;
    case kUpdateCheckMsg:
      handle_update_check_result(reinterpret_cast<UpdateCheckResult*>(lparam), wparam != 0);
      return 0;
    case kUpdateDownloadMsg:
      handle_update_download_result(reinterpret_cast<UpdateDownloadResult*>(lparam));
      return 0;
    case WM_CLOSE:
      if (app_ && !app_->request_exit()) {
        return 0;
      }
      remember_window_placement();
      flush_session();
      DestroyWindow(hwnd);
      return 0;
    case WM_QUERYENDSESSION:
      remember_window_placement();
      flush_session();
      return TRUE;
    case WM_ENDSESSION:
      if (wparam) {
        remember_window_placement();
        flush_session();
      }
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT client{};
      GetClientRect(hwnd, &client);
      paint(hdc, client);
      EndPaint(hwnd, &ps);
      update_system_caret();
      return 0;
    }
    case WM_DESTROY:
      KillTimer(hwnd, kSessionTimerId);
      destroy_system_caret();
      hwnd_ = nullptr;
      tab_ = nullptr;
      status_ = nullptr;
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
  tab_chrome_.layout(client.right, tab_bar_height(), dpi());
  if (status_) {
    SendMessageW(status_, WM_SIZE, 0, 0);
    ShowWindow(status_, show_status_ ? SW_SHOW : SW_HIDE);
  }
}

void WinPlatform::sync_tabs() {
  if (!tab_ || !app_) {
    return;
  }
  tab_chrome_.prepare(dpi());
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
  tab_chrome_.sync(dpi());
}

void WinPlatform::update_status() {
  if (!status_ || !app_ || !show_status_) {
    return;
  }
  std::string text = app_->status_text();
  if (text.empty() && app_->tab_count() > 0) {
    const Document& doc = app_->active_document();
    text = "Ln " + std::to_string(app_->caret_line()) + ", Col " +
           std::to_string(app_->caret_column()) + "    " + encoding_label(doc.encoding()) + "    " +
           line_ending_label(doc.line_ending()) + "    " + std::to_string(app_->zoom()) + "%";
  }
  const std::wstring wide = utf8_to_wide(text, false);
  SendMessageW(status_, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(wide.c_str()));
}

void WinPlatform::update_menus() {
  if (!hwnd_ || !app_) {
    return;
  }
  HMENU menu = GetMenu(hwnd_);
  if (!menu) {
    return;
  }
  const bool has_doc = app_->tab_count() > 0;
  const Document* doc = has_doc ? &app_->active_document() : nullptr;
  EnableMenuItem(menu, IDM_EDIT_UNDO, MF_BYCOMMAND | ((doc && doc->can_undo()) ? MF_ENABLED : MF_GRAYED));
  EnableMenuItem(menu, IDM_EDIT_REDO, MF_BYCOMMAND | ((doc && doc->can_redo()) ? MF_ENABLED : MF_GRAYED));
  EnableMenuItem(
      menu,
      IDM_EDIT_CUT,
      MF_BYCOMMAND | ((doc && doc->has_selection()) ? MF_ENABLED : MF_GRAYED));
  EnableMenuItem(
      menu,
      IDM_EDIT_COPY,
      MF_BYCOMMAND | ((doc && doc->has_selection()) ? MF_ENABLED : MF_GRAYED));
  CheckMenuItem(menu, IDM_FORMAT_WRAP, MF_BYCOMMAND | (app_->wrap() ? MF_CHECKED : MF_UNCHECKED));
  CheckMenuItem(menu, IDM_VIEW_STATUS, MF_BYCOMMAND | (show_status_ ? MF_CHECKED : MF_UNCHECKED));
  CheckMenuItem(
      menu, IDM_VIEW_LINENUMBERS, MF_BYCOMMAND | (app_->line_numbers() ? MF_CHECKED : MF_UNCHECKED));
  if (doc) {
    CheckMenuRadioItem(
        menu, IDM_FORMAT_ENC_ANSI, IDM_FORMAT_ENC_UTF16BE, IDM_FORMAT_ENC_ANSI + static_cast<int>(doc->encoding()),
        MF_BYCOMMAND);
    int eol = IDM_FORMAT_EOL_CRLF;
    if (doc->line_ending() == LineEnding::Lf) {
      eol = IDM_FORMAT_EOL_LF;
    } else if (doc->line_ending() == LineEnding::Cr) {
      eol = IDM_FORMAT_EOL_CR;
    }
    CheckMenuRadioItem(menu, IDM_FORMAT_EOL_CRLF, IDM_FORMAT_EOL_CR, eol, MF_BYCOMMAND);
  }
  update_recent_menu();
}

void WinPlatform::update_recent_menu() {
  if (!hwnd_ || !app_) {
    return;
  }
  HMENU menu = GetMenu(hwnd_);
  if (!menu) {
    return;
  }
  HMENU file = GetSubMenu(menu, 0);
  if (!file) {
    return;
  }
  for (int id = IDM_FILE_RECENT_FIRST; id <= IDM_FILE_RECENT_LAST; ++id) {
    RemoveMenu(file, static_cast<UINT>(id), MF_BYCOMMAND);
  }

  int exit_pos = -1;
  const int count = GetMenuItemCount(file);
  for (int i = 0; i < count; ++i) {
    if (GetMenuItemID(file, i) == static_cast<UINT>(IDM_FILE_EXIT)) {
      exit_pos = i;
      break;
    }
  }
  if (exit_pos < 0) {
    return;
  }

  const std::vector<std::string>& recent = app_->recent_files();
  const int n = static_cast<int>(recent.size()) < kRecentMenuMax ? static_cast<int>(recent.size())
                                                                : kRecentMenuMax;
  for (int i = 0; i < n; ++i) {
    std::wstring label = L"&";
    label += std::to_wstring(i + 1);
    label += L" ";
    std::wstring path = utf8_to_wide(recent[static_cast<std::size_t>(i)], false);
    if (path.size() > 80) {
      path = L"..." + path.substr(path.size() - 77);
    }
    label += escape_menu_text(path);
    InsertMenuW(
        file,
        static_cast<UINT>(exit_pos + i),
        MF_BYPOSITION | MF_STRING,
        static_cast<UINT>(IDM_FILE_RECENT_FIRST + i),
        label.c_str());
  }
}

void WinPlatform::update_window_title() {
  if (!hwnd_ || !app_) {
    return;
  }
  std::wstring title = utf8_to_wide(app_->window_title(), false);
  if (title.empty()) {
    title = kTitle;
  }
  SetWindowTextW(hwnd_, title.c_str());
}

void WinPlatform::refresh_chrome() {
  if (!hwnd_ || !app_) {
    return;
  }
  update_window_title();
  sync_tabs();
  layout();
  layout_reuse_heights_ = false;
  invalidate_layout();
  update_status();
  update_menus();
  update_scrollbars();
  scroll_caret_into_view();
  update_system_caret();
  invalidate_editor();
  schedule_session_flush();
}

void WinPlatform::flush_session() {
  if (hwnd_) {
    KillTimer(hwnd_, kSessionTimerId);
  }
  session_flush_pending_ = false;
  if (app_) {
    app_->flush_session();
  }
}

void WinPlatform::restore_visible_session() {
  if (!app_) {
    return;
  }
  app_->restore_after_show();
  refresh_chrome();
}

void WinPlatform::after_caret() {
  if (!hwnd_ || !app_) {
    return;
  }
  update_status();
  scroll_caret_into_view();
  update_system_caret();
  invalidate_editor();
}

void WinPlatform::after_edit() {
  if (!hwnd_ || !app_) {
    return;
  }
  layout_reuse_heights_ = true;
  invalidate_layout();
  update_window_title();
  update_status();
  update_scrollbars();
  scroll_caret_into_view();
  update_system_caret();
  invalidate_editor();
  schedule_session_flush();
}

void WinPlatform::paint(HDC hdc, const RECT& client) {
  const int width = client.right - client.left;
  const int height = client.bottom - client.top;
  HDC mem = CreateCompatibleDC(hdc);
  HBITMAP bmp = CreateCompatibleBitmap(hdc, width > 0 ? width : 1, height > 0 ? height : 1);
  HBITMAP old_bmp = static_cast<HBITMAP>(SelectObject(mem, bmp));

  RECT area = client;
  FillRect(mem, &area, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));

  const RECT editor = editor_rect();
  if (editor.top < editor.bottom) {
    HFONT old_font = nullptr;
    if (font_) {
      old_font = static_cast<HFONT>(SelectObject(mem, font_));
    }
    SetBkMode(mem, TRANSPARENT);

    if (app_ && app_->tab_count() > 0) {
      const Document& doc = app_->active_document();
      const TextView text = view_of(doc.text());
      const int lh = line_height(mem);
      const int tab_px = tab_width_px(mem);
      const int pad_x = MulDiv(kPadX96, dpi(), 96);
      const int pad_y = MulDiv(kPadY96, dpi(), 96);
      const bool wrap = app_->wrap();
      const bool show_numbers = app_->line_numbers();
      const std::size_t sel_begin = doc.selection_begin();
      const std::size_t sel_end = doc.selection_end();
      const bool selected = doc.has_selection();
      const int page = editor.bottom - editor.top;
      const int keep_top = editor.top - page;
      const int keep_bottom = editor.bottom + page;
      std::vector<std::string> keep_paths;
      ensure_layout();
      const int content_w = wrap_width();
      const int gutter = line_number_gutter_width();
      const int saved_dc = SaveDC(mem);
      if (gutter > 0) {
        IntersectClipRect(mem, editor.left + gutter, editor.top, editor.right, editor.bottom);
      }
      int start_logical = 1;
      std::size_t start_offset = 0;
      int start_y = 0;
      const int first_y = scroll_y_ - (editor.bottom - editor.top);
      for (int i = 0; i < static_cast<int>(line_ys_.size()); ++i) {
        if (line_ys_[static_cast<std::size_t>(i)] + line_heights_[static_cast<std::size_t>(i)] >
            first_y) {
          start_logical = i + 1;
          start_offset = line_starts_[static_cast<std::size_t>(i)];
          start_y = line_ys_[static_cast<std::size_t>(i)];
          break;
        }
      }
      walk_visual_lines(
          mem,
          text,
          wrap,
          content_w,
          tab_px,
          lh,
          [&](int, std::size_t start, std::size_t end) { return range_is_image(start, end, nullptr); },
          [&](int, std::size_t start, std::size_t end) { return range_line_height(start, end, lh); },
          [&](const VisualLine& line) {
            const int y = editor.top + pad_y + line.y - scroll_y_;
            if (y >= keep_bottom) {
              return false;
            }
            const int x0 = text_origin_x() - scroll_x_;
            if (line.image) {
              std::string filename;
              std::string path;
              if (range_is_image(line.start, line.end, &filename)) {
                path = app_->active_document().sidecar_dir();
                if (!path.empty() && path.back() != '\\' && path.back() != '/') {
                  path.push_back('\\');
                }
                path += filename;
              }
              if (y + line.height >= keep_top && y < keep_bottom && !path.empty()) {
                keep_paths.push_back(path);
              }
              if (y + line.height < editor.top || y >= editor.bottom) {
                return true;
              }
              const int img_w = image_display_width(line.start, line.end);
              if (selected && sel_end > line.start && sel_begin < line.end) {
                RECT hi{x0, y, x0 + img_w, y + line.height};
                FillRect(mem, &hi, reinterpret_cast<HBRUSH>(COLOR_HIGHLIGHT + 1));
              }
              const ScaledBitmap* bitmap =
                  path.empty() ? nullptr : cached_scaled_image(path, img_w);
              if (bitmap) {
                blit_bgra(mem, x0, y, *bitmap);
              } else {
                RECT box{x0, y, x0 + img_w, y + line.height};
                FillRect(mem, &box, reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1));
                const std::string name = path_file_name(path);
                const std::wstring wide = utf8_to_wide(name.empty() ? "image" : name, false);
                SetTextColor(mem, GetSysColor(COLOR_WINDOWTEXT));
                DrawTextW(
                    mem,
                    wide.c_str(),
                    static_cast<int>(wide.size()),
                    &box,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
              }
              if (image_line_selected(line.start, line.end)) {
                paint_image_handles(mem, ImageRect{x0, y, img_w, line.height}, dpi());
              }
              return true;
            }
            if (y + line.height < editor.top || y >= editor.bottom) {
              return true;
            }
            if (selected && sel_end > line.start && sel_begin < line.end) {
              const std::size_t a = sel_begin > line.start ? sel_begin : line.start;
              const std::size_t b = sel_end < line.end ? sel_end : line.end;
              const int sx = x0 + measure_range(mem, text, line.start, a, tab_px);
              const int ex = x0 + measure_range(mem, text, line.start, b, tab_px);
              RECT hi{sx, y, ex > sx ? ex : sx + 2, y + line.height};
              FillRect(mem, &hi, reinterpret_cast<HBRUSH>(COLOR_HIGHLIGHT + 1));
              if (a > line.start) {
                draw_range_text(mem, text, line.start, a, x0, y, tab_px, GetSysColor(COLOR_WINDOWTEXT));
              }
              draw_range_text(mem, text, a, b, sx, y, tab_px, GetSysColor(COLOR_HIGHLIGHTTEXT));
              if (b < line.end) {
                draw_range_text(mem, text, b, line.end, ex, y, tab_px, GetSysColor(COLOR_WINDOWTEXT));
              }
            } else {
              draw_range_text(
                  mem, text, line.start, line.end, x0, y, tab_px, GetSysColor(COLOR_WINDOWTEXT));
            }
            return true;
          },
          start_offset,
          start_y,
          start_logical);
      prune_image_cache(keep_paths);
      if (saved_dc != 0) {
        RestoreDC(mem, saved_dc);
      }
      if (show_numbers && gutter > 0) {
        RECT gutter_rc{editor.left, editor.top, editor.left + gutter, editor.bottom};
        FillRect(mem, &gutter_rc, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
        const COLORREF number_color = GetSysColor(COLOR_GRAYTEXT);
        walk_visual_lines(
            mem,
            text,
            wrap,
            content_w,
            tab_px,
            lh,
            [&](int, std::size_t start, std::size_t end) {
              return range_is_image(start, end, nullptr);
            },
            [&](int, std::size_t start, std::size_t end) { return range_line_height(start, end, lh); },
            [&](const VisualLine& line) {
              const int y = editor.top + pad_y + line.y - scroll_y_;
              if (y >= editor.bottom) {
                return false;
              }
              if (y + (line.image ? line.height : lh) < editor.top) {
                return true;
              }
              const bool first_row =
                  line.logical_line >= 1 &&
                  line.logical_line <= static_cast<int>(line_starts_.size()) &&
                  line.start == line_starts_[static_cast<std::size_t>(line.logical_line - 1)];
              if (!first_row) {
                return true;
              }
              wchar_t label[16];
              const int n = format_line_number(line.logical_line, label, 16);
              RECT num{editor.left, y, editor.left + gutter - pad_x, y + lh};
              SetTextColor(mem, number_color);
              DrawTextW(mem, label, n, &num, DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
              return true;
            },
            start_offset,
            start_y,
            start_logical);
      }

    }

    if (old_font) {
      SelectObject(mem, old_font);
    }
  }

  BitBlt(hdc, 0, 0, width, height, mem, 0, 0, SRCCOPY);
  SelectObject(mem, old_bmp);
  DeleteObject(bmp);
  DeleteDC(mem);
}

std::string WinPlatform::executable_dir() const {
  return parent_dir(module_path_utf8());
}

std::string WinPlatform::session_dir() const {
  if (session_dir_ready_) {
    return session_dir_cache_;
  }
  const std::string exe_dir = executable_dir();
  if (!exe_dir.empty()) {
    const std::string beside = exe_dir + "\\BareNotes.state";
    if (directory_is_writable(utf8_path_to_wide(beside))) {
      session_dir_cache_ = beside;
      session_dir_ready_ = true;
      return session_dir_cache_;
    }
  }
  const std::string temp = temp_dir_utf8();
  if (temp.empty()) {
    return {};
  }
  const std::string fallback = temp + "\\BareNotes.state";
  directory_is_writable(utf8_path_to_wide(fallback));
  session_dir_cache_ = fallback;
  session_dir_ready_ = true;
  return session_dir_cache_;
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

bool WinPlatform::delete_file(std::string_view path) const {
  return win_delete_file(path);
}

bool WinPlatform::list_files(std::string_view directory, std::vector<std::string>& names) const {
  return win_list_files(directory, names);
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

SavePrompt WinPlatform::show_save_prompt(std::string_view document_title) const {
  std::wstring title = utf8_to_wide(document_title, false);
  if (title.empty()) {
    title = L"Untitled";
  }
  std::wstring message = L"Do you want to save changes to ";
  message += title;
  message += L"?";
  const int result = MessageBoxW(
      hwnd_, message.c_str(), L"BareNotes", MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON1);
  if (result == IDYES) {
    return SavePrompt::Save;
  }
  if (result == IDNO) {
    return SavePrompt::Discard;
  }
  return SavePrompt::Cancel;
}

bool WinPlatform::show_font_dialog(std::string& family, int& size) const {
  LOGFONTW lf{};
  const int dpi_value = hwnd_ ? static_cast<int>(GetDpiForWindow(hwnd_)) : 96;
  lf.lfHeight = -MulDiv(size > 0 ? size : 11, dpi_value > 0 ? dpi_value : 96, 72);
  lf.lfWeight = FW_NORMAL;
  lf.lfCharSet = DEFAULT_CHARSET;
  lf.lfQuality = CLEARTYPE_QUALITY;
  const std::wstring face = utf8_to_wide(family.empty() ? "Consolas" : family, false);
  wcsncpy_s(lf.lfFaceName, face.c_str(), _TRUNCATE);

  CHOOSEFONTW cf{};
  cf.lStructSize = sizeof(cf);
  cf.hwndOwner = hwnd_;
  cf.lpLogFont = &lf;
  cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_FORCEFONTEXIST | CF_NOSCRIPTSEL;
  cf.iPointSize = (size > 0 ? size : 11) * 10;
  if (!ChooseFontW(&cf)) {
    return false;
  }
  family = wide_to_utf8(lf.lfFaceName);
  size = cf.iPointSize > 0 ? cf.iPointSize / 10 : size;
  if (size <= 0) {
    size = 11;
  }
  return !family.empty();
}

std::string WinPlatform::local_datetime_stamp() const {
  wchar_t time[64]{};
  wchar_t date[64]{};
  GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, nullptr, nullptr, time, 64);
  GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, nullptr, nullptr, date, 64);
  std::string stamp = wide_to_utf8(time);
  stamp += " ";
  stamp += wide_to_utf8(date);
  return stamp;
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
  ClipboardPayload payload;
  if (!OpenClipboard(hwnd_)) {
    return payload;
  }

  auto take_global_bytes = [](UINT format, std::vector<std::uint8_t>& out) {
    out.clear();
    const HANDLE data = GetClipboardData(format);
    if (!data) {
      return false;
    }
    const SIZE_T size = GlobalSize(data);
    const auto* bytes = static_cast<const std::uint8_t*>(GlobalLock(data));
    if (!bytes || size == 0) {
      if (bytes) {
        GlobalUnlock(data);
      }
      return false;
    }
    out.assign(bytes, bytes + size);
    GlobalUnlock(data);
    return true;
  };

  auto encode_bitmap_payload = [&](ScaledBitmap& bitmap) {
    std::vector<std::uint8_t> png;
    const bool ok = !bitmap.bgra.empty() && wic_encode_png(bitmap, png) && !png.empty();
    bitmap = {};
    if (!ok) {
      return false;
    }
    payload.kind = ClipboardKind::Bitmap;
    payload.bytes = std::move(png);
    return true;
  };

  if (IsClipboardFormatAvailable(CF_HDROP)) {
    const HANDLE data = GetClipboardData(CF_HDROP);
    if (data) {
      const HDROP drop = static_cast<HDROP>(data);
      const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
      std::vector<std::string> paths;
      bool all_images = count > 0;
      for (UINT i = 0; i < count; ++i) {
        const UINT chars = DragQueryFileW(drop, i, nullptr, 0);
        std::wstring wide(chars + 1, L'\0');
        DragQueryFileW(drop, i, wide.data(), chars + 1);
        wide.resize(chars);
        const std::string path = wide_to_utf8(wide);
        if (path.empty() || !path_looks_like_image(path)) {
          all_images = false;
          break;
        }
        paths.push_back(path);
      }
      if (all_images) {
        payload.kind = ClipboardKind::ImageFiles;
        payload.image_paths = std::move(paths);
        CloseClipboard();
        return payload;
      }
    }
  }

  const UINT png_format = RegisterClipboardFormatW(L"PNG");
  if (png_format != 0 && IsClipboardFormatAvailable(png_format)) {
    if (take_global_bytes(png_format, payload.bytes) && payload.bytes.size() >= 8) {
      payload.kind = ClipboardKind::Png;
      CloseClipboard();
      return payload;
    }
    payload.bytes.clear();
  }

  if (IsClipboardFormatAvailable(CF_DIBV5)) {
    std::vector<std::uint8_t> dib;
    ScaledBitmap bitmap;
    if (take_global_bytes(CF_DIBV5, dib) && dib_to_bgra(dib.data(), dib.size(), bitmap) &&
        encode_bitmap_payload(bitmap)) {
      CloseClipboard();
      return payload;
    }
  }

  if (IsClipboardFormatAvailable(CF_DIB)) {
    std::vector<std::uint8_t> dib;
    ScaledBitmap bitmap;
    if (take_global_bytes(CF_DIB, dib) && dib_to_bgra(dib.data(), dib.size(), bitmap) &&
        encode_bitmap_payload(bitmap)) {
      CloseClipboard();
      return payload;
    }
  }

  if (IsClipboardFormatAvailable(CF_BITMAP)) {
    const HANDLE data = GetClipboardData(CF_BITMAP);
    ScaledBitmap bitmap;
    if (data && hbitmap_to_bgra(static_cast<HBITMAP>(data), bitmap) && encode_bitmap_payload(bitmap)) {
      CloseClipboard();
      return payload;
    }
  }

  if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
    const HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data) {
      const auto* wide = static_cast<const wchar_t*>(GlobalLock(data));
      if (wide) {
        payload.text = wide_to_utf8(wide);
        payload.kind = ClipboardKind::Text;
        GlobalUnlock(data);
      }
    }
  } else if (IsClipboardFormatAvailable(CF_TEXT)) {
    const HANDLE data = GetClipboardData(CF_TEXT);
    if (data) {
      const auto* ansi = static_cast<const char*>(GlobalLock(data));
      if (ansi) {
        std::string utf8;
        if (ansi_to_utf8(ansi, utf8)) {
          payload.text = std::move(utf8);
          payload.kind = ClipboardKind::Text;
        }
        GlobalUnlock(data);
      }
    }
  }
  CloseClipboard();
  return payload;
}

bool WinPlatform::write_clipboard_text(std::string_view text) const {
  const std::wstring wide = utf8_to_wide(text, false);
  if (!OpenClipboard(hwnd_)) {
    return false;
  }
  EmptyClipboard();
  const std::size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
  const HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (!mem) {
    CloseClipboard();
    return false;
  }
  auto* dest = static_cast<wchar_t*>(GlobalLock(mem));
  if (!dest) {
    GlobalFree(mem);
    CloseClipboard();
    return false;
  }
  if (!wide.empty()) {
    std::memcpy(dest, wide.data(), wide.size() * sizeof(wchar_t));
  }
  dest[wide.size()] = L'\0';
  GlobalUnlock(mem);
  if (!SetClipboardData(CF_UNICODETEXT, mem)) {
    GlobalFree(mem);
    CloseClipboard();
    return false;
  }
  CloseClipboard();
  return true;
}

bool WinPlatform::write_clipboard_image(
    std::string_view text,
    const std::vector<std::uint8_t>& png,
    const std::vector<std::string>& file_paths) const {
  if (!OpenClipboard(hwnd_)) {
    return false;
  }
  EmptyClipboard();
  bool wrote = false;

  const std::wstring wide = utf8_to_wide(text, false);
  const std::size_t text_bytes = (wide.size() + 1) * sizeof(wchar_t);
  std::vector<wchar_t> text_buf(wide.size() + 1, L'\0');
  if (!wide.empty()) {
    std::memcpy(text_buf.data(), wide.data(), wide.size() * sizeof(wchar_t));
  }
  if (HGLOBAL mem = copy_global(text_buf.data(), text_bytes)) {
    if (SetClipboardData(CF_UNICODETEXT, mem)) {
      wrote = true;
    } else {
      GlobalFree(mem);
    }
  }

  if (!png.empty()) {
    const UINT png_format = RegisterClipboardFormatW(L"PNG");
    if (png_format != 0) {
      if (HGLOBAL mem = copy_global(png.data(), png.size())) {
        if (!SetClipboardData(png_format, mem)) {
          GlobalFree(mem);
        } else {
          wrote = true;
        }
      }
    }
    ScaledBitmap bitmap;
    std::vector<std::uint8_t> dib;
    if (wic_png_bytes_to_bgra(png.data(), png.size(), bitmap) && bgra_to_dib(bitmap, dib)) {
      bitmap = {};
      if (HGLOBAL mem = copy_global(dib.data(), dib.size())) {
        if (!SetClipboardData(CF_DIB, mem)) {
          GlobalFree(mem);
        } else {
          wrote = true;
        }
      }
    }
    bitmap = {};
  }

  if (!file_paths.empty()) {
    std::wstring packed;
    for (const std::string& path : file_paths) {
      packed += utf8_path_to_wide(path);
      packed.push_back(L'\0');
    }
    packed.push_back(L'\0');
    const std::size_t bytes = sizeof(DROPFILES) + packed.size() * sizeof(wchar_t);
    std::vector<std::uint8_t> block(bytes, 0);
    auto* drop = reinterpret_cast<DROPFILES*>(block.data());
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    std::memcpy(block.data() + sizeof(DROPFILES), packed.data(), packed.size() * sizeof(wchar_t));
    if (HGLOBAL mem = copy_global(block.data(), block.size())) {
      if (!SetClipboardData(CF_HDROP, mem)) {
        GlobalFree(mem);
      } else {
        wrote = true;
      }
    }
  }

  CloseClipboard();
  return wrote;
}

bool WinPlatform::read_image_size(std::string_view path, int& width, int& height) const {
  return wic_read_image_size(path, width, height);
}

bool WinPlatform::decode_image_scaled(std::string_view path, int pixel_width, ScaledBitmap& out) const {
  return wic_decode_image_scaled(path, pixel_width, out);
}

bool WinPlatform::encode_png(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& out) const {
  return wic_encode_png(bitmap, out);
}

bool WinPlatform::encode_png_from_file(std::string_view path, std::vector<std::uint8_t>& out) const {
  return wic_encode_png_from_file(path, out);
}

void WinPlatform::handle_drop_files(HDROP drop) {
  if (!drop) {
    return;
  }
  std::vector<std::string> paths;
  if (app_) {
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < count; ++i) {
      const UINT chars = DragQueryFileW(drop, i, nullptr, 0);
      std::wstring wide(chars + 1, L'\0');
      DragQueryFileW(drop, i, wide.data(), chars + 1);
      wide.resize(chars);
      if (wide.empty()) {
        continue;
      }
      const DWORD attrs = GetFileAttributesW(wide.c_str());
      if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        continue;
      }
      const std::string path = wide_to_utf8(wide);
      if (!path.empty()) {
        paths.push_back(path);
      }
    }
    if (!paths.empty()) {
      app_->drop_paths(paths);
    }
  }
  DragFinish(drop);
  if (!paths.empty()) {
    after_edit();
  }
}

}  // namespace bn
