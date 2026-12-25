// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The inspector overlay.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/inspector.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>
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

// A window that counts the OK commands its buttons send.
struct counting_window final : window {
  using window::window;
  reloco::cell<int> oks{0};
  void handle_event(event &e) const noexcept override {
    if (e.kind == event_kind::command && e.command == commands::ok) {
      oks.set(oks.get() + 1);
    }
    window::handle_event(e);
  }
};

struct fixture {
  memory_backend screen{{100, 30}};
  application app{screen};
  counting_window w{{2, 2, 40, 10}, "Find"};
  label l{{1, 1, 6, 1}, "Text:"};
  button ok{{1, 3, 8, 1}, "OK", commands::ok};
  button cancel{{11, 3, 10, 1}, "Cancel", commands::cancel};
  fixture() {
    w.insert(l);
    w.insert(ok);
    w.insert(cancel);
    app.desktop().insert(w);
  }
};

} // namespace

TEST(Inspector, ShowsThePickedViewAndHidesWithoutTrace) {
  fixture f;
  inspector debug(f.app);
  debug.set_namer([&f](const view &v) noexcept { return &v == &f.ok ? string_view("ok") : string_view{}; });
  ASSERT_TRUE(f.app.start());
  ASSERT_TRUE(f.app.pump());
  const std::string before = row(f.screen, 5);
  EXPECT_FALSE(on_screen(f.screen, "Inspector"));

  send(f.app, f.screen, event::key_press(key::f12));
  ASSERT_TRUE(debug.shown());
  EXPECT_EQ(debug.selected().as_ptr(), static_cast<view *>(&f.ok)); // the focused view
  EXPECT_TRUE(on_screen(f.screen, "Inspector"));
  EXPECT_TRUE(on_screen(f.screen, "microview::button"));
  EXPECT_TRUE(on_screen(f.screen, "button, OK"));
  EXPECT_TRUE(on_screen(f.screen, "#ok"));

  send(f.app, f.screen, event::key_press(key::down)); // the Cancel button, after it
  EXPECT_EQ(debug.selected().as_ptr(), static_cast<view *>(&f.cancel));
  EXPECT_TRUE(on_screen(f.screen, "button, Cancel"));
  send(f.app, f.screen, event::key_press(key::up));
  EXPECT_EQ(debug.selected().as_ptr(), static_cast<view *>(&f.ok));
  send(f.app, f.screen, event::key_press(key::left)); // its window
  EXPECT_EQ(debug.selected().as_ptr(), static_cast<view *>(&f.w));
  send(f.app, f.screen, event::key_press(key::right)); // its first child
  EXPECT_EQ(debug.selected().as_ptr(), static_cast<view *>(&f.l));

  // A click picks; the button under it is not pressed while the inspector is shown.
  const point at = f.ok.screen_origin() + point{2, 0};
  send(f.app, f.screen, event::mouse(mouse_action::press, mouse_button::left, at));
  send(f.app, f.screen, event::mouse(mouse_action::release, mouse_button::left, at));
  EXPECT_EQ(debug.selected().as_ptr(), static_cast<view *>(&f.ok));
  EXPECT_EQ(f.w.oks.get(), 0);

  send(f.app, f.screen, event::key_press(key::escape));
  EXPECT_FALSE(debug.shown());
  EXPECT_FALSE(on_screen(f.screen, "Inspector"));
  EXPECT_EQ(row(f.screen, 5), before); // what it covered is the views' again, without their drawing anew
  f.app.stop();
}

TEST(Inspector, WalksTheTreeBothWaysAndRoundTheEnds) {
  fixture f;
  inspector debug(f.app);
  const group &top = f.app.screen_group();
  // Forwards from the top, then backwards, visits the same views in reverse.
  std::array<reloco::optional<const view &>, 64> seen{};
  std::size_t n = 0;
  for (reloco::optional<const view &> v = top; n < seen.size();) {
    seen.at(n++) = v;
    v = debug.next_of(*v);
    if (v.as_ptr() == &top) {
      break;
    }
  }
  ASSERT_LT(n, seen.size());
  // Exactly: previous_of undoes next_of everywhere.
  for (std::size_t i = 0; i < n; ++i) {
    EXPECT_EQ(debug.previous_of(*debug.next_of(*seen.at(i))).as_ptr(), seen.at(i).as_ptr());
  }
}

TEST(Inspector, ForgetsAViewThatLeavesAndShowsWhereFramesDrew) {
  fixture f;
  auto debug = reloco::unique_ptr<inspector>::try_create(f.app).value();
  ASSERT_TRUE(f.app.start());
  send(f.app, f.screen, event::key_press(key::f12));
  debug->select(f.cancel);
  f.w.remove(f.cancel);
  EXPECT_EQ(debug->selected().as_ptr(), static_cast<view *>(&f.w)); // its owner, still on screen
  send(f.app, f.screen, event::character(U'd'));
  EXPECT_TRUE(debug->damage_shown());
  f.l.invalidate();
  ASSERT_TRUE(f.app.pump());
  const point at = f.l.screen_origin();
  // The area drawn, shaded (and reversed: it is inside the window picked).
  EXPECT_EQ(f.screen.frame()->at(at).st.fg, default_theme.warning.fg);
  EXPECT_EQ(f.screen.frame()->at(at).st.bg, default_theme.warning.bg);
  debug.reset(); // goes before the application: it takes itself off
  ASSERT_TRUE(f.app.pump());
  f.app.stop();
}

TEST(Inspector, OutlivesItsApplication) {
  reloco::unique_ptr<inspector> debug;
  {
    fixture f;
    debug = reloco::unique_ptr<inspector>::try_create(f.app).value();
  }
  EXPECT_FALSE(debug->overlay_host());
}
