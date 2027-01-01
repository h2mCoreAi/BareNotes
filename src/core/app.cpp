#include "core/app.hpp"

#include "core/encoding.hpp"
#include "core/image_marker.hpp"
#include "platform/platform.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bn {
namespace {

constexpr std::size_t kNpos = static_cast<std::size_t>(-1);

std::string file_name(std::string_view path) {
  const auto slash = path.find_last_of("\\/");
  if (slash == std::string_view::npos) {
    return std::string(path);
  }
  return std::string(path.substr(slash + 1));
}

char path_sep(std::string_view path) {
  if (path.find('\\') != std::string_view::npos) {
    return '\\';
  }
  if (path.find('/') != std::string_view::npos) {
    return '/';
  }
  return '\\';
}

std::string join_path(std::string_view dir, std::string_view name) {
  if (dir.empty()) {
    return std::string(name);
  }
  if (name.empty()) {
    return std::string(dir);
  }
  std::string out(dir);
  if (out.back() != '\\' && out.back() != '/') {
    out.push_back(path_sep(dir));
  }
  out.append(name);
  return out;
}

std::string sidecar_for_note(std::string_view path) {
  std::string out(path);
  out += ".images";
  return out;
}

bool untitled_empty_clean(const Document& document) {
  return document.path().empty() && document.text().empty() && !document.dirty();
}

bool is_cont(char c) {
  return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

bool is_boundary(const GapBuffer& text, std::size_t pos) {
  return pos == 0 || pos >= text.size() || !is_cont(text.at(pos));
}

char ascii_fold(char c) {
  const auto u = static_cast<unsigned char>(c);
  if (u >= 'A' && u <= 'Z') {
    return static_cast<char>(u - 'A' + 'a');
  }
  return c;
}

bool match_at(const GapBuffer& text, std::size_t pos, std::string_view needle, bool match_case) {
  if (needle.empty() || pos + needle.size() > text.size() || !is_boundary(text, pos)) {
    return false;
  }
  for (std::size_t i = 0; i < needle.size(); ++i) {
    char a = text.at(pos + i);
    char b = needle[i];
    if (!match_case) {
      a = ascii_fold(a);
      b = ascii_fold(b);
    }
    if (a != b) {
      return false;
    }
  }
  return is_boundary(text, pos + needle.size());
}

std::size_t find_down(
    const GapBuffer& text,
    std::size_t start,
    std::string_view needle,
    bool match_case) {
  if (needle.empty() || needle.size() > text.size()) {
    return kNpos;
  }
  if (start > text.size()) {
    start = text.size();
  }
  for (std::size_t pos = start; pos + needle.size() <= text.size(); ++pos) {
    if (match_at(text, pos, needle, match_case)) {
      return pos;
    }
  }
  return kNpos;
}

std::size_t find_up(
    const GapBuffer& text,
    std::size_t start,
    std::string_view needle,
    bool match_case) {
  if (needle.empty() || needle.size() > text.size() || start == 0) {
    return kNpos;
  }
  std::size_t pos = start;
  if (pos > text.size() - needle.size() + 1) {
    pos = text.size() - needle.size() + 1;
  }
  while (pos > 0) {
    --pos;
    if (match_at(text, pos, needle, match_case)) {
      return pos;
    }
  }
  return kNpos;
}

bool selection_matches(const Document& document, std::string_view needle, bool match_case) {
  if (!document.has_selection() || needle.empty()) {
    return false;
  }
  return match_at(document.text(), document.selection_begin(), needle, match_case) &&
         document.selection_end() - document.selection_begin() == needle.size();
}

void select_match(Document& document, std::size_t pos, std::size_t len) {
  document.set_caret(pos, false);
  document.set_caret(pos + len, true);
}

std::string normalize_lf(std::string_view utf8) {
  std::string out;
  out.reserve(utf8.size());
  for (std::size_t i = 0; i < utf8.size(); ++i) {
    if (utf8[i] == '\r') {
      out.push_back('\n');
      if (i + 1 < utf8.size() && utf8[i + 1] == '\n') {
        ++i;
      }
    } else {
      out.push_back(utf8[i]);
    }
  }
  return out;
}

std::string copy_range(const GapBuffer& text, std::size_t pos, std::size_t len) {
  if (pos >= text.size() || len == 0) {
    return {};
  }
  if (len > text.size() - pos) {
    len = text.size() - pos;
  }
  std::string out(len, '\0');
  for (std::size_t i = 0; i < len; ++i) {
    out[i] = text.at(pos + i);
  }
  return out;
}

struct SidecarLookup {
  const Platform* platform = nullptr;
  std::string_view dir;
};

bool sidecar_name_exists(void* user, std::string_view filename) {
  const auto* lookup = static_cast<const SidecarLookup*>(user);
  if (!lookup || !lookup->platform || lookup->dir.empty() || filename.empty()) {
    return false;
  }
  return lookup->platform->file_exists(join_path(lookup->dir, filename));
}

bool parse_document_image_marker(
    const Platform& platform,
    const Document& document,
    std::string_view line,
    std::string& filename,
    int* display_width) {
  SidecarLookup lookup{&platform, document.sidecar_dir()};
  return parse_image_marker(line, filename, display_width, sidecar_name_exists, &lookup);
}

int line_number_at(const GapBuffer& text, std::size_t pos) {
  if (pos > text.size()) {
    pos = text.size();
  }
  int line = 1;
  for (std::size_t i = 0; i < pos; ++i) {
    if (text.at(i) == '\n') {
      ++line;
    }
  }
  return line;
}

std::size_t line_erase_end(const GapBuffer& text, std::size_t line_end) {
  if (line_end < text.size() && text.at(line_end) == '\n') {
    return line_end + 1;
  }
  return line_end;
}

bool line_bounds(const GapBuffer& text, int line, std::size_t& start, std::size_t& end) {
  if (line < 1) {
    return false;
  }
  int current = 1;
  start = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text.at(i) == '\n') {
      if (current == line) {
        end = i;
        return true;
      }
      ++current;
      start = i + 1;
    }
  }
  if (current == line) {
    end = text.size();
    return true;
  }
  return false;
}

std::string extension_of(std::string_view filename) {
  const auto dot = filename.find_last_of('.');
  if (dot == std::string_view::npos || dot == 0 || dot + 1 >= filename.size()) {
    return {};
  }
  return std::string(filename.substr(dot));
}

std::string stem_of(std::string_view filename) {
  const auto dot = filename.find_last_of('.');
  if (dot == std::string_view::npos || dot == 0) {
    return std::string(filename);
  }
  return std::string(filename.substr(0, dot));
}

bool is_png_bytes(const std::vector<std::uint8_t>& bytes) {
  static const std::uint8_t kPng[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
  if (bytes.size() < sizeof(kPng)) {
    return false;
  }
  return std::memcmp(bytes.data(), kPng, sizeof(kPng)) == 0;
}

bool read_u16le(const std::uint8_t* data, std::size_t size, std::size_t off, std::uint16_t& out) {
  if (off + 2 > size) {
    return false;
  }
  out = static_cast<std::uint16_t>(data[off] | (static_cast<std::uint16_t>(data[off + 1]) << 8));
  return true;
}

bool read_u32le(const std::uint8_t* data, std::size_t size, std::size_t off, std::uint32_t& out) {
  if (off + 4 > size) {
    return false;
  }
  out = static_cast<std::uint32_t>(data[off]) | (static_cast<std::uint32_t>(data[off + 1]) << 8) |
        (static_cast<std::uint32_t>(data[off + 2]) << 16) |
        (static_cast<std::uint32_t>(data[off + 3]) << 24);
  return true;
}

bool read_i32le(const std::uint8_t* data, std::size_t size, std::size_t off, std::int32_t& out) {
  std::uint32_t raw = 0;
  if (!read_u32le(data, size, off, raw)) {
    return false;
  }
  out = static_cast<std::int32_t>(raw);
  return true;
}

int mask_shift(std::uint32_t mask) {
  if (mask == 0) {
    return 0;
  }
  int shift = 0;
  while ((mask & 1u) == 0u) {
    mask >>= 1;
    ++shift;
  }
  return shift;
}

std::uint8_t mask_bits(std::uint32_t mask) {
  std::uint8_t bits = 0;
  while (mask != 0) {
    bits = static_cast<std::uint8_t>(bits + (mask & 1u));
    mask >>= 1;
  }
  return bits;
}

std::uint8_t extract_channel(std::uint32_t pixel, std::uint32_t mask) {
  if (mask == 0) {
    return 0;
  }
  const int shift = mask_shift(mask);
  const std::uint32_t value = (pixel & mask) >> shift;
  const std::uint8_t bits = mask_bits(mask);
  if (bits == 0) {
    return 0;
  }
  if (bits >= 8) {
    return static_cast<std::uint8_t>(value >> (bits - 8));
  }
  return static_cast<std::uint8_t>((value * 255u) / ((1u << bits) - 1u));
}

bool dib_to_bgra(
    const std::uint8_t* dib,
    std::size_t dib_size,
    const std::uint8_t* pixels,
    std::size_t pixel_bytes,
    ScaledBitmap& out) {
  out = {};
  if (dib_size < 40) {
    return false;
  }
  std::uint32_t header_size = 0;
  std::int32_t width = 0;
  std::int32_t height = 0;
  std::uint16_t planes = 0;
  std::uint16_t bit_count = 0;
  std::uint32_t compression = 0;
  if (!read_u32le(dib, dib_size, 0, header_size) || header_size < 40 || header_size > dib_size) {
    return false;
  }
  if (!read_i32le(dib, dib_size, 4, width) || !read_i32le(dib, dib_size, 8, height) ||
      !read_u16le(dib, dib_size, 12, planes) || !read_u16le(dib, dib_size, 14, bit_count) ||
      !read_u32le(dib, dib_size, 16, compression)) {
    return false;
  }
  if (planes != 1 || width <= 0 || height == 0) {
    return false;
  }
  const bool top_down = height < 0;
  if (top_down) {
    height = -height;
  }
  if (height <= 0) {
    return false;
  }
  if (bit_count != 24 && bit_count != 32) {
    return false;
  }
  if (compression != 0 && compression != 3) {
    return false;
  }
  if (compression == 3 && bit_count != 32) {
    return false;
  }

  std::uint32_t red_mask = 0x00FF0000u;
  std::uint32_t green_mask = 0x0000FF00u;
  std::uint32_t blue_mask = 0x000000FFu;
  std::uint32_t alpha_mask = 0;
  std::size_t palette_bytes = 0;
  if (compression == 3) {
    if (header_size >= 52) {
      if (!read_u32le(dib, dib_size, 40, red_mask) || !read_u32le(dib, dib_size, 44, green_mask) ||
          !read_u32le(dib, dib_size, 48, blue_mask)) {
        return false;
      }
      if (header_size >= 56) {
        read_u32le(dib, dib_size, 52, alpha_mask);
      }
    } else if (dib_size >= header_size + 12) {
      if (!read_u32le(dib, dib_size, header_size, red_mask) ||
          !read_u32le(dib, dib_size, header_size + 4, green_mask) ||
          !read_u32le(dib, dib_size, header_size + 8, blue_mask)) {
        return false;
      }
      palette_bytes = 12;
    } else {
      return false;
    }
  }

  const std::uint8_t* src = pixels;
  std::size_t src_size = pixel_bytes;
  if (src == nullptr) {
    const std::size_t pixel_off = static_cast<std::size_t>(header_size) + palette_bytes;
    if (pixel_off > dib_size) {
      return false;
    }
    src = dib + pixel_off;
    src_size = dib_size - pixel_off;
  }

  const std::size_t stride =
      ((static_cast<std::size_t>(width) * bit_count + 31u) / 32u) * 4u;
  if (stride == 0 || static_cast<std::size_t>(height) > src_size / stride) {
    return false;
  }

  out.width = width;
  out.height = height;
  out.bgra.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 0);
  bool any_alpha = false;
  for (int y = 0; y < height; ++y) {
    const int src_y = top_down ? y : (height - 1 - y);
    const std::uint8_t* row = src + static_cast<std::size_t>(src_y) * stride;
    std::uint8_t* dest = out.bgra.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u;
    for (int x = 0; x < width; ++x) {
      std::uint8_t b = 0;
      std::uint8_t g = 0;
      std::uint8_t r = 0;
      std::uint8_t a = 255;
      if (compression == 0 && bit_count == 24) {
        b = row[x * 3];
        g = row[x * 3 + 1];
        r = row[x * 3 + 2];
      } else if (compression == 0 && bit_count == 32) {
        b = row[x * 4];
        g = row[x * 4 + 1];
        r = row[x * 4 + 2];
        a = row[x * 4 + 3];
        if (a != 0) {
          any_alpha = true;
        }
      } else {
        const std::uint32_t pixel = static_cast<std::uint32_t>(row[x * 4]) |
                                    (static_cast<std::uint32_t>(row[x * 4 + 1]) << 8) |
                                    (static_cast<std::uint32_t>(row[x * 4 + 2]) << 16) |
                                    (static_cast<std::uint32_t>(row[x * 4 + 3]) << 24);
        b = extract_channel(pixel, blue_mask);
        g = extract_channel(pixel, green_mask);
        r = extract_channel(pixel, red_mask);
        a = alpha_mask == 0 ? 255 : extract_channel(pixel, alpha_mask);
        if (a != 0) {
          any_alpha = true;
        }
      }
      dest[x * 4] = b;
      dest[x * 4 + 1] = g;
      dest[x * 4 + 2] = r;
      dest[x * 4 + 3] = a;
    }
  }
  if (bit_count == 32 && !any_alpha) {
    for (std::size_t i = 3; i < out.bgra.size(); i += 4) {
      out.bgra[i] = 255;
    }
  }
  return true;
}

bool clipboard_bitmap_to_bgra(const std::vector<std::uint8_t>& bytes, ScaledBitmap& out) {
  if (bytes.size() >= 14 && bytes[0] == 'B' && bytes[1] == 'M') {
    std::uint32_t pixel_off = 0;
    if (!read_u32le(bytes.data(), bytes.size(), 10, pixel_off) || pixel_off >= bytes.size() ||
        pixel_off < 14) {
      return false;
    }
    return dib_to_bgra(
        bytes.data() + 14,
        bytes.size() - 14,
        bytes.data() + pixel_off,
        bytes.size() - pixel_off,
        out);
  }
  return dib_to_bgra(bytes.data(), bytes.size(), nullptr, 0, out);
}

void add_unique_name(std::vector<std::string>& names, std::string_view name) {
  for (const std::string& existing : names) {
    if (existing == name) {
      return;
    }
  }
  names.emplace_back(name);
}

bool name_in_list(const std::vector<std::string>& names, std::string_view name) {
  for (const std::string& existing : names) {
    if (existing == name) {
      return true;
    }
  }
  return false;
}

void collect_text_image_names(
    const Platform& platform,
    const Document& document,
    std::vector<std::string>& names) {
  const GapBuffer& text = document.text();
  std::size_t start = 0;
  for (std::size_t i = 0; i <= text.size(); ++i) {
    if (i < text.size() && text.at(i) != '\n') {
      continue;
    }
    std::string filename;
    if (parse_document_image_marker(
            platform, document, copy_range(text, start, i - start), filename, nullptr)) {
      add_unique_name(names, filename);
    }
    start = i + 1;
    if (i == text.size()) {
      break;
    }
  }
}

bool path_is_under(std::string_view path, std::string_view dir) {
  if (path.empty() || dir.empty() || path.size() <= dir.size()) {
    return false;
  }
  if (path.substr(0, dir.size()) != dir) {
    return false;
  }
  if (dir.back() == '\\' || dir.back() == '/') {
    return true;
  }
  const char sep = path[dir.size()];
  return sep == '\\' || sep == '/';
}

std::string listed_file_name(std::string_view listed) {
  const auto slash = listed.find_last_of("\\/");
  if (slash == std::string_view::npos) {
    return std::string(listed);
  }
  return std::string(listed.substr(slash + 1));
}

bool copy_platform_file(Platform& platform, std::string_view from, std::string_view to) {
  if (from == to) {
    return platform.file_exists(from);
  }
  std::vector<std::uint8_t> bytes;
  if (!platform.read_file(from, bytes)) {
    return false;
  }
  const std::uint8_t* data = bytes.empty() ? nullptr : bytes.data();
  return platform.write_file(to, data, bytes.size());
}

void append_bytes(std::vector<std::uint8_t>& out, std::string_view text) {
  out.insert(out.end(), text.begin(), text.end());
}

void append_gap_text(std::vector<std::uint8_t>& out, const GapBuffer& text) {
  const std::string_view first = text.first();
  const std::string_view second = text.second();
  append_bytes(out, first);
  append_bytes(out, second);
}

std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    c = ascii_fold(c);
  }
  return out;
}

bool known_image_extension(std::string_view path) {
  const std::string name = file_name(path);
  const std::string ext = ascii_lower(extension_of(name));
  return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".jpe" || ext == ".jfif" ||
         ext == ".gif" || ext == ".bmp" || ext == ".dib" || ext == ".tif" || ext == ".tiff" ||
         ext == ".ico" || ext == ".wdp" || ext == ".hdp" || ext == ".jxr" || ext == ".webp" ||
         ext == ".heic" || ext == ".heif";
}

const char* encoding_token(Encoding encoding) {
  switch (encoding) {
    case Encoding::Ansi:
      return "ansi";
    case Encoding::Utf8Bom:
      return "utf8bom";
    case Encoding::Utf16Le:
      return "utf16le";
    case Encoding::Utf16Be:
      return "utf16be";
    case Encoding::Utf8:
    default:
      return "utf8";
  }
}

Encoding parse_encoding(std::string_view token) {
  if (token == "ansi") {
    return Encoding::Ansi;
  }
  if (token == "utf8bom") {
    return Encoding::Utf8Bom;
  }
  if (token == "utf16le") {
    return Encoding::Utf16Le;
  }
  if (token == "utf16be") {
    return Encoding::Utf16Be;
  }
  return Encoding::Utf8;
}

const char* line_ending_token(LineEnding line_ending) {
  switch (line_ending) {
    case LineEnding::Lf:
      return "lf";
    case LineEnding::Cr:
      return "cr";
    case LineEnding::Crlf:
    default:
      return "crlf";
  }
}

LineEnding parse_line_ending(std::string_view token) {
  if (token == "lf") {
    return LineEnding::Lf;
  }
  if (token == "cr") {
    return LineEnding::Cr;
  }
  return LineEnding::Crlf;
}

bool parse_int(std::string_view text, int& out) {
  if (text.empty()) {
    return false;
  }
  int sign = 1;
  std::size_t i = 0;
  if (text[0] == '-') {
    sign = -1;
    i = 1;
  }
  if (i >= text.size()) {
    return false;
  }
  int value = 0;
  for (; i < text.size(); ++i) {
    if (text[i] < '0' || text[i] > '9') {
      return false;
    }
    value = value * 10 + (text[i] - '0');
  }
  out = sign * value;
  return true;
}

bool parse_size(std::string_view text, std::size_t& out) {
  if (text.empty()) {
    return false;
  }
  std::size_t value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') {
      return false;
    }
    value = value * 10 + static_cast<std::size_t>(c - '0');
  }
  out = value;
  return true;
}

bool next_line(std::string_view data, std::size_t& pos, std::string_view& line) {
  if (pos > data.size()) {
    return false;
  }
  if (pos == data.size()) {
    return false;
  }
  const std::size_t start = pos;
  while (pos < data.size() && data[pos] != '\n') {
    ++pos;
  }
  std::size_t end = pos;
  if (end > start && data[end - 1] == '\r') {
    --end;
  }
  line = data.substr(start, end - start);
  if (pos < data.size() && data[pos] == '\n') {
    ++pos;
  }
  return true;
}

bool split_key(std::string_view line, std::string_view& key, std::string_view& value) {
  const auto eq = line.find('=');
  if (eq == std::string_view::npos) {
    return false;
  }
  key = line.substr(0, eq);
  value = line.substr(eq + 1);
  return true;
}

int unsaved_id_from_sidecar(std::string_view sidecar) {
  const std::string name = file_name(sidecar);
  constexpr std::string_view kPrefix = "unsaved-";
  constexpr std::string_view kSuffix = ".images";
  if (name.size() <= kPrefix.size() + kSuffix.size()) {
    return 0;
  }
  if (name.compare(0, kPrefix.size(), kPrefix) != 0) {
    return 0;
  }
  if (name.compare(name.size() - kSuffix.size(), kSuffix.size(), kSuffix) != 0) {
    return 0;
  }
  int value = 0;
  if (!parse_int(std::string_view(name).substr(kPrefix.size(), name.size() - kPrefix.size() - kSuffix.size()),
                 value)) {
    return 0;
  }
  return value;
}

int marker_index(std::string_view filename) {
  if (filename.size() < 8 || filename.substr(0, 4) != "img-") {
    return 0;
  }
  int value = 0;
  std::size_t i = 4;
  if (i >= filename.size() || filename[i] < '0' || filename[i] > '9') {
    return 0;
  }
  while (i < filename.size() && filename[i] >= '0' && filename[i] <= '9') {
    value = value * 10 + (filename[i] - '0');
    ++i;
  }
  if (i >= filename.size() || filename[i] != '.') {
    return 0;
  }
  return value;
}

}  // namespace

App::App(Platform& platform) : platform_(platform) {
  tabs_.emplace_back();
  tabs_.front().reset_untitled();
  assign_session_sidecar(tabs_.front());
  load_settings();
}

int App::tab_count() const {
  return static_cast<int>(tabs_.size());
}

int App::active_tab() const {
  return active_;
}

Document& App::document(int index) {
  return tabs_.at(static_cast<std::size_t>(index));
}

const Document& App::document(int index) const {
  return tabs_.at(static_cast<std::size_t>(index));
}

Document& App::active_document() {
  return document(active_);
}

const Document& App::active_document() const {
  return document(active_);
}

std::string App::tab_title(int index) const {
  if (index < 0 || index >= tab_count()) {
    return "Untitled";
  }
  const std::string& path = document(index).path();
  if (path.empty()) {
    return "Untitled";
  }
  const std::string name = file_name(path);
  return name.empty() ? "Untitled" : name;
}

std::string App::window_title() const {
  std::string title;
  if (active_document().dirty()) {
    title.push_back('*');
  }
  title += tab_title(active_);
  title += " - BareNotes";
  return title;
}

void App::new_tab() {
  tabs_.emplace_back();
  tabs_.back().reset_untitled();
  assign_session_sidecar(tabs_.back());
  active_ = tab_count() - 1;
  save_session();
}

bool App::open_path(std::string_view path) {
  if (path.empty()) {
    return false;
  }

  std::vector<std::uint8_t> bytes;
  if (!platform_.read_file(path, bytes)) {
    platform_.show_error("Could not open the file.");
    return false;
  }

  const bool reuse = tabs_.size() == 1 && untitled_empty_clean(tabs_.front());
  int target = 0;
  if (reuse) {
    target = 0;
  } else {
    tabs_.emplace_back();
    tabs_.back().reset_untitled();
    target = tab_count() - 1;
  }

  if (!tabs_[static_cast<std::size_t>(target)].load_from_bytes(bytes, platform_)) {
    if (!reuse) {
      tabs_.pop_back();
      if (active_ >= tab_count()) {
        active_ = tab_count() - 1;
      }
    }
    platform_.show_error("Could not decode the file.");
    return false;
  }

  Document& loaded = tabs_[static_cast<std::size_t>(target)];
  loaded.set_path(std::string(path));
  loaded.set_sidecar_dir(sidecar_for_note(path));
  loaded.mark_saved();
  loaded.apply_log_if_needed(platform_);
  active_ = target;
  remember_recent(path);
  persist_session();
  return true;
}

bool App::open_dialog() {
  std::string path;
  if (!platform_.show_open_dialog(path) || path.empty()) {
    return false;
  }
  return open_path(path);
}

bool App::save_active() {
  Document& doc = active_document();
  if (doc.path().empty()) {
    return save_active_as_dialog();
  }
  return write_document(doc, doc.path());
}

bool App::save_active_as_dialog() {
  const Document& doc = active_document();
  const std::string suggested = doc.path().empty() ? std::string("Untitled.txt") : file_name(doc.path());
  std::string path;
  if (!platform_.show_save_dialog(suggested, path) || path.empty()) {
    return false;
  }
  return save_active_as(path);
}

bool App::save_active_as(std::string_view path) {
  if (path.empty()) {
    return false;
  }
  Document& doc = active_document();
  if (!write_document(doc, path)) {
    return false;
  }
  doc.set_path(std::string(path));
  save_session();
  return true;
}

bool App::request_close_tab(int index) {
  if (index < 0 || index >= tab_count()) {
    return false;
  }
  if (!confirm_save_tab(index)) {
    return false;
  }
  close_tab(index);
  return true;
}

bool App::request_exit() {
  for (int i = 0; i < tab_count(); ++i) {
    if (!confirm_save_tab(i)) {
      return false;
    }
  }
  save_session();
  save_settings();
  return true;
}

bool App::confirm_dirty_tabs_for_update(std::vector<int>& discarded) {
  discarded.clear();
  for (int i = 0; i < tab_count(); ++i) {
    Document& doc = document(i);
    if (!doc.dirty()) {
      continue;
    }
    const SavePrompt prompt = platform_.show_save_prompt(tab_title(i));
    if (prompt == SavePrompt::Cancel) {
      discarded.clear();
      return false;
    }
    if (prompt == SavePrompt::Discard) {
      discarded.push_back(i);
      continue;
    }
    const int previous = active_;
    active_ = i;
    const bool saved = save_active();
    active_ = previous;
    if (!saved) {
      discarded.clear();
      return false;
    }
  }
  return true;
}

void App::revert_discarded_tabs(const std::vector<int>& discarded) {
  for (int index : discarded) {
    revert_tab(index);
  }
  save_session();
  save_settings();
}

bool App::image_unit_for_line(
    int line,
    std::size_t& start,
    std::size_t& marker_end,
    std::size_t& unit_end) const {
  start = 0;
  marker_end = 0;
  unit_end = 0;
  if (!is_image_line(active_, line)) {
    return false;
  }
  if (!line_bounds(active_document().text(), line, start, marker_end)) {
    return false;
  }
  unit_end = line_erase_end(active_document().text(), marker_end);
  return true;
}

void App::expand_image_selection() {
  Document& document = active_document();
  if (!document.has_selection()) {
    return;
  }

  const GapBuffer& text = document.text();
  const std::size_t caret = document.caret();
  const std::size_t anchor = document.anchor();
  std::size_t begin = document.selection_begin();
  std::size_t end = document.selection_end();
  const std::size_t old_begin = begin;
  const std::size_t old_end = end;
  const int first_line = line_number_at(text, begin);
  const int last_line = line_number_at(text, end > begin ? end - 1 : begin);
  for (int line = first_line; line <= last_line; ++line) {
    std::size_t start = 0;
    std::size_t marker_end = 0;
    std::size_t unit_end = 0;
    if (!image_unit_for_line(line, start, marker_end, unit_end)) {
      continue;
    }
    const bool overlaps = begin < unit_end && end > start;
    const bool covers = begin <= start && end >= unit_end;
    if (overlaps && !covers) {
      if (begin > start) {
        begin = start;
      }
      if (end < unit_end) {
        end = unit_end;
      }
    }
  }
  if (begin == old_begin && end == old_end) {
    return;
  }
  if (caret >= anchor) {
    document.set_caret(begin, false);
    document.set_caret(end, true);
  } else {
    document.set_caret(end, false);
    document.set_caret(begin, true);
  }
}

bool App::snap_insert_caret_for_image() {
  Document& document = active_document();
  if (document.has_selection()) {
    return false;
  }

  const GapBuffer& text = document.text();
  const std::size_t caret = document.caret();
  const int line = line_number_at(text, caret);
  std::size_t start = 0;
  std::size_t marker_end = 0;
  std::size_t unit_end = 0;
  if (!image_unit_for_line(line, start, marker_end, unit_end)) {
    return false;
  }
  if (caret <= start || caret > marker_end) {
    return false;
  }

  document.set_caret(unit_end, false);
  return unit_end == marker_end;
}

bool App::erase_image_unit_for_backspace() {
  Document& document = active_document();
  const GapBuffer& text = document.text();
  const std::size_t caret = document.caret();
  const int line = line_number_at(text, caret);
  std::size_t start = 0;
  std::size_t marker_end = 0;
  std::size_t unit_end = 0;

  if (caret > 0 && caret <= text.size() && text.at(caret - 1) == '\n' && line > 1 &&
      image_unit_for_line(line - 1, start, marker_end, unit_end)) {
    document.erase_range(start, unit_end);
    return true;
  }
  if (image_unit_for_line(line, start, marker_end, unit_end) && caret >= start &&
      caret <= marker_end) {
    document.erase_range(start, unit_end);
    return true;
  }
  return false;
}

bool App::erase_image_unit_for_delete() {
  Document& document = active_document();
  const GapBuffer& text = document.text();
  const std::size_t caret = document.caret();
  const int line = line_number_at(text, caret);
  std::size_t start = 0;
  std::size_t marker_end = 0;
  std::size_t unit_end = 0;

  if (image_unit_for_line(line, start, marker_end, unit_end) && caret >= start &&
      caret <= marker_end) {
    document.erase_range(start, unit_end);
    return true;
  }
  if (caret < text.size() && text.at(caret) == '\n' &&
      image_unit_for_line(line + 1, start, marker_end, unit_end)) {
    document.erase_range(start, unit_end);
    return true;
  }
  return false;
}

void App::insert_text(std::string_view utf8) {
  Document& document = active_document();
  const std::string inserted = normalize_lf(utf8);
  expand_image_selection();
  const bool prefix_newline = snap_insert_caret_for_image();
  if (prefix_newline) {
    document.insert_utf8(std::string("\n") + inserted);
  } else {
    document.insert_utf8(inserted);
  }
  persist_session();
}

void App::insert_newline() {
  Document& document = active_document();
  expand_image_selection();
  snap_insert_caret_for_image();
  document.insert_utf8("\n");
  persist_session();
}

void App::backspace() {
  Document& document = active_document();
  if (document.has_selection()) {
    expand_image_selection();
    document.backspace();
    persist_session();
    return;
  }
  if (!erase_image_unit_for_backspace()) {
    document.backspace();
  }
  persist_session();
}

void App::delete_forward() {
  Document& document = active_document();
  if (document.has_selection()) {
    expand_image_selection();
    document.delete_forward();
    persist_session();
    return;
  }
  if (!erase_image_unit_for_delete()) {
    document.delete_forward();
  }
  persist_session();
}

void App::set_caret(std::size_t pos, bool extend_selection) {
  active_document().set_caret(pos, extend_selection);
}

void App::select_all() {
  active_document().select_all();
}

void App::cut() {
  if (!active_document().has_selection()) {
    return;
  }
  expand_image_selection();
  copy();
  active_document().insert_utf8({});
  persist_session();
}

void App::copy() {
  Document& document = active_document();
  if (!document.has_selection()) {
    return;
  }

  const std::string text = document.selected_text();
  const std::size_t sel_begin = document.selection_begin();
  const std::size_t sel_end = document.selection_end();
  std::vector<std::string> image_paths;
  std::string single_path;
  int image_count = 0;
  int line = 1;
  std::size_t start = 0;
  const GapBuffer& buffer = document.text();
  for (std::size_t i = 0; i <= buffer.size(); ++i) {
    if (i < buffer.size() && buffer.at(i) != '\n') {
      continue;
    }
    const std::size_t end = i;
    if (start >= sel_begin && end <= sel_end && is_image_line(active_, line)) {
      const std::string path = image_line_path(active_, line);
      if (!path.empty()) {
        ++image_count;
        single_path = path;
        add_unique_name(image_paths, path);
      }
    }
    start = i + 1;
    ++line;
    if (i == buffer.size()) {
      break;
    }
  }

  if (image_count == 0) {
    platform_.write_clipboard_text(text);
    return;
  }

  std::vector<std::uint8_t> png;
  std::vector<std::string> file_paths;
  std::string selected_line = text;
  if (!selected_line.empty() && selected_line.back() == '\n') {
    selected_line.pop_back();
  }
  std::string selected_name;
  const bool exactly_one_image =
      image_count == 1 &&
      parse_document_image_marker(platform_, document, selected_line, selected_name, nullptr);
  if (exactly_one_image) {
    png_bytes_for_image(single_path, png);
  } else if (image_count > 1 && !document.path().empty()) {
    file_paths = std::move(image_paths);
  }
  if (!platform_.write_clipboard_image(text, png, file_paths)) {
    platform_.write_clipboard_text(text);
  }
}

void App::paste() {
  const ClipboardPayload payload = platform_.read_clipboard();
  if (payload.kind == ClipboardKind::ImageFiles) {
    for (const std::string& path : payload.image_paths) {
      insert_image_file(path);
    }
    return;
  }
  if (payload.kind == ClipboardKind::Png) {
    insert_image_bytes("image.png", payload.bytes);
    return;
  }
  if (payload.kind == ClipboardKind::Bitmap) {
    if (is_png_bytes(payload.bytes)) {
      insert_image_bytes("image.png", payload.bytes);
      return;
    }
    ScaledBitmap bitmap;
    if (!clipboard_bitmap_to_bgra(payload.bytes, bitmap)) {
      return;
    }
    std::vector<std::uint8_t> png;
    if (!platform_.encode_png(bitmap, png) || png.empty()) {
      return;
    }
    insert_image_bytes("image.png", png);
    return;
  }
  if (payload.kind != ClipboardKind::Text || payload.text.empty()) {
    persist_session();
    return;
  }
  insert_text(payload.text);
}

bool App::insert_image_bytes(std::string_view filename_hint, const std::vector<std::uint8_t>& bytes) {
  if (bytes.empty()) {
    return false;
  }
  Document& document = active_document();
  if (!ensure_document_sidecar(document)) {
    return false;
  }
  std::string extension = extension_of(file_name(filename_hint));
  if (extension.empty()) {
    extension = ".png";
  }
  const std::string filename = allocate_image_name(document, extension);
  if (filename.empty() || !store_image_bytes(document, filename, bytes.data(), bytes.size())) {
    return false;
  }
  return insert_image_marker(document, filename);
}

bool App::insert_image_file(std::string_view source_path) {
  if (source_path.empty()) {
    return false;
  }
  Document& document = active_document();
  if (!ensure_document_sidecar(document)) {
    return false;
  }

  std::vector<std::uint8_t> bytes;
  if (!platform_.read_file(source_path, bytes) || bytes.empty()) {
    return false;
  }

  std::string filename = file_name(source_path);
  if (!valid_image_filename(filename)) {
    std::string extension = extension_of(filename);
    if (extension.empty()) {
      extension = ".png";
    }
    filename = allocate_image_name(document, extension);
  } else {
    const std::string dest = join_path(document.sidecar_dir(), filename);
    if (platform_.file_exists(dest) && dest != source_path) {
      const std::string stem = stem_of(filename);
      const std::string extension = extension_of(filename);
      int suffix = 2;
      do {
        filename = stem + "-" + std::to_string(suffix) + extension;
        ++suffix;
      } while (suffix < 100000 && platform_.file_exists(join_path(document.sidecar_dir(), filename)));
      if (platform_.file_exists(join_path(document.sidecar_dir(), filename))) {
        return false;
      }
    }
  }
  if (filename.empty() || !valid_image_filename(filename)) {
    return false;
  }

  const std::string dest = join_path(document.sidecar_dir(), filename);
  if (dest != source_path && !store_image_bytes(document, filename, bytes.data(), bytes.size())) {
    return false;
  }
  if (dest == source_path && !platform_.file_exists(dest)) {
    return false;
  }
  return insert_image_marker(document, filename);
}

bool App::is_image_line(int tab_index, int line) const {
  if (tab_index < 0 || tab_index >= tab_count()) {
    return false;
  }
  const Document& document = this->document(tab_index);
  std::size_t start = 0;
  std::size_t end = 0;
  if (!line_bounds(document.text(), line, start, end)) {
    return false;
  }
  std::string filename;
  if (!parse_document_image_marker(
          platform_, document, copy_range(document.text(), start, end - start), filename, nullptr)) {
    return false;
  }
  if (document.sidecar_dir().empty()) {
    return false;
  }
  return platform_.file_exists(join_path(document.sidecar_dir(), filename));
}

std::string App::image_line_path(int tab_index, int line) const {
  if (!is_image_line(tab_index, line)) {
    return {};
  }
  const Document& document = this->document(tab_index);
  std::size_t start = 0;
  std::size_t end = 0;
  if (!line_bounds(document.text(), line, start, end)) {
    return {};
  }
  std::string filename;
  if (!parse_document_image_marker(
          platform_, document, copy_range(document.text(), start, end - start), filename, nullptr)) {
    return {};
  }
  return join_path(document.sidecar_dir(), filename);
}

int App::image_line_display_width(int tab_index, int line) const {
  if (!is_image_line(tab_index, line)) {
    return 0;
  }
  const Document& document = this->document(tab_index);
  std::size_t start = 0;
  std::size_t end = 0;
  if (!line_bounds(document.text(), line, start, end)) {
    return 0;
  }
  std::string filename;
  int display_width = 0;
  if (!parse_document_image_marker(
          platform_,
          document,
          copy_range(document.text(), start, end - start),
          filename,
          &display_width)) {
    return 0;
  }
  return display_width;
}

bool App::set_image_display_width(int line, int width) {
  if (!is_image_line(active_, line)) {
    return false;
  }

  Document& document = active_document();
  std::size_t start = 0;
  std::size_t marker_end = 0;
  std::size_t unit_end = 0;
  if (!image_unit_for_line(line, start, marker_end, unit_end)) {
    return false;
  }

  const std::string current = copy_range(document.text(), start, marker_end - start);
  std::string filename;
  if (!parse_document_image_marker(platform_, document, current, filename, nullptr)) {
    return false;
  }

  const std::string rewritten = format_image_marker(filename, width);
  const std::size_t caret_before = document.caret();
  const std::size_t anchor_before = document.anchor();
  const bool keep_unit = (caret_before >= start && caret_before <= unit_end) ||
                         (anchor_before >= start && anchor_before <= unit_end);

  if (rewritten != current) {
    if (keep_unit && unit_end > marker_end) {
      document.set_caret(start, false);
      document.set_caret(unit_end, true);
      document.insert_utf8(rewritten + "\n");
    } else {
      document.set_caret(start, false);
      document.set_caret(marker_end, true);
      document.insert_utf8(rewritten);
    }
  }

  if (keep_unit) {
    std::size_t new_start = 0;
    std::size_t new_marker_end = 0;
    std::size_t new_unit_end = 0;
    if (image_unit_for_line(line, new_start, new_marker_end, new_unit_end)) {
      document.set_caret(new_start, false);
      document.set_caret(new_unit_end, true);
    }
  } else if (rewritten != current) {
    const std::ptrdiff_t delta =
        static_cast<std::ptrdiff_t>(rewritten.size()) - static_cast<std::ptrdiff_t>(current.size());
    auto shift = [&](std::size_t pos) {
      if (pos > marker_end) {
        return static_cast<std::size_t>(static_cast<std::ptrdiff_t>(pos) + delta);
      }
      if (pos > start) {
        return start + rewritten.size();
      }
      return pos;
    };
    document.set_caret(shift(anchor_before), false);
    document.set_caret(shift(caret_before), true);
  }

  persist_session();
  return true;
}

void App::undo() {
  active_document().undo();
  persist_session();
}

void App::redo() {
  active_document().redo();
  persist_session();
}

bool App::find_next(std::string_view needle, bool match_case, bool search_down) {
  if (needle.empty()) {
    return false;
  }
  Document& document = active_document();
  const GapBuffer& text = document.text();
  std::size_t found = kNpos;
  if (search_down) {
    const std::size_t start = document.has_selection() ? document.selection_end() : document.caret();
    found = find_down(text, start, needle, match_case);
    if (found == kNpos) {
      found = find_down(text, 0, needle, match_case);
    }
  } else {
    const std::size_t start =
        document.has_selection() ? document.selection_begin() : document.caret();
    found = find_up(text, start, needle, match_case);
    if (found == kNpos) {
      found = find_up(text, text.size() + 1, needle, match_case);
    }
  }
  if (found == kNpos) {
    return false;
  }
  select_match(document, found, needle.size());
  return true;
}

bool App::replace_next(std::string_view needle, std::string_view replacement, bool match_case) {
  if (needle.empty()) {
    return false;
  }
  Document& document = active_document();
  if (!selection_matches(document, needle, match_case) &&
      !find_next(needle, match_case, true)) {
    return false;
  }
  document.insert_utf8(normalize_lf(replacement));
  persist_session();
  return true;
}

int App::replace_all(std::string_view needle, std::string_view replacement, bool match_case) {
  if (needle.empty()) {
    return 0;
  }
  Document& document = active_document();
  const std::string inserted = normalize_lf(replacement);
  std::vector<std::size_t> matches;
  std::size_t pos = 0;
  while (pos + needle.size() <= document.text().size()) {
    if (match_at(document.text(), pos, needle, match_case)) {
      matches.push_back(pos);
      pos += needle.size();
    } else {
      ++pos;
    }
  }
  for (std::size_t i = matches.size(); i > 0; --i) {
    const std::size_t at = matches[i - 1];
    select_match(document, at, needle.size());
    document.insert_utf8(inserted);
  }
  persist_session();
  return static_cast<int>(matches.size());
}

bool App::go_to_line(int line) {
  if (line < 1) {
    return false;
  }
  Document& document = active_document();
  const GapBuffer& text = document.text();
  int current = 1;
  std::size_t pos = 0;
  while (current < line && pos < text.size()) {
    if (text.at(pos) == '\n') {
      ++current;
    }
    ++pos;
  }
  if (current != line) {
    return false;
  }
  document.set_caret(pos, false);
  return true;
}

void App::set_wrap(bool wrap) {
  wrap_ = wrap;
  save_settings();
}

void App::set_line_numbers(bool on) {
  line_numbers_ = on;
  save_settings();
}

void App::set_font(std::string family, int size) {
  if (!family.empty()) {
    font_family_ = std::move(family);
  }
  if (size > 0) {
    font_size_ = size;
  }
  save_settings();
}

void App::set_zoom(int percent) {
  if (percent < 10) {
    percent = 10;
  } else if (percent > 500) {
    percent = 500;
  }
  zoom_ = percent;
  save_settings();
}

void App::set_window_placement(int x, int y, int width, int height, bool maximized) {
  if (width < 1 || height < 1) {
    return;
  }
  if (window_placement_valid_ && window_x_ == x && window_y_ == y && window_width_ == width &&
      window_height_ == height && window_maximized_ == maximized) {
    return;
  }
  window_x_ = x;
  window_y_ = y;
  window_width_ = width;
  window_height_ = height;
  window_maximized_ = maximized;
  window_placement_valid_ = true;
  settings_dirty_ = true;
}

void App::set_encoding(Encoding encoding) {
  Document& document = active_document();
  if (document.encoding() == encoding) {
    return;
  }
  document.set_encoding(encoding);
  persist_session();
}

void App::set_line_ending(LineEnding line_ending) {
  Document& document = active_document();
  if (document.line_ending() == line_ending) {
    return;
  }
  document.set_line_ending(line_ending);
  persist_session();
}

void App::insert_time_date() {
  insert_text(platform_.local_datetime_stamp());
}

int App::caret_line() const {
  return active_document().line();
}

int App::caret_column() const {
  return active_document().column();
}

std::string App::status_text() const {
  const Document& document = active_document();
  std::string text = "Ln ";
  text += std::to_string(document.line());
  text += ", Col ";
  text += std::to_string(document.column());
  text += " | ";
  text += encoding_label(document.encoding());
  text += " | ";
  text += line_ending_label(document.line_ending());
  text += " | ";
  text += std::to_string(zoom_);
  text += "%";
  return text;
}

bool App::confirm_save_tab(int index) {
  if (index < 0 || index >= tab_count()) {
    return true;
  }
  Document& doc = this->document(index);
  if (!doc.dirty()) {
    return true;
  }
  const SavePrompt prompt = platform_.show_save_prompt(tab_title(index));
  if (prompt == SavePrompt::Cancel) {
    return false;
  }
  if (prompt == SavePrompt::Discard) {
    revert_tab(index);
    save_session();
    return true;
  }
  const int previous = active_;
  active_ = index;
  const bool saved = save_active();
  if (!saved) {
    active_ = previous;
    return false;
  }
  active_ = previous;
  return true;
}

void App::close_tab(int index) {
  if (index < 0 || index >= tab_count()) {
    return;
  }
  tabs_.erase(tabs_.begin() + index);
  if (tabs_.empty()) {
    tabs_.emplace_back();
    tabs_.front().reset_untitled();
    assign_session_sidecar(tabs_.front());
    active_ = 0;
    save_session();
    return;
  }
  if (active_ > index) {
    --active_;
  } else if (active_ >= tab_count()) {
    active_ = tab_count() - 1;
  }
  save_session();
}

void App::select_tab(int index) {
  if (index < 0 || index >= tab_count() || index == active_) {
    return;
  }
  active_ = index;
  save_session();
}

bool App::write_document(Document& document, std::string_view path) {
  std::vector<std::uint8_t> bytes;
  bool lossy = false;
  if (!document.encode_for_save(platform_, bytes, lossy)) {
    if (lossy) {
      platform_.show_error("This note contains characters that cannot be saved with ANSI encoding.");
    } else {
      platform_.show_error("Could not encode the file.");
    }
    return false;
  }

  const std::string source_dir = document.sidecar_dir();
  const std::string dest_dir = sidecar_for_note(path);
  if (!migrate_sidecar(document, source_dir, path)) {
    platform_.show_error("Could not save the note images.");
    return false;
  }

  const std::string dest(path);
  const std::string temp = dest + ".bn.tmp";
  const std::uint8_t* data = bytes.empty() ? nullptr : bytes.data();
  if (!platform_.write_file(temp, data, bytes.size())) {
    platform_.show_error("Could not save the file.");
    return false;
  }
  if (!platform_.replace_file(temp, dest)) {
    platform_.show_error("Could not save the file.");
    return false;
  }
  document.set_sidecar_dir(dest_dir);
  cleanup_sidecar_after_save(document, source_dir, dest_dir);
  document.mark_saved();
  remember_recent(path);
  save_session();
  return true;
}

void App::assign_session_sidecar(Document& document) {
  const std::string session = platform_.session_dir();
  if (session.empty()) {
    document.set_sidecar_dir({});
    return;
  }
  const std::string name = "unsaved-" + std::to_string(next_unsaved_id_++) + ".images";
  document.set_sidecar_dir(join_path(session, name));
}

bool App::ensure_document_sidecar(Document& document) {
  if (document.sidecar_dir().empty()) {
    if (document.path().empty()) {
      assign_session_sidecar(document);
    } else {
      document.set_sidecar_dir(sidecar_for_note(document.path()));
    }
  }
  if (document.sidecar_dir().empty()) {
    return false;
  }
  return platform_.create_directories(document.sidecar_dir());
}

bool App::migrate_sidecar(
    const Document& document,
    std::string_view source_dir,
    std::string_view note_path) {
  const std::string dest_dir = sidecar_for_note(note_path);
  std::vector<std::string> names;
  collect_text_image_names(platform_, document, names);
  for (const Document::EditRecord& record : document.undo_) {
    for (const std::string& name : record.image_names) {
      add_unique_name(names, name);
    }
  }
  for (const Document::EditRecord& record : document.redo_) {
    for (const std::string& name : record.image_names) {
      add_unique_name(names, name);
    }
  }

  bool needed = false;
  for (const std::string& name : names) {
    if (!source_dir.empty() && platform_.file_exists(join_path(source_dir, name))) {
      needed = true;
      break;
    }
    if (platform_.file_exists(join_path(dest_dir, name))) {
      needed = true;
      break;
    }
  }
  if (needed && !platform_.create_directories(dest_dir)) {
    return false;
  }
  if (!source_dir.empty() && source_dir != dest_dir) {
    for (const std::string& name : names) {
      const std::string from = join_path(source_dir, name);
      const std::string to = join_path(dest_dir, name);
      if (!platform_.file_exists(from)) {
        continue;
      }
      if (!copy_platform_file(platform_, from, to)) {
        return false;
      }
    }
  }
  return true;
}

void App::cleanup_sidecar_after_save(
    const Document& document,
    std::string_view source_dir,
    std::string_view dest_dir) {
  std::vector<std::string> keep;
  collect_text_image_names(platform_, document, keep);
  for (const Document::EditRecord& record : document.undo_) {
    for (const std::string& name : record.image_names) {
      add_unique_name(keep, name);
    }
  }
  for (const Document::EditRecord& record : document.redo_) {
    for (const std::string& name : record.image_names) {
      add_unique_name(keep, name);
    }
  }

  const std::string session = platform_.session_dir();
  if (!source_dir.empty() && source_dir != dest_dir && path_is_under(source_dir, session)) {
    for (const std::string& name : keep) {
      platform_.delete_file(join_path(source_dir, name));
    }
    std::vector<std::string> leftover;
    if (platform_.list_files(source_dir, leftover)) {
      for (const std::string& listed : leftover) {
        const std::string name = listed_file_name(listed);
        if (!valid_image_filename(name)) {
          continue;
        }
        platform_.delete_file(join_path(source_dir, name));
      }
    }
  }

  std::vector<std::string> stored;
  if (!platform_.list_files(dest_dir, stored)) {
    return;
  }
  for (const std::string& listed : stored) {
    const std::string name = listed_file_name(listed);
    if (!valid_image_filename(name) || name_in_list(keep, name)) {
      continue;
    }
    platform_.delete_file(join_path(dest_dir, name));
  }
}

std::string App::allocate_image_name(const Document& document, std::string_view extension) const {
  int next = 1;
  const GapBuffer& text = document.text();
  std::size_t start = 0;
  for (std::size_t i = 0; i <= text.size(); ++i) {
    if (i < text.size() && text.at(i) != '\n') {
      continue;
    }
    std::string filename;
    if (parse_document_image_marker(
            platform_, document, copy_range(text, start, i - start), filename, nullptr)) {
      const int index = marker_index(filename);
      if (index >= next) {
        next = index + 1;
      }
    }
    start = i + 1;
    if (i == text.size()) {
      break;
    }
  }

  std::string ext(extension);
  if (ext.empty() || ext.front() != '.') {
    ext = ".png";
  }
  for (int n = next; n < 100000; ++n) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "img-%04d", n);
    std::string name = buf;
    name += ext;
    if (document.sidecar_dir().empty() ||
        !platform_.file_exists(join_path(document.sidecar_dir(), name))) {
      return name;
    }
  }
  return {};
}

bool App::store_image_bytes(
    Document& document,
    std::string_view filename,
    const std::uint8_t* data,
    std::size_t size) {
  if (!valid_image_filename(filename) || !ensure_document_sidecar(document)) {
    return false;
  }
  return platform_.write_file(join_path(document.sidecar_dir(), filename), data, size);
}

bool App::insert_image_marker(Document& document, std::string_view filename) {
  if (!valid_image_filename(filename)) {
    return false;
  }
  expand_image_selection();
  if (snap_insert_caret_for_image()) {
    document.insert_utf8("\n");
  }
  const std::size_t pos = document.has_selection() ? document.selection_begin() : document.caret();
  const GapBuffer& text = document.text();
  const bool at_line_start = pos == 0 || (pos > 0 && text.at(pos - 1) == '\n');
  const std::size_t after = document.has_selection() ? document.selection_end() : pos;
  const bool at_line_end = after >= text.size() || text.at(after) == '\n';

  std::string inserted;
  if (!at_line_start) {
    inserted.push_back('\n');
  }
  inserted += format_image_marker(filename, 0);
  if (!at_line_end || after >= text.size()) {
    inserted.push_back('\n');
  }
  document.insert_utf8(inserted);
  document.set_caret(document.caret(), false);
  persist_session();
  return true;
}

bool App::png_bytes_for_image(std::string_view path, std::vector<std::uint8_t>& png) const {
  png.clear();
  std::vector<std::uint8_t> bytes;
  if (platform_.read_file(path, bytes) && is_png_bytes(bytes)) {
    png = std::move(bytes);
    return true;
  }
  return platform_.encode_png_from_file(path, png) && !png.empty();
}

void App::open_startup_paths(const std::vector<std::string>& paths) {
  for (const std::string& path : paths) {
    if (path.empty()) {
      continue;
    }
    const int existing = find_open_path(path);
    if (existing >= 0) {
      select_tab(existing);
      remember_recent(path);
      continue;
    }
    open_path(path);
  }
}

void App::drop_paths(const std::vector<std::string>& paths) {
  if (paths.empty()) {
    return;
  }
  if (tabs_.empty()) {
    new_tab();
  }

  const int image_tab = active_;
  std::vector<std::string> text_paths;
  std::vector<std::string> image_paths;
  for (const std::string& path : paths) {
    if (path.empty() || !platform_.file_exists(path)) {
      continue;
    }
    if (path_looks_like_image(path)) {
      image_paths.push_back(path);
    } else {
      text_paths.push_back(path);
    }
  }

  if (!image_paths.empty() && image_tab >= 0 && image_tab < tab_count()) {
    select_tab(image_tab);
    for (const std::string& path : image_paths) {
      insert_image_file(path);
    }
  }

  for (const std::string& path : text_paths) {
    const int existing = find_open_path(path);
    if (existing >= 0) {
      select_tab(existing);
      remember_recent(path);
      continue;
    }
    open_path(path);
  }
  save_session();
}

bool App::open_recent(int index) {
  if (index < 0 || index >= static_cast<int>(recent_files_.size())) {
    return false;
  }
  const std::string path = recent_files_[static_cast<std::size_t>(index)];
  if (!platform_.file_exists(path)) {
    recent_files_.erase(recent_files_.begin() + index);
    save_settings();
    platform_.show_error("Could not open the file.");
    return false;
  }
  const int existing = find_open_path(path);
  if (existing >= 0) {
    select_tab(existing);
    remember_recent(path);
    return true;
  }
  return open_path(path);
}

bool App::save_session() {
  const std::string dir = platform_.session_dir();
  if (dir.empty() || !platform_.create_directories(dir)) {
    return false;
  }

  std::size_t estimate = 64;
  for (const Document& document : tabs_) {
    estimate += 128 + document.path().size() + document.sidecar_dir().size();
    if (document.dirty() || document.path().empty()) {
      estimate += document.text().size();
    }
  }

  std::vector<std::uint8_t> out;
  out.reserve(estimate);
  append_bytes(out, "BNSESSION 1\n");
  append_bytes(out, "active=");
  append_bytes(out, std::to_string(active_));
  append_bytes(out, "\nnext_unsaved=");
  append_bytes(out, std::to_string(next_unsaved_id_));
  append_bytes(out, "\n");

  for (const Document& document : tabs_) {
    const bool store_text = document.dirty() || document.path().empty();
    append_bytes(out, "tab\npath=");
    append_bytes(out, document.path());
    append_bytes(out, "\nencoding=");
    append_bytes(out, encoding_token(document.encoding()));
    append_bytes(out, "\nline_ending=");
    append_bytes(out, line_ending_token(document.line_ending()));
    append_bytes(out, "\ndirty=");
    append_bytes(out, document.dirty() ? "1" : "0");
    append_bytes(out, "\ncaret=");
    append_bytes(out, std::to_string(document.caret()));
    append_bytes(out, "\nanchor=");
    append_bytes(out, std::to_string(document.anchor()));
    append_bytes(out, "\nsidecar=");
    append_bytes(out, document.sidecar_dir());
    append_bytes(out, "\ntext_len=");
    if (store_text) {
      append_bytes(out, std::to_string(document.text().size()));
      append_bytes(out, "\n");
      append_gap_text(out, document.text());
      append_bytes(out, "\nendtab\n");
    } else {
      append_bytes(out, "0\nendtab\n");
    }
  }

  const bool saved = write_state_file(state_file_path("session.txt"), out);
  if (saved) {
    session_dirty_ = false;
  }
  return saved;
}

bool App::restore_session() {
  std::vector<std::uint8_t> bytes;
  if (!read_state_file(state_file_path("session.txt"), bytes) || bytes.empty()) {
    return false;
  }
  const std::string_view data(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  std::size_t pos = 0;
  std::string_view line;
  if (!next_line(data, pos, line) || line != "BNSESSION 1") {
    return false;
  }

  int active = 0;
  int next_unsaved = next_unsaved_id_;
  std::vector<Document> restored;

  while (next_line(data, pos, line)) {
    if (line.empty()) {
      continue;
    }
    std::string_view key;
    std::string_view value;
    if (split_key(line, key, value)) {
      if (key == "active") {
        parse_int(value, active);
      } else if (key == "next_unsaved") {
        parse_int(value, next_unsaved);
      }
      continue;
    }
    if (line != "tab") {
      continue;
    }

    std::string path;
    std::string sidecar;
    Encoding encoding = Encoding::Utf8;
    LineEnding line_ending = LineEnding::Crlf;
    bool dirty = false;
    std::size_t caret = 0;
    std::size_t anchor = 0;
    std::size_t text_len = 0;
    bool saw_text_len = false;
    bool closed = false;

    while (next_line(data, pos, line)) {
      if (line == "endtab") {
        closed = true;
        break;
      }
      if (!split_key(line, key, value)) {
        continue;
      }
      if (key == "path") {
        path.assign(value);
      } else if (key == "encoding") {
        encoding = parse_encoding(value);
      } else if (key == "line_ending") {
        line_ending = parse_line_ending(value);
      } else if (key == "dirty") {
        dirty = value == "1";
      } else if (key == "caret") {
        parse_size(value, caret);
      } else if (key == "anchor") {
        parse_size(value, anchor);
      } else if (key == "sidecar") {
        sidecar.assign(value);
      } else if (key == "text_len") {
        if (!parse_size(value, text_len)) {
          return false;
        }
        saw_text_len = true;
        break;
      }
    }
    if (!saw_text_len) {
      return false;
    }

    std::string_view text;
    if (text_len > 0) {
      if (pos + text_len > data.size()) {
        return false;
      }
      text = data.substr(pos, text_len);
      pos += text_len;
      if (pos < data.size() && data[pos] == '\r') {
        ++pos;
      }
      if (pos < data.size() && data[pos] == '\n') {
        ++pos;
      }
    }
    if (!closed) {
      while (next_line(data, pos, line)) {
        if (line == "endtab") {
          closed = true;
          break;
        }
      }
    }
    if (!closed) {
      return false;
    }

    Document document;
    document.reset_untitled();
    const bool store_text = dirty || path.empty();
    if (!store_text) {
      if (!load_saved_tab(document, path)) {
        continue;
      }
    } else {
      document.restore_utf8(text, encoding, line_ending, dirty, caret, anchor);
      if (!path.empty()) {
        document.set_path(path);
      }
      if (sidecar.empty()) {
        if (path.empty()) {
          assign_session_sidecar(document);
        } else {
          document.set_sidecar_dir(sidecar_for_note(path));
        }
      } else {
        document.set_sidecar_dir(sidecar);
      }
      const int unsaved_id = unsaved_id_from_sidecar(document.sidecar_dir());
      if (unsaved_id >= next_unsaved) {
        next_unsaved = unsaved_id + 1;
      }
    }
    if (!store_text) {
      if (!sidecar.empty()) {
        document.set_sidecar_dir(sidecar);
      }
      document.set_caret(anchor, false);
      document.set_caret(caret, true);
    }
    restored.push_back(std::move(document));
  }

  if (restored.empty()) {
    return false;
  }

  tabs_ = std::move(restored);
  if (next_unsaved > next_unsaved_id_) {
    next_unsaved_id_ = next_unsaved;
  }
  if (active < 0 || active >= tab_count()) {
    active = 0;
  }
  active_ = active;
  session_dirty_ = false;
  return true;
}

void App::remember_recent(std::string_view path) {
  if (path.empty()) {
    return;
  }
  constexpr std::size_t kMaxRecent = 10;
  for (std::size_t i = 0; i < recent_files_.size(); ++i) {
    if (recent_files_[i] == path) {
      recent_files_.erase(recent_files_.begin() + static_cast<std::ptrdiff_t>(i));
      break;
    }
  }
  recent_files_.insert(recent_files_.begin(), std::string(path));
  if (recent_files_.size() > kMaxRecent) {
    recent_files_.resize(kMaxRecent);
  }
  settings_dirty_ = true;
}

void App::revert_tab(int index) {
  if (index < 0 || index >= tab_count()) {
    return;
  }
  Document& document = this->document(index);
  if (!document.path().empty()) {
    const std::string path = document.path();
    load_saved_tab(document, path);
    return;
  }
  document.reset_untitled();
  assign_session_sidecar(document);
}

void App::persist_session() {
  session_dirty_ = true;
}

bool App::restore_after_show() {
  if (startup_restored_) {
    return true;
  }
  startup_restored_ = true;
  const bool restored = restore_session();
  open_startup_paths(platform_.startup_paths());
  return restored;
}

bool App::flush_session() {
  bool ok = true;
  if (session_dirty_ && !save_session()) {
    ok = false;
  }
  if (settings_dirty_ && !save_settings()) {
    ok = false;
  }
  return ok;
}

void App::load_settings() {
  settings_loaded_ = true;
  std::vector<std::uint8_t> bytes;
  if (!read_state_file(state_file_path("settings.txt"), bytes) || bytes.empty()) {
    return;
  }
  const std::string_view data(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  std::size_t pos = 0;
  std::string_view line;
  if (!next_line(data, pos, line) || line != "BNSETTINGS 1") {
    return;
  }
  recent_files_.clear();
  window_placement_valid_ = false;
  window_x_ = 0;
  window_y_ = 0;
  window_width_ = 0;
  window_height_ = 0;
  window_maximized_ = false;
  bool saw_x = false;
  bool saw_y = false;
  bool saw_width = false;
  bool saw_height = false;
  int loaded_x = 0;
  int loaded_y = 0;
  int loaded_width = 0;
  int loaded_height = 0;
  bool loaded_maximized = false;
  bool in_recent = false;
  while (next_line(data, pos, line)) {
    if (line == "recent") {
      in_recent = true;
      continue;
    }
    if (in_recent) {
      if (!line.empty()) {
        recent_files_.emplace_back(line);
      }
      continue;
    }
    std::string_view key;
    std::string_view value;
    if (!split_key(line, key, value)) {
      continue;
    }
    if (key == "wrap") {
      wrap_ = value == "1";
    } else if (key == "line_numbers") {
      line_numbers_ = value == "1";
    } else if (key == "font" && !value.empty()) {
      font_family_.assign(value);
    } else if (key == "size") {
      int size = font_size_;
      if (parse_int(value, size) && size > 0) {
        font_size_ = size;
      }
    } else if (key == "zoom") {
      int zoom = zoom_;
      if (parse_int(value, zoom)) {
        if (zoom < 10) {
          zoom = 10;
        } else if (zoom > 500) {
          zoom = 500;
        }
        zoom_ = zoom;
      }
    } else if (key == "x") {
      int parsed = 0;
      if (parse_int(value, parsed)) {
        loaded_x = parsed;
        saw_x = true;
      }
    } else if (key == "y") {
      int parsed = 0;
      if (parse_int(value, parsed)) {
        loaded_y = parsed;
        saw_y = true;
      }
    } else if (key == "width") {
      int parsed = 0;
      if (parse_int(value, parsed)) {
        loaded_width = parsed;
        saw_width = true;
      }
    } else if (key == "height") {
      int parsed = 0;
      if (parse_int(value, parsed)) {
        loaded_height = parsed;
        saw_height = true;
      }
    } else if (key == "maximized") {
      loaded_maximized = value == "1";
    }
  }
  if (saw_x && saw_y && saw_width && saw_height && loaded_width > 0 && loaded_height > 0) {
    window_x_ = loaded_x;
    window_y_ = loaded_y;
    window_width_ = loaded_width;
    window_height_ = loaded_height;
    window_maximized_ = loaded_maximized;
    window_placement_valid_ = true;
  }
}

bool App::save_settings() {
  if (!settings_loaded_) {
    return false;
  }
  const std::string dir = platform_.session_dir();
  if (dir.empty() || !platform_.create_directories(dir)) {
    return false;
  }
  std::vector<std::uint8_t> out;
  append_bytes(out, "BNSETTINGS 1\nwrap=");
  append_bytes(out, wrap_ ? "1" : "0");
  append_bytes(out, "\nline_numbers=");
  append_bytes(out, line_numbers_ ? "1" : "0");
  append_bytes(out, "\nfont=");
  append_bytes(out, font_family_);
  append_bytes(out, "\nsize=");
  append_bytes(out, std::to_string(font_size_));
  append_bytes(out, "\nzoom=");
  append_bytes(out, std::to_string(zoom_));
  if (window_placement_valid_) {
    append_bytes(out, "\nx=");
    append_bytes(out, std::to_string(window_x_));
    append_bytes(out, "\ny=");
    append_bytes(out, std::to_string(window_y_));
    append_bytes(out, "\nwidth=");
    append_bytes(out, std::to_string(window_width_));
    append_bytes(out, "\nheight=");
    append_bytes(out, std::to_string(window_height_));
    append_bytes(out, "\nmaximized=");
    append_bytes(out, window_maximized_ ? "1" : "0");
  }
  append_bytes(out, "\nrecent\n");
  for (const std::string& path : recent_files_) {
    append_bytes(out, path);
    append_bytes(out, "\n");
  }
  if (!write_state_file(state_file_path("settings.txt"), out)) {
    return false;
  }
  settings_dirty_ = false;
  return true;
}

std::string App::state_file_path(std::string_view name) const {
  const std::string dir = platform_.session_dir();
  if (dir.empty()) {
    return {};
  }
  return join_path(dir, name);
}

bool App::write_state_file(std::string_view path, const std::vector<std::uint8_t>& bytes) {
  if (path.empty()) {
    return false;
  }
  const std::string dest(path);
  const std::string temp = dest + ".bn.tmp";
  const std::uint8_t* data = bytes.empty() ? nullptr : bytes.data();
  if (!platform_.write_file(temp, data, bytes.size())) {
    return false;
  }
  return platform_.replace_file(temp, dest);
}

bool App::read_state_file(std::string_view path, std::vector<std::uint8_t>& bytes) const {
  bytes.clear();
  if (path.empty()) {
    return false;
  }
  return platform_.read_file(path, bytes);
}

bool App::load_saved_tab(Document& document, std::string_view path) {
  if (path.empty()) {
    return false;
  }
  std::vector<std::uint8_t> bytes;
  if (!platform_.read_file(path, bytes)) {
    return false;
  }
  if (!document.load_from_bytes(bytes, platform_)) {
    return false;
  }
  document.set_path(std::string(path));
  document.set_sidecar_dir(sidecar_for_note(path));
  document.mark_saved();
  return true;
}

int App::find_open_path(std::string_view path) const {
  if (path.empty()) {
    return -1;
  }
  for (int i = 0; i < tab_count(); ++i) {
    if (document(i).path() == path) {
      return i;
    }
  }
  return -1;
}

bool App::path_looks_like_image(std::string_view path) const {
  if (known_image_extension(path)) {
    return true;
  }
  int width = 0;
  int height = 0;
  return platform_.read_image_size(path, width, height) && width > 0 && height > 0;
}

int run_app(Platform& platform) {
  App app(platform);
  return platform.run(app);
}

}  // namespace bn
