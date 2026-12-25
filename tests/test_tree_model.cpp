// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include "text_log.hpp"

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/model/json_tree_model.hpp>
#include <microview/model/node_tree_model.hpp>
#include <microview/model/tree_rows_proxy.hpp>
#include <microview/testing.hpp>
#include <microview/views/tree.hpp>
#include <microview/views/tree_table.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/cell.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace microview;

namespace {

// Appends what a sink writes to @p out (the sink borrows it).
void append_std(std::string &out, reloco::string_view sv) noexcept { out.append(sv.to_std()); }

struct file {
  string_view name;
  int size = 0;
  std::uint64_t id = 0;
};

const reloco::array<vector_column<file>, 2> file_columns{{
    {"Name",
     [](const file &f, item_role role, const item_model &m) noexcept {
       return role == item_role::display ? m.make_value(f.name) : result<item_value>(item_value{});
     }},
    {"Size",
     [](const file &f, item_role role, const item_model &m) noexcept {
       return role == item_role::display ? m.make_value(f.size) : result<item_value>(item_value{});
     }},
}};

std::string text_of(const item_model &m, const model_index &i) {
  const result<item_ref> v = m.data(i, item_role::display);
  const reloco::optional<string_view> s = v ? (*v)->text() : reloco::nullopt;
  return s ? std::string(s->to_std()) : std::string("?");
}

// The rows of a flat model, each as its depth in dots and its text.
std::string rows_of(const tree_rows_proxy &p) {
  std::string out;
  for (std::size_t r = 0; r < p.row_count({}); ++r) {
    out += (out.empty() ? "" : " ") + std::string(p.depth(r), '.') + text_of(p, p.index(r, 0, {}));
  }
  return out;
}

// The whole tree, depth first, each node as its depth in dots and its text.
std::string tree_of(const item_model &m) {
  std::string out;
  struct frame {
    model_index parent;
    std::size_t row;
  };
  std::vector<frame> stack{{model_index{}, 0}};
  while (!stack.empty()) {
    frame &f = stack.at(stack.size() - 1);
    if (f.row >= m.row_count(f.parent)) {
      stack.resize(stack.size() - 1);
      continue;
    }
    const model_index at = m.index(f.row++, 0, f.parent);
    EXPECT_EQ(m.parent(at), f.parent);
    out += (out.empty() ? "" : " ") + std::string(stack.size() - 1, '.') + text_of(m, at);
    stack.push_back({at, 0});
  }
  return out;
}

model_index added(result<model_index> r) {
  EXPECT_TRUE(r.has_value());
  return r ? *r : model_index{};
}

struct tree_fixture {
  node_tree_model<file> files{file_columns};
  model_index src, lib, docs;

  tree_fixture() {
    src = added(files.append({}, {"src", 0, 10}));
    (void)added(files.append(src, {"main.cpp", 120, 11}));
    lib = added(files.append(src, {"lib", 0, 12}));
    (void)added(files.append(lib, {"a.cpp", 30, 13}));
    (void)added(files.append(lib, {"b.cpp", 40, 14}));
    docs = added(files.append({}, {"docs", 0, 20}));
    (void)added(files.append(docs, {"guide.md", 5, 21}));
    (void)added(files.append({}, {"README", 1, 30}));
  }
};

// One top-level row, "remote", whose two rows load only when asked to.
struct lazy final : item_model {
  reloco::cell<bool> loaded{false};
  reloco::cell<int> fetches{0};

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
    return parent.internal_id() == 1 && loaded.get() ? 2 : 0;
  }
  std::size_t column_count(const model_index & /*parent*/) const noexcept override { return 1; }
  result<item_ref> data(const model_index &i, item_role role) const noexcept override {
    if (role != item_role::display || !i.valid()) {
      return lend(item_value{});
    }
    return lend(make_value(string_view(i.internal_id() == 1 ? "remote" : i.internal_id() == 2 ? "x" : "y")));
  }
  bool can_fetch_more(const model_index &parent) const noexcept override {
    return parent.valid() && parent.internal_id() == 1 && !loaded.get();
  }
  result<void> fetch_more(const model_index &parent) const noexcept override {
    if (!can_fetch_more(parent)) {
      return {};
    }
    fetches.set(fetches.get() + 1);
    begin_insert_rows(parent, 0, 1);
    loaded.set(true);
    end_insert_rows();
    return {};
  }
};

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

} // namespace

TEST(TreeModel, NodesLiveUnderTheirParents) {
  tree_fixture t;
  EXPECT_EQ(tree_of(t.files), "src .main.cpp .lib ..a.cpp ..b.cpp docs .guide.md README");
  EXPECT_EQ(t.files.size(), 8U);
  EXPECT_EQ(t.files.row_count({}), 3U);
  EXPECT_EQ(t.files.row_count(t.lib), 2U);
  EXPECT_TRUE(t.files.has_children(t.src));
  EXPECT_FALSE(t.files.has_children(t.files.index(0, 0, t.src)));
  EXPECT_EQ(t.files.value(t.lib)->name, "lib");
  EXPECT_EQ(text_of(t.files, t.files.index(1, 0, t.lib)), "b.cpp");
  EXPECT_EQ(t.files.parent(t.files.index(1, 0, t.lib)), t.lib);
  EXPECT_FALSE(t.files.index(2, 0, t.lib).valid());
  EXPECT_EQ(t.files.insert(t.lib, 3, {}).error(), error::out_of_bounds);
}

TEST(TreeModel, RemovingANodeRemovesWhatIsUnderItAndReusesTheSlots) {
  tree_fixture t;
  const item_key readme = t.files.key(t.files.index(2, 0, {}));
  t.files.remove(t.src);
  EXPECT_EQ(tree_of(t.files), "docs .guide.md README");
  EXPECT_EQ(t.files.size(), 3U);
  EXPECT_EQ(t.files.find(readme, {}), t.files.index(1, 0, {}));
  // Five slots are free; adding five more nodes reuses them, with new keys.
  const model_index docs = t.files.index(0, 0, {});
  const item_key guide = t.files.key(t.files.index(0, 0, docs));
  for (int i = 0; i < 5; ++i) {
    ASSERT_TRUE(t.files.insert(docs, 0, {"new", i, 0}));
  }
  EXPECT_EQ(tree_of(t.files), "docs .new .new .new .new .new .guide.md README");
  EXPECT_EQ(t.files.find(guide, {}), t.files.index(5, 0, docs));
  EXPECT_NE(t.files.key(t.files.index(0, 0, docs)), guide);
}

TEST(TreeModel, KeysAndFind) {
  tree_fixture t;
  const model_index a = t.files.index(0, 0, t.lib);
  const item_key k = t.files.key(a);
  EXPECT_EQ(t.files.find(k, {}), a);
  EXPECT_EQ(t.files.find(k, t.src), a);
  EXPECT_FALSE(t.files.find(k, t.docs).valid());
  t.files.set_key_of([](const file &f) noexcept { return f.id; });
  EXPECT_EQ(t.files.key(t.docs), item_key{20});
  EXPECT_EQ(t.files.find(item_key{14}, {}), t.files.index(1, 0, t.lib));
}

TEST(TreeModel, ChangesAreAnnouncedUnderTheRightParent) {
  tree_fixture t;
  struct log final : model_listener {
    explicit log(const item_model &model RELOCO_LIFETIMEBOUND) noexcept : m(model) {}
    microview_test::text_log text;
    const item_model &m;
    void rows_inserted(const model_index &p, std::size_t first, std::size_t last) const noexcept override {
      text += "inserted " + (p.valid() ? text_of(m, p) : std::string("-")) + " " + std::to_string(first) + ".." +
              std::to_string(last) + ";";
    }
    void rows_removed(const model_index &p, std::size_t first, std::size_t /*last*/) const noexcept override {
      text += "removed " + (p.valid() ? text_of(m, p) : std::string("-")) + " " + std::to_string(first) + ";";
    }
    void data_changed(const model_index &first, const model_index &last) const noexcept override {
      text += "changed " + text_of(m, first) + " " + std::to_string(last.column()) + ";";
    }
  } l(t.files);
  t.files.listen(l);
  ASSERT_TRUE(t.files.insert(t.lib, 1, {"c.cpp", 1, 0}));
  t.files.remove(t.files.index(0, 0, t.lib));
  ASSERT_TRUE(t.files.update(t.lib, [](file &f) noexcept { f.name = "library"; }));
  t.files.remove(t.docs);
  EXPECT_EQ(l.text, "inserted lib 1..1;removed lib 0;changed library 1;removed - 1;");
  t.files.unlisten(l);
}

TEST(TreeRows, OnlyOpenNodesShowTheirRows) {
  tree_fixture t;
  tree_rows_proxy rows;
  rows.set_source(t.files);
  EXPECT_EQ(rows_of(rows), "src docs README");
  EXPECT_TRUE(rows.can_open(0));
  EXPECT_FALSE(rows.can_open(2));
  ASSERT_TRUE(rows.open(0));
  EXPECT_EQ(rows_of(rows), "src .main.cpp .lib docs README");
  EXPECT_TRUE(rows.is_open(0));
  EXPECT_EQ(rows.parent_row(2), 0U);
  EXPECT_EQ(rows.parent_row(0), tree_rows_proxy::none);
  ASSERT_TRUE(rows.open(2));
  EXPECT_EQ(rows_of(rows), "src .main.cpp .lib ..a.cpp ..b.cpp docs README");
  EXPECT_EQ(rows.parent_row(4), 2U);
  EXPECT_EQ(rows.parent_row(5), tree_rows_proxy::none);
  // Closing src hides lib's rows too, but lib stays open for when src opens again.
  rows.close(0);
  EXPECT_EQ(rows_of(rows), "src docs README");
  ASSERT_TRUE(rows.toggle(0));
  EXPECT_EQ(rows_of(rows), "src .main.cpp .lib ..a.cpp ..b.cpp docs README");
  // Columns and values come from the source.
  EXPECT_EQ(rows.column_count({}), 2U);
  EXPECT_EQ(rows.map_to_source(rows.index(3, 1, {})), t.files.index(0, 1, t.lib));
  EXPECT_EQ(rows.map_from_source(t.files.index(1, 0, t.lib)), rows.index(4, 0, {}));
  EXPECT_FALSE(rows.map_from_source(t.files.index(0, 0, t.docs)).valid()); // docs is closed
  rows.close_all();
  EXPECT_EQ(rows_of(rows), "src docs README");
  ASSERT_TRUE(rows.open_all());
  EXPECT_EQ(rows_of(rows), "src .main.cpp .lib ..a.cpp ..b.cpp docs .guide.md README");
}

TEST(TreeRows, OpenNodesStayOpenWhileTheTreeChanges) {
  tree_fixture t;
  tree_rows_proxy rows;
  rows.set_source(t.files);
  ASSERT_TRUE(rows.open(0));
  ASSERT_TRUE(rows.open(2)); // lib
  ASSERT_TRUE(t.files.insert({}, 0, {"build", 0, 0}));
  ASSERT_TRUE(t.files.insert(t.files.index(1, 0, {}), 0, {"CMakeLists.txt", 0, 0}));
  EXPECT_EQ(rows_of(rows), "build src .CMakeLists.txt .main.cpp .lib ..a.cpp ..b.cpp docs README");
  t.files.remove(t.files.index(1, 0, t.files.index(1, 0, {}))); // main.cpp
  EXPECT_EQ(rows_of(rows), "build src .CMakeLists.txt .lib ..a.cpp ..b.cpp docs README");
}

TEST(TreeRows, OpeningANodeLoadsItsRows) {
  lazy source;
  tree_rows_proxy rows;
  rows.set_source(source);
  EXPECT_EQ(rows_of(rows), "remote");
  EXPECT_TRUE(rows.can_open(0));
  ASSERT_TRUE(rows.open(0));
  EXPECT_EQ(source.fetches.get(), 1);
  EXPECT_EQ(rows_of(rows), "remote .x .y");
  rows.close(0);
  ASSERT_TRUE(rows.open(0));
  EXPECT_EQ(source.fetches.get(), 1);
}

TEST(TreeRows, LifetimesInEitherOrder) {
  {
    tree_rows_proxy rows;
    {
      tree_fixture t;
      rows.set_source(t.files);
      ASSERT_TRUE(rows.open_all());
    }
    EXPECT_EQ(rows.row_count({}), 0U);
    EXPECT_FALSE(rows.source());
  }
  {
    tree_fixture t;
    {
      tree_rows_proxy rows;
      rows.set_source(t.files);
    }
    EXPECT_TRUE(t.files.append({}, {"after", 0, 0}));
  }
}

TEST(TreeModelViews, ATreeViewShowsAModelAndKeepsItsRowOnItsNode) {
  tree_fixture t;
  memory_backend screen{{30, 10}};
  application app{screen};
  window w{{0, 0, 30, 10}, "Files"};
  tree_view tree{{1, 1, 26, 7}, {}};
  tree.set_model(t.files);
  w.insert(tree);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(tree.count(), 3U);
  EXPECT_TRUE(shows(screen, 1, "► src"));
  EXPECT_TRUE(shows(screen, 3, "README"));
  script(app, screen, "key right"); // opens src
  EXPECT_TRUE(shows(screen, 1, "▼ src"));
  EXPECT_TRUE(shows(screen, 2, "    main.cpp"));
  EXPECT_EQ(tree.current_index(), t.src);
  script(app, screen, "key down\nkey down\nkey +"); // opens lib
  EXPECT_EQ(tree.current_index(), t.lib);
  EXPECT_TRUE(shows(screen, 4, "a.cpp"));
  // The model changes above: the row follows lib, which stays open. (Indexes are transient: compare keys.)
  ASSERT_TRUE(t.files.insert({}, 0, {"build", 0, 0}));
  EXPECT_TRUE(app.pump());
  EXPECT_EQ(t.files.key(tree.current_index()), t.files.key(t.lib));
  EXPECT_EQ(tree.current(), 3U);
  EXPECT_TRUE(tree.outline().is_open(3));
  script(app, screen, "key down"); // a.cpp
  // Closing src (a click on its marker, on the second row) hides a.cpp: the row goes to src.
  script(app, screen, "click 2 2");
  EXPECT_EQ(t.files.key(tree.current_index()), t.files.key(t.src));
  EXPECT_EQ(tree.count(), 4U);
  script(app, screen, "key left"); // a top-level row: nowhere to go
  EXPECT_EQ(tree.current(), 1U);
  app.stop();
}

TEST(TreeModelViews, ATreeViewLoadsANodesRowsWhenItOpens) {
  lazy source;
  memory_backend screen{{30, 8}};
  application app{screen};
  window w{{0, 0, 30, 8}, "Remote"};
  tree_view tree{{1, 1, 26, 5}, {}};
  tree.set_model(source);
  w.insert(tree);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(shows(screen, 1, "► remote"));
  script(app, screen, "key right");
  EXPECT_EQ(source.fetches.get(), 1);
  EXPECT_TRUE(shows(screen, 3, "y"));
  app.stop();
}

TEST(TreeModelViews, ATreeTableShowsAModelsColumnsAndOutline) {
  tree_fixture t;
  std::array<table_column, 2> columns{{{"", 16}, {"", 6, text_align::right}}}; // titles from the model
  memory_backend screen{{40, 12}};
  application app{screen};
  window w{{0, 0, 40, 10}, "Files"};
  tree_table table{{1, 1, 30, 7}, reloco::span<table_column>(columns.data(), columns.size()), {}};
  table.set_model(t.files);
  w.insert(table);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(shows(screen, 1, "Name"));
  EXPECT_TRUE(shows(screen, 1, "Size"));
  EXPECT_EQ(table.row_count(), 3U);
  EXPECT_TRUE(shows(screen, 2, "▸ src"));
  EXPECT_TRUE(shows(screen, 4, "  README"));
  script(app, screen, "key right\nkey down");
  EXPECT_EQ(table.row_count(), 5U);
  EXPECT_TRUE(shows(screen, 3, "    main.cpp"));
  EXPECT_TRUE(shows(screen, 3, "120"));
  script(app, screen, "key left"); // to the parent
  EXPECT_EQ(table.current_index(), t.src);
  script(app, screen, "key -");
  EXPECT_EQ(table.row_count(), 3U);
  table.outline().close_all();
  ASSERT_TRUE(table.outline().open_all());
  EXPECT_EQ(table.row_count(), 8U);
  EXPECT_EQ(table.current_index(), t.src);
  table.clear_model();
  EXPECT_EQ(table.row_count(), 0U);
  app.stop();
}

TEST(TreeModelViews, LifetimesInEitherOrder) {
  {
    memory_backend screen{{30, 8}};
    application app{screen};
    tree_view tree{{0, 0, 20, 5}, {}};
    app.desktop().insert(tree);
    ASSERT_TRUE(app.start());
    {
      tree_fixture t;
      tree.set_model(t.files);
      ASSERT_TRUE(tree.outline().open_all());
      EXPECT_TRUE(app.pump());
    }
    EXPECT_EQ(tree.count(), 0U);
    EXPECT_TRUE(app.pump());
    app.stop();
  }
  {
    tree_fixture t;
    {
      std::array<table_column, 1> columns{{{"Name", 10}}};
      tree_table table{{0, 0, 20, 5}, reloco::span<table_column>(columns.data(), columns.size()), {}};
      table.set_model(t.files);
    }
    EXPECT_TRUE(t.files.append({}, {"after", 0, 0}));
  }
}

namespace {

std::string cell_text(const item_model &m, const model_index &i) {
  std::string out;
  reloco::sink sink = reloco::sink::to<&append_std>(out);
  EXPECT_TRUE(m.write_text(i, sink, item_role::display));
  return out;
}

// The whole tree, depth first: name=value:type for each row, children in brackets.
std::string json_rows(const item_model &m, const model_index &parent = {}) {
  std::string out;
  for (std::size_t r = 0; r < m.row_count(parent); ++r) {
    const model_index at = m.index(r, 0, parent);
    out += (out.empty() ? "" : " ") + cell_text(m, at) + "=" + cell_text(m, m.index(r, 1, parent)) + ":" +
           cell_text(m, m.index(r, 2, parent));
    if (m.has_children(at)) {
      out += " (" + json_rows(m, at) + ")";
    }
  }
  return out;
}

reloco::json parsed(const char *text) {
  result<reloco::json> doc = reloco::json::parse(text);
  EXPECT_TRUE(doc.has_value());
  return doc ? std::move(*doc) : reloco::json{};
}

} // namespace

TEST(JsonTree, ShowsADocumentAsNamesValuesAndTypes) {
  const reloco::json doc = parsed(R"({"name":"eth0","mtu":1500,"up":true,"gw":null,
                                      "addrs":["10.0.0.1","10.0.0.2"],"opts":{"vlan":-7,"tags":[]}})");
  const reloco::json number = parsed("42"); // before the model, which shows it at the end
  json_tree_model model;
  ASSERT_TRUE(model.set_document(doc));
  EXPECT_EQ(json_rows(model), "name=eth0:string mtu=1500:number up=true:boolean gw=null:null "
                              "addrs=[…]:array (0=10.0.0.1:string 1=10.0.0.2:string) "
                              "opts={…}:object (vlan=-7:number tags=[…]:array)");
  EXPECT_EQ(model.column_count({}), 3U);
  const result<item_value> h = model.header_data(1, orientation::horizontal, item_role::display);
  ASSERT_TRUE(h.has_value());
  ASSERT_TRUE(h->text());
  EXPECT_EQ(*h->text(), "Value");
  const model_index addrs = model.index(4, 0, {});
  const model_index second = model.index(1, 0, addrs);
  EXPECT_EQ(model.parent(second), addrs);
  EXPECT_FALSE(model.parent(addrs).valid());
  EXPECT_EQ(model.value(second)->get<string_view>().value_or(""), "10.0.0.2");
  EXPECT_FALSE(model.has_children(model.index(1, 0, model.index(5, 0, {})))); // an empty array
  EXPECT_FALSE(model.flags(second).contains(item_flag::editable));
  // Not a container: no rows.
  ASSERT_TRUE(model.set_document(number));
  EXPECT_EQ(model.row_count({}), 0U);
}

TEST(JsonTree, KeysFollowPathsSoAnotherCopyKeepsThem) {
  const reloco::json first = parsed(R"({"a":{"b":[1,2]},"c":3})");
  const reloco::json second = parsed(R"({"z":0,"a":{"b":[1,2,3]},"c":3})"); // a member before them now
  json_tree_model model;
  ASSERT_TRUE(model.set_document(first));
  const model_index b = model.index(0, 0, model.index(0, 0, {}));
  const item_key kb = model.key(b);
  const item_key two = model.key(model.index(1, 0, b));
  EXPECT_NE(kb, two);
  EXPECT_EQ(model.find(two, {}), model.index(1, 0, b));
  EXPECT_EQ(model.find(two, b), model.index(1, 0, b));
  EXPECT_FALSE(model.find(kb, model.index(1, 0, {})).valid()); // not under c
  ASSERT_TRUE(model.set_document(second));
  const model_index b2 = model.find(kb, {});
  ASSERT_TRUE(b2.valid());
  EXPECT_EQ(cell_text(model, b2), "b");
  EXPECT_EQ(model.row_count(b2), 3U);
  EXPECT_EQ(cell_text(model, model.find(two, {})), "1"); // the element's index
}

TEST(JsonTree, ATreeViewKeepsNodesOpenAcrossReloads) {
  const reloco::json first = parsed(R"({"net":{"eth0":{"mtu":1500}},"log":"on"})");
  const reloco::json second = parsed(R"({"net":{"eth0":{"mtu":9000},"eth1":{}},"log":"off"})");
  json_tree_model model;
  ASSERT_TRUE(model.set_document(first));
  tree_rows_proxy rows;
  rows.set_source(model);
  ASSERT_TRUE(rows.open(0));
  ASSERT_TRUE(rows.open(1)); // eth0
  EXPECT_EQ(rows_of(rows), "net .eth0 ..mtu log");
  ASSERT_TRUE(model.set_document(second));
  EXPECT_EQ(rows_of(rows), "net .eth0 ..mtu .eth1 log");
  EXPECT_EQ(cell_text(rows, rows.index(2, 1, {})), "9000");
}
