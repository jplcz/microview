// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file image.hpp
 * @brief `image_view`: a picture, shown with the terminal's graphics (kitty or sixel, `ansi_options::graphics`)
 * where the output has them, and drawn with half blocks, two pixels a cell, everywhere else.
 *
 * @code
 * static reloco::array<std::uint32_t, 64 * 32> pixels{}; // 0xAARRGGBB, filled by you
 * microview::image_view logo({2, 1, 32, 8}, {64, 32, pixels.as_span()});
 * @endcode
 *
 * The picture is scaled to the view, keeping its proportions (cells taken as twice as tall as wide) unless
 * `set_stretch(true)`, and centred; what it does not cover is the window's background. Pixels with alpha below 128
 * show the background too. The pixels are yours: keep them, unchanged, while the view shows them; after changing
 * them call `set_image` again. The output keeps the picture while the view is in the application's tree, hidden or
 * covered too, and lets it go when the view is taken out (on its own or in a window); put back, it sends it again.
 */

#include "view.hpp"

#include <reloco/lifetime.hpp>

#include <cstdint>

namespace microview {

class RELOCO_POINTER MICROVIEW_API image_view : public view {
public:
  MICROVIEW_OBJECT(image_view, view);
  explicit image_view(rect bounds, pixmap image RELOCO_LIFETIMEBOUND = {}) noexcept : view(bounds), image_(std::in_place, image) {}
  ~image_view() override;
  image_view(const image_view &) = delete;
  image_view &operator=(const image_view &) = delete;
  image_view(image_view &&) = delete;
  image_view &operator=(image_view &&) = delete;

  /** @brief Shows @p image (or the same pixels, changed) from now on. */
  void set_image(pixmap image RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept;
  [[nodiscard]] reloco::cell_ref<const pixmap &> image() const noexcept RELOCO_LIFETIMEBOUND {
    return image_.borrow().map([](const pixmap &p) noexcept -> const pixmap & { return p; });
  }
  /** @brief Whether the picture fills the view, out of proportion (true), or keeps its proportions (false). */
  void set_stretch(bool on) const noexcept;
  [[nodiscard]] bool stretch() const noexcept { return stretch_.get(); }
  /** @brief The cells the picture covers, in the view. */
  [[nodiscard]] rect picture_area() const noexcept;
  /** @brief The output's id for the picture while it shows it with graphics; 0 while it draws half blocks. */
  [[nodiscard]] std::uint32_t image_id() const noexcept { return id_.get(); }

  void draw(canvas &c) const noexcept override;

protected:
  void resized(extent old_size) const noexcept override;
  void leaving_host(const view_host &h) const noexcept override;

private:
  void forget() const noexcept;
  void draw_half_blocks(canvas &c, rect area) const noexcept;

  reloco::ref_cell<pixmap> image_{};
  reloco::cell<std::uint32_t> id_{0};
  reloco::cell<extent> id_cells_{};
  reloco::cell<bool> stretch_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::image_view, "microview::image_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "image.ipp"
#endif
