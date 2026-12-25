// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <microview/model/item_model.hpp>
#include <microview/model/string_list_model.hpp>
#include <microview/model/table_model.hpp>
#include <microview/model/vector_table_model.hpp>

#include "text_log.hpp"

#include <gtest/gtest.h>
#include <reloco/arena_allocator.hpp>
#include <reloco/array.hpp>
#include <reloco/fmt.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/string.hpp>

#include <cstdint>
#include <string>
#include <utility>

using namespace microview;

namespace {

// Collects what a sink is given.
struct RELOCO_OWNER collected {
  std::string text;
  void append(reloco::string_view sv) noexcept { text.append(sv.to_std()); }
  [[nodiscard]] reloco::sink as_sink() noexcept RELOCO_LIFETIMEBOUND {
    return reloco::sink::to<&collected::append>(*this);
  }
};

std::string text_of(const item_model &m, const model_index &i, item_role role = item_role::display) {
  collected c;
  if (!m.write_text(i, c.as_sink(), role)) {
    return "<none>";
  }
  return c.text;
}

// @p v in an any (asserting that it could be made).
template <typename T> item_value value_of(T &&v) {
  if constexpr (std::is_constructible_v<item_value, T &&>) {
    return item_value(std::forward<T>(v));
  } else {
    result<reloco::any> r = reloco::any::try_create(std::forward<T>(v));
    return r ? item_value(std::move(*r)) : item_value{};
  }
}

reloco::string owned(string_view text) {
  result<reloco::string> r = reloco::string::try_create(text);
  EXPECT_TRUE(r.has_value());
  return r ? std::move(*r) : reloco::string{};
}

std::string value_text(const item_value &v) {
  collected c;
  return write_value(v, c.as_sink()) ? c.text : "<none>";
}

// Records each notification as a line.
struct recorder final : model_listener {
  microview_test::text_log log;
  bool leave_on_insert = false;

  static std::string at(const model_index &i) {
    return i.valid() ? std::to_string(i.row()) + ":" + std::to_string(i.column()) : "-";
  }
  static std::string range(const model_index &parent, std::size_t first, std::size_t last) {
    return at(parent) + " " + std::to_string(first) + ".." + std::to_string(last) + ";";
  }

  void data_changed(const model_index &first, const model_index &last) const noexcept override {
    log += "changed " + at(first) + " " + at(last) + ";";
  }
  void rows_inserting(const model_index &p, std::size_t first, std::size_t last) const noexcept override {
    log += "inserting " + range(p, first, last);
  }
  void rows_inserted(const model_index &p, std::size_t first, std::size_t last) const noexcept override {
    log += "inserted " + range(p, first, last);
    if (leave_on_insert && listened()) {
      listened()->unlisten(*this);
    }
  }
  void rows_removing(const model_index &p, std::size_t first, std::size_t last) const noexcept override {
    log += "removing " + range(p, first, last);
  }
  void rows_removed(const model_index &p, std::size_t first, std::size_t last) const noexcept override {
    log += "removed " + range(p, first, last);
  }
  void model_resetting() const noexcept override { log += "resetting;"; }
  void model_reset() const noexcept override { log += "reset;"; }
  void model_gone() const noexcept override { log += "gone;"; }
};

const reloco::array<string_view, 3> fruit{{"apple", "pear", "plum"}};

// A fixed tree, with its nodes numbered in a table: node i's parent is parent_of[i] (0 for the top level, node
// numbers start at 1). Indexes carry the node number as their internal id; with `ids` off they carry none, and only
// the top level is reachable.
struct small_tree final : item_model {
  static constexpr std::size_t count = 7;
  //                                            1  2  3  4  5  6  7
  static constexpr reloco::array<std::size_t, count + 1> parent_of{{0, 0, 1, 1, 0, 0, 5, 5}};
  bool ids = true;

  [[nodiscard]] static std::size_t nth_child(std::size_t parent, std::size_t row) noexcept {
    std::size_t seen = 0;
    for (std::size_t n = 1; n <= count; ++n) {
      if (parent_of[n] == parent && seen++ == row) {
        return n;
      }
    }
    return 0;
  }
  [[nodiscard]] static std::size_t row_of(std::size_t node) noexcept {
    std::size_t row = 0;
    for (std::size_t n = 1; n < node; ++n) {
      row += parent_of[n] == parent_of[node] ? std::size_t{1} : std::size_t{0};
    }
    return row;
  }
  [[nodiscard]] std::size_t node_of(const model_index &i) const noexcept {
    if (!i.valid()) {
      return 0;
    }
    return ids ? i.internal_id() : nth_child(0, i.row());
  }

  model_index index(std::size_t row, std::size_t column,
                    const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override {
    if (parent.valid() && !ids) {
      return {};
    }
    const std::size_t n = nth_child(node_of(parent), row);
    if (n == 0 || column != 0) {
      return {};
    }
    return make_index(row, column, ids ? n : 0);
  }
  model_index parent(const model_index &child) const noexcept RELOCO_LIFETIMEBOUND override {
    if (!child.valid() || !ids) {
      return {};
    }
    const std::size_t p = parent_of[child.internal_id()];
    return p == 0 ? model_index{} : make_index(row_of(p), 0, p);
  }
  std::size_t row_count(const model_index &parent) const noexcept override {
    if (parent.valid() && !ids) {
      return 0;
    }
    const std::size_t p = node_of(parent);
    std::size_t n = 0;
    for (std::size_t i = 1; i <= count; ++i) {
      n += parent_of[i] == p ? std::size_t{1} : std::size_t{0};
    }
    return n;
  }
  std::size_t column_count(const model_index & /*parent*/) const noexcept override { return 1; }
  result<item_ref> data(const model_index &i, item_role role) const noexcept override {
    if (role != item_role::display || !i.valid()) {
      return lend(item_value{});
    }
    return lend(make_value(static_cast<int>(node_of(i))));
  }
};

struct grid final : table_model {
  std::size_t rows() const noexcept override { return 3; }
  std::size_t columns() const noexcept override { return 2; }
  result<item_ref> data(const model_index &i, item_role role) const noexcept override {
    if (role != item_role::display) {
      return lend(item_value{});
    }
    return lend(make_value(static_cast<int>(i.row() * 10 + i.column())));
  }
};

struct opaque {
  int x = 0;
};

} // namespace

TEST(Model, ValuesAreWrittenAsText) {
  EXPECT_EQ(value_text(item_value{}), "<none>");
  EXPECT_EQ(value_text(value_of(string_view("abc"))), "abc");
  EXPECT_EQ(value_text(value_of(owned("owned"))), "owned");
  EXPECT_EQ(value_text(value_of(true)), "true");
  EXPECT_EQ(value_text(value_of(-42)), "-42");
  EXPECT_EQ(value_text(value_of(std::uint64_t{7})), "7");
#ifdef RELOCO_ENABLE_FLOAT
  EXPECT_EQ(value_text(value_of(1.5)), "1.5");
#else
  EXPECT_EQ(value_text(value_of(1.5)), "<none>"); // floating point is opt-in (RELOCO_ENABLE_FLOAT)
#endif
  EXPECT_EQ(value_text(value_of(U'ł')), "ł");
  EXPECT_EQ(value_text(value_of(opaque{})), "<none>");
}

TEST(Model, ATableHasCellsOnlyAtTheTopLevel) {
  grid g;
  EXPECT_EQ(g.row_count({}), 3U);
  EXPECT_EQ(g.column_count({}), 2U);
  EXPECT_TRUE(g.has_children({}));
  const model_index cell = g.index(2, 1, {});
  ASSERT_TRUE(cell.valid());
  EXPECT_EQ(text_of(g, cell), "21");
  EXPECT_FALSE(g.parent(cell).valid());
  EXPECT_EQ(g.row_count(cell), 0U);
  EXPECT_FALSE(g.has_children(cell));
  EXPECT_FALSE(g.index(3, 0, {}).valid());
  EXPECT_FALSE(g.index(0, 2, {}).valid());
  EXPECT_FALSE(g.index(0, 0, cell).valid());
  EXPECT_EQ(cell.sibling(0), g.index(2, 0, {}));
  EXPECT_TRUE(g.flags(cell).contains(item_flag::enabled | item_flag::selectable));
  EXPECT_TRUE(g.flags({}).is_empty());
  collected header;
  const result<item_value> title = g.header_data(0, orientation::horizontal, item_role::display);
  ASSERT_TRUE(title.has_value());
  ASSERT_TRUE(write_value(*title, header.as_sink()));
  EXPECT_EQ(header.text, "1"); // counted from 1 by default
  EXPECT_FALSE(g.set_data(cell, item_value{}, item_role::edit).has_value());
}

TEST(Model, AStringListHoldsAndEditsItsRows) {
  string_list_model list;
  ASSERT_TRUE(list.assign(fruit));
  EXPECT_EQ(list.rows(), 3U);
  EXPECT_EQ(text_of(list, list.index(1, 0, {})), "pear");
  EXPECT_EQ(text_of(list, list.index(1, 0, {}), item_role::edit), "pear");
  EXPECT_EQ(text_of(list, list.index(1, 0, {}), item_role::tooltip), "<none>");
  EXPECT_TRUE(list.flags(list.index(0, 0, {})).contains(item_flag::editable));
  ASSERT_TRUE(list.insert(1, "fig"));
  ASSERT_TRUE(list.append("kiwi"));
  EXPECT_EQ(*list.text(0), "apple");
  EXPECT_EQ(*list.text(1), "fig");
  EXPECT_EQ(*list.text(4), "kiwi");
  EXPECT_EQ(*list.text(9), "");
  EXPECT_EQ(list.insert(9, "x").error(), error::out_of_bounds);
  ASSERT_TRUE(list.set_data(list.index(0, 0, {}), value_of(string_view("apricot")), item_role::edit));
  EXPECT_EQ(*list.text(0), "apricot");
  ASSERT_TRUE(list.set_data(list.index(0, 0, {}), value_of(owned("avocado")), item_role::edit));
  EXPECT_EQ(*list.text(0), "avocado");
  EXPECT_EQ(list.set_data(list.index(0, 0, {}), value_of(5), item_role::edit).error(), error::invalid_argument);
  EXPECT_EQ(list.set_data(list.index(0, 0, {}), item_value{}, item_role::tooltip).error(),
            error::unsupported_operation);
  list.remove(1, 2); // fig, pear
  EXPECT_EQ(list.rows(), 3U);
  EXPECT_EQ(*list.text(1), "plum");
  list.remove(2, 99); // clipped
  EXPECT_EQ(list.rows(), 2U);
  list.remove(5);
  EXPECT_EQ(list.rows(), 2U);
  list.clear();
  EXPECT_EQ(list.rows(), 0U);
}

TEST(Model, ARowKeepsItsKeyWhenRowsMoveAroundIt) {
  string_list_model list;
  ASSERT_TRUE(list.assign(fruit));
  const item_key pear = list.key(list.index(1, 0, {}));
  ASSERT_TRUE(list.insert(0, "fig"));
  EXPECT_EQ(list.find(pear, {}), list.index(2, 0, {}));
  EXPECT_EQ(list.key(list.index(2, 0, {})), pear);
  list.remove(0, 2); // fig, apple
  EXPECT_EQ(list.find(pear, {}), list.index(0, 0, {}));
  list.remove(0);
  EXPECT_FALSE(list.find(pear, {}).valid());
  ASSERT_TRUE(list.append("new"));
  EXPECT_NE(list.key(list.index(1, 0, {})), pear); // keys are not reused
  EXPECT_FALSE(list.find(pear, list.index(0, 0, {})).valid());
}

TEST(Model, ListenersHearEachChangeInTwoSteps) {
  string_list_model list;
  recorder r;
  list.listen(r);
  EXPECT_EQ(r.listened().as_ptr(), &list);
  ASSERT_TRUE(list.assign(fruit));
  ASSERT_TRUE(list.insert(1, "fig"));
  ASSERT_TRUE(list.set_text(0, "apricot"));
  list.remove(2, 2);
  list.clear();
  EXPECT_EQ(r.log, "resetting;reset;"
                   "inserting - 1..1;inserted - 1..1;"
                   "changed 0:0 0:0;"
                   "removing - 2..3;removed - 2..3;"
                   "resetting;reset;");
}

TEST(Model, AListenerMayLeaveFromItsOwnHook) {
  string_list_model list;
  recorder a;
  recorder b;
  list.listen(a);
  list.listen(b);
  a.leave_on_insert = true;
  ASSERT_TRUE(list.append("x"));
  EXPECT_FALSE(a.listened());
  ASSERT_TRUE(list.append("y"));
  EXPECT_EQ(a.log, "inserting - 0..0;inserted - 0..0;");
  EXPECT_EQ(b.log, "inserting - 0..0;inserted - 0..0;inserting - 1..1;inserted - 1..1;");
}

TEST(Model, ListenersAndModelsMayGoInEitherOrder) {
  recorder outlives;
  {
    string_list_model list;
    {
      recorder brief;
      list.listen(brief);
      list.listen(outlives);
    } // brief leaves the list as it goes
    ASSERT_TRUE(list.append("x"));
  }
  EXPECT_EQ(outlives.log, "inserting - 0..0;inserted - 0..0;gone;");
  EXPECT_FALSE(outlives.listened());

  string_list_model first;
  string_list_model second;
  recorder moving;
  first.listen(moving);
  second.listen(moving); // leaves the first
  ASSERT_TRUE(first.append("x"));
  ASSERT_TRUE(second.append("y"));
  EXPECT_EQ(moving.log, "inserting - 0..0;inserted - 0..0;");
  first.unlisten(moving); // not its model: nothing
  EXPECT_EQ(moving.listened().as_ptr(), &second);
}

TEST(Model, KeysAndFindWalkATreeWithoutRecursion) {
  small_tree t;
  ASSERT_EQ(t.row_count({}), 3U); // nodes 1, 4, 5
  const model_index n5 = t.index(2, 0, {});
  EXPECT_EQ(text_of(t, n5), "5");
  ASSERT_EQ(t.row_count(n5), 2U);
  const model_index n7 = t.index(1, 0, n5);
  EXPECT_EQ(text_of(t, n7), "7");
  EXPECT_EQ(t.parent(n7), n5);
  for (std::size_t node = 1; node <= small_tree::count; ++node) {
    const model_index found = t.find(item_key{node}, {}); // the internal id is the key
    ASSERT_TRUE(found.valid()) << node;
    EXPECT_EQ(text_of(t, found), std::to_string(node));
  }
  EXPECT_FALSE(t.find(item_key{99}, {}).valid());
  // Under a root: only its own rows.
  EXPECT_EQ(t.find(item_key{7}, n5), n7);
  EXPECT_TRUE(t.find(item_key{6}, n5).valid());
  EXPECT_FALSE(t.find(item_key{1}, n5).valid());
  EXPECT_FALSE(t.find(item_key{5}, n5).valid());                // the root itself is not under it
  EXPECT_FALSE(t.find(item_key{2}, t.index(1, 0, {})).valid()); // node 4 has no rows
}

TEST(Model, KeysFallBackToAHashOfTheRows) {
  small_tree t;
  t.ids = false;
  const model_index a = t.index(0, 0, {});
  const model_index b = t.index(1, 0, {});
  EXPECT_NE(t.key(a), t.key(b));
  EXPECT_EQ(t.key(a), t.key(t.index(0, 0, {})));
  EXPECT_EQ(t.find(t.key(b), {}), b);
  EXPECT_EQ(t.key({}), item_key{});
}

TEST(Model, TheModelAllocatesFromItsAllocator) {
  const reloco::arena_allocator arena{reloco::arena_allocator_context(4096)};
  {
    // An arena is not Sync, so lending it is unsafe: nothing here shares the model across threads.
    RELOCO_UNSAFE("the model and the arena stay on this thread, and the arena outlives the model") {
      string_list_model list(arena.ref());
      EXPECT_TRUE(list.allocator() == arena.ref());
      EXPECT_EQ(arena.context()->bytes_reserved(), 0U);
      ASSERT_TRUE(list.assign(fruit));
      EXPECT_GT(arena.context()->bytes_reserved(), 0U);
    }
  }
  // A value too big for the any's inline space comes from the model's allocator too.
  const reloco::arena_allocator values{reloco::arena_allocator_context(4096)};
  {
    RELOCO_UNSAFE("the model and the arena stay on this thread, and the arena outlives the model") {
      const string_list_model list(values.ref());
      struct big {
        reloco::array<char, 128> bytes{};
      };
      const result<item_value> small = list.make_value(1);
      EXPECT_EQ(values.context()->bytes_reserved(), 0U);
      const result<item_value> large = list.make_value(big{});
      ASSERT_TRUE(small && large);
      EXPECT_GT(values.context()->bytes_reserved(), 0U);
    }
  }
}

namespace {

struct planet {
  string_view name;
  int moons = 0;
  std::uint64_t id = 0;
};

const reloco::array<vector_column<planet>, 2> planet_columns{{
    {"Name",
     [](const planet &p, item_role role, const item_model &m) noexcept {
       return role == item_role::display ? m.make_value(p.name) : result<item_value>(item_value{});
     }},
    {"Moons",
     [](const planet &p, item_role role, const item_model &m) noexcept {
       return role == item_role::display || role == item_role::edit ? m.make_value(p.moons)
                                                                    : result<item_value>(item_value{});
     },
     [](planet &p, const item_value &value, item_role /*role*/) noexcept -> result<void> {
       const reloco::optional<std::int64_t> n = value.integer();
       if (!n) {
         return reloco::unexpected(error::invalid_argument);
       }
       const result<int> moons = reloco::checked_cast<int>(*n);
       if (!moons) {
         return reloco::unexpected(error::out_of_range);
       }
       p.moons = *moons;
       return {};
     }},
}};

} // namespace

TEST(Model, AVectorTableReadsAndWritesItsRowsThroughItsColumns) {
  vector_table_model<planet> planets(planet_columns);
  recorder r;
  planets.listen(r);
  ASSERT_TRUE(planets.append({"Earth", 1, 3}));
  ASSERT_TRUE(planets.append({"Mars", 2, 4}));
  ASSERT_TRUE(planets.insert(0, {"Venus", 0, 2}));
  EXPECT_EQ(planets.insert(9, {}).error(), error::out_of_bounds);
  EXPECT_EQ(planets.column_count({}), 2U);
  EXPECT_EQ(text_of(planets, planets.index(1, 0, {})), "Earth");
  EXPECT_EQ(text_of(planets, planets.index(2, 1, {})), "2");
  collected title;
  const result<item_value> h = planets.header_data(1, orientation::horizontal, item_role::display);
  ASSERT_TRUE(h.has_value());
  ASSERT_TRUE(write_value(*h, title.as_sink()));
  EXPECT_EQ(title.text, "Moons");
  EXPECT_FALSE(planets.flags(planets.index(0, 0, {})).contains(item_flag::editable));
  EXPECT_TRUE(planets.flags(planets.index(0, 1, {})).contains(item_flag::editable));
  r.log.clear();
  ASSERT_TRUE(planets.set_data(planets.index(1, 1, {}), value_of(5), item_role::edit));
  EXPECT_EQ(planets.row(1)->moons, 5);
  EXPECT_EQ(planets.set_data(planets.index(1, 1, {}), value_of(string_view("x")), item_role::edit).error(),
            error::invalid_argument);
  EXPECT_EQ(planets.set_data(planets.index(1, 0, {}), value_of(string_view("x")), item_role::edit).error(),
            error::unsupported_operation);
  ASSERT_TRUE(planets.update(2, [](planet &p) noexcept { p.name = "Ares"; }));
  EXPECT_EQ(r.log, "changed 1:1 1:1;changed 2:0 2:1;");
  // Keys: counted by default, so Earth keeps its key while Venus goes.
  const item_key earth = planets.key(planets.index(1, 0, {}));
  planets.remove(0);
  EXPECT_EQ(planets.find(earth, {}), planets.index(0, 0, {}));
  // Or taken from the rows.
  planets.set_key_of([](const planet &p) noexcept { return p.id; });
  EXPECT_EQ(planets.key(planets.index(1, 0, {})), item_key{4});
  EXPECT_EQ(planets.find(item_key{3}, {}), planets.index(0, 0, {}));
  planets.clear();
  EXPECT_EQ(planets.rows(), 0U);
}
