// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file progress.hpp
 * @brief `progress_bar`, which shows how far some work got, and `spin_box`, a number stepped up and down.
 *
 * @code
 * microview::progress_bar copied({2, 3, 30, 1});
 * copied.set_range(0, total_bytes);
 * copied.set_value(done_bytes); // "████████░░░░  42%"
 *
 * microview::spin_box port({10, 5, 8, 1}, 1, 65535);
 * port.set_value(8080);
 * @endcode
 */

#include "view.hpp"

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

namespace detail {

/** @brief @p v moved up by 2^63 into an unsigned number: order kept, so differences never overflow. */
[[nodiscard]] inline std::uint64_t biased(std::int64_t v) noexcept {
  const std::uint64_t half = std::uint64_t{1} << 63U;
  // v >= 0: half + v; v < 0: half - 1 - (-(v + 1)), where -(v + 1) cannot overflow.
  return v >= 0 ? half + reloco::checked_cast<std::uint64_t>(v).unwrap_or(0)
                : half - 1U - reloco::checked_cast<std::uint64_t>(-(v + 1)).unwrap_or(0);
}

/** @brief The magnitude of @p v (that of INT64_MIN included). */
[[nodiscard]] inline std::uint64_t magnitude(std::int64_t v) noexcept {
  return v >= 0 ? reloco::checked_cast<std::uint64_t>(v).unwrap_or(0)
                : reloco::checked_cast<std::uint64_t>(-(v + 1)).unwrap_or(0) + 1U;
}

} // namespace detail

/** @brief A bar filled in proportion to its value, with the percentage in the middle; or busy, with no value. */
class RELOCO_POINTER MICROVIEW_API progress_bar : public view {
public:
  MICROVIEW_OBJECT(progress_bar, view);
  void describe(description &d) const noexcept override;
  explicit progress_bar(rect bounds) noexcept : view(bounds) {
    anim_.on_expiry([this]() noexcept {
      frame_.set(frame_.get() + 1);
      invalidate();
    });
  }
  ~progress_bar() override;
  progress_bar(const progress_bar &) = delete;
  progress_bar &operator=(const progress_bar &) = delete;
  progress_bar(progress_bar &&) = delete;
  progress_bar &operator=(progress_bar &&) = delete;

  /**
   * @brief Busy: a block sweeps to and fro instead of the value, for work of unknown length. It moves on a
   * `view_timer` once the bar is drawn, so it needs a backend that keeps time; otherwise it stands still.
   */
  void set_busy(bool busy) const noexcept;
  [[nodiscard]] bool busy() const noexcept { return busy_.get(); }

  void set_range(std::int64_t minimum, std::int64_t maximum) const noexcept {
    min_.set(minimum);
    max_.set(maximum > minimum ? maximum : minimum);
    set_value(value_.get());
    invalidate();
  }
  /** @brief Sets the value, clamped to the range; redraws only when the bar changes. */
  void set_value(std::int64_t v) const noexcept {
    v = v < min_.get() ? min_.get() : (v > max_.get() ? max_.get() : v);
    if (v != value_.get()) {
      value_.set(v);
      invalidate();
    }
  }
  [[nodiscard]] std::int64_t value() const noexcept { return value_.get(); }
  /** @brief Whether the percentage shows; on by default. */
  void set_show_percent(bool s) const noexcept {
    show_percent_.set(s);
    invalidate();
  }

  /** @brief How far the value is through the range, in thousandths. */
  [[nodiscard]] int permille() const noexcept;

  void draw(canvas &c) const noexcept override;

private:
  void draw_busy(canvas &c, const theme &t, int w) const noexcept;

  reloco::cell<std::int64_t> min_{0};
  reloco::cell<std::int64_t> max_{100};
  reloco::cell<std::int64_t> value_{0};
  reloco::cell<bool> show_percent_{true};
  reloco::cell<bool> busy_{false};
  reloco::cell<unsigned> frame_{0};
  view_timer anim_{*this};
};

/**
 * @brief A whole number between two bounds, with `▲▼` at the right. Up/Down step it, PgUp/PgDn by ten steps,
 * Home/End go to the bounds; digits type a new value (Backspace and `-` too), and the wheel and clicks on the arrows
 * step. The change command, if set, goes up whenever the value changes.
 */
class MICROVIEW_API spin_box : public view {
public:
  MICROVIEW_OBJECT(spin_box, view);
  void describe(description &d) const noexcept override;
  spin_box(rect bounds, std::int64_t minimum, std::int64_t maximum, std::int64_t step = 1) noexcept
      : view(bounds), min_(minimum), max_(maximum > minimum ? maximum : minimum), step_(step > 0 ? step : 1),
        value_(minimum) {
    set_focusable(true);
  }

  [[nodiscard]] std::int64_t value() const noexcept { return value_.get(); }
  /** @brief Sets the value, clamped to the bounds. */
  void set_value(std::int64_t v) const noexcept {
    v = v < min_.get() ? min_.get() : (v > max_.get() ? max_.get() : v);
    typing_.set(false);
    if (v != value_.get()) {
      value_.set(v);
      invalidate();
      value_changed();
    }
  }
  /** @brief The command sent when the user changes the value (0: none). */
  void set_change_command(command_id c) const noexcept { change_command_.set(c); }

  void draw(canvas &c) const noexcept override;

  [[nodiscard]] reloco::optional<point> cursor() const noexcept override { return point{size().width - 2, 0}; }

  void handle_event(event &e) const noexcept override;

private:
  void step(std::int64_t times) const noexcept {
    // Saturating, so a huge step stops at the end of the number range; set_value clamps to the bounds.
    set_value(reloco::saturating_add(value_.get(), reloco::saturating_mul(times, step_)));
  }

  // The first digit typed starts a new number; the next ones append. The value shown is the number clamped.
  void type_digit(int d) const noexcept;

  void apply_typed() const noexcept {
    const std::int64_t v = typed_.get() < min_.get() ? min_.get() : (typed_.get() > max_.get() ? max_.get() : typed_.get());
    if (v != value_.get()) {
      value_.set(v);
      invalidate();
    }
  }

  [[nodiscard]] std::size_t format(reloco::array<char, 24> &out) const noexcept;

  reloco::cell<std::int64_t> min_{0};
  reloco::cell<std::int64_t> max_{0};
  std::int64_t step_{1};
  reloco::cell<std::int64_t> value_{0};
  reloco::cell<std::int64_t> typed_{0}; // the number being typed, before clamping
  reloco::cell<command_id> change_command_{0};
  reloco::cell<bool> typing_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::progress_bar, "microview::progress_bar");
RELOCO_TYPE_ID_NAME(microview::spin_box, "microview::spin_box");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "progress.ipp"
#endif
