#pragma once

#include "platform/platform.hpp"

#include <windows.h>

namespace bn {

class App;

class WinPlatform final : public Platform {
 public:
  WinPlatform(HINSTANCE instance, int show_command);
  ~WinPlatform() override;

  int run(App& app) override;

  std::string executable_dir() const override;
  std::string session_dir() const override;

  bool read_file(std::string_view path, std::vector<std::uint8_t>& out) const override;
  bool write_file(std::string_view path, const std::uint8_t* data, std::size_t size) const override;
  bool replace_file(std::string_view temp_path, std::string_view dest_path) const override;
  bool file_exists(std::string_view path) const override;
  bool create_directories(std::string_view path) const override;

  bool show_open_dialog(std::string& path) const override;
  bool show_save_dialog(std::string_view suggested_name, std::string& path) const override;
  void show_error(std::string_view message) const override;

  bool ansi_to_utf8(std::string_view ansi, std::string& utf8) const override;
  bool utf8_to_ansi(std::string_view utf8, std::string& ansi, bool& lossy) const override;

  ClipboardPayload read_clipboard() const override;
  bool write_clipboard_text(std::string_view text) const override;

  bool decode_image_scaled(std::string_view path, int pixel_width, ScaledBitmap& out) const override;
  bool encode_png(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& out) const override;

 private:
  static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

  LRESULT handle_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void layout();
  void refresh_chrome();
  void sync_tabs();
  void paint(HDC hdc, const RECT& client);
  int tab_bar_height() const;
  int dpi() const;
  void ensure_font();
  void destroy_font();

  HINSTANCE instance_;
  int show_command_;
  App* app_ = nullptr;
  mutable HWND hwnd_ = nullptr;
  HWND tab_ = nullptr;
  HFONT font_ = nullptr;
  HACCEL accel_ = nullptr;
};

}  // namespace bn
