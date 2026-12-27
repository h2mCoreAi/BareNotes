#pragma once

#include "platform/platform.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace bn {

bool wic_read_image_size(std::string_view path, int& width, int& height);
bool wic_decode_image_scaled(std::string_view path, int pixel_width, ScaledBitmap& out);
bool wic_encode_png(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& out);
bool wic_encode_png_from_file(std::string_view path, std::vector<std::uint8_t>& out);
bool wic_png_bytes_to_bgra(const std::uint8_t* data, std::size_t size, ScaledBitmap& out);
bool dib_to_bgra(const void* dib, std::size_t size, ScaledBitmap& out);
bool hbitmap_to_bgra(HBITMAP bitmap, ScaledBitmap& out);
bool bgra_to_dib(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& dib);
bool path_looks_like_image(std::string_view path);

}  // namespace bn
