#pragma once

#include "core/encoding.hpp"
#include "core/gap_buffer.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bn {

class Platform;

class Document {
 public:
  const GapBuffer& text() const { return text_; }
  GapBuffer& text() { return text_; }

  const std::string& path() const { return path_; }
  Encoding encoding() const { return encoding_; }
  LineEnding line_ending() const { return line_ending_; }
  bool dirty() const { return dirty_; }

  void set_path(std::string path) { path_ = std::move(path); }
  void set_encoding(Encoding encoding) { encoding_ = encoding; }
  void set_line_ending(LineEnding line_ending) { line_ending_ = line_ending; }
  void set_dirty(bool dirty) { dirty_ = dirty; }

  void reset_untitled();
  bool load_from_bytes(const std::vector<std::uint8_t>& bytes, Platform& platform);
  bool encode_for_save(Platform& platform, std::vector<std::uint8_t>& out, bool& lossy) const;

 private:
  GapBuffer text_;
  std::string path_;
  Encoding encoding_ = Encoding::Utf8;
  LineEnding line_ending_ = LineEnding::Cr;
  bool dirty_ = false;
};

}  // namespace bn
