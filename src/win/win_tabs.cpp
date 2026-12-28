#include "win/win_tabs.hpp"

#include <windowsx.h>
#include <commctrl.h>

namespace bn {
namespace {

constexpr wchar_t kPlusClass[] = L"BareNotesTabPlus";
constexpr UINT_PTR kTabSubclassId = 1;
constexpr int kPlusWidth96 = 22;
constexpr int kCloseSize96 = 11;
constexpr int kCloseMargin96 = 5;

void draw_plus(HDC hdc, const RECT& rc, int dpi) {
  const int cx = (rc.left + rc.right) / 2;
  const int cy = (rc.top + rc.bottom) / 2;
  const int arm = MulDiv(5, dpi, 96);
  const int thick = MulDiv(1, dpi, 96) > 1 ? MulDiv(1, dpi, 96) : 1;
  HPEN pen = CreatePen(PS_SOLID, thick, GetSysColor(COLOR_BTNTEXT));
  HGDIOBJ old = SelectObject(hdc, pen);
  MoveToEx(hdc, cx - arm, cy, nullptr);
  LineTo(hdc, cx + arm + 1, cy);
  MoveToEx(hdc, cx, cy - arm, nullptr);
  LineTo(hdc, cx, cy + arm + 1);
  SelectObject(hdc, old);
  DeleteObject(pen);
}

void draw_close(HDC hdc, const RECT& rc, int dpi) {
  const int inset = MulDiv(2, dpi, 96);
  const int thick = MulDiv(1, dpi, 96) > 1 ? MulDiv(1, dpi, 96) : 1;
  HPEN pen = CreatePen(PS_SOLID, thick, GetSysColor(COLOR_BTNTEXT));
  HGDIOBJ old = SelectObject(hdc, pen);
  MoveToEx(hdc, rc.left + inset, rc.top + inset, nullptr);
  LineTo(hdc, rc.right - inset, rc.bottom - inset);
  MoveToEx(hdc, rc.right - inset - 1, rc.top + inset, nullptr);
  LineTo(hdc, rc.left + inset - 1, rc.bottom - inset);
  SelectObject(hdc, old);
  DeleteObject(pen);
}

bool tabs_overflow(HWND tabs, int client_width, int plus_w) {
  const HWND updown = FindWindowExW(tabs, nullptr, UPDOWN_CLASSW, nullptr);
  if (updown && IsWindowVisible(updown)) {
    return true;
  }
  const int count = TabCtrl_GetItemCount(tabs);
  if (count <= 0) {
    return plus_w > client_width;
  }
  RECT first{};
  RECT last{};
  if (!TabCtrl_GetItemRect(tabs, 0, &first) || !TabCtrl_GetItemRect(tabs, count - 1, &last)) {
    return true;
  }
  RECT tabs_client{};
  GetClientRect(tabs, &tabs_client);
  return first.left < 0 || last.right > tabs_client.right || last.right + plus_w > client_width;
}

}  // namespace

void TabChrome::register_plus_class(HINSTANCE instance) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  if (GetClassInfoExW(instance, kPlusClass, &wc)) {
    return;
  }
  wc = {};
  wc.cbSize = sizeof(wc);
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = plus_proc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = kPlusClass;
  RegisterClassExW(&wc);
}

void TabChrome::attach(HWND parent, HWND tabs, HINSTANCE instance) {
  parent_ = parent;
  tabs_ = tabs;
  instance_ = instance;
  register_plus_class(instance);
  plus_ = CreateWindowExW(
      0,
      kPlusClass,
      L"+",
      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
      0,
      0,
      0,
      0,
      parent,
      nullptr,
      instance,
      this);
  if (tabs_) {
    SetWindowSubclass(tabs_, tab_proc, kTabSubclassId, reinterpret_cast<DWORD_PTR>(this));
  }
  prepare(dpi_);
}

void TabChrome::prepare(int dpi) {
  dpi_ = dpi > 0 ? dpi : 96;
  apply_padding(dpi_);
}

void TabChrome::apply_padding(int dpi) {
  if (!tabs_) {
    return;
  }
  const int pad_x = MulDiv(8, dpi, 96) + close_size();
  const int pad_y = MulDiv(3, dpi, 96);
  TabCtrl_SetPadding(tabs_, pad_x, pad_y);
}

int TabChrome::plus_width() const {
  return MulDiv(kPlusWidth96, dpi_, 96);
}

int TabChrome::close_size() const {
  const int size = MulDiv(kCloseSize96, dpi_, 96);
  return size > 8 ? size : 8;
}

RECT TabChrome::close_rect(const RECT& tab_item) const {
  RECT close{};
  const int size = close_size();
  const int margin = MulDiv(kCloseMargin96, dpi_, 96);
  close.right = tab_item.right - margin;
  close.left = close.right - size;
  close.top = tab_item.top + ((tab_item.bottom - tab_item.top) - size) / 2;
  close.bottom = close.top + size;
  if (close.left < tab_item.left) {
    close.left = tab_item.left;
  }
  return close;
}

int TabChrome::hit_close(HWND tabs, int x, int y) const {
  TCHITTESTINFO hit{};
  hit.pt.x = x;
  hit.pt.y = y;
  const int index = TabCtrl_HitTest(tabs, &hit);
  if (index < 0) {
    return -1;
  }
  RECT item{};
  if (!TabCtrl_GetItemRect(tabs, index, &item)) {
    return -1;
  }
  const RECT close = close_rect(item);
  POINT pt{x, y};
  return PtInRect(&close, pt) ? index : -1;
}

void TabChrome::set_hover(int index) {
  if (hover_ == index) {
    return;
  }
  hover_ = index;
  if (tabs_) {
    InvalidateRect(tabs_, nullptr, TRUE);
  }
}

void TabChrome::finish_close() {
  close_pending_ = false;
}

LRESULT TabChrome::custom_draw(NMCUSTOMDRAW* draw) {
  if (!draw) {
    return CDRF_DODEFAULT;
  }
  if (draw->dwDrawStage == CDDS_PREPAINT) {
    return CDRF_NOTIFYITEMDRAW;
  }
  if (draw->dwDrawStage == CDDS_ITEMPREPAINT) {
    return CDRF_NOTIFYPOSTPAINT;
  }
  if (draw->dwDrawStage == CDDS_ITEMPOSTPAINT && static_cast<int>(draw->dwItemSpec) == hover_) {
    RECT item{};
    if (tabs_ && TabCtrl_GetItemRect(tabs_, hover_, &item)) {
      draw_close(draw->hdc, close_rect(item), dpi_);
    }
  }
  return CDRF_DODEFAULT;
}

void TabChrome::layout(int client_width, int bar_height, int dpi) {
  dpi_ = dpi > 0 ? dpi : 96;
  apply_padding(dpi_);
  if (!tabs_ || !plus_) {
    return;
  }
  const int plus_w = plus_width();
  MoveWindow(tabs_, 0, 0, client_width, bar_height, TRUE);
  int plus_x = client_width - plus_w;
  if (!tabs_overflow(tabs_, client_width, plus_w)) {
    const int count = TabCtrl_GetItemCount(tabs_);
    if (count > 0) {
      RECT last{};
      if (TabCtrl_GetItemRect(tabs_, count - 1, &last)) {
        plus_x = last.right;
      }
    } else {
      plus_x = 0;
    }
    if (plus_x + plus_w > client_width) {
      plus_x = client_width - plus_w;
    }
  } else {
    const int tab_w = client_width - plus_w;
    MoveWindow(tabs_, 0, 0, tab_w > 0 ? tab_w : client_width, bar_height, TRUE);
    plus_x = client_width - plus_w;
  }
  if (plus_x < 0) {
    plus_x = 0;
  }
  MoveWindow(plus_, plus_x, 0, plus_w, bar_height, TRUE);
  SetWindowPos(
      plus_,
      HWND_TOP,
      0,
      0,
      0,
      0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void TabChrome::sync(int dpi) {
  hover_ = -1;
  tracking_ = false;
  if (parent_) {
    RECT client{};
    GetClientRect(parent_, &client);
    RECT plus_rc{};
    if (plus_) {
      GetWindowRect(plus_, &plus_rc);
    }
    const int bar_height = plus_ ? (plus_rc.bottom - plus_rc.top) : MulDiv(26, dpi, 96);
    layout(client.right, bar_height > 0 ? bar_height : MulDiv(26, dpi, 96), dpi);
  }
}

LRESULT CALLBACK TabChrome::plus_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  TabChrome* self = nullptr;
  if (msg == WM_NCCREATE) {
    const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<TabChrome*>(create->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  } else {
    self = reinterpret_cast<TabChrome*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (!self) {
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }

  switch (msg) {
    case WM_MOUSEMOVE: {
      if (!self->plus_hot_) {
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = hwnd;
        TrackMouseEvent(&track);
        self->plus_hot_ = true;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      self->plus_hot_ = false;
      self->plus_down_ = false;
      self->plus_armed_ = false;
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_LBUTTONDOWN:
      self->plus_down_ = true;
      self->plus_armed_ = true;
      SetCapture(hwnd);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_LBUTTONDBLCLK:
      self->plus_down_ = true;
      SetCapture(hwnd);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_LBUTTONUP: {
      const bool armed = self->plus_armed_;
      self->plus_down_ = false;
      self->plus_armed_ = false;
      if (GetCapture() == hwnd) {
        ReleaseCapture();
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      RECT rc{};
      GetClientRect(hwnd, &rc);
      if (armed && PtInRect(&rc, pt) && self->parent_) {
        PostMessageW(self->parent_, kTabChromeNew, 0, 0);
      }
      return 0;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      const int fill = self->plus_down_ ? COLOR_3DSHADOW : (self->plus_hot_ ? COLOR_3DHILIGHT : COLOR_BTNFACE);
      FillRect(hdc, &rc, reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(fill + 1)));
      draw_plus(hdc, rc, self->dpi_);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK TabChrome::tab_proc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR id,
    DWORD_PTR ref) {
  auto* self = reinterpret_cast<TabChrome*>(ref);
  if (!self) {
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }

  switch (msg) {
    case WM_MOUSEMOVE: {
      if (!self->tracking_) {
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = hwnd;
        TrackMouseEvent(&track);
        self->tracking_ = true;
      }
      TCHITTESTINFO hit{};
      hit.pt.x = GET_X_LPARAM(lparam);
      hit.pt.y = GET_Y_LPARAM(lparam);
      self->set_hover(TabCtrl_HitTest(hwnd, &hit));
      break;
    }
    case WM_MOUSELEAVE:
      self->tracking_ = false;
      self->set_hover(-1);
      break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
      TCHITTESTINFO hit{};
      hit.pt.x = GET_X_LPARAM(lparam);
      hit.pt.y = GET_Y_LPARAM(lparam);
      self->set_hover(TabCtrl_HitTest(hwnd, &hit));
      const int close = self->hit_close(hwnd, hit.pt.x, hit.pt.y);
      if (close >= 0 && close == self->hover_ && self->parent_) {
        if (msg == WM_LBUTTONDOWN && !self->close_pending_) {
          self->close_pending_ = true;
          PostMessageW(self->parent_, kTabChromeClose, static_cast<WPARAM>(close), 0);
        }
        return 0;
      }
      break;
    }
    case WM_NCDESTROY:
      RemoveWindowSubclass(hwnd, tab_proc, id);
      break;
    default:
      break;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

}  // namespace bn
