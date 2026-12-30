// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file psf_font.hpp
 * @brief PSF1/PSF2 console fonts (uncompressed) as a `bitmap_font`, without copying the glyphs.
 *
 * The bytes must outlive the font: a file read into memory, or an array in flash (`tools/psf2hpp.py` writes one).
 * Most console fonts order their glyphs by a code page, with a Unicode table saying which glyph shows which
 * character. To use it, give the font room for its map; nothing is allocated behind your back:
 *
 * @code
 * auto font = microview::parse_psf(bytes);                       // glyph N = code point N until a map is set
 * reloco::vector<microview::glyph_map_entry> map(alloc);
 * (void)map.try_resize(microview::psf_unicode_entries(bytes));
 * auto n = microview::build_psf_unicode_map(bytes, map.as_span()); // sorted, duplicates dropped
 * font->map = reloco::span<const microview::glyph_map_entry>(map.data(), *n);
 * @endcode
 *
 * Box drawing and blocks need no glyphs at all (see framebuffer.hpp).
 */

#include "framebuffer.hpp"

#include <reloco/int_ops.hpp>
#include <reloco/span.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

namespace detail::psf {

struct RELOCO_POINTER layout {
  bitmap_font font;
  std::size_t table{0}; ///< Where the Unicode table starts (the end of the glyphs).
  bool has_table{false};
  bool psf2{false};
};

[[nodiscard]] MICROVIEW_API result<layout>
read_layout(reloco::span<const std::uint8_t> bytes RELOCO_LIFETIMEBOUND) noexcept;

/** @brief Calls `f(code_point, glyph)` for every single-code-point entry of the font's Unicode table. */
template <typename F> void for_each_mapping(reloco::span<const std::uint8_t> bytes, const layout &l, F &&f) noexcept {
  if (!l.has_table) {
    return;
  }
  std::uint32_t glyph = 0;
  bool in_sequence = false; // after the "sequences follow" marker: combining sequences, not used
  std::size_t i = l.table;
  while (i < bytes.size() && glyph < l.font.count) {
    if (l.psf2) {
      const std::uint8_t b = bytes[i];
      if (b == 0xFF) {
        ++glyph;
        in_sequence = false;
        ++i;
        continue;
      }
      if (b == 0xFE) {
        in_sequence = true;
        ++i;
        continue;
      }
      std::size_t len = 1;
      char32_t cp = b;
      if ((b & 0xE0U) == 0xC0U) {
        len = 2;
        cp = b & 0x1FU;
      } else if ((b & 0xF0U) == 0xE0U) {
        len = 3;
        cp = b & 0x0FU;
      } else if ((b & 0xF8U) == 0xF0U) {
        len = 4;
        cp = b & 0x07U;
      }
      if (reloco::saturating_sum(i, len) > bytes.size()) {
        return;
      }
      for (std::size_t k = 1; k < len; ++k) {
        cp = (cp << 6U) | (bytes[i + k] & 0x3FU);
      }
      i += len;
      if (!in_sequence) {
        f(cp, glyph);
      }
    } else {
      if (reloco::saturating_sum(i, 2U) > bytes.size()) {
        return;
      }
      const char32_t u = char32_t{bytes[i]} | (char32_t{bytes[i + 1]} << 8U);
      i += 2;
      if (u == 0xFFFF) {
        ++glyph;
        in_sequence = false;
      } else if (u == 0xFFFE) {
        in_sequence = true;
      } else if (!in_sequence) {
        f(u, glyph);
      }
    }
  }
}

} // namespace detail::psf

/** @brief The font in @p bytes (glyph N = code point N); `invalid_argument` when they are not a whole PSF font. */
[[nodiscard]] MICROVIEW_API result<bitmap_font>
parse_psf(reloco::span<const std::uint8_t> bytes RELOCO_LIFETIMEBOUND) noexcept;

/** @brief How many entries `build_psf_unicode_map` may need for @p bytes (0: no Unicode table). */
[[nodiscard]] MICROVIEW_API std::size_t psf_unicode_entries(reloco::span<const std::uint8_t> bytes) noexcept;

/**
 * @brief Fills @p out with the font's code point to glyph map, sorted by code point with duplicates dropped, for
 * `bitmap_font::map`. Returns how many entries it used; `out_of_bounds` when @p out is smaller than
 * `psf_unicode_entries`, `invalid_argument` when @p bytes are not a PSF font.
 */
[[nodiscard]] MICROVIEW_API result<std::size_t> build_psf_unicode_map(reloco::span<const std::uint8_t> bytes,
                                                                      reloco::span<glyph_map_entry> out) noexcept;

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "psf_font.ipp"
#endif
