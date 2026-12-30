// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "psf_font.hpp"

namespace microview {

namespace detail::psf {

[[nodiscard]] constexpr std::uint32_t le32(reloco::span<const std::uint8_t> b, std::size_t at) noexcept {
  return std::uint32_t{b[at]} | (std::uint32_t{b[at + 1]} << 8U) | (std::uint32_t{b[at + 2]} << 16U) |
         (std::uint32_t{b[at + 3]} << 24U);
}

MICROVIEW_INLINE result<layout> read_layout(reloco::span<const std::uint8_t> bytes) noexcept {
  layout l;
  if (bytes.size() >= 4 && bytes[0] == 0x36 && bytes[1] == 0x04) { // PSF1: 8 pixels wide
    l.font.width = 8;
    l.font.height = bytes[3];
    l.font.count = (bytes[2] & 0x01U) != 0 ? 512U : 256U;
    const std::size_t need = std::size_t{l.font.count} * to_size(l.font.height);
    if (l.font.height == 0 || bytes.size() < reloco::saturating_sum(4U, need)) {
      return reloco::unexpected(error::invalid_argument);
    }
    l.font.bits = bytes.subspan(4, need);
    l.table = 4 + need;
    l.has_table = (bytes[2] & 0x06U) != 0;
    return l;
  }
  if (bytes.size() >= 32 && le32(bytes, 0) == 0x864AB572U) { // PSF2
    const std::uint32_t header = le32(bytes, 8);
    const std::uint32_t flags = le32(bytes, 12);
    const std::uint32_t count = le32(bytes, 16);
    const std::uint32_t glyph_bytes = le32(bytes, 20);
    const std::uint32_t height = le32(bytes, 24);
    const std::uint32_t width = le32(bytes, 28);
    if (width == 0 || height == 0 || width > 64 || height > 128 || glyph_bytes != (width + 7) / 8 * height ||
        header < 32) {
      return reloco::unexpected(error::invalid_argument);
    }
    const std::size_t need = std::size_t{count} * glyph_bytes;
    if (bytes.size() < header || bytes.size() - header < need) {
      return reloco::unexpected(error::invalid_argument);
    }
    l.font.width = to_int(width); // both checked small above
    l.font.height = to_int(height);
    l.font.count = count;
    l.font.bits = bytes.subspan(header, need);
    l.table = header + need;
    l.has_table = (flags & 1U) != 0;
    l.psf2 = true;
    return l;
  }
  return reloco::unexpected(error::invalid_argument);
}

// Heap sort by code point: in place, no recursion, no allocation.
inline void sift_down(reloco::span<glyph_map_entry> a, std::size_t root, std::size_t end) noexcept {
  for (;;) {
    std::size_t child = 2 * root + 1;
    if (child >= end) {
      return;
    }
    if (child + 1 < end && a[child].code_point < a[child + 1].code_point) {
      ++child;
    }
    if (!(a[root].code_point < a[child].code_point)) {
      return;
    }
    const glyph_map_entry top = a[root];
    const glyph_map_entry below = a[child];
    a[root] = below;
    a[child] = top;
    root = child;
  }
}

inline void heap_sort(reloco::span<glyph_map_entry> a, std::size_t n) noexcept {
  for (std::size_t i = n / 2; i > 0; --i) {
    sift_down(a, i - 1, n);
  }
  for (std::size_t end = n; end > 1; --end) {
    const glyph_map_entry first = a[0];
    const glyph_map_entry last = a[end - 1];
    a[0] = last;
    a[end - 1] = first;
    sift_down(a, 0, end - 1);
  }
}

} // namespace detail::psf

MICROVIEW_INLINE result<bitmap_font> parse_psf(reloco::span<const std::uint8_t> bytes) noexcept {
  auto l = detail::psf::read_layout(bytes);
  if (!l) {
    return reloco::unexpected(l.error());
  }
  return l->font;
}

MICROVIEW_INLINE std::size_t psf_unicode_entries(reloco::span<const std::uint8_t> bytes) noexcept {
  auto l = detail::psf::read_layout(bytes);
  std::size_t n = 0;
  if (l) {
    detail::psf::for_each_mapping(bytes, *l, [&n](char32_t, std::uint32_t) noexcept { ++n; });
  }
  return n;
}

MICROVIEW_INLINE result<std::size_t> build_psf_unicode_map(reloco::span<const std::uint8_t> bytes,
                                                           reloco::span<glyph_map_entry> out) noexcept {
  auto l = detail::psf::read_layout(bytes);
  if (!l) {
    return reloco::unexpected(l.error());
  }
  std::size_t n = 0;
  bool overflow = false;
  detail::psf::for_each_mapping(bytes, *l, [&n, &out, &overflow](char32_t cp, std::uint32_t glyph) noexcept {
    if (n < out.size()) {
      out[n++] = {cp, glyph};
    } else {
      overflow = true;
    }
  });
  if (overflow) {
    return reloco::unexpected(error::out_of_bounds);
  }
  detail::psf::heap_sort(out, n);
  std::size_t kept = 0; // drop duplicates
  for (std::size_t i = 0; i < n; ++i) {
    if (kept == 0 || out[kept - 1].code_point != out[i].code_point) {
      const glyph_map_entry e = out[i];
      out[kept++] = e;
    }
  }
  return kept;
}

} // namespace microview
