#pragma once

#include "platform/platform.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace bn {

class App;

class LinuxPlatform final : public Platform {
 public:
  explicit LinuxPlatform(std::vector<std::string> startup_paths);

  int run(App& app) override;
  std::vector<std::string> startup_paths() const override;

  std::string executable_dir() const override;
  std::string session_dir() const override;

  bool read_file(std::string_view path, std::vector<std::uint8_t>& out) const override;
  bool write_file(std::string_view path, const std::uint8_t* data, std::size_t size) const override;
  bool replace_file(std::string_view temp_path, std::string_view dest_path) const override;
  bool file_exists(std::string_view path) const override;
  bool create_directories(std::string_view path) const override;
  bool delete_file(std::string_view path) const override;
  bool list_files(std::string_view directory, std::vector<std::string>& names) const override;

  bool show_open_dialog(std::string& path) const override;
  bool show_save_dialog(std::string_view suggested_name, std::string& path) const override;
  SavePrompt show_save_prompt(std::string_view document_title) const override;
  bool show_font_dialog(std::string& family, int& size) const override;
  void show_error(std::string_view message) const override;
  std::string local_datetime_stamp() const override;

  bool ansi_to_utf8(std::string_view ansi, std::string& utf8) const override;
  bool utf8_to_ansi(std::string_view utf8, std::string& ansi, bool& lossy) const override;

  ClipboardPayload read_clipboard() const override;
  bool write_clipboard_text(std::string_view text) const override;
  bool write_clipboard_image(
      std::string_view text,
      const std::vector<std::uint8_t>& png,
      const std::vector<std::string>& file_paths) const override;
  bool read_image_size(std::string_view path, int& width, int& height) const override;

  bool decode_image_scaled(std::string_view path, int pixel_width, ScaledBitmap& out) const override;
  bool encode_png(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& out) const override;
  bool encode_png_from_file(std::string_view path, std::vector<std::uint8_t>& out) const override;

  bool show_page_setup() override;
  bool print_document(App& app) override;

 private:
  std::vector<std::string> startup_paths_;
};

}  // namespace bn
