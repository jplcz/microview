// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The demo through ncursesw. With --reactor it runs from a reloco::io reactor (see demo_reactor.hpp).

#include "demo_reactor.hpp"
#include "demo_ui.hpp"

#include <microview/backends/ncurses_backend.hpp>

#include <clocale>
#include <cstdio>

int main(int argc, char **argv) {
  (void)std::setlocale(LC_ALL, ""); // ncurses needs the locale for non-ASCII; microview leaves it to the program
  microview::ncurses_backend curses;
  demo::demo_app app(curses);
  if (demo::wants_reactor(argc, argv)) {
    return demo::run_on_reactor(app);
  }
  if (auto r = app.run(); !r) {
    std::fprintf(stderr, "microview: ncurses failed (%d)\n", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
