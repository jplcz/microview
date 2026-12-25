// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// terminal_view: structo's vt100_terminal drawing into a view, and the keys, pastes and clicks it sends back.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/terminal.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>

#include <string>

using namespace microview;

namespace {

// Appends what a sink writes to @p out (the sink borrows it).
void append_std(std::string &out, reloco::string_view sv) noexcept { out.append(sv.to_std()); }

std::string row(const terminal_screen &s, int y) {
  std::string out;
  for (int x = 0; x < s.size().width; ++x) {
    const char32_t ch = s.at({x, y}).ch;
    out.push_back(ch < 0x80 ? static_cast<char>(ch) : '#');
  }
  out.erase(out.find_last_not_of(' ') + 1); // none left: npos + 1 is 0
  return out;
}

struct ui {
  memory_backend screen{{40, 12}};
  application app{screen};
  window w{{0, 0, 30, 10}, "Term"};
  terminal_view term{{1, 1, 20, 6}};
  std::string sent;

  ui() {
    w.insert(term);
    app.desktop().insert(w);
    term.on_send([this](string_view bytes) noexcept { sent.append(bytes.to_std()); });
    EXPECT_TRUE(app.start());
  }
};

} // namespace

TEST(TerminalView, DrawsWhatTheProgramWrites) {
  ui u;
  u.term.write("ab\r\n\x1b[1;31mred\x1b[0m \xe4\xb8\xad!");
  const auto screen = u.term.screen();
  const terminal_screen &s = *screen;
  EXPECT_EQ(row(s, 0), "ab");
  EXPECT_EQ(s.at({0, 1}).st.fg, color::indexed(1));
  EXPECT_TRUE(has(s.at({0, 1}).st.attrs, attr::bold));
  EXPECT_EQ(s.at({4, 1}).ch, U'中');
  EXPECT_EQ(s.at({4, 1}).width, 2);
  EXPECT_EQ(s.at({5, 1}).width, 0);
  EXPECT_EQ(s.at({6, 1}).ch, U'!');
  EXPECT_EQ(s.cursor, (point{7, 1}));

  ASSERT_TRUE(u.app.pump());
  const point origin = u.term.screen_origin();
  const cell red = u.screen.frame()->at({origin.x, origin.y + 1});
  EXPECT_EQ(red.ch, U'r');
  EXPECT_EQ(red.st.fg, color::indexed(1));
  const cell plain = u.screen.frame()->at(origin);
  EXPECT_EQ(plain.st.fg, color::light_gray()); // the default colours become the view's
  EXPECT_EQ(plain.st.bg, color::black());
  EXPECT_EQ(u.screen.frame()->at({origin.x + 4, origin.y + 1}).ch, U'中');
}

TEST(TerminalView, RepliesTitleAndBell) {
  reloco::cell<int> bells{0};
  reloco::ref_cell<std::string> title{}; // before the view, whose handler sets it
  ui u;
  u.term.on_title([&title](string_view t) noexcept { title.borrow_mut()->assign(t.to_std()); });
  u.term.on_bell([&bells]() noexcept { bells.set(bells.get() + 1); });
  u.term.write("\x1b[3;5H\x1b[6n\x1b]2;hello\x07\x07");
  EXPECT_EQ(u.sent, "\x1b[3;5R");
  EXPECT_EQ(*title.borrow(), "hello");
  EXPECT_EQ(bells.get(), 1);
}

TEST(TerminalView, EncodesKeysWithTheProgramsModes) {
  ui u;
  u.term.write("");
  event e = event::character(U'x');
  u.term.handle_event(e);
  e = event::character(U'c', modifiers::ctrl);
  u.term.handle_event(e);
  e = event::key_press(key::up);
  u.term.handle_event(e);
  EXPECT_TRUE(e.empty());
  u.term.write("\x1b[?1h"); // application cursor keys
  e = event::key_press(key::up);
  u.term.handle_event(e);
  e = event::key_press(key::right, modifiers::ctrl);
  u.term.handle_event(e);
  e = event::key_press(key::f5);
  u.term.handle_event(e);
  e = event::character(U'ż', modifiers::alt);
  u.term.handle_event(e);
  EXPECT_EQ(u.sent, "x\x03\x1b[A\x1bOA\x1b[1;5C\x1b[15~\x1b\xc5\xbc");

  u.term.set_passthrough([](const event &ev) noexcept { return ev.is_key(key::f6); });
  e = event::key_press(key::f6);
  u.term.handle_event(e);
  EXPECT_FALSE(e.empty()); // left to the application
}

TEST(TerminalView, PastesAndReportsTheMouseWhenAsked) {
  ui u;
  u.app.copy_to_clipboard("ls -l");
  event e = event::make_command(commands::paste);
  u.term.handle_event(e);
  EXPECT_EQ(u.sent, "ls -l");
  u.sent.clear();
  u.term.write("\x1b[?2004h");
  e = event::make_command(commands::paste);
  u.term.handle_event(e);
  EXPECT_EQ(u.sent, "\x1b[200~ls -l\x1b[201~");

  u.sent.clear();
  e = event::mouse(mouse_action::press, mouse_button::left, {2, 3});
  u.term.handle_event(e);
  EXPECT_TRUE(e.empty()); // nobody asked: the view's own, to select text
  e = event::mouse(mouse_action::release, mouse_button::left, {2, 3});
  u.term.handle_event(e);
  EXPECT_EQ(u.sent, "");
  u.term.write("\x1b[?1002h\x1b[?1006h");
  e = event::mouse(mouse_action::press, mouse_button::left, {2, 3});
  u.term.handle_event(e);
  e = event::mouse(mouse_action::move, mouse_button::left, {3, 3});
  u.term.handle_event(e);
  e = event::mouse(mouse_action::move, mouse_button::none, {4, 3}); // no button: 1002 does not report it
  u.term.handle_event(e);
  e = event::mouse(mouse_action::release, mouse_button::left, {3, 3});
  u.term.handle_event(e);
  EXPECT_EQ(u.sent, "\x1b[<0;3;4M\x1b[<32;4;4M\x1b[<0;4;4m");
}

TEST(TerminalView, FollowsTheViewsSizeAndKeepsTheAlternateScreen) {
  reloco::cell<extent> told{}; // before the view, whose handler sets it
  ui u;
  u.term.on_resize([&told](extent s) noexcept { told.set(s); });
  u.term.write("main\x1b[?1049halt");
  EXPECT_TRUE(u.term.terminal()->alternate_screen());
  EXPECT_EQ(row(*u.term.screen(), 0), "alt");
  u.term.set_bounds({1, 1, 12, 4});
  u.term.write("");
  EXPECT_EQ(told.get(), (extent{12, 4}));
  EXPECT_EQ(u.term.screen()->size(), (extent{12, 4}));
  u.term.write("\x1b[?1049l");
  EXPECT_EQ(row(*u.term.screen(), 0), "main"); // laid out again at the new size
  u.term.write("\x1b[20;30Hz");               // clamped to the new size
  EXPECT_EQ(u.term.screen()->at({11, 3}).ch, U'z');
}

namespace {

std::string shown_row(const terminal_view &t, int y) {
  std::string out;
  for (int x = 0; x < t.size().width; ++x) {
    const char32_t ch = t.shown_cell({x, y}).ch;
    out.push_back(ch == 0 ? ' ' : (ch < 0x80 ? static_cast<char>(ch) : '#'));
  }
  out.erase(out.find_last_not_of(' ') + 1); // none left: npos + 1 is 0
  return out;
}

} // namespace

TEST(TerminalView, KeepsScrolledOffRowsAndScrollsBack) {
  ui u;
  ASSERT_TRUE(u.term.set_scrollback(5));
  for (int i = 0; i < 10; ++i) { // 6 rows on screen: lines 0..3 scroll off, then the ring keeps the last 5
    const std::string line = "line" + std::to_string(i) + (i < 9 ? "\r\n" : "");
    u.term.write(string_view(line.data(), line.size()));
  }
  EXPECT_EQ(u.term.scrollback_rows(), 4U);
  EXPECT_EQ(shown_row(u.term, 0), "line4");
  ASSERT_TRUE(run_input_script(u.app, u.screen, "key shift+pgup")); // a page back: 5 rows, of which 4 are kept
  EXPECT_EQ(u.term.scroll_offset(), 4U);
  EXPECT_EQ(shown_row(u.term, 0), "line0");
  EXPECT_EQ(shown_row(u.term, 4), "line4");
  EXPECT_TRUE(u.sent.empty()); // the program saw nothing
  u.term.write("\r\nline10");  // new output: the view stays on its rows
  EXPECT_EQ(u.term.scrollback_rows(), 5U);
  EXPECT_EQ(shown_row(u.term, 0), "line0");
  u.term.write("\r\nline11"); // the ring is full: line0 goes, and the view moves to the oldest kept
  EXPECT_EQ(shown_row(u.term, 0), "line1");
  ASSERT_TRUE(run_input_script(u.app, u.screen, "wheel down 5 5"));
  EXPECT_EQ(u.term.scroll_offset(), 2U);
  ASSERT_TRUE(run_input_script(u.app, u.screen, "type x"));
  EXPECT_EQ(u.term.scroll_offset(), 0U); // typing goes back to the live screen
  EXPECT_EQ(u.sent, "x");
  EXPECT_EQ(shown_row(u.term, 5), "line11");
  ASSERT_TRUE(run_input_script(u.app, u.screen, "key shift+home"));
  EXPECT_EQ(u.term.scroll_offset(), 5U);
  ASSERT_TRUE(run_input_script(u.app, u.screen, "key shift+end"));
  EXPECT_EQ(u.term.scroll_offset(), 0U);
  // A narrower view keeps the rows, cut to its width.
  u.term.set_bounds({1, 1, 4, 6});
  u.term.write("");
  EXPECT_EQ(u.term.scrollback_rows(), 5U);
  u.term.scroll_back(5);
  EXPECT_EQ(shown_row(u.term, 0), "line");
}

TEST(TerminalView, SelectsTextAndCopiesIt) {
  ui u;
  ASSERT_TRUE(u.term.set_scrollback(10));
  u.term.write("hello world   \r\nsecond line\r\n\xe4\xb8\xad wide");
  const point o = u.term.screen_origin();
  // Drag from "world" to "sec" (on screen coordinates for the script).
  const std::string drag = "drag " + std::to_string(o.x + 6) + " " + std::to_string(o.y) + " " +
                           std::to_string(o.x + 2) + " " + std::to_string(o.y + 1);
  ASSERT_TRUE(run_input_script(u.app, u.screen, drag));
  ASSERT_TRUE(u.term.has_selection());
  {
    const reloco::cell_ref<string_view> clip = u.app.clipboard();
    EXPECT_EQ(std::string(clip->to_std()), "world\nsec");
  }
  EXPECT_TRUE(u.sent.empty());
  // Selected cells are drawn reversed.
  const cell w = u.screen.frame()->at({o.x + 6, o.y});
  EXPECT_EQ(w.st.bg, color::light_gray());
  // A wide character and the selection's text, set directly.
  u.term.select({0, 2}, {6, 2});
  {
    std::string text;
    reloco::sink into = reloco::sink::to<&append_std>(text);
    u.term.write_selection(into);
    EXPECT_EQ(text, "\xe4\xb8\xad wide");
  }
  // The selection follows its text when it scrolls.
  u.term.select({0, 1}, {5, 1});    // "second"
  u.term.write("\r\n\r\n\r\n\r\n"); // three rows scroll off
  {
    std::string text;
    reloco::sink into = reloco::sink::to<&append_std>(text);
    u.term.write_selection(into);
    EXPECT_EQ(text, "second");
  }
  // A click without a drag clears it; Ctrl+Shift+C does nothing then.
  const std::string click = "click " + std::to_string(o.x) + " " + std::to_string(o.y);
  ASSERT_TRUE(run_input_script(u.app, u.screen, click));
  EXPECT_FALSE(u.term.has_selection());
  // With the program owning the mouse, Shift selects.
  u.term.write("\x1b[?1000h\x1b[?1006h");
  u.sent.clear();
  ASSERT_TRUE(u.screen.push(event::mouse(mouse_action::press, mouse_button::left, o, modifiers::shift)));
  ASSERT_TRUE(u.screen.push(event::mouse(mouse_action::move, mouse_button::left, {o.x + 3, o.y}, modifiers::shift)));
  ASSERT_TRUE(u.screen.push(event::mouse(mouse_action::release, mouse_button::left, {o.x + 3, o.y}, modifiers::shift)));
  ASSERT_TRUE(u.app.pump());
  EXPECT_TRUE(u.term.has_selection());
  EXPECT_TRUE(u.sent.empty());
}
