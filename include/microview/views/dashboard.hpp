// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file dashboard.hpp
 * @brief Views for dashboards: `sparkline` (recent samples as a tiny chart), `gauge` (a value against limits),
 * `bar_chart` (labelled horizontal bars) and `log_view` (the last lines of a log, newest at the bottom).
 *
 * @code
 * reloco::array<std::int64_t, 60> cpu_samples{};
 * microview::sparkline cpu({1, 1, 30, 2}, cpu_samples); // keeps the last 60 samples
 * cpu.push(load_percent);
 *
 * microview::gauge disk({1, 3, 30, 1}, "Disk");
 * disk.set_range(0, 100);
 * disk.set_thresholds(80, 95); // takes the theme's warning, then error look
 * disk.set_value(used_percent); // "Disk ██████▌     54"
 *
 * reloco::array<microview::bar, 3> bars{{{"rx", 120}, {"tx", 45}, {"drop", 2, microview::color::light_red()}}};
 * microview::bar_chart traffic({1, 5, 30, 3}, bars); // change bars[i].value, then traffic.invalidate()
 *
 * reloco::array<char, 16384> log_bytes{};
 * microview::log_view log({1, 9, 60, 10}, log_bytes); // the oldest lines go when it is full
 * log.append("service started");
 * log.append("disk almost full", microview::log_level::warning);
 * @endcode
 *
 * - **sparkline**: one column per sample, newest at the right, in eighth-cell steps (`▁▂▃▄▅▆▇█`), several rows tall
 *   if the view is. The scale follows the samples shown unless `set_range` fixes it.
 * - **gauge**: an optional label, a bar in eighth-cell steps and the value. At or past the warning threshold the bar
 *   and value take the theme's `warning` look, at or past the critical one its `error` look.
 * - **bar_chart**: one bar per row: the label, the bar (scaled to the largest value, or to `set_maximum`) and the
 *   value. A bar's colour, if set, overrides the theme's.
 * - **log_view**: lines are copied into the caller's byte storage, so the log costs no allocation. It follows new
 *   lines until the user scrolls up (arrows, PgUp/PgDn, Home, the wheel); End follows again. Warnings, errors and
 *   debug lines take the theme's `warning`, `error` and `muted` looks.
 * - Charts and sparklines draw in the theme's `chart` colour unless given one.
 */

#include "../config.hpp"
#include "view.hpp"

#include <microfmt/microfmt.hpp>

#include <reloco/array.hpp>
#include <reloco/fmt.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

namespace detail::dashboard {

/** @brief Where @p v falls between @p lo and @p hi, as 0 to @p steps; overflow-free for any int64 values. */
[[nodiscard]] MICROVIEW_API std::uint64_t scale(std::int64_t v, std::int64_t lo, std::int64_t hi,
                                                std::uint64_t steps) noexcept;

/** @brief `▏▎▍▌▋▊▉█` by eighths: @p eighths 1 to 8 (0 gives a space). */
[[nodiscard]] MICROVIEW_API char32_t horizontal_eighth(std::uint64_t eighths) noexcept;
/** @brief `▁▂▃▄▅▆▇█` by eighths: @p eighths 1 to 8 (0 gives a space). */
[[nodiscard]] MICROVIEW_API char32_t vertical_eighth(std::uint64_t eighths) noexcept;

/** @brief Draws a bar @p width cells wide filled to @p units eighths at (x, y). */
MICROVIEW_API void draw_bar(canvas &c, point at, int width, std::uint64_t units, const style &fill,
                            const style &track) noexcept;

} // namespace detail::dashboard

/** @brief The last samples as a small chart; the samples live in a span the caller owns. */
class RELOCO_POINTER MICROVIEW_API sparkline : public view {
public:
  MICROVIEW_OBJECT(sparkline, view);
  sparkline(rect bounds,
            reloco::span<std::int64_t> samples RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : view(bounds), samples_(samples) {}

  /** @brief Adds a sample; when the storage is full the oldest goes. */
  void push(std::int64_t sample) const noexcept;
  void clear() const noexcept {
    count_.set(0);
    head_.set(0);
    invalidate();
  }
  [[nodiscard]] std::size_t size_used() const noexcept { return count_.get(); }
  /** @brief Sample @p i, oldest first. */
  [[nodiscard]] std::int64_t sample(std::size_t i) const noexcept { return samples_[(head_.get() + i) % samples_.size()]; }
  /** @brief Fixes the scale; without it (and after `auto_range`) it follows the samples shown. */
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
  /** @brief The colour of the chart; the theme's progress colour by default. */
  void set_color(color c) const noexcept {
    color_.set(c);
    invalidate();
  }

  void draw(canvas &c) const noexcept override;

private:
  reloco::span<std::int64_t> samples_;
  reloco::cell<std::size_t> count_{0};
  reloco::cell<std::size_t> head_{0};
  reloco::cell<std::int64_t> lo_{0};
  reloco::cell<std::int64_t> hi_{0};
  reloco::cell<color> color_{};
  reloco::cell<bool> fixed_{false};
};

/** @brief A value against its range, coloured by thresholds. */
class RELOCO_POINTER MICROVIEW_API gauge : public view {
public:
  MICROVIEW_OBJECT(gauge, view);
  void describe(description &d) const noexcept override;
  /** @brief @p label (shown left of the bar, if not empty) must outlive the gauge. */
  explicit gauge(rect bounds, string_view label RELOCO_LIFETIMEBOUND = {}) noexcept : view(bounds), label_(label) {}

  void set_range(std::int64_t minimum, std::int64_t maximum) const noexcept {
    min_.set(minimum);
    max_.set(maximum > minimum ? maximum : minimum);
    invalidate();
  }
  void set_value(std::int64_t v) const noexcept {
    if (v != value_.get()) {
      value_.set(v);
      invalidate();
    }
  }
  [[nodiscard]] std::int64_t value() const noexcept { return value_.get(); }
  /** @brief Values at or past @p warning take the theme's `warning` look, at or past @p critical its `error` look. */
  void set_thresholds(std::int64_t warning, std::int64_t critical) const noexcept {
    warning_.set(warning);
    critical_.set(critical);
    thresholds_.set(true);
    invalidate();
  }
  /** @brief Text shown after the value, such as "%" or " MB". */
  void set_unit(string_view unit RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    unit_.set(unit);
    invalidate();
  }
  /** @brief 0 normal, 1 warning, 2 critical. */
  [[nodiscard]] int level() const noexcept {
    if (!thresholds_.get()) {
      return 0;
    }
    return value_.get() >= critical_.get() ? 2 : (value_.get() >= warning_.get() ? 1 : 0);
  }

  void draw(canvas &c) const noexcept override;

private:
  string_view label_;
  reloco::cell<string_view> unit_{};
  reloco::cell<std::int64_t> min_{0};
  reloco::cell<std::int64_t> max_{100};
  reloco::cell<std::int64_t> value_{0};
  reloco::cell<std::int64_t> warning_{0};
  reloco::cell<std::int64_t> critical_{0};
  reloco::cell<bool> thresholds_{false};
};

/** @brief One bar of a `bar_chart`. */
struct RELOCO_POINTER bar {
  string_view label{};
  std::int64_t value{0};
  color fill{}; ///< The bar's colour; the default means the theme's.
};

/** @brief Labelled horizontal bars, one per row; the bars live in a span the caller owns. */
class RELOCO_POINTER MICROVIEW_API bar_chart : public view {
public:
  MICROVIEW_OBJECT(bar_chart, view);
  bar_chart(rect bounds, reloco::span<const bar> bars RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : view(bounds), bars_(bars) {}

  /** @brief Shows other bars (after a change of count; for new values, `invalidate` is enough). */
  void set_bars(reloco::span<const bar> bars RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    bars_.set(bars);
    invalidate();
  }
  /** @brief The value a full bar stands for; 0, the default, means the largest value. */
  void set_maximum(std::int64_t maximum) const noexcept {
    maximum_.set(maximum);
    invalidate();
  }
  /** @brief Whether each value is written after its bar; on by default. */
  void set_show_values(bool show) const noexcept {
    show_values_.set(show);
    invalidate();
  }

  void draw(canvas &c) const noexcept override;

private:
  reloco::cell<reloco::span<const bar>> bars_{};
  reloco::cell<std::int64_t> maximum_{0};
  reloco::cell<bool> show_values_{true};
};

enum class log_level : std::uint8_t { debug, info, warning, error };

/**
 * @brief The last lines of a log in the caller's byte storage. Each line takes its length plus 5 bytes; when a new
 * one does not fit, the oldest go. Longer lines than the storage are cut.
 */
class RELOCO_POINTER MICROVIEW_API log_view : public view {
public:
  MICROVIEW_OBJECT(log_view, view);
  log_view(rect bounds, reloco::span<char> storage RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : view(bounds), bytes_(storage) {
    set_focusable(true);
  }

  /** @brief Adds a line (a line break in it ends it there). */
  void append(string_view line, log_level level = log_level::info) const noexcept;
  /** @brief Adds a line formatted with microfmt. */
  template <typename... Args> void appendf(log_level level, string_view fmt, const Args &...args) const noexcept;
  void clear() const noexcept;

  [[nodiscard]] std::size_t line_count() const noexcept { return lines_.get(); }
  /** @brief Writes line @p i (0: the oldest kept) to @p out and returns its level; nothing past the end. */
  log_level write_line(std::size_t i, const reloco::sink &out) const noexcept;
  /** @brief Whether the view shows the newest lines as they come. */
  [[nodiscard]] bool following() const noexcept { return back_.get() == 0; }
  /** @brief How many lines up from the newest the view is scrolled. */
  [[nodiscard]] std::size_t scrolled_back() const noexcept { return back_.get(); }
  void scroll_back(std::ptrdiff_t lines) const noexcept;

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;

private:
  // Records: level byte, 2-byte length, the bytes, the 2-byte length again (to walk back from the newest).
  [[nodiscard]] char at(std::size_t i) const noexcept { return bytes_[(head_.get() + i) % bytes_.size()]; }
  void set(std::size_t i, char ch) const noexcept { bytes_[(head_.get() + i) % bytes_.size()] = ch; }
  [[nodiscard]] std::size_t length_at(std::size_t i) const noexcept;
  void drop_oldest() const noexcept;
  // The offset of line @p i's record from head_.
  [[nodiscard]] std::size_t record_of(std::size_t i) const noexcept;
  [[nodiscard]] std::size_t scroll_limit() const noexcept {
    return lines_.get() > to_size(size().height) ? lines_.get() - to_size(size().height) : 0;
  }

  reloco::span<char> bytes_;
  reloco::cell<std::size_t> head_{0}; // where the oldest record starts
  reloco::cell<std::size_t> used_{0}; // bytes in records
  reloco::cell<std::size_t> lines_{0};
  reloco::cell<std::size_t> back_{0};
};

namespace detail::dashboard {

/** @brief Text of at most @p N characters, written through a sink: what does not fit is cut. */
template <std::size_t N> struct bounded_text {
  reloco::array<char, N> bytes{};
  std::size_t size{0};

  void append(string_view sv) noexcept {
    for (const char ch : sv) {
      if (size < bytes.size()) {
        bytes[size++] = ch;
      }
    }
  }
  [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::sink::to<&bounded_text::append>(*this);
  }
  [[nodiscard]] string_view view() const & noexcept RELOCO_LIFETIMEBOUND {
    return string_view(reloco::span<const char>(bytes).first(size));
  }
  string_view view() const && = delete;
};

} // namespace detail::dashboard

template <typename... Args> void log_view::appendf(log_level level, string_view fmt, const Args &...args) const noexcept {
  detail::dashboard::bounded_text<256> out;
  microfmt::format_to(out.as_sink(), fmt, args...);
  append(out.view(), level);
}

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::sparkline, "microview::sparkline");
RELOCO_TYPE_ID_NAME(microview::gauge, "microview::gauge");
RELOCO_TYPE_ID_NAME(microview::bar_chart, "microview::bar_chart");
RELOCO_TYPE_ID_NAME(microview::log_view, "microview::log_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "dashboard.ipp"
#endif
