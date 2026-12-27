#include "core/document.hpp"

#include "core/encoding.hpp"
#include "platform/platform.hpp"

#include <string>

namespace bn {

void Document::reset_untitled() {
  text_.clear();
  path_.clear();
  encoding_ = Encoding::Utf8;
  line_ending_ = LineEnding::Crlf;
  dirty_ = false;
}

bool Document::load_from_bytes(const std::vector<std::uint8_t>& bytes, Platform& platform) {
  const DecodeResult decoded = decode_bytes(bytes, platform);
  if (!decoded.ok) {
    return false;
  }
  text_.assign(decoded.utf8);
  encoding_ = decoded.encoding;
  line_ending_ = decoded.line_ending;
  dirty_ = false;
  return true;
}

bool Document::encode_for_save(Platform& platform, std::vector<std::uint8_t>& out, bool& lossy) const {
  const std::string_view first = text_.first();
  const std::string_view second = text_.second();
  if (second.empty()) {
    return encode_text(first, encoding_, line_ending_, platform, out, lossy);
  }
  if (first.empty()) {
    return encode_text(second, encoding_, line_ending_, platform, out, lossy);
  }

  std::string flat;
  flat.reserve(first.size() + second.size());
  flat.append(first);
  flat.append(second);
  return encode_text(flat, encoding_, line_ending_, platform, out, lossy);
}

}  // namespace bn
