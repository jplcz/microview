// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

// The demos' --reactor mode: the application runs on a reactor of the demo's own, beside other work. The
// backend's input is one watch among others (a timer, for SDL), a timer ticks a clock in the About window, and
// SIGWINCH, added to a signal_set here by the program, redraws at once on a resize.

#include "demo_ui.hpp"

#include <microview/io.hpp>

#include <reloco/io/platform.hpp>
#include <reloco/io/signals.hpp>

#include <csignal>
#include <cstdio>
#include <cstring>

namespace demo {

/** @brief Whether the command line asks for the reactor (`--reactor` anywhere). */
inline bool wants_reactor(int argc, char **argv) noexcept {
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--reactor") == 0) {
      return true;
    }
  }
  return false;
}

/**
 * @brief Runs @p app (an application with `show_status(string_view)`, for the uptime it shows) from a reactor until
 * it quits; 0 on success. The driver watches @p source for input when it is not -1, else the backend's own
 * descriptor (or polls the backend on a timer if it has none).
 */
template <typename App> int run_on_reactor(App &app, int source = -1) noexcept {
  reloco::io::reactor r;
  if (!r.open()) {
    std::fprintf(stderr, "microview: cannot open the reactor\n");
    return 1;
  }
  microview::io_driver<reloco::io::reactor> ui(app, r);
  reloco::io::signal_set<reloco::io::reactor> resize(r);
  reloco::io::reactor::timer tick;
  unsigned seconds = 0;
  reloco::array<char, 32> text{};
  tick.on_expiry([&seconds, &text, &app, &ui]() noexcept {
    ++seconds;
    const int n = std::snprintf(text.data(), text.size(), "reactor: up %us", seconds);
    app.show_status(microview::string_view(text.data(), n > 0 ? static_cast<std::size_t>(n) : 0U));
    ui.request_redraw();
  });
  ui.on_quit([&tick]() noexcept { (void)tick.cancel(); }); // then nothing is armed and run() returns
  if (auto s = source >= 0 ? ui.start(source) : ui.start(); !s) {
    std::fprintf(stderr, "microview: cannot start (%d)\n", static_cast<int>(s.error()));
    return 1;
  }
  if (resize.add(SIGWINCH)) {
    ui.watch_resize(resize);
  }
  tick.start_periodic(r, reloco::duration::from_secs(1));
  if (auto run = r.run(); !run) {
    ui.stop();
    return 1;
  }
  return 0;
}

} // namespace demo
