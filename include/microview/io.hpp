// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file io.hpp
 * @brief `io_driver`: runs an `application` from a `reloco::io` reactor, beside the reactor's other work.
 * `application::run` is this with a reactor of its own and nothing else on it.
 *
 * @code
 * reloco::io::reactor r;
 * (void)r.open();
 * microview::posix_terminal_backend terminal;
 * microview::application app(terminal);
 * microview::io_driver<reloco::io::reactor> ui(app, r);
 * (void)ui.start();     // opens the terminal and watches its input
 * // ... sockets, timers, other watches on r ...
 * (void)r.run();        // returns when the application quits and nothing else is armed
 * @endcode
 *
 * Where the input comes from:
 *
 * - **A descriptor** (`backend::input_descriptor()`: the POSIX terminal, ncurses) on a reactor whose sources are file
 *   descriptors: a watch on it. When part of a key sequence waits (a lone ESC), a timer flushes it after the
 *   backend's escape timeout.
 * - **A source you give** (`start(source)`): a kernel or driver wait object, such as a UART's receive queue on a board
 *   whose reactor runs on its own platform. The backend's `poll_event(.., 0)` must not block.
 * - **An interrupt** (`backend::notify_input`: structo input devices that raise one): the backend posts a
 *   completion from its interrupt handler, and the reactor sleeps until then.
 * - **None of these** (SDL, polled UARTs): a timer pumps the backend every `set_pump_interval` (15 ms by default).
 *
 * Modal UI is callback-based: `application::open` for dialogs, `view_host::open_popup`, `open_popup_menu`,
 * `message_box_dialog::show`, or `co_await` them (`<microview/coroutine.hpp>`). `view_timer`s run from a reactor
 * timer the driver keeps at the application's next deadline.
 *
 * Work that changes views from other callbacks (a socket's data, a timer) should call `request_redraw()` afterwards.
 * SIGWINCH is only watched when you hand the driver a `signal_set` you added it to (`watch_resize`): microview never
 * installs a signal handler by itself.
 */

#include "application.hpp"

#include <reloco/duration.hpp>
#include <reloco/io/reactor.hpp>
#include <reloco/io/signals.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>

#include <type_traits>
#include <utility>

namespace microview {

template <typename Reactor> class RELOCO_POINTER io_driver {
public:
  using reactor_type = Reactor;
  using source_type = typename Reactor::platform_type::source_type;
  using quit_handler = function<void()>;

  // The reactor is shared, as its handles take it: run() goes on beside the driver.
  io_driver(const application &app RELOCO_LIFETIMEBOUND, const Reactor &reactor RELOCO_LIFETIMEBOUND) noexcept
      : app_(app), reactor_(reactor), redraw_(reactor) {
    // The handlers reach this driver through a raw pointer, as its members hold them (Rust: Pin + Drop).
    RELOCO_UNSAFE("the driver does not move (moves are deleted), and its destructor disarms the handles holding these "
                  "handlers before they die with it, so they never run on a dead driver") {
      const io_driver *const self = this;
      input_.on_ready([self](reloco::io::io_events) noexcept { self->pump(); });
      timers_.on_expiry([self]() noexcept { self->pump(); });
      escape_.on_expiry([self]() noexcept {
        // No more of the sequence came: a lone ESC is the Escape key.
        self->on_output([](backend &b) noexcept { b.expire_pending_input(); });
        self->pump();
      });
      ticker_.on_expiry([self]() noexcept { self->pump(); });
      redraw_.on_run([self]() noexcept { self->pump(); });
    }
  }
  ~io_driver() { disarm(); }
  io_driver(const io_driver &) = delete;
  io_driver &operator=(const io_driver &) = delete;
  io_driver(io_driver &&) = delete;
  io_driver &operator=(io_driver &&) = delete;

  /** @brief How often a backend with no descriptor (SDL) is polled; 15 ms by default. Set before `start`. */
  void set_pump_interval(reloco::duration d) const noexcept { interval_.set(d); }

  /** @brief Called once the application quits (after the backend is closed); nothing by default. */
  template <typename F> void on_quit(F &&f) const noexcept { on_quit_.set(quit_handler(std::forward<F>(f))); }

  /**
   * @brief Starts the application (opens the backend, draws the first frame) and watches its input descriptor, or
   * polls it on a timer when it has none or the reactor does not watch descriptors.
   */
  [[nodiscard]] result<void> start() const noexcept {
    if (const auto r = app_.start(); !r) {
      return r;
    }
    if constexpr (std::is_same_v<source_type, int>) {
      if (const int fd = on_output([](const backend &b) noexcept { return b.input_descriptor(); }); fd >= 0) {
        return watch(fd);
      }
    }
    // Interrupt-driven devices wake the reactor themselves: a completion post is safe from an interrupt handler.
    if (on_output([this](backend &b) noexcept { return b.notify_input([this]() noexcept { (void)redraw_.post(); }); })) {
      notified_.set(true);
      const auto busy = busy_.borrow_mut();
      busy->emplace(reactor_); // nothing else is armed for the input: keep run() going until the application quits
      schedule_timers();
      return {};
    }
    ticker_.start_periodic(reactor_, interval_.get());
    schedule_timers();
    return {};
  }

  /** @brief Starts the application and watches @p source (a driver's wait object) for its input. */
  [[nodiscard]] result<void> start(source_type source) const noexcept {
    if (const auto r = app_.start(); !r) {
      return r;
    }
    return watch(source);
  }

#if RELOCO_IO_HAS_POSIX
  /**
   * @brief Re-reads the screen size whenever @p signals fires: add SIGWINCH to it first. The set must outlive the
   * driver's run; its wait is cancelled when the application quits. POSIX only (reloco has signals there).
   */
  void watch_resize(reloco::io::signal_set<Reactor> &signals RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    {
      const auto held = signals_.borrow_mut();
      *held = signals;
    }
    wait_for_signal();
  }
#endif

  /** @brief Draws what changed, soon, from the reactor: after other callbacks changed views. Any time. */
  void request_redraw() const noexcept {
    if (app_.running()) {
      (void)redraw_.post();
    }
  }

  /** @brief Stops watching and gives the backend back. The quit handler is not called. */
  void stop() const noexcept {
    disarm();
    app_.stop();
  }

private:
  [[nodiscard]] result<void> watch(source_type source) const noexcept {
    if (const auto r = input_.arm(reactor_, source, reloco::io::io_events::readable()); !r) {
      app_.stop();
      return r;
    }
    schedule_timers(); // ones the first frame started
    return {};
  }

  // Handles what is ready, then schedules what the backend still needs: a flush of half a key sequence, or more
  // input when the batch limit was hit.
  void pump() const noexcept {
    if (!app_.running()) {
      return;
    }
    const result<std::size_t> handled = app_.pump(batch_);
    if (!handled || !app_.running()) {
      finish();
      return;
    }
    if (*handled >= batch_) {
      (void)redraw_.post(); // more is waiting: let other work run first, then come back
    }
    const int wait = on_output([](const backend &b) noexcept { return b.pending_input_timeout_ms(); });
    if (wait >= 0) {
      escape_.start_after(reactor_, reloco::duration::from_millis(static_cast<unsigned>(wait)));
    }
    schedule_timers();
  }

  void schedule_timers() const noexcept {
    (void)timers_.cancel();
    if (const int next = app_.next_timer_ms(); next >= 0) {
      timers_.start_after(reactor_, reloco::duration::from_millis(static_cast<unsigned>(next)));
    }
  }

#if RELOCO_IO_HAS_POSIX
  void wait_for_signal() const noexcept {
    const auto signals = signals_.borrow_mut();
    if (!*signals) {
      return;
    }
    (*signals)->async_wait([this](result<int> signo) noexcept {
      if (!signo || !app_.running()) {
        return; // cancelled
      }
      on_output([](backend &b) noexcept { b.refresh_size(); });
      pump();
      wait_for_signal();
    });
  }
#endif

  void finish() const noexcept {
    disarm();
    app_.stop();
    quit_handler quit = on_quit_.take(); // Rust's Cell::take: it may set another while it runs
    if (quit) {
      quit();
    }
    quit_handler set_meanwhile = on_quit_.take();
    on_quit_.set(set_meanwhile ? std::move(set_meanwhile) : std::move(quit));
  }

  void disarm() const noexcept {
    (void)input_.cancel();
    if (notified_.get()) {
      notified_.set(false);
      (void)on_output([](backend &b) noexcept { return b.notify_input({}); });
    }
    {
      const auto busy = busy_.borrow_mut();
      busy->reset();
    }
    (void)escape_.cancel();
    (void)timers_.cancel();
    (void)ticker_.cancel();
    (void)redraw_.cancel();
#if RELOCO_IO_HAS_POSIX
    if (const auto signals = signals_.borrow_mut(); *signals && (*signals)->busy()) {
      (*signals)->cancel();
    }
#endif
  }

  // A call into the application's backend, borrowed for that call alone.
  template <typename F> decltype(auto) on_output(F &&f) const noexcept {
    const auto out = app_.output();
    return std::forward<F>(f)(*out);
  }

  const application &app_;
  const Reactor &reactor_;
#if RELOCO_IO_HAS_POSIX
  reloco::ref_cell<reloco::optional<reloco::io::signal_set<Reactor> &>> signals_{};
#endif
  typename Reactor::watch input_{};
  typename Reactor::timer escape_{};
  typename Reactor::timer timers_{}; // the application's next view_timer
  typename Reactor::timer ticker_{};
  typename Reactor::completion redraw_;
  reloco::cell<quit_handler> on_quit_{};
  reloco::cell<reloco::duration> interval_{reloco::duration::from_millis(15)};
  static constexpr std::size_t batch_ = 256;
  reloco::ref_cell<reloco::optional<typename Reactor::work_guard>> busy_{}; // while input comes by interrupt
  reloco::cell<bool> notified_{false}; // the backend calls us when input arrives
};

#if RELOCO_IO_HAS_DEFAULT_PLATFORM
inline result<void> application::run() const noexcept {
  reloco::io::reactor r;
  if (const auto opened = r.open(); !opened) {
    return opened;
  }
  io_driver<reloco::io::reactor> ui(*this, r);
  if (const auto started = ui.start(); !started) {
    return started;
  }
  const result<std::size_t> ran = r.run(); // until the application quits: then nothing is armed
  if (running_.get()) {
    ui.stop(); // the reactor failed: give the terminal back
  }
  if (!ran) {
    return reloco::unexpected(ran.error());
  }
  return {};
}
#endif

} // namespace microview
