// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// table_view: virtual rows, columns, sorting and resizing.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/table.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

using namespace microview;

namespace {

constexpr command_id open_command = commands::user_commands + 7;

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

struct file {
  std::string name;
  int size;
};

class opening_app : public application {
public:
  using application::application;
  reloco::cell<int> opened{0};

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.is_command(open_command)) {
      e.clear();
      opened.set(opened.get() + 1);
      return;
    }
    application::handle_unhandled(e);
  }
};

struct fixture {
  memory_backend screen{{40, 10}};
  opening_app app{screen};
  window w{{0, 0, 40, 9}, "Files"};
  std::array<table_column, 2> columns{{{"Name", 12}, {"Size", 6, text_align::right}}};
  table_view table{{1, 1, 38, 7}, columns};
  // Shared with the table's handlers, which read and sort them while the test does too (Rust: `RefCell`).
  reloco::ref_cell<std::vector<file>> files{std::vector<file>{{"beta.txt", 30}, {"alpha.c", 1200}, {"gamma", 5}}};
  reloco::ref_cell<std::vector<std::pair<std::size_t, bool>>> sorts{};

  fixture() {
    table.set_row_count(files.borrow()->size());
    table.on_cell([this](std::size_t r, std::size_t c, const reloco::sink &out) noexcept {
      const auto all = files.borrow();
      const std::string text = c == 0 ? all->at(r).name : std::to_string(all->at(r).size);
      out.write(string_view(text));
    });
    table.on_sort([this](std::size_t c, bool ascending) noexcept {
      sorts.borrow_mut()->emplace_back(c, ascending);
      const auto all = files.borrow_mut();
      std::sort(all->begin(), all->end(), [c, ascending](const file &a, const file &b) {
        const bool less = c == 0 ? a.name < b.name : a.size < b.size;
        const bool more = c == 0 ? b.name < a.name : b.size < a.size;
        return ascending ? less : more;
      });
    });
    table.set_select_command(open_command);
    w.insert(table);
    app.desktop().insert(w);
    EXPECT_TRUE(app.start());
  }
};

} // namespace

TEST(Table, DrawsAHeaderAndAskedForCells) {
  fixture f;
  // Row text is UTF-8: after the 3-byte frame "║", 12 columns, a 3-byte "│", then 6 columns.
  EXPECT_EQ(row(f.screen, 1).substr(3, 21), " Name       │ Size ");
  EXPECT_EQ(row(f.screen, 2).substr(3, 21), " beta.txt   │   30 ");
  EXPECT_EQ(row(f.screen, 3).substr(3, 21), " alpha.c    │ 1200 ");
  EXPECT_EQ(row(f.screen, 5).substr(3, 12), "            "); // past the last row
}

TEST(Table, KeysMoveTheCurrentCellAndEnterSelects) {
  fixture f;
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key down down down right"));
  EXPECT_EQ(f.table.current_row(), 2U); // clamped
  EXPECT_EQ(f.table.current_column(), 1U);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key ctrl+home home enter"));
  EXPECT_EQ(f.table.current_row(), 0U);
  EXPECT_EQ(f.table.current_column(), 0U);
  EXPECT_EQ(f.app.opened.get(), 1);
}

TEST(Table, ClickingATitleSortsAndDraggingItsEdgeResizes) {
  fixture f;
  const point o = f.table.screen_origin();
  const std::string sort_size = "click " + std::to_string(o.x + 15) + " " + std::to_string(o.y);
  const std::string twice = sort_size + "\n" + sort_size;
  ASSERT_TRUE(run_input_script(f.app, f.screen, twice));
  ASSERT_EQ(f.sorts.borrow()->size(), 2U);
  EXPECT_EQ(f.sorts.borrow()->at(0), (std::pair<std::size_t, bool>{1, true}));
  EXPECT_EQ(f.sorts.borrow()->at(1), (std::pair<std::size_t, bool>{1, false})); // the second click reverses it
  EXPECT_EQ(f.files.borrow()->at(0).name, "alpha.c");
  EXPECT_NE(row(f.screen, 1).find("▼"), std::string::npos);
  // The line after "Name" is at x 12: drag it to 18, then far left (stops at the minimum).
  const std::string drag = "drag " + std::to_string(o.x + 12) + " " + std::to_string(o.y) + " " +
                           std::to_string(o.x + 18) + " " + std::to_string(o.y);
  ASSERT_TRUE(run_input_script(f.app, f.screen, drag));
  EXPECT_EQ(f.columns.at(0).width, 18);
  EXPECT_TRUE(f.sorts.borrow()->size() == 2U); // a resize is no sort
  const std::string shrink = "drag " + std::to_string(o.x + 18) + " " + std::to_string(o.y) + " " +
                             std::to_string(o.x) + " " + std::to_string(o.y);
  ASSERT_TRUE(run_input_script(f.app, f.screen, shrink));
  EXPECT_EQ(f.columns.at(0).width, 3);
}

TEST(Table, ClicksPickCellsAndManyRowsScroll) {
  fixture f;
  {
    const auto files = f.files.borrow_mut();
    files->clear();
    files->reserve(1000);
    for (int i = 0; i < 1000; ++i) {
      files->push_back({"file" + std::to_string(i), i});
    }
  }
  f.table.set_row_count(f.files.borrow()->size());
  const point o = f.table.screen_origin();
  const std::string click = "click " + std::to_string(o.x + 15) + " " + std::to_string(o.y + 3);
  ASSERT_TRUE(run_input_script(f.app, f.screen, click));
  EXPECT_EQ(f.table.current_row(), 2U);
  EXPECT_EQ(f.table.current_column(), 1U);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key ctrl+end"));
  EXPECT_EQ(f.table.current_row(), 999U);
  EXPECT_EQ(f.table.top_row(), 994U); // six rows below the header
  EXPECT_NE(row(f.screen, 7).find("file999"), std::string::npos);
}

TEST(Table, WideColumnsScrollSideways) {
  fixture f;
  f.columns.at(0).width = 30;
  f.columns.at(1).width = 20;
  f.table.invalidate();
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key right"));
  EXPECT_EQ(f.table.column_x(1), 38 - 20); // the second column's right edge at the view's
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key left"));
  EXPECT_EQ(f.table.column_x(0), 0);
}
