// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file line_chart.hpp
 * @brief `line_chart`: values over time as lines, with scales, that the user zooms, scrolls and reads.
 *
 * @code
 * reloco::array<std::int64_t, 3600> cpu_samples{};
 * reloco::array<std::int64_t, 3600> net_samples{};
 * const reloco::array<microview::chart_series, 2> lines{{{"cpu", cpu_samples}, {"net", net_samples}}};
 * microview::line_chart chart({1, 1, 60, 12}, lines);
 * chart.set_interval(1000); // a sample each second: the scale below the lines then shows times
 *
 * // each second, one sample for every line:
 * chart.push(0, load_percent);
 * chart.push_total(1, bytes_received.value()); // a counter (reloco::metrics): draws how much it grew
 * @endcode
 *
 * The lines are drawn in dots of a quarter of a cell's height and half its width, the newest sample at the right. The
 * first row names them, with their values at the marker, or else the newest ones. Where a column stands for several
 * samples it shows all from the least to the greatest, so that no peak is lost.
 *
 * - `+` and `-`, or the wheel, zoom by two; the wheel keeps the sample under the pointer where it is.
 * - Left and Right scroll by a cell, PgUp and PgDn by a view, Home to the oldest sample, and End to the newest, where
 *   the chart follows what comes. Scrolled back, it stands still.
 * - A click sets the marker, Shift+Left and Shift+Right move it, Esc removes it.
 *
 * All lines are sampled together: sample them at the same time, also when a value did not change. The memory is the
 * caller's; when it is full the oldest samples go.
 */

#include "../config.hpp"
#include "view.hpp"

#include <reloco/cell.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/span.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief One line of a `line_chart`: its name, its colour and its samples, in the caller's memory. */
class RELOCO_POINTER MICROVIEW_API chart_series {
public:
  chart_series(string_view name RELOCO_LIFETIMEBOUND, reloco::span<std::int64_t> samples RELOCO_LIFETIMEBOUND,
               color fg = {}) noexcept
      : name_(name), samples_(samples), color_(fg) {}

  [[nodiscard]] string_view name() const noexcept { return name_; }
  /** @brief The colour; the default stands for one that the chart picks. */
  [[nodiscard]] color fg() const noexcept { return color_; }
  [[nodiscard]] std::size_t size() const noexcept { return count_.get(); }
  [[nodiscard]] std::size_t capacity() const noexcept { return samples_.size(); }
  /** @brief The sample @p age samples ago, 0 for the newest; nothing for one that is not kept. */
  [[nodiscard]] reloco::optional<std::int64_t> ago(std::size_t age) const noexcept;

  /** @brief Adds a sample; `line_chart::push` also redraws. */
  void push(std::int64_t v) const noexcept;
  /** @brief Adds how much @p total grew since the last call; the first call only remembers it. */
  void push_total(std::uint64_t total) const noexcept;
  void clear() const noexcept {
    count_.set(0);
    next_.set(0);
    has_total_.set(false);
  }

private:
  string_view name_;
  reloco::span<std::int64_t> samples_;
  color color_;
  reloco::cell<std::size_t> count_{0};
  reloco::cell<std::size_t> next_{0}; // where the next sample goes
  reloco::cell<std::uint64_t> total_{0};
  reloco::cell<bool> has_total_{false};
};

class RELOCO_POINTER MICROVIEW_API line_chart : public view {
public:
  MICROVIEW_OBJECT(line_chart, view);
  void describe(description &d) const noexcept override;

  /** @brief How many lines a chart shows; further ones are left out. */
  static constexpr std::size_t max_lines = 8;
  static constexpr int min_zoom = -3; ///< Eight dots for each sample.
  static constexpr int max_zoom = 30; ///< 2^30 samples for each dot.

  line_chart(rect bounds, reloco::span<const chart_series> lines RELOCO_LIFETIMEBOUND) noexcept
      : view(bounds), lines_(lines) {
    set_focusable(true);
  }

  /** @brief Adds a sample to line @p line. Push to every line, the first one first. */
  void push(std::size_t line, std::int64_t v) const noexcept;
  /** @brief Adds how much a counter grew since the last call. */
  void push_total(std::size_t line, std::uint64_t total) const noexcept;
  void clear() const noexcept;

  /** @brief Fixes the scale; without it (and after `auto_range`) it fits the samples shown. */
  void set_range(std::int64_t lo, std::int64_t hi) const noexcept {
    lo_.set(lo);
    hi_.set(hi > lo ? hi : lo);
    fixed_.set(true);
    invalidate();
  }
  void auto_range() const noexcept {
    fixed_.set(false);
    invalidate();
  }
  /** @brief Text after each value, such as "%"; it must outlive the chart. */
  void set_unit(string_view unit RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    unit_.set(unit);
    invalidate();
  }
  /** @brief The time from one sample to the next; 0, the default, makes the lower scale count samples. */
  void set_interval(std::uint32_t milliseconds) const noexcept {
    interval_.set(milliseconds);
    invalidate();
  }

  /** @brief 2^zoom samples for each dot, of which a cell has two side by side; below 0, 2^-zoom dots for a sample. */
  [[nodiscard]] int zoom() const noexcept { return zoom_.get(); }
  void set_zoom(int z) const noexcept;
  /** @brief How many samples the right edge is behind the newest: 0 while the chart follows. */
  [[nodiscard]] std::size_t scrolled_back() const noexcept { return back_.get(); }
  void scroll_to(std::size_t back) const noexcept;
  /** @brief The sample the marker is on, by its age. */
  [[nodiscard]] reloco::optional<std::size_t> marker() const noexcept { return marker_.get(); }
  void set_marker(reloco::optional<std::size_t> age) const noexcept {
    marker_.set(age);
    invalidate();
  }

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;

private:
  struct extremes {
    std::int64_t lo{0};
    std::int64_t hi{0};
    bool any{false};
    void take(std::int64_t v) noexcept {
      lo = !any || v < lo ? v : lo;
      hi = !any || v > hi ? v : hi;
      any = true;
    }
  };
  // The rows of dots, from below, that a line covers in one column of dots.
  struct stroke {
    std::uint64_t from{0};
    std::uint64_t to{0};
    bool any{false};
  };

  [[nodiscard]] std::size_t longest() const noexcept;
  // The samples from the right edge to a column of dots, 0 being the one at the edge.
  [[nodiscard]] std::size_t samples_to(std::size_t dots) const noexcept;
  [[nodiscard]] std::size_t dots_to(std::size_t samples) const noexcept;
  [[nodiscard]] extremes shown(std::size_t dots) const noexcept;
  [[nodiscard]] stroke stroke_at(const chart_series &s, std::size_t dot, const extremes &range,
                                 std::uint64_t rows) const noexcept;
  [[nodiscard]] color color_of(std::size_t line, const theme &t) const noexcept;
  void draw_legend(canvas &c, const style &body) const noexcept;
  void draw_times(canvas &c, int left, const style &muted) const noexcept;
  void zoom_at(int step, std::size_t dot) const noexcept;
  void sampled(std::size_t line) const noexcept;

  reloco::span<const chart_series> lines_;
  reloco::cell<string_view> unit_{};
  reloco::cell<std::int64_t> lo_{0};
  reloco::cell<std::int64_t> hi_{0};
  reloco::cell<bool> fixed_{false};
  reloco::cell<std::uint32_t> interval_{0};
  reloco::cell<int> zoom_{0};
  reloco::cell<std::size_t> back_{0};
  reloco::cell<reloco::optional<std::size_t>> marker_{};
  reloco::cell<int> plot_left_{0}; // where the lines began when they were last drawn
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::line_chart, "microview::line_chart");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "line_chart.ipp"
#endif
