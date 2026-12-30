// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file cell_painter.hpp
 * @brief Cell painters: how a table draws a model's cell, when plain text is not enough.
 *
 * A table column (`table_column::painter`) may name a painter; the table then gives it each of the column's cells to
 * draw, instead of writing the cell's display text. Painters hold no cell state, so one painter serves any number of
 * columns and tables; it must outlive them. A painter may also act on the cell: Space, or a click on the cell, calls
 * `activate` (a check box toggles).
 *
 * - `check_painter`: `[x]` or `[ ]` from `item_role::checked`, then the display text; activating it toggles the
 *   value (for `item_flag::checkable` cells).
 * - `progress_painter`: the display value, a whole number from 0 to a maximum, as a bar and a percentage.
 * - `styled_text_painter`: the display text, in a style a function picks for the cell (red for negative numbers).
 *
 * ```cpp
 * microview::check_painter check;
 * microview::progress_painter done(100);
 * reloco::array<microview::table_column, 3> columns{{
 *     {"", 3, microview::text_align::left, 3, false, &check},
 *     {"Task", 20},
 *     {"Done", 14, microview::text_align::left, 6, true, &done},
 * }};
 * ```
 */

#include "../canvas.hpp"
#include "../config.hpp"
#include "../model/item_model.hpp"
#include "../object.hpp"
#include "../style.hpp"

#include <reloco/array.hpp>

#include <cstdint>
#include <utility>

namespace microview {

namespace detail {

// A cell's text, cut at the buffer's size.
struct cell_text {
  reloco::array<char, 256> bytes{};
  std::size_t size{0};

  void append(string_view sv) noexcept {
    for (const char c : sv) {
      if (size < bytes.size()) {
        bytes[size++] = c;
      }
    }
  }
  [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::sink::to<&cell_text::append>(*this);
  }
  [[nodiscard]] string_view view() const & noexcept RELOCO_LIFETIMEBOUND {
    RELOCO_UNSAFE("the characters are this object's own, and the length counts those written") {
      return {bytes.data(), size};
    }
  }
  string_view view() const && = delete;
};

} // namespace detail

enum class text_align : std::uint8_t { left, right, center };

/** @brief What a painter is given to draw one cell. */
struct RELOCO_POINTER painted_cell {
  const item_model &model;             ///< The model shown (a proxy, when the table shows one).
  model_index at;                      ///< The cell.
  style st;                            ///< The style of the row: current, selected, or plain.
  text_align align = text_align::left; ///< The column's alignment.
};

/** @brief Draws a cell of a model; see the file comment. */
class MICROVIEW_API cell_painter : public object {
public:
  MICROVIEW_ABSTRACT(cell_painter, object);
  cell_painter() noexcept = default;
  cell_painter(const cell_painter &) = delete;
  cell_painter &operator=(const cell_painter &) = delete;
  cell_painter(cell_painter &&) = delete;
  cell_painter &operator=(cell_painter &&) = delete;
  virtual ~cell_painter();

  /** @brief Draws @p cell into @p area: one line, as wide as the cell inside its padding. */
  virtual void paint(canvas &area, const painted_cell &cell) const noexcept = 0;

  /** @brief Acts on cell @p at (Space, or a click on it); false, the default, when the painter does nothing. */
  virtual bool activate(const item_model &model, const model_index &at) const noexcept;
};

/** @brief `[x]` or `[ ]` from `item_role::checked`, then the display text; activating it toggles the value. */
class MICROVIEW_API check_painter final : public cell_painter {
public:
  void paint(canvas &area, const painted_cell &cell) const noexcept override;
  bool activate(const item_model &model, const model_index &at) const noexcept override;
  MICROVIEW_OBJECT(check_painter, cell_painter);
};

/** @brief The display value, a whole number from 0 to `maximum`, as a bar with the percentage after it. */
class MICROVIEW_API progress_painter final : public cell_painter {
public:
  explicit progress_painter(std::int64_t maximum = 100) noexcept : maximum_(maximum > 0 ? maximum : 1) {}

  void paint(canvas &area, const painted_cell &cell) const noexcept override;
  MICROVIEW_OBJECT(progress_painter, cell_painter);
  [[nodiscard]] std::int64_t maximum() const noexcept { return maximum_; }

private:
  std::int64_t maximum_ = 100;
};

/** @brief The display text, in the style a function picks: `style(model, cell, row style)`. */
class RELOCO_POINTER MICROVIEW_API styled_text_painter final : public cell_painter {
public:
  using style_fn = function<style(const item_model &, const model_index &, const style &)>;

  template <typename F> explicit styled_text_painter(F &&pick) noexcept : pick_(std::in_place, std::forward<F>(pick)) {}

  void paint(canvas &area, const painted_cell &cell) const noexcept override;
  MICROVIEW_OBJECT(styled_text_painter, cell_painter);

private:
  reloco::ref_cell<style_fn> pick_; // called through an exclusive borrow, as an FnMut
};

/** @brief Writes the display text of @p cell into @p area with its alignment and @p st: the default cell. */
MICROVIEW_API void paint_cell_text(canvas &area, const painted_cell &cell, const style &st) noexcept;

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::check_painter, "microview::check_painter");
RELOCO_TYPE_ID_NAME(microview::progress_painter, "microview::progress_painter");
RELOCO_TYPE_ID_NAME(microview::styled_text_painter, "microview::styled_text_painter");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "cell_painter.ipp"
#endif
