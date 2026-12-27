#pragma once

#include <windows.h>

#include <string>
#include <string_view>
#include <vector>

namespace bn {

inline std::wstring utf8_file_path_to_wide(std::string_view path) {
  if (path.empty()) {
    return {};
  }
  const int size = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), static_cast<int>(path.size()), nullptr, 0);
  if (size <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(size), L'\0');
  if (MultiByteToWideChar(
          CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), static_cast<int>(path.size()), wide.data(), size) !=
      size) {
    return {};
  }
  for (wchar_t& ch : wide) {
    if (ch == L'/') {
      ch = L'\\';
    }
  }
  return wide;
}

inline std::string wide_file_name_to_utf8(std::wstring_view wide) {
  if (wide.empty()) {
    return {};
  }
  const int size = WideCharToMultiByte(
      CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
  if (size <= 0) {
    return {};
  }
  std::string utf8(static_cast<std::size_t>(size), '\0');
  if (WideCharToMultiByte(
          CP_UTF8,
          0,
          wide.data(),
          static_cast<int>(wide.size()),
          utf8.data(),
          size,
          nullptr,
          nullptr) != size) {
    return {};
  }
  return utf8;
}

inline bool win_delete_file(std::string_view path) {
  const std::wstring wide = utf8_file_path_to_wide(path);
  if (wide.empty()) {
    return false;
  }
  return DeleteFileW(wide.c_str()) != FALSE;
}

inline bool win_list_files(std::string_view directory, std::vector<std::string>& names) {
  names.clear();
  std::wstring wide = utf8_file_path_to_wide(directory);
  if (wide.empty()) {
    return false;
  }
  const DWORD attrs = GetFileAttributesW(wide.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    return false;
  }
  if (wide.back() != L'\\' && wide.back() != L'/') {
    wide.push_back(L'\\');
  }
  wide.push_back(L'*');

  WIN32_FIND_DATAW found{};
  const HANDLE search = FindFirstFileW(wide.c_str(), &found);
  if (search == INVALID_HANDLE_VALUE) {
    return GetLastError() == ERROR_FILE_NOT_FOUND;
  }

  bool ok = true;
  do {
    if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      continue;
    }
    const std::wstring_view name(found.cFileName);
    if (name == L"." || name == L"..") {
      continue;
    }
    if (name.find(L'\\') != std::wstring_view::npos || name.find(L'/') != std::wstring_view::npos) {
      ok = false;
      break;
    }
    const std::string utf8 = wide_file_name_to_utf8(name);
    if (utf8.empty() && !name.empty()) {
      ok = false;
      break;
    }
    names.push_back(utf8);
  } while (FindNextFileW(search, &found));

  const DWORD err = GetLastError();
  FindClose(search);
  if (!ok || err != ERROR_NO_MORE_FILES) {
    names.clear();
    return false;
  }
  return true;
}

}  // namespace bn
