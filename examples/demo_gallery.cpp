// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The control gallery (gallery.hpp) on microview's own terminal backend, with your shell on its Terminal page. With
// --reactor it runs from a reloco::io reactor (see demo_reactor.hpp).

#include "demo_reactor.hpp"
#include "gallery.hpp"

#include <microview/backends/posix_terminal.hpp>

#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv) {
  microview::posix_terminal_backend terminal;
  gallery::gallery_app app(terminal);
  (void)app.start_shell(std::getenv("SHELL")); // a real shell on the Terminal page, else its local echo
  if (demo::wants_reactor(argc, argv)) {
    return demo::run_on_reactor(app);
  }
  if (auto r = app.run(); !r) {
    std::fprintf(stderr, "microview: cannot run on this terminal (%d)\n", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
