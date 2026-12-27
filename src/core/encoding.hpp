#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bn {

enum class Encoding {
  Ansi,
  Utf8,
  Utf8Bom,
  Utf16Le,
  Utf16Be
};

enum class LineEnding {
  Crlf,
  Lf,
  Cr
};

struct DecodeResult {
  std::string utf8;
  Encoding encoding = Encoding::Utf8;
  LineEnding line_ending = LineEnding::Crlf;
  bool ok = false;
};

// Detect BOM, else valid UTF-8, else ANSI via Platform::ansi_to_utf8.
// Normalize decoded text to LF in utf8. Detect line ending from the first break.
class Platform;

DecodeResult decode_bytes(const std::vector<std::uint8_t>& bytes, Platform& platform);

// Convert LF-normalized UTF-8 to the document encoding and line endings.
// If ANSI cannot represent a character, set lossy and return false.
bool encode_text(
    std::string_view utf8_lf,
    Encoding encoding,
    LineEnding line_ending,
    Platform& platform,
    std::vector<std::uint8_t>& out,
    bool& lossy);

const char* encoding_label(Encoding encoding);
const char* line_ending_label(LineEnding line_ending);

}  // namespace bn
