// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The demo on microview's own terminal backend: termios plus escape sequences, no library underneath.
// With --reactor it runs from a reloco::io reactor (see demo_reactor.hpp); with --inline N it takes only N rows
// from the cursor down, and leaves the rest of the terminal as it was (ansi_options::inline_rows).

#include "demo_reactor.hpp"
#include "demo_ui.hpp"

#include <microview/backends/posix_terminal.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char **argv) {
  microview::posix_terminal_options options;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], "--inline") == 0) {
      options.ansi.inline_rows = std::atoi(argv[i + 1]); // NOLINT(cert-err34-c): a demo; 0 for nonsense is fine
    }
  }
  microview::posix_terminal_backend terminal(options);
  demo::demo_app app(terminal);
  if (demo::wants_reactor(argc, argv)) {
    return demo::run_on_reactor(app);
  }
  if (auto r = app.run(); !r) {
    std::fprintf(stderr, "microview: cannot run on this terminal (%d)\n", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
