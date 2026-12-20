// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "table.hpp"

#include <reloco/array.hpp>

namespace microview {

MICROVIEW_INLINE void table_view::set_row_count(std::size_t rows) noexcept {
  rows_ = rows;
  set_current(row_, col_);
  sync_bar();
  invalidate();
}

MICROVIEW_INLINE int table_view::column_x(std::size_t column) const noexcept {
  int x = -left_;
  for (std::size_t i = 0; i < column && i < columns_.size(); ++i) {
    x += columns_[i].width + 1; // the column, then its dividing line
  }
  return x;
}

MICROVIEW_INLINE void table_view::set_current(std::size_t row, std::size_t column) noexcept {
  const std::size_t old_row = row_;
  const std::size_t old_col = col_;
  const std::size_t old_top = top_;
  const int old_left = left_;
  row_ = rows_ == 0 ? 0 : (row < rows_ ? row : rows_ - 1);
  col_ = columns_.empty() ? 0 : (column < columns_.size() ? column : columns_.size() - 1);
  const std::size_t visible = body_rows() > 0 ? to_size(body_rows()) : 1;
  if (row_ < top_) {
    top_ = row_;
  } else if (row_ >= top_ + visible) {
    top_ = row_ - visible + 1;
  }
  if (!columns_.empty()) {
    const int start = column_x(col_) + left_; // from the table's left edge
    const int width = columns_[col_].width;
    if (start < left_ || width >= size().width) {
      left_ = start;
    } else if (start + width > left_ + size().width) {
      left_ = start + width - size().width;
    }
  }
  if (row_ != old_row || col_ != old_col || top_ != old_top || left_ != old_left) {
    invalidate();
    sync_bar();
  }
  link_.show_rows(top_, visible); // a model that loads lazily loads the rows coming into sight
}

MICROVIEW_INLINE void table_view::sync_bar() noexcept {
  if (const reloco::optional<scroll_bar &> bar = attached_scroll_bar()) {
    bar->set_params(reloco::checked_cast<int>(row_).unwrap_or(0), 0,
                    reloco::checked_cast<int>(rows_ > 0 ? rows_ - 1 : 0).unwrap_or(0), body_rows());
  }
}

MICROVIEW_INLINE int table_view::model_cell_indent(std::size_t /*row*/, std::size_t /*column*/) const noexcept {
  return 0;
}

MICROVIEW_INLINE void table_view::draw_model_indent(const canvas & /*area*/, std::size_t /*row*/,
                                                    std::size_t /*column*/, const style & /*st*/) noexcept {}

MICROVIEW_INLINE void table_view::draw_cell(const canvas &c, std::size_t row, std::size_t col, int x,
                                            const style &st) noexcept {
  // Copied: drawing a model's cell calls virtual functions, which may change this view.
  const int width = columns_[col].width;
  const text_align align = columns_[col].align;
  const reloco::optional<cell_painter &> painter = columns_[col].painter;
  const int pad = width > 2 ? 1 : 0;
  const int inner = width - 2 * pad;
  if ((!cell_ && !link_.model()) || inner <= 0) {
    return;
  }
  if (const reloco::optional<item_model &> m = link_.model()) {
    const canvas area = c.sub({x + pad, 0, inner, 1});
    const int indent = model_cell_indent(row, col);
    if (indent > 0) {
      draw_model_indent(area.sub({0, 0, indent < inner ? indent : inner, 1}), row, col, st);
    }
    if (indent >= inner) {
      return;
    }
    const canvas rest = area.sub({indent, 0, inner - indent, 1});
    const painted_cell cell{*m, m->index(row, col, {}), st, align};
    if (painter) {
      painter->paint(rest, cell);
    } else {
      paint_cell_text(rest, cell, st);
    }
    return;
  }
  detail::cell_text text;
  cell_(row, col, text.as_sink());
  const int w = text_width(text.view());
  int start = 0;
  if (w < inner && align == text_align::right) {
    start = inner - w;
  } else if (w < inner && align == text_align::center) {
    start = (inner - w) / 2;
  }
  const canvas area = c.sub({x + pad, 0, inner, 1});
  (void)area.text({start, 0}, text.view(), st);
}

MICROVIEW_INLINE void table_view::draw_header(const canvas &c) noexcept {
  const theme &t = c.colors();
  const style &st = t.status;
  const canvas head = c.sub({0, 0, size().width, 1});
  head.fill(head.bounds(), U' ', st);
  for (std::size_t i = 0; i < columns_.size(); ++i) {
    const table_column &column = columns_[i];
    const int x = column_x(i);
    const int pad = column.width > 2 ? 1 : 0;
    const bool marked = sorted_ && sort_column_ == i && column.width >= 3;
    const int room = column.width - 2 * pad - (marked ? 2 : 0);
    if (room > 0) {
      const canvas title = head.sub({x + pad, 0, room, 1});
      if (const reloco::optional<item_model &> m = link_.model(); m && column.title.empty()) {
        detail::cell_text text;
        const result<reloco::any> h = m->header_data(i, orientation::horizontal, item_role::display);
        if (h && write_value(*h, text.as_sink())) {
          (void)title.text({0, 0}, text.view(), st);
        }
      } else {
        (void)title.text({0, 0}, column.title, st);
      }
    }
    if (marked) {
      (void)head.put({x + column.width - 1 - pad, 0}, ascending_ ? U'▲' : U'▼', st);
    }
    (void)head.put({x + column.width, 0}, U'│', st);
  }
}

MICROVIEW_INLINE void table_view::draw(canvas &c) noexcept {
  const theme &t = c.colors();
  const bool has_focus = focused();
  draw_header(c);
  for (int y = 0; y < body_rows(); ++y) {
    const std::size_t r = top_ + to_size(y);
    const bool is_current = r == row_ && r < rows_;
    const style &row_style =
        is_current ? (has_focus ? t.list_focused : t.list_selected) : (r < rows_ && marked(r) ? t.selection : t.list);
    const canvas line = c.sub({0, y + 1, size().width, 1});
    line.fill(line.bounds(), U' ', row_style);
    if (r >= rows_) {
      continue;
    }
    for (std::size_t i = 0; i < columns_.size(); ++i) {
      const int x = column_x(i);
      if (x >= size().width) {
        break;
      }
      const bool current_cell = is_current && i == col_ && has_focus && columns_.size() > 1;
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

MICROVIEW_INLINE void table_view::sort_by(std::size_t column) noexcept {
  if (column >= columns_.size() || !columns_[column].sortable) {
    return;
  }
  ascending_ = sorted_ && sort_column_ == column ? !ascending_ : true;
  sort_column_ = column;
  sorted_ = true;
  invalidate();
  if (sort_) {
    sort_(column, ascending_);
  } else if (const reloco::optional<item_model &> m = link_.model()) {
    (void)m->sort(column, ascending_); // a model that keeps its order says so; the indicator still shows the request
  }
}

MICROVIEW_INLINE void table_view::handle_mouse(event &e) noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    set_current(e.button == mouse_button::wheel_up ? (row_ > 3 ? row_ - 3 : 0) : row_ + 3, col_);
    e.clear();
    return;
  }
  if (resizing_active_) {
    if (e.action == mouse_action::release) {
      resizing_active_ = false;
    } else if (resizing_ < columns_.size()) {
      table_column &column = columns_[resizing_];
      const int width = e.pos.x - column_x(resizing_);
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
        resizing_ = *edge;
        resizing_active_ = true;
      } else if (const reloco::optional<std::size_t> col = column_at(e.pos.x); col.has_value()) {
        sort_by(*col);
      }
    }
    e.clear();
    return;
  }
  const std::size_t r = top_ + to_size(e.pos.y - 1);
  if (e.pos.y < 0 || e.pos.y > body_rows() || r >= rows_) {
    e.clear();
    return;
  }
  const reloco::optional<std::size_t> col = column_at(e.pos.x);
  set_current(r, col.has_value() ? *col : col_);
  if (multiple_selection()) {
    if (e.action == mouse_action::move || has(e.mods, modifiers::shift)) {
      mark_range(anchor_, r);
    } else if (has(e.mods, modifiers::ctrl)) {
      set_marked(r, !marked(r));
      anchor_ = r;
    } else {
      mark_range(r, r);
      anchor_ = r;
    }
  }
  if (e.action == mouse_action::press && e.clicks == 2 && edit_current()) {
    e.clear();
    return;
  }
  if (e.action == mouse_action::press && e.clicks == 2 && select_command_ != 0) {
    e = event::make_command(select_command_);
    return;
  }
  if (e.action == mouse_action::press && e.clicks == 1 && col.has_value() && columns_[*col].painter) {
    (void)activate_current(); // a click on a check box toggles it
  }
  e.clear();
}

MICROVIEW_INLINE bool table_view::handle_key(const event &e) noexcept {
  if (multiple_selection() && e.mods == modifiers::shift && e.code != key::character) {
    // Shift with a movement key: move as without, then select from the anchor to the new row.
    event plain = e;
    plain.mods = modifiers::none;
    const std::size_t anchor = anchor_;
    if (!handle_key(plain)) {
      return false;
    }
    anchor_ = anchor;
    mark_range(anchor_, row_);
    return true;
  }
  const std::size_t page = body_rows() > 1 ? to_size(body_rows() - 1) : 1;
  const bool ctrl = e.mods == modifiers::ctrl;
  if (e.mods != modifiers::none && !ctrl) {
    return false;
  }
  if (e.code == key::up) {
    set_current(row_ > 0 ? row_ - 1 : 0, col_);
    return !ctrl;
  } else if (e.code == key::down) {
    set_current(row_ + 1, col_);
    return !ctrl;
  } else if (e.code == key::page_up) {
    set_current(row_ > page ? row_ - page : 0, col_);
    return !ctrl;
  } else if (e.code == key::page_down) {
    set_current(row_ + page, col_);
    return !ctrl;
  } else if (e.code == key::home) {
    set_current(ctrl ? 0 : row_, ctrl ? col_ : 0);
    return true;
  } else if (e.code == key::end) {
    set_current(ctrl ? (rows_ > 0 ? rows_ - 1 : 0) : row_, ctrl ? col_ : columns_.size());
    return true;
  } else if (e.code == key::left) {
    set_current(row_, col_ > 0 ? col_ - 1 : 0);
    return !ctrl;
  } else if (e.code == key::right) {
    set_current(row_, col_ + 1);
    return !ctrl;
  } else {
    return false;
  }
}

MICROVIEW_INLINE void table_view::handle_event(event &e) noexcept {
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
    set_marked(row_, !marked(row_));
    anchor_ = row_;
    e.clear();
    return;
  }
  if (multiple_selection() && (e.is_char(U'a', modifiers::ctrl) || e.is_command(commands::select_all))) {
    mark_range(0, rows_ > 0 ? rows_ - 1 : 0);
    e.clear();
    return;
  }
  if (e.is_key(key::enter) && select_command_ != 0 && rows_ > 0) {
    e = event::make_command(select_command_);
    return;
  }
  if (handle_key(e)) {
    if (e.mods == modifiers::none) {
      anchor_ = row_; // a plain move: a Shift selection starts here
    }
    e.clear();
  }
}

MICROVIEW_INLINE void table_view::describe(description &d) noexcept {
  d.add("table");
  if (row_count() > 0) {
    d.add("row");
    d.add_position(current_row() + 1, row_count());
  }
}

MICROVIEW_INLINE bool table_view::edit_current() noexcept {
  const reloco::optional<item_model &> m = link_.model();
  if (!m || row_ >= rows_ || col_ >= columns_.size() || row_ < top_) {
    return false;
  }
  const model_index at = m->index(row_, col_, {});
  if (!m->flags(at).contains(item_flag::editable)) {
    return false;
  }
  detail::cell_text text;
  if (!m->write_text(at, text.as_sink(), item_role::edit)) {
    (void)m->write_text(at, text.as_sink(), item_role::display); // no edit value: start from what shows
  }
  const int width = columns_[col_].width;
  const int indent = model_cell_indent(row_, col_);
  const int pad = width > 2 ? 1 : 0;
  const int skip = indent > 0 ? pad + indent : 0; // the outline marks stay in sight
  const rect cell{column_x(col_) + skip, 1 + to_int(row_ - top_), width - skip > 1 ? width - skip : 1, 1};
  edit_key_ = m->key(at);
  edit_column_ = col_;
  // the editor reads only where the table is, and its host.
  return editor_.open(*this, cell, text.view(), [this](command_id c) noexcept { finish_edit(c); });
}

MICROVIEW_INLINE void table_view::finish_edit(command_id c) noexcept {
  const reloco::optional<item_model &> m = link_.model();
  if (c != commands::ok || !m) {
    return;
  }
  const model_index first = m->find(edit_key_, {});
  const model_index at = first.valid() ? m->index(first.row(), edit_column_, {}) : model_index{};
  if (!at.valid()) {
    last_edit_ = reloco::unexpected(error::not_found); // the row went while it was edited
    return;
  }
  const result<reloco::any> like = m->data(at, item_role::edit);
  const reloco::any none{};
  // A string_view of the editor's text: the model copies what it keeps.
  result<reloco::any> value = value_from_text(like ? *like : none, editor_.text(), m->allocator());
  if (!value) {
    last_edit_ = reloco::unexpected(value.error());
    return;
  }
  last_edit_ = m->set_data(at, std::move(*value), item_role::edit);
  invalidate();
}

MICROVIEW_INLINE bool table_view::marked(std::size_t row) const noexcept {
  const reloco::optional<item_model &> m = link_.model();
  return m && selection_ && selection_->contains_row(*m, row);
}

MICROVIEW_INLINE void table_view::set_marked(std::size_t row, bool m) noexcept {
  if (const reloco::optional<item_model &> model = link_.model(); model && selection_) {
    (void)selection_->set_row(*model, row, m); // no room for the key: the row stays as it was, which shows
    invalidate();
  }
}

MICROVIEW_INLINE void table_view::mark_range(std::size_t from, std::size_t to, bool only) noexcept {
  if (const reloco::optional<item_model &> m = link_.model(); m && selection_) {
    (void)selection_->set_rows(*m, from, to, only); // no room: as many as fitted, which shows
    invalidate();
  }
}

MICROVIEW_INLINE bool table_view::activate_current() noexcept {
  const reloco::optional<item_model &> m = link_.model();
  if (!m || row_ >= rows_ || col_ >= columns_.size()) {
    return false;
  }
  const model_index at = m->index(row_, col_, {});
  if (const reloco::optional<cell_painter &> painter = columns_[col_].painter) {
    return painter->activate(*m, at);
  }
  return toggle_checked(*m, at).has_value();
}

MICROVIEW_INLINE table_view::~table_view() {
  editor_.close();
  if (const reloco::optional<scroll_bar &> bar = attached_scroll_bar()) {
    bar_ = nullptr;
    bar->clear_client();
  }
}

MICROVIEW_INLINE void table_view::set_model(item_model &model) noexcept {
  editor_.close();
  link_.follow(model);
  set_row_count(link_.rows());
}

MICROVIEW_INLINE void table_view::clear_model() noexcept {
  editor_.close();
  link_.drop();
  set_row_count(0);
}

MICROVIEW_INLINE reloco::optional<std::size_t> table_view::model_current_row() const noexcept {
  return rows_ == 0 ? reloco::optional<std::size_t>{} : reloco::optional<std::size_t>(row_);
}

MICROVIEW_INLINE void table_view::model_rows_changed(reloco::optional<std::size_t> current) noexcept {
  rows_ = link_.rows();
  set_current(current.value_or(row_), col_); // a row that went: the cursor stays where it was, clamped
  sync_bar();
  invalidate();
}

MICROVIEW_INLINE void table_view::model_values_changed() noexcept { invalidate(); }

MICROVIEW_INLINE void table_view::model_detached() noexcept {
  editor_.close();
  set_row_count(0);
}

MICROVIEW_INLINE void table_view::scroll_bar_gone(scroll_bar &bar) noexcept {
  if (bar_.get() == &bar) {
    bar_ = nullptr;
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(table_view)

} // namespace microview
