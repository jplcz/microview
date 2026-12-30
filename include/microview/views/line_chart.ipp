// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "dashboard.hpp"
#include "line_chart.hpp"

#include <reloco/array.hpp>
#include <reloco/bit_ops.hpp>
#include <reloco/int_ops.hpp>

namespace microview {

namespace detail::chart {

struct label : dashboard::bounded_text<32> {
  label() noexcept = default;
  label(std::int64_t v, string_view unit) noexcept { microfmt::format_to(as_sink(), "{}{}", v, unit); }
};

// @p samples ago, in the greatest unit that still tells labels of one chart apart.
[[nodiscard]] inline label time_ago(std::size_t samples, std::uint32_t interval) noexcept {
  label l;
  if (samples == 0) {
    l.append("now");
  } else if (interval == 0) {
    microfmt::format_to(l.as_sink(), "-{}", samples);
  } else if (const std::uint64_t ms = reloco::saturating_product(std::uint64_t{samples}, std::uint64_t{interval});
             ms < 1000) {
    microfmt::format_to(l.as_sink(), "-{}ms", ms);
  } else if (ms < 120'000) {
    microfmt::format_to(l.as_sink(), "-{}s", ms / 1000);
  } else if (ms < 7'200'000) {
    microfmt::format_to(l.as_sink(), "-{}m{:02}s", ms / 60'000, ms / 1000 % 60);
  } else {
    microfmt::format_to(l.as_sink(), "-{}h{:02}m", ms / 3'600'000, ms / 60'000 % 60);
  }
  return l;
}

// The dot of a Braille cell at column @p x (0 or 1) and row @p y from below (0 to 3), as its bit from U+2800.
[[nodiscard]] constexpr std::uint32_t dot_bit(std::size_t x, std::uint64_t y) noexcept {
  constexpr reloco::array<std::uint32_t, 8> bits{{0x40, 0x04, 0x02, 0x01, 0x80, 0x20, 0x10, 0x08}};
  return bits[(x & 1U) * 4U + (y & 3U)];
}

} // namespace detail::chart

// ---- chart_series ---------------------------------------------------------------------------------------------

MICROVIEW_INLINE reloco::optional<std::int64_t> chart_series::ago(std::size_t age) const noexcept {
  if (age >= count_.get()) {
    return reloco::nullopt;
  }
  const std::size_t next = next_.get(); // below the capacity, and count_ is at most that
  if (next > age) {
    return samples_[next - age - 1];
  }
  return samples_.last(reloco::saturating_sum(age - next, std::size_t{1})).front(); // from the end of the memory
}

MICROVIEW_INLINE void chart_series::push(std::int64_t v) const noexcept {
  if (samples_.empty()) {
    return;
  }
  samples_[next_.get()] = v;
  next_.set(next_.get() < samples_.size() - 1 ? next_.get() + 1 : 0);
  count_.set(count_.get() < samples_.size() ? count_.get() + 1 : samples_.size());
}

MICROVIEW_INLINE void chart_series::push_total(std::uint64_t total) const noexcept {
  const std::uint64_t grown = reloco::wrapping_sub(total, total_.get()); // a counter may wrap around
  const bool known = has_total_.replace(true);
  total_.set(total);
  if (known) {
    push(grown > std::uint64_t{INT64_MAX} ? INT64_MAX : static_cast<std::int64_t>(grown));
  }
}

// ---- line_chart -----------------------------------------------------------------------------------------------

MICROVIEW_INLINE void line_chart::sampled(std::size_t line) const noexcept {
  if (line == 0) { // the marker stays on its sample, and a chart that is scrolled back on what it shows
    if (back_.get() > 0) {
      scroll_to(back_.get() + 1);
    }
    if (const reloco::optional<std::size_t> m = marker_.get(); m) {
      const std::size_t age = *m < longest() ? *m + 1 : *m;
      marker_.set(age < longest() ? reloco::optional<std::size_t>(age) : reloco::nullopt);
    }
  }
  invalidate();
}

MICROVIEW_INLINE void line_chart::push(std::size_t line, std::int64_t v) const noexcept {
  if (line < lines_.size()) {
    lines_[line].push(v);
    sampled(line);
  }
}

MICROVIEW_INLINE void line_chart::push_total(std::size_t line, std::uint64_t total) const noexcept {
  if (line < lines_.size()) {
    lines_[line].push_total(total);
    sampled(line);
  }
}

MICROVIEW_INLINE void line_chart::clear() const noexcept {
  for (const chart_series &s : lines_) {
    s.clear();
  }
  back_.set(0);
  marker_.set(reloco::nullopt);
  invalidate();
}

MICROVIEW_INLINE std::size_t line_chart::longest() const noexcept {
  std::size_t n = 0;
  for (const chart_series &s : lines_) {
    n = s.size() > n ? s.size() : n;
  }
  return n;
}

MICROVIEW_INLINE std::size_t line_chart::samples_to(std::size_t dots) const noexcept {
  const int z = zoom_.get();
  return z < 0 ? dots >> (0U - static_cast<unsigned>(z))
               : reloco::saturating_product(dots, std::size_t{1} << static_cast<unsigned>(z));
}

MICROVIEW_INLINE std::size_t line_chart::dots_to(std::size_t samples) const noexcept {
  const int z = zoom_.get();
  return z < 0 ? reloco::saturating_product(samples, std::size_t{1} << (0U - static_cast<unsigned>(z)))
               : samples >> static_cast<unsigned>(z);
}

MICROVIEW_INLINE void line_chart::set_zoom(int z) const noexcept {
  zoom_.set(z < min_zoom ? min_zoom : (z > max_zoom ? max_zoom : z));
  invalidate();
}

MICROVIEW_INLINE void line_chart::scroll_to(std::size_t back) const noexcept {
  const std::size_t n = longest();
  back_.set(back < n ? back : (n == 0 ? 0 : n - 1));
  invalidate();
}

// Zooms so that the sample at @p dot, counted from the right edge, stays there.
MICROVIEW_INLINE void line_chart::zoom_at(int step, std::size_t dot) const noexcept {
  if (step > 0 && samples_to(1) >= longest()) {
    return; // all of it is in one column already
  }
  const std::size_t age = reloco::saturating_sum(back_.get(), samples_to(dot));
  set_zoom(zoom_.get() + step);
  const std::size_t right = samples_to(dot);
  scroll_to(back_.get() == 0 && dot == 0 ? 0 : (age > right ? age - right : 0));
}

MICROVIEW_INLINE line_chart::extremes line_chart::shown(std::size_t dots) const noexcept {
  extremes r{};
  if (fixed_.get()) {
    r.take(lo_.get());
    r.take(hi_.get());
    return r;
  }
  const std::size_t end = reloco::saturating_sum(back_.get(), samples_to(dots));
  std::size_t shown_lines = 0;
  for (const chart_series &s : lines_) {
    if (shown_lines++ == max_lines) {
      break;
    }
    for (std::size_t age = back_.get(); age < end && age < s.size(); ++age) {
      r.take(s.ago(age).value_or(0));
    }
  }
  return r;
}

// A column shows its samples and the first one of the column to its left, which joins the two.
MICROVIEW_INLINE line_chart::stroke line_chart::stroke_at(const chart_series &s, std::size_t dot, const extremes &range,
                                                          std::uint64_t rows) const noexcept {
  const auto row_of = [&range, rows](std::int64_t v) noexcept {
    return range.lo == range.hi ? rows / 2 : detail::dashboard::scale(v, range.lo, range.hi, rows - 1U);
  };
  const std::size_t first = reloco::saturating_sum(back_.get(), samples_to(dot));
  stroke out{};
  if (zoom_.get() >= 0) {
    extremes e{};
    const std::size_t last = reloco::saturating_sum(first, samples_to(1));
    for (std::size_t age = first; age <= last && age < s.size(); ++age) {
      if (age == last && !e.any) {
        break;
      }
      e.take(s.ago(age).value_or(0));
    }
    return e.any ? stroke{row_of(e.lo), row_of(e.hi), true} : out;
  }
  const reloco::optional<std::int64_t> newer = s.ago(first);
  if (!newer) {
    return out;
  }
  const std::uint64_t dots = std::uint64_t{1} << (0U - static_cast<unsigned>(zoom_.get()));
  const std::uint64_t part = dot & (dots - 1);
  const std::uint64_t a = row_of(*newer);
  const reloco::optional<std::int64_t> older = s.ago(first + 1);
  if (!older) {
    return part == 0 ? stroke{a, a, true} : out;
  }
  const std::uint64_t b = row_of(*older);
  const auto between = [a, b, dots](std::uint64_t at) noexcept { // rows are some thousands at most
    return b >= a ? reloco::saturating_sum(a, reloco::saturating_product(b - a, at) / dots)
                  : a - reloco::saturating_product(a - b, at) / dots;
  };
  const std::uint64_t here = between(part);
  const std::uint64_t next = between(part + 1); // the next column draws this one itself
  if (next > here) {
    return stroke{here, next - 1, true};
  }
  return stroke{next < here ? next + 1 : here, here, true};
}

MICROVIEW_INLINE color line_chart::color_of(std::size_t line, const theme &t) const noexcept {
  if (!lines_[line].fg().is_default()) {
    return lines_[line].fg();
  }
  if (line == 0) {
    return t.chart_color();
  }
  constexpr reloco::array<color, 7> others{{color::light_red(), color::light_green(), color::yellow(),
                                            color::light_magenta(), color::light_cyan(), color::white(),
                                            color::light_blue()}};
  return others[(line - 1) % others.size()];
}

MICROVIEW_INLINE void line_chart::draw_legend(canvas &c, const style &body) const noexcept {
  const std::size_t at = marker_.get().value_or(0);
  int x = 0;
  for (std::size_t i = 0; i < lines_.size() && i < max_lines && x < size().width; ++i) {
    const style ink = detail::dashboard::colored(body, color_of(i, c.colors()));
    x += c.text({x, 0}, "● ", ink);
    x += c.text({x, 0}, lines_[i].name(), body);
    if (const reloco::optional<std::int64_t> v = lines_[i].ago(at)) {
      const detail::chart::label value(*v, unit_.get());
      x += c.text({x, 0}, " ", body);
      x += c.text({x, 0}, value.view(), ink);
    }
    x += 2;
  }
  if (marker_.get()) {
    const detail::chart::label when = detail::chart::time_ago(at, interval_.get());
    const int w = text_width(when.view());
    if (x + w <= size().width) {
      (void)c.text({size().width - w, 0}, when.view(), theme::overlay(body, c.colors().muted));
    }
  }
}

MICROVIEW_INLINE void line_chart::draw_times(canvas &c, int left, const style &muted) const noexcept {
  const int y = size().height - 1;
  const int width = size().width - left;
  const detail::chart::label right = detail::chart::time_ago(back_.get(), interval_.get());
  const int right_width = text_width(right.view());
  const std::size_t dots = to_size(width) * 2U;
  const detail::chart::label oldest =
      detail::chart::time_ago(reloco::saturating_sum(back_.get(), samples_to(dots)), interval_.get());
  const int left_width = text_width(oldest.view());
  if (left_width + 1 + right_width <= width) {
    (void)c.text({left, y}, oldest.view(), muted);
  }
  if (right_width <= width) {
    (void)c.text({left + width - right_width, y}, right.view(), muted);
  }
}

MICROVIEW_INLINE void line_chart::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = body_style(t);
  const style muted = theme::overlay(body, t.muted);
  c.fill(c.bounds(), U' ', body);
  const int height = size().height - 2; // the names above, the times below
  if (height <= 0 || size().width <= 0) {
    return;
  }
  // The scale is as wide as the labels of all that would fit without it: those of the part beside it are no wider.
  const extremes whole = shown(to_size(size().width) * 2U);
  const detail::chart::label most(whole.hi, unit_.get());
  const detail::chart::label least(whole.lo, unit_.get());
  const int highest = text_width(most.view());
  const int lowest = text_width(least.view());
  int left = (highest > lowest ? highest : lowest) + 1;
  left = whole.any && left * 2 <= size().width ? left : 0; // no scale in a narrow view
  plot_left_.set(left);
  const extremes range = shown(to_size(size().width - left) * 2U);
  if (left > 0) {
    const detail::chart::label top(range.hi, unit_.get());
    const detail::chart::label bottom(range.lo, unit_.get());
    const int top_width = text_width(top.view());
    const int bottom_width = text_width(bottom.view());
    (void)c.text({left - 1 - top_width, 1}, top.view(), muted);
    if (height > 1) {
      (void)c.text({left - 1 - bottom_width, height}, bottom.view(), muted);
    }
  }
  const int width = size().width - left;
  const std::uint64_t rows = to_size(height) * 4U;
  const std::size_t lines = lines_.size() < max_lines ? lines_.size() : max_lines;
  reloco::optional<std::size_t> marked{}; // the cell of the marker, from the right
  if (const reloco::optional<std::size_t> m = marker_.get(); m && *m >= back_.get()) {
    marked = dots_to(*m - back_.get()) / 2U;
  }
  for (int x = 0; x < width; ++x) {
    const std::size_t cell = to_size(width - 1 - x);
    reloco::array<reloco::array<stroke, 2>, max_lines> strokes{}; // the right and the left dots
    for (std::size_t i = 0; range.any && i < lines; ++i) {
      strokes[i][0] = stroke_at(lines_[i], cell * 2U, range, rows);
      strokes[i][1] = stroke_at(lines_[i], cell * 2U + 1U, range, rows);
    }
    const bool marks = marked && *marked == cell;
    for (int y = 0; y < height; ++y) {
      const std::uint64_t base = to_size(height - 1 - y) * 4U;
      std::uint32_t dots = 0;
      color ink{};
      for (std::size_t i = 0; i < lines; ++i) {
        for (std::size_t half = 0; half < 2; ++half) {
          const stroke &s = strokes[i][half];
          for (std::uint64_t row = 0; s.any && row < 4; ++row) {
            if (base + row >= s.from && base + row <= s.to) {
              dots |= detail::chart::dot_bit(1U - half, row);
              ink = color_of(i, t); // the last line is in front
            }
          }
        }
      }
      if (dots != 0) {
        style st = detail::dashboard::colored(body, ink);
        st.attrs = marks ? st.attrs | attr::reverse : st.attrs;
        (void)c.put({left + x, y + 1}, static_cast<char32_t>(0x2800U + dots), st);
      } else if (marks) {
        (void)c.put({left + x, y + 1}, U'│', muted);
      }
    }
  }
  draw_legend(c, body);
  draw_times(c, left, muted);
}

MICROVIEW_INLINE void line_chart::handle_event(event &e) const noexcept {
  const int width = size().width - plot_left_.get();
  if (e.kind == event_kind::mouse) {
    if (e.pos.x < plot_left_.get() || e.pos.x >= size().width) {
      return;
    }
    const std::size_t dot = to_size(size().width - 1 - e.pos.x) * 2U;
    if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
      zoom_at(e.button == mouse_button::wheel_up ? -1 : 1, dot);
    } else if (e.button == mouse_button::left && e.action == mouse_action::press) {
      const std::size_t age = reloco::saturating_sum(back_.get(), samples_to(dot));
      set_marker(age < longest() ? reloco::optional<std::size_t>(age) : reloco::nullopt);
    } else {
      return;
    }
    e.clear();
    return;
  }
  if (e.kind != event_kind::key) {
    return;
  }
  const std::size_t cell = samples_to(2) > 0 ? samples_to(2) : 1;
  const std::size_t page = samples_to(to_size(width > 1 ? width - 1 : 1) * 2U);
  const std::size_t back = back_.get();
  const auto newer = [](std::size_t from, std::size_t by) noexcept { return from > by ? from - by : 0; };
  if (e.is_char(U'+') || e.is_char(U'=')) {
    zoom_at(-1, 0);
  } else if (e.is_char(U'-')) {
    zoom_at(1, 0);
  } else if (e.is_key(key::left)) {
    scroll_to(reloco::saturating_sum(back, cell));
  } else if (e.is_key(key::right)) {
    scroll_to(newer(back, cell));
  } else if (e.is_key(key::page_up)) {
    scroll_to(reloco::saturating_sum(back, page));
  } else if (e.is_key(key::page_down)) {
    scroll_to(newer(back, page));
  } else if (e.is_key(key::home)) {
    scroll_to(newer(longest(), page));
  } else if (e.is_key(key::end)) {
    scroll_to(0);
  } else if (e.is_key(key::left, modifiers::shift) || e.is_key(key::right, modifiers::shift)) {
    if (longest() == 0) {
      return;
    }
    const std::size_t at = marker_.get().value_or(back);
    const std::size_t to = e.code == key::right ? newer(at, 1) : (at < longest() - 1 ? at + 1 : longest() - 1);
    set_marker(to);
    // Keeps the marker in view.
    const std::size_t across = samples_to(to_size(width > 1 ? width - 1 : 1) * 2U);
    if (to < back) {
      scroll_to(to);
    } else if (to - back > across) {
      scroll_to(to - across);
    }
  } else if (e.is_key(key::escape) && marker_.get()) {
    set_marker(reloco::nullopt);
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE void line_chart::describe(description &d) const noexcept {
  d.add("line chart");
  for (std::size_t i = 0; i < lines_.size() && i < max_lines; ++i) {
    d.add(lines_[i].name());
    if (const reloco::optional<std::int64_t> v = lines_[i].ago(marker_.get().value_or(0))) {
      d.add_number(*v);
      d.add(unit_.get());
    }
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(line_chart)

} // namespace microview
