// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Completions for an input line.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/views/autocomplete.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/window.hpp>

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

constexpr std::array<string_view, 5> fruits{"apple", "apricot", "avocado", "banana", "blueberry"};

void starting_with(string_view typed, completions &out) noexcept {
  for (const string_view f : fruits) {
    if (f.substr(0, typed.size()) == typed && !out.add(f)) {
      break;
    }
  }
}

struct fixture {
  memory_backend screen{{60, 20}};
  application app{screen};
  window w{{0, 0, 40, 12}, "Fruit"};
  std::array<char, 32> text{};
  std::array<char, 128> undo{}; // before the line, which keeps it
  input_line line{{1, 1, 20, 1}, text};
  std::array<char, 256> found_text{};
  std::array<string_view, 8> found{};
  completions storage{found_text, found};
  reloco::unique_ptr<autocomplete> names = reloco::unique_ptr<autocomplete>::try_create(line, storage).value();
  fixture() {
    line.set_undo_buffer(undo);
    names->set_source(&starting_with);
    w.insert(line);
    app.desktop().insert(w);
  }
  void send(const event &e) {
    ASSERT_TRUE(screen.push(e));
    ASSERT_TRUE(app.pump());
  }
  void type(string_view s) {
    for (const char c : s) {
      send(event::character(static_cast<char32_t>(c)));
    }
  }
};

} // namespace

TEST(Completions, KeepCopiesUntilFull) {
  std::array<char, 8> text{};
  std::array<string_view, 2> entries{};
  completions c(text, entries);
  std::string word = "abc";
  EXPECT_TRUE(c.add(word));
  word = "xyz";
  const reloco::span<const string_view> kept = c.entries();
  EXPECT_EQ(kept[0], "abc");      // a copy
  EXPECT_FALSE(c.add("toolong")); // 3 + 7 > 8
  EXPECT_TRUE(c.add("defgh"));
  EXPECT_FALSE(c.add("")); // no entries left
  EXPECT_EQ(c.entries().size(), 2U);
  c.clear();
  EXPECT_TRUE(c.empty());
}

TEST(Autocomplete, FollowsTypingAndPutsTheCompletionIn) {
  fixture f;
  ASSERT_TRUE(f.app.start());
  ASSERT_TRUE(f.app.pump());
  f.type("a");
  ASSERT_TRUE(f.names->is_open());
  EXPECT_EQ(f.names->candidates().size(), 3U);
  EXPECT_NE(row(f.screen, 2).find("apple"), std::string::npos); // under the line
  EXPECT_NE(row(f.screen, 4).find("avocado"), std::string::npos);
  // The cursor stays in the line while the list has the keys.
  EXPECT_TRUE(f.screen.cursor_visible());
  EXPECT_EQ(f.screen.cursor(), (point{f.line.screen_origin().x + 2, f.line.screen_origin().y}));

  f.type("p"); // the line still gets the typing
  EXPECT_EQ(*f.line.text(), "ap");
  EXPECT_EQ(f.names->candidates().size(), 2U);
  f.send(event::key_press(key::down));
  f.send(event::key_press(key::enter));
  EXPECT_FALSE(f.names->is_open());
  EXPECT_EQ(*f.line.text(), "apricot");
  f.send(event::character(U'z', modifiers::ctrl)); // the completion is one edit
  EXPECT_EQ(*f.line.text(), "ap");
  f.app.stop();
}

TEST(Autocomplete, ClosesWhenNothingMatchesAndOnEscape) {
  fixture f;
  ASSERT_TRUE(f.app.start());
  f.type("b");
  ASSERT_TRUE(f.names->is_open());
  f.type("x");
  EXPECT_FALSE(f.names->is_open());
  EXPECT_EQ(*f.line.text(), "bx");
  f.send(event::key_press(key::backspace)); // the line has the keys again
  EXPECT_EQ(*f.line.text(), "b");
  ASSERT_TRUE(f.names->is_open());
  f.send(event::key_press(key::escape));
  EXPECT_FALSE(f.names->is_open());
  EXPECT_EQ(*f.line.text(), "b");
  f.send(event::key_press(key::down)); // opens it without typing
  ASSERT_TRUE(f.names->is_open());
  f.send(event::key_press(key::tab));
  EXPECT_EQ(*f.line.text(), "banana");
  f.app.stop();
}

TEST(Autocomplete, OnlyOnRequestAndAfterMinimumLength) {
  fixture f;
  f.names->set_as_you_type(false);
  ASSERT_TRUE(f.app.start());
  f.type("a");
  EXPECT_FALSE(f.names->is_open());
  f.send(event::character(U' ', modifiers::ctrl));
  ASSERT_TRUE(f.names->is_open());
  f.send(event::key_press(key::escape));
  f.names->set_as_you_type(true);
  f.names->set_min_length(2);
  f.send(event::key_press(key::backspace));
  f.type("b");
  EXPECT_FALSE(f.names->is_open());
  f.type("l");
  EXPECT_TRUE(f.names->is_open());
  f.app.stop();
}

TEST(Autocomplete, EitherCanGoFirst) {
  {
    fixture f;
    ASSERT_TRUE(f.app.start());
    f.type("a");
    f.names.reset(); // closes its list and leaves the line
    EXPECT_FALSE(f.line.completion());
    f.type("p");
    EXPECT_EQ(*f.line.text(), "ap");
    f.app.stop();
  }
  std::array<char, 64> found_text{};
  std::array<string_view, 4> found{};
  completions storage(found_text, found);
  reloco::unique_ptr<autocomplete> names;
  {
    std::array<char, 8> text{};
    input_line line({0, 0, 8, 1}, text);
    names = reloco::unique_ptr<autocomplete>::try_create(line, storage).value();
    EXPECT_EQ(line.completion().as_ptr(), names.get());
  }
  EXPECT_FALSE(names->line());
  EXPECT_FALSE(names->open());
}
