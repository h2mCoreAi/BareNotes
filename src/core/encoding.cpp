#include "core/encoding.hpp"

#include "platform/platform.hpp"

#include <cstdint>
#include <cstring>
#include <string>

namespace bn {
namespace {

bool is_cont(unsigned char b) {
  return (b & 0xC0) == 0x80;
}

bool utf8_next(std::string_view text, std::size_t& i, std::uint32_t& cp) {
  if (i >= text.size()) {
    return false;
  }
  const auto b0 = static_cast<unsigned char>(text[i]);
  if (b0 <= 0x7F) {
    cp = b0;
    ++i;
    return true;
  }
  if (b0 >= 0xC2 && b0 <= 0xDF) {
    if (i + 1 >= text.size()) {
      return false;
    }
    const auto b1 = static_cast<unsigned char>(text[i + 1]);
    if (!is_cont(b1)) {
      return false;
    }
    cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) | (b1 & 0x3F);
    i += 2;
    return true;
  }
  if (b0 >= 0xE0 && b0 <= 0xEF) {
    if (i + 2 >= text.size()) {
      return false;
    }
    const auto b1 = static_cast<unsigned char>(text[i + 1]);
    const auto b2 = static_cast<unsigned char>(text[i + 2]);
    if (!is_cont(b1) || !is_cont(b2)) {
      return false;
    }
    if (b0 == 0xE0 && b1 < 0xA0) {
      return false;
    }
    if (b0 == 0xED && b1 >= 0xA0) {
      return false;
    }
    cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
         (static_cast<std::uint32_t>(b1 & 0x3F) << 6) | (b2 & 0x3F);
    i += 3;
    return true;
  }
  if (b0 >= 0xF0 && b0 <= 0xF4) {
    if (i + 3 >= text.size()) {
      return false;
    }
    const auto b1 = static_cast<unsigned char>(text[i + 1]);
    const auto b2 = static_cast<unsigned char>(text[i + 2]);
    const auto b3 = static_cast<unsigned char>(text[i + 3]);
    if (!is_cont(b1) || !is_cont(b2) || !is_cont(b3)) {
      return false;
    }
    if (b0 == 0xF0 && b1 < 0x90) {
      return false;
    }
    if (b0 == 0xF4 && b1 >= 0x90) {
      return false;
    }
    cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
         (static_cast<std::uint32_t>(b1 & 0x3F) << 12) |
         (static_cast<std::uint32_t>(b2 & 0x3F) << 6) | (b3 & 0x3F);
    i += 4;
    return true;
  }
  return false;
}

bool ascii_run(std::string_view text, std::size_t& i) {
  const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
  const std::size_t n = text.size();
  while (i + 8 <= n) {
    std::uint64_t word = 0;
    std::memcpy(&word, bytes + i, 8);
    if ((word & 0x8080808080808080ULL) != 0) {
      break;
    }
    i += 8;
  }
  while (i < n && bytes[i] < 0x80) {
    ++i;
  }
  return i >= n;
}

bool utf8_valid(std::string_view text) {
  std::size_t i = 0;
  std::uint32_t cp = 0;
  while (i < text.size()) {
    if (ascii_run(text, i)) {
      return true;
    }
    if (!utf8_next(text, i, cp)) {
      return false;
    }
  }
  return true;
}

void append_utf8(std::uint32_t cp, std::string& out) {
  if (cp <= 0x7F) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

std::uint16_t read_u16(const std::uint8_t* p, bool le) {
  if (le) {
    return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8));
  }
  return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}

void write_u16(std::vector<std::uint8_t>& out, std::uint16_t unit, bool le) {
  if (le) {
    out.push_back(static_cast<std::uint8_t>(unit & 0xFF));
    out.push_back(static_cast<std::uint8_t>(unit >> 8));
  } else {
    out.push_back(static_cast<std::uint8_t>(unit >> 8));
    out.push_back(static_cast<std::uint8_t>(unit & 0xFF));
  }
}

bool utf16_to_utf8(const std::uint8_t* data, std::size_t size, bool le, std::string& utf8) {
  if (size % 2 != 0) {
    return false;
  }
  utf8.clear();
  utf8.reserve(size);
  std::size_t i = 0;
  while (i < size) {
    const std::uint16_t unit = read_u16(data + i, le);
    i += 2;
    if (unit >= 0xD800 && unit <= 0xDBFF) {
      if (i + 1 >= size) {
        return false;
      }
      const std::uint16_t low = read_u16(data + i, le);
      if (low < 0xDC00 || low > 0xDFFF) {
        return false;
      }
      i += 2;
      const std::uint32_t cp =
          0x10000u + ((static_cast<std::uint32_t>(unit - 0xD800) << 10) | (low - 0xDC00));
      append_utf8(cp, utf8);
    } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
      return false;
    } else {
      append_utf8(unit, utf8);
    }
  }
  return true;
}

bool utf8_to_utf16_bytes(std::string_view utf8, bool le, std::vector<std::uint8_t>& out) {
  std::size_t i = 0;
  std::uint32_t cp = 0;
  while (i < utf8.size()) {
    if (!utf8_next(utf8, i, cp)) {
      return false;
    }
    if (cp <= 0xFFFF) {
      write_u16(out, static_cast<std::uint16_t>(cp), le);
    } else {
      cp -= 0x10000u;
      write_u16(out, static_cast<std::uint16_t>(0xD800 + (cp >> 10)), le);
      write_u16(out, static_cast<std::uint16_t>(0xDC00 + (cp & 0x3FF)), le);
    }
  }
  return true;
}

void normalize_newlines(std::string_view in, std::string& out, LineEnding& ending) {
  ending = LineEnding::Crlf;
  out.clear();
  const std::size_t first_cr = in.find('\r');
  if (first_cr == std::string_view::npos) {
    out.assign(in.begin(), in.end());
    if (in.find('\n') != std::string_view::npos) {
      ending = LineEnding::Lf;
    }
    return;
  }

  const std::size_t first_lf = in.find('\n');
  if (first_lf == std::string_view::npos) {
    ending = LineEnding::Cr;
  } else if (first_cr < first_lf) {
    ending = (first_cr + 1 == first_lf) ? LineEnding::Crlf : LineEnding::Cr;
  } else {
    ending = LineEnding::Lf;
  }

  out.reserve(in.size());
  std::size_t i = 0;
  while (i < in.size()) {
    const std::size_t cr = in.find('\r', i);
    if (cr == std::string_view::npos) {
      out.append(in.data() + i, in.size() - i);
      break;
    }
    if (cr > i) {
      out.append(in.data() + i, cr - i);
    }
    out.push_back('\n');
    i = cr + 1;
    if (i < in.size() && in[i] == '\n') {
      ++i;
    }
  }
}

void apply_line_endings(std::string_view utf8_lf, LineEnding ending, std::string& out) {
  out.clear();
  if (ending == LineEnding::Lf) {
    out.assign(utf8_lf.begin(), utf8_lf.end());
    return;
  }
  out.reserve(utf8_lf.size() + utf8_lf.size() / 8 + 8);
  for (char c : utf8_lf) {
    if (c == '\n') {
      if (ending == LineEnding::Crlf) {
        out.push_back('\r');
      }
      out.push_back(ending == LineEnding::Cr ? '\r' : '\n');
    } else {
      out.push_back(c);
    }
  }
}

std::string_view as_view(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
  if (offset >= bytes.size()) {
    return {};
  }
  return std::string_view(reinterpret_cast<const char*>(bytes.data() + offset), bytes.size() - offset);
}

bool finish_decode(std::string_view decoded, Encoding encoding, DecodeResult& result) {
  if (!utf8_valid(decoded)) {
    return false;
  }
  normalize_newlines(decoded, result.utf8, result.line_ending);
  result.encoding = encoding;
  result.ok = true;
  return true;
}

}  // namespace

DecodeResult decode_bytes(const std::vector<std::uint8_t>& bytes, Platform& platform) {
  DecodeResult result;
  if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
    finish_decode(as_view(bytes, 3), Encoding::Utf8Bom, result);
    return result;
  }
  if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
    std::string utf8;
    if (!utf16_to_utf8(bytes.data() + 2, bytes.size() - 2, true, utf8)) {
      return result;
    }
    finish_decode(utf8, Encoding::Utf16Le, result);
    return result;
  }
  if (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
    std::string utf8;
    if (!utf16_to_utf8(bytes.data() + 2, bytes.size() - 2, false, utf8)) {
      return result;
    }
    finish_decode(utf8, Encoding::Utf16Be, result);
    return result;
  }

  const std::string_view raw = as_view(bytes, 0);
  if (finish_decode(raw, Encoding::Utf8, result)) {
    return result;
  }

  std::string utf8;
  if (!platform.ansi_to_utf8(raw, utf8)) {
    return result;
  }
  finish_decode(utf8, Encoding::Ansi, result);
  return result;
}

bool encode_text(
    std::string_view utf8_lf,
    Encoding encoding,
    LineEnding line_ending,
    Platform& platform,
    std::vector<std::uint8_t>& out,
    bool& lossy) {
  lossy = false;
  out.clear();
  if (!utf8_valid(utf8_lf)) {
    return false;
  }

  std::string converted_storage;
  std::string_view converted = utf8_lf;
  if (line_ending != LineEnding::Lf) {
    apply_line_endings(utf8_lf, line_ending, converted_storage);
    converted = converted_storage;
  }

  switch (encoding) {
    case Encoding::Utf8:
      out.assign(converted.begin(), converted.end());
      return true;
    case Encoding::Utf8Bom:
      out.reserve(converted.size() + 3);
      out.push_back(0xEF);
      out.push_back(0xBB);
      out.push_back(0xBF);
      out.insert(out.end(), converted.begin(), converted.end());
      return true;
    case Encoding::Utf16Le:
    case Encoding::Utf16Be: {
      const bool le = encoding == Encoding::Utf16Le;
      out.reserve(2 + converted.size() * 2);
      write_u16(out, 0xFEFF, le);
      return utf8_to_utf16_bytes(converted, le, out);
    }
    case Encoding::Ansi: {
      std::string ansi;
      if (!platform.utf8_to_ansi(converted, ansi, lossy) || lossy) {
        return false;
      }
      out.assign(ansi.begin(), ansi.end());
      return true;
    }
  }
  return false;
}

const char* encoding_label(Encoding encoding) {
  switch (encoding) {
    case Encoding::Ansi:
      return "ANSI";
    case Encoding::Utf8:
      return "UTF-8";
    case Encoding::Utf8Bom:
      return "UTF-8 BOM";
    case Encoding::Utf16Le:
      return "UTF-16 LE";
    case Encoding::Utf16Be:
      return "UTF-16 BE";
  }
  return "UTF-8";
}

const char* line_ending_label(LineEnding line_ending) {
  switch (line_ending) {
    case LineEnding::Crlf:
      return "CRLF";
    case LineEnding::Lf:
      return "LF";
    case LineEnding::Cr:
      return "CR";
  }
  return "CRLF";
}

}  // namespace bn
