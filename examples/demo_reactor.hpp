// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

// The demos' --reactor mode: the application runs on a reactor of the demo's own, beside other work. The
// backend's input is one watch among others (a timer, for SDL), a timer ticks a clock in the About window, and
// SIGWINCH, added to a signal_set here by the program, redraws at once on a resize.

#include "demo_ui.hpp"

#include <microview/io.hpp>

#include <reloco/command_line.hpp>
#include <reloco/io/platform.hpp>
#include <reloco/io/signals.hpp>

#include <microfmt/microfmt.hpp>
#include <microfmt/sinks/stdio.hpp>

#include <csignal>

namespace demo {

/** @brief Whether the command line asks for the reactor (`--reactor` anywhere). */
inline bool wants_reactor(const reloco::command_line &args) noexcept { return args.has("--reactor"); }

/**
 * @brief Runs @p app (an application with `show_status(string_view)`, for the uptime it shows) from a reactor until
 * it quits; 0 on success. The driver watches @p source for input when it is not -1, else the backend's own
 * descriptor (or polls the backend on a timer if it has none).
 */
template <typename App> int run_on_reactor(App &app, int source = -1) noexcept {
  reloco::io::reactor r;
  if (!r.open()) {
    microfmt::println(microfmt::c_file::err(), "microview: cannot open the reactor");
    return 1;
  }
  // Each declared after what its handlers use, so it goes first (Rust's drop order): the reactor, the counter, the
  // signals the driver watches, the driver, then the timer that redraws through it.
  unsigned seconds = 0;
  reloco::io::signal_set<reloco::io::reactor> resize(r);
  microview::io_driver<reloco::io::reactor> ui(app, r);
  reloco::io::reactor::timer tick;
  tick.on_expiry([&seconds, &app, &ui]() noexcept {
    ++seconds;
    microfmt::buffer_sink<32> text;
    microfmt::format_to(text.as_sink(), "reactor: up {}s", seconds);
    app.show_status(text.view());
    ui.request_redraw();
  });
  ui.on_quit([&r]() noexcept { r.stop(); }); // run() returns; the timer is cancelled as it goes
  if (auto s = source >= 0 ? ui.start(source) : ui.start(); !s) {
    microfmt::println(microfmt::c_file::err(), "microview: cannot start ({})", static_cast<int>(s.error()));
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
