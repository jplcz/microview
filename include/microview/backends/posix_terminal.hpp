// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file posix_terminal.hpp
 * @brief `posix_terminal_backend`: `ansi_backend` on a POSIX tty, with termios raw mode and no library underneath.
 *
 * Like reloco, microview never changes signal actions by itself: there is no SIGWINCH handler. The size is read
 * (`TIOCGWINSZ`) on every `poll_event`, so a resize shows up with the next event or timeout; poll with a timeout,
 * or, for an immediate redraw, add SIGWINCH to a `reloco::io::signal_set` and call `refresh_size()` from it. A
 * serial tty often reports no size at all (0 x 0): then the terminal itself is asked, as with
 * `ansi_options::query_size`.
 *
 * Raw mode turns off `ISIG`, so Ctrl+C and Ctrl+Z arrive as keys, as full-screen programs expect; set
 * `terminal_signals` to keep the terminal sending SIGINT/SIGTSTP instead.
 */

#include "../config.hpp"

#if MICROVIEW_HAS_POSIX

#include "ansi_backend.hpp"

#include <termios.h>

namespace microview {

struct RELOCO_COPYABLE posix_terminal_options {
  int input_fd{0};
  int output_fd{1};
  bool detect{true};            ///< Pick colors and Unicode from $COLORTERM, $TERM and the locale variables.
  bool terminal_signals{false}; ///< Keep ISIG: Ctrl+C/Ctrl+Z send signals instead of arriving as keys.
  ansi_options ansi{};          ///< Mouse, alternate screen, ESC timeout; colors and Unicode too unless `detect`.
};

class MICROVIEW_API posix_terminal_backend final : public ansi_backend {
public:
  explicit posix_terminal_backend(const posix_terminal_options &options = {},
                                  reloco::allocator_ref alloc = reloco::default_allocator()) noexcept;
  ~posix_terminal_backend() override;
  posix_terminal_backend(const posix_terminal_backend &) = delete;
  posix_terminal_backend &operator=(const posix_terminal_backend &) = delete;
  posix_terminal_backend(posix_terminal_backend &&) = delete;
  posix_terminal_backend &operator=(posix_terminal_backend &&) = delete;

  /** @brief Fails with `invalid_argument` when the input is not a terminal. */
  [[nodiscard]] result<void> open() noexcept override;
  void close() noexcept override;
  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) noexcept override;
  [[nodiscard]] int input_descriptor() const noexcept override { return options_.input_fd; }

  /** @brief Re-reads the terminal size now; queues a resize event if it changed. */
  void refresh_size() noexcept override;

  /** @brief What `detect` would choose for this environment. */
  [[nodiscard]] static ansi_options detect_options(const ansi_options &base) noexcept;

private:
  // NOLINTNEXTLINE(reloco-no-raw-pointer): the sink callback signature: ctx is this backend.
  static void write_all(void *ctx, string_view bytes) noexcept;
  // NOLINTNEXTLINE(reloco-no-raw-pointer): the byte_source callback signature: ctx is this backend.
  static result<std::size_t> read_some(void *ctx, reloco::span<char> buf, int timeout_ms) noexcept;

  posix_terminal_options options_;
  ::termios saved_{};
  bool raw_{false};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "posix_terminal.ipp"

#include <reloco/lifetime.hpp>
#endif

#endif // MICROVIEW_HAS_POSIX
