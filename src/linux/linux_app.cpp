#include "linux/linux_app.hpp"

#include <utility>

namespace bn {

LinuxPlatform::LinuxPlatform(std::vector<std::string> startup_paths)
    : startup_paths_(std::move(startup_paths)) {}

int LinuxPlatform::run(App&) {
  return 1;
}

std::vector<std::string> LinuxPlatform::startup_paths() const {
  return startup_paths_;
}

std::string LinuxPlatform::executable_dir() const {
  return {};
}

std::string LinuxPlatform::session_dir() const {
  return {};
}

bool LinuxPlatform::read_file(std::string_view, std::vector<std::uint8_t>& out) const {
  out.clear();
  return false;
}

bool LinuxPlatform::write_file(std::string_view, const std::uint8_t*, std::size_t) const {
  return false;
}

bool LinuxPlatform::replace_file(std::string_view, std::string_view) const {
  return false;
}

bool LinuxPlatform::file_exists(std::string_view) const {
  return false;
}

bool LinuxPlatform::create_directories(std::string_view) const {
  return false;
}

bool LinuxPlatform::delete_file(std::string_view) const {
  return false;
}

bool LinuxPlatform::list_files(std::string_view, std::vector<std::string>& names) const {
  names.clear();
  return false;
}

bool LinuxPlatform::show_open_dialog(std::string& path) const {
  path.clear();
  return false;
}

bool LinuxPlatform::show_save_dialog(std::string_view, std::string& path) const {
  path.clear();
  return false;
}

SavePrompt LinuxPlatform::show_save_prompt(std::string_view) const {
  return SavePrompt::Cancel;
}

bool LinuxPlatform::show_font_dialog(std::string&, int&) const {
  return false;
}

void LinuxPlatform::show_error(std::string_view) const {}

std::string LinuxPlatform::local_datetime_stamp() const {
  return {};
}

bool LinuxPlatform::ansi_to_utf8(std::string_view, std::string& utf8) const {
  utf8.clear();
  return false;
}

bool LinuxPlatform::utf8_to_ansi(std::string_view, std::string& ansi, bool& lossy) const {
  ansi.clear();
  lossy = false;
  return false;
}

ClipboardPayload LinuxPlatform::read_clipboard() const {
  return {};
}

bool LinuxPlatform::write_clipboard_text(std::string_view) const {
  return false;
}

bool LinuxPlatform::write_clipboard_image(
    std::string_view,
    const std::vector<std::uint8_t>&,
    const std::vector<std::string>&) const {
  return false;
}

bool LinuxPlatform::read_image_size(std::string_view, int& width, int& height) const {
  width = 0;
  height = 0;
  return false;
}

bool LinuxPlatform::decode_image_scaled(std::string_view, int, ScaledBitmap& out) const {
  out = {};
  return false;
}

bool LinuxPlatform::encode_png(const ScaledBitmap&, std::vector<std::uint8_t>& out) const {
  out.clear();
  return false;
}

bool LinuxPlatform::encode_png_from_file(std::string_view, std::vector<std::uint8_t>& out) const {
  out.clear();
  return false;
}

bool LinuxPlatform::show_page_setup() {
  return false;
}

bool LinuxPlatform::print_document(App&) {
  return false;
}

}  // namespace bn
