#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bn {

class App;

enum class ClipboardKind {
  Empty,
  ImageFiles,
  Png,
  Bitmap,
  Text
};

struct ClipboardPayload {
  ClipboardKind kind = ClipboardKind::Empty;
  std::vector<std::string> image_paths;
  std::vector<std::uint8_t> bytes;
  std::string text;
};

struct ScaledBitmap {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> bgra;
};

class Platform {
 public:
  virtual ~Platform() = default;

  virtual int run(App& app) = 0;

  virtual std::string executable_dir() const = 0;
  virtual std::string session_dir() const = 0;

  virtual bool read_file(std::string_view path, std::vector<std::uint8_t>& out) const = 0;
  virtual bool write_file(std::string_view path, const std::uint8_t* data, std::size_t size) const = 0;
  virtual bool replace_file(std::string_view temp_path, std::string_view dest_path) const = 0;
  virtual bool file_exists(std::string_view path) const = 0;
  virtual bool create_directories(std::string_view path) const = 0;

  virtual bool show_open_dialog(std::string& path) const = 0;
  virtual bool show_save_dialog(std::string_view suggested_name, std::string& path) const = 0;
  virtual void show_error(std::string_view message) const = 0;

  virtual bool ansi_to_utf8(std::string_view ansi, std::string& utf8) const = 0;
  virtual bool utf8_to_ansi(std::string_view utf8, std::string& ansi, bool& lossy) const = 0;

  virtual ClipboardPayload read_clipboard() const = 0;
  virtual bool write_clipboard_text(std::string_view text) const = 0;

  virtual bool decode_image_scaled(std::string_view path, int pixel_width, ScaledBitmap& out) const = 0;
  virtual bool encode_png(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& out) const = 0;
};

}  // namespace bn
