// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The demo the way a board runs it, on Linux: microview's generic ansi_backend over a serial line, with read and
// write functions of the program's own, run from a reloco::io reactor that watches the line it is told to
// (io_driver::start(source)). Nothing here is terminal-specific: the line reports no size, so the backend asks the
// terminal (ansi_options::query_size).
//
//   microview_demo_serial                 the controlling terminal, treated as a serial line
//   microview_demo_serial /dev/ttyUSB0    a USB serial adapter; attach a terminal at the other end
//   microview_demo_serial --inline 12     only 12 rows from the cursor down; the rest stays (ansi_options::inline_rows)
//
// On a board, the descriptor becomes the UART driver's wait object (a reactor source on the board's platform),
// read_some drains the driver's receive queue without blocking, and write_all fills its transmit queue.

#include "demo_reactor.hpp"
#include "demo_ui.hpp"

#include <microview/backends/ansi_backend.hpp>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace {

struct serial_line {
  int fd{-1};
  ::termios saved{};
  bool raw{false};
};

// NOLINTNEXTLINE(reloco-no-raw-pointer): the sink callback signature: ctx is the serial line.
void write_all(void *ctx, microview::string_view bytes) noexcept {
  const int fd = static_cast<serial_line *>(ctx)->fd;
  std::size_t done = 0;
  while (done < bytes.size()) {
    const microview::string_view rest = bytes.substr(done);
    const ssize_t n = ::write(fd, rest.data(), rest.size());
    if (n > 0) {
      done += static_cast<std::size_t>(n);
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      ::pollfd p{fd, POLLOUT, 0};
      (void)::poll(&p, 1, -1); // a board would wait for room in its transmit queue
    } else if (!(n < 0 && errno == EINTR)) {
      return;
    }
  }
}

// Under the reactor only timeout 0 comes here: whatever the line holds, without waiting.
// NOLINTNEXTLINE(reloco-no-raw-pointer): the byte_source callback signature: ctx is the serial line.
microview::result<std::size_t> read_some(void *ctx, reloco::span<char> buf, int timeout_ms) noexcept {
  const int fd = static_cast<serial_line *>(ctx)->fd;
  if (timeout_ms != 0) {
    ::pollfd p{fd, POLLIN, 0};
    (void)::poll(&p, 1, timeout_ms);
  }
  const ssize_t n = ::read(fd, buf.data(), buf.size());
  if (n < 0) {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR
               ? microview::result<std::size_t>(std::size_t{0})
               : microview::result<std::size_t>(reloco::unexpected(reloco::error::io_error));
  }
  return static_cast<std::size_t>(n);
}

bool open_line(serial_line &line, const char *device) noexcept {
  // NOLINTNEXTLINE(reloco-no-raw-pointer): open(2) takes a C string.
  line.fd = device != nullptr ? ::open(device, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC) : STDIN_FILENO;
  if (line.fd < 0 || ::tcgetattr(line.fd, &line.saved) != 0) {
    return false;
  }
  ::termios t = line.saved;
  ::cfmakeraw(&t);
  if (::tcsetattr(line.fd, TCSANOW, &t) != 0) {
    return false;
  }
  line.raw = true;
  const int flags = ::fcntl(line.fd, F_GETFL);
  return flags >= 0 && ::fcntl(line.fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

void close_line(serial_line &line, bool owned) noexcept {
  if (line.raw) {
    (void)::tcsetattr(line.fd, TCSANOW, &line.saved);
  }
  const int flags = ::fcntl(line.fd, F_GETFL);
  if (flags >= 0) {
    (void)::fcntl(line.fd, F_SETFL, flags & ~O_NONBLOCK);
  }
  if (owned && line.fd >= 0) {
    (void)::close(line.fd);
  }
}

} // namespace

int main(int argc, char **argv) {
  const char *device = nullptr; // NOLINT(reloco-no-raw-pointer): argv is C interop.
  int inline_rows = 0;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--inline") == 0 && i + 1 < argc) {
      inline_rows = std::atoi(argv[++i]); // NOLINT(cert-err34-c): a demo; 0 for nonsense is fine
    } else {
      device = argv[i];
    }
  }
  serial_line line;
  if (!open_line(line, device)) {
    std::fprintf(stderr, "microview: cannot open the serial line\n");
    close_line(line, device != nullptr);
    return 1;
  }
  reloco::sink out;
  out.ctx = &line;
  out.write_fn = &write_all;
  microview::ansi_options options;
  options.query_size = true; // a serial line cannot tell its size
  options.osc52_clipboard = false;
  options.inline_rows = inline_rows;
  {
    microview::ansi_backend screen(out, microview::byte_source{&line, &read_some}, {80, 24}, options);
    demo::demo_app app(screen);
    const int rc = demo::run_on_reactor(app, line.fd);
    close_line(line, device != nullptr);
    return rc;
  }
}
