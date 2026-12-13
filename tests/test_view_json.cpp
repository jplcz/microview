// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Views made from JSON documents.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/layout.hpp>
#include <microview/model/string_list_model.hpp>
#include <microview/testing.hpp>
#include <microview/view_json.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dialog.hpp>
#include <microview/views/list.hpp>
#include <microview/views/table.hpp>
#include <microview/views/tree.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <array>
#include <memory>
#include <string>
#include <vector>

using namespace microview;

namespace {

std::string screen_row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(buf.data(), n);
}

bool shows(const memory_backend &m, int y, const std::string &text) {
  return screen_row(m, y).find(text) != std::string::npos;
}

std::string where(const view_load_error &e) {
  const string_view w = e.where.view();
  return std::string(w.data(), w.size());
}

std::string what(const view_load_error &e) {
  const string_view m = e.message.view();
  return std::string(m.data(), m.size());
}

// Loads @p text, expecting a mistake: "where: what".
std::string mistake(view_set &views, const char *text, const view_load_options &options = {}) {
  view_load_error error;
  const result<std::reference_wrapper<view>> r = views.load(string_view(text), error, options);
  return r ? std::string("loaded") : where(error) + ": " + what(error);
}

constexpr const char *find_dialog = R"({
  "type": "dialog", "title": "Find", "bounds": [2, 1, 40, 9], "children": [
    { "type": "label", "text": "~T~ext:", "bounds": [2, 1, 6, 1], "link": "text" },
    { "type": "input", "id": "text", "bounds": [9, 1, 20, 1], "capacity": 40, "text": "pear",
      "validator": { "filter": "abcdefghijklmnopqrstuvwxyz" } },
    { "type": "check", "id": "case", "text": "~M~atch case", "bounds": [2, 3, 20, 1], "checked": true },
    { "type": "radio", "id": "where", "items": ["~A~ll", "~S~elected"], "value": 1, "bounds": [2, 4, 20, 2] },
    { "type": "button", "id": "ok", "text": "~O~K", "command": "ok", "bounds": [24, 5, 10, 2] }
  ] })";

} // namespace

TEST(ViewJson, MakesADialogItsControlsAndTheirText) {
  view_set views;
  view_load_error error;
  std::unique_ptr<std::string> text = std::make_unique<std::string>(find_dialog);
  const result<std::reference_wrapper<view>> root = views.load(string_view(text->data(), text->size()), error);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  text.reset(); // the views copied what they show
  EXPECT_EQ(views.size(), 6U);
  const reloco::value_ptr<input_line> in = views.find<input_line>("text");
  ASSERT_TRUE(in);
  EXPECT_EQ(in->text(), "pear");
  EXPECT_FALSE(views.find<button>("text")); // not a button
  EXPECT_TRUE(views.find<view>("text"));
  EXPECT_FALSE(views.find<view>("nothing"));
  EXPECT_TRUE(views.find<check_box>("case")->checked());
  EXPECT_EQ(views.find<radio_buttons>("where")->value(), 1U);
  EXPECT_EQ(views.find<button>("ok")->command(), commands::ok);

  memory_backend screen{{50, 12}};
  application app{screen};
  app.desktop().insert(root->get());
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(app.pump());
  EXPECT_TRUE(shows(screen, 1, "Find"));
  EXPECT_TRUE(shows(screen, 2, "Text:"));
  EXPECT_TRUE(shows(screen, 2, "pear"));
  EXPECT_TRUE(shows(screen, 4, "Match case"));
  EXPECT_TRUE(shows(screen, 6, "Selected"));
  // The label's hot key focuses the input it links to; the filter keeps digits out.
  ASSERT_TRUE(run_input_script(app, screen, "key alt+m\nkey alt+t\nkey end\ntype s1"));
  EXPECT_EQ(in->text(), "pears");
  app.stop();
}

TEST(ViewJson, LaysOutBoxesAndJoinsATableToItsScrollBar) {
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(R"({
    "type": "window", "title": "Files", "bounds": [0, 0, 40, 12], "children": [
      { "type": "box", "id": "body", "direction": "row", "bounds": [1, 1, 38, 10], "children": [
        { "type": "table", "id": "files", "weight": 1, "scroll_bar": "bar", "columns": [
          { "title": "Name", "width": 20 },
          { "title": "Size", "width": 8, "align": "right", "sortable": false },
          { "title": "Done", "width": 6, "painter": "progress", "maximum": 10 } ] },
        { "type": "scroll_bar", "id": "bar", "size": 1 } ] } ] })",
                                                               error);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  const reloco::value_ptr<table_view> files = views.find<table_view>("files");
  const reloco::value_ptr<scroll_bar> bar = views.find<scroll_bar>("bar");
  ASSERT_TRUE(files);
  ASSERT_TRUE(bar);
  EXPECT_EQ(files->bounds().width, 37); // the box gave it what the bar left
  EXPECT_EQ(bar->bounds().x, 37);
  const reloco::span<const table_column> cols = files->columns();
  ASSERT_EQ(cols.size(), 3U);
  EXPECT_EQ(cols[1].align, text_align::right);
  EXPECT_FALSE(cols[1].sortable);
  EXPECT_TRUE(cols[2].painter);
  string_list_model names;
  for (int i = 0; i < 30; ++i) {
    ASSERT_TRUE(names.append("file"));
  }
  files->set_model(names);
  EXPECT_GT(bar->maximum(), 0); // joined: it scrolls the table
}

TEST(ViewJson, FlattensNestedTreeNodes) {
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(R"({
    "type": "tree", "id": "t", "bounds": [0, 0, 20, 8], "nodes": [
      { "text": "src", "open": true, "nodes": [
        { "text": "main.cpp" },
        { "text": "lib", "nodes": [ { "text": "a.cpp" } ] } ] },
      { "text": "README" } ] })",
                                                               error);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  const reloco::value_ptr<tree_view> t = views.find<tree_view>("t");
  ASSERT_TRUE(t);
  EXPECT_EQ(t->count(), 4U); // src, main.cpp, lib (closed), README
}

TEST(ViewJson, SplitsTwoPanes) {
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(R"({
    "type": "splitter", "bounds": [0, 0, 30, 10], "position": 12, "minimums": [5, 5], "children": [
      { "type": "list", "id": "left", "items": ["a", "b"] },
      { "type": "text", "id": "right", "text": "preview" } ] })",
                                                               error);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  EXPECT_EQ(static_cast<splitter &>(root->get()).position(), 12);
  EXPECT_EQ(views.find<list_box>("left")->bounds().width, 12);
}

TEST(ViewJson, TellsWhereADocumentIsWrongAndMakesNothing) {
  view_set views;
  view_load_error error;
  ASSERT_TRUE(views.load(string_view(R"({"type": "text", "id": "kept", "text": "x"})"), error));
  EXPECT_EQ(mistake(views, R"({"type": "window", "children": [{"type": "box", "children": [{"type": "buton"}]}]})"),
            "/children/0/children/0/type: unknown type: buton");
  EXPECT_EQ(mistake(views, R"({"type": "label", "txet": "a"})"), "/txet: unknown property");
  EXPECT_EQ(mistake(views, R"({"type": "check", "checked": 1})"), "/checked: expected true or false");
  EXPECT_EQ(mistake(views, R"({"type": "box", "direction": "diagonal"})"), "/direction: expected one of: row, column");
  EXPECT_EQ(mistake(views, R"({"type": "button", "text": "x"})"), "/command: missing");
  EXPECT_EQ(mistake(views, R"({"type": "button", "text": "x", "command": "launch"})"),
            "/command: unknown command: launch");
  EXPECT_EQ(
      mistake(views, R"({"type": "group", "children": [{"type": "text", "id": "a"}, {"type": "text", "id": "a"}]})"),
      "/children/1/id: used twice: a");
  EXPECT_EQ(mistake(views, R"({"type": "text", "id": "kept"})"), "/id: used twice: kept");
  EXPECT_EQ(mistake(views, R"({"type": "label", "link": "nowhere"})"), "/link: no view has this id: nowhere");
  EXPECT_EQ(
      mistake(views,
              R"({"type": "group", "children": [{"type": "list", "scroll_bar": "s"}, {"type": "text", "id": "s"}]})"),
      "/children/0/scroll_bar: not the kind of view wanted: s");
  EXPECT_EQ(mistake(views, R"({"type": "splitter", "children": [{"type": "text"}]})"),
            "/children: a splitter takes two views");
  EXPECT_EQ(mistake(views, R"({"type": "text", "children": []})"), "/children: this type takes no views: text");
  EXPECT_EQ(mistake(views, R"({"type": "radio", "items": ["a", 2]})"), "/items/1: expected a string");
  EXPECT_EQ(mistake(views, R"({"type": "text", "bounds": [0, 0, 5]})"), "/bounds: expected this many integers: 4");
  EXPECT_EQ(mistake(views, R"({"type": "text", "anchors": ["left", "middle"]})"),
            "/anchors/1: expected left, top, right or bottom");
  EXPECT_EQ(mistake(views, R"({"type": "table", "columns": [{"title": "a"}, {"title": "b", "painter": "sparkle"}]})"),
            "/columns/1/painter: unknown painter");
  EXPECT_EQ(mistake(views, R"({"type": "tree", "nodes": [{"text": "a", "nodes": [{"txt": "b"}]}]})"),
            "/nodes/0/nodes/0/txt: unknown property");
  EXPECT_EQ(mistake(views, R"({"type": "input", "capacity": 3, "text": "longer"})"), "/text: longer than the capacity");
  EXPECT_EQ(mistake(views, R"({"type": "input", "validator": {"range": [9, 1]}})"),
            "/validator/range: the least is more than the most");
  EXPECT_EQ(mistake(views, R"({"type": "group", "children": [3]})"), "/children/0: expected an object");
  EXPECT_EQ(mistake(views, R"({"type": "group", "children": [}")"), ": not JSON");
  view_load_options shallow;
  shallow.max_depth = 2;
  EXPECT_EQ(
      mistake(views, R"({"type": "group", "children": [{"type": "group", "children": [{"type": "text"}]}]})", shallow),
      "/children/0/children/0: nested too deep");
  EXPECT_EQ(views.size(), 1U); // only what loaded before
  EXPECT_TRUE(views.find<static_text>("kept"));
  EXPECT_FALSE(views.find<view>("a")); // ids of a load that failed are free again
  EXPECT_EQ(
      mistake(views, R"({"type": "group", "children": [{"type": "text", "id": "a"}, {"type": "text", "id": "b"}]})"),
      "loaded");
  EXPECT_TRUE(views.find<static_text>("b"));
}

namespace {

// A type of the caller's: a status line whose text is its `greeting` property.
struct greeter final : status_line {
  using status_line::status_line;
  MICROVIEW_OBJECT(greeter, status_line);
};

MICROVIEW_IMPL(greeter)

result<std::reference_wrapper<view>> make_greeter(view_builder &b) noexcept {
  const result<string_view> text = b.text("greeting", "hello");
  if (!text) {
    return reloco::unexpected(text.error());
  }
  const result<std::reference_wrapper<greeter>> g = b.make<greeter>(b.bounds(), *text);
  if (!g) {
    return reloco::unexpected(g.error());
  }
  return std::ref(static_cast<view &>(g->get()));
}

} // namespace

TEST(ViewJson, TakesTheCallersTypesCommandsAndPainters) {
  const std::array<view_type, 1> types{{{"greeter", make_greeter, nullptr}}};
  const std::array<command_name, 1> commands{{{"launch", commands::user_commands + 7}}};
  check_painter checks;
  const std::array<painter_name, 1> painters{{{"tick", &checks}}};
  view_load_options options;
  options.types = types;
  options.commands = commands;
  options.painters = painters;
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(string_view(R"({
    "type": "group", "bounds": [0, 0, 30, 5], "children": [
      { "type": "greeter", "id": "g", "greeting": "hi there", "bounds": [0, 0, 20, 1] },
      { "type": "button", "id": "go", "text": "Go", "command": "launch" },
      { "type": "button", "id": "n", "text": "N", "command": 1234 },
      { "type": "table", "id": "t", "columns": [{ "title": "On", "painter": "tick" }] } ] })"),
                                                               error, options);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  ASSERT_TRUE(views.find<greeter>("g"));
  EXPECT_EQ(views.find<button>("go")->command(), commands::user_commands + 7);
  EXPECT_EQ(views.find<button>("n")->command(), 1234U);
  const reloco::span<const table_column> cols = views.find<table_view>("t")->columns();
  EXPECT_EQ(cols.front().painter.get(), &checks);
  EXPECT_EQ(mistake(views, R"({"type": "greeter", "greeting": 5})", options), "/greeting: expected a string");
  views.clear();
  EXPECT_EQ(views.size(), 0U);
}

namespace {

// A control that describes itself and registers itself, at start-up, in the application's registry.
class gauge final : public view {
public:
  MICROVIEW_OBJECT(gauge, view);
  static constexpr string_view json_name = "gauge";
  gauge(rect bounds, int level) noexcept : view(bounds), level_(level) {}
  static result<std::reference_wrapper<view>> from_json(view_builder &b) noexcept {
    const result<int> level = b.number("level", 0, 0, 100);
    if (!level) {
      return reloco::unexpected(level.error());
    }
    const result<std::reference_wrapper<gauge>> g = b.make<gauge>(b.bounds(), *level);
    if (!g) {
      return reloco::unexpected(g.error());
    }
    return std::ref(static_cast<view &>(g->get()));
  }
  static result<void> to_json(view_writer &w, view &v) noexcept {
    return w.integer("level", static_cast<gauge &>(v).level());
  }
  [[nodiscard]] int level() const noexcept { return level_; }
  void set_level(int l) noexcept { level_ = l; }
  void draw(canvas & /*c*/) noexcept override {}

private:
  int level_;
};

MICROVIEW_IMPL(gauge)

const view_type_registration gauge_type{view_type::of<gauge>()};

// A container of its own: its children go in in the order opposite to the document's.
class stack final : public group {
public:
  MICROVIEW_OBJECT(stack, group);
  static constexpr string_view json_name = "stack";
  using group::group;
  static result<std::reference_wrapper<view>> from_json(view_builder &b) noexcept {
    const result<std::reference_wrapper<stack>> s = b.make<stack>(b.bounds());
    if (!s) {
      return reloco::unexpected(s.error());
    }
    return std::ref(static_cast<view &>(s->get()));
  }
  static result<void> adopt_json(view_builder & /*b*/, view &parent,
                                 reloco::span<const reloco::value_ptr<view>> children) noexcept {
    for (std::size_t i = children.size(); i-- > 0;) {
      static_cast<stack &>(parent).insert(*children[i]);
    }
    return {};
  }
};

MICROVIEW_IMPL(stack)

} // namespace

TEST(ViewJson, ControlsRegisterThemselves) {
  view_set views;
  view_load_error error;
  ASSERT_TRUE(views.load(string_view(R"({"type": "gauge", "id": "g", "level": 40})"), error))
      << where(error) << ": " << what(error);
  EXPECT_EQ(views.find<gauge>("g")->level(), 40);
  EXPECT_EQ(mistake(views, R"({"type": "gauge", "level": 400})"), "/level: out of range");
  {
    const view_type_registration stacks{view_type::of<stack>()};
    EXPECT_TRUE(view_types().find("stack"));
    ASSERT_TRUE(views.load(string_view(R"({"type": "stack", "id": "s", "children": [
      {"type": "gauge", "id": "a"}, {"type": "gauge", "id": "b"}]})"),
                           error))
        << where(error) << ": " << what(error);
    EXPECT_TRUE(views.find<gauge>("a")->owner().get() == views.find<view>("s").get());
  }
  EXPECT_FALSE(view_types().find("stack")); // unregistered with the scope
  EXPECT_EQ(mistake(views, R"({"type": "stack"})"), "/type: unknown type: stack");
  EXPECT_TRUE(view_types().find("gauge"));
}

TEST(ViewJson, ARegistrationHidesEarlierOnesAndARegistryCanBeTheLoadsOwn) {
  view_set views;
  {
    // A button of the application's own, in place of microview's while it is registered.
    const view_type mine{"button", gauge::from_json, nullptr};
    const view_type_registration button_type{mine};
    view_load_error error;
    ASSERT_TRUE(views.load(string_view(R"({"type": "button", "id": "b", "level": 7})"), error))
        << where(error) << ": " << what(error);
    EXPECT_EQ(views.find<gauge>("b")->level(), 7);
  }
  view_type_registry own;
  const view_type_registration stacks{view_type::of<stack>(), own};
  view_load_options options;
  options.registry = &own;
  EXPECT_EQ(mistake(views, R"({"type": "stack", "children": []})", options), "loaded");
  EXPECT_EQ(mistake(views, R"({"type": "gauge"})", options), "/type: unknown type: gauge"); // not in this one
  EXPECT_EQ(mistake(views, R"({"type": "stack"})"), "/type: unknown type: stack");          // nor this in the default
}

namespace {

// Saves @p root of @p views and loads the document into @p again: the document's text, or the mistake.
std::string round_trip(view_set &views, view &root, view_set &again, const view_load_options &options = {}) {
  view_load_error error;
  const result<reloco::json> doc = views.save(root, error, options);
  if (!doc) {
    return "save " + where(error) + ": " + what(error);
  }
  const result<reloco::string> text = doc->dump();
  if (!text) {
    return "dump";
  }
  const std::string out(text->data(), text->size());
  if (!again.load(*doc, error, options)) {
    return "load " + where(error) + ": " + what(error) + " in " + out;
  }
  return out;
}

bool has(const std::string &doc, const char *part) { return doc.find(part) != std::string::npos; }

class custom_check final : public validator {
public:
  [[nodiscard]] bool accepts(string_view /*candidate*/) const noexcept override { return true; }
};

} // namespace

TEST(ViewJson, SavesViewsAsTheyAreAndLoadsThemBack) {
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(string_view(find_dialog), error);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  ASSERT_TRUE(views.find<input_line>("text")->set_text("plum"));
  views.find<check_box>("case")->set_checked(false);
  views.find<radio_buttons>("where")->set_value(0);
  view_set again;
  const std::string doc = round_trip(views, root->get(), again);
  EXPECT_TRUE(has(doc, R"("command":"ok")")) << doc;
  EXPECT_TRUE(has(doc, R"("link":"text")")) << doc;
  EXPECT_TRUE(has(doc, R"("validator":{"filter":"abcdefghijklmnopqrstuvwxyz"})")) << doc;
  EXPECT_FALSE(has(doc, R"("checked")")) << doc; // unchecked now: the default
  ASSERT_EQ(again.size(), views.size()) << doc;
  EXPECT_EQ(again.find<input_line>("text")->text(), "plum");
  EXPECT_EQ(again.find<input_line>("text")->capacity(), 40U);
  EXPECT_FALSE(again.find<check_box>("case")->checked());
  EXPECT_EQ(again.find<radio_buttons>("where")->value(), 0U);
  EXPECT_EQ(again.find<view>("ok")->bounds().x, 24);
  // The label has no id; it is the dialog's first child, and still names the line it was linked to.
  reloco::value_ptr<view> first{};
  again.find<view>("ok")->owner()->for_each([&first](view &v) noexcept {
    if (!first) {
      first = &v;
    }
  });
  ASSERT_TRUE(first);
  EXPECT_EQ(first->names().get(), again.find<view>("text").get());
}

TEST(ViewJson, SavesLayoutsColumnsNodesAndTheCallersControls) {
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(string_view(R"({
    "type": "window", "title": "All", "bounds": [0, 0, 60, 20], "children": [
      { "type": "box", "direction": "row", "gap": 1, "bounds": [1, 1, 58, 8], "children": [
        { "type": "table", "id": "t", "weight": 1, "scroll_bar": "bar", "columns": [
          { "title": "Name", "width": 12, "align": "center", "sortable": false },
          { "title": "Done", "painter": "progress", "maximum": 10 } ] },
        { "type": "scroll_bar", "id": "bar", "size": 1 } ] },
      { "type": "tree", "id": "files", "bounds": [1, 10, 20, 8], "nodes": [
        { "text": "src", "nodes": [ { "text": "a.cpp" }, { "text": "lib", "open": true, "nodes": [ { "text": "b.cpp" } ] } ] },
        { "text": "README" } ] },
      { "type": "gauge", "id": "g", "level": 3, "bounds": [30, 10, 10, 1], "anchors": ["right", "bottom"] },
      { "type": "splitter", "bounds": [40, 10, 18, 8], "position": 6, "minimums": [2, 3], "children": [
        { "type": "status", "text": "left" }, { "type": "text", "text": "right", "visible": false } ] } ] })"),
                                                               error);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  views.find<gauge>("g")->set_level(9);
  view_set again;
  const std::string doc = round_trip(views, root->get(), again);
  EXPECT_TRUE(has(doc, R"("painter":"progress","maximum":10)")) << doc;
  EXPECT_TRUE(has(doc, R"("level":9)")) << doc;
  EXPECT_TRUE(has(doc, R"("anchors":["right","bottom"])")) << doc;
  ASSERT_EQ(again.size(), views.size()) << doc;
  const reloco::span<const table_column> cols = again.find<table_view>("t")->columns();
  ASSERT_EQ(cols.size(), 2U);
  EXPECT_EQ(cols.front().align, text_align::center);
  EXPECT_FALSE(cols.front().sortable);
  EXPECT_EQ(cols.back().painter->type(), reloco::type_id::of<progress_painter>());
  EXPECT_EQ(again.find<table_view>("t")->attached_scroll_bar().get(), again.find<scroll_bar>("bar").get());
  const reloco::span<const tree_node> nodes = again.find<tree_view>("files")->nodes();
  ASSERT_EQ(nodes.size(), 5U);
  EXPECT_EQ(nodes[3].text, "b.cpp");
  EXPECT_EQ(nodes[3].depth, 2);
  EXPECT_TRUE(nodes[2].open);
  EXPECT_EQ(again.find<gauge>("g")->level(), 9);
}

TEST(ViewJson, SavesViewsCodePutInAndTellsWhatItCannotSave) {
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root =
      views.load(string_view(R"({"type": "group", "bounds": [0, 0, 30, 10], "children": [
        {"type": "label", "id": "l", "text": "Name"},
        {"type": "input", "id": "in"},
        {"type": "table", "id": "t", "columns": [{"title": "A"}]}]})"),
                 error);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  auto &g = static_cast<group &>(root->get());
  button extra{{1, 8, 8, 1}, "More", commands::help};
  g.insert(extra);
  view_set again;
  const std::string doc = round_trip(views, g, again);
  EXPECT_TRUE(has(doc, R"("type":"button","bounds":[1,8,8,1])")) << doc; // made by code: no id
  EXPECT_TRUE(has(doc, R"("command":"help")")) << doc;
  g.remove(extra);

  struct plain final : view {
    using view::view;
    void draw(canvas & /*c*/) noexcept override {}
  } p{{0, 0, 1, 1}};
  g.insert(p);
  view_set none;
  EXPECT_EQ(round_trip(views, g, none),
            "save /children/3: a view of a class no view type makes (MICROVIEW_OBJECT, view_type_registration)");
  g.remove(p);

  views.find<label>("l")->set_link(extra); // a view without an id
  EXPECT_EQ(round_trip(views, g, none), "save /children/0/link: the view it links to has no id");
  views.find<label>("l")->set_link(*views.find<view>("in"));

  const custom_check mine;
  views.find<input_line>("in")->set_validator(mine);
  EXPECT_EQ(round_trip(views, g, none),
            "save /children/1/validator: a validator of the caller's: documents describe microview's only");
  views.find<input_line>("in")->clear_validator();

  styled_text_painter styled([](const item_model &, const model_index &, const style &s) noexcept { return s; });
  const reloco::span<table_column> cols = views.find<table_view>("t")->columns();
  cols.front().painter = &styled;
  EXPECT_EQ(round_trip(views, g, none),
            "save /children/2/columns/0/painter: a painter with no name: name it in view_load_options::painters");
  const std::array<painter_name, 1> painters{{{"styled", &styled}}};
  view_load_options named;
  named.painters = painters;
  view_set again2;
  EXPECT_TRUE(has(round_trip(views, g, again2, named), R"("painter":"styled")"));
  EXPECT_EQ(none.size(), 0U); // nothing loaded from the failures
}

TEST(ViewJson, RejectsAClassThatDeclaresNoTypeOfItsOwn) {
  struct undeclared final : status_line {
    using status_line::status_line;
  };
  const view_type type{"undeclared",
                       [](view_builder &b) noexcept -> result<std::reference_wrapper<view>> {
                         const result<std::reference_wrapper<undeclared>> u = b.make<undeclared>(b.bounds(), "x");
                         if (!u) {
                           return reloco::unexpected(u.error());
                         }
                         return std::ref(static_cast<view &>(u->get()));
                       },
                       nullptr};
  const std::array<view_type, 1> types{{type}};
  view_load_options options;
  options.types = types;
  view_set views;
  EXPECT_EQ(mistake(views, R"({"type": "undeclared"})", options),
            ": its class declares no type of its own (MICROVIEW_OBJECT)");
  EXPECT_EQ(views.size(), 0U);
}

TEST(ViewJson, GivesViewsThemesByNameOrByTheStylesTheyChange) {
  theme alarm = theme::classic();
  alarm.window_body = style{color::white(), color::red(), attr::bold};
  const std::array<theme_name, 1> themes{{{"alarm", &alarm}}};
  view_load_options options;
  options.themes = themes;
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(string_view(R"({
    "type": "group", "bounds": [0, 0, 60, 20], "children": [
      { "type": "window", "id": "dark", "title": "D", "bounds": [0, 0, 20, 5], "theme": "dark" },
      { "type": "window", "id": "mine", "title": "M", "bounds": [20, 0, 20, 5], "theme": "alarm" },
      { "type": "window", "id": "own", "title": "O", "bounds": [40, 0, 20, 5], "theme": {
          "base": "monochrome", "window_body": { "fg": "yellow", "attrs": ["underline"] } } } ] })"),
                                                               error, options);
  ASSERT_TRUE(root) << where(error) << ": " << what(error);
  // By value: with a shared microview, the library's builtin_themes is not the program's.
  EXPECT_TRUE(*views.find<window>("dark")->own_theme() == builtin_themes[1].colors);
  EXPECT_EQ(views.find<window>("mine")->own_theme().get(), &alarm);
  const reloco::value_ptr<const theme> own = views.find<window>("own")->own_theme();
  ASSERT_TRUE(own);
  EXPECT_EQ(own->window_body.fg, color::yellow());
  EXPECT_EQ(own->window_body.bg, theme::monochrome().window_body.bg); // left alone: the base's
  EXPECT_EQ(own->window_body.attrs, attr::underline);
  EXPECT_EQ(own->button, theme::monochrome().button);

  // Saved: names stay names; the other theme is the styles it changes from default_theme, and loads back the same.
  view_set again;
  const std::string doc = round_trip(views, root->get(), again, options);
  EXPECT_TRUE(has(doc, R"("theme":"dark")")) << doc;
  EXPECT_TRUE(has(doc, R"("theme":"alarm")")) << doc;
  ASSERT_EQ(again.size(), views.size()) << doc;
  const reloco::value_ptr<const theme> back = again.find<window>("own")->own_theme();
  ASSERT_TRUE(back);
  EXPECT_EQ(back->window_body, own->window_body);
  EXPECT_EQ(back->menu_selected, own->menu_selected);
}

TEST(ViewJson, TellsWhereAThemeIsWrong) {
  view_set views;
  EXPECT_EQ(mistake(views, R"({"type": "window", "theme": "neon"})"), "/theme: unknown theme: neon");
  EXPECT_EQ(mistake(views, R"({"type": "window", "theme": 3})"),
            "/theme: expected a theme's name or an object of styles");
  EXPECT_EQ(mistake(views, R"({"type": "window", "theme": {"base": "neon"}})"), "/theme/base: unknown theme: neon");
  EXPECT_EQ(mistake(views, R"({"type": "window", "theme": {"buton": {}}})"), "/theme/buton: unknown property");
  EXPECT_EQ(mistake(views, R"({"type": "window", "theme": {"button": {"fgg": "red"}}})"),
            "/theme/button/fgg: unknown property");
  EXPECT_EQ(mistake(views, R"({"type": "window", "theme": {"button": {"fg": "reddish"}}})"),
            "/theme/button/fg: expected a color: default, a name, a palette index or #rrggbb");
  EXPECT_EQ(mistake(views, R"({"type": "window", "theme": {"button": {"attrs": ["shiny"]}}})"),
            "/theme: an attribute no style has (bold, dim, italic, underline, blink, reverse, strike)");
  EXPECT_EQ(views.size(), 0U);
}

TEST(ViewJson, AViewsThemeColorsItAndWhatIsInside) {
  memory_backend screen{{40, 10}};
  application app{screen};
  theme alarm = theme::classic();
  alarm.window_body = style{color::white(), color::red(), attr::none};
  window plain{{0, 0, 18, 6}, "Plain"};
  window loud{{20, 0, 18, 6}, "Loud"};
  label inside{{1, 1, 6, 1}, "Hello"};
  loud.insert(inside);
  loud.set_theme(alarm);
  app.desktop().insert(plain);
  app.desktop().insert(loud);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(screen.frame().at({2, 3}).st, default_theme.window_body);
  EXPECT_EQ(screen.frame().at({30, 3}).st, alarm.window_body);
  EXPECT_EQ(screen.frame().at({22, 2}).st, alarm.window_body); // the label inside: its window's body, themed too
  loud.clear_theme();
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(screen.frame().at({30, 3}).st, default_theme.window_body);
  app.stop();
}

namespace {

std::vector<std::string> mistakes_in(view_set &views, const char *text, const view_load_options &options = {}) {
  std::vector<std::string> told;
  const result<std::size_t> n = views.check(
      string_view(text), [&told](const view_load_error &e) noexcept { told.push_back(where(e) + ": " + what(e)); },
      options);
  EXPECT_TRUE(n);
  EXPECT_EQ(n ? *n : 0U, told.size());
  return told;
}

} // namespace

TEST(ViewJson, ChecksADocumentForEveryMistake) {
  view_set views;
  const std::vector<std::string> told = mistakes_in(views, R"({
    "type": "window", "title": "W", "bounds": [0, 0, 40, 12], "children": [
      { "type": "label", "text": "a", "txet": "b" },
      { "type": "button", "title": "OK", "command": "launch" },
      { "type": "splitter", "children": [ { "type": "frobnicator" }, { "type": "text", "text": "fine" } ] },
      { "type": "box", "direction": "diagonal" },
      { "type": "label", "text": "x", "link": "nowhere" },
      { "type": "input", "id": "in", "capacity": 8 },
      { "type": "list", "scroll_bar": "in" } ] })");
  const std::vector<std::string> expected{
      "/children/0/txet: unknown property",
      "/children/1/command: unknown command: launch",
      "/children/2/children/0/type: unknown type: frobnicator", // and not "a splitter takes two panes"
      "/children/3/direction: expected one of: row, column",
      "/children/4/link: no view has this id: nowhere",
      "/children/6/scroll_bar: not the kind of view wanted: in",
  };
  EXPECT_EQ(told, expected);
  EXPECT_EQ(views.size(), 0U); // nothing left behind
}

TEST(ViewJson, ChecksAGoodDocumentAndLeavesTheSetAsItWas) {
  view_set views;
  view_load_error error;
  ASSERT_TRUE(views.load(string_view(R"({"type": "label", "id": "kept", "text": "k"})"), error));
  EXPECT_TRUE(mistakes_in(views, find_dialog).empty());
  EXPECT_EQ(views.size(), 1U);
  EXPECT_TRUE(views.find<label>("kept"));
  EXPECT_FALSE(views.find<view>("text")); // the checked document's ids went with its views
  EXPECT_EQ(mistakes_in(views, "{nope"), std::vector<std::string>{": not JSON"});
  EXPECT_EQ(mistakes_in(views, R"({"type": "nothing"})"), std::vector<std::string>{"/type: unknown type: nothing"});
}
