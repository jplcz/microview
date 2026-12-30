// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file table.hpp
 * @brief `table_view`: rows and columns with a header. The rows are virtual: the table asks a callback for the text
 * of each cell it draws, so a million rows cost nothing until they are shown.
 *
 * @code
 * reloco::array<microview::table_column, 3> columns{{{"Name", 16}, {"Size", 8, microview::text_align::right},
 *                                                    {"Kind", 10}}};
 * microview::table_view table({1, 1, 40, 12}, columns);
 * table.set_row_count(files.size());
 * table.on_cell([&files](std::size_t row, std::size_t col, const reloco::sink &out) noexcept {
 *   files[row].write_field(col, out);
 * });
 * table.on_sort([&files, &table](std::size_t col, bool ascending) noexcept {
 *   sort(files, col, ascending);
 *   table.invalidate();
 * });
 * @endcode
 *
 * - **Keys.** Up/Down and PgUp/PgDn move the current row, Left/Right the current column; Home/End go to the first
 *   and last column, Ctrl+Home/End to the first and last row. Enter or a double click sends the select command, if one
 * is set.
 * - **Mouse.** A click picks a cell; the wheel scrolls. A click on a column title sorts by it: the sort callback is
 *   told the column and the direction (a second click reverses it), and the title shows ▲ or ▼. Dragging the line
 *   right of a title resizes that column, down to its minimum width.
 * - **Width.** Columns wider than the view scroll sideways to keep the current column in sight.
 *
 * Cell text longer than its column is cut. The columns are the caller's: the table changes their widths when the
 * user resizes them, so they must outlive it.
 *
 * **From a model.** Instead of the callbacks, a table can show an `item_model`'s top-level rows (`set_model`): the
 * cells are the model's display text (`item_model::write_text`), a column without a title takes the model's header,
 * and clicking a title sorts the model (`item_model::sort`) unless a sort callback is set. The row count follows the
 * model, and so does the current row: it stays on the same item, by key, while rows come, go or are sorted.
 *
 * A column may name a `cell_painter` (`table_column::painter`) to draw its cells: a check box, a progress bar,
 * styled text. On a model's editable cell (`item_flag::editable`), F2, Enter or a double click opens an editor over
 * it (`cell_editor`): Enter puts the text back through `item_model::set_data` (`item_role::edit`), turned into a
 * value of the kind the cell holds (`value_from_text`), and Esc leaves the cell as it was; `last_edit` says whether
 * the model took it. Space, or a click on a painted cell, activates it: a check box toggles, and so does Space on a
 * checkable cell without a painter.
 *
 * Given a `key_selection` (`set_selection`), several of a model's rows can be selected, by key, so they stay selected
 * while rows move: Shift with a movement key or a click selects the range from where it started, Ctrl+click or
 * Ctrl+Space toggles a row (and so does Space, when the cell has nothing to activate), a plain click selects only the
 * row clicked, and Ctrl+A selects them all.
 */

#include "../config.hpp"
#include "../model/key_selection.hpp"
#include "cell_editor.hpp"
#include "cell_painter.hpp"
#include "list.hpp"
#include "model_link.hpp"
#include "view.hpp"

#include <reloco/fmt.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

/**
 * @brief A column of a `table_view`: its title, width in cells, alignment, how narrow the user may make it, whether a
 * click on its title sorts, and the painter of a model's cells (none: their text).
 */
struct RELOCO_POINTER table_column {
  string_view title{};
  int width{8};
  text_align align{text_align::left};
  int min_width{3};
  bool sortable{true};
  reloco::optional<const cell_painter &> painter{}; ///< It must outlive the table.
};

class MICROVIEW_API table_view : public view, public scroll_client, private model_client {
public:
  MICROVIEW_OBJECT(table_view, view);
  void describe(description &d) const noexcept override;
  using cell_fn = function<void(std::size_t, std::size_t, const reloco::sink &)>;
  using sort_fn = function<void(std::size_t, bool)>;

  table_view(rect bounds,
             reloco::span<table_column> columns RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : view(bounds), columns_(columns) {
    set_focusable(true);
  }
  ~table_view() override;
  table_view(const table_view &) = delete;
  table_view &operator=(const table_view &) = delete;
  table_view(table_view &&) = delete;
  table_view &operator=(table_view &&) = delete;

  /** @brief Writes the text of cell (row, column) to the sink it is given. */
  template <typename F> void on_cell(F &&f) const noexcept {
    const auto cell = cell_.borrow_mut();
    (*cell) = std::forward<F>(f);
    invalidate();
  }
  /** @brief Called with a column and the direction (true: ascending) when the user sorts by it. */
  template <typename F> void on_sort(F &&f) const noexcept { const auto sort = sort_.borrow_mut(); (*sort) = std::forward<F>(f); }

  /**
   * @brief Shows @p model's top-level rows, instead of the cell callback; see the file comment. The model must
   * outlive the table or be destroyed first (the table then shows no rows).
   */
  // the table and the model unlink each other when either goes.
  void set_model(const item_model &model) const noexcept;

  /** @brief Stops showing a model: no rows until a model or a row count is set. */
  void clear_model() const noexcept;

  /** @brief The model shown; none when it shows none. */
  [[nodiscard]] reloco::optional<const item_model &> model() const noexcept { return link_.model(); }

  /** @brief Opens the editor over the current cell; false when it is not a model's editable cell. */
  bool edit_current() const noexcept;

  /** @brief Activates the current cell, as Space does; false when nothing happened. */
  bool activate_current() const noexcept;

  /** @brief Whether the last edit was taken by the model (and why not). */
  [[nodiscard]] result<void> last_edit() const noexcept { return last_edit_.get(); }

  /**
   * @brief Lets several of a model's rows be selected, kept by key in @p selection (the caller's: it must outlive the
   * table, or be cleared with `clear_selection`); see the file comment.
   */
  void set_selection(key_selection &selection RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    selection_.set(selection);
    anchor_.set(row_.get());
    invalidate();
  }
  /** @brief Turns multiple selection off. */
  void clear_selection() const noexcept {
    selection_.set(reloco::nullopt);
    invalidate();
  }
  [[nodiscard]] bool multiple_selection() const noexcept { return selection_.get() && link_.model(); }
  /** @brief Whether row @p row is selected. */
  [[nodiscard]] bool marked(std::size_t row) const noexcept;
  /** @brief Selects or deselects row @p row. */
  void set_marked(std::size_t row, bool m) const noexcept;
  /** @brief Selects rows @p from to @p to (in either order), and with @p only, deselects the rest. */
  void mark_range(std::size_t from, std::size_t to, bool only = true) const noexcept;

  [[nodiscard]] reloco::span<table_column> columns() const noexcept { return columns_; }
  /** @brief The number of rows; the current row stays if it still exists. */
  void set_row_count(std::size_t rows) const noexcept;
  [[nodiscard]] std::size_t row_count() const noexcept { return rows_.get(); }

  [[nodiscard]] std::size_t current_row() const noexcept { return row_.get(); }
  [[nodiscard]] std::size_t current_column() const noexcept { return col_.get(); }
  /** @brief Makes cell (@p row, @p column) current (each clamped) and scrolls it into view. */
  void set_current(std::size_t row, std::size_t column) const noexcept;
  /** @brief The first row shown. */
  [[nodiscard]] std::size_t top_row() const noexcept { return top_.get(); }

  /** @brief Shows ▲ (ascending) or ▼ by column @p column's title, without calling the sort callback. */
  void set_sort_indicator(std::size_t column, bool ascending) const noexcept {
    sort_column_.set(column);
    ascending_.set(ascending);
    sorted_.set(column < columns_.size());
    invalidate();
  }
  [[nodiscard]] bool sorted() const noexcept { return sorted_.get(); }
  [[nodiscard]] std::size_t sort_column() const noexcept { return sort_column_.get(); }
  [[nodiscard]] bool sort_ascending() const noexcept { return ascending_.get(); }

  /** @brief The command Enter or a double click sends (0: none). */
  void set_select_command(command_id c) const noexcept { select_command_.set(c); }

  /** @brief Follows @p bar (the rows) and moves it along, until either is destroyed. */
  [[nodiscard]] reloco::optional<const scroll_bar &> attached_scroll_bar() const noexcept {
    RELOCO_UNSAFE("the view and its bar unlink each other when either is destroyed: bar_ is null or live") {
      return bar_.get().as_mut();
    }
  }
  // the table and the bar unlink each other when either is destroyed.
  void set_scroll_bar(const scroll_bar &bar) const noexcept {
    if (const reloco::optional<const scroll_bar &> old = attached_scroll_bar(); old && old.as_ptr() != &bar) {
      bar_.set(nullptr);
      old->clear_client();
    }
    RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed") {
      bar_.set(&bar);
    }
    bar.set_client(*this);
    sync_bar();
  }
  void scroll_bar_gone(const scroll_bar &bar) const noexcept override;
  void scrolled(const scroll_bar &bar) const noexcept override { set_current(to_size(bar.value()), col_.get()); }

  /** @brief The x (in the view) where column @p column starts, given the sideways scroll. */
  [[nodiscard]] int column_x(std::size_t column) const noexcept;

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;

protected:
  /** @brief How many cells at the start of a model's cell (@p row, @p column) a subclass draws itself: 0 by default. */
  [[nodiscard]] virtual int model_cell_indent(std::size_t row, std::size_t column) const noexcept;

  /** @brief Draws the first `model_cell_indent` cells of a model's cell into @p area: nothing by default. */
  virtual void draw_model_indent(canvas &area, std::size_t row, std::size_t column, const style &st) const noexcept;

private:
  [[nodiscard]] int body_rows() const noexcept { return size().height > 1 ? size().height - 1 : 0; }
  void draw_cell(canvas &c, std::size_t row, std::size_t col, int x, const style &st) const noexcept;
  void draw_header(canvas &c) const noexcept;
  void handle_mouse(event &e) const noexcept;
  bool handle_key(const event &e) const noexcept;
  void sort_by(std::size_t column) const noexcept;
  // The column whose right edge (the line after it) is at @p x, if any.
  [[nodiscard]] reloco::optional<std::size_t> edge_at(int x) const noexcept;
  [[nodiscard]] reloco::optional<std::size_t> column_at(int x) const noexcept;
  void sync_bar() const noexcept;

  [[nodiscard]] reloco::optional<std::size_t> model_current_row() const noexcept override;
  void model_rows_changed(reloco::optional<std::size_t> current) const noexcept override;
  void model_values_changed() const noexcept override;
  void model_detached() const noexcept override;
  // The editor ended with @p c: puts its text into the cell it was opened on.
  void finish_edit(command_id c) const noexcept;

  reloco::span<table_column> columns_;
  reloco::ref_cell<cell_fn> cell_{};
  reloco::ref_cell<sort_fn> sort_{};
  reloco::cell<reloco::value_ptr<const scroll_bar>> bar_{};
  reloco::cell<std::size_t> rows_{0};
  reloco::cell<std::size_t> row_{0};
  reloco::cell<std::size_t> col_{0};
  reloco::cell<std::size_t> top_{0};
  reloco::cell<int> left_{0}; // cells scrolled sideways
  reloco::cell<std::size_t> sort_column_{0};
  reloco::cell<command_id> select_command_{0};
  reloco::cell<std::size_t> resizing_{0}; // the column being resized, while resizing_active_
  reloco::cell<bool> resizing_active_{false};
  reloco::cell<bool> sorted_{false};
  reloco::cell<bool> ascending_{true};
  model_link link_{*this, *this};
  cell_editor editor_;
  reloco::cell<item_key> edit_key_{};        // the row being edited
  reloco::cell<std::size_t> edit_column_{0}; // and its column
  reloco::cell<result<void>> last_edit_{};
  reloco::cell<reloco::optional<key_selection &>> selection_{};
  reloco::cell<std::size_t> anchor_{0}; // where a Shift selection started
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::table_view, "microview::table_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "table.ipp"
#endif
