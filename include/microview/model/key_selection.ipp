// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "key_selection.hpp"

namespace microview {

MICROVIEW_INLINE key_selection::key_selection(reloco::allocator_ref alloc) noexcept : keys_(alloc) {}

MICROVIEW_INLINE key_selection::~key_selection() = default;

MICROVIEW_INLINE std::size_t key_selection::position(std::uint64_t k) const noexcept {
  std::size_t lo = 0;
  std::size_t hi = keys_.size();
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (keys_[mid] < k) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo;
}

MICROVIEW_INLINE bool key_selection::contains(item_key k) const noexcept {
  const std::size_t at = position(k.value);
  return at < keys_.size() && keys_[at] == k.value;
}

MICROVIEW_INLINE reloco::span<const std::uint64_t> key_selection::keys() const & noexcept {
  return keys_.size() == 0 ? reloco::span<const std::uint64_t>{}
                           : reloco::span<const std::uint64_t>(keys_.data(), keys_.size());
}

MICROVIEW_INLINE result<void> key_selection::insert(item_key k) noexcept {
  const std::size_t at = position(k.value);
  if (at < keys_.size() && keys_[at] == k.value) {
    return {};
  }
  const auto placed = keys_.try_insert_at(at, k.value);
  if (!placed) {
    return reloco::unexpected(placed.error());
  }
  return {};
}

MICROVIEW_INLINE void key_selection::erase(item_key k) noexcept {
  const std::size_t at = position(k.value);
  if (at < keys_.size() && keys_[at] == k.value) {
    (void)keys_.try_erase_at(at); // in range: cannot fail
  }
}

MICROVIEW_INLINE bool key_selection::contains_row(const item_model &model, std::size_t row) const noexcept {
  const model_index at = model.index(row, 0, {});
  return at.valid() && contains(model.key(at));
}

MICROVIEW_INLINE result<void> key_selection::set_row(const item_model &model, std::size_t row, bool selected) noexcept {
  const model_index at = model.index(row, 0, {});
  if (!at.valid()) {
    return reloco::unexpected(error::out_of_bounds);
  }
  if (selected) {
    return insert(model.key(at));
  }
  erase(model.key(at));
  return {};
}

MICROVIEW_INLINE result<void> key_selection::set_rows(const item_model &model, std::size_t from, std::size_t to,
                                                      bool only) noexcept {
  const std::size_t lo = from < to ? from : to;
  const std::size_t hi = from < to ? to : from;
  if (only) {
    keys_.clear();
  }
  const std::size_t rows = model.row_count({});
  for (std::size_t r = lo; r <= hi && r < rows; ++r) {
    if (const result<void> added = set_row(model, r, true); !added) {
      return added;
    }
  }
  return {};
}

MICROVIEW_INLINE result<void> key_selection::prune(const item_model &model) noexcept {
  reloco::vector<bool> seen(keys_.get_allocator()); // one mark per key: a binary search per row, not a scan
  if (const result<void> r = seen.try_resize(keys_.size(), false); !r) {
    return r;
  }
  const std::size_t rows = model.row_count({});
  for (std::size_t r = 0; r < rows; ++r) {
    const std::uint64_t k = model.key(model.index(r, 0, {})).value;
    if (const std::size_t at = position(k); at < keys_.size() && keys_[at] == k) {
      seen[at] = true;
    }
  }
  std::size_t kept = 0;
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    if (seen[i]) {
      keys_[kept++] = keys_[i]; // still sorted
    }
  }
  while (keys_.size() > kept) {
    (void)keys_.try_pop_back(); // not empty: cannot fail
  }
  return {};
}

} // namespace microview
