#include "win/win_image_resize.hpp"

#include <windows.h>

namespace bn {
namespace {

int clamp_int(int value, int lo, int hi) {
  if (value < lo) {
    return lo;
  }
  if (value > hi) {
    return hi;
  }
  return value;
}

int dist2(int ax, int ay, int bx, int by) {
  const int dx = ax - bx;
  const int dy = ay - by;
  return dx * dx + dy * dy;
}

void handle_centers(const ImageRect& rect, POINT out[8]) {
  const int left = rect.x;
  const int top = rect.y;
  const int right = rect.x + (rect.w > 0 ? rect.w : 0);
  const int bottom = rect.y + (rect.h > 0 ? rect.h : 0);
  const int mid_x = left + (right - left) / 2;
  const int mid_y = top + (bottom - top) / 2;
  out[0] = POINT{left, top};
  out[1] = POINT{mid_x, top};
  out[2] = POINT{right, top};
  out[3] = POINT{right, mid_y};
  out[4] = POINT{right, bottom};
  out[5] = POINT{mid_x, bottom};
  out[6] = POINT{left, bottom};
  out[7] = POINT{left, mid_y};
}

ImageHandle handle_at(int index) {
  static constexpr ImageHandle kHandles[8] = {
      ImageHandle::NW,
      ImageHandle::N,
      ImageHandle::NE,
      ImageHandle::E,
      ImageHandle::SE,
      ImageHandle::S,
      ImageHandle::SW,
      ImageHandle::W};
  if (index < 0 || index > 7) {
    return ImageHandle::None;
  }
  return kHandles[index];
}

int width_from_horizontal(ImageHandle handle, const ImageRect& start, int mouse_x) {
  switch (handle) {
    case ImageHandle::W:
    case ImageHandle::NW:
    case ImageHandle::SW:
      return (start.x + start.w) - mouse_x;
    case ImageHandle::E:
    case ImageHandle::NE:
    case ImageHandle::SE:
      return mouse_x - start.x;
    default:
      return start.w;
  }
}

int height_from_vertical(ImageHandle handle, const ImageRect& start, int mouse_y) {
  switch (handle) {
    case ImageHandle::N:
    case ImageHandle::NW:
    case ImageHandle::NE:
      return (start.y + start.h) - mouse_y;
    case ImageHandle::S:
    case ImageHandle::SW:
    case ImageHandle::SE:
      return mouse_y - start.y;
    default:
      return start.h;
  }
}

void corner_from_width(
    ImageHandle handle,
    const ImageRect& start,
    int width,
    int height,
    int& x,
    int& y) {
  switch (handle) {
    case ImageHandle::NW:
      x = start.x + start.w - width;
      y = start.y + start.h - height;
      break;
    case ImageHandle::NE:
      x = start.x + width;
      y = start.y + start.h - height;
      break;
    case ImageHandle::SW:
      x = start.x + start.w - width;
      y = start.y + height;
      break;
    case ImageHandle::SE:
    default:
      x = start.x + width;
      y = start.y + height;
      break;
  }
}

}  // namespace

int image_handle_size(int dpi) {
  const int size = MulDiv(7, dpi > 0 ? dpi : 96, 96);
  return size < 5 ? 5 : size;
}

int shown_image_width(int stored_width, int natural_width, int content_width) {
  if (content_width < 1) {
    content_width = 1;
  }
  if (natural_width < 1) {
    return content_width;
  }
  int width = stored_width > 0 ? stored_width : natural_width;
  if (width > natural_width) {
    width = natural_width;
  }
  if (stored_width > 0) {
    const int min_width =
        natural_width < kMinImageDisplayWidth ? natural_width : kMinImageDisplayWidth;
    if (width < min_width) {
      width = min_width;
    }
  }
  if (width > content_width) {
    width = content_width;
  }
  return width < 1 ? 1 : width;
}

int scaled_image_height(int natural_width, int natural_height, int shown_width) {
  if (natural_width < 1 || natural_height < 1) {
    return 1;
  }
  if (shown_width < 1) {
    shown_width = 1;
  }
  int height = static_cast<int>(
      (static_cast<long long>(natural_height) * shown_width + natural_width / 2) / natural_width);
  return height < 1 ? 1 : height;
}

ImageHandle hit_image_handle(const ImageRect& rect, int x, int y, int dpi) {
  if (rect.w < 1 || rect.h < 1) {
    return ImageHandle::None;
  }
  POINT centers[8]{};
  handle_centers(rect, centers);
  const int slop = image_handle_size(dpi) / 2 + 2;
  ImageHandle best = ImageHandle::None;
  int best_dist = slop * slop + 1;
  for (int i = 0; i < 8; ++i) {
    if (x < centers[i].x - slop || x > centers[i].x + slop || y < centers[i].y - slop ||
        y > centers[i].y + slop) {
      continue;
    }
    const int d = dist2(x, y, centers[i].x, centers[i].y);
    if (d < best_dist) {
      best_dist = d;
      best = handle_at(i);
    }
  }
  return best;
}

LPCWSTR cursor_for_image_handle(ImageHandle handle) {
  switch (handle) {
    case ImageHandle::N:
    case ImageHandle::S:
      return IDC_SIZENS;
    case ImageHandle::E:
    case ImageHandle::W:
      return IDC_SIZEWE;
    case ImageHandle::NW:
    case ImageHandle::SE:
      return IDC_SIZENWSE;
    case ImageHandle::NE:
    case ImageHandle::SW:
      return IDC_SIZENESW;
    case ImageHandle::None:
    default:
      return IDC_ARROW;
  }
}

int preview_width_for_handle(
    ImageHandle handle,
    const ImageRect& start_rect,
    int mouse_x,
    int mouse_y,
    int natural_width,
    int natural_height,
    int min_width,
    int max_width) {
  if (max_width < 1) {
    max_width = 1;
  }
  if (min_width < 1) {
    min_width = 1;
  }
  if (min_width > max_width) {
    min_width = max_width;
  }
  if (handle == ImageHandle::None || start_rect.w < 1) {
    return clamp_int(start_rect.w, min_width, max_width);
  }

  int proposed = start_rect.w;
  if (handle == ImageHandle::E || handle == ImageHandle::W) {
    proposed = width_from_horizontal(handle, start_rect, mouse_x);
  } else if (handle == ImageHandle::N || handle == ImageHandle::S) {
    const int height = height_from_vertical(handle, start_rect, mouse_y);
    if (natural_height > 0) {
      proposed = static_cast<int>(
          (static_cast<long long>(height) * natural_width + natural_height / 2) / natural_height);
    }
  } else {
    const int width_x = width_from_horizontal(handle, start_rect, mouse_x);
    const int height_y = height_from_vertical(handle, start_rect, mouse_y);
    int width_y = width_x;
    if (natural_height > 0) {
      width_y = static_cast<int>(
          (static_cast<long long>(height_y) * natural_width + natural_height / 2) / natural_height);
    }
    const int height_from_x = scaled_image_height(natural_width, natural_height, width_x);
    const int height_from_y = scaled_image_height(natural_width, natural_height, width_y);
    int cx = 0;
    int cy = 0;
    int dx = 0;
    int dy = 0;
    corner_from_width(handle, start_rect, width_x, height_from_x, cx, cy);
    corner_from_width(handle, start_rect, width_y, height_from_y, dx, dy);
    proposed = dist2(mouse_x, mouse_y, cx, cy) <= dist2(mouse_x, mouse_y, dx, dy) ? width_x : width_y;
  }
  return clamp_int(proposed, min_width, max_width);
}

void paint_image_handles(HDC hdc, const ImageRect& rect, int dpi) {
  if (!hdc || rect.w < 1 || rect.h < 1) {
    return;
  }
  POINT centers[8]{};
  handle_centers(rect, centers);
  const int size = image_handle_size(dpi);
  const int half = size / 2;
  HBRUSH fill = CreateSolidBrush(RGB(255, 255, 255));
  HPEN border = CreatePen(PS_SOLID, 1, RGB(32, 32, 32));
  HGDIOBJ old_brush = SelectObject(hdc, fill);
  HGDIOBJ old_pen = SelectObject(hdc, border);
  for (int i = 0; i < 8; ++i) {
    Rectangle(
        hdc,
        centers[i].x - half,
        centers[i].y - half,
        centers[i].x - half + size,
        centers[i].y - half + size);
  }
  SelectObject(hdc, old_brush);
  SelectObject(hdc, old_pen);
  DeleteObject(fill);
  DeleteObject(border);
}

}  // namespace bn
