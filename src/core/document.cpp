#include "core/document.hpp"

#include "core/encoding.hpp"
#include "platform/platform.hpp"

#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bn {
namespace {

bool is_cont(char c) {
  return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

std::size_t snap_boundary(const GapBuffer& text, std::size_t pos) {
  if (pos > text.size()) {
    pos = text.size();
  }
  while (pos > 0 && pos < text.size() && is_cont(text.at(pos))) {
    --pos;
  }
  return pos;
}

std::size_t prev_cp(const GapBuffer& text, std::size_t pos) {
  pos = snap_boundary(text, pos);
  if (pos == 0) {
    return 0;
  }
  --pos;
  while (pos > 0 && is_cont(text.at(pos))) {
    --pos;
  }
  return pos;
}

std::size_t next_cp(const GapBuffer& text, std::size_t pos) {
  pos = snap_boundary(text, pos);
  if (pos >= text.size()) {
    return text.size();
  }
  ++pos;
  while (pos < text.size() && is_cont(text.at(pos))) {
    ++pos;
  }
  return pos;
}

std::string copy_range(const GapBuffer& text, std::size_t pos, std::size_t len) {
  if (pos >= text.size() || len == 0) {
    return {};
  }
  if (len > text.size() - pos) {
    len = text.size() - pos;
  }
  std::string out(len, '\0');
  for (std::size_t i = 0; i < len; ++i) {
    out[i] = text.at(pos + i);
  }
  return out;
}

std::string normalize_lf(std::string_view utf8) {
  std::string out;
  out.reserve(utf8.size());
  for (std::size_t i = 0; i < utf8.size(); ++i) {
    if (utf8[i] == '\r') {
      out.push_back('\n');
      if (i + 1 < utf8.size() && utf8[i + 1] == '\n') {
        ++i;
      }
    } else {
      out.push_back(utf8[i]);
    }
  }
  return out;
}

bool valid_image_filename(std::string_view filename) {
  if (filename.empty() || filename == "." || filename == "..") {
    return false;
  }
  if (filename.find("..") != std::string_view::npos) {
    return false;
  }
  for (char c : filename) {
    if (c == '/' || c == '\\') {
      return false;
    }
  }
  return true;
}

void collect_marker_names(std::string_view text, std::vector<std::string>& names) {
  constexpr std::string_view kPrefix = "[[image:";
  constexpr std::string_view kSuffix = "]]";
  std::size_t start = 0;
  while (start <= text.size()) {
    std::size_t end = start;
    while (end < text.size() && text[end] != '\n') {
      ++end;
    }
    const std::string_view line = text.substr(start, end - start);
    if (line.size() > kPrefix.size() + kSuffix.size() && line.substr(0, kPrefix.size()) == kPrefix &&
        line.substr(line.size() - kSuffix.size()) == kSuffix) {
      const std::string_view filename =
          line.substr(kPrefix.size(), line.size() - kPrefix.size() - kSuffix.size());
      if (valid_image_filename(filename)) {
        bool seen = false;
        for (const std::string& existing : names) {
          if (existing == filename) {
            seen = true;
            break;
          }
        }
        if (!seen) {
          names.emplace_back(filename);
        }
      }
    }
    if (end >= text.size()) {
      break;
    }
    start = end + 1;
  }
}

void fill_image_names(
    std::string_view inserted,
    std::string_view erased,
    std::vector<std::string>& names) {
  names.clear();
  collect_marker_names(inserted, names);
  collect_marker_names(erased, names);
}

template <typename Fn>
void for_each_span(const GapBuffer& text, std::size_t from, std::size_t to, Fn fn) {
  if (from >= to || from >= text.size()) {
    return;
  }
  if (to > text.size()) {
    to = text.size();
  }
  const std::string_view first = text.first();
  const std::string_view second = text.second();
  if (from < first.size()) {
    const std::size_t end = to < first.size() ? to : first.size();
    fn(first.substr(from, end - from));
  }
  if (to > first.size()) {
    const std::size_t suffix_from = from > first.size() ? from - first.size() : 0;
    const std::size_t suffix_to = to - first.size();
    if (suffix_from < second.size() && suffix_to > suffix_from) {
      const std::size_t end = suffix_to < second.size() ? suffix_to : second.size();
      fn(second.substr(suffix_from, end - suffix_from));
    }
  }
}

int count_newlines_in(std::string_view span) {
  int count = 0;
  const char* p = span.data();
  const char* const end = p + span.size();
  while (p < end) {
    const void* found = std::memchr(p, '\n', static_cast<std::size_t>(end - p));
    if (found == nullptr) {
      break;
    }
    ++count;
    p = static_cast<const char*>(found) + 1;
  }
  return count;
}

int count_newlines(const GapBuffer& text, std::size_t from, std::size_t to) {
  int count = 0;
  for_each_span(text, from, to, [&](std::string_view span) { count += count_newlines_in(span); });
  return count;
}

std::size_t last_newline_before(std::string_view span, std::size_t local_end) {
  std::size_t last = static_cast<std::size_t>(-1);
  std::size_t from = 0;
  while (from < local_end) {
    const void* found = std::memchr(span.data() + from, '\n', local_end - from);
    if (found == nullptr) {
      break;
    }
    last = static_cast<std::size_t>(static_cast<const char*>(found) - span.data());
    from = last + 1;
  }
  return last;
}

std::size_t line_start_at(const GapBuffer& text, std::size_t caret) {
  if (caret > text.size()) {
    caret = text.size();
  }
  const std::string_view first = text.first();
  const std::string_view second = text.second();
  if (caret <= first.size()) {
    const std::size_t last = last_newline_before(first, caret);
    return last == static_cast<std::size_t>(-1) ? 0 : last + 1;
  }
  const std::size_t local = caret - first.size();
  const std::size_t last_second = last_newline_before(second, local);
  if (last_second != static_cast<std::size_t>(-1)) {
    return first.size() + last_second + 1;
  }
  const std::size_t last_first = last_newline_before(first, first.size());
  return last_first == static_cast<std::size_t>(-1) ? 0 : last_first + 1;
}

bool is_line_start(const GapBuffer& text, std::size_t pos) {
  return pos == 0 || (pos <= text.size() && pos > 0 && text.at(pos - 1) == '\n');
}

int count_columns(const GapBuffer& text, std::size_t start, std::size_t caret) {
  int column = 1;
  std::size_t i = start;
  while (i < caret) {
    i = next_cp(text, i);
    ++column;
  }
  return column;
}

bool first_line_is_log(const GapBuffer& text) {
  if (text.size() < 4) {
    return false;
  }
  if (text.at(0) != '.' || text.at(1) != 'L' || text.at(2) != 'O' || text.at(3) != 'G') {
    return false;
  }
  return text.size() == 4 || text.at(4) == '\n';
}

}  // namespace

void Document::apply_record(const EditRecord& record, bool invert) {
  if (!invert) {
    if (!record.erased.empty()) {
      text_.erase(record.pos, record.erased.size());
    }
    if (!record.inserted.empty()) {
      text_.insert(record.pos, record.inserted);
    }
    return;
  }
  if (!record.inserted.empty()) {
    text_.erase(record.pos, record.inserted.size());
  }
  if (!record.erased.empty()) {
    text_.insert(record.pos, record.erased);
  }
}

std::size_t Document::selection_begin() const {
  return caret_ < anchor_ ? caret_ : anchor_;
}

std::size_t Document::selection_end() const {
  return caret_ > anchor_ ? caret_ : anchor_;
}

void Document::clamp_caret() {
  caret_ = snap_boundary(text_, caret_);
  anchor_ = snap_boundary(text_, anchor_);
}

void Document::clear_history() {
  undo_.clear();
  redo_.clear();
  coalesce_ = Coalesce::None;
}

void Document::discard_redo_for_edit() {
  if (!redo_.empty() && save_point_valid_ && undo_.size() < save_undo_depth_) {
    save_point_valid_ = false;
  }
  redo_.clear();
}

void Document::refresh_dirty() {
  dirty_ = !save_point_valid_ || undo_.size() != save_undo_depth_ || encoding_ != save_encoding_ ||
           line_ending_ != save_line_ending_;
}

void Document::set_encoding(Encoding encoding) {
  encoding_ = encoding;
  refresh_dirty();
}

void Document::set_line_ending(LineEnding line_ending) {
  line_ending_ = line_ending;
  refresh_dirty();
}

void Document::note_text_changed(std::size_t edit_pos) {
  caret_metrics_valid_ = false;
  if (!caret_line_hint_ || edit_pos < metrics_line_start_) {
    caret_line_hint_ = false;
  }
}

void Document::ensure_caret_metrics() const {
  const std::size_t caret = snap_boundary(text_, caret_);
  if (caret_metrics_valid_ && metrics_caret_ == caret) {
    return;
  }

  const std::size_t start = line_start_at(text_, caret);
  if (caret_line_hint_ && is_line_start(text_, metrics_line_start_)) {
    if (start >= metrics_line_start_) {
      metrics_line_ += count_newlines(text_, metrics_line_start_, start);
    } else {
      metrics_line_ -= count_newlines(text_, start, metrics_line_start_);
    }
    if (metrics_line_ < 1) {
      metrics_line_ = 1;
    }
  } else {
    metrics_line_ = 1 + count_newlines(text_, 0, start);
  }

  metrics_line_start_ = start;
  metrics_column_ = count_columns(text_, start, caret);
  metrics_caret_ = caret;
  caret_metrics_valid_ = true;
  caret_line_hint_ = true;
}

void Document::set_caret(std::size_t pos, bool extend_selection) {
  caret_ = snap_boundary(text_, pos);
  if (!extend_selection) {
    anchor_ = caret_;
  } else {
    anchor_ = snap_boundary(text_, anchor_);
  }
  coalesce_ = Coalesce::None;
  caret_metrics_valid_ = false;
}

void Document::select_all() {
  anchor_ = 0;
  caret_ = text_.size();
  coalesce_ = Coalesce::None;
  caret_metrics_valid_ = false;
}

void Document::insert_utf8(std::string_view utf8) {
  clamp_caret();
  std::string inserted = normalize_lf(utf8);
  const std::size_t caret_before = caret_;
  const std::size_t anchor_before = anchor_;

  if (has_selection()) {
    const std::size_t begin = selection_begin();
    const std::size_t end = selection_end();
    EditRecord record;
    record.kind = EditKind::Replace;
    record.pos = begin;
    record.erased = copy_range(text_, begin, end - begin);
    record.inserted = inserted;
    record.caret_before = caret_before;
    record.anchor_before = anchor_before;
    text_.erase(begin, end - begin);
    if (!inserted.empty()) {
      text_.insert(begin, inserted);
    }
    caret_ = begin + inserted.size();
    anchor_ = caret_;
    record.caret_after = caret_;
    record.anchor_after = anchor_;
    fill_image_names(record.inserted, record.erased, record.image_names);
    discard_redo_for_edit();
    undo_.push_back(std::move(record));
    refresh_dirty();
    coalesce_ = Coalesce::None;
    note_text_changed(begin);
    return;
  }

  if (inserted.empty()) {
    return;
  }

  const std::size_t pos = caret_;
  text_.insert(pos, inserted);
  caret_ = pos + inserted.size();
  anchor_ = caret_;
  discard_redo_for_edit();

  if (coalesce_ == Coalesce::Insert && !undo_.empty() && undo_.back().kind == EditKind::Insert &&
      undo_.back().pos + undo_.back().inserted.size() == pos) {
    undo_.back().inserted.append(inserted);
    undo_.back().caret_after = caret_;
    undo_.back().anchor_after = anchor_;
    fill_image_names(undo_.back().inserted, undo_.back().erased, undo_.back().image_names);
  } else {
    EditRecord record;
    record.kind = EditKind::Insert;
    record.pos = pos;
    record.inserted = std::move(inserted);
    record.caret_before = caret_before;
    record.anchor_before = anchor_before;
    record.caret_after = caret_;
    record.anchor_after = anchor_;
    fill_image_names(record.inserted, record.erased, record.image_names);
    undo_.push_back(std::move(record));
  }
  refresh_dirty();
  coalesce_ = Coalesce::Insert;
  note_text_changed(pos);
}

void Document::backspace() {
  clamp_caret();
  const std::size_t caret_before = caret_;
  const std::size_t anchor_before = anchor_;

  std::size_t begin = 0;
  std::size_t end = 0;
  if (has_selection()) {
    begin = selection_begin();
    end = selection_end();
  } else if (caret_ > 0) {
    end = caret_;
    begin = prev_cp(text_, caret_);
  } else {
    return;
  }

  EditRecord record;
  record.kind = EditKind::Erase;
  record.pos = begin;
  record.erased = copy_range(text_, begin, end - begin);
  record.caret_before = caret_before;
  record.anchor_before = anchor_before;
  text_.erase(begin, end - begin);
  caret_ = begin;
  anchor_ = begin;
  record.caret_after = caret_;
  record.anchor_after = anchor_;
  fill_image_names(record.inserted, record.erased, record.image_names);
  discard_redo_for_edit();

  const bool coalesce = caret_before == anchor_before && coalesce_ == Coalesce::Backspace &&
                        !undo_.empty() && undo_.back().kind == EditKind::Erase &&
                        undo_.back().pos == end;
  if (coalesce) {
    undo_.back().erased.insert(0, record.erased);
    undo_.back().pos = begin;
    undo_.back().caret_after = caret_;
    undo_.back().anchor_after = anchor_;
    fill_image_names(undo_.back().inserted, undo_.back().erased, undo_.back().image_names);
  } else {
    undo_.push_back(std::move(record));
  }
  refresh_dirty();
  coalesce_ = (caret_before == anchor_before) ? Coalesce::Backspace : Coalesce::None;
  note_text_changed(begin);
}

void Document::delete_forward() {
  clamp_caret();
  const std::size_t caret_before = caret_;
  const std::size_t anchor_before = anchor_;

  std::size_t begin = 0;
  std::size_t end = 0;
  if (has_selection()) {
    begin = selection_begin();
    end = selection_end();
  } else if (caret_ < text_.size()) {
    begin = caret_;
    end = next_cp(text_, caret_);
  } else {
    return;
  }

  EditRecord record;
  record.kind = EditKind::Erase;
  record.pos = begin;
  record.erased = copy_range(text_, begin, end - begin);
  record.caret_before = caret_before;
  record.anchor_before = anchor_before;
  text_.erase(begin, end - begin);
  caret_ = begin;
  anchor_ = begin;
  record.caret_after = caret_;
  record.anchor_after = anchor_;
  fill_image_names(record.inserted, record.erased, record.image_names);
  discard_redo_for_edit();

  const bool coalesce = caret_before == anchor_before && coalesce_ == Coalesce::Delete &&
                        !undo_.empty() && undo_.back().kind == EditKind::Erase &&
                        undo_.back().pos == begin;
  if (coalesce) {
    undo_.back().erased.append(record.erased);
    undo_.back().caret_after = caret_;
    undo_.back().anchor_after = anchor_;
    fill_image_names(undo_.back().inserted, undo_.back().erased, undo_.back().image_names);
  } else {
    undo_.push_back(std::move(record));
  }
  refresh_dirty();
  coalesce_ = (caret_before == anchor_before) ? Coalesce::Delete : Coalesce::None;
  note_text_changed(begin);
}

void Document::erase_range(std::size_t begin, std::size_t end) {
  clamp_caret();
  begin = snap_boundary(text_, begin);
  end = snap_boundary(text_, end);
  if (begin > end) {
    const std::size_t tmp = begin;
    begin = end;
    end = tmp;
  }
  if (begin == end) {
    return;
  }

  const std::size_t caret_before = caret_;
  const std::size_t anchor_before = anchor_;

  EditRecord record;
  record.kind = EditKind::Erase;
  record.pos = begin;
  record.erased = copy_range(text_, begin, end - begin);
  record.caret_before = caret_before;
  record.anchor_before = anchor_before;
  text_.erase(begin, end - begin);
  caret_ = begin;
  anchor_ = begin;
  record.caret_after = caret_;
  record.anchor_after = anchor_;
  fill_image_names(record.inserted, record.erased, record.image_names);
  discard_redo_for_edit();
  undo_.push_back(std::move(record));
  refresh_dirty();
  coalesce_ = Coalesce::None;
  note_text_changed(begin);
}

std::string Document::selected_text() const {
  if (!has_selection()) {
    return {};
  }
  const std::size_t begin = selection_begin();
  return copy_range(text_, begin, selection_end() - begin);
}

bool Document::undo() {
  if (undo_.empty()) {
    return false;
  }
  EditRecord record = std::move(undo_.back());
  undo_.pop_back();
  apply_record(record, true);
  caret_ = record.caret_before;
  anchor_ = record.anchor_before;
  clamp_caret();
  redo_.push_back(std::move(record));
  refresh_dirty();
  coalesce_ = Coalesce::None;
  note_text_changed(redo_.back().pos);
  return true;
}

bool Document::redo() {
  if (redo_.empty()) {
    return false;
  }
  EditRecord record = std::move(redo_.back());
  redo_.pop_back();
  apply_record(record, false);
  caret_ = record.caret_after;
  anchor_ = record.anchor_after;
  clamp_caret();
  undo_.push_back(std::move(record));
  refresh_dirty();
  coalesce_ = Coalesce::None;
  note_text_changed(undo_.back().pos);
  return true;
}

void Document::mark_saved() {
  save_point_valid_ = true;
  save_undo_depth_ = undo_.size();
  save_encoding_ = encoding_;
  save_line_ending_ = line_ending_;
  coalesce_ = Coalesce::None;
  dirty_ = false;
}

bool Document::can_undo() const {
  return !undo_.empty();
}

bool Document::can_redo() const {
  return !redo_.empty();
}

int Document::line() const {
  ensure_caret_metrics();
  return metrics_line_;
}

int Document::column() const {
  ensure_caret_metrics();
  return metrics_column_;
}

void Document::reset_untitled() {
  text_.clear();
  path_.clear();
  sidecar_dir_.clear();
  encoding_ = Encoding::Utf8;
  line_ending_ = LineEnding::Crlf;
  caret_ = 0;
  anchor_ = 0;
  clear_history();
  mark_saved();
  caret_metrics_valid_ = false;
  caret_line_hint_ = false;
}

void Document::restore_utf8(
    std::string_view utf8,
    Encoding encoding,
    LineEnding line_ending,
    bool dirty,
    std::size_t caret,
    std::size_t anchor) {
  if (utf8.find('\r') == std::string_view::npos) {
    text_.assign(utf8);
  } else {
    text_.assign(normalize_lf(utf8));
  }
  encoding_ = encoding;
  line_ending_ = line_ending;
  clear_history();
  if (dirty) {
    save_point_valid_ = false;
    dirty_ = true;
    coalesce_ = Coalesce::None;
  } else {
    mark_saved();
  }
  set_caret(anchor, false);
  set_caret(caret, true);
  caret_metrics_valid_ = false;
  caret_line_hint_ = false;
}

bool Document::load_from_bytes(const std::vector<std::uint8_t>& bytes, Platform& platform) {
  const DecodeResult decoded = decode_bytes(bytes, platform);
  if (!decoded.ok) {
    return false;
  }
  text_.assign(decoded.utf8);
  encoding_ = decoded.encoding;
  line_ending_ = decoded.line_ending;
  caret_ = 0;
  anchor_ = 0;
  clear_history();
  mark_saved();
  caret_metrics_valid_ = false;
  caret_line_hint_ = false;
  return true;
}

bool Document::encode_for_save(Platform& platform, std::vector<std::uint8_t>& out, bool& lossy) const {
  const std::string_view first = text_.first();
  const std::string_view second = text_.second();
  if (second.empty()) {
    return encode_text(first, encoding_, line_ending_, platform, out, lossy);
  }
  if (first.empty()) {
    return encode_text(second, encoding_, line_ending_, platform, out, lossy);
  }

  std::string flat;
  flat.reserve(first.size() + second.size());
  flat.append(first);
  flat.append(second);
  return encode_text(flat, encoding_, line_ending_, platform, out, lossy);
}

void Document::apply_log_if_needed(Platform& platform) {
  if (!first_line_is_log(text_)) {
    return;
  }
  set_caret(text_.size(), false);
  if (text_.empty() || text_.at(text_.size() - 1) != '\n') {
    insert_utf8("\n");
  }
  const std::string stamp = platform.local_datetime_stamp();
  if (!stamp.empty()) {
    insert_utf8(stamp);
  }
  insert_utf8("\n");
  refresh_dirty();
}

}  // namespace bn
