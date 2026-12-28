#pragma once

#include <windows.h>

namespace bn {

constexpr int kMinImageDisplayWidth = 16;

enum class ImageHandle {
  None = 0,
  NW,
  N,
  NE,
  E,
  SE,
  S,
  SW,
  W
};

struct ImageRect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
};

int image_handle_size(int dpi);
int shown_image_width(int stored_width, int natural_width, int content_width);
int scaled_image_height(int natural_width, int natural_height, int shown_width);
ImageHandle hit_image_handle(const ImageRect& rect, int x, int y, int dpi);
LPCWSTR cursor_for_image_handle(ImageHandle handle);
int preview_width_for_handle(
    ImageHandle handle,
    const ImageRect& start_rect,
    int mouse_x,
    int mouse_y,
    int natural_width,
    int natural_height,
    int min_width,
    int max_width);
void paint_image_handles(HDC hdc, const ImageRect& rect, int dpi);

}  // namespace bn
