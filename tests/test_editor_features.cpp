// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// editor: growing storage, the line-number gutter and highlighting.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>
#include <reloco/default_allocator.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

std::string str(string_view s) { return std::string(s.to_std()); }

} // namespace

TEST(TextBuffer, GrowsFromAnAllocatorUpToItsLimit) {
  text_buffer b(reloco::default_allocator(), 1000);
  EXPECT_TRUE(b.growable());
  EXPECT_EQ(b.capacity(), 0U); // nothing until text comes
  ASSERT_TRUE(b.insert(0, "hello"));
  EXPECT_EQ(b.capacity(), 256U);
  const std::string big(600, 'x');
  ASSERT_TRUE(b.insert(5, string_view(big.data(), big.size())));
  EXPECT_EQ(b.capacity(), 605U); // past 512 at once: just what it needs
  EXPECT_EQ(b.text().substr(0, 6), "hellox");
  ASSERT_TRUE(b.insert(0, string_view(reloco::span<const char>(big).first(395))));
  EXPECT_EQ(b.size(), 1000U);
  EXPECT_EQ(b.capacity(), 1000U); // doubled, but held to the limit
  EXPECT_FALSE(b.insert(0, "!"));
  EXPECT_EQ(b.size(), 1000U);
  b.erase(0, 1000);
  EXPECT_EQ(b.capacity(), 1000U); // never shrinks
}

TEST(EditorStorage, AGrowingEditorTakesLongText) {
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 40, 9}, "Long"};
  editor ed{{1, 1, 38, 7}, reloco::default_allocator(), 64 * 1024};
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  std::string text;
  for (int i = 0; i < 2000; ++i) {
    text += "line " + std::to_string(i) + "\n";
  }
  ASSERT_TRUE(ed.set_text(string_view(text.data(), text.size())));
  EXPECT_EQ(ed.line_count(), 2001U);
  ASSERT_TRUE(run_input_script(app, screen, "key ctrl+end\ntype the end"));
  EXPECT_EQ(str(ed.text()->substr(ed.text()->size() - 7)), "the end");
  const std::string too_big(70 * 1024, 'y');
  EXPECT_FALSE(ed.set_text(string_view(too_big.data(), too_big.size())));
}

TEST(EditorGutter, NumbersLinesAndShiftsTheText) {
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 30, 9}, "Code"};
  std::array<char, 512> bytes{};
  editor ed{{1, 1, 20, 4}, reloco::span<char>(bytes.data(), bytes.size())};
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(ed.set_text("int a;\nlong words wrap around here\nend"));
  ed.set_line_numbers(true);
  ed.set_word_wrap(true);
  EXPECT_EQ(ed.gutter_width(), 3);
  ASSERT_TRUE(app.pump());
  // The window frame takes 3 bytes ("║"); the gutter is " 1 ".
  EXPECT_EQ(row(screen, 1).substr(3, 9), " 1 int a;");
  EXPECT_EQ(row(screen, 2).substr(3, 14), " 2 long words ");
  EXPECT_EQ(row(screen, 3).substr(3, 3), "   "); // a wrapped row: no number
  EXPECT_EQ(row(screen, 4).substr(3, 6), " 3 end");
  // The cursor and clicks allow for the gutter.
  ASSERT_TRUE(run_input_script(app, screen, "key ctrl+home"));
  ASSERT_TRUE(ed.cursor().has_value());
  EXPECT_EQ(ed.cursor()->x, 3);
  const point o = ed.screen_origin();
  const std::string click = "click " + std::to_string(o.x + 5) + " " + std::to_string(o.y);
  ASSERT_TRUE(run_input_script(app, screen, click));
  EXPECT_EQ(ed.cursor_offset(), 2U);
}

TEST(EditorHighlighting, ColoursMarkedRangesUnderTheSelection) {
  reloco::cell<int> calls{0};
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 30, 9}, "Code"};
  std::array<char, 512> bytes{};
  editor ed{{1, 1, 20, 4}, reloco::span<char>(bytes.data(), bytes.size())};
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(ed.set_text("int a;\nint b;"));
  ed.set_highlighter([&calls](std::size_t line, string_view text, highlight_sink &out) noexcept {
    calls.set(calls.get() + 1);
    if (text.substr(0, 3) == "int") {
      out.mark(0, 3, line == 0 ? color::light_green() : color::light_cyan(), attr::bold);
    }
  });
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(calls.get(), 2);
  const point o = ed.screen_origin();
  EXPECT_EQ(screen.frame()->at(o).st.fg, color::light_green());
  EXPECT_TRUE(has(screen.frame()->at(o).st.attrs, attr::bold));
  EXPECT_EQ(screen.frame()->at({o.x, o.y + 1}).st.fg, color::light_cyan());
  EXPECT_NE(screen.frame()->at({o.x + 4, o.y}).st.fg, color::light_green()); // past the mark
  ed.select(0, 2);
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(screen.frame()->at(o).st, default_theme.selection);
}
