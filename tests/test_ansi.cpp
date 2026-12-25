// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/ansi_backend.hpp>
#include <microview/canvas.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>

#include <array>
#include <string>
#include <vector>

using namespace microview;

namespace {

std::vector<event> decode(const std::string &bytes, bool flush = false) {
  ansi_input_decoder d;
  input_queue q;
  for (char b : bytes) {
    d.feed(b, q);
  }
  if (flush) {
    d.flush(q);
  }
  std::vector<event> out;
  event e;
  while (q.pop(e)) {
    out.push_back(e);
  }
  return out;
}

// A terminal stand-in: collects output, and serves scripted input. Shared (`&self`): the backend writes and reads
// through it while the test feeds and inspects it, as a Rust test would through a `RefCell`.
struct fake_terminal {
  reloco::ref_cell<std::string> out_{};
  reloco::ref_cell<std::string> in_{};

  void write(reloco::string_view sv) const noexcept { out_.borrow_mut()->append(sv.to_std()); }
  reloco::sink sink() const RELOCO_LIFETIMEBOUND { return reloco::sink::to<&fake_terminal::write>(*this); }
  result<std::size_t> read(reloco::span<char> buf, int) const noexcept {
    const auto input = in_.borrow_mut();
    const std::size_t n = input->size() < buf.size() ? input->size() : buf.size();
    for (std::size_t i = 0; i < n; ++i) {
      buf[i] = input->at(i);
    }
    input->erase(0, n);
    return n;
  }
  byte_source source() const RELOCO_LIFETIMEBOUND { return byte_source::from<&fake_terminal::read>(*this); }
  // What was written so far, copied.
  [[nodiscard]] std::string output() const { return *out_.borrow(); }
  void clear_output() const { out_.borrow_mut()->clear(); }
  // What was written so far, which is cleared.
  std::string take() const {
    std::string out;
    out.swap(*out_.borrow_mut());
    return out;
  }
  // Input the backend reads next.
  void feed(std::string bytes) const { *in_.borrow_mut() = std::move(bytes); }
};

// Appends what a sink writes to a shared string.
void append_to(const reloco::ref_cell<std::string> &out, reloco::string_view sv) noexcept {
  out.borrow_mut()->append(sv.to_std());
}

} // namespace

using namespace std::string_view_literals;

TEST(AnsiInput, PlainAndControlCharacters) {
  const auto ev = decode("a\r\x7f\x01\t");
  ASSERT_EQ(ev.size(), 5U);
  EXPECT_TRUE(ev.at(0).is_char(U'a'));
  EXPECT_TRUE(ev.at(1).is_key(key::enter));
  EXPECT_TRUE(ev.at(2).is_key(key::backspace));
  EXPECT_TRUE(ev.at(3).is_char(U'a', modifiers::ctrl));
  EXPECT_TRUE(ev.at(4).is_key(key::tab));
}

TEST(AnsiInput, Utf8) {
  const auto ev = decode("ż中");
  ASSERT_EQ(ev.size(), 2U);
  EXPECT_TRUE(ev.at(0).is_char(U'ż'));
  EXPECT_TRUE(ev.at(1).is_char(U'中'));
}

TEST(AnsiInput, CursorAndFunctionKeys) {
  const auto ev = decode("\x1b[A\x1bOB\x1b[1;5C\x1b[3~\x1b[5;2~\x1bOP\x1b[15~\x1b[24~\x1b[Z");
  ASSERT_EQ(ev.size(), 9U);
  EXPECT_TRUE(ev.at(0).is_key(key::up));
  EXPECT_TRUE(ev.at(1).is_key(key::down));
  EXPECT_TRUE(ev.at(2).is_key(key::right, modifiers::ctrl));
  EXPECT_TRUE(ev.at(3).is_key(key::del));
  EXPECT_TRUE(ev.at(4).is_key(key::page_up, modifiers::shift));
  EXPECT_TRUE(ev.at(5).is_key(key::f1));
  EXPECT_TRUE(ev.at(6).is_key(key::f5));
  EXPECT_TRUE(ev.at(7).is_key(key::f12));
  EXPECT_TRUE(ev.at(8).is_key(key::back_tab, modifiers::shift));
}

TEST(AnsiInput, AltAndLoneEscape) {
  const auto alt = decode("\x1bx");
  ASSERT_EQ(alt.size(), 1U);
  EXPECT_TRUE(alt.at(0).is_char(U'x', modifiers::alt));
  EXPECT_TRUE(decode("\x1b").empty()); // could still become a sequence
  const auto esc = decode("\x1b", true);
  ASSERT_EQ(esc.size(), 1U);
  EXPECT_TRUE(esc.at(0).is_key(key::escape));
}

TEST(AnsiInput, SgrMouse) {
  const auto ev = decode("\x1b[<0;10;5M\x1b[<32;11;5M\x1b[<0;11;5m\x1b[<65;1;1M\x1b[<18;2;3M");
  ASSERT_EQ(ev.size(), 5U);
  EXPECT_EQ(ev.at(0).kind, event_kind::mouse);
  EXPECT_EQ(ev.at(0).action, mouse_action::press);
  EXPECT_EQ(ev.at(0).button, mouse_button::left);
  EXPECT_EQ(ev.at(0).pos, (point{9, 4}));
  EXPECT_EQ(ev.at(1).action, mouse_action::move);
  EXPECT_EQ(ev.at(2).action, mouse_action::release);
  EXPECT_EQ(ev.at(3).button, mouse_button::wheel_down);
  EXPECT_EQ(ev.at(4).button, mouse_button::right);
  EXPECT_EQ(ev.at(4).mods, modifiers::ctrl);
}

TEST(AnsiWriter, StylesDegradeToTheTerminalsDepth) {
  fake_terminal t;
  ansi_writer w(t.sink());
  w.set_style({color::rgb(255, 0, 0), color::terminal_default(), attr::bold}, color_depth::true_color);
  w.set_style({color::rgb(255, 0, 0), color::terminal_default(), attr::bold}, color_depth::true_color); // no-op
  w.reset_style();
  w.set_style({color::rgb(255, 0, 0), color::blue(), attr::none}, color_depth::palette256);
  w.reset_style();
  w.set_style({color::rgb(255, 85, 85), color::blue(), attr::underline}, color_depth::ansi16);
  w.flush();
  EXPECT_EQ(t.output(), "\x1b[0;1;38;2;255;0;0m\x1b[0;38;5;196;44m\x1b[0;4;91;44m");
}

TEST(AnsiWriter, AsciiFallbacks) {
  fake_terminal t;
  ansi_writer w(t.sink());
  for (char32_t c : {U'┌', U'─', U'║', U'░', U'中', U'é'}) {
    w.character(c, false);
  }
  w.flush();
  EXPECT_EQ(t.output(), "+-|#? ?");
}

TEST(AnsiBackend, PresentSendsOnlyChanges) {
  fake_terminal t;
  ansi_options o;
  o.mouse = false;
  o.alternate_screen = false;
  ansi_backend b(t.sink(), t.source(), {4, 2}, o);
  ASSERT_TRUE(b.open());
  screen_buffer frame;
  ASSERT_TRUE(frame.resize({4, 2}));
  (void)canvas(frame).text({0, 0}, "ab", {});
  ASSERT_TRUE(b.present(frame, reloco::nullopt));
  t.clear_output();
  (void)canvas(frame).text({1, 1}, "Z", {});
  ASSERT_TRUE(b.present(frame, reloco::nullopt));
  EXPECT_EQ(t.output(), "\x1b[?2026h\x1b[?25l\x1b[2;2HZ\x1b[?2026l"); // synchronized: shown whole
  t.clear_output();
  ASSERT_TRUE(b.present(frame, reloco::nullopt));
  EXPECT_EQ(t.output(), "\x1b[?2026h\x1b[?25l\x1b[?2026l"); // nothing changed
  b.close();
}

TEST(AnsiBackend, WritesHyperlinks) {
  fake_terminal t;
  ansi_options o;
  o.mouse = false;
  o.alternate_screen = false;
  o.synchronized_output = false;
  o.hyperlinks = true;
  ansi_backend b(t.sink(), t.source(), {8, 1}, o);
  ASSERT_TRUE(b.open());
  link_table links;
  screen_buffer frame;
  ASSERT_TRUE(frame.resize({8, 1}));
  {
    canvas c = canvas(frame).with_links(links);
    (void)c.linked("https://a.example/x y\x1b").text({1, 0}, "ab", {});
    (void)c.text({3, 0}, "c", {});
  }
  t.clear_output();
  ASSERT_TRUE(b.present(frame, links));
  // Spaces and controls go percent-encoded: an ESC in the address must not end the sequence.
  EXPECT_NE(t.output().find("\x1b]8;id=mv1;https://a.example/x%20y%1B\x1b\\ab\x1b]8;;\x1b\\c"), std::string::npos)
      << t.output();
  EXPECT_EQ(t.output().rfind("\x1b]8;;\x1b\\"), t.output().find("\x1b]8;;\x1b\\")); // closed once, before "c"

  // A link that ends the frame is closed.
  (void)canvas(frame).with_links(links).linked("https://a.example/x y\x1b").text({5, 0}, "d", {});
  t.clear_output();
  ASSERT_TRUE(b.present(frame, links));
  EXPECT_NE(t.output().find("\x1b]8;id=mv1;https://a.example/x%20y%1B\x1b\\d\x1b]8;;\x1b\\"), std::string::npos)
      << t.output();
  b.close();

  fake_terminal plain; // off: the text alone
  o.hyperlinks = false;
  ansi_backend p(plain.sink(), plain.source(), {8, 1}, o);
  ASSERT_TRUE(p.open());
  ASSERT_TRUE(p.present(frame, links));
  EXPECT_EQ(plain.output().find("\x1b]8"), std::string::npos);
  p.close();
}

TEST(AnsiBackend, PollEventDecodesInput) {
  fake_terminal t;
  ansi_backend b(t.sink(), t.source(), {80, 24});
  t.feed("q\x1b[B");
  event e;
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_TRUE(e.is_char(U'q'));
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_TRUE(e.is_key(key::down));
  EXPECT_EQ(b.poll_event(e, 0), result<bool>(false));
  t.feed("\x1b"); // a lone ESC: a zero timeout leaves it waiting for the rest of a sequence
  EXPECT_EQ(b.poll_event(e, 0), result<bool>(false));
  ASSERT_EQ(b.poll_event(e, 25), result<bool>(true)); // a poll that waits makes it the Escape key once input is quiet
  EXPECT_TRUE(e.is_key(key::escape));
  t.feed("\x1b");
  EXPECT_EQ(b.poll_event(e, 0), result<bool>(false));
  b.expire_pending_input(); // as a reactor's timer does
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_TRUE(e.is_key(key::escape));
  b.set_size({100, 30});
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.kind, event_kind::resize);
  EXPECT_EQ(e.size, (extent{100, 30}));
}

TEST(AnsiInput, CursorReportsOnlyWhenExpected) {
  ansi_input_decoder d;
  input_queue q;
  point at;
  for (const char c : string_view("\x1b[1;2R")) { // Shift+F3
    d.feed(c, q);
  }
  event e;
  ASSERT_TRUE(q.pop(e));
  EXPECT_TRUE(e.is_key(key::f3, modifiers::shift));
  d.expect_cursor_report();
  for (const char c : string_view("\x1b[1;2R\x1b[24;80R")) { // a key with row 1 even now, then the report
    d.feed(c, q);
  }
  ASSERT_TRUE(q.pop(e));
  EXPECT_TRUE(e.is_key(key::f3, modifiers::shift));
  EXPECT_FALSE(q.pop(e));
  ASSERT_TRUE(d.take_cursor_report(at));
  EXPECT_EQ(at, (point{80, 24}));
  EXPECT_FALSE(d.take_cursor_report(at));
}

TEST(AnsiBackend, QueriesTheSizeOverASerialLine) {
  fake_terminal t;
  ansi_options o;
  o.mouse = false;
  o.alternate_screen = false;
  o.query_size = true;
  ansi_backend b(t.sink(), t.source(), {80, 24}, o);
  ASSERT_TRUE(b.open());
  EXPECT_NE(t.output().find("\x1b"
                            "7\x1b[999;999H\x1b[6n\x1b"
                            "8"),
            std::string::npos);
  screen_buffer frame;
  ASSERT_TRUE(frame.resize({80, 24}));
  ASSERT_TRUE(b.present(frame, reloco::nullopt));

  t.feed("\x1b[43;132Rk"); // the terminal answers, then a key
  event e;
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.kind, event_kind::resize);
  EXPECT_EQ(e.size, (extent{132, 43}));
  EXPECT_EQ(b.size(), (extent{132, 43}));
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_TRUE(e.is_char(U'k'));

  t.clear_output();
  ASSERT_TRUE(frame.resize({132, 43}));
  ASSERT_TRUE(b.present(frame, reloco::nullopt)); // the old frame may have wrapped: the screen is cleared first
  EXPECT_EQ(t.output().rfind("\x1b[?2026h\x1b[?25l\x1b[0m\x1b[2J", 0), 0U);

  t.clear_output();
  b.refresh_size(); // SIGWINCH reached the program: ask again
  EXPECT_NE(t.output().find("\x1b[6n"), std::string::npos);
  b.close();
}

TEST(AnsiBackend, RefreshSizeAsksOnlyWhenQueryingTheSize) {
  fake_terminal t;
  ansi_options o;
  o.mouse = false;
  o.alternate_screen = false;
  ansi_backend b(t.sink(), t.source(), {80, 24}, o);
  ASSERT_TRUE(b.open());
  t.clear_output();
  b.refresh_size();
  EXPECT_EQ(t.output().find("\x1b[6n"), std::string::npos);
  b.close();
}

TEST(AnsiInput, KittyKeysFocusAndPaste) {
  const auto keys = decode("\x1b[27u\x1b[97;5u\x1b[97;2u\x1b[120;3u\x1b[9;2u\x1b[13u\x1b[57401u\x1b[57441u");
  ASSERT_EQ(keys.size(), 7U); // the last is a modifier key alone: nothing
  EXPECT_TRUE(keys.at(0).is_key(key::escape));
  EXPECT_TRUE(keys.at(1).is_char(U'a', modifiers::ctrl));
  EXPECT_TRUE(keys.at(2).is_char(U'A'));
  EXPECT_TRUE(keys.at(3).is_char(U'x', modifiers::alt));
  EXPECT_TRUE(keys.at(4).is_key(key::back_tab, modifiers::shift));
  EXPECT_TRUE(keys.at(5).is_key(key::enter));
  EXPECT_TRUE(keys.at(6).is_char(U'2'));

  const auto focus = decode("\x1b[I\x1b[O");
  ASSERT_EQ(focus.size(), 2U);
  EXPECT_EQ(focus.at(0).kind, event_kind::focus);
  EXPECT_TRUE(focus.at(0).gained);
  EXPECT_FALSE(focus.at(1).gained);

  ansi_input_decoder d;
  input_queue q;
  for (const char c : std::string("\x1b[200~line 1\r\x1b[2 \x1b[A\x1b[201~x")) {
    d.feed(c, q);
  }
  ASSERT_TRUE(d.take_paste());
  EXPECT_EQ(std::string(d.text().to_std()), "line 1\r\x1b[2 \x1b[A"); // kept as text, not keys
  EXPECT_FALSE(d.take_paste());
  event e;
  ASSERT_TRUE(q.pop(e));
  EXPECT_TRUE(e.is_char(U'x')); // typing resumes after the paste
  EXPECT_FALSE(q.pop(e));
}

TEST(AnsiInput, Osc52Replies) {
  ansi_input_decoder d;
  input_queue q;
  for (const char c : std::string("\x1b]52;c;aGVsbG8gd29ybGQ=\x07")) { // "hello world", ended by BEL
    d.feed(c, q);
  }
  ASSERT_TRUE(d.take_clipboard());
  EXPECT_EQ(std::string(d.text().to_std()), "hello world");
  for (const char c : std::string("\x1b]52;c;xYw=\x1b\\")) { // ended by ST
    d.feed(c, q);
  }
  ASSERT_TRUE(d.take_clipboard());
  EXPECT_EQ(std::string(d.text().to_std()), "\xc5\x8c");
  for (const char c : std::string("\x1b]52;c;?\x07\x1b]0;title\x07")) { // a query echoed, another OSC: ignored
    d.feed(c, q);
  }
  EXPECT_FALSE(d.take_clipboard());
  EXPECT_TRUE(q.empty());
}

TEST(AnsiBackend, PasteReachesTheFocusedEditorAndModesAreSwitched) {
  fake_terminal t;
  ansi_options o;
  o.focus_events = true;
  o.kitty_keyboard = true;
  o.osc52_read = true;
  ansi_backend b(t.sink(), t.source(), {40, 10}, o);
  ASSERT_TRUE(b.open());
  for (const std::string_view mode : {"\x1b[?2004h"sv, "\x1b[?1004h"sv, "\x1b[>1u"sv, "\x1b]52;c;?\x1b\\"sv}) {
    EXPECT_NE(t.output().find(mode), std::string::npos) << mode;
  }
  t.feed("\x1b]52;c;Y29waWVk\x07"); // "copied", from another program
  event e;
  EXPECT_EQ(b.poll_event(e, 0), result<bool>(false));
  const reloco::ref_cell<std::string> got{};
  const reloco::sink into = reloco::sink::to<&append_to>(got);
  ASSERT_TRUE(b.read_clipboard(into));
  EXPECT_EQ(*got.borrow(), "copied");

  t.feed("\x1b[200~pasted\x1b[201~");
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_TRUE(e.is_command(commands::paste));
  got.borrow_mut()->clear();
  ASSERT_TRUE(b.read_clipboard(into));
  EXPECT_EQ(*got.borrow(), "pasted");
  b.set_clipboard("ours"); // the program's own copy is newer: the terminal's is no longer offered
  EXPECT_FALSE(b.read_clipboard(into));

  t.clear_output();
  t.feed("\x1b[I");
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.kind, event_kind::focus);
  EXPECT_NE(t.output().find("\x1b]52;c;?"), std::string::npos); // asked again on focus-in

  t.clear_output();
  b.close();
  for (const std::string_view mode : {"\x1b[?2004l"sv, "\x1b[?1004l"sv, "\x1b[<u"sv}) {
    EXPECT_NE(t.output().find(mode), std::string::npos) << mode;
  }
}

TEST(Application, BracketedPasteGoesIntoTheInputLine) {
  fake_terminal t;
  ansi_backend b(t.sink(), t.source(), {40, 12});
  application app(b);
  window w({0, 0, 30, 8}, "W");
  std::array<char, 32> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  t.feed("ab\x1b[200~xyz\x1b[201~c");
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(std::string(line.text()->to_std()), "abxyzc");
}

namespace {

// A frame of @p size with @p ch in its first cell.
screen_buffer frame_with(extent size, char32_t ch) {
  screen_buffer f;
  EXPECT_TRUE(f.resize(size));
  f.at({0, 0}) = cell{ch, style{}, 1};
  return f;
}

bool has(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

} // namespace

TEST(AnsiInline, TakesRowsFromTheCursorDown) {
  fake_terminal t;
  ansi_options o;
  o.inline_rows = 3;
  ansi_backend b(t.sink(), t.source(), {20, 10}, o);
  EXPECT_EQ(b.size(), (extent{20, 3}));
  ASSERT_TRUE(b.open());
  EXPECT_TRUE(has(t.output(), "\r\n\n\r\x1b[6n")) << t.output(); // room for 3 rows, then where are they?
  EXPECT_FALSE(has(t.output(), "\x1b[?1049h"));
  EXPECT_FALSE(has(t.output(), "\x1b[2J"));

  t.clear_output();
  ASSERT_TRUE(b.present(frame_with(b.size(), U'A'), reloco::nullopt)); // before the answer: the bottom rows
  EXPECT_TRUE(has(t.output(), "\x1b[8;1H\x1b[2K")) << t.output();
  EXPECT_TRUE(has(t.output(), "\x1b[8;1H\x1b[0mA")) << t.output();
  EXPECT_FALSE(has(t.output(), "\x1b[2J"));

  t.feed("\x1b[5;1R"); // the cursor, on the last of the rows, is on line 5: they are lines 3 to 5
  event e;
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(false));
  EXPECT_TRUE(b.take_redraw()); // the application draws everything again, there
  EXPECT_FALSE(b.take_redraw());
  t.clear_output();
  ASSERT_TRUE(b.present(frame_with(b.size(), U'B'), reloco::nullopt));
  EXPECT_TRUE(has(t.output(), "\x1b[10;1H\x1b[2K")) << t.output(); // where it drew before, erased
  EXPECT_TRUE(has(t.output(), "\x1b[3;1H\x1b[2K")) << t.output();
  EXPECT_TRUE(has(t.output(), "\x1b[3;1H\x1b[0mB")) << t.output();

  t.feed("\x1b[<0;3;4M\x1b[<0;3;1M"); // clicks on line 4 (the program's row 1) and on line 1 (not its)
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  ASSERT_EQ(e.kind, event_kind::mouse);
  EXPECT_EQ(e.pos, (point{2, 1}));
  EXPECT_EQ(b.poll_event(e, 0), result<bool>(false));

  t.clear_output();
  b.close(); // the last frame stays; the cursor goes below it
  EXPECT_TRUE(has(t.output(), "\x1b[5;1H\r\n")) << t.output();
  EXPECT_FALSE(has(t.output(), "\x1b[?1049l"));
}

TEST(AnsiInline, ErasesOnCloseAndAsksAgainAfterAResize) {
  fake_terminal t;
  ansi_options o;
  o.inline_rows = 4;
  o.inline_erase = true;
  ansi_backend b(t.sink(), t.source(), {20, 3}, o); // more rows than the terminal has: all of them
  EXPECT_EQ(b.size(), (extent{20, 3}));
  ASSERT_TRUE(b.open());
  t.feed("\x1b[3;1R"); // row 1 is a report, not Shift+F3, at column 1
  event e;
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(false));
  ASSERT_TRUE(b.present(frame_with(b.size(), U'A'), reloco::nullopt));

  t.clear_output();
  b.set_size({30, 8});
  EXPECT_EQ(b.size(), (extent{30, 4}));
  EXPECT_TRUE(has(t.output(), "\r\x1b[6n")); // where are the rows now?
  ASSERT_EQ(b.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.kind, event_kind::resize);
  EXPECT_EQ(e.size, (extent{30, 4}));

  t.clear_output();
  b.close();
  EXPECT_TRUE(has(t.output(), "\x1b[1;1H\x1b[2K\x1b[2;1H\x1b[2K")) << t.output();
  EXPECT_TRUE(t.output().size() >= 6 && t.output().compare(t.output().size() - 6, 6, "\x1b[1;1H") == 0) << t.output();
}

TEST(AnsiInline, ShiftF3IsStillAKey) {
  ansi_input_decoder d;
  input_queue q;
  d.expect_cursor_report();
  for (const char c : std::string("\x1b[1;2R")) {
    d.feed(c, q);
  }
  event e;
  ASSERT_TRUE(q.pop(e));
  EXPECT_TRUE(e.is_key(key::f3, modifiers::shift));
}
