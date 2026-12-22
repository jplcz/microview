// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file layout.hpp
 * @brief Layout beyond fixed rectangles: `box`, a group that lines its children up in a row or a column,
 * `lay_out`, the same for views you place yourself, `grid`, a group of rows and columns, and `splitter`, two panes
 * with a divider to drag.
 *
 * @code
 * microview::box buttons({1, 7, 38, 2}, microview::box_direction::row, 2); // a gap of 2 between children
 * ok.set_layout_hint(10);       // 10 columns
 * cancel.set_layout_hint(10);
 * spacer.set_layout_hint(0, 1); // takes what is left
 * buttons.add(spacer);
 * buttons.add(ok);
 * buttons.add(cancel);
 * buttons.set_anchors(microview::anchor::left | microview::anchor::right | microview::anchor::bottom);
 * @endcode
 *
 * Along the direction, each child gets its `layout_size()` and then a share of what is left over in proportion
 * to its `layout_weight()`. Across, it fills the box. If the sizes do not fit, the last children get less, down to
 * nothing. Anchors (view.hpp) cover the other common case: a view keeping its distance to edges of its owner as
 * the owner is resized.
 */

#include "views/view.hpp"

#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

namespace microview {

enum class box_direction : std::uint8_t { row, column };

namespace detail {

// Hands out the cells of a run of @p length along a direction, given the children's sizes and weights in total.
class layout_cursor {
public:
  layout_cursor(int length, int fixed, int weights, int gap) noexcept
      : length_(length), spare_(length > fixed ? length - fixed : 0), weights_(weights), gap_(gap) {}

  struct span_of_cells {
    int at{0};
    int length{0};
  };

  // The cells of the next child, of @p size cells and @p weight shares.
  [[nodiscard]] span_of_cells next(int size, int weight) noexcept {
    int len = size;
    if (weight > 0 && weights_ > 0) {
      seen_ += weight;
      const int share = spare_ * seen_ / weights_ - given_; // the last weighted child takes the rounding
      given_ += share;
      len += share;
    }
    const int room = length_ - at_;
    len = len < room ? len : (room > 0 ? room : 0);
    const span_of_cells out{at_, len};
    at_ += len + gap_.get();
    return out;
  }

private:
  int length_{0};
  int spare_{0};
  int weights_{0};
  reloco::cell<int> gap_{0};
  int seen_{0};
  int given_{0};
  int at_{0};
};

[[nodiscard]] constexpr rect place(rect area, box_direction direction, int at, int length) noexcept {
  return direction == box_direction::row ? rect{area.x + at, area.y, length, area.height}
                                         : rect{area.x, area.y + at, area.width, length};
}

} // namespace detail

/** @brief A view and how to size it, for `lay_out`. */
struct RELOCO_POINTER layout_item {
  reloco::optional<const view &> item{};
  int size{0};   ///< Cells along the direction.
  int weight{0}; ///< Share of what is left over.
};

/** @brief Places @p items one after another along @p direction inside @p area, @p gap cells apart. */
MICROVIEW_API void lay_out(rect area, box_direction direction, reloco::span<const layout_item> items,
                           int gap = 0) noexcept;

/**
 * @brief A group that lines its children up, in the order added, in a row or a column; it does so again whenever
 * it is resized or `relayout()` is called (after a child's hint or visibility changed). Hidden children take no
 * room.
 */
class RELOCO_POINTER MICROVIEW_API box : public group {
public:
  MICROVIEW_OBJECT(box, group);
  box(rect bounds, box_direction direction, int gap = 0) noexcept : group(bounds), direction_(direction), gap_(gap) {}

  /** @brief Adds @p v after the others and lays the box out again. */
  // a child, unlinked by the group when either is destroyed.
  void add(const view &v) const noexcept {
    insert(v);
    relayout();
  }

  [[nodiscard]] box_direction direction() const noexcept { return direction_; }
  [[nodiscard]] int gap() const noexcept { return gap_.get(); }
  void set_gap(int gap) const noexcept {
    gap_.set(gap > 0 ? gap : 0);
    relayout();
  }

  /** @brief Places the children again from their layout hints. */
  void relayout() const noexcept;

protected:
  void resized(extent old_size) const noexcept override;

private:
  box_direction direction_{box_direction::row};
  reloco::cell<int> gap_{0};
};

/** @brief A row or a column of a `grid`: @p size cells, and a share @p weight of what is left over. */
struct grid_track {
  int size{0};
  int weight{0};
};

/** @brief Where a child of a `grid` goes: its first column and row, and how many of each it spans. */
struct grid_cell {
  int column{0};
  int row{0};
  int columns{1};
  int rows{1};
};

/**
 * @brief A group of rows and columns; its children go in its cells, the first child in the first cell given, and
 * so on, and it lays them out again whenever it is resized or `relayout()` is called.
 *
 * @code
 * static constexpr reloco::array<microview::grid_track, 2> columns{{{10, 0}, {0, 1}}};      // 10, then the rest
 * static constexpr reloco::array<microview::grid_track, 3> rows{{{1, 0}, {1, 0}, {0, 1}}};   // 2 lines, the rest
 * static constexpr reloco::array<microview::grid_cell, 5> cells{{{0, 0}, {1, 0}, {0, 1}, {1, 1}, {0, 2, 2, 1}}};
 * microview::grid form({1, 1, 40, 10}, columns, rows, 1);                  // a gap of 1 between columns
 * form.set_cells(cells);
 * form.add(name_label); form.add(name); form.add(mail_label); form.add(mail); form.add(notes); // notes: both columns
 * @endcode
 *
 * Tracks share out their length like a `box` (`layout_cursor`): each its size, then the rest by weight. A child
 * with no cell given (past the end of `set_cells`) takes the one after the previous child's, wrapping to the next
 * row after the last column. A cell spans the gaps between its tracks; one outside the tracks gets no room. With
 * no columns (or rows) given, there is one taking the whole width (height). The tracks and cells are yours: they
 * must outlive the grid, or be set again. A hidden child keeps its cell, empty.
 */
class RELOCO_POINTER MICROVIEW_API grid : public group {
public:
  MICROVIEW_OBJECT(grid, group);
  grid(rect bounds, reloco::span<const grid_track> columns RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS,
       reloco::span<const grid_track> rows RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS, int gap = 0) noexcept
      : group(bounds), columns_(columns), rows_(rows), column_gap_(gap > 0 ? gap : 0) {}

  /** @brief Adds @p v after the others (into the next cell) and lays the grid out again. */
  // a child, unlinked by the group when either is destroyed.
  void add(const view &v) const noexcept {
    insert(v);
    relayout();
  }

  // kept, as the constructor's are; the caller keeps them alive.
  void set_tracks(reloco::span<const grid_track> columns RELOCO_LIFETIME_CAPTURE_BY_THIS,
                  reloco::span<const grid_track> rows RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    columns_.set(columns);
    rows_.set(rows);
    relayout();
  }
  /** @brief The cells of the children, in the order they were added. */
  // kept, as the tracks are; the caller keeps them alive.
  void set_cells(reloco::span<const grid_cell> cells RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    cells_.set(cells);
    relayout();
  }
  /** @brief Cells between columns and between rows. */
  void set_gap(int column_gap, int row_gap) const noexcept {
    column_gap_.set(column_gap > 0 ? column_gap : 0);
    row_gap_.set(row_gap > 0 ? row_gap : 0);
    relayout();
  }

  [[nodiscard]] reloco::span<const grid_track> columns() const noexcept { return columns_.get(); }
  [[nodiscard]] reloco::span<const grid_track> rows() const noexcept { return rows_.get(); }
  [[nodiscard]] reloco::span<const grid_cell> cells() const noexcept { return cells_.get(); }
  [[nodiscard]] int column_gap() const noexcept { return column_gap_.get(); }
  [[nodiscard]] int row_gap() const noexcept { return row_gap_.get(); }
  /** @brief The cell of the child added @p index-th: given, or flowed into. */
  [[nodiscard]] grid_cell cell_of(std::size_t index) const noexcept;
  /** @brief The area, in the grid, of @p cell. */
  [[nodiscard]] rect area_of(grid_cell cell) const noexcept;

  /** @brief Places the children again in their cells. */
  void relayout() const noexcept;

protected:
  void resized(extent old_size) const noexcept override;

private:
  reloco::cell<reloco::span<const grid_track>> columns_{};
  reloco::cell<reloco::span<const grid_track>> rows_{};
  reloco::cell<reloco::span<const grid_cell>> cells_{};
  reloco::cell<int> column_gap_{0};
  reloco::cell<int> row_gap_{0};
};

/**
 * @brief Two panes side by side (`box_direction::row`) or one above the other (`column`), with a divider between
 * them that the mouse drags, or Alt+Shift with the arrows moves, to share the room out differently.
 *
 * @code
 * microview::splitter split({0, 0, 60, 20}, microview::box_direction::row);
 * split.set_panes(files, preview); // the views it lays out: its children from now on
 * split.set_position(20);          // the first pane is 20 columns wide
 * @endcode
 *
 * The position is the first pane's width (height, in a column); each pane keeps at least its minimum, and when the
 * splitter is resized the first pane keeps its size, the second taking up the difference.
 */
class RELOCO_POINTER MICROVIEW_API splitter : public group {
public:
  MICROVIEW_OBJECT(splitter, group);
  splitter(rect bounds, box_direction direction) noexcept : group(bounds), direction_(direction) {
    position_.set(length() / 2);
    set_focusable(true);
  }

  /** @brief Makes @p first and @p second its children, the panes: the first two children are, in order. */
  // children, unlinked by the group when either is destroyed.
  void set_panes(const view &first, const view &second) const noexcept {
    insert(first);
    insert(second);
    relayout();
  }

  [[nodiscard]] box_direction direction() const noexcept { return direction_; }
  /** @brief The first pane's size along the direction. */
  [[nodiscard]] int position() const noexcept { return position_.get(); }
  [[nodiscard]] int first_minimum() const noexcept { return min_first_.get(); }
  [[nodiscard]] int second_minimum() const noexcept { return min_second_.get(); }
  /** @brief Moves the divider to @p p cells from the start, as far as the minimums allow. */
  void set_position(int p) const noexcept;
  /** @brief The least each pane keeps (1 by default) while there is room for both. */
  void set_minimums(int first, int second) const noexcept {
    min_first_.set(first > 0 ? first : 0);
    min_second_.set(second > 0 ? second : 0);
    set_position(position_.get());
  }
  [[nodiscard]] bool dragging() const noexcept { return dragging_.get(); }

  /** @brief Places the panes and the divider from the position. */
  void relayout() const noexcept;

  void handle_event(event &e) const noexcept override;

protected:
  void draw_background(canvas &c) const noexcept override;

  void resized(extent old_size) const noexcept override;

private:
  [[nodiscard]] int length() const noexcept { return direction_ == box_direction::row ? size().width : size().height; }

  box_direction direction_{box_direction::row};
  reloco::cell<int> position_{0};
  reloco::cell<int> min_first_{1};
  reloco::cell<int> min_second_{1};
  reloco::cell<bool> dragging_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::box, "microview::box");
RELOCO_TYPE_ID_NAME(microview::grid, "microview::grid");
RELOCO_TYPE_ID_NAME(microview::splitter, "microview::splitter");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "layout.ipp"
#endif
