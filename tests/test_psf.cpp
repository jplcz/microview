// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/backends/psf_font.hpp>

#include <reloco/utf.hpp>

#include <cstdint>
#include <vector>

using namespace microview;

namespace {

void put32(std::vector<std::uint8_t> &v, std::uint32_t x) {
  for (int i = 0; i < 4; ++i) {
    v.push_back(static_cast<std::uint8_t>(x >> (8 * i)));
  }
}

void put_utf8(std::vector<std::uint8_t> &v, char32_t cp) {
  const reloco::utf8_encoded e = reloco::encode_utf8(cp);
  for (std::size_t i = 0; i < e.length; ++i) {
    v.push_back(static_cast<std::uint8_t>(e.units[i]));
  }
}

// A PSF2 font: 3 glyphs of 8x2, glyph g filled with byte g+1; a Unicode table.
std::vector<std::uint8_t> psf2_font(bool table) {
  std::vector<std::uint8_t> v;
  put32(v, 0x864AB572U);
  put32(v, 0);  // version
  put32(v, 32); // header size
  put32(v, table ? 1 : 0);
  put32(v, 3); // glyphs
  put32(v, 2); // bytes per glyph
  put32(v, 2); // height
  put32(v, 8); // width
  for (std::uint8_t g = 0; g < 3; ++g) {
    v.push_back(static_cast<std::uint8_t>(g + 1));
    v.push_back(static_cast<std::uint8_t>(g + 1));
  }
  if (table) {
    put_utf8(v, U'?'); // glyph 0
    v.push_back(0xFF);
    put_utf8(v, U'ś'); // glyph 1: ś and S, and a sequence that must be ignored
    put_utf8(v, U'S');
    v.push_back(0xFE);
    put_utf8(v, U'Z');
    put_utf8(v, U'́');
    v.push_back(0xFF);
    put_utf8(v, U'─'); // glyph 2, and S again (a duplicate)
    put_utf8(v, U'S');
    v.push_back(0xFF);
  }
  return v;
}

reloco::span<const std::uint8_t> as_bytes(const std::vector<std::uint8_t> &v RELOCO_LIFETIMEBOUND) {
  return reloco::span<const std::uint8_t>(v);
}

} // namespace

TEST(Psf, Psf2WithoutATableMapsGlyphNToCodePointN) {
  const auto bytes = psf2_font(false);
  auto font = parse_psf(as_bytes(bytes));
  ASSERT_TRUE(font);
  EXPECT_EQ(font->width, 8);
  EXPECT_EQ(font->height, 2);
  EXPECT_EQ(font->glyph_of(2), 2U);
  EXPECT_EQ(font->glyph_of(3), bitmap_font::no_glyph);
  EXPECT_EQ(psf_unicode_entries(as_bytes(bytes)), 0U);
}

TEST(Psf, Psf2UnicodeTable) {
  const auto bytes = psf2_font(true);
  auto font = parse_psf(as_bytes(bytes));
  ASSERT_TRUE(font);
  EXPECT_EQ(psf_unicode_entries(as_bytes(bytes)), 5U); // ? ś S ─ S
  std::vector<glyph_map_entry> map(5);
  auto n = build_psf_unicode_map(as_bytes(bytes), reloco::span<glyph_map_entry>(map.data(), map.size()));
  ASSERT_TRUE(n);
  EXPECT_EQ(*n, 4U); // the second S dropped
  font->map = reloco::span<const glyph_map_entry>(map.data(), *n);
  EXPECT_EQ(font->glyph_of(U'?'), 0U);
  EXPECT_EQ(font->glyph_of(U'ś'), 1U);
  EXPECT_EQ(font->glyph_of(U'─'), 2U);
  EXPECT_EQ(font->glyph_of(U'Z'), bitmap_font::no_glyph); // only in a sequence
  EXPECT_EQ(font->glyph_of(U'A'), bitmap_font::no_glyph);
  const std::uint32_t s = font->glyph_of(U'S');
  EXPECT_TRUE(s == 1U || s == 2U);
  EXPECT_TRUE(font->glyph_pixel(1, 6, 0)); // glyph 1's rows are 0x02: pixel 6 set
  EXPECT_FALSE(font->glyph_pixel(1, 7, 0));

  std::vector<glyph_map_entry> small(2);
  EXPECT_EQ(build_psf_unicode_map(as_bytes(bytes), reloco::span<glyph_map_entry>(small.data(), small.size())).error(),
            error::out_of_bounds);
}

TEST(Psf, Psf1UnicodeTable) {
  std::vector<std::uint8_t> v{0x36, 0x04, 0x02, 1}; // 256 glyphs of 8x1, with a table
  for (int g = 0; g < 256; ++g) {
    v.push_back(static_cast<std::uint8_t>(g));
  }
  auto entry = [&v](std::uint16_t u) {
    v.push_back(static_cast<std::uint8_t>(u & 0xFF));
    v.push_back(static_cast<std::uint8_t>(u >> 8));
  };
  entry(0x2591); // glyph 0: ░
  entry(0xFFFF);
  entry(0x0041); // glyph 1: A
  entry(0xFFFF);
  auto font = parse_psf(as_bytes(v));
  ASSERT_TRUE(font);
  EXPECT_EQ(font->count, 256U);
  std::vector<glyph_map_entry> map(psf_unicode_entries(as_bytes(v)));
  ASSERT_EQ(map.size(), 2U);
  auto n = build_psf_unicode_map(as_bytes(v), reloco::span<glyph_map_entry>(map.data(), map.size()));
  ASSERT_TRUE(n);
  font->map = reloco::span<const glyph_map_entry>(map.data(), *n);
  EXPECT_EQ(font->glyph_of(U'A'), 1U);
  EXPECT_EQ(font->glyph_of(U'░'), 0U);
}

TEST(Psf, RejectsOtherBytes) {
  const std::vector<std::uint8_t> junk{1, 2, 3, 4, 5};
  EXPECT_EQ(parse_psf(as_bytes(junk)).error(), error::invalid_argument);
  auto truncated = psf2_font(false);
  truncated.resize(36);
  EXPECT_EQ(parse_psf(as_bytes(truncated)).error(), error::invalid_argument);
}
