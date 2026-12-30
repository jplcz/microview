// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file diff_view.hpp
 * @brief `diff_view`: two texts side by side, line against line, with what changed marked.
 *
 * @code
 * microview::diff_view diff({1, 1, 78, 20}, alloc);
 * RELOCO_RETURN_IF_ERROR(diff.set_texts(before, after)); // both must outlive the view
 * @endcode
 *
 * The lines are compared with Myers' algorithm, whose memory grows with the square of the number of differences
 * (not of the lines): from the allocator given. Lines taken out show on the left in the `error` style, lines put in
 * on the right in `success`, and a run of each paired up as changed lines in `warning`.
 *
 * Up/Down, PgUp/PgDn and Home/End move the current row, Left/Right scroll sideways; `n` or F7 goes to the next
 * change, `p` or Shift+F7 to the previous one.
 */

#include "view.hpp"

#include <reloco/allocator.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

enum class diff_kind : std::uint8_t { same, removed, added, changed };

/** @brief A row of a diff: a line of the left text, of the right one, or both (`diff_view::none` for no line). */
struct diff_row {
  std::size_t left{0};
  std::size_t right{0};
  diff_kind kind{diff_kind::same};
};

class RELOCO_OWNER MICROVIEW_API diff_view : public view {
public:
  MICROVIEW_OBJECT(diff_view, view);
  static constexpr std::size_t none = ~std::size_t{0};

  explicit diff_view(rect bounds,
                     reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;

  ~diff_view() override;
  diff_view(const diff_view &) = delete;
  diff_view &operator=(const diff_view &) = delete;
  diff_view(diff_view &&) = delete;
  diff_view &operator=(diff_view &&) = delete;

  /** @brief Compares @p left with @p right (both must outlive the view); `out_of_memory` leaves the view empty. */
  [[nodiscard]] result<void> set_texts(string_view left RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                       string_view right RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept;

  /** @brief The rows, in order. */
  [[nodiscard]] reloco::cell_ref<reloco::span<const diff_row>> rows() const & noexcept RELOCO_LIFETIMEBOUND {
    return rows_.borrow().map([](const reloco::vector<diff_row> &rows) noexcept {
      return reloco::span<const diff_row>(rows.data(), rows.size());
    });
  }
  reloco::span<const diff_row> rows() const && = delete;

  /** @brief Line @p i of the left text (right: `right_line`). */
  [[nodiscard]] string_view left_line(std::size_t i) const noexcept {
    const auto left = left_.borrow();
    if (i >= left->size()) {
      return {};
    }
    const string_view line = (*left)[i]; // a copy: it views the text given, not the cell
    return line;
  }
  [[nodiscard]] string_view right_line(std::size_t i) const noexcept {
    const auto right = right_.borrow();
    if (i >= right->size()) {
      return {};
    }
    const string_view line = (*right)[i]; // a copy: it views the text given, not the cell
    return line;
  }

  /** @brief How many runs of changed rows there are. */
  [[nodiscard]] std::size_t change_count() const noexcept;

  [[nodiscard]] std::size_t current_row() const noexcept { return current_.get(); }
  /** @brief Makes row @p row current (clamped) and scrolls it into view. */
  void set_current_row(std::size_t row) const noexcept;

  /** @brief Goes to the first row of the next run of changes (the previous one); false if there is none. */
  bool next_change() const noexcept;
  bool previous_change() const noexcept;

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;
  void describe(description &d) const noexcept override;

private:
  [[nodiscard]] result<void> split(string_view text RELOCO_LIFETIME_CAPTURE_BY(lines),
                                   reloco::vector<string_view> &lines) const noexcept;
  [[nodiscard]] result<void> compare() const noexcept;
  [[nodiscard]] bool starts_change(std::size_t row) const noexcept {
    const auto rows = rows_.borrow();
    return row < rows->size() && (*rows)[row].kind != diff_kind::same &&
           (row == 0 || (*rows)[row - 1].kind == diff_kind::same);
  }
  void draw_side(canvas &c, int y, std::size_t line, bool left, const style &st, int number_width) const noexcept;
  bool handle_key(const event &e) const noexcept;

  reloco::ref_cell<reloco::vector<string_view>> left_{};
  reloco::ref_cell<reloco::vector<string_view>> right_{};
  reloco::ref_cell<reloco::vector<diff_row>> rows_{};
  reloco::cell<std::size_t> current_{0};
  reloco::cell<std::size_t> top_{0};
  reloco::cell<int> scroll_{0}; // cells scrolled sideways
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::diff_view, "microview::diff_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "diff_view.ipp"
#endif
