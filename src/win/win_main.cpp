#include "core/app.hpp"
#include "win/win_app.hpp"
#include "win/win_update.hpp"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR command_line, int show_command) {
  if (bn::command_line_requests_update_apply()) {
    return bn::run_update_apply_helper();
  }
  bn::WinPlatform platform(instance, show_command, command_line);
  return bn::run_app(platform);
}
