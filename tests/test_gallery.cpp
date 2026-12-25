// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The control gallery example, driven through a memory backend: every page draws, and its dialogs, menus, theme
// switch and terminal answer.

#include "../examples/gallery.hpp"

#include <gtest/gtest.h>

#include <microview/backends/memory_backend.hpp>

#include <reloco/unique_ptr.hpp>

#include <array>
#include <memory>
#include <string>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool on_screen(const memory_backend &m, const std::string &part) {
  for (int y = 0; y < m.size().height; ++y) {
    if (row(m, y).find(part) != std::string::npos) {
      return true;
    }
  }
  return false;
}

void send(const application &app, const memory_backend &screen, const event &e) {
  ASSERT_TRUE(screen.push(e));
  ASSERT_TRUE(app.pump());
}

struct fixture {
  memory_backend screen{{80, 25}};
  reloco::unique_ptr<gallery::gallery_app> app = reloco::unique_ptr<gallery::gallery_app>::try_create(screen).value();

  void key(key k, modifiers m = modifiers::none) { send(*app, screen, event::key_press(k, m)); }
  void character(char32_t c, modifiers m = modifiers::none) { send(*app, screen, event::character(c, m)); }
  void next_page() { key(key::page_down, modifiers::ctrl); }
};

} // namespace

TEST(Gallery, EveryPageDraws) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  EXPECT_TRUE(on_screen(f.screen, "microview gallery"));
  EXPECT_TRUE(on_screen(f.screen, "Press me"));
  EXPECT_TRUE(on_screen(f.screen, "(•) Medium"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "Phone:"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "Mercury"));
  EXPECT_TRUE(on_screen(f.screen, "▼ microview"));
  f.next_page(); // the list had the focus: Ctrl+PgDn still turns the page
  EXPECT_TRUE(on_screen(f.screen, "A text editor"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "Planet"));
  EXPECT_TRUE(on_screen(f.screen, "Jupiter"));
  EXPECT_TRUE(on_screen(f.screen, "CPU"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "User name:"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "The level bar follows"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "Lines: ┌──┬──┐"));
  EXPECT_TRUE(on_screen(f.screen, "wide: 中文"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "▾ include"));
  EXPECT_TRUE(on_screen(f.screen, "(___) ___-____"));
  EXPECT_TRUE(on_screen(f.screen, "20000000  6d 69 63"));
  EXPECT_TRUE(on_screen(f.screen, "BETA"));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "Question..."));
  f.next_page();
  EXPECT_TRUE(on_screen(f.screen, "Press me")); // round again
  f.app->stop();
}

TEST(Gallery, ButtonsDialogsAndMenusAnswer) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  f.key(key::enter); // the focused Press me button
  EXPECT_TRUE(on_screen(f.screen, "Pressed once."));
  f.key(key::page_up, modifiers::ctrl); // the last page: dialogs
  EXPECT_TRUE(on_screen(f.screen, "Question..."));
  f.character(U'q', modifiers::alt);
  EXPECT_TRUE(on_screen(f.screen, "Do you like it?"));
  f.character(U'n', modifiers::alt); // the No button's hotkey
  EXPECT_FALSE(on_screen(f.screen, "Do you like it?"));
  EXPECT_TRUE(on_screen(f.screen, "You said no."));
  f.character(U'n', modifiers::alt); // Menu...: a popup menu
  EXPECT_TRUE(on_screen(f.screen, "Second choice"));
  f.key(key::down);
  f.key(key::enter);
  EXPECT_TRUE(on_screen(f.screen, "Second choice."));
  f.character(U'm', modifiers::alt);
  EXPECT_TRUE(on_screen(f.screen, "Turbo Vision-style"));
  f.key(key::enter);
  EXPECT_FALSE(on_screen(f.screen, "Turbo Vision-style"));
  f.app->stop();
}

TEST(Gallery, ClicksLandOnWhatIsDrawn) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  const auto click = [&f](point p) {
    send(*f.app, f.screen, event::mouse(mouse_action::press, mouse_button::left, p));
    send(*f.app, f.screen, event::mouse(mouse_action::release, mouse_button::left, p));
  };
  ASSERT_TRUE(row(f.screen, 8).find("[ ] Italic") != std::string::npos);
  click({5, 8});
  EXPECT_TRUE(row(f.screen, 8).find("[X] Italic") != std::string::npos);
  click({12, 2}); // the Input tab
  EXPECT_TRUE(on_screen(f.screen, "Name:"));
  f.app->stop();
}

TEST(Gallery, ThemesSwitchFromTheMenuAndF9) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  const cell before = f.screen.frame()->at({0, 24});
  f.key(key::f9);
  EXPECT_FALSE(f.screen.frame()->at({0, 24}) == before);
  f.character(U'h', modifiers::alt); // the Theme menu
  EXPECT_TRUE(on_screen(f.screen, "High contrast"));
  f.character(U'c'); // Classic
  EXPECT_TRUE(f.screen.frame()->at({0, 24}) == before);
  f.app->stop();
}

TEST(Gallery, TheTerminalPageEchoesWhatIsTyped) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  for (int i = 0; i < 7; ++i) {
    f.next_page();
  }
  EXPECT_TRUE(on_screen(f.screen, "typing echoes locally"));
  f.character(U'l');
  f.character(U's');
  EXPECT_TRUE(on_screen(f.screen, "$ ls"));
  f.key(key::backspace);
  f.key(key::enter);
  EXPECT_TRUE(on_screen(f.screen, "$ l "));
  f.next_page(); // passed through to the tab view
  EXPECT_TRUE(on_screen(f.screen, "▾ include"));
  f.app->stop();
}

TEST(Gallery, TheNewPagesAnswer) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  // The palette, from Ctrl+P: typing filters, Enter runs.
  f.character(U'p', modifiers::ctrl);
  EXPECT_TRUE(on_screen(f.screen, "Commands"));
  EXPECT_TRUE(on_screen(f.screen, "Show a toast"));
  for (const char32_t c : U"toast") {
    if (c != 0) {
      f.character(c);
    }
  }
  EXPECT_FALSE(on_screen(f.screen, "Ask a question"));
  f.key(key::enter);
  EXPECT_TRUE(on_screen(f.screen, "A toast: it goes by itself."));
  // F1: the page's help.
  f.key(key::f1);
  EXPECT_TRUE(on_screen(f.screen, "Every control of microview"));
  f.key(key::escape);
  // The form: Apply with empty fields shows why.
  for (int i = 0; i < 5; ++i) {
    f.next_page();
  }
  EXPECT_TRUE(on_screen(f.screen, "User name:"));
  f.character(U'p', modifiers::alt); // A~p~ply
  EXPECT_TRUE(on_screen(f.screen, "Give a host name."));
  EXPECT_TRUE(on_screen(f.screen, "Give a port, 1-65535."));
  for (const char c : std::string("example.org")) {
    f.character(static_cast<char32_t>(c)); // the host field has the focus: it failed first
  }
  f.character(U'p', modifiers::alt);
  EXPECT_FALSE(on_screen(f.screen, "Give a host name."));
  EXPECT_TRUE(on_screen(f.screen, "Give a port, 1-65535."));
  f.app->stop();
}

TEST(Gallery, TheStatusBarAndTabReachEverything) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  const std::string bar = row(f.screen, 24);
  const auto click = [&f](int x, int y) {
    send(*f.app, f.screen, event::mouse(mouse_action::press, mouse_button::left, {x, y}));
    send(*f.app, f.screen, event::mouse(mouse_action::release, mouse_button::left, {x, y}));
  };
  click(static_cast<int>(bar.find("PgDn")) + 1, 24);
  EXPECT_TRUE(on_screen(f.screen, "Phone:")); // the next page
  click(static_cast<int>(bar.find("Commands")), 24);
  EXPECT_TRUE(on_screen(f.screen, "Show a toast")); // the palette
  f.key(key::escape);
  // The Input page by keyboard: Tab from the strip through every field, and Alt+letter on a label.
  f.character(U'g', modifiers::alt);
  f.key(key::tab);
  EXPECT_TRUE(on_screen(f.screen, "Phone:"));
  EXPECT_FALSE(on_screen(f.screen, "zxq"));
  for (const char32_t c : {U'z', U'x', U'q'}) {
    f.character(c); // into Fruit: Age takes digits only
  }
  EXPECT_TRUE(on_screen(f.screen, "Fruit: zxq") || on_screen(f.screen, "zxq"));
  f.app->stop();
}

TEST(Gallery, CtrlGMarksTheControlsOfThePage) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  f.character(U'g', modifiers::ctrl);
  EXPECT_TRUE(f.app->focus_hints_shown());
  EXPECT_EQ(f.screen.frame()->at({3, 4}).ch, U'1'); // on "Press me"
  f.character(U'2');                               // Bold
  EXPECT_FALSE(f.app->focus_hints_shown());
  f.character(U' ');
  EXPECT_TRUE(on_screen(f.screen, "[ ] Bold")); // it had the focus: Space unchecked it
  f.app->stop();
}

TEST(Gallery, TheTabStripScrollsToTheShownTab) {
  fixture f;
  ASSERT_TRUE(f.app->start());
  EXPECT_TRUE(on_screen(f.screen, "Buttons"));
  EXPECT_FALSE(on_screen(f.screen, "Dialogs")); // ten titles are wider than the strip
  EXPECT_TRUE(on_screen(f.screen, "►"));
  f.key(key::page_up, modifiers::ctrl); // the last page
  EXPECT_TRUE(on_screen(f.screen, "Dialogs"));
  EXPECT_TRUE(on_screen(f.screen, "◄"));
  EXPECT_FALSE(on_screen(f.screen, " Buttons "));
  f.app->stop();
}
