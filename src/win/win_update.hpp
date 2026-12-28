#pragma once

#include <string>
#include <string_view>

namespace bn {

inline constexpr std::string_view kBareNotesVersion = "1.0.4";
inline constexpr wchar_t kUpdateApplyArg[] = L"--bn-apply-update";
inline constexpr wchar_t kUpdateTargetArg[] = L"--bn-update-target";

struct UpdateVersion {
  int major = 0;
  int minor = 0;
  int patch = 0;
};

struct UpdateAsset {
  UpdateVersion version;
  std::string tag;
  std::string name;
  std::string download_url;
  unsigned long long size = 0;
  bool has_size = false;
  std::string sha256_hex;
};

enum class UpdateCheckKind {
  Failed,
  UpToDate,
  Newer
};

struct UpdateCheckResult {
  UpdateCheckKind kind = UpdateCheckKind::Failed;
  UpdateAsset asset;
  std::string error;
};

struct UpdateDownloadResult {
  bool ok = false;
  std::string path;
  std::string error;
};

bool parse_update_version(std::string_view text, UpdateVersion& out);
int compare_update_version(const UpdateVersion& a, const UpdateVersion& b);
std::string format_update_version(const UpdateVersion& version);
std::string windows_update_asset_name(const UpdateVersion& version);

bool parse_skip_version_text(std::string_view text, UpdateVersion& out);
bool launch_should_offer_update(
    const UpdateVersion& current,
    const UpdateVersion& latest,
    bool has_skip,
    const UpdateVersion& skipped);
bool read_skipped_update_version(std::string_view session_dir, UpdateVersion& out);
bool write_skipped_update_version(std::string_view session_dir, const UpdateVersion& version);

bool pick_windows_update_asset(std::string_view release_json, UpdateAsset& out, std::string& error);

bool is_internal_update_argument(std::wstring_view arg);
bool command_line_requests_update_apply();
int run_update_apply_helper();

void cleanup_update_leftovers();
bool executable_directory_writable();
std::string current_executable_path();
std::string update_new_path();

UpdateCheckResult check_latest_windows_update();
UpdateDownloadResult download_update_asset(const UpdateAsset& asset);

enum class UpdateReplaceKind {
  Failed,
  ReplacedInPlace,
  HelperStarted
};

UpdateReplaceKind replace_downloaded_update(std::string_view new_exe_path, std::string& error);
bool launch_updated_executable(std::string& error);

}  // namespace bn
