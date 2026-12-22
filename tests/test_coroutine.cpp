// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The coroutine layer (C++20): co_await on dialogs, popups, menus and lists.

#include <gtest/gtest.h>

#include <microview/coroutine.hpp>

#if RELOCO_HAS_COROUTINES

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/io.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dialog.hpp>
#include <microview/views/window.hpp>

#include <reloco/io/coroutine.hpp>
#include <reloco/io/manual_platform.hpp>

#include <array>
#include <coroutine>
#include <exception>
#include <utility>

using namespace microview;

namespace {

// A coroutine the test owns: starts at once, keeps its frame after it ends, and can be destroyed mid-wait.
struct owned_coro {
  struct promise_type {
    owned_coro get_return_object() noexcept {
      return owned_coro{std::coroutine_handle<promise_type>::from_promise(*this)};
    }
    std::suspend_never initial_suspend() noexcept { return {}; }
    std::suspend_always final_suspend() noexcept { return {}; }
    void return_void() noexcept {}
    void unhandled_exception() noexcept { std::terminate(); }
  };
  explicit owned_coro(std::coroutine_handle<promise_type> h) noexcept : handle(h) {}
  owned_coro(const owned_coro &) = delete;
  owned_coro &operator=(const owned_coro &) = delete;
  owned_coro(owned_coro &&o) noexcept : handle(std::exchange(o.handle, {})) {}
  owned_coro &operator=(owned_coro &&) = delete;
  ~owned_coro() { destroy(); }
  [[nodiscard]] bool finished() const noexcept { return handle.done(); }
  void destroy() noexcept {
    if (handle) {
      handle.destroy();
      handle = {};
    }
  }
  std::coroutine_handle<promise_type> handle;
};

struct screen_fixture {
  memory_backend screen{{40, 14}};
  application app{screen};
  dialog ask{{0, 0, 30, 8}, "Sure?"};
  button yes{{3, 4, 10, 2}, "~Y~es", commands::yes};

  screen_fixture() {
    ask.insert(yes);
    EXPECT_TRUE(app.start());
  }
  void press(const event &e) {
    ASSERT_TRUE(screen.push(e));
    ASSERT_TRUE(app.pump());
  }
};

owned_coro two_questions(application &app, const dialog &d, command_id &first, command_id &second) {
  first = co_await show(app, d);
  second = co_await show(app, d); // the same dialog again, once the first is off the screen
}

owned_coro wait_once(application &app, const dialog &d, command_id &out) { out = co_await show(app, d); }

owned_coro confirm(application &app, const message_box_dialog &box, command_id &out) {
  out = co_await show_message(app, box, "Quit", "Really quit?", message_buttons::yes_no);
}

owned_coro menu_flow(const view &from, reloco::span<const menu_item> items, command_id &out) {
  out = co_await show_menu(from, {1, 0}, items);
}

owned_coro list_flow(view_host &host, reloco::span<const string_view> items, std::size_t &out) {
  out = co_await pick(host, items, 12, 4, 0, {2, 2});
}

} // namespace

TEST(Coroutine, AwaitsDialogsOneAfterAnother) {
  screen_fixture f;
  command_id first = 0;
  command_id second = 0;
  owned_coro c = two_questions(f.app, f.ask, first, second);
  EXPECT_TRUE(f.ask.is_open());
  f.press(event::key_press(key::enter));
  EXPECT_EQ(first, commands::yes);
  EXPECT_TRUE(f.ask.is_open()); // asked again
  EXPECT_FALSE(c.finished());
  f.press(event::key_press(key::escape));
  EXPECT_EQ(second, commands::cancel);
  EXPECT_TRUE(c.finished());
  EXPECT_FALSE(f.ask.owner());
}

TEST(Coroutine, AwaitsAMessageBox) {
  screen_fixture f;
  message_box_dialog box;
  command_id answer = 0;
  owned_coro c = confirm(f.app, box, answer);
  EXPECT_TRUE(box.is_open());
  f.press(event::key_press(key::tab)); // Yes, then No
  f.press(event::key_press(key::enter));
  EXPECT_EQ(answer, commands::no);
  EXPECT_TRUE(c.finished());
  EXPECT_FALSE(box.is_open());
}

TEST(Coroutine, DestroyingAWaitingCoroutineClosesItsDialog) {
  screen_fixture f;
  command_id out = 0;
  owned_coro c = wait_once(f.app, f.ask, out);
  ASSERT_TRUE(f.ask.is_open());
  c.destroy();
  EXPECT_FALSE(f.ask.is_open());
  EXPECT_FALSE(f.ask.owner());
  f.press(event::key_press(key::enter)); // nothing resumes the freed frame
  EXPECT_EQ(out, 0U);
}

TEST(Coroutine, StoppingTheApplicationCancelsTheWait) {
  screen_fixture f;
  command_id out = 0;
  owned_coro c = wait_once(f.app, f.ask, out);
  f.app.stop();
  EXPECT_EQ(out, commands::cancel);
  EXPECT_TRUE(c.finished());
}

TEST(Coroutine, AwaitsMenusAndLists) {
  screen_fixture f;
  window w({0, 0, 40, 12}, "W");
  f.app.desktop().insert(w);
  static constexpr std::array<menu_item, 2> items{{{"~O~ne", 101}, {"~T~wo", 102}}};
  command_id picked = 0;
  owned_coro m = menu_flow(w, reloco::span<const menu_item>(items.data(), items.size()), picked);
  f.press(event::character(U't'));
  EXPECT_EQ(picked, 102U);
  EXPECT_TRUE(m.finished());

  // A second menu while the host's menu is busy ends at once with 0.
  command_id a = 0;
  command_id b = 1;
  owned_coro m1 = menu_flow(w, reloco::span<const menu_item>(items.data(), items.size()), a);
  owned_coro m2 = menu_flow(w, reloco::span<const menu_item>(items.data(), items.size()), b);
  EXPECT_EQ(b, 0U);
  EXPECT_TRUE(m2.finished());
  m1.destroy(); // takes the menu off the screen
  owned_coro m3 = menu_flow(w, reloco::span<const menu_item>(items.data(), items.size()), a);
  f.press(event::character(U'o'));
  EXPECT_EQ(a, 101U);

  static constexpr std::array<string_view, 3> names{{"red", "green", "blue"}};
  std::size_t index = 0;
  view_host &host = f.app;
  owned_coro l = list_flow(host, reloco::span<const string_view>(names.data(), names.size()), index);
  f.press(event::key_press(key::down));
  f.press(event::key_press(key::enter));
  EXPECT_EQ(index, 1U);
  owned_coro l2 = list_flow(host, reloco::span<const string_view>(names.data(), names.size()), index);
  f.press(event::key_press(key::escape));
  EXPECT_EQ(index, no_pick);
}

namespace {

using test_reactor = reloco::io::basic_reactor<reloco::io::manual_platform>;

reloco::task<command_id> ask_task(application &app, const dialog &d) { co_return co_await show(app, d); }

} // namespace

TEST(Coroutine, SpawnedOnAReactorBesideTheDriver) {
  test_reactor reactor;
  ASSERT_TRUE(reactor.open());
  reloco::io::manual_source rx;
  memory_backend screen({40, 14});
  application app(screen);
  io_driver<test_reactor> driver(app, reactor);
  dialog d({0, 0, 30, 8}, "Sure?");
  button yes({3, 4, 10, 2}, "~Y~es", commands::yes);
  d.insert(yes);
  ASSERT_TRUE(driver.start(&rx));
  command_id answer = 0;
  ASSERT_TRUE(reloco::io::spawn(reactor, ask_task(app, d),
                                [&answer](result<command_id> r) noexcept { answer = r.unwrap_or(0); }));
  ASSERT_TRUE(reactor.poll()); // the task starts from the reactor and shows the dialog
  EXPECT_TRUE(d.is_open());
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  rx.pulse(reloco::io::io_events::readable());
  ASSERT_TRUE(reactor.poll());
  EXPECT_EQ(answer, commands::yes);

  // A task still waiting when the application quits gets cancel, and run() can return.
  command_id late = 0;
  ASSERT_TRUE(
      reloco::io::spawn(reactor, ask_task(app, d), [&late](result<command_id> r) noexcept { late = r.unwrap_or(0); }));
  ASSERT_TRUE(reactor.poll());
  ASSERT_TRUE(screen.push(event::character(U'x', modifiers::alt)));
  rx.pulse(reloco::io::io_events::readable());
  ASSERT_TRUE(reactor.run());
  EXPECT_EQ(late, commands::cancel);
}

#else

TEST(Coroutine, NotAvailable) { GTEST_SKIP() << "no coroutine support"; }

#endif
