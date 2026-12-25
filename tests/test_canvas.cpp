// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/canvas.hpp>

#include <string>

using namespace microview;

namespace {

std::string row(const screen_buffer &b, int y) {
  std::string s;
  for (int x = 0; x < b.size().width; ++x) {
    const cell &c = b.at({x, y});
    if (c.width == 0) {
      continue;
    }
    const reloco::utf8_encoded e = reloco::encode_utf8(c.ch);
    s.append(reloco::string_view(reloco::span<const char>(e.units).subspan(0, e.length)).to_std());
  }
  return s;
}

} // namespace

TEST(Canvas, TextIsClippedToTheSubCanvas) {
  screen_buffer b;
  ASSERT_TRUE(b.resize({10, 3}));
  // A canvas lends the buffer mutably: each draws in a scope of its own, and the buffer is read after it.
  EXPECT_EQ(canvas(b).sub({2, 1, 4, 1}).text({0, 0}, "abcdefgh", {}), 8); // columns walked, even when clipped
  EXPECT_EQ(row(b, 1), "  abcd    ");
  EXPECT_EQ(row(b, 0), "          ");
  (void)canvas(b).sub({2, 1, 4, 1}).text({-2, 0}, "XYZ", {}); // starts left of the canvas
  EXPECT_EQ(row(b, 1), "  Zbcd    ");
}

TEST(Canvas, WideCharactersTakeTwoCells) {
  screen_buffer b;
  ASSERT_TRUE(b.resize({6, 1}));
  EXPECT_EQ(canvas(b).text({0, 0}, "中x", {}), 3);
  EXPECT_EQ(b.at({0, 0}).width, 2);
  EXPECT_EQ(b.at({1, 0}).width, 0);
  EXPECT_EQ(row(b, 0), "中x   ");
  (void)canvas(b).put({1, 0}, U'y', {}); // over the second half: the first half goes blank
  EXPECT_EQ(row(b, 0), " yx   ");
  (void)canvas(b).put({5, 0}, U'中', {}); // its second half would be outside: dropped
  EXPECT_EQ(row(b, 0), " yx   ");
}

TEST(Canvas, FrameAndFill) {
  screen_buffer b;
  ASSERT_TRUE(b.resize({5, 3}));
  canvas c(b);
  c.fill(c.bounds(), U'.', {});
  c.frame(c.bounds(), {}, frame_kind::double_line);
  EXPECT_EQ(row(b, 0), "╔═══╗");
  EXPECT_EQ(row(b, 1), "║...║");
  EXPECT_EQ(row(b, 2), "╚═══╝");
}

TEST(Canvas, PrintFormatsWithMicrofmt) {
  screen_buffer b;
  ASSERT_TRUE(b.resize({24, 1}));
  canvas c(b);
  const style st{color::yellow(), color::blue(), attr::bold};
  EXPECT_EQ(c.print({1, 0}, st, "{} of {}: {}", 3, 7, "żółw"), 12);
  EXPECT_EQ(row(b, 0), " 3 of 7: żółw           ");
  EXPECT_EQ(b.at({1, 0}).st, st);
}
