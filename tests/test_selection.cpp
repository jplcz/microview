// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Selecting rows by key, concatenating models, and loading rows as they are needed.

#include "text_log.hpp"

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/model/concat_proxy.hpp>
#include <microview/model/key_selection.hpp>
#include <microview/model/sort_filter_proxy.hpp>
#include <microview/model/string_list_model.hpp>
#include <microview/model/table_model.hpp>
#include <microview/model/tree_rows_proxy.hpp>
#include <microview/testing.hpp>
#include <microview/views/list.hpp>
#include <microview/views/table.hpp>
#include <microview/views/tree.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/cell.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/unique_ptr.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

using namespace microview;

namespace {

void script(const application &app, const memory_backend &screen, std::string_view lines) {
  ASSERT_TRUE(run_input_script(app, screen, string_view(lines)));
}

std::string text_of(const item_model &m, const model_index &i) {
  const result<item_ref> v = m.data(i, item_role::display);
  const reloco::optional<string_view> s = v ? (*v)->text() : reloco::nullopt;
  return s ? std::string(s->to_std()) : std::string("?");
}

// The selected rows of @p m, by their text, in row order.
std::string selected(const item_model &m, const key_selection &sel) {
  std::string out;
  for (std::size_t r = 0; r < m.row_count({}); ++r) {
    if (sel.contains_row(m, r)) {
      out += (out.empty() ? "" : " ") + text_of(m, m.index(r, 0, {}));
    }
  }
  return out;
}

std::string rows_of(const item_model &m) {
  std::string out;
  for (std::size_t r = 0; r < m.row_count({}); ++r) {
    out += (out.empty() ? "" : " ") + text_of(m, m.index(r, 0, {}));
  }
  return out;
}

const reloco::array<string_view, 5> fruit{{"pear", "apple", "fig", "plum", "kiwi"}};

void fill_fruit(const string_list_model &m) {
  for (const string_view f : fruit) {
    EXPECT_TRUE(m.append(f));
  }
}

// Rows "0", "1", ... loaded `page` at a time, up to `total`; with `later`, a fetch only asks, and `deliver` brings
// the page.
struct RELOCO_OWNER paged final : table_model {
  std::size_t total = 100;
  std::size_t page = 20;
  reloco::cell<std::size_t> loaded{0};
  reloco::cell<bool> later{false};
  reloco::cell<bool> asked{false};
  reloco::cell<int> fetches{0};
  std::array<std::string, 100> names{};

  paged() {
    for (std::size_t i = 0; i < names.size(); ++i) {
      names.at(i) = std::to_string(i);
    }
  }
  std::size_t rows() const noexcept override { return loaded.get(); }
  std::size_t columns() const noexcept override { return 1; }
  result<item_ref> data(const model_index &i, item_role role) const noexcept RELOCO_LIFETIMEBOUND override {
    if (role != item_role::display || !i.valid() || i.row() >= loaded.get()) {
      return lend(item_value{});
    }
    return lend(make_value(string_view(names.at(i.row()))));
  }
  bool can_fetch_more(const model_index &parent) const noexcept override {
    return !parent.valid() && loaded.get() < total && !asked.get();
  }
  result<void> fetch_more(const model_index &parent) const noexcept override {
    if (!can_fetch_more(parent)) {
      return {};
    }
    fetches.set(fetches.get() + 1);
    if (later.get()) {
      asked.set(true);
      return {};
    }
    deliver();
    return {};
  }
  void deliver() const noexcept {
    const std::size_t n = reloco::saturating_sum(loaded.get(), page) < total ? page : total - loaded.get();
    asked.set(false);
    begin_insert_rows({}, loaded.get(), loaded.get() + n - 1);
    loaded.set(loaded.get() + (n));
    end_insert_rows();
  }
};

// One top-level node, "log", whose 50 rows load ten at a time under it.
struct RELOCO_OWNER paged_tree final : item_model {
  reloco::cell<std::size_t> loaded{0};
  reloco::cell<int> fetches{0};
  std::array<std::string, 50> names{};

  paged_tree() {
    for (std::size_t i = 0; i < names.size(); ++i) {
      names.at(i) = "line " + std::to_string(i);
    }
  }
  model_index index(std::size_t row, std::size_t column,
                    const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override {
    if (column != 0 || row >= row_count(parent)) {
      return {};
    }
    return make_index(row, 0, parent.valid() ? 2 + row : 1);
  }
  model_index parent(const model_index &child) const noexcept RELOCO_LIFETIMEBOUND override {
    return child.valid() && child.internal_id() >= 2 ? make_index(0, 0, 1) : model_index{};
  }
  std::size_t row_count(const model_index &parent) const noexcept override {
    if (!parent.valid()) {
      return 1;
    }
    return parent.internal_id() == 1 ? loaded.get() : 0;
  }
  std::size_t column_count(const model_index & /*parent*/) const noexcept override { return 1; }
  result<item_ref> data(const model_index &i, item_role role) const noexcept RELOCO_LIFETIMEBOUND override {
    if (role != item_role::display || !i.valid()) {
      return lend(item_value{});
    }
    if (i.internal_id() == 1) {
      return lend(make_value(string_view("log")));
    }
    const std::string &n = names.at(i.internal_id() - 2);
    return lend(make_value(string_view(n)));
  }
  bool can_fetch_more(const model_index &parent) const noexcept override {
    return parent.valid() && parent.internal_id() == 1 && loaded.get() < names.size();
  }
  result<void> fetch_more(const model_index &parent) const noexcept override {
    if (!can_fetch_more(parent)) {
      return {};
    }
    fetches.set(fetches.get() + 1);
    begin_insert_rows(parent, loaded.get(), loaded.get() + 9);
    loaded.set(loaded.get() + (10));
    end_insert_rows();
    return {};
  }
};

} // namespace

TEST(Selection, KeySelectionHoldsKeysInOrder) {
  key_selection sel;
  ASSERT_TRUE(sel.insert(item_key{30}));
  ASSERT_TRUE(sel.insert(item_key{10}));
  ASSERT_TRUE(sel.insert(item_key{20}));
  ASSERT_TRUE(sel.insert(item_key{10}));
  EXPECT_EQ(sel.size(), 3U);
  ASSERT_EQ(sel.keys().size(), 3U);
  const reloco::span<const std::uint64_t> keys = sel.keys();
  EXPECT_EQ(keys.front(), 10U);
  EXPECT_EQ(keys.back(), 30U);
  sel.erase(item_key{20});
  EXPECT_FALSE(sel.contains(item_key{20}));
  EXPECT_TRUE(sel.contains(item_key{30}));
  string_list_model m;
  fill_fruit(m);
  ASSERT_TRUE(sel.set_rows(m, 3, 1, true));
  EXPECT_EQ(selected(m, sel), "apple fig plum");
  ASSERT_TRUE(sel.set_row(m, 4, true));
  m.remove(1, 2); // apple and fig go: their keys stay until pruned
  EXPECT_EQ(sel.size(), 4U);
  EXPECT_EQ(selected(m, sel), "plum kiwi");
  ASSERT_TRUE(sel.prune(m));
  EXPECT_EQ(sel.size(), 2U);
}

TEST(Selection, AListMarksRowsByKeySoTheyStayWhileSorted) {
  string_list_model m;
  fill_fruit(m);
  sort_filter_proxy sorted;
  sorted.set_source(m);
  key_selection sel;
  memory_backend screen{{30, 10}};
  application app{screen};
  list_box list{{0, 0, 20, 6}};
  list.set_model(sorted);
  list.set_selection(sel);
  app.desktop().insert(list);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(list.multiple_selection());
  script(app, screen, "key down\nkey shift+down shift+down"); // apple to plum
  EXPECT_EQ(selected(sorted, sel), "apple fig plum");
  script(app, screen, "key space\nkey up up up\nkey space"); // plum off, pear on
  EXPECT_EQ(selected(sorted, sel), "pear apple fig");
  ASSERT_TRUE(sorted.sort(0, true));
  EXPECT_EQ(rows_of(sorted), "apple fig kiwi pear plum");
  EXPECT_EQ(selected(sorted, sel), "apple fig pear");
  EXPECT_TRUE(list.marked(3));
  ASSERT_TRUE(sorted.set_text_filter("p", 0)); // apple, pear, plum
  EXPECT_EQ(selected(sorted, sel), "apple pear");
  sorted.clear_filter();
  EXPECT_EQ(selected(sorted, sel), "apple fig pear"); // fig was hidden, not deselected
  script(app, screen, "key ctrl+a");
  EXPECT_EQ(sel.size(), 5U);
  script(app, screen, "click 2 1"); // a plain click: only fig
  EXPECT_EQ(selected(sorted, sel), "fig");
  app.stop();
}

TEST(Selection, ATableSelectsByKeyAndStillActivatesCells) {
  string_list_model m;
  fill_fruit(m);
  key_selection sel;
  std::array<table_column, 1> columns{{{"Fruit", 10}}};
  memory_backend screen{{30, 10}};
  screen.set_now_ms(1000);
  application app{screen};
  table_view table{{0, 0, 20, 7}, reloco::span<table_column>(columns.data(), columns.size())};
  table.set_model(m);
  table.set_selection(sel);
  app.desktop().insert(table);
  ASSERT_TRUE(app.start());
  script(app, screen, "key shift+down shift+down"); // pear to fig
  EXPECT_EQ(selected(m, sel), "pear apple fig");
  script(app, screen, "key down\nkey ctrl+space"); // plum on, the rest kept
  EXPECT_EQ(selected(m, sel), "pear apple fig plum");
  script(app, screen, "key space"); // nothing to activate in the cell: toggles
  EXPECT_EQ(selected(m, sel), "pear apple fig");
  script(app, screen, "click 2 5"); // kiwi alone
  EXPECT_EQ(selected(m, sel), "kiwi");
  script(app, screen, "wait 1000\nclick 2 1"); // pear alone (a while later: not a double click)
  EXPECT_EQ(selected(m, sel), "pear");
  // Rows coming above keep the selection on its row.
  ASSERT_TRUE(m.insert(0, "date"));
  EXPECT_TRUE(table.marked(1));
  EXPECT_FALSE(table.marked(0));
  table.clear_selection();
  EXPECT_FALSE(table.multiple_selection());
  app.stop();
}

TEST(Concat, ShowsModelsOneAfterAnother) {
  string_list_model a;
  fill_fruit(a);
  string_list_model b;
  ASSERT_TRUE(b.append("rock"));
  ASSERT_TRUE(b.append("paper"));
  concat_proxy all;
  concat_proxy::part pa(all, a);
  concat_proxy::part pb(all, b);
  EXPECT_EQ(rows_of(all), "pear apple fig plum kiwi rock paper");
  EXPECT_EQ(all.column_count({}), 1U);
  // Keys stay apart, though both lists count from 1.
  EXPECT_NE(all.key(all.index(0, 0, {})), all.key(all.index(5, 0, {})));
  const item_key rock = all.key(all.index(5, 0, {}));
  EXPECT_EQ(all.find(rock, {}), all.index(5, 0, {}));
  // Edits go to the list the row comes from; the change shows at the proxy's row.
  struct log final : model_listener {
    microview_test::text_log text;
    void data_changed(const model_index &first, const model_index &last) const noexcept override {
      text += "changed " + std::to_string(first.row()) + ".." + std::to_string(last.row()) + ";";
    }
    void model_reset() const noexcept override { text += "reset;"; }
  } l;
  all.listen(l);
  ASSERT_TRUE(all.set_data(all.index(6, 0, {}), item_value(string_view("scissors")), item_role::edit));
  EXPECT_EQ(*b.text(1), "scissors");
  EXPECT_EQ(l.text, "changed 6..6;");
  // Rows coming in the first list move the second's along, and its keys with them.
  ASSERT_TRUE(a.insert(0, "date"));
  EXPECT_EQ(l.text, "changed 6..6;reset;");
  EXPECT_EQ(all.find(rock, {}), all.index(6, 0, {}));
  all.unlisten(l);
}

TEST(Concat, PartsModelsAndTheProxyGoInAnyOrder) {
  string_list_model a;
  fill_fruit(a);
  concat_proxy all;
  concat_proxy::part pa(all, a);
  {
    string_list_model b;
    ASSERT_TRUE(b.append("rock"));
    concat_proxy::part pb(all, b);
    EXPECT_EQ(all.row_count({}), 6U);
  }
  EXPECT_EQ(all.row_count({}), 5U); // the part went first, then its list
  {
    auto b = reloco::unique_ptr<string_list_model>::try_create().value();
    ASSERT_TRUE(b->append("rock"));
    concat_proxy::part pb(all, *b);
    b.reset(); // the list goes first: the part stays, empty
    EXPECT_EQ(all.row_count({}), 5U);
    EXPECT_FALSE(pb.source());
  }
  {
    auto lonely = reloco::unique_ptr<concat_proxy>::try_create().value();
    concat_proxy::part pc(*lonely, a);
    lonely.reset(); // the proxy goes first: the part stays with its list
    ASSERT_TRUE(a.append("lime"));
  }
  EXPECT_EQ(all.row_count({}), 6U);
}

TEST(Paging, ATableLoadsRowsAsTheyComeIntoSight) {
  paged source;
  std::array<table_column, 1> columns{{{"N", 8}}};
  memory_backend screen{{30, 10}};
  screen.set_now_ms(1000);
  application app{screen};
  table_view table{{0, 0, 20, 7}, reloco::span<table_column>(columns.data(), columns.size())}; // 6 rows show
  app.desktop().insert(table);
  ASSERT_TRUE(app.start());
  table.set_model(source);
  EXPECT_EQ(source.loaded.get(), 20U); // enough for a page past what shows
  EXPECT_EQ(source.fetches.get(), 1);
  script(app, screen, "key pgdn pgdn");
  EXPECT_EQ(source.loaded.get(), 20U);
  script(app, screen, "key pgdn pgdn pgdn");
  EXPECT_EQ(source.loaded.get(), 40U);
  script(app, screen, "key ctrl+end");
  EXPECT_EQ(source.loaded.get(), 60U); // the last row of 40 came into sight: one more page
  for (int i = 0; i < 10; ++i) {
    script(app, screen, "key ctrl+end");
  }
  EXPECT_EQ(source.loaded.get(), 100U);
  EXPECT_EQ(source.fetches.get(), 5);
  app.stop();
}

TEST(Paging, RowsThatComeLaterAreAskedForAgainFromTheLoop) {
  paged source;
  source.later.set(true);
  memory_backend screen{{30, 10}};
  screen.set_now_ms(1000);
  application app{screen};
  list_box list{{0, 0, 20, 8}};
  app.desktop().insert(list);
  ASSERT_TRUE(app.start());
  source.page = 5; // smaller than the list: one page does not fill it
  list.set_model(source);
  EXPECT_EQ(source.fetches.get(), 1);
  EXPECT_EQ(source.loaded.get(), 0U);
  source.deliver(); // while the model tells of its rows, the list may not ask: it asks from the loop
  EXPECT_EQ(source.fetches.get(), 1);
  script(app, screen, "wait 1"); // a timer: at least a millisecond
  EXPECT_EQ(source.fetches.get(), 2);
  source.deliver();
  script(app, screen, "wait 1");
  source.deliver();
  script(app, screen, "wait 1");
  source.deliver();
  script(app, screen, "wait 1");
  EXPECT_EQ(source.loaded.get(), 20U); // 16 rows wanted (8 shown, a page more): no fifth page yet
  EXPECT_FALSE(source.asked.get());
  app.stop();
}

TEST(Paging, ATreeLoadsANodesRowsAsItsLastRowComesIntoSight) {
  paged_tree source;
  memory_backend screen{{30, 10}};
  screen.set_now_ms(1000);
  application app{screen};
  tree_view tree{{0, 0, 20, 8}, {}};
  tree.set_model(source);
  app.desktop().insert(tree);
  ASSERT_TRUE(app.start());
  script(app, screen, "key right"); // opens log: its first ten rows
  EXPECT_EQ(source.fetches.get(), 1);
  EXPECT_EQ(tree.count(), 11U);
  script(app, screen, "key pgdn"); // rows 0 to 7 show
  EXPECT_EQ(source.fetches.get(), 1);
  script(app, screen, "key pgdn"); // rows 3 to 10: line 9, log's last row, came into sight (log itself did not)
  EXPECT_EQ(source.fetches.get(), 2);
  EXPECT_EQ(tree.count(), 21U);
  script(app, screen, "key pgdn"); // rows 10 to 17
  EXPECT_EQ(source.fetches.get(), 2);
  script(app, screen, "key pgdn"); // rows 13 to 20: line 19
  EXPECT_EQ(source.fetches.get(), 3);
  app.stop();
}
