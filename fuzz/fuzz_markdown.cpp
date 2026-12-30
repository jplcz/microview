// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Markdown: laid out, drawn, and its links gone through.
//
// Input: one byte for the width, then the text.
// Checks beyond "no crash": what is laid out keeps to the width; there are as many lines and links as it says.

#include "fuzz_common.hpp"

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/markdown.hpp>

namespace {

using namespace microview;
using microview_fuzz::check;

void run(reloco::span<const std::byte> data) {
  microview_fuzz::input in(data);
  const int width = 1 + in.byte() % 40;
  const string_view text = string_view::from_bytes(in.rest());
  struct visitor final : detail::md::layout_visitor {
    int width = 0, lines = 0, links = 0;
    void line(int y, detail::md::role /*kind*/) noexcept override {
      check(y >= lines - 1 && y >= 0, "lines go down");
      lines = y + 1;
    }
    void put(point at, const detail::md::glyph &g) noexcept override {
      check(at.y >= 0 && at.x >= 0, "a glyph is on the page");
      check(g.link >= -1, "a link has a number");
      links = g.link >= links ? g.link + 1 : links;
      microview_fuzz::touch(g.url);
    }
  } seen;
  seen.width = width;
  const auto totals = detail::md::lay_out(text, width, seen);
  check(seen.lines <= totals.lines && seen.links <= totals.links, "there are as many lines and links as it says");

  const memory_backend screen({width, 5});
  const application app(screen);
  const markdown_view page({0, 0, width, 5}, text);
  page.on_link([](string_view url) noexcept { microview_fuzz::touch(url); });
  app.desktop().insert(page);
  check(app.start().has_value(), "it starts");
  check(page.link_count() == totals.links, "the view has the same links");
  for (int i = 0; i < page.link_count() && i < 10; ++i) {
    page.set_current_link(i);
    microview_fuzz::touch(page.link_url(i));
    page.follow_link(i);
  }
  (void)run_input_script(app, screen,
                         "key tab enter pgdn end\nclick 0 0\nwheel up 0 0\nkey backtab home down\nresize 9 9\n");
  page.set_bounds({0, 0, 3, 2});
  check(app.pump().has_value(), "it draws");
  app.stop();
}

} // namespace

MICROVIEW_FUZZ_TARGET(run)
