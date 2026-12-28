#include "win/win_update.hpp"

#include "win/win_file.hpp"

#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <winhttp.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shell32.lib")

namespace bn {
namespace {

constexpr wchar_t kLatestReleaseUrl[] =
    L"https://api.github.com/repos/h2mCoreAi/BareNotes/releases/latest";
constexpr wchar_t kUserAgent[] = L"BareNotes/1.0.2";
constexpr DWORD kApiTimeoutMs = 15000;
constexpr DWORD kDownloadTimeoutMs = 60000;
constexpr std::size_t kMaxJsonBytes = 1024 * 1024;
constexpr unsigned long long kMaxDownloadBytes = 64ull * 1024ull * 1024ull;
constexpr int kMaxRedirects = 8;
constexpr DWORD kIoChunk = 64 * 1024;

void skip_ws(std::string_view text, std::size_t& i) {
  while (i < text.size()) {
    const char ch = text[i];
    if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
      break;
    }
    ++i;
  }
}

bool parse_json_string(std::string_view text, std::size_t& i, std::string& out) {
  out.clear();
  if (i >= text.size() || text[i] != '"') {
    return false;
  }
  ++i;
  while (i < text.size()) {
    const char ch = text[i++];
    if (ch == '"') {
      return true;
    }
    if (static_cast<unsigned char>(ch) < 0x20) {
      return false;
    }
    if (ch != '\\') {
      out.push_back(ch);
      continue;
    }
    if (i >= text.size()) {
      return false;
    }
    const char esc = text[i++];
    switch (esc) {
      case '"':
      case '\\':
      case '/':
        out.push_back(esc);
        break;
      case 'b':
        out.push_back('\b');
        break;
      case 'f':
        out.push_back('\f');
        break;
      case 'n':
        out.push_back('\n');
        break;
      case 'r':
        out.push_back('\r');
        break;
      case 't':
        out.push_back('\t');
        break;
      case 'u': {
        if (i + 4 > text.size()) {
          return false;
        }
        unsigned code = 0;
        for (int n = 0; n < 4; ++n) {
          const char h = text[i++];
          code <<= 4;
          if (h >= '0' && h <= '9') {
            code |= static_cast<unsigned>(h - '0');
          } else if (h >= 'a' && h <= 'f') {
            code |= static_cast<unsigned>(h - 'a' + 10);
          } else if (h >= 'A' && h <= 'F') {
            code |= static_cast<unsigned>(h - 'A' + 10);
          } else {
            return false;
          }
        }
        if (code < 0x80) {
          out.push_back(static_cast<char>(code));
        } else if (code < 0x800) {
          out.push_back(static_cast<char>(0xC0 | (code >> 6)));
          out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        } else {
          out.push_back(static_cast<char>(0xE0 | (code >> 12)));
          out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
          out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        break;
      }
      default:
        return false;
    }
  }
  return false;
}

bool skip_json_value(std::string_view text, std::size_t& i);

bool skip_json_object(std::string_view text, std::size_t& i) {
  if (i >= text.size() || text[i] != '{') {
    return false;
  }
  ++i;
  skip_ws(text, i);
  if (i < text.size() && text[i] == '}') {
    ++i;
    return true;
  }
  while (i < text.size()) {
    std::string key;
    if (!parse_json_string(text, i, key)) {
      return false;
    }
    skip_ws(text, i);
    if (i >= text.size() || text[i] != ':') {
      return false;
    }
    ++i;
    if (!skip_json_value(text, i)) {
      return false;
    }
    skip_ws(text, i);
    if (i < text.size() && text[i] == ',') {
      ++i;
      skip_ws(text, i);
      continue;
    }
    if (i < text.size() && text[i] == '}') {
      ++i;
      return true;
    }
    return false;
  }
  return false;
}

bool skip_json_array(std::string_view text, std::size_t& i) {
  if (i >= text.size() || text[i] != '[') {
    return false;
  }
  ++i;
  skip_ws(text, i);
  if (i < text.size() && text[i] == ']') {
    ++i;
    return true;
  }
  while (i < text.size()) {
    if (!skip_json_value(text, i)) {
      return false;
    }
    skip_ws(text, i);
    if (i < text.size() && text[i] == ',') {
      ++i;
      skip_ws(text, i);
      continue;
    }
    if (i < text.size() && text[i] == ']') {
      ++i;
      return true;
    }
    return false;
  }
  return false;
}

bool skip_json_number(std::string_view text, std::size_t& i) {
  if (i < text.size() && text[i] == '-') {
    ++i;
  }
  if (i >= text.size() || text[i] < '0' || text[i] > '9') {
    return false;
  }
  if (text[i] == '0') {
    ++i;
  } else {
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
      ++i;
    }
  }
  if (i < text.size() && text[i] == '.') {
    ++i;
    if (i >= text.size() || text[i] < '0' || text[i] > '9') {
      return false;
    }
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
      ++i;
    }
  }
  if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
    ++i;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
      ++i;
    }
    if (i >= text.size() || text[i] < '0' || text[i] > '9') {
      return false;
    }
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
      ++i;
    }
  }
  return true;
}

bool skip_json_value(std::string_view text, std::size_t& i) {
  skip_ws(text, i);
  if (i >= text.size()) {
    return false;
  }
  const char ch = text[i];
  if (ch == '"') {
    std::string ignored;
    return parse_json_string(text, i, ignored);
  }
  if (ch == '{') {
    return skip_json_object(text, i);
  }
  if (ch == '[') {
    return skip_json_array(text, i);
  }
  if (ch == 't' && text.substr(i, 4) == "true") {
    i += 4;
    return true;
  }
  if (ch == 'f' && text.substr(i, 5) == "false") {
    i += 5;
    return true;
  }
  if (ch == 'n' && text.substr(i, 4) == "null") {
    i += 4;
    return true;
  }
  return skip_json_number(text, i);
}

bool parse_json_u64(std::string_view text, std::size_t& i, unsigned long long& out) {
  skip_ws(text, i);
  if (i >= text.size() || text[i] < '0' || text[i] > '9') {
    return false;
  }
  unsigned long long value = 0;
  while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
    const unsigned digit = static_cast<unsigned>(text[i] - '0');
    if (value > (~0ull - digit) / 10ull) {
      return false;
    }
    value = value * 10ull + digit;
    ++i;
  }
  out = value;
  return true;
}

bool ascii_iequal(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    char ca = a[i];
    char cb = b[i];
    if (ca >= 'A' && ca <= 'Z') {
      ca = static_cast<char>(ca - 'A' + 'a');
    }
    if (cb >= 'A' && cb <= 'Z') {
      cb = static_cast<char>(cb - 'A' + 'a');
    }
    if (ca != cb) {
      return false;
    }
  }
  return true;
}

bool parse_sha256_digest(std::string_view digest, std::string& hex) {
  hex.clear();
  constexpr std::string_view prefix = "sha256:";
  if (digest.size() != prefix.size() + 64) {
    return false;
  }
  if (!ascii_iequal(digest.substr(0, prefix.size()), prefix)) {
    return false;
  }
  hex.reserve(64);
  for (std::size_t i = prefix.size(); i < digest.size(); ++i) {
    char ch = digest[i];
    if (ch >= 'A' && ch <= 'F') {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) {
      hex.clear();
      return false;
    }
    hex.push_back(ch);
  }
  return true;
}

bool parse_asset_object(std::string_view text, std::size_t& i, UpdateAsset& asset, bool& matched) {
  matched = false;
  if (i >= text.size() || text[i] != '{') {
    return false;
  }
  ++i;
  skip_ws(text, i);
  std::string name;
  std::string url;
  std::string digest;
  unsigned long long size = 0;
  bool has_size = false;
  bool digest_null = false;
  if (i < text.size() && text[i] == '}') {
    ++i;
    return true;
  }
  while (i < text.size()) {
    std::string key;
    if (!parse_json_string(text, i, key)) {
      return false;
    }
    skip_ws(text, i);
    if (i >= text.size() || text[i] != ':') {
      return false;
    }
    ++i;
    skip_ws(text, i);
    if (key == "name") {
      if (!parse_json_string(text, i, name)) {
        return false;
      }
    } else if (key == "browser_download_url") {
      if (!parse_json_string(text, i, url)) {
        return false;
      }
    } else if (key == "size") {
      if (!parse_json_u64(text, i, size)) {
        return false;
      }
      has_size = true;
    } else if (key == "digest") {
      if (i < text.size() && text[i] == 'n' && text.substr(i, 4) == "null") {
        i += 4;
        digest_null = true;
      } else if (!parse_json_string(text, i, digest)) {
        return false;
      }
    } else if (!skip_json_value(text, i)) {
      return false;
    }
    skip_ws(text, i);
    if (i < text.size() && text[i] == ',') {
      ++i;
      skip_ws(text, i);
      continue;
    }
    if (i < text.size() && text[i] == '}') {
      ++i;
      break;
    }
    return false;
  }

  if (name.empty() || name != asset.name) {
    return true;
  }
  asset.download_url = url;
  asset.size = size;
  asset.has_size = has_size;
  if (!digest.empty() && !digest_null) {
    if (!parse_sha256_digest(digest, asset.sha256_hex)) {
      asset.sha256_hex.clear();
      return false;
    }
  }
  matched = true;
  return true;
}

std::wstring utf8_to_wide_text(std::string_view utf8) {
  if (utf8.empty()) {
    return {};
  }
  const int size = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  if (size <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(size), L'\0');
  if (MultiByteToWideChar(
          CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size) !=
      size) {
    return {};
  }
  return wide;
}

std::wstring utf8_to_wide_local(std::string_view utf8) {
  return utf8_file_path_to_wide(utf8);
}

std::string wide_to_utf8_local(std::wstring_view wide) {
  return wide_file_name_to_utf8(wide);
}

std::wstring module_path_wide() {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD written = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (written == 0) {
      return {};
    }
    if (written < path.size() - 1) {
      path.resize(written);
      return path;
    }
    path.resize(path.size() * 2);
  }
}

std::wstring parent_dir_wide(std::wstring_view path) {
  const auto slash = path.find_last_of(L"\\/");
  if (slash == std::wstring_view::npos) {
    return {};
  }
  return std::wstring(path.substr(0, slash));
}

bool file_exists_wide(const std::wstring& path) {
  const DWORD attrs = GetFileAttributesW(path.c_str());
  return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool delete_file_wide(const std::wstring& path) {
  if (!file_exists_wide(path)) {
    return true;
  }
  SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
  return DeleteFileW(path.c_str()) != FALSE;
}

bool try_delete_file_wide(const std::wstring& path) {
  for (int i = 0; i < 8; ++i) {
    if (delete_file_wide(path)) {
      return true;
    }
    Sleep(50);
  }
  return !file_exists_wide(path);
}

bool wide_ends_with_i(std::wstring_view text, std::wstring_view suffix) {
  if (text.size() < suffix.size()) {
    return false;
  }
  const std::wstring_view tail = text.substr(text.size() - suffix.size());
  if (tail.size() != suffix.size()) {
    return false;
  }
  for (std::size_t i = 0; i < suffix.size(); ++i) {
    wchar_t a = tail[i];
    wchar_t b = suffix[i];
    if (a >= L'A' && a <= L'Z') {
      a = static_cast<wchar_t>(a - L'A' + L'a');
    }
    if (b >= L'A' && b <= L'Z') {
      b = static_cast<wchar_t>(b - L'A' + L'a');
    }
    if (a != b) {
      return false;
    }
  }
  return true;
}

std::wstring lowercase_wide(std::wstring_view text) {
  std::wstring out(text);
  for (wchar_t& ch : out) {
    if (ch >= L'A' && ch <= L'Z') {
      ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
  }
  return out;
}

bool allowed_update_host(std::wstring_view host) {
  const std::wstring lower = lowercase_wide(host);
  if (lower == L"api.github.com" || lower == L"github.com" ||
      lower == L"objects.githubusercontent.com" || lower == L"githubusercontent.com") {
    return true;
  }
  constexpr std::wstring_view suffix = L".githubusercontent.com";
  return lower.size() > suffix.size() &&
         lower.compare(lower.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool crack_https_url(
    const std::wstring& url,
    std::wstring& host,
    INTERNET_PORT& port,
    std::wstring& path) {
  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  parts.dwSchemeLength = static_cast<DWORD>(-1);
  parts.dwHostNameLength = static_cast<DWORD>(-1);
  parts.dwUrlPathLength = static_cast<DWORD>(-1);
  parts.dwExtraInfoLength = static_cast<DWORD>(-1);
  if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts)) {
    return false;
  }
  if (parts.nScheme != INTERNET_SCHEME_HTTPS || !parts.lpszHostName || parts.dwHostNameLength == 0) {
    return false;
  }
  host.assign(parts.lpszHostName, parts.dwHostNameLength);
  port = parts.nPort;
  path.clear();
  if (parts.lpszUrlPath && parts.dwUrlPathLength > 0) {
    path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
  } else {
    path = L"/";
  }
  if (parts.lpszExtraInfo && parts.dwExtraInfoLength > 0) {
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  }
  return allowed_update_host(host);
}

bool resolve_redirect_url(const std::wstring& current, const std::wstring& location, std::wstring& next) {
  if (location.empty()) {
    return false;
  }
  if (location.size() >= 8 && (location.compare(0, 8, L"https://") == 0 ||
                               location.compare(0, 8, L"HTTPS://") == 0)) {
    next = location;
    return true;
  }
  if (location.size() >= 7 && (location.compare(0, 7, L"http://") == 0 ||
                               location.compare(0, 7, L"HTTP://") == 0)) {
    return false;
  }
  std::wstring host;
  INTERNET_PORT port = 0;
  std::wstring path;
  if (!crack_https_url(current, host, port, path)) {
    return false;
  }
  next = L"https://";
  next += host;
  if (port != INTERNET_DEFAULT_HTTPS_PORT) {
    next += L":";
    next += std::to_wstring(port);
  }
  if (location[0] == L'/') {
    next += location;
    return true;
  }
  const auto slash = path.find_last_of(L'/');
  if (slash != std::wstring::npos) {
    next += path.substr(0, slash + 1);
  } else {
    next += L"/";
  }
  next += location;
  return true;
}

class WinHttpHandle {
 public:
  WinHttpHandle() = default;
  explicit WinHttpHandle(HINTERNET handle) : handle_(handle) {}
  ~WinHttpHandle() { reset(); }
  WinHttpHandle(const WinHttpHandle&) = delete;
  WinHttpHandle& operator=(const WinHttpHandle&) = delete;
  WinHttpHandle(WinHttpHandle&& other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }
  WinHttpHandle& operator=(WinHttpHandle&& other) noexcept {
    if (this != &other) {
      reset();
      handle_ = other.handle_;
      other.handle_ = nullptr;
    }
    return *this;
  }

  HINTERNET get() const { return handle_; }
  explicit operator bool() const { return handle_ != nullptr; }

  void reset(HINTERNET handle = nullptr) {
    if (handle_) {
      WinHttpCloseHandle(handle_);
    }
    handle_ = handle;
  }

 private:
  HINTERNET handle_ = nullptr;
};

bool query_header_string(HINTERNET request, DWORD header, std::wstring& out) {
  out.clear();
  DWORD size = 0;
  WinHttpQueryHeaders(
      request, header, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size < sizeof(wchar_t)) {
    return false;
  }
  std::wstring buffer(size / sizeof(wchar_t), L'\0');
  if (!WinHttpQueryHeaders(
          request,
          header,
          WINHTTP_HEADER_NAME_BY_INDEX,
          buffer.data(),
          &size,
          WINHTTP_NO_HEADER_INDEX)) {
    return false;
  }
  if (!buffer.empty() && buffer.back() == L'\0') {
    buffer.pop_back();
  }
  out = std::move(buffer);
  return !out.empty();
}

bool query_status_code(HINTERNET request, DWORD& status) {
  DWORD size = sizeof(status);
  status = 0;
  return WinHttpQueryHeaders(
             request,
             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
             WINHTTP_HEADER_NAME_BY_INDEX,
             &status,
             &size,
             WINHTTP_NO_HEADER_INDEX) != FALSE;
}

bool query_content_length(HINTERNET request, unsigned long long& length, bool& present) {
  present = false;
  length = 0;
  std::wstring text;
  if (!query_header_string(request, WINHTTP_QUERY_CONTENT_LENGTH, text)) {
    return true;
  }
  unsigned long long value = 0;
  for (wchar_t ch : text) {
    if (ch < L'0' || ch > L'9') {
      return false;
    }
    const unsigned digit = static_cast<unsigned>(ch - L'0');
    if (value > (~0ull - digit) / 10ull) {
      return false;
    }
    value = value * 10ull + digit;
  }
  length = value;
  present = true;
  return true;
}

bool read_response_bytes(
    HINTERNET request,
    std::size_t max_bytes,
    std::string* text_out,
    HANDLE file,
    BCRYPT_HASH_HANDLE hash,
    unsigned long long& written) {
  written = 0;
  std::vector<char> chunk(kIoChunk);
  for (;;) {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request, &available)) {
      return false;
    }
    if (available == 0) {
      return true;
    }
    DWORD to_read = available;
    if (to_read > kIoChunk) {
      to_read = kIoChunk;
    }
    DWORD got = 0;
    if (!WinHttpReadData(request, chunk.data(), to_read, &got)) {
      return false;
    }
    if (got == 0) {
      return true;
    }
    written += got;
    if (written > max_bytes) {
      return false;
    }
    if (text_out) {
      text_out->append(chunk.data(), got);
    }
    if (file != INVALID_HANDLE_VALUE) {
      DWORD file_written = 0;
      if (!WriteFile(file, chunk.data(), got, &file_written, nullptr) || file_written != got) {
        return false;
      }
    }
    if (hash) {
      if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(chunk.data()), got, 0) < 0) {
        return false;
      }
    }
  }
}

bool https_get(
    std::wstring url,
    DWORD timeout_ms,
    std::size_t max_bytes,
    std::string* text_out,
    const std::wstring& dest_path,
    BCRYPT_HASH_HANDLE hash,
    unsigned long long* content_length_out,
    unsigned long long& bytes_out,
    std::string& error,
    bool api_request) {
  bytes_out = 0;
  if (content_length_out) {
    *content_length_out = 0;
  }
  WinHttpHandle session(WinHttpOpen(
      kUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session) {
    error = "Could not start the update check.";
    return false;
  }
  WinHttpSetTimeouts(session.get(), timeout_ms, timeout_ms, timeout_ms, timeout_ms);

  HANDLE file = INVALID_HANDLE_VALUE;
  if (!dest_path.empty()) {
    file = CreateFileW(
        dest_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
      error = "Could not write the update file.";
      return false;
    }
  }

  bool ok = false;
  for (int hop = 0; hop <= kMaxRedirects; ++hop) {
    std::wstring host;
    INTERNET_PORT port = 0;
    std::wstring path;
    if (!crack_https_url(url, host, port, path)) {
      error = "The update URL is not an allowed HTTPS GitHub address.";
      break;
    }

    WinHttpHandle connect(WinHttpConnect(session.get(), host.c_str(), port, 0));
    if (!connect) {
      error = "Could not connect to GitHub.";
      break;
    }
    WinHttpHandle request(WinHttpOpenRequest(
        connect.get(),
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE));
    if (!request) {
      error = "Could not start the GitHub request.";
      break;
    }
    DWORD disable = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable));

    const wchar_t* headers = api_request
                                 ? L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n"
                                 : L"Accept: application/octet-stream\r\n";
    if (!WinHttpSendRequest(
            request.get(), headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
      error = "Could not reach GitHub.";
      break;
    }

    DWORD status = 0;
    if (!query_status_code(request.get(), status)) {
      error = "GitHub returned an unreadable response.";
      break;
    }
    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
      std::wstring location;
      if (!query_header_string(request.get(), WINHTTP_QUERY_LOCATION, location)) {
        error = "GitHub redirected without a location.";
        break;
      }
      std::wstring next;
      if (!resolve_redirect_url(url, location, next)) {
        error = "GitHub redirected to a disallowed address.";
        break;
      }
      url = std::move(next);
      continue;
    }
    if (status != 200) {
      error = "GitHub returned an error.";
      break;
    }

    unsigned long long content_length = 0;
    bool has_length = false;
    if (!query_content_length(request.get(), content_length, has_length)) {
      error = "GitHub returned an invalid size.";
      break;
    }
    if (has_length && content_length > max_bytes) {
      error = "The update download is too large.";
      break;
    }
    if (content_length_out && has_length) {
      *content_length_out = content_length;
    }
    if (text_out) {
      text_out->clear();
    }
    if (!read_response_bytes(request.get(), max_bytes, text_out, file, hash, bytes_out)) {
      error = dest_path.empty() ? "Could not read the GitHub response." : "Could not download the update.";
      break;
    }
    if (has_length && bytes_out != content_length) {
      error = "The download size did not match GitHub.";
      break;
    }
    ok = true;
    break;
  }

  if (file != INVALID_HANDLE_VALUE) {
    CloseHandle(file);
    if (!ok) {
      DeleteFileW(dest_path.c_str());
    }
  }
  if (!ok && error.empty()) {
    error = "The update request failed.";
  }
  return ok;
}

class Sha256Hasher {
 public:
  Sha256Hasher() = default;
  ~Sha256Hasher() { reset(); }
  Sha256Hasher(const Sha256Hasher&) = delete;
  Sha256Hasher& operator=(const Sha256Hasher&) = delete;

  bool start() {
    reset();
    if (BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
      return false;
    }
    DWORD object_size = 0;
    DWORD written = 0;
    if (BCryptGetProperty(
            alg_, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&object_size), sizeof(object_size), &written, 0) <
        0) {
      return false;
    }
    object_.assign(object_size, 0);
    if (BCryptCreateHash(alg_, &hash_, object_.data(), object_size, nullptr, 0, 0) < 0) {
      hash_ = nullptr;
      return false;
    }
    return true;
  }

  BCRYPT_HASH_HANDLE handle() const { return hash_; }

  bool finish(std::string& hex) {
    hex.clear();
    UCHAR digest[32]{};
    if (!hash_ || BCryptFinishHash(hash_, digest, sizeof(digest), 0) < 0) {
      return false;
    }
    static constexpr char kHex[] = "0123456789abcdef";
    hex.resize(64);
    for (int i = 0; i < 32; ++i) {
      hex[static_cast<std::size_t>(i) * 2] = kHex[digest[i] >> 4];
      hex[static_cast<std::size_t>(i) * 2 + 1] = kHex[digest[i] & 0x0F];
    }
    return true;
  }

 private:
  void reset() {
    if (hash_) {
      BCryptDestroyHash(hash_);
      hash_ = nullptr;
    }
    if (alg_) {
      BCryptCloseAlgorithmProvider(alg_, 0);
      alg_ = nullptr;
    }
    object_.clear();
  }

  BCRYPT_ALG_HANDLE alg_ = nullptr;
  BCRYPT_HASH_HANDLE hash_ = nullptr;
  std::vector<UCHAR> object_;
};

bool read_file_prefix(const std::wstring& path, std::uint64_t offset, void* buffer, DWORD size) {
  const HANDLE file = CreateFileW(
      path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  LARGE_INTEGER move{};
  move.QuadPart = static_cast<LONGLONG>(offset);
  if (!SetFilePointerEx(file, move, nullptr, FILE_BEGIN)) {
    CloseHandle(file);
    return false;
  }
  DWORD got = 0;
  const BOOL ok = ReadFile(file, buffer, size, &got, nullptr);
  CloseHandle(file);
  return ok && got == size;
}

bool verify_pe_header(const std::wstring& path) {
  unsigned char dos[64]{};
  if (!read_file_prefix(path, 0, dos, sizeof(dos))) {
    return false;
  }
  if (dos[0] != 'M' || dos[1] != 'Z') {
    return false;
  }
  std::uint32_t pe_offset = 0;
  std::memcpy(&pe_offset, dos + 0x3C, sizeof(pe_offset));
  if (pe_offset < 64 || pe_offset > 1024 * 1024) {
    return false;
  }
  unsigned char pe[4]{};
  if (!read_file_prefix(path, pe_offset, pe, sizeof(pe))) {
    return false;
  }
  return pe[0] == 'P' && pe[1] == 'E' && pe[2] == 0 && pe[3] == 0;
}

bool file_size_wide(const std::wstring& path, unsigned long long& size) {
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
    return false;
  }
  ULARGE_INTEGER value{};
  value.HighPart = info.nFileSizeHigh;
  value.LowPart = info.nFileSizeLow;
  size = value.QuadPart;
  return true;
}

bool launch_executable(const std::wstring& path, const std::wstring& args) {
  std::wstring command = L"\"";
  command += path;
  command += L"\"";
  if (!args.empty()) {
    command += L" ";
    command += args;
  }
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  std::wstring mutable_command = command;
  const std::wstring dir = parent_dir_wide(path);
  if (!CreateProcessW(
          path.c_str(),
          mutable_command.data(),
          nullptr,
          nullptr,
          FALSE,
          0,
          nullptr,
          dir.empty() ? nullptr : dir.c_str(),
          &startup,
          &process)) {
    return false;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}

bool wait_for_replaceable(const std::wstring& path) {
  for (int i = 0; i < 100; ++i) {
    if (!file_exists_wide(path)) {
      return true;
    }
    const HANDLE file = CreateFileW(
        path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file != INVALID_HANDLE_VALUE) {
      CloseHandle(file);
      return true;
    }
    const DWORD err = GetLastError();
    if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION || err == ERROR_ACCESS_DENIED) {
      Sleep(50);
      continue;
    }
    return true;
  }
  return file_exists_wide(path);
}

bool replace_with_new_file(const std::wstring& target, const std::wstring& downloaded) {
  const std::wstring old_path = target + L".old";
  try_delete_file_wide(old_path);
  if (file_exists_wide(target)) {
    if (!MoveFileExW(target.c_str(), old_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
      if (!DeleteFileW(target.c_str())) {
        return false;
      }
    }
  }
  if (!MoveFileExW(downloaded.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
    if (file_exists_wide(old_path) && !file_exists_wide(target)) {
      MoveFileExW(old_path.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    return false;
  }
  return true;
}

int parse_int_component(std::string_view text, std::size_t& i, int& out) {
  if (i >= text.size() || text[i] < '0' || text[i] > '9') {
    return false;
  }
  int value = 0;
  int digits = 0;
  while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
    if (digits >= 6) {
      return false;
    }
    value = value * 10 + (text[i] - '0');
    ++digits;
    ++i;
  }
  out = value;
  return true;
}

}  // namespace

bool parse_update_version(std::string_view text, UpdateVersion& out) {
  out = {};
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' ||
                           text.front() == '\n')) {
    text.remove_prefix(1);
  }
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
                           text.back() == '\n')) {
    text.remove_suffix(1);
  }
  if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
    text.remove_prefix(1);
  }
  std::size_t i = 0;
  UpdateVersion version;
  if (!parse_int_component(text, i, version.major) || i >= text.size() || text[i] != '.') {
    return false;
  }
  ++i;
  if (!parse_int_component(text, i, version.minor) || i >= text.size() || text[i] != '.') {
    return false;
  }
  ++i;
  if (!parse_int_component(text, i, version.patch) || i != text.size()) {
    return false;
  }
  out = version;
  return true;
}

int compare_update_version(const UpdateVersion& a, const UpdateVersion& b) {
  if (a.major != b.major) {
    return a.major < b.major ? -1 : 1;
  }
  if (a.minor != b.minor) {
    return a.minor < b.minor ? -1 : 1;
  }
  if (a.patch != b.patch) {
    return a.patch < b.patch ? -1 : 1;
  }
  return 0;
}

std::string format_update_version(const UpdateVersion& version) {
  return std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
         std::to_string(version.patch);
}

std::string windows_update_asset_name(const UpdateVersion& version) {
  return "BareNotes-v" + format_update_version(version) + "-windows-x64.exe";
}

bool parse_skip_version_text(std::string_view text, UpdateVersion& out) {
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }
  const auto line_end = text.find_first_of("\r\n");
  if (line_end != std::string_view::npos) {
    text = text.substr(0, line_end);
  }
  return parse_update_version(text, out);
}

bool launch_should_offer_update(
    const UpdateVersion& current,
    const UpdateVersion& latest,
    bool has_skip,
    const UpdateVersion& skipped) {
  if (compare_update_version(latest, current) <= 0) {
    return false;
  }
  if (has_skip && compare_update_version(latest, skipped) <= 0) {
    return false;
  }
  return true;
}

bool read_skipped_update_version(std::string_view session_dir, UpdateVersion& out) {
  out = {};
  if (session_dir.empty()) {
    return false;
  }
  std::string path(session_dir);
  if (!path.empty() && path.back() != '\\' && path.back() != '/') {
    path += '\\';
  }
  path += "update.txt";
  const std::wstring wide = utf8_to_wide_local(path);
  if (wide.empty()) {
    return false;
  }
  const HANDLE file = CreateFileW(
      wide.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  char buffer[128]{};
  DWORD got = 0;
  const BOOL ok = ReadFile(file, buffer, sizeof(buffer) - 1, &got, nullptr);
  CloseHandle(file);
  if (!ok || got == 0) {
    return false;
  }
  return parse_skip_version_text(std::string_view(buffer, got), out);
}

bool write_skipped_update_version(std::string_view session_dir, const UpdateVersion& version) {
  if (session_dir.empty()) {
    return false;
  }
  std::string path(session_dir);
  if (!path.empty() && path.back() != '\\' && path.back() != '/') {
    path += '\\';
  }
  path += "update.txt";
  const std::wstring wide = utf8_to_wide_local(path);
  if (wide.empty()) {
    return false;
  }
  const std::string text = format_update_version(version) + "\n";
  const HANDLE file = CreateFileW(
      wide.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  const BOOL ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
  CloseHandle(file);
  return ok && written == text.size();
}

bool pick_windows_update_asset(std::string_view release_json, UpdateAsset& out, std::string& error) {
  out = {};
  error.clear();
  std::size_t i = 0;
  skip_ws(release_json, i);
  if (i >= release_json.size() || release_json[i] != '{') {
    error = "The GitHub release response was not valid.";
    return false;
  }
  ++i;
  skip_ws(release_json, i);
  std::string tag;
  bool found_assets = false;
  std::size_t assets_at = 0;
  if (i < release_json.size() && release_json[i] != '}') {
    while (i < release_json.size()) {
      std::string key;
      if (!parse_json_string(release_json, i, key)) {
        error = "The GitHub release response was not valid.";
        return false;
      }
      skip_ws(release_json, i);
      if (i >= release_json.size() || release_json[i] != ':') {
        error = "The GitHub release response was not valid.";
        return false;
      }
      ++i;
      skip_ws(release_json, i);
      if (key == "tag_name") {
        if (!parse_json_string(release_json, i, tag)) {
          error = "The GitHub release response was not valid.";
          return false;
        }
      } else if (key == "assets") {
        found_assets = true;
        assets_at = i;
        if (!skip_json_value(release_json, i)) {
          error = "The GitHub release response was not valid.";
          return false;
        }
      } else if (!skip_json_value(release_json, i)) {
        error = "The GitHub release response was not valid.";
        return false;
      }
      skip_ws(release_json, i);
      if (i < release_json.size() && release_json[i] == ',') {
        ++i;
        skip_ws(release_json, i);
        continue;
      }
      if (i < release_json.size() && release_json[i] == '}') {
        break;
      }
      error = "The GitHub release response was not valid.";
      return false;
    }
  }

  if (!parse_update_version(tag, out.version)) {
    error = "The latest release tag is not a BareNotes version.";
    return false;
  }
  out.tag = tag;
  out.name = windows_update_asset_name(out.version);
  if (!found_assets) {
    error = "The latest release has no Windows download.";
    return false;
  }

  i = assets_at;
  skip_ws(release_json, i);
  if (i >= release_json.size() || release_json[i] != '[') {
    error = "The latest release has no Windows download.";
    return false;
  }
  ++i;
  skip_ws(release_json, i);
  bool matched = false;
  if (i < release_json.size() && release_json[i] != ']') {
    while (i < release_json.size()) {
      bool this_match = false;
      if (!parse_asset_object(release_json, i, out, this_match)) {
        error = "The GitHub release asset list was not valid.";
        return false;
      }
      if (this_match) {
        matched = true;
      }
      skip_ws(release_json, i);
      if (i < release_json.size() && release_json[i] == ',') {
        ++i;
        skip_ws(release_json, i);
        continue;
      }
      if (i < release_json.size() && release_json[i] == ']') {
        break;
      }
      error = "The GitHub release asset list was not valid.";
      return false;
    }
  }
  if (!matched || out.download_url.empty()) {
    error = "The latest release has no Windows download.";
    return false;
  }
  return true;
}

bool is_internal_update_argument(std::wstring_view arg) {
  return arg == kUpdateApplyArg || arg == kUpdateTargetArg;
}

bool command_line_requests_update_apply() {
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) {
    return false;
  }
  bool found = false;
  for (int i = 1; i < argc; ++i) {
    if (argv[i] && is_internal_update_argument(argv[i])) {
      found = true;
      break;
    }
  }
  LocalFree(argv);
  return found;
}

int run_update_apply_helper() {
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) {
    return 1;
  }
  std::wstring target;
  for (int i = 1; i < argc; ++i) {
    if (argv[i] && std::wstring_view(argv[i]) == kUpdateTargetArg && i + 1 < argc && argv[i + 1]) {
      target = argv[i + 1];
      break;
    }
  }
  LocalFree(argv);
  if (target.empty()) {
    const std::wstring self = module_path_wide();
    if (wide_ends_with_i(self, L".apply")) {
      target = self.substr(0, self.size() - 6);
    }
  }
  if (target.empty()) {
    return 1;
  }
  const std::wstring downloaded = target + L".new";
  wait_for_replaceable(target);
  if (!file_exists_wide(downloaded) || !verify_pe_header(downloaded)) {
    return 1;
  }
  if (!replace_with_new_file(target, downloaded)) {
    return 1;
  }
  if (!launch_executable(target, L"")) {
    return 1;
  }
  try_delete_file_wide(target + L".old");
  return 0;
}

void cleanup_update_leftovers() {
  const std::wstring self = module_path_wide();
  if (self.empty() || wide_ends_with_i(self, L".apply")) {
    return;
  }
  try_delete_file_wide(self + L".old");
  try_delete_file_wide(self + L".new");
  try_delete_file_wide(self + L".apply");
}

bool executable_directory_writable() {
  const std::wstring self = module_path_wide();
  const std::wstring dir = parent_dir_wide(self);
  if (dir.empty()) {
    return false;
  }
  std::wstring probe = dir;
  if (probe.back() != L'\\' && probe.back() != L'/') {
    probe.push_back(L'\\');
  }
  probe += L".bn-update-write-test";
  const HANDLE file = CreateFileW(
      probe.c_str(),
      GENERIC_WRITE,
      0,
      nullptr,
      CREATE_ALWAYS,
      FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
      nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  CloseHandle(file);
  DeleteFileW(probe.c_str());
  return true;
}

std::string current_executable_path() {
  return wide_to_utf8_local(module_path_wide());
}

std::string update_new_path() {
  const std::string exe = current_executable_path();
  if (exe.empty()) {
    return {};
  }
  return exe + ".new";
}

UpdateCheckResult check_latest_windows_update() {
  UpdateCheckResult result;
  std::string json;
  unsigned long long bytes = 0;
  std::string error;
  if (!https_get(
          kLatestReleaseUrl,
          kApiTimeoutMs,
          kMaxJsonBytes,
          &json,
          L"",
          nullptr,
          nullptr,
          bytes,
          error,
          true)) {
    result.error = error.empty() ? "Could not check for updates." : error;
    return result;
  }
  UpdateAsset asset;
  if (!pick_windows_update_asset(json, asset, error)) {
    result.error = error.empty() ? "Could not read the latest release." : error;
    return result;
  }
  UpdateVersion current;
  if (!parse_update_version(kBareNotesVersion, current)) {
    result.error = "This BareNotes version is invalid.";
    return result;
  }
  result.asset = std::move(asset);
  if (compare_update_version(result.asset.version, current) > 0) {
    result.kind = UpdateCheckKind::Newer;
  } else {
    result.kind = UpdateCheckKind::UpToDate;
  }
  return result;
}

UpdateDownloadResult download_update_asset(const UpdateAsset& asset) {
  UpdateDownloadResult result;
  if (asset.download_url.empty()) {
    result.error = "The update download URL is missing.";
    return result;
  }
  const std::wstring url = utf8_to_wide_text(asset.download_url);
  const std::wstring dest = utf8_to_wide_local(update_new_path());
  if (url.empty() || dest.empty()) {
    result.error = "Could not prepare the update download.";
    return result;
  }

  Sha256Hasher hasher;
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (!asset.sha256_hex.empty()) {
    if (!hasher.start()) {
      result.error = "Could not start update verification.";
      return result;
    }
    hash = hasher.handle();
  }

  unsigned long long bytes = 0;
  unsigned long long content_length = 0;
  std::string error;
  if (!https_get(
          url,
          kDownloadTimeoutMs,
          static_cast<std::size_t>(kMaxDownloadBytes),
          nullptr,
          dest,
          hash,
          &content_length,
          bytes,
          error,
          false)) {
    result.error = error.empty() ? "Could not download the update." : error;
    return result;
  }
  if (asset.has_size && bytes != asset.size) {
    DeleteFileW(dest.c_str());
    result.error = "The downloaded update size did not match the release.";
    return result;
  }
  if (content_length != 0 && bytes != content_length) {
    DeleteFileW(dest.c_str());
    result.error = "The downloaded update size did not match GitHub.";
    return result;
  }
  unsigned long long disk_size = 0;
  if (!file_size_wide(dest, disk_size) || disk_size != bytes) {
    DeleteFileW(dest.c_str());
    result.error = "The downloaded update could not be verified.";
    return result;
  }
  if (!verify_pe_header(dest)) {
    DeleteFileW(dest.c_str());
    result.error = "The downloaded update is not a Windows program.";
    return result;
  }
  if (!asset.sha256_hex.empty()) {
    std::string hex;
    if (!hasher.finish(hex) || !ascii_iequal(hex, asset.sha256_hex)) {
      DeleteFileW(dest.c_str());
      result.error = "The downloaded update failed SHA-256 verification.";
      return result;
    }
  }
  result.ok = true;
  result.path = wide_to_utf8_local(dest);
  return result;
}

UpdateReplaceKind replace_downloaded_update(std::string_view new_exe_path, std::string& error) {
  error.clear();
  const std::wstring downloaded = utf8_to_wide_local(new_exe_path);
  const std::wstring target = module_path_wide();
  if (downloaded.empty() || target.empty() || !file_exists_wide(downloaded)) {
    error = "The downloaded update is missing.";
    return UpdateReplaceKind::Failed;
  }
  if (!verify_pe_header(downloaded)) {
    error = "The downloaded update is not a Windows program.";
    return UpdateReplaceKind::Failed;
  }
  if (!executable_directory_writable()) {
    error = "This folder is not writable, so BareNotes cannot replace itself.";
    return UpdateReplaceKind::Failed;
  }

  const std::wstring old_path = target + L".old";
  try_delete_file_wide(old_path);
  if (MoveFileExW(target.c_str(), old_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    if (!MoveFileExW(
            downloaded.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
      MoveFileExW(old_path.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
      error = "Could not replace BareNotes with the update.";
      return UpdateReplaceKind::Failed;
    }
    return UpdateReplaceKind::ReplacedInPlace;
  }

  const std::wstring helper = target + L".apply";
  try_delete_file_wide(helper);
  if (!CopyFileW(target.c_str(), helper.c_str(), FALSE)) {
    error = "Could not start the update helper.";
    return UpdateReplaceKind::Failed;
  }
  std::wstring args = kUpdateApplyArg;
  args += L" ";
  args += kUpdateTargetArg;
  args += L" \"";
  args += target;
  args += L"\"";
  if (!launch_executable(helper, args)) {
    DeleteFileW(helper.c_str());
    error = "Could not start the update helper.";
    return UpdateReplaceKind::Failed;
  }
  return UpdateReplaceKind::HelperStarted;
}

bool launch_updated_executable(std::string& error) {
  error.clear();
  const std::wstring target = module_path_wide();
  if (target.empty() || !launch_executable(target, L"")) {
    error = "The update was installed, but BareNotes could not restart.";
    return false;
  }
  return true;
}

}  // namespace bn
