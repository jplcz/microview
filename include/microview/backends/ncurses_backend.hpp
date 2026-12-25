// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file ncurses_backend.hpp
 * @brief `ncurses_backend`: output and input through ncursesw, for terminals the built-in ANSI backend does not
 * know. Link `jplcz_microview::ncurses`.
 *
 * Unlike microview's own backends, ncurses itself installs handlers for SIGWINCH, SIGTSTP and SIGINT when the
 * screen is opened, and it needs the program to call `setlocale(LC_ALL, "")` first to show non-ASCII characters;
 * microview does neither for you. Prefer `posix_terminal_backend` when those matter.
 */

#include "../backend.hpp"
#include <reloco/cell.hpp>

#ifndef NCURSES_WIDECHAR
#define NCURSES_WIDECHAR 1
#endif
#include <curses.h>
#include <sys/ioctl.h>

#include <cstdio>

namespace microview {

namespace detail::ncurses {

// What a ncurses_backend changes as it draws and reads (Rust: its RefCell's contents), lent per call.
class RELOCO_OWNER MICROVIEW_API backend_state {
public:
  explicit backend_state(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : previous_(alloc) {}
  ~backend_state();
  backend_state(const backend_state &) = delete;
  backend_state &operator=(const backend_state &) = delete;

  [[nodiscard]] result<void> open() noexcept;

  void close() noexcept;

  [[nodiscard]] extent size() const noexcept;

  [[nodiscard]] capabilities caps() const noexcept;

  [[nodiscard]] result<void> present(const screen_buffer &frame, reloco::optional<const link_table &> links) noexcept;

  void show_cursor(point p) noexcept;
  void hide_cursor() noexcept { cursor_visible_ = false; }

  [[nodiscard]] int input_descriptor() const noexcept {
    RELOCO_UNSAFE("stdin is the C library's live stream for the whole program") { return ::fileno(stdin); }
  }

  void refresh_size() noexcept;

  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) noexcept;

private:
  [[nodiscard]] static short curses_color(color c, color_depth depth) noexcept {
    const color d = downgrade(c, depth);
    return d.is_default() ? short{-1} : static_cast<short>(d.index());
  }

  [[nodiscard]] static attr_t curses_attrs(attr a) noexcept;

  [[nodiscard]] static event from_char(char32_t c) noexcept;

  bool special(int code, event &out) noexcept;

  bool mouse(event &out) noexcept;

  [[nodiscard]] static mouse_button button_of(mmask_t b) noexcept {
    if ((b & (BUTTON2_PRESSED | BUTTON2_RELEASED)) != 0) {
      return mouse_button::middle;
    }
    if ((b & (BUTTON3_PRESSED | BUTTON3_RELEASED)) != 0) {
      return mouse_button::right;
    }
    return mouse_button::left;
  }

  screen_buffer previous_;
  // the ncurses screen, a C library handle this backend owns.
  SCREEN *screen_{nullptr};
  point cursor_{};
  bool cursor_visible_{false};
  bool resize_pending_{false};
};

} // namespace detail::ncurses

/** @brief Shared, as every `backend`: its state is in a `ref_cell` lent to each call. */
class RELOCO_OWNER MICROVIEW_API ncurses_backend final : public backend {
public:
  explicit ncurses_backend(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : s_(std::in_place, alloc) {}
  ~ncurses_backend() override = default;
  ncurses_backend(const ncurses_backend &) = delete;
  ncurses_backend &operator=(const ncurses_backend &) = delete;
  ncurses_backend(ncurses_backend &&) = delete;
  ncurses_backend &operator=(ncurses_backend &&) = delete;

  [[nodiscard]] result<void> open() const noexcept override { return s_.borrow_mut()->open(); }
  void close() const noexcept override { s_.borrow_mut()->close(); }
  [[nodiscard]] extent size() const noexcept override { return s_.borrow()->size(); }
  [[nodiscard]] capabilities caps() const noexcept override { return s_.borrow()->caps(); }
  [[nodiscard]] result<void> present(const screen_buffer &frame,
                                     reloco::optional<const link_table &> links) const noexcept override {
    return s_.borrow_mut()->present(frame, links);
  }
  void show_cursor(point p) const noexcept override { s_.borrow_mut()->show_cursor(p); }
  void hide_cursor() const noexcept override { s_.borrow_mut()->hide_cursor(); }
  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) const noexcept override {
    return s_.borrow_mut()->poll_event(out, timeout_ms);
  }
  [[nodiscard]] int input_descriptor() const noexcept override { return s_.borrow()->input_descriptor(); }
  void refresh_size() const noexcept override { s_.borrow_mut()->refresh_size(); }

private:
  reloco::ref_cell<detail::ncurses::backend_state> s_;
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "ncurses_backend.ipp"
#endif
