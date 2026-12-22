// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file pty.hpp
 * @brief `pty_process`: a program on a pseudo-terminal (POSIX); `terminal_session`: one in a `terminal_view`.
 *
 * @code
 * microview::terminal_view term({1, 1, 78, 20});
 * microview::terminal_session shell(term);
 * window.insert(term);
 * const reloco::array<microview::string_view, 2> argv{{"/bin/sh", "-i"}};
 * if (!shell.start(argv.as_span())) { ... }    // after the view is in the application, for its timer
 * shell.on_exit([](int code) noexcept { ... });
 * @endcode
 *
 * The session sends what is typed in the view to the program, tells the program the view's size (`TIOCSWINSZ`, so it
 * gets `SIGWINCH`), and reads what the program writes into the view. It reads on a view timer (every 20 ms by
 * default), from the application's reactor; you can instead watch `process().descriptor()` on it yourself and call
 * `pump()`, with `set_poll_interval(0)`.
 *
 * The program runs in a session of its own with the pseudo-terminal as its controlling terminal, `TERM` set to
 * `pty_options::term`, and no signals blocked (a parent that blocked signals for a `signal_set` would otherwise hand
 * that mask on). Nothing in this process changes: no signal handler is installed and no signal mask altered. The
 * child is reaped by polling `waitpid`, not by a `SIGCHLD` handler. Stopping a program sends it `SIGHUP`, then
 * `SIGKILL` if it has not gone after a moment.
 *
 * Starting copies the arguments (as Rust's `Command`: an argument holding a NUL is refused), the environment, and looks the program up in `PATH`, before `fork`, through the
 * allocator given; the child only calls async-signal-safe functions before `execve`, so this is safe in a threaded
 * program.
 */

#include "config.hpp"
#include "geometry.hpp"

// On POSIX (MICROVIEW_HAS_POSIX) with the headers; define MICROVIEW_HAS_PTY to 0 to leave it out.
#if !defined(MICROVIEW_HAS_PTY) && MICROVIEW_HAS_POSIX && defined(__has_include)
#if __has_include(<termios.h>) && __has_include(<sys/ioctl.h>) && __has_include(<sys/wait.h>) &&                    \
    __has_include(<unistd.h>) && !defined(_WIN32)
#define MICROVIEW_HAS_PTY 1
#endif
#endif

#if MICROVIEW_HAS_PTY

#include "views/terminal.hpp"
#include "views/view.hpp"

#include <reloco/allocator.hpp>
#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/span.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <utility>

namespace microview {

/** @brief How `pty_process::start` sets up the program. */
struct RELOCO_POINTER pty_options {
  /** @brief `TERM` for the program; empty keeps the one this process has. */
  string_view term{"xterm-256color"};
  /** @brief The program's working directory, copied when the program starts; empty keeps this process's. */
  string_view directory{};
};

/** @brief A program running on a pseudo-terminal whose master side this object holds. */
class RELOCO_OWNER MICROVIEW_API pty_process {
public:
  explicit pty_process(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : alloc_(alloc) {}
  ~pty_process() { stop(); }
  pty_process(const pty_process &) = delete;
  pty_process &operator=(const pty_process &) = delete;
  pty_process(pty_process &&) = delete;
  pty_process &operator=(pty_process &&) = delete;

  /**
   * @brief Starts @p argv (the program, then its arguments; the program is looked up in `PATH` unless it has a `/`)
   * on a new pseudo-terminal of @p size. `invalid_state` if one is already running, `not_found` if the program is not
   * found, `io_error` if the pseudo-terminal or the process cannot be made.
   */
  [[nodiscard]] result<void> start(reloco::span<const string_view> argv, extent size,
                                   const pty_options &options = {}) noexcept;

  /** @brief The master side's descriptor (non-blocking), or -1: readable when the program wrote something. */
  [[nodiscard]] int descriptor() const noexcept { return master_; }
  /** @brief Whether a program was started and its output has not ended. */
  [[nodiscard]] bool running() const noexcept { return master_ >= 0 && !ended_; }
  /** @brief Whether the program's output ended (it exited, or closed the terminal). */
  [[nodiscard]] bool ended() const noexcept { return ended_; }

  /** @brief Reads what the program wrote into @p out: the bytes read, 0 when there is nothing now (or it ended). */
  [[nodiscard]] result<std::size_t> read(reloco::span<char> out) noexcept;
  /** @brief Writes @p bytes to the program (waiting up to a second in all if it does not keep up). */
  [[nodiscard]] result<void> write(string_view bytes) noexcept;
  /** @brief Tells the program the terminal is now @p size (it gets `SIGWINCH`). */
  void resize(extent size) noexcept;

  /**
   * @brief The program's exit code once it has exited (128 + the signal's number if a signal ended it), else
   * nothing. Reaps it.
   */
  [[nodiscard]] reloco::optional<int> exit_code() noexcept;

  /** @brief Ends the program (`SIGHUP`, then `SIGKILL` after a moment), reaps it and closes the terminal. */
  void stop() noexcept;

private:
  result<void> find_program(string_view name) noexcept;
  result<void> build_environment(string_view term) noexcept;
  bool reap(bool wait) noexcept;

  reloco::allocator_ref alloc_;
  int master_{-1};
  int pid_{-1};
  int exit_{0};
  bool exited_{false};
  bool ended_{false};
  // Built before fork, for execve in the child.
  reloco::vector<char> path_{alloc_};
  reloco::vector<char> term_entry_{alloc_};
  reloco::vector<char> arg_text_{alloc_};  // the arguments, each NUL-terminated
  reloco::vector<char> directory_{alloc_}; // NUL-terminated, or empty
  reloco::vector<const char *> args_{alloc_}; // into arg_text_
  reloco::vector<const char *> env_{alloc_};
};

/** @brief A `pty_process` shown in a `terminal_view`: what is typed goes to the program, what it writes shows. */
class RELOCO_OWNER MICROVIEW_API terminal_session {
public:
  using exit_fn = function<void(int)>;

  /** @brief A session for @p view, which must outlive it. */
  explicit terminal_session(const terminal_view &view RELOCO_LIFETIMEBOUND,
                            reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : view_(view), process_(alloc), timer_(view) {
    // The handler reaches this session through a raw pointer, as its member holds it (Rust: Pin + Drop).
    RELOCO_UNSAFE("the session does not move (moves are deleted), and its timer dies with it") {
      terminal_session *const self = this;
      timer_.on_expiry([self]() noexcept { (void)self->pump(); });
    }
  }
  ~terminal_session() { stop(); }
  terminal_session(const terminal_session &) = delete;
  terminal_session &operator=(const terminal_session &) = delete;
  terminal_session(terminal_session &&) = delete;
  terminal_session &operator=(terminal_session &&) = delete;

  /**
   * @brief Starts @p argv in the view, at the view's size, and connects the view's input and size to it (replacing
   * its `on_send` and `on_resize`). The view should be in the application already, for the polling timer.
   */
  [[nodiscard]] result<void> start(reloco::span<const string_view> argv, const pty_options &options = {}) noexcept;

  /** @brief Reads every @p ms milliseconds (20 by default); 0 stops the timer, for a caller who calls `pump()`. */
  void set_poll_interval(int ms) noexcept;
  /** @brief Called once with the exit code when the program has ended. */
  template <typename F> void on_exit(F &&f) noexcept { exit_ = std::forward<F>(f); }

  /**
   * @brief Moves what the program wrote into the view, and notices its end; false once it has ended and was reaped.
   * Reads at most 64 KiB a call, so a busy program does not hold up the loop.
   */
  bool pump() noexcept;
  /** @brief Ends the program (see `pty_process::stop`); `on_exit` is not called. */
  void stop() noexcept;

  [[nodiscard]] bool running() const noexcept { return process_.running(); }
  [[nodiscard]] pty_process &process() & noexcept RELOCO_LIFETIMEBOUND { return process_; }
  pty_process &process() && = delete;

private:
  const terminal_view &view_;
  pty_process process_;
  view_timer timer_;
  // Takes the session's handlers off the view (once the program has ended, or as the session goes).
  void detach() noexcept;

  exit_fn exit_{};
  reloco::array<char, 4096> buffer_{};
  int interval_ms_{20};
  bool reported_{true};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "pty.ipp"
#endif

#endif // MICROVIEW_HAS_PTY
