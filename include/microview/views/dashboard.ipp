// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "dashboard.hpp"
#include "progress.hpp"

#include <reloco/int_ops.hpp>

namespace microview {

namespace detail::dashboard {

MICROVIEW_INLINE std::uint64_t scale(std::int64_t v, std::int64_t lo, std::int64_t hi, std::uint64_t steps) noexcept {
  if (hi <= lo) {
    return v >= hi ? steps : 0;
  }
  if (v <= lo) {
    return 0;
  }
  if (v >= hi) {
    return steps;
  }
  const std::uint64_t span = biased(hi) - biased(lo);
  const std::uint64_t done = biased(v) - biased(lo);
  if (steps == 0) {
    return 0;
  }
  return span > UINT64_MAX / steps ? done / (span / steps) : done * steps / span;
}

MICROVIEW_INLINE char32_t horizontal_eighth(std::uint64_t eighths) noexcept {
  constexpr reloco::array<char32_t, 9> blocks{{U' ', U'▏', U'▎', U'▍', U'▌', U'▋', U'▊', U'▉', U'█'}};
  return blocks[eighths > 8 ? 8 : eighths];
}

MICROVIEW_INLINE char32_t vertical_eighth(std::uint64_t eighths) noexcept {
  constexpr reloco::array<char32_t, 9> blocks{{U' ', U'▁', U'▂', U'▃', U'▄', U'▅', U'▆', U'▇', U'█'}};
  return blocks[eighths > 8 ? 8 : eighths];
}

MICROVIEW_INLINE void draw_bar(canvas &c, point at, int width, std::uint64_t units, const style &fill,
                               const style &track) noexcept {
  for (int x = 0; x < width; ++x) {
    const std::uint64_t start = to_size(x) * 8U;
    const std::uint64_t part = units <= start ? 0 : (units - start > 8 ? 8 : units - start);
    (void)c.put({at.x + x, at.y}, horizontal_eighth(part), part == 0 ? track : fill);
  }
}

// The text of @p v and @p unit, cut at the buffer's size.
struct number_text : bounded_text<32> {
  number_text(std::int64_t v, string_view unit) noexcept { microfmt::format_to(as_sink(), "{}{}", v, unit); }
};

// A style of the fill colour @p fg over the track's background.
[[nodiscard]] inline style colored(const style &track, color fg) noexcept {
  style s = track;
  s.fg = fg;
  return s;
}

} // namespace detail::dashboard

MICROVIEW_INLINE void sparkline::push(std::int64_t sample) const noexcept {
  if (samples_.empty()) {
    return;
  }
  if (count_.get() < samples_.size()) {
    samples_[(head_.get() + count_.get()) % samples_.size()] = sample;
    count_.set(count_.get() + 1);
  } else {
    samples_[head_.get()] = sample;
    head_.set((head_.get() + 1) % samples_.size());
  }
  invalidate();
}

MICROVIEW_INLINE void sparkline::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = body_style(t);
  c.fill(c.bounds(), U' ', body);
  const int w = size().width;
  const int h = size().height;
  const std::size_t shown = count_.get() < to_size(w) ? count_.get() : to_size(w);
  if (shown == 0 || h <= 0) {
    return;
  }
  const std::size_t first = count_.get() - shown;
  std::int64_t lo = lo_.get();
  std::int64_t hi = hi_.get();
  if (!fixed_.get()) {
    lo = sample(first);
    hi = lo;
    for (std::size_t i = first; i < count_.get(); ++i) {
      lo = sample(i) < lo ? sample(i) : lo;
      hi = sample(i) > hi ? sample(i) : hi;
    }
  }
  const style ink = detail::dashboard::colored(body, color_.get().is_default() ? t.chart_color() : color_.get());
  const std::uint64_t levels = to_size(h) * 8U;
  const int x0 = w - to_int(shown); // newest at the right edge
  for (std::size_t i = 0; i < shown; ++i) {
    const std::int64_t v = sample(first + i);
    // At least the lowest step, so that the smallest sample still shows.
    const std::uint64_t level = hi == lo ? levels / 2 : 1U + detail::dashboard::scale(v, lo, hi, levels - 1U);
    for (int y = 0; y < h; ++y) {
      const std::uint64_t base = to_size(h - 1 - y) * 8U;
      const std::uint64_t part = level <= base ? 0 : (level - base > 8 ? 8 : level - base);
      if (part > 0) {
        (void)c.put({x0 + to_int(i), y}, detail::dashboard::vertical_eighth(part), ink);
      }
    }
  }
}

MICROVIEW_INLINE void gauge::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = body_style(t);
  c.fill(c.bounds(), U' ', body);
  int x = 0;
  if (!label_.empty()) {
    x = c.text({0, 0}, label_, body) + 1;
  }
  const detail::dashboard::number_text number(value_.get(), unit_.get());
  const int value_width = text_width(number.view());
  const int bar_width = size().width - x - value_width - 1;
  const int lvl = level();
  const style track = detail::dashboard::colored(t.list, t.list.bg);
  const style level_style = lvl == 2 ? t.error : t.warning;
  const style fill =
      lvl == 0 ? detail::dashboard::colored(t.list, t.chart_color()) : theme::overlay(track, level_style);
  if (bar_width > 0) {
    const std::uint64_t units = detail::dashboard::scale(value_.get(), min_.get(), max_.get(), to_size(bar_width) * 8U);
    detail::dashboard::draw_bar(c, {x, 0}, bar_width, units, fill, track);
  }
  const style value_style = lvl == 0 ? body : theme::overlay(body, level_style);
  (void)c.text({size().width - value_width, 0}, number.view(), value_style);
}

MICROVIEW_INLINE void bar_chart::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = body_style(t);
  c.fill(c.bounds(), U' ', body);
  int label_width = 0;
  std::int64_t top = maximum_.get();
  int value_width = 0;
  for (const bar &b : bars_.get()) {
    const int lw = text_width(b.label);
    label_width = lw > label_width ? lw : label_width;
    if (maximum_.get() <= 0) {
      top = b.value > top ? b.value : top;
    }
    if (show_values_.get()) {
      const detail::dashboard::number_text number(b.value, {});
      const int vw = text_width(number.view());
      value_width = vw > value_width ? vw : value_width;
    }
  }
  const int bar_x = label_width > 0 ? label_width + 1 : 0;
  const int bar_width = size().width - bar_x - (show_values_.get() ? value_width + 1 : 0);
  const style track = detail::dashboard::colored(body, body.bg);
  int y = 0;
  for (const bar &b : bars_.get()) {
    if (y >= size().height) {
      break;
    }
    (void)c.text({0, y}, b.label, body);
    if (bar_width > 0) {
      const style fill = detail::dashboard::colored(body, b.fill.is_default() ? t.chart_color() : b.fill);
      const std::uint64_t units = detail::dashboard::scale(b.value, 0, top, to_size(bar_width) * 8U);
      detail::dashboard::draw_bar(c, {bar_x, y}, bar_width, units, fill, track);
    }
    if (show_values_.get()) {
      const detail::dashboard::number_text number(b.value, {});
      (void)c.text({size().width - text_width(number.view()), y}, number.view(), body);
    }
    ++y;
  }
}

MICROVIEW_INLINE std::size_t log_view::length_at(std::size_t i) const noexcept {
  return static_cast<std::size_t>(static_cast<unsigned char>(at(i))) |
         (static_cast<std::size_t>(static_cast<unsigned char>(at(i + 1))) << 8U);
}

MICROVIEW_INLINE void log_view::drop_oldest() const noexcept {
  if (lines_.get() == 0) {
    return;
  }
  const std::size_t record = length_at(1) + 5U;
  head_.set((head_.get() + record) % bytes_.size());
  used_.set(used_.get() - (record));
  lines_.set(lines_.get() - 1);
  back_.set(back_.get() < scroll_limit() ? back_.get() : scroll_limit());
}

MICROVIEW_INLINE void log_view::clear() const noexcept {
  head_.set(0);
  used_.set(0);
  lines_.set(0);
  back_.set(0);
  invalidate();
}

MICROVIEW_INLINE void log_view::append(string_view text, log_level level) const noexcept {
  if (bytes_.size() < 6) {
    return;
  }
  const std::size_t stop = text.find('\n');
  text = stop == string_view::npos ? text : text.substr(0, stop);
  std::size_t n = text.size();
  const std::size_t room = bytes_.size() - 5U;
  n = n < room ? n : room;
  n = n < 0xFFFFU ? n : 0xFFFFU;
  while (reloco::saturating_sum(used_.get(), n, 5U) > bytes_.size()) {
    drop_oldest();
  }
  const std::size_t at = used_.get();
  const char lo = static_cast<char>(n & 0xFFU);
  const char hi = static_cast<char>((n >> 8U) & 0xFFU);
  set(at, static_cast<char>(level));
  set(at + 1, lo);
  set(at + 2, hi);
  for (std::size_t i = 0; i < n; ++i) {
    set(at + 3 + i, text[i]);
  }
  set(at + 3 + n, lo);
  set(at + 4 + n, hi);
  used_.set(used_.get() + (n + 5U));
  lines_.set(lines_.get() + 1);
  if (back_.get() > 0) {
    back_.set(reloco::saturating_sum(back_.get(), 1U) < scroll_limit()
                  ? back_.get() + 1
                  : scroll_limit()); // a scrolled-back view stays on its lines
  }
  invalidate();
}

MICROVIEW_INLINE std::size_t log_view::record_of(std::size_t i) const noexcept {
  // Walk back from the end: the trailing lengths lead from one record to the one before.
  std::size_t end = used_.get();
  for (std::size_t k = lines_.get(); k > reloco::saturating_sum(i, 1U); --k) {
    end -= length_at(end - 2) + 5U;
  }
  return end - length_at(end - 2) - 5U;
}

MICROVIEW_INLINE log_level log_view::write_line(std::size_t i, const reloco::sink &out) const noexcept {
  if (i >= lines_.get()) {
    return log_level::info;
  }
  const std::size_t r = record_of(i);
  const std::size_t n = length_at(r + 1);
  const std::size_t start = (head_.get() + r + 3) % bytes_.size();
  const std::size_t first_part = start + n <= bytes_.size() ? n : bytes_.size() - start;
  out.write(string_view(bytes_.subspan(start, first_part)));
  if (first_part < n) {
    out.write(string_view(bytes_.first(n - first_part))); // the record wraps round the storage
  }
  return static_cast<log_level>(static_cast<unsigned char>(at(r)) & 3U);
}

MICROVIEW_INLINE void log_view::scroll_back(std::ptrdiff_t lines) const noexcept {
  const std::size_t limit = scroll_limit();
  std::size_t want = back_.get();
  if (lines >= 0) {
    want += reloco::checked_cast<std::size_t>(lines).unwrap_or(SIZE_MAX - want);
  } else {
    const std::size_t down =
        reloco::saturating_sum(reloco::checked_cast<std::size_t>(-(lines + 1)).unwrap_or(0), 1U); // INT_MIN-safe
    want = down < want ? want - down : 0;
  }
  want = want < limit ? want : limit;
  if (want != back_.get()) {
    back_.set(want);
    invalidate();
  }
}

MICROVIEW_INLINE void log_view::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = t.list;
  c.fill(c.bounds(), U' ', body);
  const std::size_t h = to_size(size().height);
  const std::size_t last = lines_.get() > back_.get() ? lines_.get() - back_.get() : 0; // one past the newest shown
  const std::size_t first = last > h ? last - h : 0;
  // Walk once from the newest shown record back to the first, then draw forwards from there.
  std::size_t end = used_.get();
  for (std::size_t k = lines_.get(); k > last; --k) {
    end -= length_at(end - 2) + 5U;
  }
  std::size_t r = end;
  for (std::size_t k = last; k > first; --k) {
    r -= length_at(r - 2) + 5U;
  }
  for (std::size_t i = first; i < last; ++i) {
    const log_level level = static_cast<log_level>(static_cast<unsigned char>(at(r)) & 3U);
    const std::size_t n = length_at(r + 1);
    style st = body;
    if (level == log_level::warning) {
      st = theme::overlay(body, t.warning);
    } else if (level == log_level::error) {
      st = theme::overlay(body, t.error);
    } else if (level == log_level::debug) {
      st = theme::overlay(body, t.muted);
    }
    const int y = to_int(i - first);
    const std::size_t start = (head_.get() + r + 3) % bytes_.size();
    const std::size_t first_part = start + n <= bytes_.size() ? n : bytes_.size() - start;
    const int x = c.text({0, y}, string_view(bytes_.subspan(start, first_part)), st);
    if (first_part < n) {
      (void)c.text({x, y}, string_view(bytes_.first(n - first_part)), st);
    }
    r += n + 5U;
  }
  if (back_.get() > 0 && size().width > 4) {
    const style tag{body.bg, body.fg, attr::none};
    (void)c.text({size().width - 3, 0}, " ↑ ", tag);
  }
}

MICROVIEW_INLINE void log_view::handle_event(event &e) const noexcept {
  const std::ptrdiff_t page = size().height > 1 ? size().height - 1 : 1;
  if (e.kind == event_kind::mouse) {
    if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
      scroll_back(e.button == mouse_button::wheel_up ? 3 : -3);
      e.clear();
    }
    return;
  }
  if (e.kind != event_kind::key || e.mods != modifiers::none) {
    return;
  }
  const std::ptrdiff_t all = reloco::checked_cast<std::ptrdiff_t>(lines_.get()).unwrap_or(PTRDIFF_MAX);
  if (e.code == key::up) {
    scroll_back(1);
  } else if (e.code == key::down) {
    scroll_back(-1);
  } else if (e.code == key::page_up) {
    scroll_back(page);
  } else if (e.code == key::page_down) {
    scroll_back(-page);
  } else if (e.code == key::home) {
    scroll_back(all);
  } else if (e.code == key::end) {
    scroll_back(-all);
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE void gauge::describe(description &d) const noexcept {
  d.add("gauge");
  d.add(label_);
  d.add_number(value_.get());
  d.add(unit_.get());
}

MICROVIEW_INLINE MICROVIEW_IMPL(sparkline) MICROVIEW_INLINE MICROVIEW_IMPL(gauge) MICROVIEW_INLINE
    MICROVIEW_IMPL(bar_chart) MICROVIEW_INLINE MICROVIEW_IMPL(log_view)

} // namespace microview
