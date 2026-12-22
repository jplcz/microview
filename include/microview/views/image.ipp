// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "image.hpp"

namespace microview {

namespace detail::imaging {

[[nodiscard]] constexpr color pixel_color(std::uint32_t p) noexcept {
  return color::rgb(static_cast<std::uint8_t>((p >> 16U) & 0xFFU), static_cast<std::uint8_t>((p >> 8U) & 0xFFU),
                    static_cast<std::uint8_t>(p & 0xFFU));
}

[[nodiscard]] constexpr bool opaque(std::uint32_t p) noexcept { return (p >> 24U) >= 128U; }

} // namespace detail::imaging

MICROVIEW_INLINE image_view::~image_view() { forget(); }

MICROVIEW_INLINE void image_view::forget() const noexcept {
  if (id_.get() != 0) {
    // Only while in an application's tree: one gone with it has forgotten the picture already.
    if (const reloco::optional<const view_host &> h = host()) {
      h->release_image(id_.get());
    }
    id_.set(0);
  }
}

MICROVIEW_INLINE void image_view::leaving_host(const view_host &h) const noexcept {
  if (id_.get() != 0) {
    h.release_image(id_.get());
    id_.set(0);
  }
}

MICROVIEW_INLINE void image_view::set_image(pixmap image) const noexcept {
  const auto image_ref = image_.borrow_mut();
  forget(); // the output gets the pixels again, changed or not
  (*image_ref) = image;
  invalidate();
}

MICROVIEW_INLINE void image_view::set_stretch(bool on) const noexcept {
  stretch_.set(on);
  invalidate();
}

MICROVIEW_INLINE void image_view::resized(extent old_size) const noexcept {
  (void)old_size;
  invalidate();
}

MICROVIEW_INLINE rect image_view::picture_area() const noexcept {
  const auto image = image_.borrow();
  const extent s = size();
  if (stretch_.get() || !image->valid() || s.width <= 0 || s.height <= 0) {
    return rect::at({}, s);
  }
  // Cells are about twice as tall as wide: the picture, h pixels tall, takes h / 2 rows for every w columns.
  const std::int64_t w = image->width;
  const std::int64_t h = image->height;
  std::int64_t cols = s.width;
  std::int64_t rows = (cols * h + w) / (2 * w);
  if (rows > s.height) {
    rows = s.height;
    cols = (rows * 2 * w + h / 2) / h;
  }
  cols = cols < 1 ? 1 : (cols > s.width ? s.width : cols);
  rows = rows < 1 ? 1 : rows;
  const int c = reloco::checked_cast<int>(cols).unwrap_or(1);
  const int r = reloco::checked_cast<int>(rows).unwrap_or(1);
  return {(s.width - c) / 2, (s.height - r) / 2, c, r};
}

MICROVIEW_INLINE void image_view::draw(canvas &c) const noexcept {
  const auto image = image_.borrow();
  const style &body = body_style(c.colors());
  c.fill(rect::at({}, size()), U' ', body);
  if (!image->valid()) {
    return;
  }
  const rect area = picture_area();
  const extent cells = area.size();
  if (id_.get() != 0 && cells != id_cells_.get()) {
    forget(); // another size: the output places it anew
  }
  const reloco::optional<const view_host &> h = host();
  if (id_.get() == 0 && h) {
    id_.set(h->attach_image((*image), cells));
    id_cells_.set(cells);
  }
  if (id_.get() == 0) {
    draw_half_blocks(c, area);
    return;
  }
  for (int y = 0; y < cells.height; ++y) {
    for (int x = 0; x < cells.width; ++x) {
      const cell spot = image_cell({id_.get(), x, y});
      (void)c.put({area.x + x, area.y + y}, spot.ch, spot.st);
    }
  }
}

MICROVIEW_INLINE void image_view::draw_half_blocks(canvas &c, rect area) const noexcept {
  const auto image = image_.borrow();
  const style &body = body_style(c.colors());
  const std::int64_t span_x = area.width;
  const std::int64_t span_y = std::int64_t{area.height} * 2;
  for (int y = 0; y < area.height; ++y) {
    for (int x = 0; x < area.width; ++x) {
      const std::uint32_t top = image->sample(x, span_x, std::int64_t{y} * 2, span_y);
      const std::uint32_t bottom = image->sample(x, span_x, (std::int64_t{y} * 2) + 1, span_y);
      const color up = detail::imaging::opaque(top) ? detail::imaging::pixel_color(top) : body.bg;
      const color down = detail::imaging::opaque(bottom) ? detail::imaging::pixel_color(bottom) : body.bg;
      (void)c.put({area.x + x, area.y + y}, U'▀', style{up, down, attr::none});
    }
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(image_view)

} // namespace microview
