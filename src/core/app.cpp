#include "core/app.hpp"
#include "platform/platform.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace bn {
namespace {

std::string file_name(std::string_view path) {
  const auto slash = path.find_last_of("\\/");
  if (slash == std::string_view::npos) {
    return std::string(path);
  }
  return std::string(path.substr(slash + 1));
}

bool untitled_empty_clean(const Document& document) {
  return document.path().empty() && document.text().empty() && !document.dirty();
}

}  // namespace

App::App(Platform& platform) : platform_(platform) {
  tabs_.emplace_back();
  tabs_.front().reset_untitled();
}

int App::tab_count() const {
  return static_cast<int>(tabs_.size());
}

int App::active_tab() const {
  return active_;
}

Document& App::document(int index) {
  return tabs_.at(static_cast<std::size_t>(index));
}

const Document& App::document(int index) const {
  return tabs_.at(static_cast<std::size_t>(index));
}

Document& App::active_document() {
  return document(active_);
}

const Document& App::active_document() const {
  return document(active_);
}

std::string App::tab_title(int index) const {
  if (index < 0 || index >= tab_count()) {
    return "Untitled";
  }
  const std::string& path = document(index).path();
  if (path.empty()) {
    return "Untitled";
  }
  const std::string name = file_name(path);
  return name.empty() ? "Untitled" : name;
}

std::string App::window_title() const {
  return tab_title(active_) + " - BareNotes";
}

void App::new_tab() {
  tabs_.emplace_back();
  tabs_.back().reset_untitled();
  active_ = tab_count() - 1;
}

bool App::open_path(std::string_view path) {
  if (path.empty()) {
    return false;
  }

  std::vector<std::uint8_t> bytes;
  if (!platform_.read_file(path, bytes)) {
    platform_.show_error("Could not open the file.");
    return false;
  }

  const bool reuse = tabs_.size() == 1 && untitled_empty_clean(tabs_.front());
  int target = 0;
  if (reuse) {
    target = 0;
  } else {
    tabs_.emplace_back();
    tabs_.back().reset_untitled();
    target = tab_count() - 1;
  }

  if (!tabs_[static_cast<std::size_t>(target)].load_from_bytes(bytes, platform_)) {
    if (!reuse) {
      tabs_.pop_back();
      if (active_ >= tab_count()) {
        active_ = tab_count() - 1;
      }
    }
    platform_.show_error("Could not decode the file.");
    return false;
  }

  Document& loaded = tabs_[static_cast<std::size_t>(target)];
  loaded.set_path(std::string(path));
  loaded.set_dirty(false);
  active_ = target;
  return true;
}

bool App::open_dialog() {
  std::string path;
  if (!platform_.show_open_dialog(path) || path.empty()) {
    return false;
  }
  return open_path(path);
}

bool App::save_active() {
  Document& doc = active_document();
  if (doc.path().empty()) {
    return save_active_as_dialog();
  }
  return write_document(doc, doc.path());
}

bool App::save_active_as_dialog() {
  const Document& doc = active_document();
  const std::string suggested = doc.path().empty() ? std::string("Untitled.txt") : file_name(doc.path());
  std::string path;
  if (!platform_.show_save_dialog(suggested, path) || path.empty()) {
    return false;
  }
  return save_active_as(path);
}

bool App::save_active_as(std::string_view path) {
  if (path.empty()) {
    return false;
  }
  Document& doc = active_document();
  if (!write_document(doc, path)) {
    return false;
  }
  doc.set_path(std::string(path));
  return true;
}

void App::close_tab(int index) {
  if (index < 0 || index >= tab_count()) {
    return;
  }
  tabs_.erase(tabs_.begin() + index);
  if (tabs_.empty()) {
    tabs_.emplace_back();
    tabs_.front().reset_untitled();
    active_ = 0;
    return;
  }
  if (active_ > index) {
    --active_;
  } else if (active_ >= tab_count()) {
    active_ = tab_count() - 1;
  }
}

void App::select_tab(int index) {
  if (index < 0 || index >= tab_count()) {
    return;
  }
  active_ = index;
}

bool App::write_document(Document& document, std::string_view path) {
  std::vector<std::uint8_t> bytes;
  bool lossy = false;
  if (!document.encode_for_save(platform_, bytes, lossy)) {
    if (lossy) {
      platform_.show_error("This note contains characters that cannot be saved with ANSI encoding.");
    } else {
      platform_.show_error("Could not encode the file.");
    }
    return false;
  }

  const std::string dest(path);
  const std::string temp = dest + ".bn.tmp";
  const std::uint8_t* data = bytes.empty() ? nullptr : bytes.data();
  if (!platform_.write_file(temp, data, bytes.size())) {
    platform_.show_error("Could not save the file.");
    return false;
  }
  if (!platform_.replace_file(temp, dest)) {
    platform_.show_error("Could not save the file.");
    return false;
  }
  document.set_dirty(false);
  return true;
}

int run_app(Platform& platform) {
  App app(platform);
  return platform.run(app);
}

}  // namespace bn
