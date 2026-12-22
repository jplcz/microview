// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The demo on microview's own terminal backend: termios plus escape sequences, no library underneath.
// With --reactor it runs from a reloco::io reactor (see demo_reactor.hpp); with --inline N it takes only N rows
// from the cursor down, and leaves the rest of the terminal as it was (ansi_options::inline_rows).

#include "demo_reactor.hpp"
#include "demo_ui.hpp"

#include <microview/backends/posix_terminal.hpp>

#include <microfmt/microfmt.hpp>
#include <microfmt/sinks/stdio.hpp>

int main(int argc, char **argv) {
  reloco::command_line args;
  RELOCO_UNSAFE("main's own argc and argv") { args = reloco::command_line(argc, argv); }
  microview::posix_terminal_options options;
  options.ansi.inline_rows = args.integer_of<int>("--inline").value_or(0);
  microview::posix_terminal_backend terminal(options);
  demo::demo_app app(terminal);
  if (demo::wants_reactor(args)) {
    return demo::run_on_reactor(app);
  }
  if (auto r = app.run(); !r) {
    microfmt::println(microfmt::c_file::err(), "microview: cannot run on this terminal ({})", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
