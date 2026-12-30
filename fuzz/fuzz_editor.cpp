// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The editor: any text, coloured as source code, and what a user does to it.
//
// Input: one byte for the language and the settings, two for the size of the text, the text, then one byte for each
// thing the user does.
// Checks beyond "no crash": the cursor and the selection stay in the text; taking everything back gives the first text.

#include "fuzz_common.hpp"

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/syntax.hpp>

#include <string>

namespace {

using namespace microview;
using microview_fuzz::check;

const syntax_language &language(unsigned n) {
  switch (n % 5) {
  case 0:
    return syntax::cpp;
  case 1:
    return syntax::json;
  case 2:
    return syntax::toml;
  case 3:
    return syntax::shell;
  default:
    return syntax::python;
  }
}

/** The parts of every line lie in it, one after the other. */
void scan(const syntax_language &lang, string_view text) {
  syntax_state state{};
  for (;;) {
    const std::size_t end = text.find('\n');
    const string_view line = end == string_view::npos ? text : text.substr(0, end);
    syntax_scanner scanner(lang, line, state);
    std::size_t last = 0;
    while (const auto p = scanner.next()) {
      check(last <= p->from && p->from < p->to && p->to <= line.size(), "parts of a line come one after the other");
      last = p->to;
    }
    state = scanner.state();
    if (end == string_view::npos) {
      return;
    }
    text = text.substr(end + 1);
  }
}

constexpr reloco::array<string_view, 32> actions{{
    "key left",       "key right",
    "key up",         "key down",
    "key home",       "key end",
    "key ctrl+left",  "key ctrl+right",
    "key shift+left", "key shift+down",
    "key shift+end",  "key ctrl+home",
    "key ctrl+end",   "key pgdn",
    "key pgup",       "key enter",
    "key tab",        "key backspace",
    "key delete",     "key backtab",
    "type x",         "type \xc5\xbc\xe4\xb8\xad",
    "type \"/*",      "click 3 2",
    "drag 1 1 9 3",   "wheel down 2 2",
    "command 8",      "command 10",
    "command 15",     "command 16",
    "command 11",     "resize 11 4",
}};

void run(reloco::span<const std::byte> data) {
  microview_fuzz::input in(data);
  const unsigned how = in.byte();
  const auto first = in.sized(2);
  const string_view text = string_view::from_bytes(first);
  const syntax_language &lang = language(how & 7U);
  scan(lang, text);

  const memory_backend screen({24, 7});
  const application app(screen);
  const editor ed({0, 0, 24, 7}, reloco::default_allocator(), 32768);
  ed.set_undo_allocator(reloco::default_allocator());
  ed.set_syntax(lang);
  ed.set_word_wrap((how & 0x10U) != 0);
  ed.set_line_numbers((how & 0x20U) != 0);
  app.desktop().insert(ed);
  check(app.start().has_value(), "it starts");
  check(ed.set_text(text).has_value(), "the text fits");
  int steps = 0;
  for (const std::byte b : in.rest()) {
    if (++steps > 100) {
      break;
    }
    (void)run_input_script(app, screen, actions[std::to_integer<std::size_t>(b) % actions.size()]);
    const std::size_t size = ed.text()->size();
    check(ed.cursor_offset() <= size && ed.selection_end() <= size, "the cursor stays in the text");
    check(ed.line_count() >= 1 && ed.cursor_line() < ed.line_count(), "the cursor is in one of the lines");
  }
  if ((how & 0x40U) != 0) {
    (void)ed.replace_all("x", "xx");
    (void)ed.find_next("\n");
  }
  for (int i = 0; i < 1000 && ed.can_undo(); ++i) {
    (void)ed.undo();
  }
  check(!ed.can_undo() && *ed.text() == text, "taking everything back gives the first text");
  app.stop();
}

} // namespace

MICROVIEW_FUZZ_TARGET(run)
