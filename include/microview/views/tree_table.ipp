// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "tree_table.hpp"

#include <reloco/inline_string.hpp>

namespace microview {

namespace detail::tree_rows_text {

// Appends what fits of @p part to @p into.
inline void append_cut(reloco::inline_string<64> &into, string_view part) noexcept {
  const std::size_t room = into.capacity() - into.size();
  (void)into.try_append(part.substr(0, room < part.size() ? room : part.size())); // fits: cannot fail
}

} // namespace detail::tree_rows_text

MICROVIEW_INLINE tree_table::tree_table(rect bounds, reloco::span<table_column> columns,
                                        reloco::span<tree_node> nodes) noexcept
    : table_view(bounds, columns), nodes_(nodes) {
  table_view::on_cell(
      [this](std::size_t row, std::size_t column, const reloco::sink &out) noexcept { write_cell(row, column, out); });
  sync_rows();
}

MICROVIEW_INLINE tree_table::~tree_table() {
  table_view::clear_model(); // before outline_ goes: the table stops listening to it
}

MICROVIEW_INLINE void tree_table::set_model(const item_model &tree) const noexcept {
  outline_.set_source(tree);
  table_view::set_model(outline_);
}

MICROVIEW_INLINE void tree_table::clear_model() const noexcept {
  table_view::clear_model();
  outline_.clear_source();
  sync_rows();
  set_current(0, current_column());
  invalidate();
}

MICROVIEW_INLINE void tree_table::set_nodes(reloco::span<tree_node> nodes) const noexcept {
  nodes_.set(nodes);
  sync_rows();
  set_current(0, current_column());
  invalidate();
}

MICROVIEW_INLINE std::size_t tree_table::next_shown(std::size_t i) const noexcept {
  if (nodes_.get()[i].open || !has_children(i)) {
    return i + 1;
  }
  std::size_t j = i + 1;
  while (j < nodes_.get().size() && nodes_.get()[j].depth > nodes_.get()[i].depth) {
    ++j;
  }
  return j;
}

MICROVIEW_INLINE std::size_t tree_table::node_at(std::size_t row) const noexcept {
  std::size_t node = 0;
  for (std::size_t r = 0; node < nodes_.get().size() && r < row; ++r) {
    node = next_shown(node);
  }
  return node < nodes_.get().size() ? node : none;
}

MICROVIEW_INLINE std::size_t tree_table::row_of(std::size_t node) const noexcept {
  std::size_t r = 0;
  for (std::size_t i = 0; i < nodes_.get().size(); i = next_shown(i), ++r) {
    if (i == node) {
      return r;
    }
  }
  return none;
}

MICROVIEW_INLINE std::size_t tree_table::parent_of(std::size_t i) const noexcept {
  if (i >= nodes_.get().size()) {
    return none;
  }
  for (std::size_t j = i; j > 0; --j) {
    if (nodes_.get()[j - 1].depth < nodes_.get()[i].depth) {
      return j - 1;
    }
  }
  return none;
}

MICROVIEW_INLINE void tree_table::sync_rows() const noexcept {
  std::size_t n = 0;
  for (std::size_t i = 0; i < nodes_.get().size(); i = next_shown(i)) {
    ++n;
  }
  set_row_count(n);
}

MICROVIEW_INLINE void tree_table::set_open(std::size_t i, bool open) const noexcept {
  if (i >= nodes_.get().size() || nodes_.get()[i].open == open) {
    return;
  }
  const std::size_t keep = current_node();
  nodes_.get()[i].open = open;
  sync_rows();
  const std::size_t row = row_of(keep);
  set_current(row != none ? row : row_of(i), current_column());
  invalidate();
}

MICROVIEW_INLINE int tree_table::row_depth(std::size_t row) const noexcept {
  if (showing_model()) {
    const int d = to_int(outline_.depth(row));
    return d < 255 ? d : 255;
  }
  const std::size_t n = node_at(row);
  return n == none ? 0 : nodes_.get()[n].depth;
}

MICROVIEW_INLINE bool tree_table::row_can_open(std::size_t row) const noexcept {
  if (showing_model()) {
    return outline_.can_open(row);
  }
  const std::size_t n = node_at(row);
  return n != none && has_children(n);
}

MICROVIEW_INLINE bool tree_table::row_is_open(std::size_t row) const noexcept {
  if (showing_model()) {
    return outline_.is_open(row);
  }
  const std::size_t n = node_at(row);
  return n != none && nodes_.get()[n].open;
}

MICROVIEW_INLINE std::size_t tree_table::row_parent(std::size_t row) const noexcept {
  if (showing_model()) {
    return outline_.parent_row(row);
  }
  const std::size_t up = parent_of(node_at(row));
  return up == none ? none : row_of(up);
}

MICROVIEW_INLINE void tree_table::open_row(std::size_t row, bool open) const noexcept {
  if (!showing_model()) {
    set_open(node_at(row), open);
    return;
  }
  // The table keeps its row on the same node by key; a node that closing hides leaves it for the closed one.
  bool inside = false;
  for (std::size_t up = outline_.parent_row(current_row()); up != none && !inside; up = outline_.parent_row(up)) {
    inside = up == row;
  }
  if (open) {
    // A model that cannot load the rows, or no room for them: the row stays closed, which shows it.
    (void)outline_.open(row);
  } else {
    outline_.close(row);
  }
  if (inside) {
    set_current(row, current_column());
  }
}

MICROVIEW_INLINE int tree_table::model_cell_indent(std::size_t row, std::size_t column) const noexcept {
  return column == 0 ? 2 * row_depth(row) + 2 : 0; // the depth, then the marker and a space
}

MICROVIEW_INLINE void tree_table::draw_model_indent(canvas &area, std::size_t row, std::size_t /*column*/,
                                                    const style &st) const noexcept {
  if (row_can_open(row)) {
    (void)area.text({2 * row_depth(row), 0}, row_is_open(row) ? "▾" : "▸", st);
  }
}

MICROVIEW_INLINE void tree_table::write_cell(std::size_t row, std::size_t column, const reloco::sink &out) const noexcept {
  const auto node_cell = node_cell_.borrow_mut();
  const std::size_t node = node_at(row);
  if (node == none) {
    return;
  }
  if (column == 0) {
    for (std::uint8_t d = 0; d < nodes_.get()[node].depth; ++d) {
      out.write("  ");
    }
    out.write(!has_children(node) ? "  " : (nodes_.get()[node].open ? "▾ " : "▸ "));
    if (!(*node_cell)) {
      out.write(nodes_.get()[node].text);
      return;
    }
  }
  if ((*node_cell)) {
    (*node_cell)(node, column, out);
  }
}

MICROVIEW_INLINE bool tree_table::handle_tree_event(const event &e) const noexcept {
  const std::size_t row = current_row();
  if (e.kind == event_kind::mouse) {
    if (e.action != mouse_action::press || e.button != mouse_button::left || e.pos.y < 1) {
      return false;
    }
    const std::size_t clicked = reloco::saturating_sum(top_row(), to_size(e.pos.y - 1));
    if (clicked >= row_count() || !row_can_open(clicked)) {
      return false;
    }
    const reloco::span<table_column> cols = columns();
    const int pad = !cols.empty() && cols[0].width > 2 ? 1 : 0; // as the table pads its cells
    const int marker = column_x(0) + pad + 2 * row_depth(clicked);
    if (e.pos.x < marker || e.pos.x > marker + 1) {
      return false;
    }
    open_row(clicked, !row_is_open(clicked));
    return true;
  }
  if (row >= row_count() || e.kind != event_kind::key || e.mods != modifiers::none) {
    return false;
  }
  if (e.is_char(U'+') || e.is_char(U'-')) {
    open_row(row, e.is_char(U'+'));
    return true;
  }
  if (current_column() != 0) {
    return false;
  }
  if (e.is_key(key::right) && row_can_open(row) && !row_is_open(row)) {
    open_row(row, true);
    return true;
  }
  if (e.is_key(key::left)) {
    if (row_can_open(row) && row_is_open(row)) {
      open_row(row, false);
      return true;
    }
    if (const std::size_t up = row_parent(row); up != none) {
      set_current(up, 0);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void tree_table::handle_event(event &e) const noexcept {
  if (handle_tree_event(e)) {
    e.clear();
    return;
  }
  table_view::handle_event(e);
}

MICROVIEW_INLINE void tree_table::describe(description &d) const noexcept {
  d.add("tree table");
  const std::size_t row = current_row();
  if (row >= row_count()) {
    return;
  }
  if (const reloco::optional<const item_model &> m = model(); m && showing_model()) {
    reloco::inline_string<64> text; // longer text is cut: a description names the row, it need not spell it out
    (void)m->write_text(m->index(row, 0, {}), reloco::sink::to<&detail::tree_rows_text::append_cut>(text),
                        item_role::display); // a value it cannot write: no name
    d.add(text.view());
  } else if (const std::size_t n = node_at(row); n != none) {
    d.add(nodes_.get()[n].text);
  }
  if (row_can_open(row)) {
    d.add(row_is_open(row) ? "open" : "closed");
  }
  d.add("level");
  d.add_number(row_depth(row) + 1);
  d.add("row");
  d.add_position(row + 1, row_count());
}

MICROVIEW_INLINE MICROVIEW_IMPL(tree_table)

} // namespace microview
