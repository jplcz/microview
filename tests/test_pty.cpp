// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// pty_process and terminal_session, with real programs (/bin/sh, cat, sleep).

#include <gtest/gtest.h>

#include <microview/pty.hpp>

#if MICROVIEW_HAS_PTY

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>
#include <reloco/rc.hpp>

#include <array>
#include <chrono>
#include <string>
#include <thread>

#include <sys/wait.h>

using namespace microview;

namespace {

std::string screen_text(const terminal_view &v) {
  std::string out;
  const auto screen = v.screen();
  const terminal_screen &s = *screen;
  for (int y = 0; y < s.size().height; ++y) {
    for (int x = 0; x < s.size().width; ++x) {
      const reloco::utf8_encoded e = reloco::encode_utf8(s.at({x, y}).ch);
      const string_view u = e.view();
      out.append(u.to_std());
    }
    out += '\n';
  }
  return out;
}

struct fixture {
  memory_backend screen{{60, 14}};
  application app{screen};
  window w{{0, 0, 60, 12}, "Shell"};
  terminal_view term{{1, 1, 50, 8}};
  // Shared with the session's handler, which the session keeps (Rust: `Rc<Cell<_>>`).
  reloco::rc<reloco::cell<int>> exit_code = reloco::try_create_rc<reloco::cell<int>>(-100).value();
  terminal_session session{term};

  fixture() {
    w.insert(term);
    app.desktop().insert(w);
    session.set_poll_interval(0); // the test pumps
    session.on_exit([code = exit_code](int code_now) noexcept { code->set(code_now); });
    EXPECT_TRUE(app.start());
    w.focus(term);
  }

  // Pumps until @p done, given the fixture to look at (pumping holds it mutably), or five seconds pass.
  template <typename F> bool pump_until(F done) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < end) {
      (void)session.pump();
      if (done(static_cast<const fixture &>(*this))) {
        return true;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
  }
  bool shows(const std::string &part) {
    return pump_until([&part](const fixture &f) { return screen_text(f.term).find(part) != std::string::npos; });
  }
};

} // namespace

TEST(Pty, ShowsOutputAndReportsTheExitCode) {
  fixture f;
  static constexpr std::array<microview::string_view, 3> argv{{"sh", "-c", "printf 'hello %s\\n' \"$TERM\"; exit 3"}};
  ASSERT_TRUE(f.session.start(argv));
  EXPECT_TRUE(f.shows("hello xterm-256color"));
  EXPECT_TRUE(f.pump_until([](const fixture &g) { return g.exit_code->get() != -100; }));
  EXPECT_EQ(f.exit_code->get(), 3);
  EXPECT_FALSE(f.session.running());
  EXPECT_FALSE(f.session.pump());
}

TEST(Pty, TypedKeysReachTheProgramAndTheSizeFollowsTheView) {
  fixture f;
  static constexpr std::array<microview::string_view, 1> argv{{"cat"}};
  ASSERT_TRUE(f.session.start(argv));
  ASSERT_TRUE(f.screen.push(event::character(U'h')));
  ASSERT_TRUE(f.screen.push(event::character(U'i')));
  ASSERT_TRUE(f.screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(f.app.pump());
  EXPECT_TRUE(f.shows("hi")); // the terminal's echo, then cat's copy on the next line
  EXPECT_TRUE(f.pump_until([](const fixture &g) {
    const std::string s = screen_text(g.term);
    const std::size_t first = s.find("hi");
    return first != std::string::npos && s.find("hi", first + 2) != std::string::npos;
  }));
  f.session.stop();
  EXPECT_FALSE(f.session.running());
  EXPECT_EQ(f.exit_code->get(), -100); // stop does not report

  terminal_session sized(f.term);
  sized.set_poll_interval(0);
  static constexpr std::array<microview::string_view, 3> stty{{"sh", "-c", "sleep 0.3; stty size"}};
  ASSERT_TRUE(sized.start(stty));
  f.term.set_bounds({1, 1, 40, 6}); // the program hears of it (SIGWINCH and the new size)
  f.term.write("");                 // the view follows its size on its next write or draw
  ASSERT_TRUE(f.app.pump());
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  bool seen = false;
  while (!seen && std::chrono::steady_clock::now() < end) {
    (void)sized.pump();
    seen = screen_text(f.term).find("6 40") != std::string::npos;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  EXPECT_TRUE(seen);
}

TEST(Pty, ASessionGoneLeavesTheViewWithoutItsHandlers) {
  fixture f;
  {
    terminal_session gone(f.term);
    gone.set_poll_interval(0);
    static constexpr std::array<microview::string_view, 1> argv{{"cat"}};
    ASSERT_TRUE(gone.start(argv));
  } // still running as it goes: its destructor takes its handlers off the view
  ASSERT_TRUE(f.screen.push(event::character(U'x'))); // typed into the view: nobody is sent it
  ASSERT_TRUE(f.screen.push(event::key_press(key::enter)));
  f.term.set_bounds({1, 1, 40, 6});
  f.term.write("");
  ASSERT_TRUE(f.app.pump());
}

TEST(Pty, RefusesAnArgumentHoldingANul) {
  pty_process p;
  static constexpr std::array<microview::string_view, 2> argv{{"sh", microview::string_view("-c\0x", 4)}};
  const result<void> r = p.start(argv, {80, 24});
  ASSERT_FALSE(r);
  EXPECT_EQ(r.error(), reloco::error::invalid_argument);
  EXPECT_FALSE(p.running());
}

TEST(Pty, StopsALongRunningProgramAndReportsAMissingOne) {
  pty_process p;
  static constexpr std::array<microview::string_view, 2> argv{{"sleep", "100"}};
  ASSERT_TRUE(p.start(argv, {80, 24}));
  EXPECT_TRUE(p.running());
  EXPECT_GE(p.descriptor(), 0);
  EXPECT_FALSE(p.start(argv, {80, 24})); // one at a time
  const auto before = std::chrono::steady_clock::now();
  p.stop();
  EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds(1));
  EXPECT_FALSE(p.running());
  EXPECT_EQ(p.descriptor(), -1);
  ASSERT_TRUE(p.exit_code());
  EXPECT_EQ(*p.exit_code(), 128 + SIGHUP);
  int status = 0;
  RELOCO_UNSAFE("status is a local the call writes once") {
    EXPECT_EQ(::waitpid(-1, &status, WNOHANG), -1); // reaped: no zombie left behind
  }

  static constexpr std::array<microview::string_view, 1> missing{{"no-such-program-microview"}};
  const result<void> r = p.start(missing, {80, 24});
  ASSERT_FALSE(r);
  EXPECT_EQ(r.error(), error::not_found);
}

#else

TEST(Pty, NotAvailable) { GTEST_SKIP() << "no pseudo-terminals on this platform"; }

#endif
