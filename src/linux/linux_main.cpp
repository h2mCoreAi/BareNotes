#include "core/app.hpp"
#include "linux/linux_app.hpp"

#include <string>
#include <vector>

int main(int argc, char** argv) {
  std::vector<std::string> startup_paths;
  for (int i = 1; i < argc; ++i) {
    if (argv[i] != nullptr && argv[i][0] != '\0') {
      startup_paths.emplace_back(argv[i]);
    }
  }
  bn::LinuxPlatform platform(std::move(startup_paths));
  return bn::run_app(platform);
}
