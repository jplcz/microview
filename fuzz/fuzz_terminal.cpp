// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The terminal view: what a program writes to it.
//
// Input: one byte of settings, one that says where the rest is cut in two, then what the program writes.
// Checks beyond "no crash": the cursor stays on the screen; two halves show what the whole does.

#include "fuzz_common.hpp"

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/terminal.hpp>

namespace {

using namespace microview;
using microview_fuzz::check;

struct ui {
  memory_backend screen{{20, 6}};
  application app{screen};
  terminal_view term{{0, 0, 20, 6}};
  explicit ui(bool history) {
    if (history) {
      check(term.set_scrollback(10), "there is memory");
    }
    term.on_send([](string_view bytes) noexcept { microview_fuzz::touch(bytes); });
    term.on_title([](string_view title) noexcept { microview_fuzz::touch(title); });
    app.desktop().insert(term);
    check(app.start().has_value(), "it starts");
  }
};

void run(reloco::span<const std::byte> data) {
  microview_fuzz::input in(data);
  const unsigned how = in.byte();
  const std::size_t half = in.byte();
  const string_view text = string_view::from_bytes(in.rest());
  ui one((how & 1U) != 0), two((how & 1U) != 0);
  one.term.write(text);
  two.term.write(text.substr(0, half < text.size() ? half : text.size()));
  two.term.write(half < text.size() ? text.substr(half) : string_view());
  {
    const auto a = one.term.screen(), b = two.term.screen();
    check(a->contains(a->cursor) || a->cursor.x == a->size().width, "the cursor stays on the screen");
    check(a->cursor == b->cursor, "two halves end where the whole does");
    for (int y = 0; y < a->size().height; ++y) {
      for (int x = 0; x < a->size().width; ++x) {
        check(a->at({x, y}).ch == b->at({x, y}).ch, "two halves show what the whole does");
      }
    }
  }
  check(one.app.pump().has_value(), "it draws");
  // The user looks at it, and makes it narrower.
  (void)run_input_script(one.app, one.screen,
                         "wheel up 3 3\nkey shift+pgup\ndrag 1 1 12 4\nkey a up f5\nclick 2 2\nresize 7 3\nresize 30 9\n");
  one.term.set_bounds({0, 0, 7, 3});
  check(one.app.pump().has_value(), "it draws");
  one.term.write(text);
  one.term.set_bounds({0, 0, 30, 9});
  check(one.app.pump().has_value(), "it draws");
}

} // namespace

MICROVIEW_FUZZ_TARGET(run)
