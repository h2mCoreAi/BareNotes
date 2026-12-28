#include "win/win_update.hpp"

#include <iostream>
#include <string>

namespace {

int g_fails = 0;

void expect(bool cond, const char* message) {
  if (!cond) {
    std::cerr << message << '\n';
    ++g_fails;
  }
}

}  // namespace

int main() {
  bn::UpdateVersion version;
  expect(bn::parse_update_version("1.0.2", version), "parse 1.0.2");
  expect(version.major == 1 && version.minor == 0 && version.patch == 2, "values 1.0.2");
  expect(bn::parse_update_version("v1.0.1", version), "parse v1.0.1");
  expect(version.major == 1 && version.minor == 0 && version.patch == 1, "values v1.0.1");
  expect(bn::parse_update_version("  V2.10.0  ", version), "parse spaced V2.10.0");
  expect(version.major == 2 && version.minor == 10 && version.patch == 0, "values 2.10.0");
  expect(!bn::parse_update_version("", version), "reject empty");
  expect(!bn::parse_update_version("1.0", version), "reject two parts");
  expect(!bn::parse_update_version("1.0.2.0", version), "reject four parts");
  expect(!bn::parse_update_version("v1.0.x", version), "reject junk");
  expect(!bn::parse_update_version("1.0.2-beta", version), "reject suffix");

  bn::UpdateVersion a;
  bn::UpdateVersion b;
  bn::parse_update_version("1.0.2", a);
  bn::parse_update_version("1.0.1", b);
  expect(bn::compare_update_version(a, b) > 0, "1.0.2 > 1.0.1");
  expect(bn::compare_update_version(b, a) < 0, "1.0.1 < 1.0.2");
  expect(bn::compare_update_version(a, a) == 0, "1.0.2 == 1.0.2");
  bn::parse_update_version("1.1.0", a);
  bn::parse_update_version("1.0.9", b);
  expect(bn::compare_update_version(a, b) > 0, "1.1.0 > 1.0.9");
  bn::parse_update_version("2.0.0", a);
  bn::parse_update_version("1.9.9", b);
  expect(bn::compare_update_version(a, b) > 0, "2.0.0 > 1.9.9");
  expect(bn::format_update_version(b) == "1.9.9", "format 1.9.9");
  bn::parse_update_version("1.0.3", a);
  expect(
      bn::windows_update_asset_name(a) == "BareNotes-v1.0.3-windows-x64.exe",
      "asset name 1.0.3");

  expect(bn::parse_skip_version_text("1.0.3\n", version), "skip parse 1.0.3");
  expect(version.major == 1 && version.minor == 0 && version.patch == 3, "skip values");
  expect(bn::parse_skip_version_text("v1.0.4\r\nignored", version), "skip parse first line");
  expect(version.patch == 4, "skip first line value");
  expect(bn::parse_skip_version_text("\xEF\xBB\xBF" "1.2.3", version), "skip parse bom");
  expect(version.minor == 2 && version.patch == 3, "skip bom values");
  expect(!bn::parse_skip_version_text("nope", version), "skip reject junk");
  expect(!bn::parse_skip_version_text("", version), "skip reject empty");

  bn::UpdateVersion current;
  bn::UpdateVersion latest;
  bn::UpdateVersion skipped;
  bn::parse_update_version("1.0.2", current);
  bn::parse_update_version("1.0.2", latest);
  expect(!bn::launch_should_offer_update(current, latest, false, skipped), "same version quiet");
  bn::parse_update_version("1.0.3", latest);
  expect(bn::launch_should_offer_update(current, latest, false, skipped), "newer offers");
  bn::parse_update_version("1.0.3", skipped);
  expect(!bn::launch_should_offer_update(current, latest, true, skipped), "declined stays quiet");
  bn::parse_update_version("1.0.4", latest);
  expect(bn::launch_should_offer_update(current, latest, true, skipped), "still-newer offers");
  bn::parse_update_version("1.0.1", latest);
  expect(!bn::launch_should_offer_update(current, latest, false, skipped), "older quiet");

  const std::string newer_json =
      "{"
      "\"tag_name\":\"v1.0.3\","
      "\"assets\":["
      "{\"name\":\"notes.txt\",\"browser_download_url\":\"https://github.com/x\",\"size\":1},"
      "{"
      "\"name\":\"BareNotes-v1.0.3-windows-x64.exe\","
      "\"uploader\":{\"url\":\"https://api.github.com/users/h2mCoreAi\"},"
      "\"size\":433664,"
      "\"digest\":\"sha256:3663ec9d54d896d590bedc7fe86eb824bd59ffe574bf2c37f0904358198da5eb\","
      "\"browser_download_url\":\"https://github.com/h2mCoreAi/BareNotes/releases/download/v1.0.3/"
      "BareNotes-v1.0.3-windows-x64.exe\""
      "}"
      "]"
      "}";
  bn::UpdateAsset asset;
  std::string error;
  expect(bn::pick_windows_update_asset(newer_json, asset, error), "pick newer asset");
  expect(asset.version.major == 1 && asset.version.minor == 0 && asset.version.patch == 3, "picked version");
  expect(asset.name == "BareNotes-v1.0.3-windows-x64.exe", "picked name");
  expect(asset.has_size && asset.size == 433664, "picked size");
  expect(
      asset.sha256_hex == "3663ec9d54d896d590bedc7fe86eb824bd59ffe574bf2c37f0904358198da5eb",
      "picked digest");
  expect(
      asset.download_url ==
          "https://github.com/h2mCoreAi/BareNotes/releases/download/v1.0.3/"
          "BareNotes-v1.0.3-windows-x64.exe",
      "picked url");

  const std::string current_release =
      "{"
      "\"tag_name\":\"v1.0.1\","
      "\"assets\":[{"
      "\"name\":\"BareNotes-v1.0.1-windows-x64.exe\","
      "\"size\":433664,"
      "\"digest\":\"sha256:3663ec9d54d896d590bedc7fe86eb824bd59ffe574bf2c37f0904358198da5eb\","
      "\"browser_download_url\":\"https://github.com/h2mCoreAi/BareNotes/releases/download/v1.0.1/"
      "BareNotes-v1.0.1-windows-x64.exe\""
      "}]"
      "}";
  expect(bn::pick_windows_update_asset(current_release, asset, error), "pick published asset");
  expect(asset.version.patch == 1, "published patch");

  const std::string missing_asset =
      "{"
      "\"tag_name\":\"v1.0.3\","
      "\"assets\":[{\"name\":\"BareNotes-v1.0.3-linux-x64\",\"browser_download_url\":\"https://github.com/"
      "x\",\"size\":1}]"
      "}";
  expect(!bn::pick_windows_update_asset(missing_asset, asset, error), "reject missing windows asset");

  const std::string no_digest =
      "{"
      "\"tag_name\":\"v1.0.3\","
      "\"assets\":[{"
      "\"name\":\"BareNotes-v1.0.3-windows-x64.exe\","
      "\"size\":10,"
      "\"digest\":null,"
      "\"browser_download_url\":\"https://github.com/h2mCoreAi/BareNotes/releases/download/v1.0.3/"
      "BareNotes-v1.0.3-windows-x64.exe\""
      "}]"
      "}";
  expect(bn::pick_windows_update_asset(no_digest, asset, error), "pick asset without digest");
  expect(asset.sha256_hex.empty(), "empty digest");
  expect(asset.has_size && asset.size == 10, "size without digest");

  expect(!bn::pick_windows_update_asset("{", asset, error), "reject truncated json");
  expect(!bn::pick_windows_update_asset("{\"tag_name\":\"nightly\",\"assets\":[]}", asset, error),
         "reject bad tag");

  expect(bn::is_internal_update_argument(bn::kUpdateApplyArg), "apply arg internal");
  expect(bn::is_internal_update_argument(bn::kUpdateTargetArg), "target arg internal");
  expect(!bn::is_internal_update_argument(L"notes.txt"), "file arg not internal");
  expect(!bn::is_internal_update_argument(L"--open"), "unknown flag not internal");

  if (g_fails != 0) {
    std::cerr << g_fails << " update tests failed\n";
    return 1;
  }
  std::cout << "BareNotesUpdateTest passed\n";
  return 0;
}
