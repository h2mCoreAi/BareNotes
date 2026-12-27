#pragma once

#include "core/document.hpp"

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
  bool open_dialog();
  bool save_active();
  bool save_active_as_dialog();
  bool save_active_as(std::string_view path);
  void close_tab(int index);
  void select_tab(int index);

 private:
  bool write_document(Document& document, std::string_view path);

  Platform& platform_;
  std::vector<Document> tabs_;
  int active_ = 0;
};

int run_app(Platform& platform);

}  // namespace bn
