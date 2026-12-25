// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>

#include <string>
#include <vector>

using namespace microview;

namespace {

// Records what reaches it.
class probe : public view {
public:
  explicit probe(rect r, const reloco::ref_cell<std::vector<std::string>> &log RELOCO_LIFETIMEBOUND,
                 std::string name) noexcept
      : view(r), log_(log), name_(std::move(name)) {
    set_focusable(true);
  }
  void draw(canvas &c) const noexcept override { c.fill(c.bounds(), U'#', {}); }
  void handle_event(event &e) const noexcept override {
    if (e.kind == event_kind::mouse) {
      log_.borrow_mut()->push_back(name_ + "@" + std::to_string(e.pos.x) + "," + std::to_string(e.pos.y));
    } else {
      log_.borrow_mut()->push_back(name_);
    }
    if (consume) {
      e.clear();
    }
  }
  bool consume{true};

private:
  const reloco::ref_cell<std::vector<std::string>> &log_; // shared: every probe of a test logs into it
  std::string name_;
};

std::string row(const screen_buffer &b, int y) {
  std::string s;
  for (int x = 0; x < b.size().width; ++x) {
    const reloco::utf8_encoded e = reloco::encode_utf8(b.at({x, y}).ch);
    s.append(reloco::string_view(reloco::span<const char>(e.units).subspan(0, e.length)).to_std());
  }
  return s;
}

} // namespace

TEST(Views, KeysGoToTheFocusedChild) {
  const reloco::ref_cell<std::vector<std::string>> log{};
  group g({0, 0, 20, 10});
  probe a({0, 0, 5, 5}, log, "a");
  probe b({5, 0, 5, 5}, log, "b");
  g.insert(a);
  g.insert(b);
  EXPECT_EQ(g.current().as_ptr(), &a); // the first focusable inserted keeps the focus
  event e = event::character(U'x');
  g.handle_event(e);
  EXPECT_TRUE(e.empty());
  g.focus_next();
  e = event::character(U'y');
  g.handle_event(e);
  EXPECT_EQ(*log.borrow(), (std::vector<std::string>{"a", "b"}));
  EXPECT_TRUE(b.focused());
  EXPECT_FALSE(a.focused());
}

TEST(Views, MouseGoesToTheTopmostViewUnderIt) {
  const reloco::ref_cell<std::vector<std::string>> log{};
  group g({0, 0, 20, 10});
  probe below({0, 0, 10, 10}, log, "below");
  probe above({5, 5, 10, 5}, log, "above");
  g.insert(below);
  g.insert(above);
  event e = event::mouse(mouse_action::press, mouse_button::left, {6, 7});
  g.handle_event(e);
  e = event::mouse(mouse_action::release, mouse_button::left, {6, 7});
  g.handle_event(e);
  e = event::mouse(mouse_action::press, mouse_button::left, {1, 1});
  g.handle_event(e);
  EXPECT_EQ(*log.borrow(), (std::vector<std::string>{"above@1,2", "above@1,2", "below@1,1"}));
  EXPECT_TRUE(below.focused()); // a click focuses and raises
}

TEST(Views, APressedChildGetsTheMouseUntilRelease) {
  const reloco::ref_cell<std::vector<std::string>> log{};
  group g({0, 0, 20, 10});
  probe p({0, 0, 3, 3}, log, "p");
  g.insert(p);
  event e = event::mouse(mouse_action::press, mouse_button::left, {1, 1});
  g.handle_event(e);
  e = event::mouse(mouse_action::move, mouse_button::left, {15, 8}); // outside, still p's
  g.handle_event(e);
  e = event::mouse(mouse_action::release, mouse_button::left, {15, 8});
  g.handle_event(e);
  e = event::mouse(mouse_action::move, mouse_button::left, {15, 8}); // nobody's now
  g.handle_event(e);
  EXPECT_EQ(*log.borrow(), (std::vector<std::string>{"p@1,1", "p@15,8", "p@15,8"}));
}

TEST(Views, DestroyedChildrenLeaveTheirGroup) {
  const reloco::ref_cell<std::vector<std::string>> log{};
  group g({0, 0, 20, 10});
  {
    probe p({0, 0, 3, 3}, log, "p");
    g.insert(p);
  }
  EXPECT_FALSE(g.current());
  event e = event::character(U'x');
  g.handle_event(e);
  EXPECT_FALSE(e.empty());
}

TEST(Views, WindowDrawsFrameTitleAndChildren) {
  screen_buffer b;
  ASSERT_TRUE(b.resize({24, 5}));
  desktop d({0, 0, 24, 5});
  window w({1, 0, 22, 4}, "Hi");
  label l({1, 1, 10, 1}, "hello");
  w.insert(l);
  d.insert(w);
  canvas c(b);
  d.draw(c);
  EXPECT_EQ(row(b, 0), "░╔═[■]════ Hi ════[↑]═╗░");
  EXPECT_EQ(row(b, 1), "░║hello               ║░");
  EXPECT_EQ(row(b, 3), "░╚════════════════════┘░");
  EXPECT_EQ(row(b, 4), "░░░░░░░░░░░░░░░░░░░░░░░░");
}

TEST(Views, WindowDragAndClose) {
  desktop d({0, 0, 40, 20});
  window w({5, 5, 10, 5}, "W");
  d.insert(w);
  event e = event::mouse(mouse_action::press, mouse_button::left, {11, 5}); // title bar, right of [■]
  d.handle_event(e);
  e = event::mouse(mouse_action::move, mouse_button::left, {14, 7});
  d.handle_event(e);
  e = event::mouse(mouse_action::release, mouse_button::left, {14, 7});
  d.handle_event(e);
  EXPECT_EQ(w.bounds(), (rect{8, 7, 10, 5}));
  e = event::character(U'w', modifiers::ctrl);
  d.handle_event(e);
  EXPECT_FALSE(w.owner());
  EXPECT_FALSE(d.current());
}
