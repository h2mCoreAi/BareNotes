#pragma once

#include <windows.h>
#include <commctrl.h>

namespace bn {

constexpr UINT kTabChromeNew = WM_APP + 43;
constexpr UINT kTabChromeClose = WM_APP + 44;

class TabChrome {
 public:
  TabChrome() = default;
  TabChrome(const TabChrome&) = delete;
  TabChrome& operator=(const TabChrome&) = delete;

  void attach(HWND parent, HWND tabs, HINSTANCE instance);
  void prepare(int dpi);
  void layout(int client_width, int bar_height, int dpi);
  void sync(int dpi);
  void finish_close();
  LRESULT custom_draw(NMCUSTOMDRAW* draw);
  HWND plus() const { return plus_; }

 private:
  static LRESULT CALLBACK plus_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK tab_proc(
      HWND hwnd,
      UINT msg,
      WPARAM wparam,
      LPARAM lparam,
      UINT_PTR id,
      DWORD_PTR ref);

  void register_plus_class(HINSTANCE instance);
  void apply_padding(int dpi);
  void set_hover(int index);
  int hit_close(HWND tabs, int x, int y) const;
  RECT close_rect(const RECT& tab_item) const;
  int plus_width() const;
  int close_size() const;

  HWND parent_ = nullptr;
  HWND tabs_ = nullptr;
  HWND plus_ = nullptr;
  HINSTANCE instance_ = nullptr;
  int dpi_ = 96;
  int hover_ = -1;
  bool tracking_ = false;
  bool plus_hot_ = false;
  bool plus_down_ = false;
  bool plus_armed_ = false;
  bool close_pending_ = false;
};

}  // namespace bn
