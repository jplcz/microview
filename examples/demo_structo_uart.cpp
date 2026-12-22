// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The demo through structo's UART abstraction, on Linux: the controlling terminal (or a serial device given on the
// command line) is wrapped as a polled structo UART, and microview's structo_uart_backend talks to it the way it
// would to a 16550 or a PL011 on a board. With --reactor it runs from a reloco::io reactor, which polls the UART on
// a timer (a polled UART has no descriptor to watch).
//
//   microview_demo_structo_uart [--reactor] [/dev/ttyUSB0]

#include "demo_reactor.hpp"
#include "demo_tty.hpp"
#include "demo_ui.hpp"

#include <microview/backends/structo_uart.hpp>

#include <microfmt/microfmt.hpp>
#include <microfmt/sinks/stdio.hpp>

#include <unistd.h>

namespace {

// The terminal line as the "hardware" of a polled UART.
struct RELOCO_POINTER fd_uart {
  explicit fd_uart(const demo::raw_line &l RELOCO_LIFETIMEBOUND) noexcept : line(l) {}
  const demo::raw_line &line;
  int peeked{-1}; // a byte rx_ready read ahead
};

} // namespace

template <> struct structo::hw::uart_traits<fd_uart> {
  static reloco::result<void> configure(fd_uart &, const uart_config &) noexcept { return {}; }
  static reloco::result<bool> tx_ready(fd_uart &) noexcept { return true; }
  static reloco::result<bool> rx_ready(fd_uart &u) noexcept {
    if (u.peeked < 0) {
      reloco::array<char, 1> b{};
      if (const reloco::result<std::size_t> n = u.line.read_some(b.as_span()); n && *n == 1) {
        u.peeked = static_cast<unsigned char>(b[0]);
      }
    }
    return u.peeked >= 0;
  }
  static reloco::result<void> try_put_byte(fd_uart &u, std::uint8_t b) noexcept {
    const char c = static_cast<char>(b);
    return u.line.write_all(microview::string_view(&c, 1)) ? reloco::result<void>()
                                                           : reloco::unexpected(reloco::error::io_error);
  }
  static reloco::result<std::uint8_t> try_get_byte(fd_uart &u) noexcept {
    if (!rx_ready(u).unwrap_or(false)) {
      return reloco::unexpected(reloco::error::try_again);
    }
    const auto b = static_cast<std::uint8_t>(u.peeked);
    u.peeked = -1;
    return b;
  }
};

int main(int argc, char **argv) {
  reloco::command_line args;
  RELOCO_UNSAFE("main's own argc and argv") { args = reloco::command_line(argc, argv); }
  demo::raw_line line;
  if (!line.open(args.positional(0))) {
    microfmt::println(microfmt::c_file::err(), "microview: cannot open the line");
    return 1;
  }
  fd_uart port(line);
  structo::hw::uart_ref uart(port);
  microview::structo_uart_backend serial(uart);
  serial.on_idle([]() noexcept { (void)::usleep(1000); }); // a board would halt until an interrupt
  demo::demo_app app(serial);
  if (demo::wants_reactor(args)) {
    return demo::run_on_reactor(app);
  }
  return app.run() ? 0 : 1;
}
