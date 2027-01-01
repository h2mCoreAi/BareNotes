#pragma once

#include "platform/platform.hpp"
#include "win/win_image_resize.hpp"
#include "win/win_tabs.hpp"
#include "win/win_update.hpp"

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace bn {

class App;

class WinPlatform final : public Platform {
 public:
  WinPlatform(HINSTANCE instance, int show_command, PWSTR command_line);
  ~WinPlatform() override;

  int run(App& app) override;
  std::vector<std::string> startup_paths() const override;

  std::string executable_dir() const override;
  std::string session_dir() const override;

  bool read_file(std::string_view path, std::vector<std::uint8_t>& out) const override;
  bool write_file(std::string_view path, const std::uint8_t* data, std::size_t size) const override;
  bool replace_file(std::string_view temp_path, std::string_view dest_path) const override;
  bool file_exists(std::string_view path) const override;
  bool create_directories(std::string_view path) const override;
  bool delete_file(std::string_view path) const override;
  bool list_files(std::string_view directory, std::vector<std::string>& names) const override;

  bool show_open_dialog(std::string& path) const override;
  bool show_save_dialog(std::string_view suggested_name, std::string& path) const override;
  SavePrompt show_save_prompt(std::string_view document_title) const override;
  bool show_font_dialog(std::string& family, int& size) const override;
  void show_error(std::string_view message) const override;
  std::string local_datetime_stamp() const override;

  bool ansi_to_utf8(std::string_view ansi, std::string& utf8) const override;
  bool utf8_to_ansi(std::string_view utf8, std::string& ansi, bool& lossy) const override;

  ClipboardPayload read_clipboard() const override;
  bool write_clipboard_text(std::string_view text) const override;
  bool write_clipboard_image(
      std::string_view text,
      const std::vector<std::uint8_t>& png,
      const std::vector<std::string>& file_paths) const override;
  bool read_image_size(std::string_view path, int& width, int& height) const override;

  bool decode_image_scaled(std::string_view path, int pixel_width, ScaledBitmap& out) const override;
  bool encode_png(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& out) const override;
  bool encode_png_from_file(std::string_view path, std::vector<std::uint8_t>& out) const override;

  bool show_page_setup() override;
  bool print_document(App& app) override;

 private:
  static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static INT_PTR CALLBACK goto_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

  LRESULT handle_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void layout();
  void refresh_chrome();
  void flush_session();
  void restore_visible_session();
  void after_edit();
  void after_caret();
  void sync_tabs();
  void update_status();
  void update_menus();
  void update_window_title();
  void paint(HDC hdc, const RECT& client);
  int tab_bar_height() const;
  int status_bar_height() const;
  int dpi() const;
  void ensure_font();
  void destroy_font();
  RECT editor_rect() const;
  int line_height(HDC hdc) const;
  int wrap_width() const;
  int line_number_gutter_width() const;
  int line_number_digit_width() const;
  int text_origin_x() const;
  bool gutter_contains_x(int x) const;
  std::size_t gutter_line_start(int y);
  void invalidate_layout();
  void ensure_layout();
  void refine_visible_metrics();
  void rebuild_layout_ys();
  int layout_logical_line_at(std::size_t pos) const;
  int measure_layout_line(
      HDC hdc,
      std::size_t start,
      std::size_t end,
      bool wrap,
      int wrap_w,
      int tab_px,
      int lh,
      int* width_out);
  void update_scrollbars();
  void scroll_caret_into_view();
  void update_system_caret();
  void create_system_caret();
  void destroy_system_caret();
  void invalidate_editor();
  void schedule_session_flush();
  void apply_saved_window_placement(int x, int y, int width, int height, bool maximized);
  void remember_window_placement();
  std::size_t hit_test(int x, int y);
  bool caret_point(std::size_t pos, int& x, int& y);
  bool image_unit_at(
      std::size_t pos,
      std::size_t& start,
      std::size_t& marker_end,
      std::size_t& select_end);
  int image_display_width(std::size_t start, std::size_t end) const;
  bool image_line_selected(std::size_t start, std::size_t marker_end) const;
  bool image_client_rect(int logical_line, ImageRect& rect);
  bool hit_selected_image_handle(int x, int y, ImageHandle& handle, int& logical_line, ImageRect& rect);
  bool begin_image_resize(int x, int y);
  void update_image_resize(int x, int y);
  void finish_image_resize(bool commit);
  void cancel_image_resize();
  std::size_t snap_image_hit(int doc_x, std::size_t start, std::size_t end) const;
  void select_image_unit(std::size_t start, std::size_t select_end);
  bool image_selection_hides_caret();
  bool image_unit_before(
      std::size_t pos,
      std::size_t& start,
      std::size_t& marker_end,
      std::size_t& select_end);
  void expand_image_selection();
  void include_image_hit(std::size_t pos);
  void apply_find_image_unit(bool keep_marker);
  void move_caret_key(WPARAM key, bool shift, bool ctrl);
  void handle_char(wchar_t ch);
  void show_find_dialog(bool replace);
  void handle_find_message(const FINDREPLACEW* find);
  void find_next_ui();
  bool show_goto_dialog();
  void apply_zoom_delta(int delta);
  bool editor_focused() const;
  int logical_line_height(int logical_line, int text_lh);
  bool logical_line_is_image(int logical_line);
  bool range_is_image(std::size_t start, std::size_t end, std::string* filename) const;
  int range_line_height(std::size_t start, std::size_t end, int text_lh);
  int logical_line_at(std::size_t pos);
  void logical_line_bounds(int logical_line, std::size_t& start, std::size_t& end);
  void drop_image_cache();
  void prune_image_cache(const std::vector<std::string>& keep_paths);
  const ScaledBitmap* cached_scaled_image(std::string_view path, int pixel_width);
  void handle_drop_files(HDROP drop);
  void update_recent_menu();
  void collect_startup_paths(PWSTR command_line);
  void start_update_check(bool from_help);
  void handle_update_check_result(UpdateCheckResult* result, bool from_help);
  void handle_update_download_result(UpdateDownloadResult* result);
  void offer_available_update(const UpdateAsset& asset, bool from_help);
  void start_update_download(const UpdateAsset& asset);
  bool finish_update_restart();
  bool read_launch_skip_version(UpdateVersion& out) const;
  HDC create_printer_dc();
  void release_page_setup();

  struct ImageCacheEntry {
    std::string path;
    int pixel_width = 0;
    ScaledBitmap bitmap;
  };

  HINSTANCE instance_;
  int show_command_;
  App* app_ = nullptr;
  mutable HWND hwnd_ = nullptr;
  HWND tab_ = nullptr;
  HWND status_ = nullptr;
  TabChrome tab_chrome_;
  HFONT font_ = nullptr;
  HACCEL accel_ = nullptr;
  bool show_status_ = true;
  bool dragging_ = false;
  bool dragging_image_ = false;
  std::size_t drag_image_start_ = 0;
  std::size_t drag_image_marker_end_ = 0;
  std::size_t drag_image_select_end_ = 0;
  bool resizing_image_ = false;
  int resize_line_ = 0;
  int resize_start_width_ = 0;
  int resize_preview_width_ = 0;
  int resize_natural_w_ = 0;
  int resize_natural_h_ = 0;
  ImageHandle resize_handle_ = ImageHandle::None;
  ImageRect resize_start_rect_{};
  bool caret_created_ = false;
  int scroll_x_ = 0;
  int scroll_y_ = 0;
  int preferred_x_ = -1;
  wchar_t pending_high_surrogate_ = 0;
  UINT find_msg_ = 0;
  HWND find_dlg_ = nullptr;
  HWND replace_dlg_ = nullptr;
  FINDREPLACEW find_state_{};
  FINDREPLACEW replace_state_{};
  wchar_t find_what_[256]{};
  wchar_t replace_with_[256]{};
  std::string last_find_;
  bool last_match_case_ = false;
  bool last_search_down_ = true;
  int image_cache_tab_ = -1;
  std::vector<ImageCacheEntry> image_cache_;
  bool com_initialized_ = false;
  std::vector<std::string> startup_paths_;
  HGLOBAL page_dev_mode_ = nullptr;
  HGLOBAL page_dev_names_ = nullptr;
  RECT page_margins_{};
  bool page_setup_ready_ = false;
  mutable std::string session_dir_cache_;
  mutable bool session_dir_ready_ = false;
  std::vector<std::size_t> line_starts_;
  std::vector<int> line_heights_;
  std::vector<int> line_ys_;
  std::vector<char> line_metrics_ok_;
  int layout_tab_ = -1;
  std::size_t layout_text_size_ = 0;
  int layout_wrap_width_ = 0;
  int layout_line_height_ = 0;
  bool layout_wrap_ = false;
  bool layout_line_numbers_ = false;
  mutable int line_number_digit_px_ = 0;
  bool layout_valid_ = false;
  bool layout_reuse_heights_ = false;
  int content_h_ = 0;
  int content_w_ = 0;
  int max_line_width_ = 0;
  bool session_flush_pending_ = false;
  bool in_size_move_ = false;
  bool window_shown_ = false;
  bool last_non_minimized_maximized_ = false;
  bool update_check_running_ = false;
  bool update_download_running_ = false;
  bool update_check_from_help_ = false;
  UpdateAsset pending_update_{};
};

}  // namespace bn
