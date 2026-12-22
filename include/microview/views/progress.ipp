// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "progress.hpp"

namespace microview {

MICROVIEW_INLINE void progress_bar::describe(description &d) const noexcept {
  d.add("progress");
  d.add_number(value_.get());
}

MICROVIEW_INLINE void progress_bar::set_busy(bool busy) const noexcept {
  if (busy == busy_.get()) {
    return;
  }
  busy_.set(busy);
  frame_.set(0);
  if (!busy) {
    anim_.stop();
  }
  invalidate();
}

MICROVIEW_INLINE int progress_bar::permille() const noexcept {
  if (max_.get() == min_.get()) {
    return 1000;
  }
  // In biased unsigned numbers, so that even the widest range does not overflow.
  const std::uint64_t span = detail::biased(max_.get()) - detail::biased(min_.get());
  const std::uint64_t done = detail::biased(value_.get()) - detail::biased(min_.get());
  const std::uint64_t pm = span > UINT64_MAX / 1000U ? done / (span / 1000U) : done * 1000U / span;
  return static_cast<int>((pm > 1000U ? 1000U : pm) % 1001U);
}

MICROVIEW_INLINE void progress_bar::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const int w = size().width;
  if (busy_.get()) {
    draw_busy(c, t, w);
    return;
  }
  const int filled = to_int(to_size(w) * to_size(permille()) / 1000U);
  reloco::array<char, 8> label{};
  std::size_t n = 0;
  if (show_percent_.get()) {
    const int pct = permille() / 10;
    if (pct >= 100) {
      label[n++] = '1';
    }
    if (pct >= 10) {
      label[n++] = static_cast<char>('0' + ((pct / 10) % 10));
    }
    label[n++] = static_cast<char>('0' + (pct % 10));
    label[n++] = '%';
  }
  const int lx = (w - to_int(n)) / 2;
  for (int x = 0; x < w; ++x) {
    const bool done = x < filled;
    const style &st = done ? t.progress : t.list;
    const int li = x - lx;
    if (li >= 0 && li < to_int(n)) {
      (void)c.put({x, 0}, static_cast<char32_t>(static_cast<unsigned char>(label[to_size(li)])), st);
    } else {
      (void)c.put({x, 0}, done ? U'█' : U'░', st);
    }
  }
}

MICROVIEW_INLINE void progress_bar::draw_busy(canvas &c, const theme &t, int w) const noexcept {
  if (!anim_.pending()) {
    (void)anim_.start(80, true);
  }
  const int block = w / 5 > 0 ? w / 5 : 1;
  const int room = w - block > 0 ? w - block : 0;
  const int period = room > 0 ? 2 * room : 1;
  const int at =
      reloco::checked_cast<int>(frame_.get() % reloco::checked_cast<unsigned>(period).unwrap_or(1U)).unwrap_or(0);
  const int x0 = at <= room ? at : period - at;
  for (int x = 0; x < w; ++x) {
    const bool on = x >= x0 && x < x0 + block;
    (void)c.put({x, 0}, on ? U'█' : U'░', on ? t.progress : t.list);
  }
}

MICROVIEW_INLINE void spin_box::describe(description &d) const noexcept {
  d.add("spin box");
  d.add_number(value_.get());
}

MICROVIEW_INLINE void spin_box::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &st = focused() ? t.input_focused : t.input;
  c.fill(c.bounds(), U' ', st);
  reloco::array<char, 24> digits{};
  const std::size_t n = format(digits);
  const int w = size().width;
  (void)c.text({w - 2 - to_int(n), 0}, string_view(digits.data(), n), st);
  (void)c.put({w - 2, 0}, U'▲', t.button);
  (void)c.put({w - 1, 0}, U'▼', t.button);
}

MICROVIEW_INLINE void spin_box::handle_event(event &e) const noexcept {
  const std::int64_t old = value_.get();
  if (e.kind == event_kind::mouse) {
    if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
      step(e.button == mouse_button::wheel_up ? 1 : -1);
    } else if (e.action == mouse_action::press && e.button == mouse_button::left && e.pos.x >= size().width - 2) {
      step(e.pos.x == size().width - 2 ? 1 : -1);
    } else {
      return;
    }
  } else if (e.is_key(key::up) || e.is_key(key::down)) {
    step(e.code == key::up ? 1 : -1);
  } else if (e.is_key(key::page_up) || e.is_key(key::page_down)) {
    step(e.code == key::page_up ? 10 : -10);
  } else if (e.is_key(key::home)) {
    set_value(min_.get());
  } else if (e.is_key(key::end)) {
    set_value(max_.get());
  } else if (e.code == key::character && e.mods == modifiers::none && e.ch >= U'0' && e.ch <= U'9') {
    type_digit(static_cast<int>((e.ch - U'0') % 10U));
  } else if (e.is_char(U'-') && min_.get() < 0) {
    const std::int64_t from = typing_.get() ? typed_.get() : value_.get();
    typed_.set(from == INT64_MIN ? INT64_MAX : -from);
    typing_.set(true);
    apply_typed();
  } else if (e.is_key(key::backspace)) {
    typed_.set((typing_.get() ? typed_.get() : value_.get()) / 10);
    typing_.set(true);
    apply_typed();
  } else {
    return;
  }
  e.clear();
  if (value_.get() != old && change_command_.get() != 0) {
    e = event::make_command(change_command_.get());
  }
}

MICROVIEW_INLINE void spin_box::type_digit(int d) const noexcept {
  if (!typing_.get()) {
    typed_.set(0);
    typing_.set(true);
  }
  // The largest magnitude worth typing (the magnitude of INT64_MIN is capped to INT64_MAX).
  const std::int64_t below = min_.get() >= 0 ? 0 : (min_.get() == INT64_MIN ? INT64_MAX : -min_.get());
  const std::int64_t room = max_.get() > below ? max_.get() : below;
  const bool negative = typed_.get() < 0;
  const std::int64_t magnitude = negative ? -typed_.get() : typed_.get();
  if (magnitude > (room - d) / 10) {
    return;
  }
  typed_.set(negative ? -(magnitude * 10 + d) : magnitude * 10 + d);
  apply_typed();
}

MICROVIEW_INLINE std::size_t spin_box::format(reloco::array<char, 24> &out) const noexcept {
  // Digits from the right, then the sign; the magnitude of INT64_MIN fits an unsigned number.
  std::uint64_t m = detail::magnitude(value_.get());
  std::size_t at = out.size();
  do {
    out[--at] = static_cast<char>('0' + (m % 10U));
    m /= 10U;
  } while (m != 0 && at > 1);
  if (value_.get() < 0) {
    out[--at] = '-';
  }
  const std::size_t n = out.size() - at;
  for (std::size_t i = 0; i < n; ++i) {
    out[i] = out[at + i];
  }
  return n;
}

MICROVIEW_INLINE progress_bar::~progress_bar() = default;

MICROVIEW_INLINE MICROVIEW_IMPL(progress_bar) MICROVIEW_INLINE MICROVIEW_IMPL(spin_box)

} // namespace microview
