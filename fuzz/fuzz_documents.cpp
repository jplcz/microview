// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Views and themes read from JSON.
//
// Input: one byte, whose lowest bit says which, then the document.
// Checks beyond "no crash": a theme that was read is written and read again as the same.

#include "fuzz_common.hpp"

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/theme_json.hpp>
#include <microview/view_json.hpp>

namespace {

using namespace microview;
using microview_fuzz::check;

void read_theme(string_view text) {
  theme t{};
  RELOCO_UNSAFE("there is one thread, which does not come here twice at once") {
    static theme_json work;
    static reloco::array<char, 16384> first, second;
    if (!load_theme(text, work, t)) {
      return;
    }
    const auto a = save_theme(t, work, first);
    check(a.has_value(), "a theme can be written");
    theme again{};
    check(load_theme(string_view(reloco::span<const char>(first).first(*a)), work, again).has_value(),
          "what was written can be read");
    const auto b = save_theme(again, work, second);
    check(b.has_value() && string_view(reloco::span<const char>(first).first(*a)) ==
                               string_view(reloco::span<const char>(second).first(*b)),
          "and is the same");
  }
}

void read_views(string_view text) {
  view_set views;
  view_load_error error;
  const result<const view &> root = views.load(text, error);
  if (!root) {
    microview_fuzz::touch(error.where.view());
    microview_fuzz::touch(error.message.view());
    return;
  }
  const memory_backend screen({40, 12});
  const application app(screen);
  app.desktop().insert(*root);
  check(app.start().has_value(), "it starts");
  (void)run_input_script(app, screen,
                         "key tab a space enter down\nkey tab tab right b end\nclick 5 3\ndrag 6 4 20 9\n"
                         "wheel down 9 5\nkey esc backtab f10 enter\nresize 9 4\nresize 70 30\n");
  app.stop();
}

void run(reloco::span<const std::byte> data) {
  microview_fuzz::input in(data);
  const unsigned which = in.byte();
  const string_view text = string_view::from_bytes(in.rest());
  if (which % 2 == 0) {
    read_views(text);
  } else {
    read_theme(text);
  }
}

} // namespace

MICROVIEW_FUZZ_TARGET(run)
