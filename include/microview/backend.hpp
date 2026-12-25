// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file backend.hpp
 * @brief `backend`: where frames are shown and input comes from.
 *
 * Backends shipped with microview, needing nothing:
 * - `backends/memory_backend.hpp`: `memory_backend` keeps the last frame and replays queued events (tests);
 * - `backends/ansi_backend.hpp`: `ansi_backend` speaks VT100/xterm escapes over any byte stream (UART, socket, pty);
 * - `backends/posix_terminal.hpp`: `posix_terminal_backend` is `ansi_backend` on a POSIX tty (termios);
 * - `backends/framebuffer.hpp`: `framebuffer_surface` draws cells into 32-bit pixels with a bitmap font (LCDs).
 *
 * And needing a library:
 * - `backends/ncurses_backend.hpp`: `ncurses_backend` (ncursesw);
 * - `backends/sdl2_backend.hpp`, `backends/sdl3_backend.hpp`: a window drawn with `framebuffer_surface` (SDL2/3).
 *
 * Only the first four are part of the core; the others are compiled only where their header is included, and link
 * only through their own CMake targets (`jplcz_microview::ncurses`, `::sdl2`, `::sdl3`).
 */

#include "config.hpp"
#include "event.hpp"
#include "geometry.hpp"
#include "pixmap.hpp"
#include "screen.hpp"
#include "style.hpp"

#include <reloco/fmt.hpp>
#include <reloco/instant.hpp>
#include <reloco/lifetime.hpp>

#include <cstdint>

namespace microview {

struct capabilities {
  color_depth colors{color_depth::ansi16};
  bool unicode{true}; ///< Can show non-ASCII characters (box drawing, ...). Without it views use ASCII fallbacks.
  bool mouse{false};
  graphics_protocol graphics{graphics_protocol::none}; ///< How it shows images (`attach_image`).
};

/**
 * @brief Where frames are shown and input comes from. Shared (Rust's `&self`, as gtk-rs widgets): every operation is
 * `const` and a backend keeps its changing state in cells, so the application driving it and a test feeding it events
 * use it at once. Single-threaded: neither Send nor Sync.
 */
class MICROVIEW_API backend {
public:
  backend() noexcept = default;
  backend(const backend &) = delete;
  backend &operator=(const backend &) = delete;
  backend(backend &&) = delete;
  backend &operator=(backend &&) = delete;
  virtual ~backend();

  /** @brief Takes over the output (raw mode, alternate screen, window, ...). */
  [[nodiscard]] virtual result<void> open() const noexcept = 0;
  /** @brief Gives the output back as it was before `open`. Safe to call when not open. */
  virtual void close() const noexcept = 0;

  [[nodiscard]] virtual extent size() const noexcept = 0;
  [[nodiscard]] virtual capabilities caps() const noexcept = 0;

  /** @brief Shows @p frame; usually only what changed since the previous one. */
  [[nodiscard]] virtual result<void> present(const screen_buffer &frame,
                                             reloco::optional<const link_table &> links) const noexcept = 0;

  /** @brief Shows the text cursor at @p p (screen coordinates) from the next `present`. */
  virtual void show_cursor(point p) const noexcept = 0;
  virtual void hide_cursor() const noexcept = 0;

  /**
   * @brief Waits up to @p timeout_ms (-1: forever, 0: just check) for an event. Returns true with @p out set, false
   * on timeout.
   */
  [[nodiscard]] virtual result<bool> poll_event(event &out, int timeout_ms) const noexcept = 0;

  /**
   * @brief A descriptor that becomes readable when `poll_event` has something, for a `reloco::io` reactor to watch
   * instead of blocking in `poll_event`; -1 when there is none (then poll with a timeout).
   */
  [[nodiscard]] virtual int input_descriptor() const noexcept { return -1; }

  /** @brief Called when input may be ready: from any context, an interrupt handler included. */
  using input_notify = function<void()>;
  /**
   * @brief For a backend with no descriptor whose devices interrupt: asks it to call @p notify whenever new input
   * may be ready, so a loop can sleep until then instead of polling (`io_driver` posts a reactor completion). An
   * empty @p notify stops it. False, and no calls, when the backend cannot; then poll it.
   */
  [[nodiscard]] virtual bool notify_input(input_notify notify) const noexcept;

  /**
   * @brief For an event loop that waits on `input_descriptor()` (a reactor): how many milliseconds from now
   * `poll_event` must be called again even if no more input arrives, because part of a key sequence is waiting
   * (a lone ESC turns into the Escape key then); -1 when nothing waits.
   */
  [[nodiscard]] virtual int pending_input_timeout_ms() const noexcept { return -1; }

  /** @brief Once `pending_input_timeout_ms` passed with no more input: makes keys of what waits; nothing by default. */
  virtual void expire_pending_input() const noexcept {}

  /** @brief Re-reads the screen size now (from a SIGWINCH handler the application installed); nothing by default. */
  virtual void refresh_size() const noexcept {}

  /**
   * @brief Offers @p text to the system clipboard, where there is one (OSC 52 on terminals, SDL's clipboard). The
   * application keeps its own copy too, so cut and paste work everywhere; nothing by default.
   */
  virtual void set_clipboard(string_view text) const noexcept { (void)text; }

  /**
   * @brief Writes the system clipboard's text to @p out and returns true; false when the backend cannot read one (the
   * application then pastes its own copy).
   */
  [[nodiscard]] virtual bool read_clipboard(const reloco::sink &out) const noexcept;

  /** @brief `view_host::attach_image`, for an output that shows images; 0 (none shown) by default. */
  [[nodiscard]] virtual std::uint32_t attach_image(const pixmap &image, extent cells) const noexcept {
    (void)image;
    (void)cells;
    return 0;
  }
  virtual void release_image(std::uint32_t id) const noexcept { (void)id; }

  /**
   * @brief Whether the output lost what it showed since the last call (an inline terminal's rows moved): the
   * application then draws everything again. True once; false by default.
   */
  [[nodiscard]] virtual bool take_redraw() const noexcept { return false; }

  /** @brief Milliseconds on a steady clock, for double clicks; 0 when there is no clock (no double clicks then). */
  [[nodiscard]] virtual std::uint64_t now_ms() const noexcept;
  /** @brief reloco's clock in milliseconds, what `now_ms` returns by default; 0 without one. */
  [[nodiscard]] static std::uint64_t system_now_ms() noexcept;
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "backend.ipp"
#endif
