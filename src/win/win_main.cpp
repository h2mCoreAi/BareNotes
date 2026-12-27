#include "core/app.hpp"
#include "win/win_app.hpp"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR command_line, int show_command) {
  bn::WinPlatform platform(instance, show_command, command_line);
  return bn::run_app(platform);
}
