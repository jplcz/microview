// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/cell.hpp>
#include <microview/geometry.hpp>
#include <microview/style.hpp>

using namespace microview;

TEST(Geometry, Intersect) {
  constexpr rect a{0, 0, 10, 5};
  static_assert(a.intersect({5, 2, 10, 10}) == rect{5, 2, 5, 3});
  static_assert(a.intersect({20, 20, 2, 2}).empty());
  static_assert(a.contains({9, 4}) && !a.contains({10, 4}));
  static_assert(a.inset(1) == rect{1, 1, 8, 3});
  static_assert(a.inset(4).empty());
  EXPECT_EQ(a.moved({2, 3}), (rect{2, 3, 10, 5}));
}

TEST(Style, Downgrade) {
  static_assert(downgrade(color::rgb(255, 0, 0), color_depth::true_color) == color::rgb(255, 0, 0));
  static_assert(downgrade(color::rgb(255, 0, 0), color_depth::palette256) == color::indexed(196));
  static_assert(downgrade(color::rgb(255, 85, 85), color_depth::ansi16) == color::light_red());
  static_assert(downgrade(color::light_red(), color_depth::ansi8) == color::red());
  static_assert(downgrade(color::indexed(200), color_depth::mono).is_default());
  static_assert(downgrade(color::terminal_default(), color_depth::ansi8).is_default());
  static_assert(nearest_256(0x808080) == 244); // the gray ramp beats the cube
  static_assert(palette_rgb(231) == 0xFFFFFF);
  EXPECT_EQ(palette_rgb(232), 0x080808U);
}

TEST(Cell, Width) {
  static_assert(char_width(U'a') == 1);
  static_assert(char_width(U'─') == 1);
  static_assert(char_width(U'中') == 2);
  static_assert(char_width(U'́') == 0);     // combining acute
  static_assert(char_width(0x200D) == 0);  // zero width joiner
  static_assert(char_width(0x1FAE8) == 2); // an emoji the old ranges missed
  static_assert(char_width(0xAC00) == 2);  // a Hangul syllable
  EXPECT_EQ(char_width(U'\t'), 0);
}
