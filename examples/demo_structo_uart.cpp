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
#include "demo_ui.hpp"

#include <microview/backends/structo_uart.hpp>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

namespace {

// A terminal file descriptor in raw, non-blocking mode: the "hardware".
struct fd_uart {
  int fd{-1};
  int peeked{-1}; // a byte rx_ready read ahead
};

} // namespace

template <> struct structo::hw::uart_traits<fd_uart> {
  static reloco::result<void> configure(fd_uart &, const uart_config &) noexcept { return {}; }
  static reloco::result<bool> tx_ready(fd_uart &) noexcept { return true; }
  static reloco::result<bool> rx_ready(fd_uart &u) noexcept {
    if (u.peeked < 0) {
      unsigned char b = 0;
      if (::read(u.fd, &b, 1) == 1) {
        u.peeked = b;
      }
    }
    return u.peeked >= 0;
  }
  static reloco::result<void> try_put_byte(fd_uart &u, std::uint8_t b) noexcept {
    for (;;) {
      const ssize_t n = ::write(u.fd, &b, 1);
      if (n == 1) {
        return {};
      }
      if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        return reloco::unexpected(reloco::error::io_error);
      }
    }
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
  const char *device = nullptr; // NOLINT(reloco-no-raw-pointer): argv is C interop.
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--reactor") != 0) {
      device = argv[i];
    }
  }
  fd_uart port;
  port.fd = device != nullptr ? ::open(device, O_RDWR | O_NOCTTY | O_CLOEXEC) : STDIN_FILENO;
  ::termios saved{};
  if (port.fd < 0 || ::tcgetattr(port.fd, &saved) != 0) {
    std::fprintf(stderr, "microview: cannot open the line\n");
    return 1;
  }
  ::termios raw = saved;
  ::cfmakeraw(&raw);
  (void)::tcsetattr(port.fd, TCSANOW, &raw);
  const int flags = ::fcntl(port.fd, F_GETFL);
  (void)::fcntl(port.fd, F_SETFL, flags | O_NONBLOCK);
  int rc = 0;
  {
    structo::hw::uart_ref uart(port);
    microview::structo_uart_backend serial(uart);
    serial.on_idle([]() noexcept { (void)::usleep(1000); }); // a board would halt until an interrupt
    demo::demo_app app(serial);
    if (demo::wants_reactor(argc, argv)) {
      rc = demo::run_on_reactor(app);
    } else if (auto r = app.run(); !r) {
      rc = 1;
    }
  }
  (void)::fcntl(port.fd, F_SETFL, flags);
  (void)::tcsetattr(port.fd, TCSANOW, &saved);
  if (device != nullptr) {
    (void)::close(port.fd);
  }
  return rc;
}
