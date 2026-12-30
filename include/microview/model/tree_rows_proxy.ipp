// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "tree_rows_proxy.hpp"

namespace microview {

MICROVIEW_INLINE tree_rows_proxy::tree_rows_proxy(reloco::allocator_ref alloc) noexcept
    : proxy_model(alloc), rows_(reloco::vector<shown>(alloc)), open_(std::in_place, alloc) {}

MICROVIEW_INLINE tree_rows_proxy::~tree_rows_proxy() = default;

MICROVIEW_INLINE std::size_t tree_rows_proxy::depth(std::size_t row) const noexcept {
  const auto rows = rows_.borrow();
  return row < rows->size() ? (*rows)[row].depth : 0;
}

MICROVIEW_INLINE bool tree_rows_proxy::can_open(std::size_t row) const noexcept {
  const auto rows = rows_.borrow();
  const reloco::optional<const item_model &> s = source();
  if (!s || row >= rows->size()) {
    return false;
  }
  const model_index &node = (*rows)[row].source;
  return s->has_children(node) || s->can_fetch_more(node);
}

MICROVIEW_INLINE bool tree_rows_proxy::is_open(std::size_t row) const noexcept {
  const auto rows = rows_.borrow();
  const auto open = open_.borrow();
  const reloco::optional<const item_model &> s = source();
  return s && row < rows->size() && open->contains(s->key((*rows)[row].source).value);
}

MICROVIEW_INLINE std::size_t tree_rows_proxy::parent_row(std::size_t row) const noexcept {
  const auto rows = rows_.borrow();
  if (row >= rows->size() || (*rows)[row].depth == 0) {
    return none;
  }
  for (std::size_t r = row; r-- > 0;) { // the nearest row above that is shallower
    if ((*rows)[r].depth < (*rows)[row].depth) {
      return r;
    }
  }
  return none;
}

MICROVIEW_INLINE result<void> tree_rows_proxy::open(std::size_t row) const noexcept {
  const reloco::optional<const item_model &> s = source();
  model_index node;
  {
    const auto rows = rows_.borrow();
    if (!s || row >= rows->size()) {
      return reloco::unexpected(error::out_of_bounds);
    }
    node = (*rows)[row].source;
  }
  const item_key k = s->key(node);
  if (s->can_fetch_more(node)) {
    // The source announces what it loads, and the proxy makes its rows anew: `row` may name another row after.
    if (const result<void> r = s->fetch_more(node); !r) {
      return r;
    }
  }
  {
    const auto open = open_.borrow_mut();
    if (const auto added = open->try_insert(k.value); !added) {
      return reloco::unexpected(added.error());
    }
  }
  refresh();
  return status_.get();
}

MICROVIEW_INLINE void tree_rows_proxy::close(std::size_t row) const noexcept {
  const reloco::optional<const item_model &> s = source();
  {
    const auto rows = rows_.borrow();
    if (!s || row >= rows->size()) {
      return;
    }
    const std::uint64_t k = s->key((*rows)[row].source).value;
    const auto open = open_.borrow_mut();
    (void)open->try_remove(k); // not there: nothing to do
  }
  refresh();
}

MICROVIEW_INLINE result<void> tree_rows_proxy::toggle(std::size_t row) const noexcept {
  if (is_open(row)) {
    close(row);
    return {};
  }
  return open(row);
}

template <typename Into>
model_index tree_rows_proxy::next_node(const item_model &source, model_index node, std::size_t &depth,
                                       Into &&into) const noexcept {
  if (source.row_count(node) > 0 && into(node)) {
    if (const model_index child = source.index(0, 0, node); child.valid()) {
      ++depth;
      return child;
    }
  }
  for (;;) { // the next row, here or further up
    const model_index up = source.parent(node);
    if (reloco::saturating_sum(node.row(), 1U) < source.row_count(up)) {
      if (const model_index next = source.index(node.row() + 1, 0, up); next.valid()) {
        return next;
      }
    }
    if (!up.valid()) {
      return {};
    }
    node = up;
    --depth;
  }
}

MICROVIEW_INLINE result<void> tree_rows_proxy::open_all() const noexcept {
  const reloco::optional<const item_model &> s = source();
  if (!s) {
    return {};
  }
  std::size_t depth = 0;
  for (model_index node = s->row_count({}) > 0 ? s->index(0, 0, {}) : model_index{}; node.valid();) {
    if (s->row_count(node) > 0) {
      const std::uint64_t k = s->key(node).value;
      result<void> added;
      {
        const auto open = open_.borrow_mut();
        if (const auto inserted = open->try_insert(k); !inserted) {
          added = reloco::unexpected(inserted.error());
        }
      }
      if (!added) {
        refresh();
        return added;
      }
    }
    node = next_node(*s, node, depth, [](const model_index &) noexcept { return true; });
  }
  refresh();
  return status_.get();
}

MICROVIEW_INLINE void tree_rows_proxy::close_all() const noexcept {
  {
    const auto open = open_.borrow_mut();
    open->clear();
  }
  refresh();
}

MICROVIEW_INLINE result<void> tree_rows_proxy::build() const noexcept {
  const auto rows = rows_.borrow_mut();
  const auto open = open_.borrow();
  rows->clear();
  const reloco::optional<const item_model &> s = source();
  if (!s) {
    return {};
  }
  std::size_t depth = 0;
  for (model_index node = s->row_count({}) > 0 ? s->index(0, 0, {}) : model_index{}; node.valid();) {
    if (const result<void> r = rows->try_push_back(shown{node, depth}); !r) {
      return r;
    }
    node = next_node(*s, node, depth,
                     [&s, &open](const model_index &n) noexcept { return open->contains(s->key(n).value); });
  }
  return {};
}

MICROVIEW_INLINE void tree_rows_proxy::rebuild() const noexcept {
  status_.set(build());
  if (!status_.get()) {
    const auto rows = rows_.borrow_mut();
    rows->clear();
  }
}

MICROVIEW_INLINE model_index tree_rows_proxy::map_to_source(const model_index &proxy) const noexcept {
  const auto rows = rows_.borrow();
  const reloco::optional<const item_model &> s = source();
  if (!s || !proxy.valid() || proxy.model().as_ptr() != this || proxy.row() >= rows->size()) {
    return {};
  }
  const model_index &node = (*rows)[proxy.row()].source;
  return proxy.column() == 0 ? node : s->index(node.row(), proxy.column(), s->parent(node));
}

MICROVIEW_INLINE model_index tree_rows_proxy::map_from_source(const model_index &src) const noexcept {
  const auto rows = rows_.borrow();
  const reloco::optional<const item_model &> s = source();
  if (!s || !src.valid() || src.model().as_ptr() != s.as_ptr()) {
    return {};
  }
  const model_index first = src.column() == 0 ? src : s->index(src.row(), 0, s->parent(src));
  for (std::size_t r = 0; r < rows->size(); ++r) {
    if ((*rows)[r].source == first) {
      return index(r, src.column(), {});
    }
  }
  return {};
}

MICROVIEW_INLINE model_index tree_rows_proxy::index(std::size_t row, std::size_t column,
                                                    const model_index &parent) const noexcept {
  const auto rows = rows_.borrow();
  if (parent.valid() || row >= rows->size() || column >= column_count({})) {
    return {};
  }
  return make_index(row, column);
}

MICROVIEW_INLINE model_index tree_rows_proxy::parent(const model_index & /*child*/) const noexcept { return {}; }

MICROVIEW_INLINE std::size_t tree_rows_proxy::row_count(const model_index &parent) const noexcept {
  const auto rows = rows_.borrow();
  return parent.valid() ? 0 : rows->size();
}

MICROVIEW_INLINE std::size_t tree_rows_proxy::column_count(const model_index &parent) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return parent.valid() || !s ? 0 : s->column_count({});
}

MICROVIEW_INLINE bool tree_rows_proxy::has_children(const model_index & /*parent*/) const noexcept { return false; }

MICROVIEW_INLINE void tree_rows_proxy::rows_shown(std::size_t first, std::size_t end) const noexcept {
  const reloco::optional<const item_model &> s = source();
  if (!s) {
    return;
  }
  model_index fetch; // the node to load, found while the rows are borrowed
  {
    const auto rows = rows_.borrow();
    end = end < rows->size() ? end : rows->size();
    for (std::size_t r = first; r < end && !fetch.valid(); ++r) {
      // Row r is the last row of each node that ends with it: those its depth falls back past at the next row.
      const std::size_t next_depth = r + 1 < rows->size() ? (*rows)[r + 1].depth : 0;
      for (std::size_t up = parent_row(r); up != none && (*rows)[up].depth >= next_depth; up = parent_row(up)) {
        if (s->can_fetch_more((*rows)[up].source)) {
          fetch = (*rows)[up].source;
          break;
        }
      }
    }
  }
  if (fetch.valid()) {
    // One node a call: its rows make the proxy's anew, and the view asks again with what then shows.
    (void)s->fetch_more(fetch); // a source that cannot load now is asked the next time
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(tree_rows_proxy)

} // namespace microview
