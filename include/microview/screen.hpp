// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file screen.hpp
 * @brief `screen_buffer`: the grid of cells views draw into and backends show.
 *
 * Views never talk to a backend: they draw into a `screen_buffer` through a `canvas`, and the application hands the
 * finished frame to the backend, which shows what changed since the previous frame (`for_each_change`).
 */

#include "cell.hpp"
#include "config.hpp"
#include "geometry.hpp"

#include <reloco/default_allocator.hpp>
#include <reloco/value_ptr.hpp>
#include <reloco/vector.hpp>

#include <cstddef>

namespace microview {

class link_table;

// The cells are the buffer's own; the link table it names them in is the application's, set and read as a number.
// a value that owns its cells; the table pointer is a setting, not storage.
class screen_buffer {
public:
  explicit screen_buffer(reloco::allocator_ref alloc = reloco::default_allocator()) noexcept : cells_(alloc) {}

  /** @brief Resizes to @p size and fills every cell with @p fill. Fails (keeping the old contents) without memory. */
  [[nodiscard]] result<void> resize(extent size, const cell &fill = {}) noexcept {
    const int w = size.width > 0 ? size.width : 0;
    const int h = size.height > 0 ? size.height : 0;
    const std::size_t count = to_size(w) * to_size(h);
    cells_.clear();
    if (const auto r = cells_.try_resize(count, fill); !r) {
      size_ = {};
      return r;
    }
    size_ = {w, h};
    return {};
  }

  /** @brief Makes this buffer a copy of @p other, its cells naming the links of the same table. */
  [[nodiscard]] result<void> assign(const screen_buffer &other) noexcept {
    if (const auto r = resize(other.size_); !r) {
      return r;
    }
    links_ = other.links_;
    for (std::size_t i = 0; i < cells_.size(); ++i) {
      cells_[i] = other.cells_[i];
    }
    return {};
  }

  [[nodiscard]] extent size() const noexcept { return size_; }
  [[nodiscard]] rect bounds() const noexcept { return {0, 0, size_.width, size_.height}; }
  [[nodiscard]] bool contains(point p) const noexcept { return bounds().contains(p); }

  /** @brief The cell at @p p, which must be inside (checked). */
  [[nodiscard]] cell &at(point p) & noexcept RELOCO_LIFETIMEBOUND { return cells_[index_of(p)]; }
  [[nodiscard]] const cell &at(point p) const & noexcept RELOCO_LIFETIMEBOUND { return cells_[index_of(p)]; }
  cell &at(point p) && = delete;

  /**
   * @brief The table the cells' links are numbered in (`cell::link`), which must outlive the buffer's use; drawing
   * with `canvas::linked` adds to it. Null, the default, and links are not drawn.
   */
  void set_links(link_table &links RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept { links_ = &links; }
  // the caller's table, not the buffer's.
  [[nodiscard]] reloco::optional<link_table &> links() const noexcept {
    RELOCO_UNSAFE("set_links captures the table by this: it outlives the buffer's use of it") {
      return links_.as_mut();
    }
  }

  void clear(const cell &fill = {}) noexcept {
    for (std::size_t i = 0; i < cells_.size(); ++i) {
      cells_[i] = fill;
    }
  }

private:
  // Outside the buffer gives an index past the end, which the vector's checked access rejects.
  [[nodiscard]] std::size_t index_of(point p) const noexcept {
    if (!contains(p)) {
      return cells_.size();
    }
    return to_size(p.y) * to_size(size_.width) + to_size(p.x);
  }

  reloco::vector<cell> cells_;
  extent size_{};
  reloco::value_ptr<link_table> links_{};
};

/**
 * @brief Calls `f(point, const cell &)` for every cell of @p next that differs from @p previous, row by row; for
 * every cell when the sizes differ. Covered cells (`width == 0`) are skipped: their wide neighbour draws them.
 */
template <typename F> void for_each_change(const screen_buffer &previous, const screen_buffer &next, F &&f) noexcept {
  const extent sz = next.size();
  const bool all = previous.size() != sz;
  for (int y = 0; y < sz.height; ++y) {
    for (int x = 0; x < sz.width; ++x) {
      const point p{x, y};
      const cell &c = next.at(p);
      if (c.width == 0) {
        continue;
      }
      if (all || previous.at(p) != c) {
        f(p, c);
      }
    }
  }
}

} // namespace microview
