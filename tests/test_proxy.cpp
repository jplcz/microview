// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// compare_values, proxy_model and sort_filter_proxy.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/model/sort_filter_proxy.hpp>
#include <microview/model/string_list_model.hpp>
#include <microview/model/table_model.hpp>
#include <microview/testing.hpp>
#include <microview/views/table.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/string.hpp>

#include <array>
#include <cstdint>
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

reloco::ordering cmp(const item_value &a, const item_value &b) { return compare_values(a, b); }

constexpr reloco::ordering less = reloco::ordering::less;
constexpr reloco::ordering equal = reloco::ordering::equal;
constexpr reloco::ordering greater = reloco::ordering::greater;

const reloco::array<string_view, 6> names{{"pear", "Apple", "fig", "apple", "Banana", "plum"}};

// The proxy's rows, as text, joined by spaces.
std::string rows_of(const item_model &m) {
  std::string out;
  for (std::size_t r = 0; r < m.row_count({}); ++r) {
    const result<item_ref> v = m.data(m.index(r, 0, {}), item_role::display);
    const reloco::optional<string_view> s = v ? (*v)->text() : reloco::nullopt;
    out += (out.empty() ? "" : " ") + (s ? std::string(s->data(), s->size()) : std::string("?"));
  }
  return out;
}

// Two columns: a name and a size (an int).
struct files final : table_model {
  std::array<std::pair<string_view, int>, 4> rows_{{{"b.txt", 30}, {"a.c", 1200}, {"c", 5}, {"d.md", 30}}};
  std::size_t rows() const noexcept override { return rows_.size(); }
  std::size_t columns() const noexcept override { return 2; }
  result<item_ref> data(const model_index &i, item_role role) const noexcept override {
    if (role != item_role::display || !i.valid()) {
      return lend(item_value{});
    }
    const auto &r = rows_[i.row()];
    return lend(i.column() == 0 ? make_value(r.first) : make_value(r.second));
  }
};

} // namespace

TEST(Proxy, ValuesCompareByKindThenByValue) {
  EXPECT_EQ(cmp(item_value{}, value_of(false)), less);          // nothing first
  EXPECT_EQ(cmp(value_of(true), value_of(-5)), less);           // then flags
  EXPECT_EQ(cmp(value_of(9), value_of(string_view(""))), less); // then numbers, then text
  EXPECT_EQ(cmp(value_of(-3), value_of(2U)), less);             // numbers by value, whatever their type
  EXPECT_EQ(cmp(value_of(std::int64_t{-10}), value_of(-3)), less);
  EXPECT_EQ(cmp(value_of(7L), value_of(7ULL)), equal);
  EXPECT_EQ(cmp(value_of(~std::uint64_t{0}), value_of(std::int64_t{-1})), greater);
  EXPECT_EQ(cmp(value_of(string_view("apple")), value_of(string_view("Banana"))), less); // case aside first
  EXPECT_EQ(cmp(value_of(string_view("Apple")), value_of(string_view("apple"))), less);  // then with it
  EXPECT_EQ(cmp(value_of(string_view("ab")), value_of(string_view("abc"))), less);
  reloco::string owned;
  ASSERT_TRUE(owned.try_assign("fig"));
  EXPECT_EQ(cmp(value_of(std::move(owned)), value_of(string_view("fig"))), equal);
  EXPECT_EQ(cmp(value_of(U'a'), value_of(98)), less); // a code point is a number
}

TEST(Proxy, WithNothingSetItShowsTheSourceAsItIs) {
  string_list_model list;
  ASSERT_TRUE(list.assign(names));
  sort_filter_proxy proxy;
  EXPECT_EQ(proxy.row_count({}), 0U); // no source yet
  proxy.set_source(list);
  EXPECT_EQ(rows_of(proxy), "pear Apple fig apple Banana plum");
  EXPECT_EQ(proxy.column_count({}), 1U);
  EXPECT_FALSE(proxy.has_children(proxy.index(0, 0, {})));
  EXPECT_FALSE(proxy.index(6, 0, {}).valid());
  EXPECT_EQ(proxy.map_to_source(proxy.index(2, 0, {})), list.index(2, 0, {}));
  EXPECT_EQ(proxy.key(proxy.index(2, 0, {})), list.key(list.index(2, 0, {})));
}

TEST(Proxy, ItSortsStablyInEitherDirection) {
  string_list_model list;
  ASSERT_TRUE(list.assign(names));
  sort_filter_proxy proxy;
  proxy.set_source(list);
  ASSERT_TRUE(proxy.sort(0, true));
  EXPECT_EQ(rows_of(proxy), "Apple apple Banana fig pear plum");
  ASSERT_TRUE(proxy.sort(0, false));
  EXPECT_EQ(rows_of(proxy), "plum pear fig Banana apple Apple");
  EXPECT_EQ(proxy.map_from_source(list.index(0, 0, {})), proxy.index(1, 0, {})); // pear
  proxy.clear_sort();
  EXPECT_EQ(rows_of(proxy), "pear Apple fig apple Banana plum");

  files f;
  proxy.set_source(f);
  ASSERT_TRUE(proxy.sort(1, true)); // by size; 30 and 30 keep their order
  std::string order;
  for (std::size_t r = 0; r < proxy.row_count({}); ++r) {
    const result<item_ref> v = proxy.data(proxy.index(r, 0, {}), item_role::display);
    const string_view t = (*v)->text().value();
    order += std::string(t.data(), t.size()) + " ";
  }
  EXPECT_EQ(order, "c b.txt d.md a.c ");
  // A custom order: the source's, backwards.
  proxy.set_less([](const model_index &a, const model_index &b) noexcept { return a.row() > b.row(); });
  EXPECT_EQ(proxy.map_to_source(proxy.index(0, 0, {})).row(), 3U);
}

TEST(Proxy, ItFiltersByTextOrByAFunction) {
  string_list_model list;
  ASSERT_TRUE(list.assign(names));
  sort_filter_proxy proxy;
  proxy.set_source(list);
  ASSERT_TRUE(proxy.set_text_filter("AP", 0));
  EXPECT_EQ(rows_of(proxy), "Apple apple");
  EXPECT_FALSE(proxy.map_from_source(list.index(0, 0, {})).valid()); // pear is hidden
  ASSERT_TRUE(proxy.set_text_filter("", 0));
  EXPECT_EQ(proxy.row_count({}), 6U);
  proxy.set_filter([](const item_model &, std::size_t row) noexcept { return row % 2 == 0; });
  EXPECT_EQ(rows_of(proxy), "pear fig Banana");
  ASSERT_TRUE(proxy.sort(0, true)); // filtered and sorted
  EXPECT_EQ(rows_of(proxy), "Banana fig pear");
  proxy.clear_filter();
  EXPECT_EQ(proxy.row_count({}), 6U);

  files f;
  proxy.set_source(f);
  ASSERT_TRUE(proxy.set_text_filter("30", 1)); // numbers are matched as text
  EXPECT_EQ(proxy.row_count({}), 2U);
}

TEST(Proxy, ChangesToTheSourceShowThroughAndKeepTheOrder) {
  string_list_model list;
  ASSERT_TRUE(list.assign(names));
  sort_filter_proxy proxy;
  proxy.set_source(list);
  ASSERT_TRUE(proxy.sort(0, true));
  ASSERT_TRUE(proxy.set_text_filter("p", 0));
  EXPECT_EQ(rows_of(proxy), "Apple apple pear plum");
  ASSERT_TRUE(list.append("grape"));
  EXPECT_EQ(rows_of(proxy), "Apple apple grape pear plum");
  ASSERT_TRUE(list.append("kiwi")); // filtered out
  EXPECT_EQ(proxy.row_count({}), 5U);
  list.remove(0); // pear
  EXPECT_EQ(rows_of(proxy), "Apple apple grape plum");
  // Editing through the proxy edits the source, and the row moves to its new place.
  ASSERT_TRUE(proxy.set_data(proxy.index(0, 0, {}), value_of(string_view("zap")), item_role::edit));
  EXPECT_EQ(*list.text(0), "zap");
  EXPECT_EQ(rows_of(proxy), "apple grape plum zap");
  list.clear();
  EXPECT_EQ(proxy.row_count({}), 0U);
}

TEST(Proxy, ATableOnAProxyKeepsItsRowAndSortsByClick) {
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 40, 9}, "Proxy"};
  std::array<table_column, 1> columns{{{"Fruit", 12}}};
  table_view table{{1, 1, 38, 7}, columns};
  w.insert(table);
  app.desktop().insert(w);
  string_list_model list;
  ASSERT_TRUE(list.assign(names));
  sort_filter_proxy proxy;
  proxy.set_source(list);
  table.set_model(proxy);
  ASSERT_TRUE(app.start());
  table.set_current(2, 0); // fig
  const point o = table.screen_origin();
  const std::string click = "click " + std::to_string(o.x + 2) + " " + std::to_string(o.y);
  ASSERT_TRUE(run_input_script(app, screen, click));
  EXPECT_TRUE(proxy.sorted());
  EXPECT_EQ(rows_of(proxy), "Apple apple Banana fig pear plum");
  EXPECT_EQ(table.current_row(), 3U); // still fig
  ASSERT_TRUE(list.insert(0, "date"));
  EXPECT_EQ(table.current_row(), 4U); // still fig, after date
  ASSERT_TRUE(proxy.set_text_filter("i", 0));
  EXPECT_EQ(rows_of(proxy), "fig");
  EXPECT_EQ(table.current_row(), 0U);
  app.stop();
}

TEST(Proxy, SourceAndProxyMayGoInEitherOrder) {
  sort_filter_proxy proxy;
  {
    string_list_model brief;
    ASSERT_TRUE(brief.assign(names));
    proxy.set_source(brief);
    EXPECT_EQ(proxy.row_count({}), 6U);
  }
  EXPECT_FALSE(proxy.source());
  EXPECT_EQ(proxy.row_count({}), 0U);
  const result<item_ref> nothing = proxy.data(proxy.index(0, 0, {}), item_role::display);
  ASSERT_TRUE(nothing.has_value());
  EXPECT_TRUE((*nothing)->is_none());

  string_list_model lasting;
  ASSERT_TRUE(lasting.assign(names));
  {
    sort_filter_proxy brief;
    brief.set_source(lasting);
  }
  ASSERT_TRUE(lasting.append("kiwi")); // nobody listens any more
  proxy.set_source(lasting);
  proxy.clear_source();
  EXPECT_EQ(proxy.row_count({}), 0U);
}
