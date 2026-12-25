// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Arrow keys between controls, focus marks, the context-menu key, hover and tooltips, and the tree table, masked
// input, hex view and diff view.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/diff_view.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/hex_view.hpp>
#include <microview/views/masked_input.hpp>
#include <microview/views/tree_table.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <reloco/default_allocator.hpp>
#include <reloco/fmt.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool on_screen(const memory_backend &m, const std::string &part) {
  for (int y = 0; y < m.size().height; ++y) {
    if (row(m, y).find(part) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

char32_t char_at(const memory_backend &m, int x, int y) { return m.frame()->at({x, y}).ch; }

void script(const application &app, const memory_backend &screen, const char *text) {
  ASSERT_TRUE(run_input_script(app, screen, text));
}

// A window with a grid of buttons:
//   a b
//   c d
//       e (lower right, out of line)
struct grid {
  memory_backend screen{{60, 20}};
  application app{screen};
  window w{{0, 0, 50, 16}, "Grid"};
  button a{{2, 2, 8, 1}, "A", commands::ok};
  button b{{14, 2, 8, 1}, "B", commands::ok};
  button c{{2, 5, 8, 1}, "C", commands::ok};
  button d{{14, 5, 8, 1}, "D", commands::ok};
  button e{{30, 9, 8, 1}, "E", commands::ok};

  grid() {
    w.insert(a);
    w.insert(b);
    w.insert(c);
    w.insert(d);
    w.insert(e);
    app.desktop().insert(w);
  }
};

} // namespace

TEST(ArrowFocus, MovesToTheNearestControlThatWay) {
  grid g;
  ASSERT_TRUE(g.app.start());
  ASSERT_TRUE(g.a.focused());
  script(g.app, g.screen, "key right");
  EXPECT_TRUE(g.b.focused());
  script(g.app, g.screen, "key down");
  EXPECT_TRUE(g.d.focused()); // in line below beats nearer diagonals
  script(g.app, g.screen, "key left");
  EXPECT_TRUE(g.c.focused());
  script(g.app, g.screen, "key up");
  EXPECT_TRUE(g.a.focused());
  script(g.app, g.screen, "key up"); // nothing above: stays
  EXPECT_TRUE(g.a.focused());
  script(g.app, g.screen, "key down\nkey down"); // nothing in line: the nearest below
  EXPECT_TRUE(g.e.focused());
  g.app.stop();
}

TEST(ArrowFocus, ControlsThatUseArrowsKeepThem) {
  memory_backend screen{{60, 20}};
  application app{screen};
  window w{{0, 0, 50, 16}, "Edit"};
  std::array<char, 16> bytes{};
  input_line in{{2, 2, 20, 1}, reloco::span<char>(bytes.data(), bytes.size())};
  button below{{2, 5, 8, 1}, "OK", commands::ok};
  w.insert(in);
  w.insert(below);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  script(app, screen, "type ab\nkey left");
  EXPECT_TRUE(in.focused()); // Left moved the cursor
  script(app, screen, "key down");
  EXPECT_TRUE(below.focused()); // an input line has no use for Down
  app.stop();
}

TEST(FocusHints, MarkEachControlAndJumpToOne) {
  grid g;
  ASSERT_TRUE(g.app.start());
  script(g.app, g.screen, "key ctrl+g");
  ASSERT_TRUE(g.app.focus_hints_shown());
  // Marks in Tab order, on each control's first cell.
  EXPECT_EQ(char_at(g.screen, 2, 2), U'1');
  EXPECT_EQ(char_at(g.screen, 14, 2), U'2');
  EXPECT_EQ(char_at(g.screen, 30, 9), U'5');
  EXPECT_TRUE(on_screen(g.screen, "Press a mark"));
  script(g.app, g.screen, "key 4");
  EXPECT_FALSE(g.app.focus_hints_shown());
  EXPECT_TRUE(g.d.focused());
  EXPECT_NE(char_at(g.screen, 2, 2), U'1'); // the marks are gone
  script(g.app, g.screen, "key ctrl+g\nkey esc");
  EXPECT_FALSE(g.app.focus_hints_shown());
  EXPECT_TRUE(g.d.focused()); // Esc only puts them away
  g.app.stop();
}

TEST(ContextMenuKey, OpensTheFocusedViewsMenu) {
  memory_backend screen{{60, 20}};
  application app{screen};
  window w{{0, 0, 50, 16}, "Edit"};
  std::array<char, 16> bytes{};
  input_line in{{2, 2, 20, 1}, reloco::span<char>(bytes.data(), bytes.size())};
  w.insert(in);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  script(app, screen, "type hello\nkey shift+f10");
  EXPECT_TRUE(on_screen(screen, "Select all"));
  script(app, screen, "key esc\nkey menu");
  EXPECT_TRUE(on_screen(screen, "Select all"));
  script(app, screen, "key esc");
  EXPECT_FALSE(on_screen(screen, "Select all"));
  app.stop();
}

TEST(Hover, MarksTheViewUnderThePointerAndShowsItsTooltip) {
  grid g;
  g.screen.set_now_ms(1); // timers need a clock
  g.b.set_tooltip("Second button");
  g.w.set_tooltip("The grid window");
  ASSERT_TRUE(g.app.start());
  script(g.app, g.screen, "move 15 2");
  EXPECT_TRUE(g.b.hovered());
  EXPECT_EQ(g.app.hovered_view().as_ptr(), &g.b);
  EXPECT_TRUE(g.app.tooltip_shown().empty()); // not yet
  script(g.app, g.screen, "wait 800\nmove 15 2");
  EXPECT_EQ(str(g.app.tooltip_shown()), "Second button");
  EXPECT_TRUE(on_screen(g.screen, "Second button"));
  script(g.app, g.screen, "move 40 13"); // the window itself: its own tooltip, after a rest
  EXPECT_FALSE(g.b.hovered());
  EXPECT_TRUE(g.app.tooltip_shown().empty());
  EXPECT_FALSE(on_screen(g.screen, "Second button"));
  script(g.app, g.screen, "wait 800\nmove 40 13");
  EXPECT_EQ(str(g.app.tooltip_shown()), "The grid window");
  script(g.app, g.screen, "key x");
  EXPECT_TRUE(g.app.tooltip_shown().empty()); // a key puts it away
  g.app.stop();
}

TEST(Hover, MovesDoNotReachViewsAsDrags) {
  memory_backend screen{{60, 20}};
  application app{screen};
  window w{{0, 0, 50, 16}, "Edit"};
  std::array<char, 64> bytes{};
  editor ed{{1, 1, 40, 10}, reloco::span<char>(bytes.data(), bytes.size())};
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  script(app, screen, "type hello world\nkey home");
  script(app, screen, "move 3 1\nmove 9 1");
  EXPECT_EQ(str(ed.selected_text()), ""); // hovering selects nothing
  app.stop();
}

TEST(Hover, TheStatusLineHintUnderThePointer) {
  memory_backend screen{{60, 10}};
  application app{screen};
  app.status().set_text("~F2~ Save  ~F3~ Open");
  ASSERT_TRUE(app.start());
  EXPECT_FALSE(app.status().hint_at(0).has_value());
  const auto save = app.status().hint_at(2);
  ASSERT_TRUE(save.has_value());
  EXPECT_EQ(save->first, 1);
  EXPECT_EQ(save->second, 8); // "F2 Save"
  const auto open = app.status().hint_at(11);
  ASSERT_TRUE(open.has_value());
  EXPECT_EQ(open->first, 10);
  EXPECT_FALSE(app.status().hint_at(9).has_value()); // the gap
  script(app, screen, "move 3 9");
  EXPECT_EQ(app.hovered_view().as_ptr(), &app.status());
  app.stop();
}

TEST(Hover, ForgetsAViewTakenOffTheScreen) {
  grid g;
  ASSERT_TRUE(g.app.start());
  script(g.app, g.screen, "move 15 2");
  ASSERT_TRUE(g.b.hovered());
  g.w.remove(g.b);
  EXPECT_FALSE(g.app.hovered_view());
  EXPECT_FALSE(g.b.hovered());
  g.app.stop();
}

TEST(TreeTable, OpensAndClosesRowsInTheFirstColumn) {
  std::array<tree_node, 5> nodes{{{"src", 0, false}, {"main.cpp", 1}, {"util.cpp", 1}, {"docs", 0, true}, {"a.md", 1}}};
  std::array<table_column, 2> columns{{{"Name", 16}, {"Size", 6, text_align::right}}};
  const std::array<int, 5> sizes{{0, 120, 80, 0, 9}};
  memory_backend screen{{40, 12}};
  application app{screen};
  window w{{0, 0, 40, 10}, "Files"};
  tree_table t{{1, 1, 30, 7},
               reloco::span<table_column>(columns.data(), columns.size()),
               reloco::span<tree_node>(nodes.data(), nodes.size())};
  t.on_cell([&sizes](std::size_t node, std::size_t column, const reloco::sink &out) noexcept {
    if (column == 1 && sizes.at(node) > 0) {
      microfmt::format_to(out, "{}", sizes.at(node));
    } else if (column == 0) {
      out.write(node == 0 ? "src"
                          : (node == 1 ? "main.cpp" : (node == 2 ? "util.cpp" : (node == 3 ? "docs" : "a.md"))));
    }
  });
  w.insert(t);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(t.row_count(), 3U); // src (closed), docs, a.md
  EXPECT_TRUE(on_screen(screen, "▸ src"));
  EXPECT_TRUE(on_screen(screen, "  a.md"));
  script(app, screen, "key right");
  EXPECT_EQ(t.row_count(), 5U);
  EXPECT_TRUE(on_screen(screen, "▾ src"));
  EXPECT_TRUE(on_screen(screen, "120"));
  script(app, screen, "key down\nkey left");
  EXPECT_EQ(t.current_node(), 0U); // Left on a child goes to its parent
  script(app, screen, "key left");
  EXPECT_EQ(t.row_count(), 3U);
  script(app, screen, "key +");
  EXPECT_EQ(t.row_count(), 5U);
  script(app, screen, "key right");
  EXPECT_EQ(t.current_column(), 1U); // already open: Right goes on to the next column
  // A click on docs' marker: the table is at (1, 1), its header on y 1, docs on its fourth row; cells are padded.
  script(app, screen, "click 2 5");
  EXPECT_FALSE(nodes.at(3).open);
  EXPECT_EQ(t.row_count(), 4U);
  app.stop();
}

TEST(MaskedInput, FillsPositionsAndSkipsLiterals) {
  memory_backend screen{{40, 8}};
  application app{screen};
  window w{{0, 0, 40, 6}, "Date"};
  std::array<char, 10> bytes{};
  masked_input date{{2, 2, 14, 1}, "9999-99-99", reloco::span<char>(bytes.data(), bytes.size())};
  w.insert(date);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(str(date.text()), "____-__-__");
  EXPECT_TRUE(date.empty());
  EXPECT_TRUE(date.validate());
  script(app, screen, "type 2026x12");
  EXPECT_EQ(str(date.text()), "2026-12-__"); // x refused; the dash skipped
  EXPECT_FALSE(date.validate());             // half filled
  script(app, screen, "type -14");
  EXPECT_EQ(str(date.text()), "2026-12-14"); // a typed literal just moves past it
  EXPECT_TRUE(date.complete());
  EXPECT_TRUE(date.validate());
  script(app, screen, "key backspace");
  EXPECT_EQ(str(date.text()), "2026-12-1_");
  script(app, screen, "key backspace\nkey backspace");
  EXPECT_EQ(str(date.text()), "2026-1_-__");
  date.set_text("1999.01.02");
  EXPECT_EQ(str(date.text()), "1999-01-02");
  script(app, screen, "move 0 0"); // a frame
  EXPECT_TRUE(on_screen(screen, "1999-01-02"));
  app.stop();
}

TEST(MaskedInput, UndoesEditsAndCutsCopiesAndPastes) {
  memory_backend screen{{40, 8}};
  application app{screen};
  window w{{0, 0, 40, 6}, "Date"};
  std::array<char, 10> bytes{};
  std::array<char, 256> undo{};
  masked_input date{{2, 2, 14, 1}, "9999-99-99", reloco::span<char>(bytes.data(), bytes.size())};
  date.set_undo_buffer(reloco::span<char>(undo.data(), undo.size()));
  w.insert(date);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  const auto press = [&app, &screen](char32_t c) {
    ASSERT_TRUE(screen.push(event::character(c, modifiers::ctrl)));
    ASSERT_TRUE(app.pump());
  };
  script(app, screen, "type 2026");
  EXPECT_EQ(str(date.text()), "2026-__-__");
  press(U'z'); // a position at a time: positions are replaced, not inserted
  EXPECT_EQ(str(date.text()), "202_-__-__");
  EXPECT_EQ(date.cursor_position(), 3U);
  press(U'z');
  EXPECT_EQ(str(date.text()), "20__-__-__");
  press(U'y');
  EXPECT_EQ(str(date.text()), "202_-__-__");
  script(app, screen, "key backspace"); // an edit after an undo: what could be redone is gone
  EXPECT_FALSE(date.can_redo());

  date.set_text("2026-12-14"); // set from code: nothing to undo
  EXPECT_FALSE(date.can_undo());
  press(U'c');
  EXPECT_EQ(str(app.clipboard()), "2026-12-14");
  press(U'x');
  EXPECT_EQ(str(date.text()), "____-__-__");
  EXPECT_EQ(str(app.clipboard()), "2026-12-14");
  press(U'z'); // the cut, in one step
  EXPECT_EQ(str(date.text()), "2026-12-14");

  date.clear();
  app.copy_to_clipboard("1999/1x2\nnext line"); // literals and refused characters left out, one line only
  press(U'v');
  EXPECT_EQ(str(date.text()), "1999-12-__");
  EXPECT_EQ(date.cursor_position(), 8U); // after what went in
  press(U'z');
  EXPECT_TRUE(date.empty());
  app.stop();
}

TEST(HexView, EditsBytesInHexAndText) {
  std::array<std::uint8_t, 40> data{};
  for (std::size_t i = 0; i < data.size(); ++i) {
    data.at(i) = static_cast<std::uint8_t>(0x40 + i);
  }
  memory_backend screen{{80, 10}};
  application app{screen};
  window w{{0, 0, 80, 8}, "Hex"};
  hex_view hex{{1, 1, 76, 5}, reloco::span<std::uint8_t>(data.data(), data.size())};
  hex.set_base_address(0x1000);
  w.insert(hex);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(hex.bytes_per_row(), 16U);
  EXPECT_TRUE(on_screen(screen, "00001000  40 41 42"));
  EXPECT_TRUE(on_screen(screen, "@ABCDEFGHIJKLMNO"));
  script(app, screen, "type 7f");
  EXPECT_EQ(data.at(0), 0x7f);
  EXPECT_EQ(hex.offset(), 1U);
  script(app, screen, "key down\nkey ctrl+t\ntype Z");
  EXPECT_EQ(data.at(17), 'Z');
  EXPECT_TRUE(hex.in_text());
  script(app, screen, "key ctrl+z");
  EXPECT_EQ(data.at(17), 0x51);
  script(app, screen, "key ctrl+z");
  EXPECT_EQ(data.at(0), 0x40);
  script(app, screen, "key ctrl+y");
  EXPECT_EQ(data.at(0), 0x7f);
  hex.set_read_only(true);
  script(app, screen, "key ctrl+home\ntype Q");
  EXPECT_EQ(data.at(0), 0x7f);
  app.stop();
}

TEST(DiffView, PairsChangesSideBySide) {
  const string_view before = "one\ntwo\nthree\nfour\nfive\n";
  const string_view after = "one\n2\nthree\nfour\nfour and a half\nfive\nsix\n";
  memory_backend screen{{80, 12}};
  application app{screen};
  window w{{0, 0, 80, 10}, "Diff"};
  diff_view diff{{1, 1, 76, 8}};
  ASSERT_TRUE(diff.set_texts(before, after));
  w.insert(diff);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  const auto rows_ref = diff.rows();
  const reloco::span<const diff_row> rows = *rows_ref;
  ASSERT_EQ(rows.size(), 7U);
  EXPECT_EQ(rows[0].kind, diff_kind::same);
  EXPECT_EQ(rows[1].kind, diff_kind::changed); // two -> 2
  EXPECT_EQ(str(diff.left_line(rows[1].left)), "two");
  EXPECT_EQ(str(diff.right_line(rows[1].right)), "2");
  EXPECT_EQ(rows[4].kind, diff_kind::added);
  EXPECT_EQ(rows[4].left, diff_view::none);
  EXPECT_EQ(rows[6].kind, diff_kind::added);
  EXPECT_EQ(diff.change_count(), 3U);
  EXPECT_TRUE(on_screen(screen, "two"));
  EXPECT_TRUE(on_screen(screen, "four and a half"));
  script(app, screen, "key n");
  EXPECT_EQ(diff.current_row(), 1U);
  script(app, screen, "key n\nkey n");
  EXPECT_EQ(diff.current_row(), 6U);
  script(app, screen, "key p");
  EXPECT_EQ(diff.current_row(), 4U);
  app.stop();
}

TEST(DiffView, IdenticalAndEmptyTexts) {
  diff_view diff{{0, 0, 40, 5}};
  ASSERT_TRUE(diff.set_texts("a\nb\n", "a\nb\n"));
  EXPECT_EQ(diff.rows()->size(), 2U);
  EXPECT_EQ(diff.change_count(), 0U);
  ASSERT_TRUE(diff.set_texts("", "x\n"));
  {
    const auto added_ref = diff.rows(); // let go before the texts change
    const reloco::span<const diff_row> added = *added_ref;
    ASSERT_EQ(added.size(), 1U);
    EXPECT_EQ(added[0].kind, diff_kind::added);
  }
  ASSERT_TRUE(diff.set_texts("x\ny", ""));
  const auto removed_ref = diff.rows();
  const reloco::span<const diff_row> removed = *removed_ref;
  ASSERT_EQ(removed.size(), 2U);
  EXPECT_EQ(removed[1].kind, diff_kind::removed);
}
