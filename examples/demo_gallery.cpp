// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The control gallery (gallery.hpp) on microview's own terminal backend, with your shell on its Terminal page. With
// --reactor it runs from a reloco::io reactor (see demo_reactor.hpp).

#include "demo_reactor.hpp"
#include "gallery.hpp"

#include <microview/backends/posix_terminal.hpp>

#include <microfmt/microfmt.hpp>
#include <microfmt/sinks/stdio.hpp>

#include <cstdlib>
#include <cstring>

int main(int argc, char **argv) {
  reloco::command_line args;
  RELOCO_UNSAFE("main's own argc and argv") { args = reloco::command_line(argc, argv); }
  microview::posix_terminal_backend terminal;
  gallery::gallery_app app(terminal);
  microview::string_view shell;
  RELOCO_UNSAFE("getenv's string is NUL-terminated and stays until the environment changes; start_shell copies it "
                "before anything can") {
    if (const char *const s = std::getenv("SHELL")) {
      shell = microview::string_view(s, std::strlen(s));
    }
  }
  (void)app.start_shell(shell); // a real shell on the Terminal page, else its local echo
  if (demo::wants_reactor(args)) {
    return demo::run_on_reactor(app);
  }
  if (auto r = app.run(); !r) {
    microfmt::println(microfmt::c_file::err(), "microview: cannot run on this terminal ({})", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
