// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// help.hpp: topics, links, F1 and status-line hints.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/help.hpp>
#include <microview/testing.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/window.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

enum : std::uint32_t { contents = 1, editing = 2, files = 3 };

constexpr std::array<help_topic, 3> topics{{
    {contents, "Contents", "", "Welcome to the {Editing:2} and {Files:3} topics."},
    {editing, "Editing", "Type to edit; Ctrl+Z undoes",
     "Ctrl+Z undoes and Ctrl+Y redoes.\n\nBack to the {Contents:1}."},
    {files, "Files", "", "Enter opens a file."},
}};

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool screen_has(const memory_backend &m, const std::string &text) {
  for (int y = 0; y < m.size().height; ++y) {
    if (row(m, y).find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}

struct fixture {
  memory_backend screen{{70, 24}};
  application app{screen};
  window w{{0, 0, 40, 8}, "Form"};
  std::array<char, 32> buf{};
  input_line line{{1, 1, 20, 1}, reloco::span<char>(buf.data(), buf.size())};
  button ok{{1, 3, 10, 2}, "OK", commands::ok};
  help_system help{app, topics};
  fixture() {
    line.set_help_context(editing);
    w.insert(line);
    w.insert(ok);
    app.desktop().insert(w);
    EXPECT_TRUE(app.start());
  }
};

} // namespace

TEST(Help, LaysOutWordsAndLinks) {
  std::string out;
  int links = 0;
  const int rows = detail::help::lay_out(
      "one two {three four:7} five\nsix", 12, [&out, &links](const detail::help::run &r) noexcept {
        out += std::to_string(r.y) + ":" + std::to_string(r.x) + "=" + std::string(r.text.to_std()) +
               (r.link ? "@" + std::to_string(r.target) : "") + " ";
        links += r.link ? 1 : 0;
      });
  EXPECT_EQ(out, "0:0=one 0:4=two 1:0=three four@7 2:0=five 3:0=six ");
  EXPECT_EQ(rows, 4);
  EXPECT_EQ(links, 1);
}

TEST(Help, F1ShowsTheFocusedViewsTopicAndTheStatusLineItsHint) {
  fixture f;
  f.w.focus(f.line);
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(f.app.focused_help_context(), static_cast<std::uint32_t>(editing));
  EXPECT_TRUE(screen_has(f.screen, "Type to edit; Ctrl+Z undoes")); // the hint
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key f1"));
  EXPECT_TRUE(f.help.window().is_open());
  EXPECT_EQ(f.help.viewer().current(), static_cast<std::uint32_t>(editing));
  EXPECT_TRUE(screen_has(f.screen, "Ctrl+Z undoes and Ctrl+Y redoes."));
  EXPECT_TRUE(screen_has(f.screen, "Editing")); // the window title
  // Follow the link back to the contents, then on to Files, then back twice.
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key enter"));
  EXPECT_EQ(f.help.viewer().current(), static_cast<std::uint32_t>(contents));
  EXPECT_EQ(f.help.viewer().link_count(), 2U);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key tab enter"));
  EXPECT_EQ(f.help.viewer().current(), static_cast<std::uint32_t>(files));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key backspace"));
  EXPECT_EQ(f.help.viewer().current(), static_cast<std::uint32_t>(contents));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key alt+left"));
  EXPECT_EQ(f.help.viewer().current(), static_cast<std::uint32_t>(editing));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key esc"));
  EXPECT_FALSE(f.help.window().is_open());
  EXPECT_TRUE(f.line.focused()); // back where it was
}

TEST(Help, AViewWithoutATopicGetsTheContentsAndNoHint) {
  fixture f;
  f.w.focus(f.ok);
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(f.app.focused_help_context(), 0U);
  EXPECT_TRUE(f.app.status().hint().empty());
  f.w.set_help_context(files); // the window's topic covers its views
  EXPECT_EQ(f.app.focused_help_context(), static_cast<std::uint32_t>(files));
  f.w.set_help_context(0);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key f1"));
  EXPECT_EQ(f.help.viewer().current(), static_cast<std::uint32_t>(contents));
  // A click on a link follows it.
  const point o = f.help.viewer().screen_origin();
  const std::string click = "click " + std::to_string(o.x + 1 + 16) + " " + std::to_string(o.y); // on "Editing"
  ASSERT_TRUE(run_input_script(f.app, f.screen, click));
  EXPECT_EQ(f.help.viewer().current(), static_cast<std::uint32_t>(editing));
}
