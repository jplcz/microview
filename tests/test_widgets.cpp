// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <initializer_list>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/message_box.hpp>
#include <microview/theme.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/list.hpp>
#include <microview/views/menu.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>
#include <reloco/rc.hpp>

#include <array>
#include <string>
#include <vector>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

std::vector<std::string> wrap(string_view text, int width) {
  std::vector<std::string> out;
  for_each_wrapped_line(text, width, [&out](string_view line) noexcept { out.emplace_back(line.data(), line.size()); });
  return out;
}

// Records the commands that reach the application.
class recording_app : public application {
public:
  using application::application;
  reloco::ref_cell<std::vector<command_id>> commands_seen{};

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.kind == event_kind::command && e.command >= commands::user_commands) {
      commands_seen.borrow_mut()->push_back(e.command);
      e.clear();
      return;
    }
    application::handle_unhandled(e);
  }
};

void send(const application &app, const memory_backend &screen, const event &e) {
  ASSERT_TRUE(screen.push(e));
  ASSERT_TRUE(app.pump());
}

void click(const application &app, const memory_backend &screen, point p) {
  send(app, screen, event::mouse(mouse_action::press, mouse_button::left, p));
  send(app, screen, event::mouse(mouse_action::release, mouse_button::left, p));
}

} // namespace

TEST(Wrap, BreaksAtSpacesNewlinesAndLongWords) {
  EXPECT_EQ(wrap("hello world foo", 11), (std::vector<std::string>{"hello world", "foo"}));
  EXPECT_EQ(wrap("one\ntwo three", 20), (std::vector<std::string>{"one", "two three"}));
  EXPECT_EQ(wrap("abcdefghij", 4), (std::vector<std::string>{"abcd", "efgh", "ij"}));
  EXPECT_EQ(wrap("中文中文", 5), (std::vector<std::string>{"中文", "中文"}));
  EXPECT_EQ(wrap("", 10), (std::vector<std::string>{}));
  EXPECT_EQ(wrapped_line_count("a b c d", 3), 2);
}

TEST(Label, HotkeyAndClickFocusTheLinkedControl) {
  memory_backend screen({40, 10});
  application app(screen);
  window w({0, 0, 40, 8}, "Form");
  label name_label({2, 2, 6, 1}, "~N~ame:");
  std::array<char, 16> name_buf{};
  input_line name({9, 2, 20, 1}, reloco::span<char>(name_buf.data(), name_buf.size()));
  check_box other({2, 4, 20, 1}, "Other");
  name_label.set_link(name);
  w.insert(name_label);
  w.insert(name);
  w.insert(other);
  app.desktop().insert(w);
  w.focus(other);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(other.focused());
  send(app, screen, event::character(U'n', modifiers::alt));
  EXPECT_TRUE(name.focused());
  w.focus(other);
  click(app, screen, {3, 2});
  EXPECT_TRUE(name.focused());
}

TEST(Label, ItsLinkClearsWhenTheControlGoes) {
  label name_label({2, 2, 6, 1}, "~N~ame:");
  check_box first({2, 4, 20, 1}, "First");
  {
    check_box gone({2, 3, 20, 1}, "Gone");
    name_label.set_link(gone);
    EXPECT_EQ(name_label.names().as_ptr(), static_cast<view *>(&gone));
  }
  EXPECT_FALSE(name_label.names()); // not left naming a dead control
  name_label.set_link(first);
  EXPECT_EQ(name_label.names().as_ptr(), static_cast<view *>(&first));
  {
    label other({2, 5, 6, 1}, "~O~ther:");
    other.set_link(first);
  } // a label that goes leaves the control's links
  EXPECT_EQ(name_label.names().as_ptr(), static_cast<view *>(&first));
}

TEST(RadioButtons, KeysClicksAndHotkeys) {
  memory_backend screen({40, 10});
  application app(screen);
  window w({0, 0, 40, 8}, "Pick");
  static constexpr reloco::array<string_view, 3> items{{"~R~ed", "~G~reen", "~B~lue"}};
  radio_buttons colors({2, 2, 20, 3}, items.as_span());
  check_box other({2, 6, 20, 1}, "Other");
  w.insert(colors);
  w.insert(other);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(colors.value(), 0U);
  EXPECT_TRUE(contains(row(screen, 2), "(•) Red"));
  send(app, screen, event::character(U'b', modifiers::alt)); // from anywhere in the window
  EXPECT_EQ(colors.value(), 2U);
  EXPECT_TRUE(colors.focused());
  EXPECT_TRUE(contains(row(screen, 4), "(•) Blue"));
  EXPECT_TRUE(contains(row(screen, 2), "( ) Red"));
  send(app, screen, event::key_press(key::up));
  EXPECT_EQ(colors.value(), 1U);
  send(app, screen, event::character(U'r')); // a plain letter while focused
  EXPECT_EQ(colors.value(), 0U);
  click(app, screen, {5, 4});
  EXPECT_EQ(colors.value(), 2U);
  EXPECT_EQ(screen.cursor(), (point{4, 4}));
}

namespace {
class bar_watcher : public scroll_client {
public:
  void scrolled(const scroll_bar &bar) const noexcept override {
    const auto v = values_.borrow_mut();
    v->push_back(bar.value());
  }
  [[nodiscard]] std::vector<int> values() const {
    const auto v = values_.borrow();
    return *v;
  }

private:
  reloco::ref_cell<std::vector<int>> values_{};
};
} // namespace

TEST(ScrollBar, ArrowsTrackAndDrag) {
  memory_backend screen({20, 12});
  application app(screen);
  scroll_bar bar({0, 0, 1, 10}); // straight on the desktop: 8 cells of track
  bar_watcher watcher;
  bar.set_client(watcher);
  bar.set_params(0, 0, 70, 10);
  app.desktop().insert(bar);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(row(screen, 0).substr(0, 3), "▲");
  EXPECT_EQ(row(screen, 1).substr(0, 3), "■");
  EXPECT_EQ(row(screen, 9).substr(0, 3), "▼");
  click(app, screen, {0, 9});
  EXPECT_EQ(bar.value(), 1);
  click(app, screen, {0, 6}); // the track below the thumb: a page
  EXPECT_EQ(bar.value(), 11);
  send(app, screen, event::mouse(mouse_action::press, mouse_button::left, {0, bar.value() * 7 / 70 + 1}));
  send(app, screen, event::mouse(mouse_action::move, mouse_button::left, {0, 8})); // the last track cell
  send(app, screen, event::mouse(mouse_action::release, mouse_button::left, {0, 8}));
  EXPECT_EQ(bar.value(), 70);
  EXPECT_EQ(row(screen, 8).substr(0, 3), "■");
  EXPECT_EQ(watcher.values(), (std::vector<int>{1, 11, 70}));
  bar.set_params(500, 0, 70, 10); // clamped; not the user's doing, so no notice
  EXPECT_EQ(bar.value(), 70);
  EXPECT_EQ(watcher.values().size(), 3U);
  bar.clear_client();
}

TEST(ScrollBar, AClientGoingFirstTakesItselfOffTheBar) {
  memory_backend screen({20, 12});
  application app(screen);
  scroll_bar bar({0, 0, 1, 10});
  bar.set_params(0, 0, 70, 10);
  app.desktop().insert(bar);
  ASSERT_TRUE(app.start());
  {
    const bar_watcher watcher; // no cleanup of its own: scroll_client's destructor does it
    bar.set_client(watcher);
    click(app, screen, {0, 9});
    EXPECT_EQ(watcher.values(), (std::vector<int>{1}));
  }
  click(app, screen, {0, 9}); // no client to tell any more
  EXPECT_EQ(bar.value(), 2);
}

TEST(ListBox, MovesScrollsAndFollowsItsBar) {
  memory_backend screen({30, 12});
  recording_app app(screen);
  window w({0, 0, 30, 8}, "List");
  static constexpr reloco::array<string_view, 8> items{
      {"one", "two", "three", "four", "five", "six", "seven", "eight"}};
  list_box list({1, 1, 20, 4}, items.as_span());
  scroll_bar bar({21, 1, 1, 4});
  list.set_scroll_bar(bar);
  list.set_select_command(commands::user_commands + 5);
  w.insert(list);
  w.insert(bar);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(bar.maximum(), 7);
  EXPECT_TRUE(contains(row(screen, 1), " one"));
  send(app, screen, event::key_press(key::end));
  EXPECT_EQ(list.current(), 7U);
  EXPECT_EQ(list.top(), 4U);
  EXPECT_EQ(bar.value(), 7);
  EXPECT_TRUE(contains(row(screen, 1), " five"));
  EXPECT_TRUE(contains(row(screen, 4), " eight"));
  send(app, screen, event::key_press(key::page_up));
  EXPECT_EQ(list.current(), 4U);
  send(app, screen, event::key_press(key::home));
  EXPECT_EQ(list.current(), 0U);
  EXPECT_EQ(list.top(), 0U);
  click(app, screen, {21, 4}); // the bar's down arrow moves the list too
  EXPECT_EQ(list.current(), 1U);
  click(app, screen, {3, 3}); // the third row
  EXPECT_EQ(list.current(), 2U);
  send(app, screen, event::key_press(key::enter));
  EXPECT_EQ(*app.commands_seen.borrow(), (std::vector<command_id>{commands::user_commands + 5}));
}

TEST(ListBox, ScrollBarLinkSurvivesEitherDestructionOrder) {
  static constexpr reloco::array<string_view, 3> items{{"a", "b", "c"}};
  { // the bar goes first: the list forgets it
    list_box list({0, 0, 10, 2}, items.as_span());
    {
      scroll_bar bar({10, 0, 1, 2});
      list.set_scroll_bar(bar);
    }
    list.set_current(2); // would update the dead bar
    EXPECT_EQ(list.current(), 2U);
  }
  { // the list goes first: the bar forgets it
    scroll_bar bar({10, 0, 1, 2});
    {
      list_box list({0, 0, 10, 2}, items.as_span());
      list.set_scroll_bar(bar);
    }
    bar.set_value(1);
  }
  { // a second list takes the bar over; the first one lets go
    scroll_bar bar({10, 0, 1, 2});
    list_box first({0, 0, 10, 2}, items.as_span());
    list_box second({0, 0, 10, 2}, items.as_span());
    first.set_scroll_bar(bar);
    second.set_scroll_bar(bar);
    first.set_current(2); // must not move the bar, which follows the second list now
    EXPECT_EQ(bar.value(), 0);
    second.set_current(1);
    EXPECT_EQ(bar.value(), 1);
  }
}

namespace {
// Items that exist only while drawn.
class numbers : public list_box {
public:
  using list_box::list_box;
  std::size_t count() const noexcept override { return 1000000; }
  void draw_item(canvas &row, std::size_t index, const style &st) const noexcept override {
    (void)row.print({1, 0}, st, "#{}", index);
  }
};
} // namespace

TEST(ListBox, CustomItems) {
  memory_backend screen({30, 8});
  application app(screen);
  numbers list({0, 0, 12, 3});
  app.desktop().insert(list);
  ASSERT_TRUE(app.start());
  list.set_current(999999);
  ASSERT_TRUE(app.render());
  EXPECT_EQ(row(screen, 2).substr(0, 8), " #999999");
}

namespace {
constexpr command_id cmd_open = commands::user_commands + 1;
constexpr command_id cmd_save = commands::user_commands + 2;
constexpr command_id cmd_about = commands::user_commands + 3;
constexpr reloco::array<menu_item, 4> file_items{{
    {"~O~pen...", cmd_open, "F3"},
    {"~S~ave", cmd_save, "F2"},
    {},
    {"~C~lose", commands::close, "Ctrl+W"},
}};
constexpr reloco::array<menu_item, 2> menus{{
    {"~F~ile", 0, {}, file_items.as_span()},
    {"~A~bout", cmd_about},
}};
} // namespace

TEST(MenuBar, KeyboardOpensPicksAndCloses) {
  memory_backend screen({40, 12});
  menu_bar bar({}, menus.as_span()); // before the application, which keeps it
  recording_app app(screen);
  window w({2, 2, 20, 6}, "Doc");
  app.desktop().insert(w);
  app.set_menu_bar(bar);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(app.desktop().bounds(), (rect{0, 1, 40, 10}));
  EXPECT_EQ(row(screen, 0), "  File  About                           ");

  send(app, screen, event::key_press(key::f10));
  EXPECT_TRUE(bar.active());
  EXPECT_TRUE(contains(row(screen, 1), "┌"));
  EXPECT_TRUE(contains(row(screen, 2), "Open...    F3"));
  EXPECT_TRUE(contains(row(screen, 4), "├"));
  EXPECT_FALSE(screen.cursor_visible());
  send(app, screen, event::key_press(key::down));
  send(app, screen, event::key_press(key::enter));
  EXPECT_FALSE(bar.active());
  EXPECT_EQ(*app.commands_seen.borrow(), (std::vector<command_id>{cmd_save}));
  EXPECT_FALSE(contains(row(screen, 2), "Open")); // the pull-down is gone

  send(app, screen, event::character(U'f', modifiers::alt));
  EXPECT_EQ(bar.open_menu(), 0U);
  send(app, screen, event::character(U'o')); // an item's hotkey
  EXPECT_EQ(app.commands_seen.borrow()->at(app.commands_seen.borrow()->size() - 1), cmd_open);

  send(app, screen, event::character(U'f', modifiers::alt));
  send(app, screen, event::key_press(key::right)); // a menu with no items
  EXPECT_EQ(bar.open_menu(), 1U);
  send(app, screen, event::key_press(key::escape));
  EXPECT_FALSE(bar.active());
  send(app, screen, event::character(U'a', modifiers::alt)); // picks it at once
  EXPECT_EQ(app.commands_seen.borrow()->at(app.commands_seen.borrow()->size() - 1), cmd_about);
  EXPECT_FALSE(bar.active());

  send(app, screen, event::character(U'f', modifiers::alt));
  send(app, screen, event::character(U'c')); // Close goes to the focused window
  EXPECT_FALSE(w.owner());
}

TEST(MenuBar, Mouse) {
  memory_backend screen({40, 12});
  menu_bar bar({}, menus.as_span()); // before the application, which keeps it
  recording_app app(screen);
  app.set_menu_bar(bar);
  ASSERT_TRUE(app.start());
  // Press on the menu, drag down, release on an item.
  send(app, screen, event::mouse(mouse_action::press, mouse_button::left, {3, 0}));
  EXPECT_TRUE(bar.active());
  send(app, screen, event::mouse(mouse_action::move, mouse_button::left, {4, 3}));
  EXPECT_EQ(bar.pull_down().current(), 1U);
  send(app, screen, event::mouse(mouse_action::release, mouse_button::left, {4, 3}));
  EXPECT_EQ(*app.commands_seen.borrow(), (std::vector<command_id>{cmd_save}));
  EXPECT_FALSE(bar.active());
  // Click to open, click elsewhere to close; that click goes no further.
  click(app, screen, {3, 0});
  EXPECT_TRUE(bar.active());
  click(app, screen, {30, 8});
  EXPECT_FALSE(bar.active());
  click(app, screen, {9, 0}); // About: no items
  EXPECT_EQ(app.commands_seen.borrow()->at(app.commands_seen.borrow()->size() - 1), cmd_about);
}

TEST(MenuBar, ClicksBelowItReachTheViewDrawnThere) {
  memory_backend screen({40, 12});
  menu_bar bar({}, menus.as_span()); // before the application, which keeps it
  recording_app app(screen);
  window w({0, 0, 30, 8}, "Doc"); // on screen one row lower: the desktop starts below the menu bar
  check_box first({2, 2, 20, 1}, "First");
  check_box second({2, 3, 20, 1}, "Second");
  w.insert(first);
  w.insert(second);
  app.desktop().insert(w);
  app.set_menu_bar(bar);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(contains(row(screen, 4), "[ ] Second"));
  click(app, screen, {4, 4});
  EXPECT_TRUE(second.checked());
  EXPECT_FALSE(first.checked());
}

namespace {

// Shows a question in @p box, feeds @p keys and returns the answer (0 while it is still open).
command_id ask(const application &app, const memory_backend &screen, const message_box_dialog &box,
               string_view title RELOCO_LIFETIME_CAPTURE_BY(box), string_view text RELOCO_LIFETIME_CAPTURE_BY(box),
               message_buttons buttons, std::initializer_list<event> keys) {
  // The handler co-owns where it puts the answer, as it may outlive this call (Rust: `Rc<Cell<_>>`).
  const reloco::rc<reloco::cell<command_id>> answer = reloco::try_create_rc<reloco::cell<command_id>>(0U).value();
  box.show(app, title, text, buttons, [answer](command_id c) noexcept { answer->set(c); });
  for (const event &e : keys) {
    EXPECT_TRUE(screen.push(e));
  }
  EXPECT_TRUE(app.pump());
  return answer->get();
}

} // namespace

TEST(MessageBox, ReturnsTheButtonPressed) {
  memory_backend screen({50, 16});
  application app(screen);
  ASSERT_TRUE(app.start());
  message_box_dialog box;
  EXPECT_EQ(ask(app, screen, box, "Quit", "Save changes before quitting?", message_buttons::yes_no_cancel, {}), 0U);
  bool text = false;
  bool buttons = false;
  for (int y = 0; y < 16; ++y) {
    text = text || contains(row(screen, y), "Save changes before quitting?");
    buttons = buttons ||
              (contains(row(screen, y), "Yes") && contains(row(screen, y), "No") && contains(row(screen, y), "Cancel"));
  }
  EXPECT_TRUE(text);
  EXPECT_TRUE(buttons);
  app.close(box); // taken off without an answer
  EXPECT_FALSE(box.is_open());

  // Enter: the default, the first button.
  EXPECT_EQ(ask(app, screen, box, "Quit", "Save changes before quitting?", message_buttons::yes_no_cancel,
                {event::key_press(key::enter)}),
            commands::yes);
  for (int y = 0; y < 16; ++y) {
    EXPECT_FALSE(contains(row(screen, y), "Save changes")) << y; // once it ended, it is gone
  }
  EXPECT_EQ(ask(app, screen, box, "Quit", "Sure?", message_buttons::yes_no,
                {event::key_press(key::tab), event::key_press(key::enter)}),
            commands::no);
  EXPECT_EQ(ask(app, screen, box, "Note", "Done.", message_buttons::ok, {event::key_press(key::escape)}),
            commands::cancel);
  EXPECT_EQ(ask(app, screen, box, "Note", "A long notice that has to wrap over several lines on a narrow screen.",
                message_buttons::ok, {event::character(U'k', modifiers::alt)}),
            commands::ok);
}

TEST(MessageBox, AKeptBoxAnswersByCallbackAndShowsOnlyItsButtons) {
  reloco::cell<int> answers{0};
  reloco::cell<command_id> answer{0};
  memory_backend screen({50, 16});
  application app(screen);
  ASSERT_TRUE(app.start());
  message_box_dialog box;
  const auto record = [&answer, &answers](command_id c) noexcept {
    answer.set(c);
    answers.set(answers.get() + 1);
  };
  box.show(app, "Quit", "Save changes first?", message_buttons::yes_no, record);
  EXPECT_TRUE(box.is_open());
  ASSERT_TRUE(app.pump()); // returns at once: the answer.get() comes later
  bool yes = false;
  bool cancel = false;
  for (int y = 0; y < 16; ++y) {
    yes = yes || contains(row(screen, y), "Yes");
    cancel = cancel || contains(row(screen, y), "Cancel");
  }
  EXPECT_TRUE(yes);
  EXPECT_FALSE(cancel); // only the buttons asked for
  box.show(app, "Again", "While open", message_buttons::ok, record);
  EXPECT_EQ(answers.get(), 1); // a box already open answers.get() cancel at once and stays as it was
  EXPECT_EQ(answer.get(), commands::cancel);
  ASSERT_TRUE(screen.push(event::key_press(key::tab)));
  ASSERT_TRUE(screen.push(event::key_press(key::tab))); // past No: back to Yes, the hidden buttons skipped
  ASSERT_TRUE(screen.push(event::key_press(key::tab)));
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(answers.get(), 2);
  EXPECT_EQ(answer.get(), commands::no);
  EXPECT_FALSE(box.is_open());

  box.show(app, "Note", "Done.", message_buttons::ok_cancel, record); // the same box, laid out again
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(answer.get(), commands::ok);
}

TEST(Themes, BuiltInThemesSwitchAtRuntime) {
  ASSERT_EQ(builtin_themes.size(), 4U);
  EXPECT_EQ(std::string(builtin_themes[0].name.to_std()), "classic");
  EXPECT_EQ(builtin_themes[1].colors.desktop, theme::dark().desktop);
  for (std::size_t i = 0; i < builtin_themes.size(); ++i) {
    for (std::size_t j = i + 1; j < builtin_themes.size(); ++j) {
      EXPECT_NE(builtin_themes[i].colors.window_body, builtin_themes[j].colors.window_body) << i << " " << j;
    }
  }
  memory_backend screen({30, 8});
  application app(screen);
  window w({0, 0, 20, 6}, "W");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  const int before = screen.presents();
  app.set_theme(builtin_themes[2].colors); // high contrast
  ASSERT_TRUE(app.pump());
  EXPECT_GT(screen.presents(), before); // redrawn
  EXPECT_EQ(screen.frame()->at({5, 3}).st, theme::high_contrast().window_body);
}
