#pragma once

#include "core/document.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bn {

class Platform;

class App {
 public:
  explicit App(Platform& platform);

  Platform& platform() { return platform_; }

  int tab_count() const;
  int active_tab() const;
  Document& document(int index);
  const Document& document(int index) const;
  Document& active_document();
  const Document& active_document() const;

  std::string tab_title(int index) const;
  std::string window_title() const;

  void new_tab();
  bool open_path(std::string_view path);
  void open_startup_paths(const std::vector<std::string>& paths);
  void drop_paths(const std::vector<std::string>& paths);
  const std::vector<std::string>& recent_files() const { return recent_files_; }
  bool open_recent(int index);
  bool save_session();
  bool restore_session();
  bool restore_after_show();
  bool flush_session();
  bool open_dialog();
  bool save_active();
  bool save_active_as_dialog();
  bool save_active_as(std::string_view path);
  bool request_close_tab(int index);
  bool request_exit();
  bool confirm_dirty_tabs_for_update(std::vector<int>& discarded);
  void revert_discarded_tabs(const std::vector<int>& discarded);
  void close_tab(int index);
  void select_tab(int index);

  void insert_text(std::string_view utf8);
  void insert_newline();
  void backspace();
  void delete_forward();
  void set_caret(std::size_t pos, bool extend_selection);
  void select_all();
  void cut();
  void copy();
  void paste();
  bool insert_image_bytes(std::string_view filename_hint, const std::vector<std::uint8_t>& bytes);
  bool insert_image_file(std::string_view source_path);
  bool is_image_line(int tab_index, int line) const;
  std::string image_line_path(int tab_index, int line) const;
  int image_line_display_width(int tab_index, int line) const;
  bool set_image_display_width(int line, int width);
  void undo();
  void redo();

  bool find_next(std::string_view needle, bool match_case, bool search_down);
  bool replace_next(std::string_view needle, std::string_view replacement, bool match_case);
  int replace_all(std::string_view needle, std::string_view replacement, bool match_case);
  bool go_to_line(int line);

  bool wrap() const { return wrap_; }
  void set_wrap(bool wrap);
  bool line_numbers() const { return line_numbers_; }
  void set_line_numbers(bool on);
  const std::string& font_family() const { return font_family_; }
  int font_size() const { return font_size_; }
  void set_font(std::string family, int size);
  int zoom() const { return zoom_; }
  void set_zoom(int percent);

  bool window_placement_valid() const { return window_placement_valid_; }
  int window_x() const { return window_x_; }
  int window_y() const { return window_y_; }
  int window_width() const { return window_width_; }
  int window_height() const { return window_height_; }
  bool window_maximized() const { return window_maximized_; }
  void set_window_placement(int x, int y, int width, int height, bool maximized);

  void set_encoding(Encoding encoding);
  void set_line_ending(LineEnding line_ending);
  void insert_time_date();

  int caret_line() const;
  int caret_column() const;
  std::string status_text() const;

 private:
  bool write_document(Document& document, std::string_view path);
  bool confirm_save_tab(int index);
  void revert_tab(int index);
  void persist_session();
  void assign_session_sidecar(Document& document);
  void load_settings();
  bool save_settings();
  std::string state_file_path(std::string_view name) const;
  bool write_state_file(std::string_view path, const std::vector<std::uint8_t>& bytes);
  bool read_state_file(std::string_view path, std::vector<std::uint8_t>& bytes) const;
  bool load_saved_tab(Document& document, std::string_view path);
  int find_open_path(std::string_view path) const;
  bool path_looks_like_image(std::string_view path) const;
  bool ensure_document_sidecar(Document& document);
  bool migrate_sidecar(
      const Document& document,
      std::string_view source_dir,
      std::string_view note_path);
  void cleanup_sidecar_after_save(
      const Document& document,
      std::string_view source_dir,
      std::string_view dest_dir);
  std::string allocate_image_name(const Document& document, std::string_view extension) const;
  bool store_image_bytes(Document& document, std::string_view filename, const std::uint8_t* data, std::size_t size);
  bool insert_image_marker(Document& document, std::string_view filename);
  bool png_bytes_for_image(std::string_view path, std::vector<std::uint8_t>& png) const;
  bool image_unit_for_line(
      int line,
      std::size_t& start,
      std::size_t& marker_end,
      std::size_t& unit_end) const;
  void expand_image_selection();
  bool snap_insert_caret_for_image();
  bool erase_image_unit_for_backspace();
  bool erase_image_unit_for_delete();

  Platform& platform_;
  std::vector<Document> tabs_;
  int active_ = 0;
  bool wrap_ = false;
  bool line_numbers_ = false;
  std::string font_family_ = "Consolas";
  int font_size_ = 11;
  int zoom_ = 100;
  bool window_placement_valid_ = false;
  int window_x_ = 0;
  int window_y_ = 0;
  int window_width_ = 0;
  int window_height_ = 0;
  bool window_maximized_ = false;
  int next_unsaved_id_ = 1;
  std::vector<std::string> recent_files_;
  void remember_recent(std::string_view path);
  bool settings_loaded_ = false;
  bool session_dirty_ = false;
  bool settings_dirty_ = false;
  bool startup_restored_ = false;
};

int run_app(Platform& platform);

}  // namespace bn
