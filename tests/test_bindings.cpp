// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// key_bindings.hpp: the application's and the editing keys' tables.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/window.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

constexpr command_id save_command = commands::user_commands + 1;

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

// Counts the save commands that reach it, and the keys nobody took.
class counting_app : public application {
public:
  using application::application;
  reloco::cell<int> saves{0};
  reloco::cell<int> stray_keys{0};

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.is_command(save_command)) {
      e.clear();
      saves.set(saves.get() + 1);
      return;
    }
    if (e.kind == event_kind::key) {
      stray_keys.set(stray_keys.get() + 1);
    }
    application::handle_unhandled(e);
  }
};

struct fixture {
  memory_backend screen{{30, 8}};
  counting_app app{screen};
  window w{{0, 0, 30, 6}, "Form"};
  std::array<char, 32> buf{};
  input_line line{{1, 1, 20, 1}, reloco::span<char>(buf)};
  fixture() {
    w.insert(line);
    app.desktop().insert(w);
    EXPECT_TRUE(app.start());
  }
};

} // namespace

TEST(KeyBindings, DefaultsQuitAndCycleWindows) {
  fixture f;
  window other({5, 2, 20, 4}, "Other");
  f.app.desktop().insert(other);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key f6"));
  EXPECT_TRUE(f.w.focused());
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key shift+f6"));
  EXPECT_TRUE(other.focused());
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key alt+x"));
  EXPECT_FALSE(f.app.running());
  const reloco::optional<key_binding> quit = binding_of(default_key_bindings, commands::quit);
  ASSERT_TRUE(quit.has_value());
  EXPECT_EQ(quit->ch, U'x');
}

TEST(KeyBindings, AReplacedTableChangesTheKeys) {
  fixture f;
  static constexpr std::array<key_binding, 2> keys{{
      bind_char(U'q', modifiers::ctrl | modifiers::shift, commands::quit),
      bind_key(key::f2, modifiers::none, save_command),
  }};
  f.app.set_key_bindings(keys);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key alt+x f2 f2"));
  EXPECT_TRUE(f.app.running()); // Alt+X is no longer bound
  EXPECT_EQ(f.app.saves.get(), 2);
  EXPECT_EQ(f.app.stray_keys.get(), 1); // Alt+X reached handle_unhandled as a key
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key ctrl+shift+q"));
  EXPECT_FALSE(f.app.running());
}

TEST(KeyBindings, GlobalBindingsComeBeforeTheFocusedView) {
  fixture f;
  // Ctrl+A selects all in the input line, unless the application takes it first.
  static constexpr std::array<key_binding, 1> unhandled_only{{bind_char(U'a', modifiers::ctrl, save_command)}};
  f.app.set_key_bindings(unhandled_only);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "type abc\nkey ctrl+a"));
  EXPECT_EQ(f.app.saves.get(), 0); // the input line took it
  static constexpr std::array<key_binding, 1> global{
      {bind_char(U'a', modifiers::ctrl, save_command, binding_scope::global)}};
  f.app.set_key_bindings(global);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key ctrl+a"));
  EXPECT_EQ(f.app.saves.get(), 1);
}

TEST(KeyBindings, EditingKeysFollowTheirTable) {
  std::array<char, 64> undo{}; // before the fixture, whose line keeps it
  fixture f;
  static constexpr std::array<key_binding, 2> edit_keys{{
      bind_key(key::f5, modifiers::none, commands::select_all),
      bind_key(key::f8, modifiers::none, commands::undo),
  }};
  f.app.set_edit_key_bindings(edit_keys);
  f.line.set_undo_buffer(reloco::span<char>(undo));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "type hello\nkey ctrl+a"));
  EXPECT_EQ(str(f.line.text()), "hello"); // Ctrl+A is no longer select all
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key f5\ntype x"));
  EXPECT_EQ(str(f.line.text()), "x"); // F5 selected all, typing replaced it
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key f8"));
  EXPECT_EQ(str(f.line.text()), "hello");
  // The commands themselves still work, from a menu or a global binding.
  ASSERT_TRUE(run_input_script(f.app, f.screen, "command 11\ntype y"));
  EXPECT_EQ(str(f.line.text()), "y");
}
