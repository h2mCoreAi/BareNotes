#pragma once

#include <string>
#include <string_view>

namespace bn {

bool valid_image_filename(std::string_view filename);

using ImageSidecarExistsFn = bool (*)(void* user, std::string_view filename);

// Returns true for a syntactically valid whole-line marker.
// display_width 0 means no stored width.
// Sidecar existence stays with the caller, except exact-inner-text vs |WIDTH:
// if sidecar_exists reports that the whole inner text is an existing file,
// that exact filename wins and the line has no stored width.
bool parse_image_marker(
    std::string_view line,
    std::string& filename,
    int* display_width = nullptr,
    ImageSidecarExistsFn sidecar_exists = nullptr,
    void* user = nullptr);

std::string format_image_marker(std::string_view filename, int display_width);

}  // namespace bn
