// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Documents loaded again while the application runs.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/view_reload.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/window.hpp>

#include <cstdio>
#include <string>

using namespace microview;

namespace {

std::string str(string_view s) { return std::string(s.data(), s.size()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

constexpr const char *version_one = R"({
  "type": "window", "id": "w", "title": "One", "bounds": [0, 0, 30, 8], "children": [
    { "type": "input", "id": "name", "bounds": [1, 1, 20, 1], "capacity": 20 },
    { "type": "button", "id": "ok", "text": "OK", "command": "ok", "bounds": [1, 3, 8, 1] } ] })";

constexpr const char *version_two = R"({
  "type": "window", "id": "w", "title": "Two", "bounds": [2, 1, 30, 8], "children": [
    { "type": "input", "id": "name", "bounds": [1, 1, 20, 1], "capacity": 20 },
    { "type": "button", "id": "ok", "text": "Fine", "command": "ok", "bounds": [1, 3, 8, 1] } ] })";

} // namespace

TEST(LiveDocument, ReplacesItsViewsKeepingTheFocusAndKeepsThemOnAMistake) {
  memory_backend screen{{60, 20}};
  application app{screen};
  live_document doc(app.desktop());
  int loads = 0;
  std::string last_error;
  doc.on_loaded([&loads](view_set &views) noexcept {
    ++loads;
    const reloco::optional<const view &> root = views.root();
    ASSERT_TRUE(root);
    EXPECT_EQ(views.find<window>("w").as_ptr(), root.as_ptr()); // the new views, before they show
    EXPECT_FALSE(root->owner());
  });
  doc.on_error([&last_error](const view_load_error &e) noexcept {
    last_error = std::string(e.where.view().data(), e.where.view().size()) + ": " + str(e.message.view());
  });
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(doc.apply(string_view(version_one))) << last_error;
  EXPECT_EQ(loads, 1);
  ASSERT_TRUE(doc.root());
  EXPECT_EQ(doc.root()->owner().as_ptr(), static_cast<group *>(&app.desktop()));
  const reloco::optional<const window &> first = doc.views().find<window>("w");
  ASSERT_TRUE(first);
  first->focus(*doc.views().find<view>("name"));
  ASSERT_TRUE(doc.views().find<view>("name")->focused());

  ASSERT_TRUE(doc.apply(string_view(version_two)));
  EXPECT_EQ(loads, 2);
  const reloco::optional<const window &> second = doc.views().find<window>("w");
  ASSERT_TRUE(second);
  EXPECT_EQ(str(second->title()), "Two");
  EXPECT_EQ(doc.root().as_ptr(), static_cast<view *>(second.as_ptr()));
  std::size_t shown = 0;
  app.desktop().for_each([&shown](const view &) noexcept { ++shown; });
  EXPECT_EQ(shown, 1U); // the old window went
  // The button, inserted last, took the focus; the line that had it, by its id, got it back.
  EXPECT_TRUE(doc.views().find<view>("name")->focused());
  EXPECT_FALSE(doc.views().find<view>("ok")->focused());

  EXPECT_FALSE(doc.apply(string_view(R"({"type": "window", "children": [{"type": "nope"}]})")));
  EXPECT_EQ(last_error, "/children/0/type: unknown type: nope");
  EXPECT_EQ(doc.root().as_ptr(), static_cast<view *>(second.as_ptr())); // still shown
  EXPECT_EQ(loads, 2);
  EXPECT_FALSE(doc.apply(string_view("{half")));
  EXPECT_EQ(last_error, ": not JSON");
  EXPECT_EQ(str(doc.views().find<window>("w")->title()), "Two");
  app.stop();
}

#if MICROVIEW_HAS_DOCUMENT_FILE

namespace {

void write_file(const std::string &path, const char *text) {
  std::FILE *f = std::fopen(path.c_str(), "wb");
  ASSERT_NE(f, nullptr);
  (void)std::fputs(text, f);
  (void)std::fclose(f);
}

} // namespace

TEST(DocumentFile, LoadsAFileAgainWhenItChanges) {
  const std::string path = ::testing::TempDir() + "microview_reload_test.json";
  write_file(path, version_one);
  group place{{0, 0, 60, 20}};
  live_document doc(place);
  int errors = 0;
  doc.on_error([&errors](const view_load_error &) noexcept { ++errors; });
  document_file file(doc, string_view(path.data(), path.size()));
  ASSERT_TRUE(file.start()); // no screen, so no timer: poll is the way
  EXPECT_EQ(str(doc.views().find<window>("w")->title()), "One");
  EXPECT_FALSE(file.poll()); // unchanged

  write_file(path, version_two);
  EXPECT_TRUE(file.poll());
  EXPECT_EQ(str(doc.views().find<window>("w")->title()), "Two");

  write_file(path, R"({"type": "window", "title": )"); // saved half way
  EXPECT_TRUE(file.poll());
  EXPECT_EQ(errors, 1);
  EXPECT_EQ(str(doc.views().find<window>("w")->title()), "Two");
  EXPECT_FALSE(file.poll()); // and not again until it changes

  ASSERT_EQ(std::remove(path.c_str()), 0);
  EXPECT_TRUE(file.poll()); // gone: nothing to load, the views stay
  EXPECT_EQ(str(doc.views().find<window>("w")->title()), "Two");
  EXPECT_FALSE(file.reload());
}

#endif
