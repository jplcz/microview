// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/views/window.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

} // namespace

TEST(Application, RunsUntilAltX) {
  memory_backend screen({30, 8});
  application app(screen);
  window w({2, 1, 20, 5}, "Demo");
  app.desktop().insert(w);
  ASSERT_TRUE(screen.push(event::character(U'x', modifiers::alt)));
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(screen.is_open());
  EXPECT_EQ(row(screen, 1), "░░╔═[■]══ Demo ══[↑]═╗░░░░░░░░");
  EXPECT_EQ(row(screen, 7), " Alt+X Exit  F6 Next  Ctrl+W C");
  ASSERT_TRUE(app.pump());
  EXPECT_FALSE(app.running());
  app.stop();
  EXPECT_FALSE(screen.is_open());
}

TEST(Application, ResizeLaysOutAgain) {
  memory_backend screen({20, 5});
  application app(screen);
  ASSERT_TRUE(app.start());
  screen.resize({10, 3});
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(screen.frame()->size(), (extent{10, 3}));
  EXPECT_EQ(app.desktop().bounds(), (rect{0, 0, 10, 2}));
  EXPECT_EQ(app.status().bounds(), (rect{0, 2, 10, 1}));
}

TEST(Application, CommandsQuitAndF6CyclesWindows) {
  memory_backend screen({40, 12});
  application app(screen);
  window a({0, 0, 10, 5}, "A");
  window b({5, 2, 10, 5}, "B");
  app.desktop().insert(a);
  app.desktop().insert(b);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(b.focused());
  ASSERT_TRUE(screen.push(event::key_press(key::f6)));
  ASSERT_TRUE(app.pump());
  EXPECT_TRUE(a.focused());
  ASSERT_TRUE(screen.push(event::make_command(commands::quit)));
  ASSERT_TRUE(app.run()); // returns once the queued quit is handled
  EXPECT_FALSE(app.running());
}
