#include "core/app.hpp"
#include "win/win_app.hpp"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
  bn::WinPlatform platform(instance, show_command);
  return bn::run_app(platform);
}
