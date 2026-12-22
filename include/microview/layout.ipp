// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "layout.hpp"

namespace microview {

MICROVIEW_INLINE void box::relayout() const noexcept {
  int fixed = 0;
  int weights = 0;
  int count = 0;
  for_each([&fixed, &weights, &count](const view &v) noexcept {
    if (v.visible()) {
      fixed += v.layout_size();
      weights += v.layout_weight();
      ++count;
    }
  });
  fixed += count > 1 ? gap_.get() * (count - 1) : 0;
  const rect area = rect::at({}, size());
  const box_direction dir = direction_;
  detail::layout_cursor cursor(dir == box_direction::row ? area.width : area.height, fixed, weights, gap_.get());
  for_each([&cursor, area, dir](const view &v) noexcept {
    if (v.visible()) {
      const auto cells = cursor.next(v.layout_size(), v.layout_weight());
      v.set_bounds(detail::place(area, dir, cells.at, cells.length));
    }
  });
}

MICROVIEW_INLINE void box::resized(extent old_size) const noexcept {
  (void)old_size;
  relayout();
}

namespace detail {

// The cells tracks [@p first, @p first + @p count) of @p tracks take of @p length, the gaps between them included.
[[nodiscard]] inline layout_cursor::span_of_cells track_span(reloco::span<const grid_track> tracks, int length, int gap,
                                                             int first, int count) noexcept {
  static constexpr reloco::array<grid_track, 1> whole{{{0, 1}}};
  const reloco::span<const grid_track> all = tracks.empty() ? whole.as_span() : tracks;
  const int n = to_int(all.size());
  if (count <= 0 || first < 0 || first >= n) {
    return {};
  }
  const int last = first + count < n ? first + count - 1 : n - 1;
  int fixed = 0;
  int weights = 0;
  for (const grid_track &t : all) {
    fixed += t.size;
    weights += t.weight;
  }
  fixed += n > 1 ? gap * (n - 1) : 0;
  layout_cursor cursor(length, fixed, weights, gap);
  layout_cursor::span_of_cells from{};
  for (int i = 0; i <= last; ++i) {
    const layout_cursor::span_of_cells s = cursor.next(all[to_size(i)].size, all[to_size(i)].weight);
    if (i == first) {
      from = s;
    }
    if (i == last) {
      return {from.at, s.at + s.length - from.at};
    }
  }
  return {};
}

} // namespace detail

MICROVIEW_INLINE grid_cell grid::cell_of(std::size_t index) const noexcept {
  if (index < cells_.get().size()) {
    return cells_.get()[index];
  }
  // Flowing on from the last cell given, one cell a child, row by row.
  const int width = columns_.get().empty() ? 1 : to_int(columns_.get().size());
  grid_cell at = cells_.get().empty() ? grid_cell{-1, 0, 1, 1} : cells_.get().back();
  for (std::size_t i = cells_.get().size(); i <= index; ++i) {
    at.column += at.columns;
    at.columns = 1;
    at.rows = 1;
    if (at.column >= width) {
      at.column = 0;
      ++at.row;
    }
  }
  return at;
}

MICROVIEW_INLINE rect grid::area_of(grid_cell cell) const noexcept {
  const extent s = size();
  const auto across = detail::track_span(columns_.get(), s.width, column_gap_.get(), cell.column, cell.columns);
  const auto down = detail::track_span(rows_.get(), s.height, row_gap_.get(), cell.row, cell.rows);
  return {across.at, down.at, across.length, down.length};
}

MICROVIEW_INLINE void grid::relayout() const noexcept {
  std::size_t index = 0;
  // The children are linked, not owned: walking them borrows the grid shared, beside area_of().
  for (reloco::optional<const view &> v = first_child(); v; v = v->next_sibling()) {
    v->set_bounds(area_of(cell_of(index++)));
  }
  invalidate();
}

MICROVIEW_INLINE void grid::resized(extent old_size) const noexcept {
  (void)old_size;
  relayout();
}

MICROVIEW_INLINE void splitter::set_position(int p) const noexcept {
  const int most = length() - 1 - min_second_.get();
  p = p > most ? most : p;
  p = p < min_first_.get() ? min_first_.get() : p;
  p = p < 0 ? 0 : p;
  if (p != position_.get()) {
    position_.set(p);
    relayout();
  }
}

MICROVIEW_INLINE void splitter::relayout() const noexcept {
  const rect area = rect::at({}, size());
  const int second_at = position_.get() + 1;
  const int rest = length() - second_at;
  const rect first = detail::place(area, direction_, 0, position_.get());
  const rect second = detail::place(area, direction_, second_at, rest > 0 ? rest : 0);
  int index = 0;
  for_each([&index, first, second](const view &v) noexcept {
    if (index < 2) {
      v.set_bounds(index == 0 ? first : second);
    }
    ++index;
  });
  invalidate();
}

MICROVIEW_INLINE void splitter::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse && e.button == mouse_button::left) {
    const int along = direction_ == box_direction::row ? e.pos.x : e.pos.y;
    if (e.action == mouse_action::press && along == position_.get() && rect::at({}, size()).contains(e.pos)) {
      dragging_.set(true);
      invalidate();
      e.clear();
      return;
    }
    if (dragging_.get()) {
      if (e.action == mouse_action::release) {
        dragging_.set(false);
        invalidate();
      } else {
        set_position(along);
      }
      e.clear();
      return;
    }
  }
  group::handle_event(e);
  if (e.kind == event_kind::key && e.mods == (modifiers::alt | modifiers::shift)) {
    const bool row = direction_ == box_direction::row;
    if (e.code == (row ? key::left : key::up)) {
      set_position(position_.get() - 1);
      e.clear();
    } else if (e.code == (row ? key::right : key::down)) {
      set_position(position_.get() + 1);
      e.clear();
    }
  }
}

MICROVIEW_INLINE void splitter::draw_background(canvas &c) const noexcept {
  const style &st = dragging_.get() ? c.colors().window_frame_active : c.colors().window_frame;
  if (direction_ == box_direction::row) {
    for (int y = 0; y < size().height; ++y) {
      (void)c.put({position_.get(), y}, U'│', st);
    }
  } else {
    for (int x = 0; x < size().width; ++x) {
      (void)c.put({x, position_.get()}, U'─', st);
    }
  }
}

MICROVIEW_INLINE void splitter::resized(extent old_size) const noexcept {
  (void)old_size;
  set_position(position_.get());
  relayout();
}

MICROVIEW_INLINE void lay_out(rect area, box_direction direction, reloco::span<const layout_item> items,
                              int gap) noexcept {
  int fixed = items.empty() ? 0 : gap * (reloco::checked_cast<int>(items.size()).unwrap_or(1) - 1);
  int weights = 0;
  for (const layout_item &i : items) {
    fixed += i.size;
    weights += i.weight;
  }
  detail::layout_cursor cursor(direction == box_direction::row ? area.width : area.height, fixed, weights, gap);
  for (const layout_item &i : items) {
    const auto cells = cursor.next(i.size, i.weight);
    if (i.item) {
      i.item->set_bounds(detail::place(area, direction, cells.at, cells.length));
    }
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(box) MICROVIEW_INLINE MICROVIEW_IMPL(grid) MICROVIEW_INLINE MICROVIEW_IMPL(splitter)

} // namespace microview
