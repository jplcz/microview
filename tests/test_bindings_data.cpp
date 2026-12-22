// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Views bound to values in a JSON document.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/bindings.hpp>
#include <microview/view_json.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/list.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <array>
#include <string>
#include <vector>

using namespace microview;

namespace {

reloco::json text(string_view s) { return reloco::json::try_string(s).value(); }

std::string str(reloco::optional<const reloco::json &> j) {
  if (!j || !j->is_string()) {
    return "<none>";
  }
  const string_view s = j->get<string_view>().value();
  return {s.data(), s.size()};
}

// The value at @p pointer, borrowed from @p d for the look alone.
std::string str(const result<reloco::cell_ref<const reloco::json &>> &j) {
  return j ? str(reloco::optional<const reloco::json &>(**j)) : str(reloco::optional<const reloco::json &>());
}
template <typename T> T value_at(const data_bindings &d, string_view pointer) {
  const auto j = d.get(pointer);
  return (**j).get<T>().value();
}

struct fixture {
  memory_backend screen{{60, 20}};
  application app{screen};
  window w{{0, 0, 50, 15}, "Form"};
  std::array<char, 32> name_text{};
  input_line name{{1, 1, 20, 1}, name_text};
  static_text echo{{1, 3, 20, 1}, ""};
  check_box agree{{1, 5, 20, 1}, "Agree"};
  data_bindings data{app};
  std::vector<std::string> changes;
  fixture() {
    w.insert(name);
    w.insert(echo);
    w.insert(agree);
    app.desktop().insert(w);
    data.on_change([this](string_view p) noexcept { changes.emplace_back(p.data(), p.size()); });
  }
  void send(const event &e) {
    ASSERT_TRUE(screen.push(e));
    ASSERT_TRUE(app.pump());
  }
};

} // namespace

TEST(FindPointer, WalksObjectsArraysAndEscapes) {
  const reloco::json doc = reloco::json::parse(R"({"a": {"b/c": [10, {"x~y": "deep"}]}, "": 1})").value();
  EXPECT_EQ(find_pointer(doc, "").as_ptr(), &doc);
  EXPECT_EQ(find_pointer(doc, "/a/b~1c/0")->get<std::int64_t>().value(), 10);
  EXPECT_EQ(str(find_pointer(doc, "/a/b~1c/1/x~0y")), "deep");
  EXPECT_TRUE(find_pointer(doc, "/")); // the key ""
  EXPECT_FALSE(find_pointer(doc, "/a/b~1c/2"));
  EXPECT_FALSE(find_pointer(doc, "/a/b~1c/01")); // no leading zeros
  EXPECT_FALSE(find_pointer(doc, "/a/b~2c"));
  EXPECT_FALSE(find_pointer(doc, "a"));
}

TEST(DataBindings, ShowsValuesAndTakesWhatIsTyped) {
  fixture f;
  ASSERT_TRUE(f.data.set("/user/name", text("Ada")));
  ASSERT_TRUE(f.data.bind(f.name, "/user/name"));
  ASSERT_TRUE(f.data.bind(f.echo, "/user/name"));
  EXPECT_EQ(*f.name.text(), "Ada");
  EXPECT_EQ(f.echo.text(), "Ada");
  ASSERT_TRUE(f.app.start());
  f.w.focus(f.name);
  f.send(event::character(U'!'));
  EXPECT_EQ(str(f.data.get("/user/name")), "Ada!");
  EXPECT_EQ(f.echo.text(), "Ada!"); // the other view bound there
  ASSERT_EQ(f.changes.size(), 1U);
  EXPECT_EQ(f.changes[0], "/user/name");

  ASSERT_TRUE(f.data.set("/user", reloco::json::parse(R"({"name": "Grace"})").value())); // around it
  EXPECT_EQ(*f.name.text(), "Grace");
  EXPECT_EQ(f.changes.size(), 1U); // set is not a change the views made
  f.app.stop();
}

TEST(DataBindings, TakesTheViewsValueWhenThereIsNone) {
  fixture f;
  f.agree.set_checked(true);
  ASSERT_TRUE(f.data.bind(f.agree, "/terms/agreed"));
  ASSERT_TRUE(f.data.get("/terms/agreed"));
  EXPECT_TRUE(value_at<bool>(f.data, "/terms/agreed"));
  EXPECT_TRUE(f.changes.empty()); // binding is not a change
  f.agree.set_checked(false);     // code changes are taken too
  EXPECT_FALSE(value_at<bool>(f.data, "/terms/agreed"));
  ASSERT_TRUE(f.data.set("/terms/agreed", reloco::json(true)));
  EXPECT_TRUE(f.agree.checked());
  ASSERT_TRUE(f.data.set("/terms/agreed", reloco::json(5))); // does not suit a check box: left as it is
  EXPECT_TRUE(f.agree.checked());
}

TEST(DataBindings, IndexesAndArrays) {
  fixture f;
  constexpr std::array<string_view, 3> sizes{"S", "M", "L"};
  radio_buttons size({1, 7, 10, 3}, sizes);
  list_box pick({20, 7, 10, 3});
  pick.set_items(sizes);
  f.w.insert(size);
  f.w.insert(pick);
  ASSERT_TRUE(f.data.set_data(reloco::json::parse(R"({"order": [{"size": 2}, {"size": 1}]})").value()));
  ASSERT_TRUE(f.data.bind(size, "/order/1/size"));
  ASSERT_TRUE(f.data.bind(pick, "/order/0/size"));
  EXPECT_EQ(size.value(), 1U);
  EXPECT_EQ(pick.current(), 2U);
  pick.set_current(0);
  EXPECT_EQ(value_at<std::int64_t>(f.data, "/order/0/size"), 0);
  EXPECT_FALSE(f.data.set("/order/5/size", reloco::json(1)));   // past the end
  EXPECT_FALSE(f.data.set("/order/0/size/x", reloco::json(1))); // through a number
  EXPECT_FALSE(f.data.bind(f.w, "/window"));                    // a window shows no value
}

TEST(DataBindings, ForgetsViewsLeavingTheScreen) {
  fixture f;
  ASSERT_TRUE(f.data.bind(f.name, "/name"));
  ASSERT_TRUE(f.data.bind(f.agree, "/agree"));
  EXPECT_EQ(f.data.size(), 2U);
  f.app.desktop().remove(f.w); // with everything in it
  EXPECT_EQ(f.data.size(), 0U);
  EXPECT_TRUE(f.data.pointer_of(f.name)->empty());
}

TEST(DataBindings, FromDocuments) {
  memory_backend screen({60, 20});
  application app(screen);
  view_set views;
  view_load_error error;
  const result<const view &> root = views.load(string_view(R"({"type": "window", "title": "T",
      "bounds": [0, 0, 40, 10], "children": [
        {"type": "input", "id": "name", "bounds": [1, 1, 20, 1], "bind": "/name"},
        {"type": "check", "id": "ok", "bounds": [1, 3, 20, 1], "text": "OK", "bind": "/ok"}]})"),
                                         error);
  ASSERT_TRUE(root);
  app.desktop().insert(*root);
  data_bindings data(app);
  ASSERT_TRUE(data.set("/name", text("Lin")));
  ASSERT_TRUE(data.bind_all(views));
  EXPECT_EQ(*views.find<input_line>("name")->text(), "Lin");
  EXPECT_EQ(*data.pointer_of(*views.find<view>("ok")), "/ok");
  const result<reloco::json> doc = views.save(*root, error);
  ASSERT_TRUE(doc);
  const result<reloco::string> dumped = doc->dump();
  ASSERT_TRUE(dumped);
  const std::string out(dumped->data(), dumped->size());
  EXPECT_NE(out.find(R"("bind":"/name")"), std::string::npos) << out;

  view_set bad;
  EXPECT_FALSE(bad.load(string_view(R"({"type": "check", "text": "x", "bind": "name"})"), error));
  EXPECT_EQ(std::string(error.message.data(), error.message.size()), "expected a JSON Pointer, such as /user/name");
  app.desktop().remove(*root);
}
