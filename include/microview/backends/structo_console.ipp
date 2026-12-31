// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "structo_console.hpp"

namespace microview {

MICROVIEW_INLINE detail::console::backend_state::~backend_state() { close(); }

MICROVIEW_INLINE structo_console_backend::~structo_console_backend() { (void)notify_input({}); }

MICROVIEW_INLINE result<void> detail::console::backend_state::open() noexcept {
  if (!screen_ || screen_.columns() == 0 || screen_.rows() == 0) {
    return reloco::unexpected(error::invalid_argument);
  }
  if (const auto r = previous_.resize({}); !r) {
    return r;
  }
  screen_.set_cursor_visible(false);
  open_ = true;
  return {};
}

MICROVIEW_INLINE void detail::console::backend_state::close() noexcept {
  if (!open_) {
    return;
  }
  open_ = false;
  screen_.clear(structo::hw::console_color::light_gray, structo::hw::console_color::black);
  screen_.set_cursor(0, 0);
  screen_.set_cursor_visible(true);
}

MICROVIEW_INLINE capabilities detail::console::backend_state::caps() const noexcept {
  capabilities c;
  const bool rich = options_.glyphs == console_glyphs::rich;
  c.colors = rich ? color_depth::true_color : color_depth::ansi16;
  c.unicode = options_.glyphs != console_glyphs::ascii;
  c.mouse = static_cast<bool>(options_.pointer) ||
            (keyboard_ && keyboard_.capabilities().has(structo::hw::input_class::mouse));
  return c;
}

MICROVIEW_INLINE result<void>
detail::console::backend_state::present(const screen_buffer &frame,
                                        reloco::optional<const link_table &> /*links*/) noexcept {
  // Drawing changes this object, so the loop has the previous frame for itself.
  screen_buffer previous = std::exchange(previous_, screen_buffer(previous_.get_allocator()));
  for_each_change(previous, frame, [this](point p, const cell &c) noexcept { put_cell(p, c, false); });
  previous_ = std::move(previous);
  if (pointer_shown_ && frame.contains(pointer_)) {
    put_cell(pointer_, frame.at(pointer_), true); // the frame may have drawn over it
    drawn_pointer_ = pointer_;
  }
  if (cursor_visible_ && frame.contains(cursor_)) {
    screen_.set_cursor(to_size(cursor_.x), to_size(cursor_.y));
    screen_.set_cursor_visible(true);
  } else {
    screen_.set_cursor_visible(false);
  }
  return previous_.assign(frame);
}

MICROVIEW_INLINE void detail::console::backend_state::show_cursor(point p) noexcept {
  cursor_ = p;
  cursor_visible_ = true;
}

MICROVIEW_INLINE result<bool> detail::console::backend_state::poll_event(event &out, int timeout_ms) noexcept {
  const extent now_size = size();
  if (now_size != reported_size_ && open_) {
    const bool first = reported_size_ == extent{};
    reported_size_ = now_size;
    if (!first) {
      out = event::resized(now_size);
      return true;
    }
  }
  const std::uint64_t start = now_ms();
  std::uint64_t polls = 0;
  for (;;) {
    const result<bool> got = poll_devices(out);
    if (!got) { // values, not got copied: see poll_devices
      return reloco::unexpected(got.error());
    }
    if (*got) {
      return true;
    }
    if (timeout_ms == 0) {
      return false;
    }
    if (timeout_ms > 0) {
      const std::uint64_t limit = reloco::checked_cast<std::uint64_t>(timeout_ms).unwrap_or(0U);
      const bool over = options_.clock ? now_ms() - start >= limit
                                       : ++polls >= reloco::saturating_product(limit, options_.polls_per_ms);
      if (over) {
        return false;
      }
    }
    if (idle_) {
      idle_();
    }
  }
}

MICROVIEW_INLINE bool structo_console_backend::notify_input(input_notify notify) const noexcept {
  // The handles are copied out: the state is not borrowed while a device runs the callback.
  const auto [keyboard, pointer] = [this]() noexcept {
    const auto s = s_.borrow();
    return std::pair<structo::hw::input_device_ref, structo::hw::input_device_ref>(s->keyboard(), s->pointer());
  }();
  const bool keyboard_irq = keyboard && keyboard.capabilities().supports_callback;
  const bool pointer_irq = !pointer || pointer.capabilities().supports_callback;
  if (registered_.get()) { // unregister before the callable changes under a running interrupt
    (void)keyboard.clear_callback();
    if (pointer) {
      (void)pointer.clear_callback();
    }
    registered_.set(false);
  }
  const bool wanted = static_cast<bool>(notify) && keyboard_irq && pointer_irq;
  *notify_.borrow_mut() = wanted ? std::move(notify) : input_notify{};
  if (!wanted) {
    return false;
  }
  const reloco::function_ref<void()> cb(reloco::nontype<&structo_console_backend::input_arrived>, *this);
  if (!keyboard.set_callback(cb) || (pointer && !pointer.set_callback(cb))) {
    (void)keyboard.clear_callback();
    *notify_.borrow_mut() = {};
    return false;
  }
  registered_.set(true);
  return true;
}

MICROVIEW_INLINE std::uint64_t detail::console::backend_state::now_ms() const noexcept {
  const reloco::optional<structo::hw::clock_reader &> clock = options_.clock;
  if (!clock) {
    return backend::system_now_ms();
  }
  const result<reloco::instant> t = clock->now();
  // + 1: 0 means "no clock", and the clock starts at 0.
  return t ? t->duration_since(reloco::instant()).as_millis() + 1U : 0U;
}

MICROVIEW_INLINE void detail::console::backend_state::put_cell(point p, const cell &c, bool pointer) noexcept {
  if (options_.glyphs == console_glyphs::rich) {
    (void)screen_.put_rich(to_size(p.x), to_size(p.y), detail::rich_cell_of(c, pointer));
    if (c.width == 2 && !pointer) {
      structo::hw::console_rich_cell half = detail::rich_cell_of(c, false);
      half.width = 0;
      (void)screen_.put_rich(to_size(p.x + 1), to_size(p.y), half);
    }
    return;
  }
  structo::hw::console_color fg = fg_of(c.st);
  structo::hw::console_color bg = bg_of(c.st);
  if (has(c.st.attrs, attr::reverse) != pointer) {
    const structo::hw::console_color t = fg;
    fg = bg;
    bg = t;
  }
  const char ch = options_.glyphs == console_glyphs::cp437
                      ? detail::to_cp437(c.ch)
                      : (c.ch >= 0x20 && c.ch < 0x7F ? reloco::checked_cast<char>(c.ch).unwrap_or('?') : '?');
  (void)screen_.put_char(to_size(p.x), to_size(p.y), ch, fg, bg);
  if (c.width == 2 && !pointer) {
    (void)screen_.put_char(to_size(p.x + 1), to_size(p.y), ' ', fg, bg); // one byte per cell: no wide glyphs
  }
}

MICROVIEW_INLINE void detail::console::backend_state::show_pointer_now() noexcept {
  if (!options_.show_pointer) {
    return;
  }
  if (!previous_.contains(pointer_)) { // nothing shown yet: the next frame draws it
    pointer_shown_ = true;
    drawn_pointer_ = pointer_;
    return;
  }
  if (pointer_shown_ && drawn_pointer_ != pointer_ && previous_.contains(drawn_pointer_)) {
    const cell under = previous_.at(drawn_pointer_); // copied: put_cell changes the backend
    put_cell(drawn_pointer_, under, false);
  }
  const cell shown = previous_.at(pointer_);
  put_cell(pointer_, shown, true);
  drawn_pointer_ = pointer_;
  pointer_shown_ = true;
}

MICROVIEW_INLINE structo::hw::console_color detail::console::backend_state::fg_of(const style &st) noexcept {
  if (st.fg.is_default()) {
    return has(st.attrs, attr::bold) ? structo::hw::console_color::white : structo::hw::console_color::light_gray;
  }
  std::uint8_t i = downgrade(st.fg, color_depth::ansi16).index();
  if (has(st.attrs, attr::bold) && i < 8) {
    i = reloco::checked_cast<std::uint8_t>(i + 8U).unwrap_or(i);
  }
  return detail::console_color_of(i);
}

MICROVIEW_INLINE result<bool> detail::console::backend_state::poll_device(const structo::hw::input_device_ref &dev,
                                                                          event &out) noexcept {
  if (!dev) {
    return false;
  }
  for (;;) {
    const result<bool> ready = dev.event_ready();
    if (!ready) {
      return reloco::unexpected(ready.error());
    }
    if (!*ready) {
      return false;
    }
    const result<structo::hw::input_event> e = dev.try_read_event();
    if (!e) {
      return reloco::unexpected(e.error());
    }
    if (translate(*e, out)) {
      return true;
    }
  }
}

MICROVIEW_INLINE bool detail::console::backend_state::translate(const structo::hw::input_event &in,
                                                                event &out) noexcept {
  switch (in.type) {
  case structo::hw::input_event_type::key:
    return translate_key(in, out);
  case structo::hw::input_event_type::button:
    return translate_button(in, out);
  case structo::hw::input_event_type::rel:
  case structo::hw::input_event_type::abs:
    return translate_axis(in, out);
  case structo::hw::input_event_type::sync:
    if (pointer_moved_) {
      pointer_moved_ = false;
      show_pointer_now();
      out = event::mouse(mouse_action::move, held_, pointer_, keys_.mods);
      return true;
    }
    return false;
  }
  return false;
}

MICROVIEW_INLINE bool detail::console::backend_state::translate_key(const structo::hw::input_event &in,
                                                                    event &out) noexcept {
  using structo::hw::hid_key;
  const bool down = in.value != static_cast<std::int32_t>(structo::hw::input_key_state::released);
  const auto is = [&in](hid_key k) noexcept { return in.code == static_cast<std::uint16_t>(k); };
  if (is(hid_key::left_shift) || is(hid_key::right_shift)) {
    keys_.shift = down;
  } else if (is(hid_key::left_ctrl) || is(hid_key::right_ctrl)) {
    keys_.ctrl = down;
  } else if (is(hid_key::left_alt) || is(hid_key::right_alt)) {
    keys_.alt = down;
  } else if (is(hid_key::caps_lock)) {
    if (in.value == static_cast<std::int32_t>(structo::hw::input_key_state::pressed)) {
      keys_.caps_lock = !keys_.caps_lock;
    }
    return false;
  } else if (down) {
    return key_down(in.code, out);
  } else {
    return false;
  }
  update_mods();
  return false;
}

MICROVIEW_INLINE bool detail::console::backend_state::key_down(std::uint16_t usage, event &out) noexcept {
  using structo::hw::hid_key;
  struct named {
    hid_key from{};
    key to{};
  };
  static constexpr reloco::array<named, 14> keys{{{hid_key::enter, key::enter},
                                                  {hid_key::escape, key::escape},
                                                  {hid_key::backspace, key::backspace},
                                                  {hid_key::tab, key::tab},
                                                  {hid_key::insert, key::insert},
                                                  {hid_key::delete_key, key::del},
                                                  {hid_key::home, key::home},
                                                  {hid_key::end, key::end},
                                                  {hid_key::page_up, key::page_up},
                                                  {hid_key::page_down, key::page_down},
                                                  {hid_key::up, key::up},
                                                  {hid_key::down, key::down},
                                                  {hid_key::left, key::left},
                                                  {hid_key::right, key::right}}};
  for (const named &n : keys) {
    if (usage == static_cast<std::uint16_t>(n.from)) {
      if (n.to == key::tab && keys_.shift) {
        out = event::key_press(key::back_tab, keys_.mods);
      } else {
        out = event::key_press(n.to, keys_.mods);
      }
      return true;
    }
  }
  const auto f1 = static_cast<std::uint16_t>(hid_key::f1);
  if (usage >= f1 && usage <= static_cast<std::uint16_t>(hid_key::f12)) {
    const std::uint16_t f =
        reloco::checked_cast<std::uint16_t>(static_cast<unsigned>(key::f1) + static_cast<unsigned>(usage) -
                                            static_cast<unsigned>(f1))
            .unwrap_or(static_cast<std::uint16_t>(key::f1));
    out = event::key_press(static_cast<key>(f), keys_.mods);
    return true;
  }
  const bool letter =
      usage >= static_cast<std::uint16_t>(hid_key::a) && usage <= static_cast<std::uint16_t>(hid_key::z);
  // Ctrl and Alt combinations report the plain letter with the modifier, as the terminal backends do.
  const bool chord = keys_.ctrl || keys_.alt;
  const bool upper = !chord && (letter ? keys_.shift != keys_.caps_lock : keys_.shift);
  const char ch = structo::hw::hid_key_to_ascii(usage, letter ? upper : keys_.shift && !chord);
  if (ch < 0x20 || ch >= 0x7F) {
    return false; // no meaning here (modifiers, locks, ...)
  }
  const modifiers m = chord ? keys_.mods : modifiers::none;
  out = event::character(static_cast<char32_t>(static_cast<unsigned char>(ch)), m);
  return true;
}

MICROVIEW_INLINE bool detail::console::backend_state::translate_button(const structo::hw::input_event &in,
                                                                       event &out) noexcept {
  using structo::hw::input_button;
  mouse_button b = mouse_button::none;
  if (in.code == static_cast<std::uint16_t>(input_button::left) ||
      in.code == static_cast<std::uint16_t>(input_button::touch)) {
    b = mouse_button::left;
  } else if (in.code == static_cast<std::uint16_t>(input_button::right)) {
    b = mouse_button::right;
  } else if (in.code == static_cast<std::uint16_t>(input_button::middle)) {
    b = mouse_button::middle;
  } else {
    return false;
  }
  const bool press = in.value != 0;
  held_ = press ? b : (held_ == b ? mouse_button::none : held_);
  if (!pointer_shown_) {
    show_pointer_now(); // a click before any move: show where it is
  }
  out = event::mouse(press ? mouse_action::press : mouse_action::release, b, pointer_, keys_.mods);
  return true;
}

MICROVIEW_INLINE bool detail::console::backend_state::translate_axis(const structo::hw::input_event &in,
                                                                     event &out) noexcept {
  using structo::hw::input_axis;
  const bool rel = in.type == structo::hw::input_event_type::rel;
  if (in.code == static_cast<std::uint16_t>(input_axis::wheel) && rel) {
    if (in.value == 0) {
      return false;
    }
    out = event::mouse(mouse_action::press, in.value > 0 ? mouse_button::wheel_up : mouse_button::wheel_down, pointer_,
                       keys_.mods);
    return true;
  }
  const bool horizontal = in.code == static_cast<std::uint16_t>(input_axis::x);
  if (!horizontal && in.code != static_cast<std::uint16_t>(input_axis::y)) {
    return false;
  }
  const extent s = size();
  const int limit = (horizontal ? s.width : s.height) - 1;
  int &coord = horizontal ? pointer_.x : pointer_.y;
  const std::int64_t wanted = rel ? std::int64_t{coord} + in.value : std::int64_t{in.value};
  const int next =
      wanted < 0 ? 0 : (wanted > limit ? (limit > 0 ? limit : 0) : reloco::checked_cast<int>(wanted).unwrap_or(0));
  if (next != coord) {
    coord = next;
    pointer_moved_ = true;
  }
  return false; // reported at the sync that ends the group
}

} // namespace microview
