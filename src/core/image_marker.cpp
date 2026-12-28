#include "core/image_marker.hpp"

#include <climits>
#include <string>
#include <string_view>

namespace bn {
namespace {

constexpr std::string_view kImagePrefix = "[[image:";
constexpr std::string_view kImageSuffix = "]]";

bool parse_decimal_width(std::string_view digits, int& width) {
  width = 0;
  if (digits.empty()) {
    return false;
  }
  long long value = 0;
  for (char c : digits) {
    if (c < '0' || c > '9') {
      return false;
    }
    value = value * 10 + (c - '0');
    if (value > INT_MAX) {
      return false;
    }
  }
  width = static_cast<int>(value);
  return true;
}

bool split_width_suffix(
    std::string_view inner,
    std::string_view& filename,
    int& width) {
  const auto bar = inner.find_last_of('|');
  if (bar == std::string_view::npos || bar == 0 || bar + 1 >= inner.size()) {
    return false;
  }
  const std::string_view name = inner.substr(0, bar);
  if (!valid_image_filename(name)) {
    return false;
  }
  if (!parse_decimal_width(inner.substr(bar + 1), width)) {
    return false;
  }
  filename = name;
  return true;
}

}  // namespace

bool valid_image_filename(std::string_view filename) {
  if (filename.empty() || filename == "." || filename == "..") {
    return false;
  }
  if (filename.find("..") != std::string_view::npos) {
    return false;
  }
  for (char c : filename) {
    if (c == '/' || c == '\\') {
      return false;
    }
  }
  return true;
}

bool parse_image_marker(
    std::string_view line,
    std::string& filename,
    int* display_width,
    ImageSidecarExistsFn sidecar_exists,
    void* user) {
  filename.clear();
  if (display_width) {
    *display_width = 0;
  }
  if (line.size() <= kImagePrefix.size() + kImageSuffix.size()) {
    return false;
  }
  if (line.substr(0, kImagePrefix.size()) != kImagePrefix) {
    return false;
  }
  if (line.substr(line.size() - kImageSuffix.size()) != kImageSuffix) {
    return false;
  }

  const std::string_view inner =
      line.substr(kImagePrefix.size(), line.size() - kImagePrefix.size() - kImageSuffix.size());
  if (sidecar_exists && valid_image_filename(inner) && sidecar_exists(user, inner)) {
    filename.assign(inner);
    return true;
  }

  std::string_view split_name;
  int width = 0;
  if (split_width_suffix(inner, split_name, width)) {
    filename.assign(split_name);
    if (display_width) {
      *display_width = width;
    }
    return true;
  }

  if (!valid_image_filename(inner)) {
    return false;
  }
  filename.assign(inner);
  return true;
}

std::string format_image_marker(std::string_view filename, int display_width) {
  std::string out = "[[image:";
  out.append(filename);
  if (display_width > 0) {
    out.push_back('|');
    out += std::to_string(display_width);
  }
  out += "]]";
  return out;
}

}  // namespace bn
