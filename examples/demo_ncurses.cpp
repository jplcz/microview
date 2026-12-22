// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The demo through ncursesw. With --reactor it runs from a reloco::io reactor (see demo_reactor.hpp).

#include "demo_reactor.hpp"
#include "demo_ui.hpp"

#include <microview/backends/ncurses_backend.hpp>

#include <microfmt/microfmt.hpp>
#include <microfmt/sinks/stdio.hpp>

#include <clocale>

int main(int argc, char **argv) {
  reloco::command_line args;
  RELOCO_UNSAFE("main's own argc and argv") { args = reloco::command_line(argc, argv); }
  // ncurses needs the locale for non-ASCII; microview leaves it to the program.
  RELOCO_UNSAFE("a literal; no other thread runs yet") { (void)std::setlocale(LC_ALL, ""); }
  microview::ncurses_backend curses;
  demo::demo_app app(curses);
  if (demo::wants_reactor(args)) {
    return demo::run_on_reactor(app);
  }
  if (auto r = app.run(); !r) {
    microfmt::println(microfmt::c_file::err(), "microview: ncurses failed ({})", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
