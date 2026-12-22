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
#include "demo_tty.hpp"
#include "demo_ui.hpp"

#include <microview/backends/ansi_backend.hpp>

#include <microfmt/microfmt.hpp>
#include <microfmt/sinks/stdio.hpp>

namespace {

// What the screen writes through (reloco::sink::to).
void write_all(demo::raw_line &line, microview::string_view bytes) noexcept { (void)line.write_all(bytes); }

// Under the reactor only timeout 0 comes here: whatever the line holds, without waiting.
// What the screen reads through (microview::byte_source::from).
microview::result<std::size_t> read_some(demo::raw_line &line, reloco::span<char> buf, int timeout_ms) noexcept {
  if (timeout_ms != 0) {
    line.wait_readable(timeout_ms);
  }
  return line.read_some(buf);
}

} // namespace

int main(int argc, char **argv) {
  reloco::command_line args;
  RELOCO_UNSAFE("main's own argc and argv") { args = reloco::command_line(argc, argv); }
  demo::raw_line line;
  if (!line.open(args.positional(0, {"--inline"}))) {
    microfmt::println(microfmt::c_file::err(), "microview: cannot open the serial line");
    return 1;
  }
  const reloco::sink out = reloco::sink::to<&write_all>(line);
  microview::ansi_options options;
  options.query_size = true; // a serial line cannot tell its size
  options.osc52_clipboard = false;
  options.inline_rows = args.integer_of<int>("--inline").value_or(0);
  microview::ansi_backend screen(out, microview::byte_source::from<&read_some>(line), {80, 24}, options);
  demo::demo_app app(screen);
  return demo::run_on_reactor(app, line.as_raw()); // the app, the screen, then the line go, in that order
}
