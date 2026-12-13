// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file pixmap.hpp
 * @brief `pixmap`, pixels to show (`image_view`), and how a frame says where an output that shows images
 * (`graphics_protocol`) puts them: in `image_cell`s, one for each cell of the image still in sight.
 *
 * A backend that shows images gives each one an id (`backend::attach_image`); the view then fills its area with
 * cells naming that id and which cell of the image each is. Frames stay cells, so damage, the backend's diffing,
 * and views drawn over the image (a menu, a window) work as for text; the backend finds the image cells still in
 * sight and shows the image there.
 */

#include "cell.hpp"
#include "geometry.hpp"
#include "style.hpp"

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief How an output shows images: not at all (`image_view` draws half blocks), or a terminal protocol. */
enum class graphics_protocol : std::uint8_t {
  none,   ///< Half blocks, two pixels a cell, in the cells' colors.
  kitty,  ///< The kitty graphics protocol (kitty, ghostty, WezTerm, Konsole, ...).
  sixel,  ///< Sixel graphics (xterm -ti vt340, foot, mlterm, WezTerm, contour, ...).
  pixels, ///< The output draws pixels itself (`framebuffer_surface`: the SDL windows, an LCD).
};

/** @brief Pixels, `0xAARRGGBB` row by row, that you keep: @p width by @p height of them. */
struct RELOCO_POINTER RELOCO_COPYABLE pixmap {
  int width{0};
  int height{0};
  reloco::span<const std::uint32_t> pixels{};

  [[nodiscard]] bool valid() const noexcept {
    return width > 0 && height > 0 && pixels.size() / to_size(width) >= to_size(height);
  }
  /** @brief The pixel at @p x, @p y (in range: callers clamp). */
  [[nodiscard]] std::uint32_t pixel(int x, int y) const noexcept {
    return pixels[(to_size(y) * to_size(width)) + to_size(x)];
  }
  /** @brief The pixel @p x of @p span_x across and @p y of @p span_y down, scaled to the pixmap (nearest). */
  [[nodiscard]] std::uint32_t sample(std::int64_t x, std::int64_t span_x, std::int64_t y,
                                     std::int64_t span_y) const noexcept {
    const std::int64_t px = span_x > 0 ? x * width / span_x : 0;
    const std::int64_t py = span_y > 0 ? y * height / span_y : 0;
    const std::int64_t cx = px < 0 ? 0 : (px >= width ? width - 1 : px);
    const std::int64_t cy = py < 0 ? 0 : (py >= height ? height - 1 : py);
    return pixel(reloco::checked_cast<int>(cx).unwrap_or(0), reloco::checked_cast<int>(cy).unwrap_or(0));
  }
};

/** @brief The character of an image cell: kitty's placeholder, which the terminal never sees from microview. */
inline constexpr char32_t image_placeholder = U'\U0010EEEE';

/** @brief Which cell of which image an `image_cell` is. */
struct RELOCO_COPYABLE image_spot {
  std::uint32_t id{0}; ///< From `attach_image`: below 2^24.
  int column{0};       ///< Below 4096.
  int row{0};          ///< Below 4096.
};

/** @brief The cell showing cell @p s of an image: its id in the foreground, the row and column in the background. */
[[nodiscard]] constexpr cell image_cell(image_spot s) noexcept {
  const auto byte = [](std::uint32_t v, unsigned shift) noexcept {
    return static_cast<std::uint8_t>((v >> shift) & 0xFFU);
  };
  const std::uint32_t where =
      (static_cast<std::uint32_t>(s.row & 0xFFF) << 12U) | static_cast<std::uint32_t>(s.column & 0xFFF);
  return cell{image_placeholder,
              style{color::rgb(byte(s.id, 16), byte(s.id, 8), byte(s.id, 0)),
                    color::rgb(byte(where, 16), byte(where, 8), byte(where, 0)), attr::none},
              1};
}

/** @brief Whether @p c is an `image_cell`, and if so which (into @p out). */
[[nodiscard]] constexpr bool is_image_cell(const cell &c, image_spot &out) noexcept {
  if (c.ch != image_placeholder || c.st.fg.type() != color::kind::rgb || c.st.bg.type() != color::kind::rgb) {
    return false;
  }
  const std::uint32_t where = c.st.bg.rgb_value();
  out = image_spot{c.st.fg.rgb_value(), static_cast<int>(where & 0xFFFU), static_cast<int>((where >> 12U) & 0xFFFU)};
  return true;
}

namespace detail {

// A picture an output was given (`attach_image`), and how many cells it covers.
struct RELOCO_POINTER RELOCO_COPYABLE image_entry {
  std::uint32_t id{0}; // 0: a free slot
  pixmap image{};
  extent cells{};
};

// The pictures an output keeps, by id: at most N, the oldest giving way.
template <std::size_t N> class RELOCO_POINTER image_table {
public:
  // Whether @p image over @p cells can be shown at all: image_cell keeps 12 bits of a column and of a row.
  [[nodiscard]] static constexpr bool fits(const pixmap &image, extent cells) noexcept {
    constexpr int most_cells = 4095;
    return image.valid() && cells.width > 0 && cells.height > 0 && cells.width <= most_cells &&
           cells.height <= most_cells;
  }

  // The picture the next `add` puts away: 0 while there is room. Release it first.
  [[nodiscard]] std::uint32_t oldest_if_full() const noexcept {
    std::uint32_t oldest = 0;
    for (const image_entry &e : slots_) {
      if (e.id == 0) {
        return 0;
      }
      oldest = oldest == 0 || e.id < oldest ? e.id : oldest;
    }
    return oldest;
  }

  // Keeps @p image under a new id (below 2^24, as image_cell keeps), in a free slot or the oldest picture's.
  [[nodiscard]] std::uint32_t add(const pixmap &image, extent cells) noexcept {
    std::size_t slot = 0;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
      if (slots_[i].id == 0) {
        slot = i;
        break;
      }
      if (slots_[i].id < slots_[slot].id) {
        slot = i;
      }
    }
    const std::uint32_t id = next_;
    next_ = next_ >= 0xFFFFFFU ? 1U : next_ + 1U;
    slots_[slot] = image_entry{id, image, cells};
    return id;
  }

  // Forgets @p id; false when it was not kept.
  bool remove(std::uint32_t id) noexcept {
    for (image_entry &e : slots_) {
      if (e.id == id && id != 0) {
        e = {};
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] reloco::value_ptr<const image_entry> find(std::uint32_t id) const noexcept {
    for (const image_entry &e : slots_) {
      if (e.id == id && id != 0) {
        return &e;
      }
    }
    return nullptr;
  }

  [[nodiscard]] bool empty() const noexcept {
    for (const image_entry &e : slots_) {
      if (e.id != 0) {
        return false;
      }
    }
    return true;
  }

  void clear() noexcept { slots_ = {}; }

  // Every slot, the free ones (id 0) too.
  [[nodiscard]] reloco::span<const image_entry> entries() const & noexcept RELOCO_LIFETIMEBOUND {
    return slots_.as_span();
  }
  reloco::span<const image_entry> entries() const && = delete;

private:
  reloco::array<image_entry, N> slots_{};
  std::uint32_t next_{1};
};

} // namespace detail

} // namespace microview
