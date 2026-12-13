// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file framebuffer.hpp
 * @brief Draws cells into pixels: for LCDs and framebuffers without a terminal, and for the SDL backends.
 *
 * Pixels are 32-bit 0x00RRGGBB (`xrgb8888`), or 16-bit RGB565 for small LCDs, in the CPU's byte order (`rgb565`) or
 * high byte first as SPI panels take it (`rgb565_be`). After each `framebuffer_surface::render`, `dirty()` says which
 * pixel rectangles changed, so a display driver uploads only those. Without RAM for a whole screen of pixels, render
 * one cell at a time instead: `for_each_change` over two `screen_buffer`s, `render_cell` into a one-cell
 * `pixel_buffer`, and send that.
 *
 * A cell is `font.width` x `font.height` pixels (twice as wide for wide characters). Characters come from a
 * `bitmap_font` you supply (`tools/psf2hpp.py` turns a PSF console font into one, `structo_font_data` a structo font
 * with a Unicode table); box-drawing lines (U+2500-256C)
 * and block/shade characters (U+2580-2593, U+25A0) are drawn without the font, so frames look right even with an
 * ASCII-only font. Anything else missing shows as the font's '?' or a hollow box.
 */

#include "../damage.hpp"
#include "../pixmap.hpp"
#include "../screen.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief One code point of a font's Unicode map and the glyph that shows it. */
struct RELOCO_COPYABLE glyph_map_entry {
  char32_t code_point{};
  std::uint32_t glyph{};
};

/**
 * @brief A monospaced bitmap font: `count` glyphs, each `height` rows of `(width + 7) / 8` bytes, most significant
 * bit leftmost. Without a `map`, glyph N shows code point `first + N`; with one (sorted by code point, as
 * `build_psf_unicode_map` makes it), the map decides.
 */
struct RELOCO_POINTER RELOCO_COPYABLE bitmap_font {
  int width{8};
  int height{16};
  char32_t first{0};
  std::uint32_t count{0};
  reloco::span<const std::uint8_t> bits{};
  reloco::span<const glyph_map_entry> map{};

  static constexpr std::uint32_t no_glyph = ~std::uint32_t{0};

  [[nodiscard]] constexpr int row_bytes() const noexcept { return (width + 7) / 8; }
  [[nodiscard]] constexpr std::size_t glyph_bytes() const noexcept { return to_size(row_bytes()) * to_size(height); }

  /** @brief The glyph showing @p cp, or `no_glyph`. */
  [[nodiscard]] constexpr std::uint32_t glyph_of(char32_t cp) const noexcept {
    std::uint32_t g = no_glyph;
    if (!map.empty()) {
      std::size_t lo = 0;
      std::size_t hi = map.size();
      while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (map[mid].code_point < cp) {
          lo = mid + 1;
        } else {
          hi = mid;
        }
      }
      if (lo < map.size() && map[lo].code_point == cp) {
        g = map[lo].glyph;
      }
    } else if (cp >= first && cp - first < count) {
      g = static_cast<std::uint32_t>(cp - first);
    }
    return g != no_glyph && (std::size_t{g} + 1) * glyph_bytes() <= bits.size() ? g : no_glyph;
  }

  [[nodiscard]] constexpr bool has(char32_t cp) const noexcept { return glyph_of(cp) != no_glyph; }

  /** @brief Whether pixel (@p x, @p y) of glyph @p g (from `glyph_of`) is set. */
  [[nodiscard]] constexpr bool glyph_pixel(std::uint32_t g, int x, int y) const noexcept {
    const std::size_t byte = std::size_t{g} * glyph_bytes() + to_size(y * row_bytes() + x / 8);
    return (bits[byte] & (0x80U >> static_cast<unsigned>(x & 7))) != 0;
  }
};

enum class pixel_format : std::uint8_t {
  xrgb8888,  ///< 32 bits, 0x00RRGGBB, in the CPU's byte order.
  rgb565,    ///< 16 bits, RRRRRGGG GGGBBBBB, in the CPU's byte order.
  rgb565_be, ///< 16 bits, RGB565 with the high byte first.
};

[[nodiscard]] constexpr int bytes_per_pixel(pixel_format f) noexcept { return f == pixel_format::xrgb8888 ? 4 : 2; }

/** @brief 0x00RRGGBB @p rgb as a pixel value of format @p f (the bytes' order aside). */
[[nodiscard]] constexpr std::uint32_t encode_pixel(pixel_format f, std::uint32_t rgb) noexcept {
  if (f == pixel_format::xrgb8888) {
    return rgb & 0xFFFFFFU;
  }
  return ((rgb >> 8U) & 0xF800U) | ((rgb >> 5U) & 0x07E0U) | ((rgb >> 3U) & 0x001FU);
}

/** @brief Pixels of one format; `pitch` is the distance between rows, in bytes. */
struct RELOCO_POINTER RELOCO_COPYABLE pixel_buffer {
  reloco::span<std::uint8_t> bytes{};
  int width{0};
  int height{0};
  int pitch{0};
  pixel_format format{pixel_format::xrgb8888};
};

struct RELOCO_COPYABLE framebuffer_colors {
  std::uint32_t default_fg{0xAAAAAA};
  std::uint32_t default_bg{0x000000};
};

/**
 * @brief Pixels for a whole screen plus the previous frame, so each `render` draws only what changed. What an LCD
 * driver or a window backend keeps: render, then copy the `dirty()` parts of `bytes()` to the display.
 *
 * @code
 * if (auto changed = surface.render(frame); changed && *changed) {
 *   for (const microview::rect &r : surface.dirty()) {
 *     lcd_write(r, surface.bytes(), surface.pitch()); // your driver
 *   }
 * }
 * @endcode
 *
 * Pictures (`image_view`) are drawn as pixels: a backend on a surface reports `graphics_protocol::pixels` and
 * passes `attach_image` and `release_image` on; the image cells of a frame are then drawn from the picture, scaled
 * to the cells it covers, its alpha over the default background.
 */
class RELOCO_POINTER MICROVIEW_API framebuffer_surface {
public:
  /** @brief The dirty rectangles kept; past this many, they merge. */
  static constexpr std::size_t max_dirty = 4;
  /** @brief The pictures kept; attaching one more puts the oldest away. */
  static constexpr std::size_t max_images = 16;

  explicit framebuffer_surface(const bitmap_font &font RELOCO_LIFETIMEBOUND,
                               pixel_format format = pixel_format::xrgb8888,
                               reloco::allocator_ref alloc = reloco::default_allocator()) noexcept
      : font_(&font), format_(format), bytes_(alloc), previous_(alloc) {}

  /** @brief Resizes to @p width x @p height pixels (whole cells only); everything is drawn again next time. */
  [[nodiscard]] result<void> resize(int width, int height) noexcept;

  /** @brief The screen size in cells. */
  [[nodiscard]] extent cells() const noexcept { return cells_; }
  /** @brief The size in pixels (whole cells). */
  [[nodiscard]] extent pixel_size() const noexcept { return pixel_size_; }
  [[nodiscard]] pixel_format format() const noexcept { return format_; }
  /** @brief Bytes from one row of `bytes()` to the next. */
  [[nodiscard]] int pitch() const noexcept { return pixel_size_.width * bytes_per_pixel(format_); }
  // NOLINTNEXTLINE(reloco-lifetime-annotations, reloco-ref-qualified-member): the caller's font, not the surface's.
  [[nodiscard]] const bitmap_font &font() const noexcept { return *font_; }
  void set_colors(const framebuffer_colors &c) noexcept { colors_ = c; }

  /** @brief Draws what changed in @p frame; returns false when nothing did. `dirty()` then says where. */
  [[nodiscard]] result<bool> render(const screen_buffer &frame) noexcept;

  /** @brief `pixel_size().height` rows of `pitch()` bytes. */
  [[nodiscard]] reloco::span<const std::uint8_t> bytes() const & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::span<const std::uint8_t>(bytes_.data(), bytes_.size());
  }
  reloco::span<const std::uint8_t> bytes() const && = delete;

  /** @brief The value of the pixel at (@p x, @p y), as `encode_pixel` makes it; 0 outside. */
  [[nodiscard]] std::uint32_t pixel_at(int x, int y) const noexcept;

  /** @brief The pixel rectangles the last `render` and `draw_cursor` changed (they cover it, sometimes a bit more). */
  [[nodiscard]] reloco::span<const rect> dirty() const & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::span<const rect>(dirty_.data(), dirty_count_);
  }
  reloco::span<const rect> dirty() const && = delete;

  /** @brief Inverts the bottom rows of a cell: a cursor drawn on top of the last `render` (undone by the next). */
  void draw_cursor(point at) noexcept;

  /**
   * @brief `backend::attach_image`: keeps @p image (its pixels are the caller's) to draw over @p cells cells, and
   * returns its id for `image_cell`s; 0 when it cannot (too many cells, no pixels).
   */
  // NOLINTNEXTLINE(reloco-lifetime-annotations): the pixels are kept until release_image, as documented.
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) noexcept;
  /** @brief `backend::release_image`: forgets the picture; its cells still on screen are drawn blank. */
  void release_image(std::uint32_t id) noexcept;

private:
  // The pixels as a pixel_buffer; it borrows only `bytes`, so the other members stay free to change meanwhile.
  [[nodiscard]] static pixel_buffer view_of(reloco::vector<std::uint8_t> &bytes RELOCO_LIFETIMEBOUND, extent size,
                                            pixel_format format) noexcept {
    return {reloco::span<std::uint8_t>(bytes.data(), bytes.size()), size.width, size.height,
            size.width * bytes_per_pixel(format), format};
  }

  // Makes `dirty_` the pixels of the changed cells.
  void update_dirty() noexcept;

  reloco::value_ptr<const bitmap_font> font_;
  pixel_format format_{pixel_format::xrgb8888};
  framebuffer_colors colors_{};
  reloco::vector<std::uint8_t> bytes_;
  screen_buffer previous_;
  detail::image_table<max_images> images_{};
  damage_region<max_dirty> changed_{}; // in cells
  reloco::array<rect, max_dirty> dirty_{};
  std::size_t dirty_count_{0};
  extent cells_{};
  extent pixel_size_{};
  point cursor_{-1, -1};
};

/** @brief Draws one cell at cell position @p at. */
MICROVIEW_API void render_cell(pixel_buffer &out, point at, const cell &c, const bitmap_font &font,
                               const framebuffer_colors &colors = {}) noexcept;

/** @brief Draws the cells of @p next that differ from @p previous (all of them when the sizes differ). */
MICROVIEW_API void render_changes(pixel_buffer &out, const screen_buffer &previous, const screen_buffer &next,
                                  const bitmap_font &font, const framebuffer_colors &colors = {}) noexcept;

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "framebuffer.ipp"
#endif
