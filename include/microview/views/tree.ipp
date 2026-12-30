// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "tree.hpp"

namespace microview {

MICROVIEW_INLINE tree_view::~tree_view() {
  list_box::clear_model(); // before outline_ goes: the list stops listening to it
}

MICROVIEW_INLINE void tree_view::set_model(const item_model &tree) const noexcept {
  outline_.set_source(tree);
  forget();
  list_box::set_model(outline_);
}

MICROVIEW_INLINE void tree_view::clear_model() const noexcept {
  list_box::clear_model();
  outline_.clear_source();
  forget();
  items_changed();
}

MICROVIEW_INLINE void tree_view::describe(description &d) const noexcept {
  d.add("tree");
  const std::size_t row = current();
  if (row < count()) {
    d.add(*item_text(row));
    if (row_can_open(row)) {
      d.add(row_is_open(row) ? "open" : "closed");
    }
    d.add_position(row + 1, count());
  }
}

MICROVIEW_INLINE int tree_view::row_depth(std::size_t row) const noexcept {
  if (showing_model()) {
    const int d = to_int(outline_.depth(row));
    return d < 255 ? d : 255;
  }
  const std::size_t n = node_at(row);
  return n == none ? 0 : nodes_.get()[n].depth;
}

MICROVIEW_INLINE bool tree_view::row_can_open(std::size_t row) const noexcept {
  if (showing_model()) {
    return outline_.can_open(row);
  }
  const std::size_t n = node_at(row);
  return n != none && has_children(n);
}

MICROVIEW_INLINE bool tree_view::row_is_open(std::size_t row) const noexcept {
  if (showing_model()) {
    return outline_.is_open(row);
  }
  const std::size_t n = node_at(row);
  return n != none && nodes_.get()[n].open;
}

MICROVIEW_INLINE std::size_t tree_view::row_parent(std::size_t row) const noexcept {
  if (showing_model()) {
    return outline_.parent_row(row);
  }
  const std::size_t up = parent_of(node_at(row));
  return up == none ? none : row_of(up);
}

MICROVIEW_INLINE void tree_view::open_row(std::size_t row, bool open) const noexcept {
  if (!showing_model()) {
    set_open(node_at(row), open);
    return;
  }
  // The list keeps its row on the same node by key; a node that closing hides leaves it for the closed one.
  bool inside = false;
  for (std::size_t up = outline_.parent_row(current()); up != none && !inside; up = outline_.parent_row(up)) {
    inside = up == row;
  }
  if (open) {
    // A model that cannot load the rows, or no room for them: the row stays closed, which shows it.
    (void)outline_.open(row);
  } else {
    outline_.close(row);
  }
  forget();
  if (inside) {
    set_current(row);
  }
}

MICROVIEW_INLINE void tree_view::set_open(std::size_t i, bool open) const noexcept {
  if (i >= nodes_.get().size() || !has_children(i) || nodes_.get()[i].open == open) {
    return;
  }
  const std::size_t keep = current_node();
  nodes_.get()[i].open = open;
  forget();
  items_changed();
  const std::size_t row = row_of(keep);
  set_current(row != none ? row : row_of(i));
}

MICROVIEW_INLINE std::size_t tree_view::parent_of(std::size_t i) const noexcept {
  if (i >= nodes_.get().size()) {
    return none;
  }
  for (std::size_t j = i; j-- > 0;) {
    if (nodes_.get()[j].depth < nodes_.get()[i].depth) {
      return j;
    }
  }
  return none;
}

MICROVIEW_INLINE std::size_t tree_view::count() const noexcept {
  if (showing_model()) {
    return list_box::count();
  }
  std::size_t n = 0;
  for (std::size_t i = 0; i < nodes_.get().size(); i = next_shown(i)) {
    ++n;
  }
  return n;
}

MICROVIEW_INLINE reloco::cell_ref<string_view> tree_view::item_text(std::size_t index) const noexcept {
  if (showing_model()) {
    return list_box::item_text(index);
  }
  const bool resume = cache_row_.get() != none && cache_row_.get() <= index;
  const std::size_t i = walk(resume ? cache_row_.get() : 0, resume ? cache_node_.get() : 0, index);
  cache_row_.set(i == none ? none : index);
  cache_node_.set(i);
  return reloco::cell_ref<string_view>::unborrowed(i == none ? string_view{} : nodes_.get()[i].text);
}

MICROVIEW_INLINE void tree_view::draw_item(canvas &row, std::size_t index, const style &st) const noexcept {
  // item_text carries on from the row drawn last, rather than walk the nodes from the start each time.
  const auto text_ref = item_text(index);
  const string_view text = *text_ref;
  int depth = 0;
  bool can_open = false;
  bool open = false;
  if (showing_model()) {
    if (index >= count()) {
      return;
    }
    depth = row_depth(index);
    can_open = outline_.can_open(index);
    open = can_open && outline_.is_open(index);
  } else {
    if (cache_row_.get() != index) {
      return; // past the last node
    }
    depth = nodes_.get()[cache_node_.get()].depth;
    can_open = has_children(cache_node_.get());
    open = nodes_.get()[cache_node_.get()].open;
  }
  const int x = 1 + 2 * depth;
  if (can_open) {
    (void)row.put({x, 0}, open ? U'▼' : U'►', st);
  }
  (void)row.text({x + 2, 0}, text, st);
}

MICROVIEW_INLINE void tree_view::handle_event(event &e) const noexcept {
  const std::size_t row = current();
  if (e.kind == event_kind::mouse && e.button == mouse_button::left && e.action == mouse_action::press &&
      e.pos.y >= 0 && e.pos.y < size().height) {
    const std::size_t clicked = reloco::saturating_sum(top(), to_size(e.pos.y));
    if (clicked < count() && row_can_open(clicked) && (e.pos.x == 1 + 2 * row_depth(clicked) || e.clicks == 2)) {
      open_row(clicked, !row_is_open(clicked));
      e.clear();
      return;
    }
  }
  if (row < count() && e.kind == event_kind::key) {
    if (e.is_key(key::right) || e.is_char(U'+')) {
      if (row_can_open(row) && !row_is_open(row)) {
        open_row(row, true);
      } else if (row_can_open(row) && e.code == key::right) {
        set_current(row + 1);
      }
      e.clear();
      return;
    }
    if (e.is_key(key::left) || e.is_char(U'-')) {
      if (row_can_open(row) && row_is_open(row)) {
        open_row(row, false);
      } else if (e.code == key::left && row_parent(row) != none) {
        set_current(row_parent(row));
      }
      e.clear();
      return;
    }
  }
  list_box::handle_event(e);
}

MICROVIEW_INLINE std::size_t tree_view::next_shown(std::size_t i) const noexcept {
  if (nodes_.get()[i].open || !has_children(i)) {
    return i + 1;
  }
  std::size_t j = i + 1;
  while (j < nodes_.get().size() && nodes_.get()[j].depth > nodes_.get()[i].depth) {
    ++j;
  }
  return j;
}

MICROVIEW_INLINE MICROVIEW_IMPL(tree_view)

} // namespace microview
