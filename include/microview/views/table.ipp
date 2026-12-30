// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "table.hpp"

#include <reloco/array.hpp>

namespace microview {

MICROVIEW_INLINE void table_view::set_row_count(std::size_t rows) const noexcept {
  rows_.set(rows);
  set_current(row_.get(), col_.get());
  sync_bar();
  invalidate();
}

MICROVIEW_INLINE int table_view::column_x(std::size_t column) const noexcept {
  int x = -left_.get();
  for (std::size_t i = 0; i < column && i < columns_.size(); ++i) {
    x += columns_[i].width + 1; // the column, then its dividing line
  }
  return x;
}

MICROVIEW_INLINE void table_view::set_current(std::size_t row, std::size_t column) const noexcept {
  const std::size_t old_row = row_.get();
  const std::size_t old_col = col_.get();
  const std::size_t old_top = top_.get();
  const int old_left = left_.get();
  row_.set(rows_.get() == 0 ? 0 : (row < rows_.get() ? row : rows_.get() - 1));
  col_.set(columns_.empty() ? 0 : (column < columns_.size() ? column : columns_.size() - 1));
  const std::size_t visible = body_rows() > 0 ? to_size(body_rows()) : 1;
  if (row_.get() < top_.get()) {
    top_.set(row_.get());
  } else if (row_.get() >= reloco::saturating_sum(top_.get(), visible)) {
    top_.set(row_.get() - visible + 1);
  }
  if (!columns_.empty()) {
    const int start = column_x(col_.get()) + left_.get(); // from the table's left edge
    const int width = columns_[col_.get()].width;
    if (start < left_.get() || width >= size().width) {
      left_.set(start);
    } else if (start + width > left_.get() + size().width) {
      left_.set(start + width - size().width);
    }
  }
  if (row_.get() != old_row || col_.get() != old_col || top_.get() != old_top || left_.get() != old_left) {
    invalidate();
    sync_bar();
  }
  link_.show_rows(top_.get(), visible); // a model that loads lazily loads the rows coming into sight
}

MICROVIEW_INLINE void table_view::sync_bar() const noexcept {
  if (const reloco::optional<const scroll_bar &> bar = attached_scroll_bar()) {
    bar->set_params(reloco::checked_cast<int>(row_.get()).unwrap_or(0), 0,
                    reloco::checked_cast<int>(rows_.get() > 0 ? rows_.get() - 1 : 0).unwrap_or(0), body_rows());
  }
}

MICROVIEW_INLINE int table_view::model_cell_indent(std::size_t /*row*/, std::size_t /*column*/) const noexcept {
  return 0;
}

MICROVIEW_INLINE void table_view::draw_model_indent(canvas & /*area*/, std::size_t /*row*/,
                                                    std::size_t /*column*/, const style & /*st*/) const noexcept {}

MICROVIEW_INLINE void table_view::draw_cell(canvas &c, std::size_t row, std::size_t col, int x,
                                            const style &st) const noexcept {
  const auto cell_ref = cell_.borrow_mut();
  // Copied: drawing a model's cell calls virtual functions, which may change this view.
  const int width = columns_[col].width;
  const text_align align = columns_[col].align;
  const reloco::optional<const cell_painter &> painter = columns_[col].painter;
  const int pad = width > 2 ? 1 : 0;
  const int inner = width - 2 * pad;
  if ((!(*cell_ref) && !link_.model()) || inner <= 0) {
    return;
  }
  if (const reloco::optional<const item_model &> m = link_.model()) {
    canvas area = c.sub({x + pad, 0, inner, 1});
    const int indent = model_cell_indent(row, col);
    if (indent > 0) {
      canvas indent_area = area.sub({0, 0, indent < inner ? indent : inner, 1});
      draw_model_indent(indent_area, row, col, st);
    }
    if (indent >= inner) {
      return;
    }
    canvas rest = area.sub({indent, 0, inner - indent, 1});
    const painted_cell cell{*m, m->index(row, col, {}), st, align};
    if (painter) {
      painter->paint(rest, cell);
    } else {
      paint_cell_text(rest, cell, st);
    }
    return;
  }
  detail::cell_text text;
  (*cell_ref)(row, col, text.as_sink());
  const int w = text_width(text.view());
  int start = 0;
  if (w < inner && align == text_align::right) {
    start = inner - w;
  } else if (w < inner && align == text_align::center) {
    start = (inner - w) / 2;
  }
  canvas area = c.sub({x + pad, 0, inner, 1});
  (void)area.text({start, 0}, text.view(), st);
}

MICROVIEW_INLINE void table_view::draw_header(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &st = t.status;
  canvas head = c.sub({0, 0, size().width, 1});
  head.fill(head.bounds(), U' ', st);
  for (std::size_t i = 0; i < columns_.size(); ++i) {
    const table_column &column = columns_[i];
    const int x = column_x(i);
    const int pad = column.width > 2 ? 1 : 0;
    const bool marked = sorted_.get() && sort_column_.get() == i && column.width >= 3;
    const int room = column.width - 2 * pad - (marked ? 2 : 0);
    if (room > 0) {
      canvas title = head.sub({x + pad, 0, room, 1});
      if (const reloco::optional<const item_model &> m = link_.model(); m && column.title.empty()) {
        detail::cell_text text;
        const result<item_value> h = m->header_data(i, orientation::horizontal, item_role::display);
        if (h && write_value(*h, text.as_sink())) {
          (void)title.text({0, 0}, text.view(), st);
        }
      } else {
        (void)title.text({0, 0}, column.title, st);
      }
    }
    if (marked) {
      (void)head.put({x + column.width - 1 - pad, 0}, ascending_.get() ? U'▲' : U'▼', st);
    }
    (void)head.put({x + column.width, 0}, U'│', st);
  }
}

MICROVIEW_INLINE void table_view::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const bool has_focus = focused();
  draw_header(c);
  for (int y = 0; y < body_rows(); ++y) {
    const std::size_t r = reloco::saturating_sum(top_.get(), to_size(y));
    const bool is_current = r == row_.get() && r < rows_.get();
    const style &row_style =
        is_current ? (has_focus ? t.list_focused : t.list_selected) : (r < rows_.get() && marked(r) ? t.selection : t.list);
    canvas line = c.sub({0, y + 1, size().width, 1});
    line.fill(line.bounds(), U' ', row_style);
    if (r >= rows_.get()) {
      continue;
    }
    for (std::size_t i = 0; i < columns_.size(); ++i) {
      const int x = column_x(i);
      if (x >= size().width) {
        break;
      }
      const bool current_cell = is_current && i == col_.get() && has_focus && columns_.size() > 1;
      const style &st = current_cell ? t.selection : row_style;
      if (current_cell) {
        line.fill({x, 0, columns_[i].width, 1}, U' ', st);
      }
      draw_cell(line, r, i, x, st);
      (void)line.put({x + columns_[i].width, 0}, U'│', row_style);
    }
  }
}

MICROVIEW_INLINE reloco::optional<std::size_t> table_view::edge_at(int x) const noexcept {
  for (std::size_t i = 0; i < columns_.size(); ++i) {
    if (column_x(i) + columns_[i].width == x) {
      return i;
    }
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE reloco::optional<std::size_t> table_view::column_at(int x) const noexcept {
  for (std::size_t i = 0; i < columns_.size(); ++i) {
    const int start = column_x(i);
    if (x >= start && x < start + columns_[i].width) {
      return i;
    }
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE void table_view::sort_by(std::size_t column) const noexcept {
  const auto sort_ref = sort_.borrow_mut();
  if (column >= columns_.size() || !columns_[column].sortable) {
    return;
  }
  ascending_.set(sorted_.get() && sort_column_.get() == column ? !ascending_.get() : true);
  sort_column_.set(column);
  sorted_.set(true);
  invalidate();
  if ((*sort_ref)) {
    (*sort_ref)(column, ascending_.get());
  } else if (const reloco::optional<const item_model &> m = link_.model()) {
    (void)m->sort(column, ascending_.get()); // a model that keeps its order says so; the indicator still shows the request
  }
}

MICROVIEW_INLINE void table_view::handle_mouse(event &e) const noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    set_current(e.button == mouse_button::wheel_up ? (row_.get() > 3 ? row_.get() - 3 : 0) : row_.get() + 3, col_.get());
    e.clear();
    return;
  }
  if (resizing_active_.get()) {
    if (e.action == mouse_action::release) {
      resizing_active_.set(false);
    } else if (resizing_.get() < columns_.size()) {
      table_column &column = columns_[resizing_.get()];
      const int width = e.pos.x - column_x(resizing_.get());
      const int least = column.min_width > 0 ? column.min_width : 1;
      if ((width > least ? width : least) != column.width) {
        column.width = width > least ? width : least;
        invalidate();
      }
    }
    e.clear();
    return;
  }
  if (e.button != mouse_button::left || e.action == mouse_action::release) {
    return;
  }
  if (e.pos.y == 0) { // the header
    if (e.action == mouse_action::press) {
      if (const reloco::optional<std::size_t> edge = edge_at(e.pos.x); edge.has_value()) {
        resizing_.set(*edge);
        resizing_active_.set(true);
      } else if (const reloco::optional<std::size_t> col = column_at(e.pos.x); col.has_value()) {
        sort_by(*col);
      }
    }
    e.clear();
    return;
  }
  const std::size_t r = reloco::saturating_sum(top_.get(), to_size(e.pos.y - 1));
  if (e.pos.y < 0 || e.pos.y > body_rows() || r >= rows_.get()) {
    e.clear();
    return;
  }
  const reloco::optional<std::size_t> col = column_at(e.pos.x);
  set_current(r, col.has_value() ? *col : col_.get());
  if (multiple_selection()) {
    if (e.action == mouse_action::move || has(e.mods, modifiers::shift)) {
      mark_range(anchor_.get(), r);
    } else if (has(e.mods, modifiers::ctrl)) {
      set_marked(r, !marked(r));
      anchor_.set(r);
    } else {
      mark_range(r, r);
      anchor_.set(r);
    }
  }
  if (e.action == mouse_action::press && e.clicks == 2 && edit_current()) {
    e.clear();
    return;
  }
  if (e.action == mouse_action::press && e.clicks == 2 && select_command_.get() != 0) {
    e = event::make_command(select_command_.get());
    return;
  }
  if (e.action == mouse_action::press && e.clicks == 1 && col.has_value() && columns_[*col].painter) {
    (void)activate_current(); // a click on a check box toggles it
  }
  e.clear();
}

MICROVIEW_INLINE bool table_view::handle_key(const event &e) const noexcept {
  if (multiple_selection() && e.mods == modifiers::shift && e.code != key::character) {
    // Shift with a movement key: move as without, then select from the anchor to the new row.
    event plain = e;
    plain.mods = modifiers::none;
    const std::size_t anchor = anchor_.get();
    if (!handle_key(plain)) {
      return false;
    }
    anchor_.set(anchor);
    mark_range(anchor_.get(), row_.get());
    return true;
  }
  const std::size_t page = body_rows() > 1 ? to_size(body_rows() - 1) : 1;
  const bool ctrl = e.mods == modifiers::ctrl;
  if (e.mods != modifiers::none && !ctrl) {
    return false;
  }
  if (e.code == key::up) {
    set_current(row_.get() > 0 ? row_.get() - 1 : 0, col_.get());
    return !ctrl;
  } else if (e.code == key::down) {
    set_current(row_.get() + 1, col_.get());
    return !ctrl;
  } else if (e.code == key::page_up) {
    set_current(row_.get() > page ? row_.get() - page : 0, col_.get());
    return !ctrl;
  } else if (e.code == key::page_down) {
    set_current(row_.get() + page, col_.get());
    return !ctrl;
  } else if (e.code == key::home) {
    set_current(ctrl ? 0 : row_.get(), ctrl ? col_.get() : 0);
    return true;
  } else if (e.code == key::end) {
    set_current(ctrl ? (rows_.get() > 0 ? rows_.get() - 1 : 0) : row_.get(), ctrl ? col_.get() : columns_.size());
    return true;
  } else if (e.code == key::left) {
    set_current(row_.get(), col_.get() > 0 ? col_.get() - 1 : 0);
    return !ctrl;
  } else if (e.code == key::right) {
    set_current(row_.get(), col_.get() + 1);
    return !ctrl;
  } else {
    return false;
  }
}

MICROVIEW_INLINE void table_view::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    handle_mouse(e);
    return;
  }
  if (e.kind != event_kind::key && !e.is_command(commands::select_all)) {
    return;
  }
  if ((e.is_key(key::f2) || e.is_key(key::enter)) && edit_current()) {
    e.clear();
    return;
  }
  if (e.is_char(U' ') && activate_current()) {
    e.clear();
    return;
  }
  if (multiple_selection() && (e.is_char(U' ') || e.is_char(U' ', modifiers::ctrl))) {
    set_marked(row_.get(), !marked(row_.get()));
    anchor_.set(row_.get());
    e.clear();
    return;
  }
  if (multiple_selection() && (e.is_char(U'a', modifiers::ctrl) || e.is_command(commands::select_all))) {
    mark_range(0, rows_.get() > 0 ? rows_.get() - 1 : 0);
    e.clear();
    return;
  }
  if (e.is_key(key::enter) && select_command_.get() != 0 && rows_.get() > 0) {
    e = event::make_command(select_command_.get());
    return;
  }
  if (handle_key(e)) {
    if (e.mods == modifiers::none) {
      anchor_.set(row_.get()); // a plain move: a Shift selection starts here
    }
    e.clear();
  }
}

MICROVIEW_INLINE void table_view::describe(description &d) const noexcept {
  d.add("table");
  if (row_count() > 0) {
    d.add("row");
    d.add_position(current_row() + 1, row_count());
  }
}

MICROVIEW_INLINE bool table_view::edit_current() const noexcept {
  const reloco::optional<const item_model &> m = link_.model();
  if (!m || row_.get() >= rows_.get() || col_.get() >= columns_.size() || row_.get() < top_.get()) {
    return false;
  }
  const model_index at = m->index(row_.get(), col_.get(), {});
  if (!m->flags(at).contains(item_flag::editable)) {
    return false;
  }
  detail::cell_text text;
  if (!m->write_text(at, text.as_sink(), item_role::edit)) {
    (void)m->write_text(at, text.as_sink(), item_role::display); // no edit value: start from what shows
  }
  const int width = columns_[col_.get()].width;
  const int indent = model_cell_indent(row_.get(), col_.get());
  const int pad = width > 2 ? 1 : 0;
  const int skip = indent > 0 ? pad + indent : 0; // the outline marks stay in sight
  const rect cell{column_x(col_.get()) + skip, 1 + to_int(row_.get() - top_.get()), width - skip > 1 ? width - skip : 1, 1};
  edit_key_.set(m->key(at));
  edit_column_.set(col_.get());
  // the editor reads only where the table is, and its host.
  return editor_.open(*this, cell, text.view(), [this](command_id c) noexcept { finish_edit(c); });
}

MICROVIEW_INLINE void table_view::finish_edit(command_id c) const noexcept {
  const reloco::optional<const item_model &> m = link_.model();
  if (c != commands::ok || !m) {
    return;
  }
  const model_index first = m->find(edit_key_.get(), {});
  const model_index at = first.valid() ? m->index(first.row(), edit_column_.get(), {}) : model_index{};
  if (!at.valid()) {
    last_edit_.set(reloco::unexpected(error::not_found)); // the row went while it was edited
    return;
  }
  // The editor's text, lent: the model copies what it keeps.
  const auto edited = editor_.text();
  // The value the cell has gives the kind; its borrow of the model ends before the model is written.
  result<item_value> value = [&]() noexcept {
    const result<item_ref> like = m->data(at, item_role::edit);
    const item_value none{};
    return value_from_text(like ? **like : none, *edited);
  }();
  if (!value) {
    last_edit_.set(reloco::unexpected(value.error()));
    return;
  }
  last_edit_.set(m->set_data(at, std::move(*value), item_role::edit));
  invalidate();
}

MICROVIEW_INLINE bool table_view::marked(std::size_t row) const noexcept {
  const reloco::optional<const item_model &> m = link_.model();
  return m && selection_.get() && selection_.get()->contains_row(*m, row);
}

MICROVIEW_INLINE void table_view::set_marked(std::size_t row, bool m) const noexcept {
  if (const reloco::optional<const item_model &> model = link_.model(); model && selection_.get()) {
    (void)selection_.get()->set_row(*model, row, m); // no room for the key: the row stays as it was, which shows
    invalidate();
  }
}

MICROVIEW_INLINE void table_view::mark_range(std::size_t from, std::size_t to, bool only) const noexcept {
  if (const reloco::optional<const item_model &> m = link_.model(); m && selection_.get()) {
    (void)selection_.get()->set_rows(*m, from, to, only); // no room: as many as fitted, which shows
    invalidate();
  }
}

MICROVIEW_INLINE bool table_view::activate_current() const noexcept {
  const reloco::optional<const item_model &> m = link_.model();
  if (!m || row_.get() >= rows_.get() || col_.get() >= columns_.size()) {
    return false;
  }
  const model_index at = m->index(row_.get(), col_.get(), {});
  if (const reloco::optional<const cell_painter &> painter = columns_[col_.get()].painter) {
    return painter->activate(*m, at);
  }
  return toggle_checked(*m, at).has_value();
}

MICROVIEW_INLINE table_view::~table_view() {
  editor_.close();
  if (const reloco::optional<const scroll_bar &> bar = attached_scroll_bar()) {
    bar_.set(nullptr);
    bar->clear_client();
  }
}

MICROVIEW_INLINE void table_view::set_model(const item_model &model) const noexcept {
  editor_.close();
  link_.follow(model);
  set_row_count(link_.rows());
}

MICROVIEW_INLINE void table_view::clear_model() const noexcept {
  editor_.close();
  link_.drop();
  set_row_count(0);
}

MICROVIEW_INLINE reloco::optional<std::size_t> table_view::model_current_row() const noexcept {
  return rows_.get() == 0 ? reloco::optional<std::size_t>{} : reloco::optional<std::size_t>(row_.get());
}

MICROVIEW_INLINE void table_view::model_rows_changed(reloco::optional<std::size_t> current) const noexcept {
  rows_.set(link_.rows());
  set_current(current.value_or(row_.get()), col_.get()); // a row that went: the cursor stays where it was, clamped
  sync_bar();
  invalidate();
}

MICROVIEW_INLINE void table_view::model_values_changed() const noexcept { invalidate(); }

MICROVIEW_INLINE void table_view::model_detached() const noexcept {
  editor_.close();
  set_row_count(0);
}

MICROVIEW_INLINE void table_view::scroll_bar_gone(const scroll_bar &bar) const noexcept {
  if (bar_.get().get() == &bar) {
    bar_.set(nullptr);
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(table_view)

} // namespace microview
