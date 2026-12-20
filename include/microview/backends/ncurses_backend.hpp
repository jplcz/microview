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

#ifndef NCURSES_WIDECHAR
#define NCURSES_WIDECHAR 1
#endif
#include <curses.h>
#include <sys/ioctl.h>

#include <cstdio>

namespace microview {

class RELOCO_OWNER MICROVIEW_API ncurses_backend final : public backend {
public:
  explicit ncurses_backend(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : previous_(alloc) {}
  ~ncurses_backend() override;
  ncurses_backend(const ncurses_backend &) = delete;
  ncurses_backend &operator=(const ncurses_backend &) = delete;
  ncurses_backend(ncurses_backend &&) = delete;
  ncurses_backend &operator=(ncurses_backend &&) = delete;

  [[nodiscard]] result<void> open() noexcept override;

  void close() noexcept override;

  [[nodiscard]] extent size() const noexcept override;

  [[nodiscard]] capabilities caps() const noexcept override;

  [[nodiscard]] result<void> present(const screen_buffer &frame,
                                     reloco::optional<const link_table &> links) noexcept override;

  void show_cursor(point p) noexcept override;
  void hide_cursor() noexcept override { cursor_visible_ = false; }

  /** @brief Standard input, which ncurses reads (it may hold read-ahead keys too: drain with `poll_event(.., 0)`). */
  [[nodiscard]] int input_descriptor() const noexcept override {
    RELOCO_UNSAFE("stdin is the C library's live stream for the whole program") { return ::fileno(stdin); }
  }

  /**
   * @brief Re-reads the terminal size and resizes ncurses to it: for a program whose own SIGWINCH handler (a
   * `reloco::io::signal_set`) replaced the one ncurses installs. The resize event comes from the next poll.
   */
  void refresh_size() noexcept override;

  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) noexcept override;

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

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "ncurses_backend.ipp"
#endif
