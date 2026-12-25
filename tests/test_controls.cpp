// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dialog.hpp>

#include <reloco/cell.hpp>

#include <array>
#include <string>
#include <string_view>

using namespace microview;

namespace {

std::string text_of(const input_line &in) { return std::string(in.text()->to_std()); }

void type(const view &v, std::u32string_view chars) {
  for (const char32_t c : chars) {
    event e = event::character(c);
    v.handle_event(e);
  }
}

void press(const view &v, key k, modifiers m = modifiers::none) {
  event e = event::key_press(k, m);
  v.handle_event(e);
}

} // namespace

TEST(Focus, F6VisitsEveryWindow) {
  desktop d({0, 0, 80, 25});
  window a({0, 0, 10, 5}, "A");
  window b({2, 2, 10, 5}, "B");
  window c({4, 4, 10, 5}, "C");
  d.insert(a);
  d.insert(b);
  d.insert(c);
  std::string order;
  for (int i = 0; i < 6; ++i) {
    d.focus_next(true);
    order.push_back(d.current()->bounds().x == 0 ? 'A' : d.current()->bounds().x == 2 ? 'B' : 'C');
  }
  EXPECT_EQ(order, "ABCABC");
  std::string back;
  for (int i = 0; i < 6; ++i) {
    d.focus_next(false);
    back.push_back(d.current()->bounds().x == 0 ? 'A' : d.current()->bounds().x == 2 ? 'B' : 'C');
  }
  EXPECT_EQ(back, "BACBAC");
  EXPECT_TRUE(d.current()->focused());
}

TEST(Focus, TabFollowsInsertionOrderWithoutRaising) {
  window w({0, 0, 30, 10}, "W");
  check_box one({1, 1, 10, 1}, "one");
  check_box two({1, 2, 10, 1}, "two");
  check_box three({1, 3, 10, 1}, "three");
  w.insert(one);
  w.insert(two);
  w.insert(three);
  w.focus(one);
  press(w, key::tab);
  EXPECT_TRUE(two.focused());
  press(w, key::tab);
  press(w, key::tab);
  EXPECT_TRUE(one.focused());
  press(w, key::back_tab, modifiers::shift);
  EXPECT_TRUE(three.focused());
}

TEST(Button, EnterSpaceAndHotkeySendItsCommand) {
  window w({0, 0, 30, 10}, "W");
  input_line name({1, 1, 10, 1}, {});
  button ok({1, 3, 8, 2}, "~O~K", commands::ok);
  w.insert(ok);
  w.insert(name); // focused
  event e = event::character(U'o', modifiers::alt);
  w.handle_event(e); // the input line does not take Alt+O: the button's hotkey does
  EXPECT_TRUE(e.is_command(commands::ok));
  w.focus(ok);
  e = event::key_press(key::enter);
  w.handle_event(e);
  EXPECT_TRUE(e.is_command(commands::ok));
  e = event::character(U' ');
  w.handle_event(e);
  EXPECT_TRUE(e.is_command(commands::ok));
}

TEST(Button, ClickFiresOnlyWhenReleasedInside) {
  button b({0, 0, 8, 2}, "Go", 42);
  event e = event::mouse(mouse_action::move, mouse_button::left, {2, 0}); // hovering arms nothing
  b.handle_event(e);
  e = event::mouse(mouse_action::release, mouse_button::left, {2, 0});
  b.handle_event(e);
  EXPECT_TRUE(e.empty());
  e = event::mouse(mouse_action::press, mouse_button::left, {2, 0});
  b.handle_event(e);
  e = event::mouse(mouse_action::release, mouse_button::left, {20, 0}); // dragged off
  b.handle_event(e);
  EXPECT_TRUE(e.empty());
  e = event::mouse(mouse_action::press, mouse_button::left, {2, 0});
  b.handle_event(e);
  e = event::mouse(mouse_action::release, mouse_button::left, {3, 0});
  b.handle_event(e);
  EXPECT_TRUE(e.is_command(42));
}

TEST(CheckBox, Toggles) {
  window w({0, 0, 30, 10}, "W");
  check_box a({1, 1, 12, 1}, "~A~uto");
  check_box b({1, 2, 12, 1}, "~B~ackup", true);
  w.insert(a);
  w.insert(b);
  w.focus(b);
  event e = event::character(U' ');
  w.handle_event(e);
  EXPECT_FALSE(b.checked());
  e = event::character(U'a', modifiers::alt);
  w.handle_event(e);
  EXPECT_TRUE(a.checked());
  EXPECT_TRUE(a.focused()); // the hotkey also focuses it
}

TEST(InputLine, EditsUtf8InPlace) {
  std::array<char, 16> buf{};
  input_line in({0, 0, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  type(in, U"zółw");
  EXPECT_EQ(text_of(in), "zółw");
  press(in, key::backspace);
  press(in, key::left);
  press(in, key::backspace); // the two-byte 'ó'
  EXPECT_EQ(text_of(in), "zł");
  press(in, key::home);
  type(in, U"a");
  press(in, key::del);
  EXPECT_EQ(text_of(in), "ał");
  press(in, key::end);
  EXPECT_EQ(in.cursor_offset(), 3U);
  EXPECT_EQ(in.cursor()->x, 3); // one column of margin, then "ał"
}

TEST(InputLine, StopsWhenFullAndRefusesLongText) {
  std::array<char, 4> buf{};
  input_line in({0, 0, 10, 1}, reloco::span<char>(buf.data(), buf.size()));
  type(in, U"abcźe");
  EXPECT_EQ(text_of(in), "abce"); // 'ź' needs two bytes and only one is left; 'e' fits
  type(in, U"f");
  EXPECT_EQ(text_of(in), "abce"); // full
  EXPECT_FALSE(in.set_text("12345"));
  EXPECT_EQ(text_of(in), "abce");
  EXPECT_TRUE(in.set_text("1234"));
}

TEST(InputLine, ScrollsToKeepTheCursorVisible) {
  std::array<char, 64> buf{};
  input_line in({0, 0, 7, 1}, reloco::span<char>(buf.data(), buf.size())); // 5 visible columns
  type(in, U"abcdefghij");
  EXPECT_EQ(in.cursor()->x, 6); // at the right edge
  screen_buffer frame;
  ASSERT_TRUE(frame.resize({7, 1}));
  canvas c(frame);
  in.draw(c);
  EXPECT_EQ(frame.at({0, 0}).ch, U'◄');
  EXPECT_EQ(frame.at({1, 0}).ch, U'f');
  press(in, key::home);
  EXPECT_EQ(in.cursor()->x, 1);
  event e = event::mouse(mouse_action::press, mouse_button::left, {3, 0});
  in.handle_event(e);
  EXPECT_EQ(in.cursor_offset(), 2U);
}

TEST(Application, ShowsTheFocusedViewsCursor) {
  memory_backend screen({40, 12});
  application app(screen);
  window w({5, 2, 30, 8}, "W");
  std::array<char, 16> buf{};
  input_line in({2, 3, 12, 1}, reloco::span<char>(buf.data(), buf.size()));
  button b({2, 5, 10, 2}, "OK", commands::ok);
  w.insert(in); // the first control has the focus
  w.insert(b);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(screen.cursor_visible());
  EXPECT_EQ(screen.cursor(), (point{8, 5})); // window 5,2 + input 2,3 + margin 1
  ASSERT_TRUE(screen.push(event::character(U'x')));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(screen.cursor(), (point{9, 5}));
  ASSERT_TRUE(screen.push(event::key_press(key::tab))); // to the button: no cursor
  ASSERT_TRUE(app.pump());
  EXPECT_FALSE(screen.cursor_visible());
}

namespace {

// Runs a modal dialog from inside an event handler, as an application would from a menu command.
class asking_app : public application {
public:
  using application::application;
  reloco::optional<const dialog &> ask{};
  reloco::cell<command_id> answer{0};
  reloco::cell<bool> asked{false};

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.is_char(U'?') && ask) {
      e.clear();
      asked.set(true);
      open(*ask, [this](command_id c) noexcept { answer.set(c); });
      return;
    }
    application::handle_unhandled(e);
  }
};

} // namespace

TEST(Dialog, RunsModallyAndGivesTheCommand) {
  memory_backend screen({60, 20});
  dialog d({0, 0, 30, 8}, "Sure?"); // before the application, which keeps it
  asking_app app(screen);
  window behind({0, 0, 20, 6}, "Behind");
  app.desktop().insert(behind);
  button yes({3, 4, 10, 2}, "~Y~es", commands::yes);
  button no({15, 4, 10, 2}, "~N~o", commands::no);
  d.insert(yes);
  d.insert(no);
  d.focus(yes);
  app.ask = d;
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(screen.push(event::character(U'?')));
  ASSERT_TRUE(screen.push(event::mouse(mouse_action::press, mouse_button::left, {1, 1}))); // on "Behind": ignored
  ASSERT_TRUE(screen.push(event::key_press(key::f6)));                                     // no window switching
  ASSERT_TRUE(screen.push(event::key_press(key::tab)));
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(app.pump());
  EXPECT_TRUE(app.asked.get());
  EXPECT_EQ(app.answer.get(), commands::no);
  EXPECT_EQ(d.bounds(), (rect{15, 5, 30, 8})); // centred on the 60x19 desktop
  EXPECT_FALSE(d.owner());                     // taken off again
  EXPECT_TRUE(behind.focused());
  EXPECT_TRUE(app.running());
}

TEST(Dialog, EscapeCancelsAndEnterSendsTheDefault) {
  dialog d({0, 0, 30, 8}, "D");
  std::array<char, 8> buf{};
  input_line in({2, 2, 10, 1}, reloco::span<char>(buf.data(), buf.size()));
  d.insert(in);
  d.set_default_command(commands::ok);
  press(d, key::enter); // the input line leaves Enter alone
  EXPECT_TRUE(d.ended());
  EXPECT_EQ(d.result(), commands::ok);
  d.restart();
  press(d, key::escape);
  EXPECT_EQ(d.result(), commands::cancel);
}

TEST(Dialog, LabelsUseTheDialogsColors) {
  screen_buffer frame;
  ASSERT_TRUE(frame.resize({20, 5}));
  dialog d({0, 0, 20, 5}, "D");
  label l({2, 2, 10, 1}, "text");
  d.insert(l);
  canvas c(frame);
  d.draw(c);
  EXPECT_EQ(frame.at({3, 2}).st, default_theme.dialog_body);
}
