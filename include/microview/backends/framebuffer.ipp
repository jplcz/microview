// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "framebuffer.hpp"

#include <reloco/endian.hpp>

namespace microview {

namespace detail::fb {

enum : std::uint8_t { arm_up = 1, arm_down = 2, arm_left = 4, arm_right = 8, arm_double = 16 };

/** @brief Which arms a box-drawing character has; 0 for anything else. */
[[nodiscard]] constexpr std::uint8_t box_arms(char32_t cp) noexcept {
  switch (cp) {
  case U'─':
    return arm_left | arm_right;
  case U'│':
    return arm_up | arm_down;
  case U'┌':
    return arm_right | arm_down;
  case U'┐':
    return arm_left | arm_down;
  case U'└':
    return arm_up | arm_right;
  case U'┘':
    return arm_up | arm_left;
  case U'├':
    return arm_up | arm_down | arm_right;
  case U'┤':
    return arm_up | arm_down | arm_left;
  case U'┬':
    return arm_left | arm_right | arm_down;
  case U'┴':
    return arm_left | arm_right | arm_up;
  case U'┼':
    return arm_up | arm_down | arm_left | arm_right;
  case U'═':
    return arm_double | arm_left | arm_right;
  case U'║':
    return arm_double | arm_up | arm_down;
  case U'╔':
    return arm_double | arm_right | arm_down;
  case U'╗':
    return arm_double | arm_left | arm_down;
  case U'╚':
    return arm_double | arm_up | arm_right;
  case U'╝':
    return arm_double | arm_up | arm_left;
  case U'╠':
    return arm_double | arm_up | arm_down | arm_right;
  case U'╣':
    return arm_double | arm_up | arm_down | arm_left;
  case U'╦':
    return arm_double | arm_left | arm_right | arm_down;
  case U'╩':
    return arm_double | arm_left | arm_right | arm_up;
  case U'╬':
    return arm_double | arm_up | arm_down | arm_left | arm_right;
  default:
    return 0;
  }
}

/** @brief Whether pixel (x, y) of a w x h box-drawing glyph with @p arms is set. */
[[nodiscard]] constexpr bool box_pixel(std::uint8_t arms, int x, int y, int w, int h) noexcept {
  const int cx = w / 2;
  const int cy = h / 2;
  const bool up = (arms & arm_up) != 0;
  const bool down = (arms & arm_down) != 0;
  const bool left = (arms & arm_left) != 0;
  const bool right = (arms & arm_right) != 0;
  if ((arms & arm_double) == 0) {
    return (y == cy && ((left && x <= cx) || (right && x >= cx))) ||
           (x == cx && ((up && y <= cy) || (down && y >= cy)));
  }
  // Two lines per arm, one cell either side of the centre. Each line stops at the corner it shares with the
  // perpendicular arm on its side, so corners and junctions come out as in the font glyphs.
  for (int side = -1; side <= 1; side += 2) {
    const bool near_up = side < 0 ? up : down;      // for horizontal lines: the vertical arm on this line's side
    const bool near_left = side < 0 ? left : right; // for vertical lines: the horizontal arm on this line's side
    if (y == cy + side) {
      if (right && x >= (near_up ? cx + 1 : cx - 1)) {
        return true;
      }
      if (left && x <= (near_up ? cx - 1 : cx + 1)) {
        return true;
      }
    }
    if (x == cx + side) {
      if (down && y >= (near_left ? cy + 1 : cy - 1)) {
        return true;
      }
      if (up && y <= (near_left ? cy - 1 : cy + 1)) {
        return true;
      }
    }
  }
  return false;
}

/** @brief Block and shade characters: -1 when @p cp is not one, else whether (x, y) is set. */
[[nodiscard]] constexpr int block_pixel(char32_t cp, int x, int y, int w, int h) noexcept {
  switch (cp) {
  case U'█':
    return 1;
  case U'▀':
    return y < h / 2 ? 1 : 0;
  case U'▄':
    return y >= h / 2 ? 1 : 0;
  case U'▌':
    return x < w / 2 ? 1 : 0;
  case U'▐':
    return x >= w / 2 ? 1 : 0;
  case U'░':
    return (x % 2 == 0 && y % 2 == 0) ? 1 : 0;
  case U'▒':
    return (x + y) % 2 == 0 ? 1 : 0;
  case U'▓':
    return (x % 2 == 0 && y % 2 == 0) ? 0 : 1;
  case U'■':
    return (x >= w / 4 && x < w - w / 4 && y >= h / 3 && y < h - h / 3) ? 1 : 0;
  default:
    return -1;
  }
}

/** @brief The byte offset of pixel (@p x, @p y), or `none` when the pixel is outside or does not fit @p size bytes. */
inline constexpr std::size_t no_pixel = ~std::size_t{0};
[[nodiscard]] inline std::size_t pixel_offset(extent dims, int pitch, pixel_format format, int x, int y,
                                              std::size_t size) noexcept {
  if (x < 0 || y < 0 || x >= dims.width || y >= dims.height) {
    return no_pixel;
  }
  const std::size_t bpp = to_size(bytes_per_pixel(format));
  const std::size_t i = to_size(y) * to_size(pitch) + to_size(x) * std::min<std::size_t>(bpp, 16);
  return size >= bpp && i <= size - bpp ? i : no_pixel;
}

/** @brief Writes pixel value @p v at (@p x, @p y); outside the buffer it is dropped. */
inline void store_pixel(pixel_buffer &out, int x, int y, std::uint32_t v) noexcept {
  const std::size_t i = pixel_offset({out.width, out.height}, out.pitch, out.format, x, y, out.bytes.size());
  if (i == no_pixel) {
    return;
  }
  const reloco::span<std::uint8_t> at = out.bytes.subspan(i);
  switch (out.format) {
  case pixel_format::xrgb8888:
    // one 4-byte store in the CPU's order; pixel_offset checked the room.
    (void)reloco::try_store<reloco::native_byte_order>(at.as_writable_bytes(), v);
    break;
  case pixel_format::rgb565: {
    const auto h = static_cast<std::uint16_t>(v & 0xFFFFU);
    // one 2-byte store in the CPU's order; pixel_offset checked the room.
    (void)reloco::try_store<reloco::native_byte_order>(at.as_writable_bytes(), h);
    break;
  }
  case pixel_format::rgb565_be:
    at[0] = static_cast<std::uint8_t>((v >> 8U) & 0xFFU);
    at[1] = static_cast<std::uint8_t>(v & 0xFFU);
    break;
  }
}

/** @brief The pixel value at (@p x, @p y) of rows @p bytes with @p pitch; 0 outside. */
inline std::uint32_t load_pixel(reloco::span<const std::uint8_t> bytes, extent size, int pitch, pixel_format format,
                                int x, int y) noexcept {
  const std::size_t i = pixel_offset(size, pitch, format, x, y, bytes.size());
  if (i == no_pixel) {
    return 0;
  }
  const reloco::span<const std::uint8_t> at = bytes.subspan(i);
  switch (format) {
  case pixel_format::xrgb8888: {
    // one 4-byte load in the CPU's order; pixel_offset checked the room.
    return reloco::try_load<std::uint32_t, reloco::native_byte_order>(at.as_bytes()).value_or(0U);
  }
  case pixel_format::rgb565: {
    // one 2-byte load in the CPU's order; pixel_offset checked the room.
    return reloco::try_load<std::uint16_t, reloco::native_byte_order>(at.as_bytes()).value_or(std::uint16_t{0});
  }
  case pixel_format::rgb565_be:
    return static_cast<std::uint32_t>(at[0]) << 8U | at[1];
  }
  return 0;
}

// 0xAARRGGBB @p argb over 0x00RRGGBB @p under, as 0x00RRGGBB.
[[nodiscard]] constexpr std::uint32_t over(std::uint32_t argb, std::uint32_t under) noexcept {
  const std::uint32_t a = argb >> 24U;
  std::uint32_t out = 0;
  for (unsigned shift = 0; shift < 24U; shift += 8U) {
    const std::uint32_t top = (argb >> shift) & 0xFFU;
    const std::uint32_t bottom = (under >> shift) & 0xFFU;
    out |= (((top * a) + (bottom * (255U - a)) + 127U) / 255U) << shift;
  }
  return out;
}

// Draws cell @p s of picture @p e (null: put away) at cell @p at, each cell @p font's size.
inline void render_image_cell(pixel_buffer &out, point at, image_spot s,
                              reloco::optional<const microview::detail::image_entry &> e, const bitmap_font &font,
                              const framebuffer_colors &colors) noexcept {
  if (!e) {
    render_cell(out, at, cell{}, font, colors);
    return;
  }
  const std::int64_t span_x = std::int64_t{e->cells.width} * font.width;
  const std::int64_t span_y = std::int64_t{e->cells.height} * font.height;
  const std::int64_t left = std::int64_t{s.column} * font.width;
  const std::int64_t top = std::int64_t{s.row} * font.height;
  const int x0 = at.x * font.width;
  const int y0 = at.y * font.height;
  for (int y = 0; y < font.height; ++y) {
    for (int x = 0; x < font.width; ++x) {
      const std::uint32_t argb = e->image.sample(left + x, span_x, top + y, span_y);
      store_pixel(out, x0 + x, y0 + y, encode_pixel(out.format, over(argb, colors.default_bg)));
    }
  }
}

} // namespace detail::fb

MICROVIEW_INLINE void render_cell(pixel_buffer &out, point at, const cell &c, const bitmap_font &font,
                                  const framebuffer_colors &colors) noexcept {
  std::uint32_t fg = encode_pixel(out.format, to_rgb(c.st.fg, colors.default_fg));
  std::uint32_t bg = encode_pixel(out.format, to_rgb(c.st.bg, colors.default_bg));
  if (has(c.st.attrs, attr::reverse)) {
    const std::uint32_t t = fg;
    fg = bg;
    bg = t;
  }
  const int cw = font.width * (c.width == 2 ? 2 : 1);
  const int ch = font.height;
  const int x0 = at.x * font.width;
  const int y0 = at.y * font.height;
  const std::uint8_t arms = detail::fb::box_arms(c.ch);
  std::uint32_t glyph = font.glyph_of(c.ch);
  if (glyph == bitmap_font::no_glyph) {
    glyph = font.glyph_of(U'?');
  }
  const bool fallback_in_font = glyph != bitmap_font::no_glyph;
  for (int y = 0; y < ch && y0 + y < out.height; ++y) {
    for (int x = 0; x < cw && x0 + x < out.width; ++x) {
      bool on = false;
      const int block = detail::fb::block_pixel(c.ch, x, y, cw, ch);
      if (arms != 0) {
        on = detail::fb::box_pixel(arms, x, y, cw, ch);
      } else if (block >= 0) {
        on = block == 1;
      } else if (c.ch == U' ') {
        on = false;
      } else if (fallback_in_font) {
        on = x < font.width && font.glyph_pixel(glyph, x, y); // bitmap fonts are one cell wide
      } else {                                                // hollow box
        on = (x == 1 || x == cw - 2 || y == 1 || y == ch - 2) && x > 0 && y > 0 && x < cw - 1 && y < ch - 1;
      }
      if (has(c.st.attrs, attr::underline) && y == ch - 1) {
        on = true;
      }
      detail::fb::store_pixel(out, x0 + x, y0 + y, on ? fg : bg);
    }
  }
}

MICROVIEW_INLINE void render_changes(pixel_buffer &out, const screen_buffer &previous, const screen_buffer &next,
                                     const bitmap_font &font, const framebuffer_colors &colors) noexcept {
  for_each_change(previous, next,
                  [&out, &font, &colors](point p, const cell &c) noexcept { render_cell(out, p, c, font, colors); });
}

MICROVIEW_INLINE result<void> framebuffer_surface::resize(int width, int height) noexcept {
  const extent cells{font_.width > 0 ? width / font_.width : 0, font_.height > 0 ? height / font_.height : 0};
  const int w = cells.width * font_.width;
  const int h = cells.height * font_.height;
  bytes_.clear();
  const std::size_t size = reloco::saturating_product(to_size(w) * to_size(h), to_size(bytes_per_pixel(format_)));
  if (const auto r = bytes_.try_resize(size, std::uint8_t{0}); !r) {
    cells_ = {};
    pixel_size_ = {};
    return r;
  }
  cells_ = cells;
  pixel_size_ = {w, h};
  pixel_buffer out = view_of(bytes_, pixel_size_, format_);
  const std::uint32_t bg = encode_pixel(format_, colors_.default_bg);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      detail::fb::store_pixel(out, x, y, bg);
    }
  }
  changed_.clear();
  changed_.add({0, 0, cells.width, cells.height});
  update_dirty();
  return previous_.resize({});
}

MICROVIEW_INLINE result<bool> framebuffer_surface::render(const screen_buffer &frame) noexcept {
  if (frame.size() != cells_) {
    return false;
  }
  changed_.clear();
  pixel_buffer out = view_of(bytes_, pixel_size_, format_);
  if (previous_.contains(cursor_)) { // undo the cursor: redraw its cell
    render_cell(out, cursor_, frame.at(cursor_), font_, colors_);
    changed_.add({cursor_.x, cursor_.y, 1, 1});
  }
  cursor_ = {-1, -1};
  for_each_change(previous_, frame, [this, &out](point p, const cell &c) noexcept {
    image_spot spot;
    if (is_image_cell(c, spot)) {
      detail::fb::render_image_cell(out, p, spot, images_.find(spot.id), font_, colors_);
    } else {
      render_cell(out, p, c, font_, colors_);
    }
    changed_.add({p.x, p.y, c.width == 2 ? 2 : 1, 1});
  });
  update_dirty();
  if (const auto r = previous_.assign(frame); !r) {
    return reloco::unexpected(r.error());
  }
  return !changed_.empty();
}

MICROVIEW_INLINE std::uint32_t framebuffer_surface::attach_image(const pixmap &image, extent cells) noexcept {
  if (!detail::image_table<max_images>::fits(image, cells)) {
    return 0;
  }
  if (const std::uint32_t oldest = images_.oldest_if_full(); oldest != 0) {
    release_image(oldest);
  }
  return images_.add(image, cells);
}

MICROVIEW_INLINE void framebuffer_surface::release_image(std::uint32_t id) noexcept {
  if (!images_.remove(id)) {
    return;
  }
  // Its cells, if any are still on screen, are drawn again (blank) at the next render.
  const extent size = previous_.size();
  for (int y = 0; y < size.height; ++y) {
    for (int x = 0; x < size.width; ++x) {
      image_spot spot;
      if (is_image_cell(previous_.at({x, y}), spot) && spot.id == id) {
        previous_.at({x, y}) = cell{U'\0', style{}, 1}; // differs from any cell: redrawn
      }
    }
  }
}

MICROVIEW_INLINE std::uint32_t framebuffer_surface::pixel_at(int x, int y) const noexcept {
  return detail::fb::load_pixel(bytes(), pixel_size_, pitch(), format_, x, y);
}

MICROVIEW_INLINE void framebuffer_surface::update_dirty() noexcept {
  const reloco::span<const rect> cells = changed_.rects();
  dirty_count_ = cells.size();
  const rect all{0, 0, pixel_size_.width, pixel_size_.height};
  for (std::size_t i = 0; i < dirty_count_; ++i) {
    const rect c = cells[i];
    dirty_[i] =
        rect{c.x * font_.width, c.y * font_.height, c.width * font_.width, c.height * font_.height}.intersect(all);
  }
}

MICROVIEW_INLINE void framebuffer_surface::draw_cursor(point at) noexcept {
  if (!previous_.contains(at)) {
    return;
  }
  cursor_ = at;
  const std::uint32_t invert = format_ == pixel_format::xrgb8888 ? 0x00FFFFFFU : 0xFFFFU;
  pixel_buffer out = view_of(bytes_, pixel_size_, format_);
  const int x0 = at.x * font_.width;
  const int y0 = at.y * font_.height;
  const int rows = font_.height / 8 > 1 ? font_.height / 8 : 2;
  for (int y = font_.height - rows; y < font_.height; ++y) {
    for (int x = 0; x < font_.width; ++x) {
      detail::fb::store_pixel(out, x0 + x, y0 + y, pixel_at(x0 + x, y0 + y) ^ invert);
    }
  }
  changed_.add({at.x, at.y, 1, 1});
  update_dirty();
}

} // namespace microview
