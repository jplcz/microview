// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Console fonts in PSF files.
//
// Input: the file.
// Checks beyond "no crash": the font's glyphs are within the file, as is what its Unicode table shows.

#include "fuzz_common.hpp"

#include <microview/backends/psf_font.hpp>

#include <vector>

namespace {

using namespace microview;
using microview_fuzz::check;

void run(reloco::span<const std::byte> data) {
  const auto bytes = microview_fuzz::octets(data);
  auto font = parse_psf(bytes);
  const std::size_t entries = psf_unicode_entries(bytes);
  check(entries <= bytes.size(), "every entry of the table takes some of the file");
  std::vector<glyph_map_entry> room(entries);
  const auto used = build_psf_unicode_map(bytes, room);
  check(font.has_value() || !used, "there is no table without a font");
  if (!font) {
    return;
  }
  const auto look = [&font] {
    for (char32_t c = 0; c < 0x3000; c += c < 0x200 ? 1 : 61) {
      if (const std::uint32_t g = font->glyph_of(c); g != bitmap_font::no_glyph) {
        microview_fuzz::touch(font->bits.subspan(g * font->glyph_bytes(), font->glyph_bytes()));
      }
    }
  };
  look();
  if (used) {
    check(*used <= entries, "the table has as many entries as it said");
    font->map = reloco::span<const glyph_map_entry>(room).first(*used);
    for (std::size_t i = 1; i < *used; ++i) {
      check(font->map[i - 1].code_point < font->map[i].code_point, "the table is sorted");
    }
    look();
  }
}

} // namespace

MICROVIEW_FUZZ_TARGET(run)
