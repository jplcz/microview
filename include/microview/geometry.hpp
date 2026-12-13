// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file geometry.hpp
 * @brief Cell coordinates: `point`, `extent` and `rect`. The origin is the top-left cell; y grows downwards.
 */

#include <reloco/lifetime.hpp>

#include <climits>
#include <cstddef>
#include <type_traits>

namespace microview {

/** @brief @p v (any integer no wider than `std::size_t`) as a size or an index: 0 when it is negative. */
template <typename Int> [[nodiscard]] constexpr std::size_t to_size(Int v) noexcept {
  static_assert(std::is_integral_v<Int> && sizeof(Int) <= sizeof(std::size_t), "an integer no wider than size_t");
  // NOLINTNEXTLINE(reloco-narrowing-flow): v is positive on this branch, and no wider than size_t.
  return v > 0 ? static_cast<std::size_t>(v) : std::size_t{0};
}

/** @brief @p v as a number of cells: `INT_MAX` when it is larger. */
[[nodiscard]] constexpr int to_int(std::size_t v) noexcept {
  // NOLINTNEXTLINE(reloco-narrowing-flow): v is at most INT_MAX on this branch.
  return v > static_cast<std::size_t>(INT_MAX) ? INT_MAX : static_cast<int>(v);
}

struct RELOCO_COPYABLE point {
  int x{0};
  int y{0};

  [[nodiscard]] friend constexpr bool operator==(point a, point b) noexcept { return a.x == b.x && a.y == b.y; }
  [[nodiscard]] friend constexpr bool operator!=(point a, point b) noexcept { return !(a == b); }
  [[nodiscard]] friend constexpr point operator+(point a, point b) noexcept { return {a.x + b.x, a.y + b.y}; }
  [[nodiscard]] friend constexpr point operator-(point a, point b) noexcept { return {a.x - b.x, a.y - b.y}; }
};

/** @brief A size in cells. */
struct RELOCO_COPYABLE extent {
  int width{0};
  int height{0};

  [[nodiscard]] constexpr bool empty() const noexcept { return width <= 0 || height <= 0; }
  [[nodiscard]] friend constexpr bool operator==(extent a, extent b) noexcept {
    return a.width == b.width && a.height == b.height;
  }
  [[nodiscard]] friend constexpr bool operator!=(extent a, extent b) noexcept { return !(a == b); }
};

/** @brief A rectangle of cells: `[x, x + width) x [y, y + height)`. */
struct RELOCO_COPYABLE rect {
  int x{0};
  int y{0};
  int width{0};
  int height{0};

  [[nodiscard]] static constexpr rect at(point p, extent e) noexcept { return {p.x, p.y, e.width, e.height}; }

  [[nodiscard]] constexpr point origin() const noexcept { return {x, y}; }
  [[nodiscard]] constexpr extent size() const noexcept { return {width, height}; }
  [[nodiscard]] constexpr int right() const noexcept { return x + width; }   ///< One past the last column.
  [[nodiscard]] constexpr int bottom() const noexcept { return y + height; } ///< One past the last row.
  [[nodiscard]] constexpr bool empty() const noexcept { return width <= 0 || height <= 0; }

  [[nodiscard]] constexpr bool contains(point p) const noexcept {
    return p.x >= x && p.y >= y && p.x < right() && p.y < bottom();
  }

  /** @brief The common part of both rectangles; empty (with a zero size) when they do not overlap. */
  [[nodiscard]] constexpr rect intersect(rect o) const noexcept {
    const int l = x > o.x ? x : o.x;
    const int t = y > o.y ? y : o.y;
    const int r = right() < o.right() ? right() : o.right();
    const int b = bottom() < o.bottom() ? bottom() : o.bottom();
    if (r <= l || b <= t) {
      return {l, t, 0, 0};
    }
    return {l, t, r - l, b - t};
  }

  /** @brief The smallest rectangle covering both; an empty one does not count. */
  [[nodiscard]] constexpr rect united(rect o) const noexcept {
    if (o.empty()) {
      return *this;
    }
    if (empty()) {
      return o;
    }
    const int l = x < o.x ? x : o.x;
    const int t = y < o.y ? y : o.y;
    const int r = right() > o.right() ? right() : o.right();
    const int b = bottom() > o.bottom() ? bottom() : o.bottom();
    return {l, t, r - l, b - t};
  }

  /** @brief Whether every cell of @p o is inside this rectangle (an empty @p o always is). */
  [[nodiscard]] constexpr bool covers(rect o) const noexcept {
    return o.empty() || (o.x >= x && o.y >= y && o.right() <= right() && o.bottom() <= bottom());
  }

  /** @brief The number of cells. */
  [[nodiscard]] constexpr long area() const noexcept { return empty() ? 0L : static_cast<long>(width) * height; }

  [[nodiscard]] constexpr rect moved(point delta) const noexcept { return {x + delta.x, y + delta.y, width, height}; }

  /** @brief Shrinks every side by @p n cells (grows it for a negative @p n). */
  [[nodiscard]] constexpr rect inset(int n) const noexcept {
    const int w = width - 2 * n;
    const int h = height - 2 * n;
    return {x + n, y + n, w > 0 ? w : 0, h > 0 ? h : 0};
  }

  [[nodiscard]] friend constexpr bool operator==(rect a, rect b) noexcept {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
  }
  [[nodiscard]] friend constexpr bool operator!=(rect a, rect b) noexcept { return !(a == b); }
};

} // namespace microview
