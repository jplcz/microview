// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The Markdown view.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/view_json.hpp>
#include <microview/views/markdown.hpp>

#include <reloco/cell.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  std::string s(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
  s.erase(s.find_last_not_of(' ') + 1); // none left: npos + 1 is 0
  return s;
}

constexpr string_view page = "# Title\n"
                             "\n"
                             "Some **bold** and *italic* words, with `code` and a snake_case name,\n"
                             "joined into one paragraph.\n"
                             "\n"
                             "- first [link](one.md)\n"
                             "- second\n"
                             "  - nested\n"
                             "1. numbered\n"
                             "\n"
                             "> quoted\n"
                             "> more\n"
                             "\n"
                             "```\n"
                             "int x = 1;  // not wrapped at all, however long the line is\n"
                             "```\n"
                             "---\n"
                             "See [two](two.md) and 2 * 3 * 4, \\*not italic\\*.\n";

struct fixture {
  memory_backend screen{{30, 40}};
  application app{screen};
  markdown_view md{{0, 0, 30, 40}, page};
  fixture() {
    app.desktop().insert(md);
    EXPECT_TRUE(app.start());
    EXPECT_TRUE(app.pump());
  }
  ~fixture() { app.stop(); }
  fixture(const fixture &) = delete;
  fixture &operator=(const fixture &) = delete;
  fixture(fixture &&) = delete;
  fixture &operator=(fixture &&) = delete;
  void send(const event &e) {
    ASSERT_TRUE(screen.push(e));
    ASSERT_TRUE(app.pump());
  }
};

} // namespace

TEST(Markdown, LaysBlocksOut) {
  fixture f;
  EXPECT_EQ(row(f.screen, 0), "Title");
  EXPECT_EQ(row(f.screen, 1), "");
  EXPECT_EQ(row(f.screen, 2), "Some bold and italic words,");
  EXPECT_EQ(row(f.screen, 3), "with code and a snake_case");
  EXPECT_EQ(row(f.screen, 4), "name, joined into one");
  EXPECT_EQ(row(f.screen, 5), "paragraph.");
  EXPECT_EQ(row(f.screen, 7), "• first link");
  EXPECT_EQ(row(f.screen, 8), "• second");
  EXPECT_EQ(row(f.screen, 9), "  ◦ nested");
  EXPECT_EQ(row(f.screen, 10), "1. numbered");
  EXPECT_EQ(row(f.screen, 12), "│ quoted more");
  EXPECT_EQ(row(f.screen, 14), "  int x = 1;  // not wrapped a"); // cut
  EXPECT_EQ(row(f.screen, 16), "──────────────────────────────");
  EXPECT_EQ(row(f.screen, 18), "See two and 2 * 3 * 4, *not");
  EXPECT_EQ(row(f.screen, 19), "italic*.");
  EXPECT_EQ(f.md.line_count(), 20);
  EXPECT_EQ(f.md.link_count(), 2);

  const auto frame = f.screen.frame();
  const screen_buffer &b = *frame;
  EXPECT_TRUE(has(b.at({0, 0}).st.attrs, attr::bold | attr::underline)); // the title
  EXPECT_TRUE(has(b.at({5, 2}).st.attrs, attr::bold));                   // "bold"
  EXPECT_FALSE(has(b.at({10, 2}).st.attrs, attr::bold));
  EXPECT_TRUE(has(b.at({14, 2}).st.attrs, attr::italic));
  EXPECT_EQ(b.at({5, 3}).st, default_theme.input);          // "code"
  EXPECT_TRUE(has(b.at({8, 7}).st.attrs, attr::underline)); // "link"
  EXPECT_FALSE(has(b.at({20, 3}).st.attrs, attr::italic));  // snake_case is not emphasis
}

TEST(Markdown, WalksAndFollowsLinks) {
  reloco::ref_cell<std::string> followed{}; // before the view, whose handler sets it
  fixture f;
  f.md.on_link([&followed](string_view url) noexcept { followed.borrow_mut()->assign(url.to_std()); });
  f.app.desktop().focus(f.md);
  f.send(event::key_press(key::tab));
  EXPECT_EQ(f.md.current_link(), 0);
  EXPECT_EQ(f.screen.frame()->at({8, 7}).st, default_theme.selection);
  f.send(event::key_press(key::enter));
  EXPECT_EQ(*followed.borrow(), "one.md");
  f.send(event::key_press(key::tab));
  EXPECT_EQ(f.md.current_link(), 1);
  f.send(event::key_press(key::back_tab, modifiers::shift));
  EXPECT_EQ(f.md.current_link(), 0);
  EXPECT_EQ(f.md.link_url(1), "two.md");
  f.send(event::mouse(mouse_action::press, mouse_button::left, {5, 18})); // "two"
  EXPECT_EQ(*followed.borrow(), "two.md");
  EXPECT_EQ(f.md.current_link(), 1);
}

TEST(Markdown, LinksWebAddressesForTheTerminal) {
  memory_backend screen({30, 4});
  application app(screen);
  markdown_view md({0, 0, 30, 4}, "[web](https://example.org) [page](two.md) [c](C:/x)");
  app.desktop().insert(md);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  const point o = app.desktop().bounds().origin();
  const auto links = app.links();
  const std::uint16_t web = screen.frame()->at(o).link;
  EXPECT_EQ(links->at(web), "https://example.org");
  EXPECT_EQ(screen.frame()->at({o.x + 2, o.y}).link, web);
  EXPECT_EQ(screen.frame()->at({o.x + 3, o.y}).link, 0); // the space between
  EXPECT_EQ(screen.frame()->at({o.x + 4, o.y}).link, 0); // a page of the program's: on_link only
  EXPECT_EQ(screen.frame()->at({o.x + 9, o.y}).link, 0); // a drive, not a scheme
  app.stop();
}

TEST(Markdown, ScrollsWithItsBar) {
  memory_backend screen({30, 6});
  application app(screen);
  markdown_view md({0, 0, 29, 6}, page);
  scroll_bar bar({29, 0, 1, 6});
  md.set_scroll_bar(bar);
  app.desktop().insert(md);
  app.desktop().insert(bar);
  app.desktop().focus(md);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(bar.maximum(), md.line_count() - 6);
  ASSERT_TRUE(screen.push(event::key_press(key::end)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(md.top_line(), md.line_count() - 6);
  EXPECT_EQ(bar.value(), md.top_line());
  md.set_current_link(0); // scrolled back to it
  EXPECT_LE(md.top_line(), 7);
  md.scroll_to(-5);
  EXPECT_EQ(md.top_line(), 0);
  md.set_text("short");
  EXPECT_EQ(md.line_count(), 1);
  EXPECT_EQ(bar.maximum(), 0);
  app.stop();
}

TEST(Markdown, FromDocuments) {
  view_set views;
  view_load_error error;
  constexpr string_view doc_text = R"j({"type": "group", "children": [
      {"type": "markdown", "id": "help", "bounds": [0, 0, 20, 5], "text": "# Hi\n\n[x](y)", "scroll_bar": "bar"},
      {"type": "scroll_bar", "id": "bar", "bounds": [20, 0, 1, 5]}]})j";
  const result<const view &> root = views.load(doc_text, error);
  ASSERT_TRUE(root);
  const reloco::optional<const markdown_view &> md = views.find<markdown_view>("help");
  ASSERT_TRUE(md);
  EXPECT_EQ(md->link_count(), 1);
  EXPECT_EQ(md->attached_scroll_bar().as_ptr(), views.find<scroll_bar>("bar").as_ptr());
  const result<reloco::json> doc = views.save(*root, error);
  ASSERT_TRUE(doc);
  const result<reloco::string> text = doc->dump();
  ASSERT_TRUE(text);
  const std::string out(text->view().to_std());
  EXPECT_NE(out.find(R"j("text":"# Hi\n\n[x](y)","scroll_bar":"bar")j"), std::string::npos) << out;
}
