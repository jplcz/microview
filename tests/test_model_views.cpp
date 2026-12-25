// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// table_view and list_box showing an item_model: rows, headers, sorting, and the current row followed by key.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/model/string_list_model.hpp>
#include <microview/model/table_model.hpp>
#include <microview/testing.hpp>
#include <microview/views/list.hpp>
#include <microview/views/table.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/cell.hpp>

#include <array>
#include <memory>
#include <string>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

const reloco::array<string_view, 4> planets{{"Mercury", "Venus", "Earth", "Mars"}};

// Numbers as cells: row r, column c holds r * 10 + c (an int, not text). Sorting reverses the rows.
struct numbers final : table_model {
  reloco::cell<bool> reversed{false};
  std::size_t rows() const noexcept override { return 3; }
  std::size_t columns() const noexcept override { return 2; }
  result<item_ref> data(const model_index &i, item_role role) const noexcept override {
    if (role != item_role::display) {
      return lend(item_value{});
    }
    const std::size_t r = reversed.get() ? 2 - i.row() : i.row();
    return lend(make_value(static_cast<int>(r * 10 + i.column())));
  }
  item_key key(const model_index &i) const noexcept override {
    return {reversed.get() ? 2 - i.row() : i.row()}; // the original row
  }
  result<void> sort(std::size_t /*column*/, bool ascending) const noexcept override {
    begin_reset();
    reversed.set(!ascending);
    end_reset();
    return {};
  }
};

struct table_fixture {
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 40, 9}, "Models"};
  std::array<table_column, 2> columns{{{"", 10}, {"Value", 8, text_align::right}}};
  table_view table{{1, 1, 38, 7}, columns};

  table_fixture() {
    w.insert(table);
    app.desktop().insert(w);
  }
  void redraw() { EXPECT_TRUE(run_input_script(app, screen, "move 0 0")); }
};

struct list_fixture {
  memory_backend screen{{30, 10}};
  application app{screen};
  window w{{0, 0, 30, 9}, "List"};
  list_box list{{1, 1, 28, 7}};

  list_fixture() {
    w.insert(list);
    app.desktop().insert(w);
  }
  void redraw() { EXPECT_TRUE(run_input_script(app, screen, "move 0 0")); }
};

} // namespace

TEST(ModelViews, ATableShowsTheModelsCellsAndHeaders) {
  table_fixture f;
  numbers n;
  f.table.set_model(n);
  ASSERT_TRUE(f.app.start());
  EXPECT_EQ(f.table.row_count(), 3U);
  // A column without a title takes the model's header (counted from 1); one with a title keeps it.
  EXPECT_EQ(row(f.screen, 1).substr(3, 21), " 1        │ Value  ");
  EXPECT_EQ(row(f.screen, 2).substr(3, 21), " 0        │      1 ");
  EXPECT_EQ(row(f.screen, 4).substr(3, 21), " 20       │     21 ");
  f.app.stop();
}

TEST(ModelViews, SortingATableSortsItsModelAndKeepsTheCurrentRow) {
  table_fixture f;
  numbers n;
  f.table.set_model(n);
  ASSERT_TRUE(f.app.start());
  f.table.set_current(0, 0); // the row holding 0
  const point o = f.table.screen_origin();
  const std::string click = "click " + std::to_string(o.x + 2) + " " + std::to_string(o.y);
  const std::string twice = click + "\n" + click;
  ASSERT_TRUE(run_input_script(f.app, f.screen, twice)); // ascending, then descending
  EXPECT_TRUE(n.reversed.get());
  EXPECT_FALSE(f.table.sort_ascending());
  EXPECT_EQ(row(f.screen, 2).substr(3, 13), " 20       │");
  EXPECT_EQ(f.table.current_row(), 2U); // still on 0, now the last row
  f.app.stop();
}

TEST(ModelViews, TheCurrentRowFollowsItsItemThroughInsertsAndRemovals) {
  table_fixture f;
  string_list_model list;
  ASSERT_TRUE(list.assign(planets));
  f.table.set_model(list);
  ASSERT_TRUE(f.app.start());
  f.table.set_current(2, 0); // Earth
  ASSERT_TRUE(list.insert(0, "Sun"));
  EXPECT_EQ(f.table.row_count(), 5U);
  EXPECT_EQ(f.table.current_row(), 3U); // still Earth
  list.remove(0, 2);                    // Sun, Mercury
  EXPECT_EQ(f.table.current_row(), 1U);
  list.remove(1); // Earth itself: the cursor stays where it was
  EXPECT_EQ(f.table.row_count(), 2U);
  EXPECT_EQ(f.table.current_row(), 1U); // Mars
  list.remove(1);
  EXPECT_EQ(f.table.current_row(), 0U); // clamped to Venus
  ASSERT_TRUE(list.set_text(0, "Vulcan"));
  f.redraw();
  EXPECT_EQ(row(f.screen, 2).substr(3, 13), " Vulcan   │");
  f.app.stop();
}

TEST(ModelViews, AModelMayGoBeforeItsViewAndAViewBeforeItsModel) {
  table_fixture f;
  ASSERT_TRUE(f.app.start());
  {
    string_list_model brief;
    ASSERT_TRUE(brief.assign(planets));
    f.table.set_model(brief);
    EXPECT_EQ(f.table.row_count(), 4U);
  }
  EXPECT_FALSE(f.table.model());
  EXPECT_EQ(f.table.row_count(), 0U);
  f.redraw();

  string_list_model lasting;
  ASSERT_TRUE(lasting.assign(planets));
  {
    std::array<table_column, 1> one{{{"Name", 10}}};
    table_view brief({0, 0, 20, 5}, one);
    brief.set_model(lasting);
    list_box also({0, 0, 20, 5});
    also.set_model(lasting);
  }
  ASSERT_TRUE(lasting.append("Jupiter")); // nobody listens any more
  f.table.set_model(lasting);
  f.table.clear_model();
  EXPECT_FALSE(f.table.model());
  EXPECT_EQ(f.table.row_count(), 0U);
  f.app.stop();
}

TEST(ModelViews, AListShowsColumnZeroAndTypingFindsItsRows) {
  list_fixture f;
  string_list_model list;
  ASSERT_TRUE(list.assign(planets));
  f.list.set_model(list);
  ASSERT_TRUE(f.app.start());
  EXPECT_EQ(f.list.count(), 4U);
  EXPECT_EQ(*f.list.item_text(1), "Venus");
  EXPECT_NE(row(f.screen, 2).find("Venus"), std::string::npos);
  EXPECT_TRUE(f.list.type_ahead(U'm'));
  EXPECT_EQ(f.list.current(), 3U); // Mars, after Mercury (the current one)
  ASSERT_TRUE(list.insert(0, "Sun"));
  EXPECT_EQ(f.list.current(), 4U); // still Mars
  f.list.clear_model();
  EXPECT_EQ(f.list.count(), 0U); // no items of its own
  f.app.stop();
}

TEST(ModelViews, AListWritesValuesThatAreNotText) {
  list_fixture f;
  numbers n;
  f.list.set_model(n);
  ASSERT_TRUE(f.app.start());
  EXPECT_EQ(*f.list.item_text(2), "20");
  EXPECT_NE(row(f.screen, 2).find("10"), std::string::npos);
  f.app.stop();
}
