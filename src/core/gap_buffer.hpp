#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace bn {

// One UTF-8 gap buffer. Callers must not keep a second full copy of the text.
class GapBuffer {
 public:
  std::size_t size() const;
  bool empty() const;

  void clear();
  void assign(std::string_view utf8);
  void insert(std::size_t pos, std::string_view utf8);
  void erase(std::size_t pos, std::size_t len);

  char at(std::size_t pos) const;

  // Two spans covering the whole text: prefix, then suffix. Either may be empty.
  std::string_view first() const;
  std::string_view second() const;

 private:
  // Implementation owns the storage. Keep one allocation per buffer.
  void move_gap_to(std::size_t pos);
  void grow_for(std::size_t needed_gap);

  std::vector<char> data_;
  std::size_t gap_begin_ = 0;
  std::size_t gap_end_ = 0;
};

}  // namespace bn
