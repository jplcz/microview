// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/ansi_backend.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/io.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dialog.hpp>
#include <microview/views/window.hpp>

#include <reloco/io/manual_platform.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

using test_reactor = reloco::io::basic_reactor<reloco::io::manual_platform>;

std::string str(string_view s) { return std::string(s.data(), s.size()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

// Input that arrives like a driver's receive queue: events in the backend, then a wake-up of the wait object.
struct ui_fixture {
  test_reactor reactor;
  reloco::io::manual_source rx;
  memory_backend screen{{40, 14}};
  application app{screen};
  io_driver<test_reactor> driver{app, reactor};

  ui_fixture() { EXPECT_TRUE(reactor.open()); }

  void deliver(const event &e) {
    ASSERT_TRUE(screen.push(e));
    rx.pulse(reloco::io::io_events::readable());
    ASSERT_TRUE(reactor.poll());
  }
};

struct fake_terminal {
  std::string input;
  void write(reloco::string_view) noexcept {}
  reloco::sink sink() { return reloco::sink::to<&fake_terminal::write>(*this); }
  result<std::size_t> read(reloco::span<char> buf, int) noexcept {
    const std::size_t n = input.size() < buf.size() ? input.size() : buf.size();
    for (std::size_t i = 0; i < n; ++i) {
      buf[i] = input[i];
    }
    input.erase(0, n);
    return n;
  }
  byte_source source() { return byte_source::from<&fake_terminal::read>(*this); }
};

} // namespace

TEST(IoDriver, HandlesInputWhenItsSourceWakes) {
  ui_fixture f;
  window w({0, 0, 40, 12}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  f.app.desktop().insert(w);
  ASSERT_TRUE(f.driver.start(&f.rx));
  EXPECT_TRUE(f.screen.is_open());
  ASSERT_TRUE(f.screen.push(event::character(U'h')));
  ASSERT_TRUE(f.screen.push(event::character(U'i')));
  EXPECT_EQ(str(line.text()), ""); // nothing runs until the source wakes the reactor
  f.rx.pulse(reloco::io::io_events::readable());
  ASSERT_TRUE(f.reactor.poll());
  EXPECT_EQ(str(line.text()), "hi");
  EXPECT_EQ(f.screen.cursor(), (point{5, 2}));
}

TEST(IoDriver, RunsDialogsAndPopupsWithoutNestedLoops) {
  ui_fixture f;
  window w({0, 0, 40, 12}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  f.app.desktop().insert(w);
  ASSERT_TRUE(f.driver.start(&f.rx));
  ASSERT_TRUE(line.set_text("hello"));

  // A context menu: the right click opens it and returns; the pick comes with the next input.
  f.deliver(event::mouse(mouse_action::press, mouse_button::right, {4, 2}));
  EXPECT_EQ(str(line.selected_text()), "");
  f.deliver(event::character(U'a')); // Select all
  EXPECT_EQ(str(line.selected_text()), "hello");

  // A dialog opened from outside any handler, as a socket callback would.
  dialog d({0, 0, 30, 8}, "Sure?");
  button yes({3, 4, 10, 2}, "~Y~es", commands::yes);
  d.insert(yes);
  command_id answer = 0;
  f.app.open(d, [&answer](command_id c) noexcept { answer = c; });
  EXPECT_TRUE(d.is_open());
  f.deliver(event::key_press(key::enter));
  EXPECT_EQ(answer, commands::yes);
  EXPECT_FALSE(d.is_open());
  EXPECT_FALSE(d.owner());
}

TEST(IoDriver, QuitClosesTheBackendAndLetsTheReactorFinish) {
  ui_fixture f;
  bool quit = false;
  f.driver.on_quit([&quit]() noexcept { quit = true; });
  ASSERT_TRUE(f.driver.start(&f.rx));
  f.deliver(event::character(U'x', modifiers::alt));
  EXPECT_TRUE(quit);
  EXPECT_FALSE(f.app.running());
  EXPECT_FALSE(f.screen.is_open());
  ASSERT_TRUE(f.reactor.run()); // nothing is armed any more: returns at once
}

TEST(IoDriver, PumpsABackendWithoutASourceOnATimer) {
  ui_fixture f;
  window w({0, 0, 40, 12}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  f.app.desktop().insert(w);
  f.driver.set_pump_interval(reloco::duration::from_millis(10));
  ASSERT_TRUE(f.driver.start()); // the manual platform watches no descriptors: a timer it is
  ASSERT_TRUE(f.screen.push(event::character(U'k')));
  ASSERT_TRUE(f.reactor.run_for(reloco::duration::from_millis(25)));
  EXPECT_EQ(str(line.text()), "k");
  f.driver.stop();
  EXPECT_FALSE(f.screen.is_open());
}

namespace {

// A device that interrupts: the backend calls back when input arrives (structo's input devices, for instance).
struct interrupting_screen : ansi_backend {
  using ansi_backend::ansi_backend;
  input_notify notify{};
  bool notify_input(input_notify n) noexcept override {
    notify = std::move(n);
    return true;
  }
};

} // namespace

TEST(IoDriver, SleepsUntilTheBackendInterrupts) {
  test_reactor reactor;
  ASSERT_TRUE(reactor.open());
  fake_terminal t;
  interrupting_screen screen{t.sink(), t.source(), {40, 14}};
  application app{screen};
  io_driver<test_reactor> driver{app, reactor};
  window w({0, 0, 40, 12}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);
  driver.set_pump_interval(reloco::duration::from_millis(10));
  ASSERT_TRUE(driver.start());
  ASSERT_TRUE(screen.notify);
  t.input = "k";
  ASSERT_TRUE(reactor.run_for(reloco::duration::from_millis(25)));
  EXPECT_EQ(str(line.text()), ""); // no pump timer: nothing reads it until the interrupt
  screen.notify();
  ASSERT_TRUE(reactor.poll());
  EXPECT_EQ(str(line.text()), "k");
  driver.stop();
  EXPECT_FALSE(screen.notify); // unregistered
}

TEST(IoDriver, FlushesALoneEscapeAfterTheTimeout) {
  test_reactor reactor;
  ASSERT_TRUE(reactor.open());
  reloco::io::manual_source rx;
  fake_terminal term;
  ansi_options opts;
  opts.escape_timeout_ms = 25;
  ansi_backend screen(term.sink(), term.source(), {40, 14}, opts);
  application app(screen);
  io_driver<test_reactor> driver(app, reactor);
  dialog d({0, 0, 30, 8}, "Esc");
  command_id answer = 0;
  ASSERT_TRUE(driver.start(&rx));
  app.open(d, [&answer](command_id c) noexcept { answer = c; });
  term.input = "\x1b";
  rx.pulse(reloco::io::io_events::readable());
  ASSERT_TRUE(reactor.poll());
  EXPECT_EQ(answer, 0U); // maybe the start of a sequence: wait
  term.input = "[A";     // the rest arrives in time: an arrow key, not Escape
  rx.pulse(reloco::io::io_events::readable());
  ASSERT_TRUE(reactor.poll());
  EXPECT_EQ(answer, 0U);
  term.input = "\x1b";
  rx.pulse(reloco::io::io_events::readable());
  ASSERT_TRUE(reactor.poll());
  ASSERT_TRUE(reactor.run_for(reloco::duration::from_millis(30))); // nothing more: the timer turns it into Escape
  EXPECT_EQ(answer, commands::cancel);
  driver.stop();
}

// ---- view timers ------------------------------------------------------------------------------------------------

#include <microview/views/list.hpp>
#include <microview/views/progress.hpp>

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(buf.data(), n);
}

struct timed_screen {
  memory_backend screen{{30, 12}};
  application app{screen};
  timed_screen() { screen.set_now_ms(1000); }
  void at(std::uint64_t ms) {
    screen.set_now_ms(ms);
    ASSERT_TRUE(app.pump());
  }
  void send(const event &e) {
    ASSERT_TRUE(screen.push(e));
    ASSERT_TRUE(app.pump());
  }
};

} // namespace

TEST(ViewTimer, FiresFromTheLoopOnceOrRepeatedly) {
  timed_screen f;
  label l({0, 0, 10, 1}, "");
  f.app.desktop().insert(l);
  ASSERT_TRUE(f.app.start());
  int fired = 0;
  view_timer t(l);
  t.on_expiry([&fired]() noexcept { ++fired; });
  ASSERT_TRUE(t.start(100));
  EXPECT_EQ(f.app.next_timer_ms(), 100);
  f.at(1050);
  EXPECT_EQ(fired, 0);
  f.at(1100);
  EXPECT_EQ(fired, 1);
  EXPECT_FALSE(t.pending());
  EXPECT_EQ(f.app.next_timer_ms(), -1);

  ASSERT_TRUE(t.start(30, true));
  f.at(1130);
  f.at(1160);
  EXPECT_EQ(fired, 3);
  f.at(1400); // a long gap: one call, not eight, and the next is a period from now
  EXPECT_EQ(fired, 4);
  EXPECT_EQ(f.app.next_timer_ms(), 30);
  t.stop();
  f.at(2000);
  EXPECT_EQ(fired, 4);

  {
    view_timer gone(l);
    gone.on_expiry([&fired]() noexcept { fired += 100; });
    ASSERT_TRUE(gone.start(10));
  } // destroyed while armed: unlinked
  f.at(3000);
  EXPECT_EQ(fired, 4);
}

TEST(ViewTimer, AHandlerMayDestroyItsTimerOrReplaceItself) {
  timed_screen f;
  label l({0, 0, 10, 1}, "");
  f.app.desktop().insert(l);
  ASSERT_TRUE(f.app.start());
  int fired = 0;
  {
    reloco::optional<view_timer> t;
    t.emplace(l);
    t->on_expiry([&t, &fired]() noexcept {
      ++fired;
      t.reset(); // the timer goes while its handler runs
    });
    ASSERT_TRUE(t->start(10, true));
    f.at(1010);
    EXPECT_EQ(fired, 1);
    EXPECT_FALSE(t.has_value());
    EXPECT_EQ(f.app.next_timer_ms(), -1);
  }
  view_timer r(l);
  r.on_expiry([&r, &fired]() noexcept {
    fired += 10;
    r.on_expiry([&fired]() noexcept { fired += 100; }); // the next expiry runs this one
  });
  ASSERT_TRUE(r.start(10, true));
  f.at(1020);
  EXPECT_EQ(fired, 11);
  f.at(1030);
  EXPECT_EQ(fired, 111);
  f.at(1040); // the replacement stays
  EXPECT_EQ(fired, 211);
}

TEST(ViewTimer, NeedsAScreenAndAClock) {
  memory_backend screen({30, 10}); // the clock reads 0: no time kept
  application app(screen);
  label on({0, 0, 10, 1}, "");
  label off({0, 0, 10, 1}, "");
  app.desktop().insert(on);
  view_timer t_off(off);
  view_timer t_on(on);
  EXPECT_FALSE(t_off.start(10)); // not on a screen
  EXPECT_FALSE(t_on.start(10));  // no clock
  EXPECT_FALSE(t_on.pending());
}

TEST(ViewTimer, AnimatesABusyProgressBar) {
  timed_screen f;
  progress_bar bar({0, 0, 10, 1}); // a 2-cell block
  bar.set_busy(true);
  f.app.desktop().insert(bar);
  ASSERT_TRUE(f.app.start());
  const auto bar_row = [&f]() { return row(f.screen, 0).substr(0, 30); }; // 10 cells of 3 bytes
  EXPECT_EQ(bar_row(), "██░░░░░░░░");
  f.at(1080);
  EXPECT_EQ(bar_row(), "░██░░░░░░░");
  for (std::uint64_t ms = 1160; ms <= 1640; ms += 80) {
    f.at(ms); // to the right end ...
  }
  EXPECT_EQ(bar_row(), "░░░░░░░░██");
  f.at(1720);
  f.at(1800);
  EXPECT_EQ(bar_row(), "░░░░░░██░░"); // ... and back
  bar.set_busy(false);
  bar.set_value(50);
  f.at(1880);
  EXPECT_EQ(row(f.screen, 0).substr(0, 24), "███50%░░░░");
  EXPECT_EQ(f.app.next_timer_ms(), -1);
}

TEST(ViewTimer, ScrollBarArrowsRepeatWhileHeld) {
  timed_screen f;
  scroll_bar bar({0, 0, 1, 10});
  bar.set_params(0, 0, 70, 10);
  f.app.desktop().insert(bar);
  ASSERT_TRUE(f.app.start());
  f.send(event::mouse(mouse_action::press, mouse_button::left, {0, 9}));
  EXPECT_EQ(bar.value(), 1);
  f.at(1300);
  EXPECT_EQ(bar.value(), 1); // the pause before repeating
  f.at(1400);
  EXPECT_EQ(bar.value(), 2);
  f.at(1450);
  f.at(1500);
  EXPECT_EQ(bar.value(), 4);
  f.send(event::mouse(mouse_action::move, mouse_button::left, {0, 5})); // off the arrow: paused
  f.at(1550);
  EXPECT_EQ(bar.value(), 4);
  f.send(event::mouse(mouse_action::move, mouse_button::left, {0, 9}));
  f.at(1600);
  EXPECT_EQ(bar.value(), 5);
  f.send(event::mouse(mouse_action::release, mouse_button::left, {0, 9}));
  f.at(2000);
  EXPECT_EQ(bar.value(), 5);
}

TEST(IoDriver, RunsViewTimersFromTheReactor) {
  ui_fixture f;
  f.screen.set_now_ms(1000);
  label l({0, 0, 10, 1}, "");
  f.app.desktop().insert(l);
  int fired = 0;
  view_timer t(l);
  t.on_expiry([&fired]() noexcept { ++fired; });
  ASSERT_TRUE(f.driver.start(&f.rx));
  ASSERT_TRUE(t.start(100));
  f.driver.request_redraw(); // started outside an event: tell the driver
  ASSERT_TRUE(f.reactor.poll());
  f.screen.set_now_ms(1100);
  ASSERT_TRUE(f.reactor.run_for(reloco::duration::from_millis(150)));
  EXPECT_EQ(fired, 1);
  f.driver.stop();
}

TEST(ModalCallbacks, AHandlerMayOpenTheNextDialog) {
  memory_backend screen({40, 14});
  application app(screen);
  dialog first({0, 0, 30, 8}, "First");
  dialog second({0, 0, 30, 8}, "Second");
  ASSERT_TRUE(app.start());
  command_id inner = 0;
  app.open(first, [&app, &second, &inner](command_id c) noexcept {
    if (c == commands::cancel) {
      app.open(second, [&inner](command_id d) noexcept { inner = d; });
    }
  });
  ASSERT_TRUE(screen.push(event::key_press(key::escape))); // ends first
  ASSERT_TRUE(screen.push(event::key_press(key::escape))); // ends second
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(inner, commands::cancel);
  EXPECT_FALSE(first.is_open());
  EXPECT_FALSE(second.is_open());
}

TEST(ModalCallbacks, CloseTakesADialogOffWithoutItsHandler) {
  memory_backend screen({40, 14});
  application app(screen);
  dialog lower({0, 0, 30, 8}, "Lower");
  dialog upper({0, 0, 20, 6}, "Upper");
  ASSERT_TRUE(app.start());
  int calls = 0;
  app.open(lower, [&calls](command_id) noexcept { ++calls; });
  app.open(upper, [&calls](command_id) noexcept { calls += 10; });
  app.close(lower); // not the top one
  EXPECT_FALSE(lower.is_open());
  EXPECT_TRUE(upper.is_open());
  ASSERT_TRUE(screen.push(event::key_press(key::escape)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(calls, 10);
  EXPECT_FALSE(upper.is_open());
}
