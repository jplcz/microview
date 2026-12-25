// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "ncurses_backend.hpp"

namespace microview {

MICROVIEW_INLINE detail::ncurses::backend_state::~backend_state() { close(); }

MICROVIEW_INLINE result<void> detail::ncurses::backend_state::open() noexcept {
  RELOCO_UNSAFE(
      "ncurses calls on the screen newterm creates, null-checked; stdscr is that screen's while it is current") {
    if (screen_ != nullptr) {
      return {};
    }
    screen_ = ::newterm(nullptr, stdout, stdin); // unlike initscr, fails instead of exiting
    if (screen_ == nullptr) {
      return reloco::unexpected(error::unsupported_operation);
    }
    ::raw();
    ::noecho();
    ::nonl();
    ::keypad(stdscr, TRUE);
    ::set_escdelay(25);
    (void)::curs_set(0);
    if (::has_colors()) {
      ::start_color();
      ::use_default_colors();
    }
    ::mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, nullptr);
    ::mouseinterval(0); // plain presses and releases: the application counts clicks itself
    ::mouseinterval(0);
    return previous_.resize({});
  }
}

MICROVIEW_INLINE void detail::ncurses::backend_state::close() noexcept {
  RELOCO_UNSAFE("ends and frees the screen open() made, once, and nulls it") {
    if (screen_ != nullptr) {
      ::endwin();
      ::delscreen(screen_);
      screen_ = nullptr;
    }
  }
}

MICROVIEW_INLINE extent detail::ncurses::backend_state::size() const noexcept {
  RELOCO_UNSAFE("stdscr is the open screen's window: read only while screen_ is non-null") {
    return screen_ != nullptr ? extent{getmaxx(stdscr), getmaxy(stdscr)} : extent{};
  }
}

MICROVIEW_INLINE capabilities detail::ncurses::backend_state::caps() const noexcept {
  RELOCO_UNSAFE("COLORS is ncurses' global, set by start_color and only read here") {
    color_depth d = color_depth::mono;
    if (screen_ != nullptr && ::has_colors()) {
      d = COLORS >= 256 ? color_depth::palette256 : COLORS >= 16 ? color_depth::ansi16 : color_depth::ansi8;
    }
    return {d, true, true};
  }
}

MICROVIEW_INLINE result<void>
detail::ncurses::backend_state::present(const screen_buffer &frame,
                                        reloco::optional<const link_table &> /*links*/) noexcept {
  RELOCO_UNSAFE("setcchar reads a NUL-terminated wide string of the cell's text and writes the local cchar_t; the "
                "screen is open") {
    const color_depth depth = caps().colors;
    for_each_change(previous_, frame, [depth](point p, const cell &c) noexcept {
      int pair = ::alloc_pair(curses_color(c.st.fg, depth), curses_color(c.st.bg, depth));
      if (pair < 0) {
        pair = 0;
      }
      const reloco::array<wchar_t, 2> text{{static_cast<wchar_t>(c.ch), L'\0'}};
      cchar_t cc{};
      (void)::setcchar(&cc, text.data(), curses_attrs(c.st.attrs), 0, &pair);
      (void)mvadd_wch(p.y, p.x, &cc);
    });
    if (cursor_visible_ && frame.contains(cursor_)) {
      (void)::move(cursor_.y, cursor_.x);
      (void)::curs_set(1);
    } else {
      (void)::curs_set(0);
    }
    (void)::refresh();
    return previous_.assign(frame);
  }
}

MICROVIEW_INLINE void detail::ncurses::backend_state::show_cursor(point p) noexcept {
  cursor_ = p;
  cursor_visible_ = true;
}

MICROVIEW_INLINE void detail::ncurses::backend_state::refresh_size() noexcept {
  RELOCO_UNSAFE("ioctl TIOCGWINSZ writes the local winsize; fileno reads the process' stdout") {
    struct ::winsize ws{};
    if (screen_ == nullptr || ::ioctl(::fileno(stdout), TIOCGWINSZ, &ws) != 0 || ws.ws_row == 0 || ws.ws_col == 0) {
      return;
    }
    if (extent{ws.ws_col, ws.ws_row} != size()) {
      (void)::resizeterm(ws.ws_row, ws.ws_col);
      resize_pending_ = true;
    }
  }
}

MICROVIEW_INLINE result<bool> detail::ncurses::backend_state::poll_event(event &out, int timeout_ms) noexcept {
  RELOCO_UNSAFE("get_wch writes the local wint_t; the screen is open") {
    if (resize_pending_) {
      resize_pending_ = false;
      (void)previous_.resize({});
      out = event::resized(size());
      return true;
    }
    ::timeout(timeout_ms);
    wint_t ch = 0;
    const int r = ::get_wch(&ch);
    if (r == ERR) {
      return false;
    }
    if (r == KEY_CODE_YES) {
      return special(to_int(std::size_t{ch}), out);
    }
    if (ch == 27) { // Escape, or Alt+key when another character follows at once
      ::timeout(0);
      wint_t next = 0;
      if (::get_wch(&next) == OK && next >= 0x20 && next != 0x7F) {
        out = event::character(static_cast<char32_t>(next), modifiers::alt);
      } else {
        out = event::key_press(key::escape);
      }
      return true;
    }
    out = from_char(static_cast<char32_t>(ch));
    return true;
  }
}

MICROVIEW_INLINE attr_t detail::ncurses::backend_state::curses_attrs(attr a) noexcept {
  attr_t r = A_NORMAL;
  r |= has(a, attr::bold) ? A_BOLD : 0;
  r |= has(a, attr::dim) ? A_DIM : 0;
  r |= has(a, attr::italic) ? A_ITALIC : 0;
  r |= has(a, attr::underline) ? A_UNDERLINE : 0;
  r |= has(a, attr::blink) ? A_BLINK : 0;
  r |= has(a, attr::reverse) ? A_REVERSE : 0;
  return r;
}

MICROVIEW_INLINE event detail::ncurses::backend_state::from_char(char32_t c) noexcept {
  switch (c) {
  case 13:
  case 10:
    return event::key_press(key::enter);
  case 9:
    return event::key_press(key::tab);
  case 8:
  case 127:
    return event::key_press(key::backspace);
  default:
    break;
  }
  if (c >= 1 && c <= 26) {
    return event::character(U'a' + c - 1, modifiers::ctrl);
  }
  return event::character(c);
}

MICROVIEW_INLINE bool detail::ncurses::backend_state::special(int code, event &out) noexcept {
  if (code >= KEY_F(1) && code <= KEY_F(12)) {
    static constexpr reloco::array<key, 12> f_keys{{key::f1, key::f2, key::f3, key::f4, key::f5, key::f6, key::f7,
                                                    key::f8, key::f9, key::f10, key::f11, key::f12}};
    out = event::key_press(f_keys[to_size(code - KEY_F(1))]);
    return true;
  }
  switch (code) {
  case KEY_UP:
    out = event::key_press(key::up);
    return true;
  case KEY_DOWN:
    out = event::key_press(key::down);
    return true;
  case KEY_LEFT:
    out = event::key_press(key::left);
    return true;
  case KEY_RIGHT:
    out = event::key_press(key::right);
    return true;
  case KEY_HOME:
    out = event::key_press(key::home);
    return true;
  case KEY_END:
    out = event::key_press(key::end);
    return true;
  case KEY_PPAGE:
    out = event::key_press(key::page_up);
    return true;
  case KEY_NPAGE:
    out = event::key_press(key::page_down);
    return true;
  case KEY_IC:
    out = event::key_press(key::insert);
    return true;
  case KEY_DC:
    out = event::key_press(key::del);
    return true;
  case KEY_BACKSPACE:
    out = event::key_press(key::backspace);
    return true;
  case KEY_ENTER:
    out = event::key_press(key::enter);
    return true;
  case KEY_BTAB:
    out = event::key_press(key::back_tab, modifiers::shift);
    return true;
  case KEY_RESIZE:
    (void)previous_.resize({});
    out = event::resized(size());
    return true;
  case KEY_MOUSE:
    return mouse(out);
  default:
    return false;
  }
}

MICROVIEW_INLINE bool detail::ncurses::backend_state::mouse(event &out) noexcept {
  RELOCO_UNSAFE("getmouse writes the local MEVENT") {
    MEVENT me{};
    if (::getmouse(&me) != OK) {
      return false;
    }
    const point p{me.x, me.y};
    const mmask_t b = me.bstate;
    if ((b & BUTTON4_PRESSED) != 0) {
      out = event::mouse(mouse_action::press, mouse_button::wheel_up, p);
    } else if ((b & BUTTON5_PRESSED) != 0) {
      out = event::mouse(mouse_action::press, mouse_button::wheel_down, p);
    } else if ((b & (BUTTON1_PRESSED | BUTTON2_PRESSED | BUTTON3_PRESSED)) != 0) {
      out = event::mouse(mouse_action::press, button_of(b), p);
    } else if ((b & (BUTTON1_RELEASED | BUTTON2_RELEASED | BUTTON3_RELEASED)) != 0) {
      out = event::mouse(mouse_action::release, button_of(b), p);
    } else {
      out = event::mouse(mouse_action::move, mouse_button::left, p);
    }
    return true;
  }
}

} // namespace microview
