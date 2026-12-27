#include "core/gap_buffer.hpp"

#include <cstring>

namespace bn {
namespace {

std::size_t gap_size(std::size_t begin, std::size_t end) {
  return end - begin;
}

}  // namespace

std::size_t GapBuffer::size() const {
  return data_.size() - gap_size(gap_begin_, gap_end_);
}

bool GapBuffer::empty() const {
  return size() == 0;
}

void GapBuffer::clear() {
  data_.clear();
  gap_begin_ = 0;
  gap_end_ = 0;
}

void GapBuffer::assign(std::string_view utf8) {
  data_.assign(utf8.begin(), utf8.end());
  gap_begin_ = data_.size();
  gap_end_ = data_.size();
}

void GapBuffer::move_gap_to(std::size_t pos) {
  if (pos == gap_begin_) {
    return;
  }
  const std::size_t gap = gap_size(gap_begin_, gap_end_);
  if (pos < gap_begin_) {
    const std::size_t count = gap_begin_ - pos;
    std::memmove(data_.data() + pos + gap, data_.data() + pos, count);
    gap_begin_ = pos;
    gap_end_ = pos + gap;
  } else {
    const std::size_t count = pos - gap_begin_;
    std::memmove(data_.data() + gap_begin_, data_.data() + gap_end_, count);
    gap_begin_ = pos;
    gap_end_ = pos + gap;
  }
}

void GapBuffer::grow_for(std::size_t needed_gap) {
  const std::size_t gap = gap_size(gap_begin_, gap_end_);
  if (gap >= needed_gap) {
    return;
  }

  const std::size_t prefix = gap_begin_;
  const std::size_t suffix = data_.size() - gap_end_;
  const std::size_t text = prefix + suffix;
  std::size_t grown_gap = gap * 2 + 32;
  if (grown_gap < needed_gap) {
    grown_gap = needed_gap;
  }

  std::vector<char> next(text + grown_gap);
  if (prefix != 0) {
    std::memcpy(next.data(), data_.data(), prefix);
  }
  if (suffix != 0) {
    std::memcpy(next.data() + prefix + grown_gap, data_.data() + gap_end_, suffix);
  }
  data_.swap(next);
  gap_begin_ = prefix;
  gap_end_ = prefix + grown_gap;
}

void GapBuffer::insert(std::size_t pos, std::string_view utf8) {
  if (utf8.empty()) {
    return;
  }
  if (pos > size()) {
    pos = size();
  }
  move_gap_to(pos);
  grow_for(utf8.size());
  std::memcpy(data_.data() + gap_begin_, utf8.data(), utf8.size());
  gap_begin_ += utf8.size();
}

void GapBuffer::erase(std::size_t pos, std::size_t len) {
  if (pos >= size() || len == 0) {
    return;
  }
  if (len > size() - pos) {
    len = size() - pos;
  }
  move_gap_to(pos);
  gap_end_ += len;
}

char GapBuffer::at(std::size_t pos) const {
  if (pos >= size()) {
    return '\0';
  }
  if (pos < gap_begin_) {
    return data_[pos];
  }
  return data_[pos + gap_size(gap_begin_, gap_end_)];
}

std::string_view GapBuffer::first() const {
  if (gap_begin_ == 0 || data_.empty()) {
    return {};
  }
  return std::string_view(data_.data(), gap_begin_);
}

std::string_view GapBuffer::second() const {
  const std::size_t suffix = data_.size() - gap_end_;
  if (suffix == 0) {
    return {};
  }
  return std::string_view(data_.data() + gap_end_, suffix);
}

}  // namespace bn
