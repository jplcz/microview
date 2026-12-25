// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// testing.hpp: screen snapshots, input scripts and recording.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>

#include <array>
#include <string>
#include <vector>

using namespace microview;

namespace {

// Appends what a sink writes to @p out (the sink borrows it).
void append_std(std::string &out, reloco::string_view sv) noexcept { out.append(sv.to_std()); }

std::string screen_text(const memory_backend &m) {
  std::string out;
  reloco::sink into = reloco::sink::to<&append_std>(out);
  write_screen(*m.frame(), into);
  return out;
}

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

struct form {
  memory_backend screen{{24, 6}};
  application app{screen};
  window w{{0, 0, 24, 5}, "Form"};
  std::array<char, 32> buf{};
  input_line line{{1, 1, 20, 1}, reloco::span<char>(buf.data(), buf.size())};
  form() {
    w.insert(line);
    app.desktop().insert(w);
    EXPECT_TRUE(app.start());
  }
};

} // namespace

TEST(Testing, WritesAndComparesTheScreen) {
  form f;
  ASSERT_TRUE(run_input_script(f.app, f.screen, "type héllo\n"));
  const std::string text = screen_text(f.screen);
  EXPECT_NE(text.find("║ héllo"), std::string::npos) << text;
  EXPECT_EQ(first_screen_difference(*f.screen.frame(), text), -1);
  // Without the final newline and with trailing spaces added, it still matches.
  std::string loose = text.substr(0, text.size() - 1);
  loose.insert(loose.find('\n'), "   ");
  EXPECT_EQ(first_screen_difference(*f.screen.frame(), loose), -1);
  std::string changed = text;
  changed.replace(changed.find("héllo"), 6, "hallo");
  EXPECT_EQ(first_screen_difference(*f.screen.frame(), changed), 1);
  const std::string longer = text + "extra\n";
  EXPECT_EQ(first_screen_difference(*f.screen.frame(), longer), 6); // a line below the screen
}

TEST(Testing, ScriptsDriveTheApplication) {
  form f;
  std::size_t failed = 0;
  ASSERT_TRUE(run_input_script(f.app, f.screen, R"(
    # a comment, then keys
    type hello world
    key home ctrl+right shift+end
    key delete
    type there
  )",
                               failed));
  EXPECT_EQ(str(f.line.text()), "hello there");
  EXPECT_FALSE(run_input_script(f.app, f.screen, "type x\nkey nosuchkey\ntype y\n", failed));
  EXPECT_EQ(failed, 2U);
  EXPECT_EQ(str(f.line.text()), "hello therex"); // the first line ran
  EXPECT_FALSE(run_input_script(f.app, f.screen, "click 1\n", failed));
  EXPECT_EQ(failed, 1U);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "resize 30 8\nwait 100\n"));
  EXPECT_EQ(f.app.desktop().size().width, 30);
  EXPECT_EQ(f.screen.now_ms(), 100U);
  // More events than the backend's queue holds.
  const std::string flood = "key ctrl+a delete\ntype " + std::string(31, 'z') + "\n";
  ASSERT_TRUE(run_input_script(f.app, f.screen, flood));
  EXPECT_EQ(str(f.line.text()), std::string(31, 'z'));
}

TEST(Testing, ParsesEveryCommand) {
  // Shared with the collector, which pushes while the test reads between calls (Rust: `RefCell`).
  reloco::ref_cell<std::vector<event>> got{};
  const auto collect = [&got](const event &e) noexcept { got.borrow_mut()->push_back(e); };
  ASSERT_TRUE(parse_script_line("key alt+x f12 space ctrl+shift+z", collect));
  ASSERT_EQ(got.borrow()->size(), 4U);
  EXPECT_TRUE(got.borrow()->at(0).is_char(U'x', modifiers::alt));
  EXPECT_TRUE(got.borrow()->at(1).is_key(key::f12));
  EXPECT_TRUE(got.borrow()->at(2).is_char(U' '));
  EXPECT_TRUE(got.borrow()->at(3).is_char(U'z', modifiers::ctrl | modifiers::shift));
  got.borrow_mut()->clear();
  ASSERT_TRUE(parse_script_line("drag 1 2 5 6", collect));
  ASSERT_EQ(got.borrow()->size(), 3U);
  EXPECT_EQ(got.borrow()->at(1).action, mouse_action::move);
  EXPECT_EQ(got.borrow()->at(2).pos, (point{5, 6}));
  got.borrow_mut()->clear();
  ASSERT_TRUE(parse_script_line("wheel down 3 4", collect));
  ASSERT_TRUE(parse_script_line("rclick 3 4", collect));
  ASSERT_TRUE(parse_script_line("command 1001", collect));
  ASSERT_EQ(got.borrow()->size(), 4U);
  EXPECT_EQ(got.borrow()->at(0).button, mouse_button::wheel_down);
  EXPECT_EQ(got.borrow()->at(1).button, mouse_button::right);
  EXPECT_TRUE(got.borrow()->at(3).is_command(1001));
  got.borrow_mut()->clear();
  EXPECT_FALSE(parse_script_line("key up nonsense", collect));
  EXPECT_TRUE(got.borrow()->empty()); // nothing called for a line that fails
  EXPECT_FALSE(parse_script_line("wheel sideways 1 1", collect));
  EXPECT_EQ(parse_script_line("wait 10", collect).error(), reloco::error::unsupported_operation);
  EXPECT_TRUE(parse_script_line("   ", collect));
}

TEST(Testing, RecordsAScriptThatReplaysTheSameSession) {
  memory_backend inner({24, 6});
  recording_backend rec(inner);
  application app(rec);
  window w({0, 0, 24, 5}, "Form");
  std::array<char, 32> buf{};
  input_line line({1, 1, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  for (const char c : std::string("abc")) {
    ASSERT_TRUE(inner.push(event::character(static_cast<char32_t>(c))));
  }
  ASSERT_TRUE(inner.push(event::key_press(key::left, modifiers::shift)));
  ASSERT_TRUE(inner.push(event::character(U'x', modifiers::ctrl)));
  ASSERT_TRUE(inner.push(event::mouse(mouse_action::press, mouse_button::left, {2, 1})));
  ASSERT_TRUE(inner.push(event::mouse(mouse_action::release, mouse_button::left, {2, 1})));
  ASSERT_TRUE(app.pump());
  EXPECT_TRUE(rec.complete());
  const std::string script = str(rec.script());
  EXPECT_EQ(script, "type abc\nkey shift+left\nkey ctrl+x\npress 2 1\nrelease 2 1\n");

  form again; // the same session, replayed
  ASSERT_TRUE(run_input_script(again.app, again.screen, script));
  EXPECT_EQ(str(again.line.text()), str(line.text()));
  const std::string recorded_screen = screen_text(inner);
  EXPECT_EQ(first_screen_difference(*again.screen.frame(), recorded_screen), -1);
}
