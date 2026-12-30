// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "text_buffer.hpp"

#include <reloco/int_ops.hpp>

#include <cstdint>
#include <limits>

namespace microview {

// Record layout: at, removed size, inserted size, cursor, anchor (4 bytes each, little-endian), kind (1 byte), the
// removed bytes, the inserted bytes, then the record's whole size (4 bytes) so the last one is found from the end.

MICROVIEW_INLINE std::uint32_t edit_history::get(std::size_t at) const noexcept {
  std::uint32_t v = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    v |= static_cast<std::uint32_t>(static_cast<unsigned char>(storage()[at + i])) << (8U * i);
  }
  return v;
}

MICROVIEW_INLINE void edit_history::put(std::size_t at, std::size_t value) noexcept {
  const std::uint32_t v = reloco::checked_cast<std::uint32_t>(value).unwrap_or(0); // record() keeps sizes in range
  for (std::size_t i = 0; i < 4; ++i) {
    storage()[at + i] = static_cast<char>(static_cast<unsigned char>((v >> (8U * i)) & 0xFFU));
  }
}

MICROVIEW_INLINE edit_history::change edit_history::read(std::size_t start) const & noexcept {
  const string_view all(reloco::span<const char>(storage()).first(used_));
  change c;
  c.at = get(start);
  const std::size_t removed = get(start + 4);
  const std::size_t inserted = get(start + 8);
  c.cursor = get(start + 12);
  c.anchor = get(start + 16);
  c.removed = all.substr(start).substr(header_size, removed);
  c.inserted = all.substr(start).substr(header_size).substr(removed, inserted);
  return c;
}

MICROVIEW_INLINE void edit_history::drop_oldest() noexcept {
  const std::size_t n = size_at(0);
  for (std::size_t i = n; i < used_; ++i) {
    storage()[i - n] = storage()[i];
  }
  used_ -= n;
  undo_end_ = undo_end_ > n ? undo_end_ - n : 0;
}

// Opens room for @p bytes at @p offset into the last record (starting at @p start, which moves if older records
// make way) and copies them there. False, with the history cleared, when even dropping every older record leaves no
// room.
MICROVIEW_INLINE bool edit_history::make_room(std::size_t n) noexcept {
  if (storage().size() - used_ >= n) {
    return true;
  }
  if (!growable_ || n > limit_ - used_) {
    return false;
  }
  const std::size_t need = used_ + n;
  std::size_t want = storage().size() > limit_ / 2 ? limit_ : storage().size() * 2;
  want = want < 256 ? 256 : want;
  want = want < need ? need : want;
  want = want < limit_ ? want : limit_;
  if (!owned_.try_resize(want, '\0') && (want == need || !owned_.try_resize(need, '\0'))) {
    return false; // out of memory: the oldest steps make way instead
  }
  return true;
}

MICROVIEW_INLINE bool edit_history::grow(std::size_t &start, std::size_t offset, string_view bytes) noexcept {
  const std::size_t n = bytes.size();
  while (!make_room(n)) {
    if (start == 0) {
      clear();
      return false;
    }
    const std::size_t dropped = size_at(0);
    drop_oldest();
    start -= dropped;
  }
  const std::size_t gap = reloco::saturating_sum(start, offset);
  for (std::size_t i = used_; i > gap; --i) {
    storage()[i - 1 + n] = storage()[i - 1];
  }
  for (std::size_t i = 0; i < n; ++i) {
    storage()[gap + i] = bytes[i];
  }
  used_ += n;
  undo_end_ = used_;
  return true;
}

MICROVIEW_INLINE bool edit_history::try_merge(std::size_t at, string_view removed, string_view inserted,
                                              edit_kind kind) noexcept {
  if (sealed_ || undo_end_ == 0) {
    return false;
  }
  std::size_t start = undo_end_ - get(undo_end_ - trailer_size);
  const auto last = static_cast<edit_kind>(static_cast<unsigned char>(storage()[start + 20]));
  const std::size_t last_at = get(start);
  const std::size_t last_removed = get(start + 4);
  const std::size_t last_inserted = get(start + 8);
  if (kind == edit_kind::attach || (kind == edit_kind::typing && last == edit_kind::typing)) {
    if (!removed.empty() || inserted.empty() || at != last_at + last_inserted) {
      return false;
    }
    if (kind == edit_kind::typing && last_inserted > 0) {
      const char before = storage()[start + header_size + last_removed + last_inserted - 1];
      if ((before == ' ' || before == '\n') && inserted[0] != ' ' && inserted[0] != '\n') {
        return false; // a new word: a step of its own
      }
    }
    if (!grow(start, header_size + last_removed + last_inserted, inserted)) {
      return false;
    }
    put(start + 8, last_inserted + inserted.size());
  } else if (kind == edit_kind::deleting && last == edit_kind::deleting && last_inserted == 0 && inserted.empty() &&
             !removed.empty()) {
    if (at + removed.size() == last_at) { // Backspace: what goes now was before the rest
      if (!grow(start, header_size, removed)) {
        return false;
      }
      put(start, at);
    } else if (at == last_at) { // Delete: what goes now was after it
      if (!grow(start, header_size + last_removed, removed)) {
        return false;
      }
    } else {
      return false;
    }
    put(start + 4, last_removed + removed.size());
  } else {
    return false;
  }
  put(used_ - trailer_size, used_ - start);
  return true;
}

MICROVIEW_INLINE void edit_history::record(std::size_t at, string_view removed, string_view inserted,
                                           std::size_t cursor, std::size_t anchor, edit_kind kind) noexcept {
  if (!enabled() || (removed.empty() && inserted.empty())) {
    return;
  }
  constexpr std::size_t most = std::numeric_limits<std::uint32_t>::max();
  const std::size_t total = header_size + removed.size() + inserted.size() + trailer_size;
  if (at > most || cursor > most || anchor > most || removed.size() > most || inserted.size() > most ||
      total > capacity_limit()) {
    clear(); // cannot be undone: nothing before it can be either
    return;
  }
  used_ = undo_end_; // a new edit: what could have been redone is gone
  if (try_merge(at, removed, inserted, kind)) {
    return;
  }
  while (!make_room(total)) {
    if (used_ == 0) {
      clear(); // no memory for even this one step
      return;
    }
    drop_oldest();
  }
  const std::size_t start = used_;
  used_ += total;
  put(start, at);
  put(start + 4, removed.size());
  put(start + 8, inserted.size());
  put(start + 12, cursor);
  put(start + 16, anchor);
  storage()[start + 20] = static_cast<char>(kind);
  for (std::size_t i = 0; i < removed.size(); ++i) {
    storage()[start + header_size + i] = removed[i];
  }
  for (std::size_t i = 0; i < inserted.size(); ++i) {
    storage()[start + header_size + removed.size() + i] = inserted[i];
  }
  put(used_ - trailer_size, total);
  undo_end_ = used_;
  sealed_ = kind == edit_kind::other;
}

MICROVIEW_INLINE bool edit_history::undo(change &out) noexcept {
  if (!can_undo()) {
    return false;
  }
  const std::size_t start = undo_end_ - get(undo_end_ - trailer_size);
  undo_end_ = start;
  sealed_ = true;
  out = read(start); // last: out borrows the history (Rust: the change reborrows it)
  return true;
}

MICROVIEW_INLINE bool edit_history::redo(change &out) noexcept {
  if (!can_redo()) {
    return false;
  }
  const std::size_t start = undo_end_;
  undo_end_ = start + size_at(start);
  sealed_ = true;
  out = read(start); // last: out borrows the history (Rust: the change reborrows it)
  return true;
}

MICROVIEW_INLINE bool text_buffer::reserve(std::size_t n) noexcept {
  if (n <= storage().size()) {
    return true;
  }
  if (!growable_ || n > limit_) {
    return false;
  }
  std::size_t want = storage().size() > SIZE_MAX / 2 ? SIZE_MAX : storage().size() * 2;
  want = want < 256 ? 256 : want;
  want = want < n ? n : want;
  want = want < limit_ ? want : limit_;
  if (!owned_.try_resize(want, '\0')) {
    if (want == n || !owned_.try_resize(n, '\0')) { // the doubling failed: just enough, then
      return false;
    }
  }
  return true;
}

MICROVIEW_INLINE bool text_buffer::insert(std::size_t at, string_view s) noexcept {
  if (at > length_ || s.size() > SIZE_MAX - length_ || !reserve(length_ + s.size())) {
    return false;
  }
  for (std::size_t i = length_; i > at; --i) {
    storage()[i - 1 + s.size()] = storage()[i - 1];
  }
  for (std::size_t i = 0; i < s.size(); ++i) {
    storage()[at + i] = s[i];
  }
  length_ += s.size();
  return true;
}

MICROVIEW_INLINE void text_buffer::erase(std::size_t from, std::size_t to) noexcept {
  to = to < length_ ? to : length_;
  if (from >= to) {
    return;
  }
  for (std::size_t i = to; i < length_; ++i) {
    storage()[from + i - to] = storage()[i];
  }
  length_ -= to - from;
}

} // namespace microview
