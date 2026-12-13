// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file structo_uart.hpp
 * @brief `structo_uart_backend`: microview over a structo UART (`structo::hw::uart_ref`: a 16550, a PL011, a
 * SiFive UART, a USB CDC-ACM port, ...) to a terminal at the other end: an `ansi_backend` whose bytes go out with
 * `put_byte` and come in with `rx_ready`/`try_get_byte`.
 *
 * @code
 * structo::hw::uart_ref uart(my_16550);
 * structo::hw::clock_reader clock(my_clock);   // optional, see below
 * microview::structo_uart_options o;
 * o.clock = &clock;
 * microview::structo_uart_backend console(uart, o);
 * microview::application app(console);
 * (void)app.run(); // on the build's reactor; on a board, structo::io::bare_metal_platform
 * @endcode
 *
 * A serial line cannot tell its size, so by default the backend asks the terminal (`ansi_options::query_size`) and
 * starts at `options.size` until it answers. OSC 52 is off by default: few serial terminals take it.
 *
 * The UART is polled. `poll_event` with a timeout spins on `rx_ready`, calling `on_idle` between polls, and
 * measures the time with the clock; without one, `polls_per_ms` empty polls make a millisecond (also for the
 * escape timeout that turns a lone ESC into the Escape key). Under an `io_driver` the backend has no descriptor, so
 * the driver polls it on a timer -- unless the UART interrupts: `uart_ref` itself is polled-only, so set
 * `structo_uart_options::rx_interrupt` and call `rx_interrupt()` from the board's receive interrupt handler, and
 * the driver sleeps until then. (A board whose interrupt already wakes a reactor source can `start(source)`.)
 */

#include "ansi_backend.hpp"

#include <structo/hw/clock_ref.hpp>
#include <structo/hw/uart_ref.hpp>

#include <reloco/int_ops.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

namespace detail {

/** @brief The `ansi_options` a serial line wants: ask for the size, no OSC 52. */
[[nodiscard]] inline ansi_options serial_ansi_options() noexcept {
  ansi_options o;
  o.query_size = true;
  o.osc52_clipboard = false;
  return o;
}

} // namespace detail

struct RELOCO_POINTER structo_uart_options {
  ansi_options ansi{detail::serial_ansi_options()};
  /** @brief The size until the terminal reports its own. */
  extent size{80, 24};
  /** @brief Time for view timers, double clicks and timeouts; none: reloco's clock if it has one. */
  reloco::value_ptr<structo::hw::clock_reader> clock{};
  /** @brief Without a clock: how many empty polls make a millisecond. */
  std::uint32_t polls_per_ms{1000};
  /** @brief The program calls `rx_interrupt()` whenever a byte arrives, so loops need not poll. */
  bool rx_interrupt{false};
};

class RELOCO_POINTER MICROVIEW_API structo_uart_backend final : public ansi_backend {
public:
  // NOLINTNEXTLINE(reloco-lifetime-annotations): options is copied; only the clock it names is kept, as documented.
  explicit structo_uart_backend(structo::hw::uart_ref uart, const structo_uart_options &options = {},
                                reloco::allocator_ref alloc = reloco::default_allocator()) noexcept
      : ansi_backend(make_sink(this), byte_source{this, &structo_uart_backend::read_some}, options.size, options.ansi,
                     alloc),
        uart_(uart), options_(options) {}
  ~structo_uart_backend() override;
  structo_uart_backend(const structo_uart_backend &) = delete;
  structo_uart_backend &operator=(const structo_uart_backend &) = delete;
  structo_uart_backend(structo_uart_backend &&) = delete;
  structo_uart_backend &operator=(structo_uart_backend &&) = delete;

  /** @brief Called between polls while `poll_event` waits (halt until an interrupt, say); nothing by default. */
  template <typename F> void on_idle(F &&f) noexcept { idle_ = std::forward<F>(f); }

  /**
   * @brief With `rx_interrupt` set: calls @p notify from each `rx_interrupt()`. Without it there is no interrupt
   * to wait for, and loops poll.
   */
  [[nodiscard]] bool notify_input(input_notify notify) noexcept override;

  /** @brief Call from the UART's receive interrupt handler: wakes a loop waiting under an `io_driver`. */
  void rx_interrupt() noexcept {
    if (notify_) {
      notify_();
    }
  }

  /** @brief Fails with `invalid_argument` on an unbound UART. */
  [[nodiscard]] result<void> open() noexcept override;

  [[nodiscard]] std::uint64_t now_ms() const noexcept override;

private:
  // NOLINTNEXTLINE(reloco-no-raw-pointer): the sink callback signature: ctx is this backend.
  static reloco::sink make_sink(structo_uart_backend *self) noexcept {
    reloco::sink s;
    s.ctx = self;
    s.write_fn = &structo_uart_backend::write_all;
    return s;
  }

  // NOLINTNEXTLINE(reloco-no-raw-pointer): the sink callback signature: ctx is this backend.
  static void write_all(void *ctx, string_view bytes) noexcept {
    const structo::hw::uart_ref &uart = static_cast<structo_uart_backend *>(ctx)->uart_;
    for (const char ch : bytes) {
      if (!uart.put_byte(static_cast<std::uint8_t>(ch))) {
        return; // the line is stuck: nothing sensible to do with the rest
      }
    }
  }

  // NOLINTNEXTLINE(reloco-no-raw-pointer): the byte_source callback signature: ctx is this backend.
  static result<std::size_t> read_some(void *ctx, reloco::span<char> buf, int timeout_ms) noexcept;

  structo::hw::uart_ref uart_;
  structo_uart_options options_;
  function<void()> idle_{};
  input_notify notify_{};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "structo_uart.ipp"
#endif
