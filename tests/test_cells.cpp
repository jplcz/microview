// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Cell painters and editing a model's cells in a table.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/model/node_tree_model.hpp>
#include <microview/model/vector_table_model.hpp>
#include <microview/testing.hpp>
#include <microview/views/cell_painter.hpp>
#include <microview/views/table.hpp>
#include <microview/views/tree_table.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/string.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

using namespace microview;

namespace {

template <typename T> item_value value_of(T &&v) {
  if constexpr (std::is_constructible_v<item_value, T &&>) {
    return item_value(std::forward<T>(v));
  } else {
    result<reloco::any> r = reloco::any::try_create(std::forward<T>(v));
    return r ? item_value(std::move(*r)) : item_value{};
  }
}

std::string screen_row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool shows(const memory_backend &m, int y, const std::string &text) {
  return screen_row(m, y).find(text) != std::string::npos;
}

void script(const application &app, const memory_backend &screen, std::string_view lines) {
  ASSERT_TRUE(run_input_script(app, screen, string_view(lines)));
}

struct task {
  reloco::string title;
  int done = 0;
  bool finished = false;
};

task make_task(string_view title, int done, bool finished = false) {
  result<reloco::string> s = reloco::string::try_create(title);
  EXPECT_TRUE(s.has_value());
  return task{s ? std::move(*s) : reloco::string{}, done, finished};
}

const check_painter check;
const progress_painter progress(100);

const reloco::array<vector_column<task>, 3> task_columns{{
    {"",
     [](const task &t, item_role role, const item_model &m) noexcept {
       return role == item_role::checked ? m.make_value(t.finished) : result<item_value>(item_value{});
     },
     [](task &t, const item_value &value, item_role role) noexcept -> result<void> {
       const reloco::optional<bool> on = value.boolean();
       if (role != item_role::checked || !on.has_value()) {
         return reloco::unexpected(error::invalid_argument);
       }
       t.finished = *on;
       return {};
     },
     item_flags(item_flag::checkable)},
    {"Task",
     [](const task &t, item_role role, const item_model &m) noexcept {
       return role == item_role::display || role == item_role::edit ? m.make_value(t.title.view())
                                                                    : result<item_value>(item_value{});
     },
     [](task &t, const item_value &value, item_role /*role*/) noexcept -> result<void> {
       const reloco::optional<string_view> text = value.text();
       if (!text) {
         return reloco::unexpected(error::invalid_argument);
       }
       result<reloco::string> copy = reloco::string::try_create(*text); // the text is the editor's: keep a copy
       if (!copy) {
         return reloco::unexpected(copy.error());
       }
       t.title = std::move(*copy);
       return {};
     }},
    {"Done",
     [](const task &t, item_role role, const item_model &m) noexcept {
       return role == item_role::display || role == item_role::edit ? m.make_value(t.done)
                                                                    : result<item_value>(item_value{});
     },
     [](task &t, const item_value &value, item_role /*role*/) noexcept -> result<void> {
       const reloco::optional<std::int64_t> n = value.integer();
       if (!n || *n < 0 || *n > 100) {
         return reloco::unexpected(error::out_of_range);
       }
       t.done = reloco::checked_cast<int>(*n).unwrap_or(0); // 0 to 100: fits
       return {};
     }},
}};

struct task_table {
  // Not Sync (its function sits in a cell), so not a global: the table owns it, before the columns that name it.
  const styled_text_painter loud{[](const item_model &, const model_index &, const style &base) noexcept {
    style s = base;
    s.attrs = attr::bold;
    return s;
  }};
  vector_table_model<task> tasks{task_columns};
  std::array<table_column, 3> columns{{
      {"", 5, text_align::left, 3, false, check},
      {"", 14, text_align::left, 3, true, loud},
      {"", 12, text_align::left, 6, true, progress},
  }};
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 40, 10}, "Tasks"};
  table_view table{{1, 1, 36, 7}, reloco::span<table_column>(columns.data(), columns.size())};

  task_table() {
    EXPECT_TRUE(tasks.append(make_task("Write docs", 50)));
    EXPECT_TRUE(tasks.append(make_task("Ship", 0, true)));
    table.set_model(tasks);
    w.insert(table);
    app.desktop().insert(w);
    EXPECT_TRUE(app.start());
  }
  ~task_table() { app.stop(); }
  task_table(const task_table &) = delete;
  task_table &operator=(const task_table &) = delete;
  task_table(task_table &&) = delete;
  task_table &operator=(task_table &&) = delete;
};

} // namespace

TEST(Cells, ValuesFromText) {
  result<item_value> n = value_from_text(value_of(5), " -42 ");
  ASSERT_TRUE(n.has_value());
  ASSERT_TRUE(n->integer());
  EXPECT_EQ(*n->integer(), -42);
  EXPECT_EQ(value_from_text(value_of(5), "4x").error(), error::invalid_argument);
  EXPECT_EQ(value_from_text(value_of(5), "").error(), error::invalid_argument);
  // A whole number held as std::int64_t, as Rust parses into an i64: the column that keeps an int range-checks it.
  EXPECT_EQ(value_from_text(value_of(5), "3000000000").value().integer(), 3000000000);
  EXPECT_EQ(value_from_text(value_of(5U), "-1").error(), error::out_of_range);
  EXPECT_EQ(value_from_text(value_of(std::int64_t{0}), "99999999999999999999").error(), error::out_of_range);
  result<item_value> least = value_from_text(value_of(std::int64_t{0}), "-9223372036854775808");
  ASSERT_TRUE(least.has_value());
  EXPECT_EQ(least->integer(), INT64_MIN);
  result<item_value> yes = value_from_text(value_of(false), "yes");
  ASSERT_TRUE(yes.has_value());
  EXPECT_TRUE(*yes->boolean());
  EXPECT_EQ(value_from_text(value_of(false), "maybe").error(), error::invalid_argument);
  result<item_value> text = value_from_text(item_value{}, "free");
  ASSERT_TRUE(text.has_value());
  EXPECT_EQ(*text->text(), "free");
  EXPECT_EQ(value_of(7U).integer(), 7);
  EXPECT_EQ(value_of(UINT64_MAX).integer(), reloco::nullopt);
  EXPECT_EQ(value_of(string_view("7")).integer(), reloco::nullopt);
}

TEST(Cells, PaintersDrawChecksBarsAndStyledText) {
  task_table t;
  EXPECT_TRUE(shows(t.screen, 2, "[ ]"));
  EXPECT_TRUE(shows(t.screen, 3, "[x]"));
  EXPECT_TRUE(shows(t.screen, 1, "Task")); // titles from the model's header
  EXPECT_TRUE(shows(t.screen, 2, "Write docs"));
  EXPECT_TRUE(shows(t.screen, 2, "███░░░ 50%"));
  EXPECT_TRUE(shows(t.screen, 3, "░░░░░░░ 0%"));
  // Space toggles the check box; so does a click on it (the table is at (1, 1) in the window, cells padded).
  script(t.app, t.screen, "key space");
  EXPECT_TRUE(t.tasks.row(0)->finished);
  EXPECT_TRUE(shows(t.screen, 2, "[x]"));
  script(t.app, t.screen, "click 3 3");
  EXPECT_FALSE(t.tasks.row(1)->finished);
  EXPECT_EQ(t.table.current_row(), 1U);
}

TEST(Cells, EditingPutsTextBackAsTheCellsKind) {
  task_table t;
  script(t.app, t.screen, "key right right\nkey f2\ntype 75\nkey enter"); // Done, row 0
  EXPECT_EQ(t.tasks.row(0)->done, 75);
  EXPECT_TRUE(t.table.last_edit());
  EXPECT_TRUE(shows(t.screen, 2, "75%"));
  // Text that is not a number, a number the model refuses, and Esc: the cell stays.
  script(t.app, t.screen, "key f2\ntype lots\nkey enter");
  EXPECT_EQ(t.table.last_edit().error(), error::invalid_argument);
  script(t.app, t.screen, "key f2\ntype 101\nkey enter");
  EXPECT_EQ(t.table.last_edit().error(), error::out_of_range);
  script(t.app, t.screen, "key f2\ntype 3\nkey esc");
  EXPECT_EQ(t.tasks.row(0)->done, 75);
  // Enter edits text; the editor starts with the cell's text, all selected.
  script(t.app, t.screen, "key left\nkey enter\nkey end\ntype !\nkey enter");
  EXPECT_EQ(t.tasks.row(0)->title.view(), "Write docs!");
  // The check box column is not edited as text.
  t.table.set_current(0, 0);
  EXPECT_FALSE(t.table.edit_current());
}

TEST(Cells, AnEditFollowsItsRow) {
  task_table t;
  script(t.app, t.screen, "key down\nkey right\nkey f2\ntype Launch");
  ASSERT_TRUE(t.tasks.insert(0, make_task("Plan", 0)));
  script(t.app, t.screen, "key enter");
  EXPECT_EQ(t.tasks.row(2)->title.view(), "Launch");
  EXPECT_EQ(t.tasks.row(0)->title.view(), "Plan");
  // The row goes while it is edited: nothing is changed.
  script(t.app, t.screen, "key f2\ntype Gone");
  t.tasks.remove(2);
  script(t.app, t.screen, "key enter");
  EXPECT_EQ(t.table.last_edit().error(), error::not_found);
}

TEST(Cells, ATableGoingWhileEditingClosesItsEditor) {
  vector_table_model<task> tasks{task_columns};
  ASSERT_TRUE(tasks.append(make_task("One", 1)));
  memory_backend screen{{40, 10}};
  application app{screen};
  ASSERT_TRUE(app.start());
  {
    std::array<table_column, 3> columns{{{"", 5}, {"", 14}, {"", 12}}};
    table_view table{{0, 0, 36, 5}, reloco::span<table_column>(columns.data(), columns.size())};
    table.set_model(tasks);
    app.desktop().insert(table);
    table.set_current(0, 1);
    ASSERT_TRUE(table.edit_current());
    EXPECT_FALSE(table.edit_current()); // open already
    app.desktop().remove(table);
  }
  script(app, screen, "type x\nkey enter"); // nothing is open any more: the keys go to the desktop
  EXPECT_EQ(tasks.row(0)->title.view(), "One");
  app.stop();
}

TEST(Cells, ATreeTablePaintsAndEditsAfterItsOutline) {
  node_tree_model<task> tree{task_columns};
  const result<model_index> top = tree.append({}, make_task("Top", 10));
  ASSERT_TRUE(top.has_value());
  ASSERT_TRUE(tree.append(*top, make_task("Child", 20)));
  std::array<table_column, 2> columns{{{"", 12, text_align::left, 3, false, check}, {"", 14}}};
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 40, 10}, "Tree"};
  tree_table table{{1, 1, 32, 6}, reloco::span<table_column>(columns.data(), columns.size()), {}};
  table.set_model(tree);
  w.insert(table);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(table.outline().open_all());
  EXPECT_TRUE(app.pump()); // draws the rows
  EXPECT_TRUE(shows(screen, 2, "▾ [ ]"));
  EXPECT_TRUE(shows(screen, 3, "    [ ]"));
  script(app, screen, "key down\nkey space"); // Child's check box
  EXPECT_TRUE(tree.value(tree.index(0, 0, tree.index(0, 0, {})))->finished);
  EXPECT_TRUE(shows(screen, 3, "    [x]"));
  script(app, screen, "key right\nkey f2\ntype Renamed\nkey enter"); // Child's title
  EXPECT_EQ(tree.value(tree.index(0, 0, tree.index(0, 0, {})))->title.view(), "Renamed");
  app.stop();
}
