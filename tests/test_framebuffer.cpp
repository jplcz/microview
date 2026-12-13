// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/backends/framebuffer.hpp>
#include <microview/canvas.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

// A 4x4 font with one glyph, 'A': a filled top row.
constexpr std::array<std::uint8_t, 4> glyph_a{0xF0, 0x00, 0x00, 0x00};

bitmap_font tiny_font() {
  bitmap_font f;
  f.width = 4;
  f.height = 4;
  f.first = U'A';
  f.count = 1;
  f.bits = reloco::span<const std::uint8_t>(glyph_a.data(), glyph_a.size());
  return f;
}

// One cell's pixels as rows of '#' and '.'.
std::string pixels_of(const framebuffer_surface &s, point cell_at) {
  std::string out;
  const std::uint32_t white = encode_pixel(s.format(), 0xFFFFFFU);
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      out += s.pixel_at(cell_at.x * 4 + x, cell_at.y * 4 + y) == white ? '#' : '.';
    }
    out += '\n';
  }
  return out;
}

} // namespace

TEST(Framebuffer, GlyphsBoxesAndOnlyChanges) {
  const bitmap_font font = tiny_font();
  framebuffer_surface s(font);
  ASSERT_TRUE(s.resize(13, 9)); // whole cells only: 3 x 2
  EXPECT_EQ(s.cells(), (extent{3, 2}));
  EXPECT_EQ(s.pixel_size(), (extent{12, 8}));

  screen_buffer frame;
  ASSERT_TRUE(frame.resize(s.cells()));
  canvas c(frame);
  const style white{color::white(), color::black(), attr::none};
  (void)c.put({0, 0}, U'A', white);
  (void)c.put({1, 0}, U'┼', white);
  (void)c.put({2, 0}, U'Z', white); // not in the font, no '?': a hollow box
  ASSERT_EQ(s.render(frame), result<bool>(true));
  EXPECT_EQ(pixels_of(s, {0, 0}), "####\n....\n....\n....\n");
  EXPECT_EQ(pixels_of(s, {1, 0}), "..#.\n..#.\n####\n..#.\n");
  EXPECT_EQ(pixels_of(s, {2, 0}), "....\n.##.\n.##.\n....\n");
  EXPECT_EQ(s.render(frame), result<bool>(false)); // nothing changed
}

TEST(Framebuffer, DoubleLineCorner) {
  // 8x8 cells so both lines of a double frame fit.
  static constexpr std::array<std::uint8_t, 8> none{};
  bitmap_font f;
  f.width = 8;
  f.height = 8;
  f.bits = reloco::span<const std::uint8_t>(none.data(), none.size());
  framebuffer_surface s(f);
  ASSERT_TRUE(s.resize(8, 8));
  screen_buffer frame;
  ASSERT_TRUE(frame.resize({1, 1}));
  canvas c(frame);
  (void)c.put({0, 0}, U'╔', {color::white(), color::black(), attr::none});
  ASSERT_TRUE(s.render(frame));
  std::string rows;
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      rows += s.pixel_at(x, y) == 0xFFFFFFU ? '#' : '.';
    }
    rows += '\n';
  }
  EXPECT_EQ(rows, "........\n"
                  "........\n"
                  "........\n"
                  "...#####\n"
                  "...#....\n"
                  "...#.###\n"
                  "...#.#..\n"
                  "...#.#..\n");
}

TEST(Framebuffer, DirtyRectanglesCoverOnlyWhatChanged) {
  const bitmap_font font = tiny_font();
  framebuffer_surface s(font);
  ASSERT_TRUE(s.resize(40, 16)); // 10 x 4 cells of 4 x 4 pixels
  screen_buffer frame;
  ASSERT_TRUE(frame.resize(s.cells()));
  ASSERT_EQ(s.render(frame), result<bool>(true)); // the first frame: everything
  ASSERT_EQ(s.dirty().size(), 1U);
  const reloco::span<const rect> first = s.dirty();
  EXPECT_EQ(first[0], (rect{0, 0, 40, 16}));

  canvas c(frame);
  const style white{color::white(), color::black(), attr::none};
  (void)c.put({1, 0}, U'A', white);
  (void)c.put({2, 0}, U'A', white);
  (void)c.put({8, 3}, U'A', white);
  ASSERT_EQ(s.render(frame), result<bool>(true));
  const reloco::span<const rect> two = s.dirty();
  ASSERT_EQ(two.size(), 2U);
  EXPECT_EQ(two[0], (rect{4, 0, 8, 4}));
  EXPECT_EQ(two[1], (rect{32, 12, 4, 4}));

  ASSERT_EQ(s.render(frame), result<bool>(false));
  EXPECT_TRUE(s.dirty().empty());

  s.draw_cursor({5, 1}); // the cursor is drawn over the frame, and taken off again by the next render
  const reloco::span<const rect> cursor = s.dirty();
  ASSERT_EQ(cursor.size(), 1U);
  EXPECT_EQ(cursor[0], (rect{20, 4, 4, 4}));
  ASSERT_EQ(s.render(frame), result<bool>(true));
  const reloco::span<const rect> undo = s.dirty();
  ASSERT_EQ(undo.size(), 1U);
  EXPECT_EQ(undo[0], (rect{20, 4, 4, 4}));
}

TEST(Framebuffer, Rgb565InBothByteOrders) {
  EXPECT_EQ(encode_pixel(pixel_format::rgb565, 0xFF0000U), 0xF800U);
  EXPECT_EQ(encode_pixel(pixel_format::rgb565, 0x00FF00U), 0x07E0U);
  EXPECT_EQ(encode_pixel(pixel_format::rgb565, 0x0000FFU), 0x001FU);
  EXPECT_EQ(encode_pixel(pixel_format::rgb565, 0x808080U), 0x8410U);
  EXPECT_EQ(encode_pixel(pixel_format::xrgb8888, 0x12345678U), 0x345678U);

  const bitmap_font font = tiny_font();
  for (const pixel_format f : {pixel_format::rgb565, pixel_format::rgb565_be}) {
    framebuffer_surface s(font, f);
    ASSERT_TRUE(s.resize(8, 4));
    EXPECT_EQ(s.pitch(), 16);
    EXPECT_EQ(s.bytes().size(), 64U);
    screen_buffer frame;
    ASSERT_TRUE(frame.resize(s.cells()));
    canvas c(frame);
    (void)c.put({0, 0}, U'A', {color::rgb(0xFF, 0, 0), color::rgb(0, 0, 0xFF), attr::none});
    ASSERT_TRUE(s.render(frame));
    EXPECT_EQ(pixels_of(s, {0, 0}), "....\n....\n....\n....\n"); // not white
    EXPECT_EQ(s.pixel_at(0, 0), 0xF800U);                        // the top row of 'A' is set: red
    EXPECT_EQ(s.pixel_at(0, 1), 0x001FU);                        // blue background
    const reloco::span<const std::uint8_t> b = s.bytes();
    if (f == pixel_format::rgb565_be) {
      EXPECT_EQ(b[0], 0xF8U);
      EXPECT_EQ(b[1], 0x00U);
    }
  }
}

TEST(Framebuffer, DrawsPicturesAsPixels) {
  const bitmap_font font = tiny_font();
  framebuffer_surface s(font);
  ASSERT_TRUE(s.resize(12, 4));
  // Two pixels over two cells: opaque red, then white at half alpha (over the black background).
  constexpr std::array<std::uint32_t, 2> px{0xFFFF0000U, 0x80FFFFFFU};
  const std::uint32_t id = s.attach_image({2, 1, reloco::span<const std::uint32_t>(px.data(), px.size())}, {2, 1});
  ASSERT_NE(id, 0U);
  screen_buffer frame;
  ASSERT_TRUE(frame.resize(s.cells()));
  frame.at({0, 0}) = image_cell({id, 0, 0});
  frame.at({1, 0}) = image_cell({id, 1, 0});
  frame.at({2, 0}) = image_cell({id + 1, 0, 0}); // not attached: blank
  ASSERT_EQ(s.render(frame), result<bool>(true));
  EXPECT_EQ(s.pixel_at(0, 0), encode_pixel(s.format(), 0xFF0000U));
  EXPECT_EQ(s.pixel_at(3, 3), encode_pixel(s.format(), 0xFF0000U));
  EXPECT_EQ(s.pixel_at(4, 0), encode_pixel(s.format(), 0x808080U));
  EXPECT_EQ(s.pixel_at(8, 0), encode_pixel(s.format(), 0x000000U));

  s.release_image(id); // its cells are drawn again, blank, though the frame is the same
  ASSERT_EQ(s.render(frame), result<bool>(true));
  EXPECT_EQ(s.pixel_at(0, 0), encode_pixel(s.format(), 0x000000U));
  EXPECT_EQ(s.attach_image({0, 0, {}}, {1, 1}), 0U); // no pixels
}
