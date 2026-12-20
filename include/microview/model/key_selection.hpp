// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file key_selection.hpp
 * @brief `key_selection`: which rows of a model are selected, by key, so a selection survives sorting, filtering
 * and rows coming and going.
 *
 * Give one to a view showing a model (`list_box::set_selection`, `table_view::set_selection`) and the user's marks go
 * into it; read them back with `contains` or `keys`. The selection is the caller's: it must outlive the views using
 * it, and one selection may serve several views of the same model. The keys live in a sorted vector from its
 * allocator.
 *
 * A row that goes keeps its key here until `prune` (or `clear`): the view shows only the rows there are, and a row
 * that comes back with the same key (a filter lifted) is selected again.
 */

#include "item_model.hpp"

#include <reloco/span.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief Selected rows by key; see the file comment. */
class RELOCO_OWNER MICROVIEW_API key_selection {
public:
  explicit key_selection(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  key_selection(const key_selection &) = delete;
  key_selection &operator=(const key_selection &) = delete;
  key_selection(key_selection &&) = delete;
  key_selection &operator=(key_selection &&) = delete;
  ~key_selection();

  [[nodiscard]] bool contains(item_key k) const noexcept;
  [[nodiscard]] std::size_t size() const noexcept { return keys_.size(); }
  [[nodiscard]] bool empty() const noexcept { return keys_.size() == 0; }
  /** @brief The selected keys, in key order (not row order). */
  [[nodiscard]] reloco::span<const std::uint64_t> keys() const & noexcept RELOCO_LIFETIMEBOUND;
  reloco::span<const std::uint64_t> keys() const && = delete;

  /** @brief Selects @p k; fails only when there is no room. */
  [[nodiscard]] result<void> insert(item_key k) noexcept;
  void erase(item_key k) noexcept;
  void clear() noexcept { keys_.clear(); }

  /** @brief Whether top-level row @p row of @p model is selected. */
  [[nodiscard]] bool contains_row(const item_model &model, std::size_t row) const noexcept;

  /** @brief Selects or deselects top-level row @p row of @p model. */
  [[nodiscard]] result<void> set_row(const item_model &model, std::size_t row, bool selected) noexcept;

  /** @brief Selects top-level rows @p from to @p to (in either order); with @p only, deselects everything else. */
  [[nodiscard]] result<void> set_rows(const item_model &model, std::size_t from, std::size_t to, bool only) noexcept;

  /** @brief Drops the keys of rows @p model's top level no longer has; fails (changing nothing) without room. */
  [[nodiscard]] result<void> prune(const item_model &model) noexcept;

private:
  // Where @p k is, or would go, in keys_.
  [[nodiscard]] std::size_t position(std::uint64_t k) const noexcept;

  reloco::vector<std::uint64_t> keys_; // sorted, no repeats
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "key_selection.ipp"
#endif
