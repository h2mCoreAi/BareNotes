#include "win/win_file.hpp"
#include "win/win_image.hpp"

#include <windows.h>

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int fail(const char* message) {
  std::cerr << message << '\n';
  return 1;
}

std::wstring temp_dir() {
  wchar_t dir[MAX_PATH]{};
  const DWORD n = GetTempPathW(MAX_PATH, dir);
  if (n == 0 || n >= MAX_PATH) {
    return {};
  }
  return dir;
}

std::wstring temp_png_path() {
  std::wstring path = temp_dir();
  if (path.empty()) {
    return {};
  }
  path += L"barenotes-wic-test.png";
  return path;
}

bool write_bytes(const std::wstring& path, const std::uint8_t* data, std::size_t size) {
  const HANDLE file = CreateFileW(
      path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  const BOOL wrote = WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr);
  CloseHandle(file);
  return wrote && written == size;
}

bool has_name(const std::vector<std::string>& names, const char* want) {
  for (const std::string& name : names) {
    if (name == want) {
      return true;
    }
    if (name.find('\\') != std::string::npos || name.find('/') != std::string::npos) {
      return false;
    }
  }
  return false;
}

std::string wide_to_utf8(const std::wstring& wide) {
  if (wide.empty()) {
    return {};
  }
  const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1) {
    return {};
  }
  std::string utf8(static_cast<std::size_t>(size - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, utf8.data(), size, nullptr, nullptr);
  return utf8;
}

}  // namespace

int main() {
  bn::ScaledBitmap src;
  src.width = 4;
  src.height = 2;
  src.bgra = {
      0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255, 255, 255, 255, 255,
      0, 0, 0, 255, 32, 64, 96, 255, 10, 20, 30, 255, 40, 50, 60, 255,
  };

  std::vector<std::uint8_t> png;
  if (!bn::wic_encode_png(src, png) || png.size() < 8) {
    return fail("encode_png failed");
  }
  if (png[0] != 0x89 || png[1] != 'P' || png[2] != 'N' || png[3] != 'G') {
    return fail("encode_png did not write a PNG signature");
  }

  bn::ScaledBitmap decoded;
  if (!bn::wic_png_bytes_to_bgra(png.data(), png.size(), decoded)) {
    return fail("png bytes decode failed");
  }
  if (decoded.width != 4 || decoded.height != 2 || decoded.bgra.size() != src.bgra.size()) {
    return fail("png round-trip size mismatch");
  }

  const std::wstring wide = temp_png_path();
  const std::string path = wide_to_utf8(wide);
  if (path.empty()) {
    return fail("temp path failed");
  }
  if (!write_bytes(wide, png.data(), png.size())) {
    DeleteFileW(wide.c_str());
    return fail("temp write failed");
  }

  std::vector<std::uint8_t> from_file;
  if (!bn::wic_encode_png_from_file(path, from_file) || from_file.size() < 8) {
    DeleteFileW(wide.c_str());
    return fail("encode_png_from_file failed");
  }
  if (from_file[0] != 0x89 || from_file[1] != 'P' || from_file[2] != 'N' || from_file[3] != 'G') {
    DeleteFileW(wide.c_str());
    return fail("encode_png_from_file did not write a PNG signature");
  }
  bn::ScaledBitmap from_file_decoded;
  if (!bn::wic_png_bytes_to_bgra(from_file.data(), from_file.size(), from_file_decoded) ||
      from_file_decoded.width != 4 || from_file_decoded.height != 2) {
    DeleteFileW(wide.c_str());
    return fail("encode_png_from_file round-trip size mismatch");
  }
  if (bn::wic_encode_png_from_file("barenotes-missing-image.png", from_file)) {
    DeleteFileW(wide.c_str());
    return fail("encode_png_from_file accepted a missing file");
  }

  int width = 0;
  int height = 0;
  if (!bn::wic_read_image_size(path, width, height) || width != 4 || height != 2) {
    DeleteFileW(wide.c_str());
    return fail("read_image_size failed");
  }

  bn::ScaledBitmap scaled;
  if (!bn::wic_decode_image_scaled(path, 2, scaled) || scaled.width != 2 || scaled.height != 1) {
    DeleteFileW(wide.c_str());
    return fail("decode_image_scaled failed");
  }
  if (scaled.bgra.size() != 2u * 1u * 4u) {
    DeleteFileW(wide.c_str());
    return fail("scaled buffer is not display size");
  }

  std::vector<std::uint8_t> dib;
  if (!bn::bgra_to_dib(src, dib) || !bn::dib_to_bgra(dib.data(), dib.size(), decoded)) {
    DeleteFileW(wide.c_str());
    return fail("dib round-trip failed");
  }
  if (decoded.width != 4 || decoded.height != 2) {
    DeleteFileW(wide.c_str());
    return fail("dib size mismatch");
  }

  const std::uint8_t bmp[] = {
      0x42, 0x4D, 0x3A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
      0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
      0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00,
      0x00, 0x00};
  std::wstring bmp_wide = temp_dir();
  if (bmp_wide.empty()) {
    DeleteFileW(wide.c_str());
    return fail("temp dir failed");
  }
  bmp_wide += L"barenotes-wic-test.bmp";
  const std::string bmp_path = wide_to_utf8(bmp_wide);
  if (!write_bytes(bmp_wide, bmp, sizeof(bmp))) {
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("bmp write failed");
  }
  std::vector<std::uint8_t> from_bmp;
  if (!bn::wic_encode_png_from_file(bmp_path, from_bmp) || from_bmp.size() < 8 || from_bmp[0] != 0x89 ||
      from_bmp[1] != 'P' || from_bmp[2] != 'N' || from_bmp[3] != 'G') {
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("encode_png_from_file bmp failed");
  }
  bn::ScaledBitmap bmp_decoded;
  if (!bn::wic_png_bytes_to_bgra(from_bmp.data(), from_bmp.size(), bmp_decoded) || bmp_decoded.width != 1 ||
      bmp_decoded.height != 1) {
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("encode_png_from_file bmp size mismatch");
  }

  std::wstring list_dir = temp_dir();
  list_dir += L"barenotes-list-test";
  CreateDirectoryW(list_dir.c_str(), nullptr);
  std::wstring nested = list_dir + L"\\nested";
  CreateDirectoryW(nested.c_str(), nullptr);
  std::wstring listed_a = list_dir + L"\\alpha.txt";
  std::wstring listed_b = list_dir + L"\\beta.txt";
  const std::uint8_t letter = 'x';
  if (!write_bytes(listed_a, &letter, 1) || !write_bytes(listed_b, &letter, 1)) {
    DeleteFileW(listed_a.c_str());
    DeleteFileW(listed_b.c_str());
    RemoveDirectoryW(nested.c_str());
    RemoveDirectoryW(list_dir.c_str());
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("list fixture write failed");
  }

  std::vector<std::string> names;
  const std::string list_utf8 = wide_to_utf8(list_dir);
  if (!bn::win_list_files(list_utf8, names) || names.size() != 2 || !has_name(names, "alpha.txt") ||
      !has_name(names, "beta.txt")) {
    DeleteFileW(listed_a.c_str());
    DeleteFileW(listed_b.c_str());
    RemoveDirectoryW(nested.c_str());
    RemoveDirectoryW(list_dir.c_str());
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("list_files failed");
  }
  if (bn::win_list_files("barenotes-missing-dir", names)) {
    DeleteFileW(listed_a.c_str());
    DeleteFileW(listed_b.c_str());
    RemoveDirectoryW(nested.c_str());
    RemoveDirectoryW(list_dir.c_str());
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("list_files accepted a missing directory");
  }

  const std::string listed_a_utf8 = wide_to_utf8(listed_a);
  if (!bn::win_delete_file(listed_a_utf8) || bn::win_delete_file(listed_a_utf8)) {
    DeleteFileW(listed_a.c_str());
    DeleteFileW(listed_b.c_str());
    RemoveDirectoryW(nested.c_str());
    RemoveDirectoryW(list_dir.c_str());
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("delete_file failed");
  }
  if (!bn::win_list_files(list_utf8, names) || names.size() != 1 || !has_name(names, "beta.txt")) {
    DeleteFileW(listed_b.c_str());
    RemoveDirectoryW(nested.c_str());
    RemoveDirectoryW(list_dir.c_str());
    DeleteFileW(wide.c_str());
    DeleteFileW(bmp_wide.c_str());
    return fail("list_files after delete failed");
  }

  DeleteFileW(listed_b.c_str());
  RemoveDirectoryW(nested.c_str());
  RemoveDirectoryW(list_dir.c_str());
  DeleteFileW(wide.c_str());
  DeleteFileW(bmp_wide.c_str());
  std::cout << "wic ok\n";
  return 0;
}
