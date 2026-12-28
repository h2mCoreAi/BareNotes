#pragma once

#include "core/encoding.hpp"
#include "core/gap_buffer.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bn {

class App;
class Platform;

class Document {
 public:
  const GapBuffer& text() const { return text_; }
  GapBuffer& text() { return text_; }

  const std::string& path() const { return path_; }
  const std::string& sidecar_dir() const { return sidecar_dir_; }
  void set_sidecar_dir(std::string sidecar_dir) { sidecar_dir_ = std::move(sidecar_dir); }
  Encoding encoding() const { return encoding_; }
  LineEnding line_ending() const { return line_ending_; }
  bool dirty() const { return dirty_; }

  void set_path(std::string path) { path_ = std::move(path); }
  void set_encoding(Encoding encoding);
  void set_line_ending(LineEnding line_ending);
  void set_dirty(bool dirty) { dirty_ = dirty; }
  void mark_saved();

  std::size_t caret() const { return caret_; }
  std::size_t anchor() const { return anchor_; }
  bool has_selection() const { return caret_ != anchor_; }
  std::size_t selection_begin() const;
  std::size_t selection_end() const;
  void set_caret(std::size_t pos, bool extend_selection);
  void select_all();

  void insert_utf8(std::string_view utf8);
  void backspace();
  void delete_forward();
  void erase_range(std::size_t begin, std::size_t end);
  std::string selected_text() const;

  bool undo();
  bool redo();
  bool can_undo() const;
  bool can_redo() const;

  int line() const;
  int column() const;

  void reset_untitled();
  bool load_from_bytes(const std::vector<std::uint8_t>& bytes, Platform& platform);
  void restore_utf8(
      std::string_view utf8,
      Encoding encoding,
      LineEnding line_ending,
      bool dirty,
      std::size_t caret,
      std::size_t anchor);
  bool encode_for_save(Platform& platform, std::vector<std::uint8_t>& out, bool& lossy) const;
  void apply_log_if_needed(Platform& platform);

 private:
  enum class EditKind : std::uint8_t { Insert, Erase, Replace };
  enum class Coalesce : std::uint8_t { None, Insert, Backspace, Delete };

  struct EditRecord {
    EditKind kind = EditKind::Insert;
    std::size_t pos = 0;
    std::string inserted;
    std::string erased;
    std::size_t caret_before = 0;
    std::size_t anchor_before = 0;
    std::size_t caret_after = 0;
    std::size_t anchor_after = 0;
    std::vector<std::string> image_names;
  };

  void clamp_caret();
  void clear_history();
  void apply_record(const EditRecord& record, bool invert);
  void discard_redo_for_edit();
  void refresh_dirty();
  void note_text_changed(std::size_t edit_pos);
  void ensure_caret_metrics() const;

  GapBuffer text_;
  std::string path_;
  std::string sidecar_dir_;
  Encoding encoding_ = Encoding::Utf8;
  LineEnding line_ending_ = LineEnding::Crlf;
  bool dirty_ = false;
  std::size_t caret_ = 0;
  std::size_t anchor_ = 0;
  mutable bool caret_metrics_valid_ = false;
  mutable bool caret_line_hint_ = false;
  mutable std::size_t metrics_caret_ = 0;
  mutable std::size_t metrics_line_start_ = 0;
  mutable int metrics_line_ = 1;
  mutable int metrics_column_ = 1;
  std::vector<EditRecord> undo_;
  std::vector<EditRecord> redo_;
  Coalesce coalesce_ = Coalesce::None;
  bool save_point_valid_ = true;
  std::size_t save_undo_depth_ = 0;
  Encoding save_encoding_ = Encoding::Utf8;
  LineEnding save_line_ending_ = LineEnding::Crlf;

  friend class App;
};

}  // namespace bn
