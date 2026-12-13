// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file damage.hpp
 * @brief `damage_region`: the parts of a screen that need drawing again, kept as at most `N` rectangles.
 *
 * Adding a rectangle that touches or overlaps one already there without wasting cells merges the two; when all `N`
 * are taken, the new one merges with whichever grows the least. So the region always covers everything added, and
 * covers a little more only once it runs out of rectangles. No allocation: it is a fixed array.
 */

#include "geometry.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>

#include <cstddef>

namespace microview {

template <std::size_t N> class damage_region {
  static_assert(N > 0, "damage_region needs room for one rectangle");

public:
  /** @brief Adds @p r (empty rectangles are ignored). */
  void add(rect r) noexcept {
    if (r.empty()) {
      return;
    }
    for (;;) { // merging may make the result swallow or touch others: repeat until it stands alone
      std::size_t best = N;
      long best_growth = 0;
      for (std::size_t i = 0; i < count_; ++i) {
        if (rects_[i].covers(r)) {
          return;
        }
        const rect u = rects_[i].united(r);
        const long growth = u.area() - rects_[i].area() - r.area() + rects_[i].intersect(r).area();
        if (growth <= 0) { // no waste: merge with this one
          best = i;
          best_growth = growth;
          break;
        }
        if (count_ == N && (best == N || growth < best_growth)) {
          best = i;
          best_growth = growth;
        }
      }
      if (best == N) {
        rects_[count_++] = r;
        return;
      }
      r = rects_[best].united(r);
      rects_[best] = rects_[--count_]; // take it out; the merged rectangle goes round again
    }
  }

  void clear() noexcept { count_ = 0; }
  [[nodiscard]] bool empty() const noexcept { return count_ == 0; }

  [[nodiscard]] reloco::span<const rect> rects() const & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::span<const rect>(rects_.data(), count_);
  }
  reloco::span<const rect> rects() const && = delete;

  /** @brief One rectangle covering the whole region. */
  [[nodiscard]] rect bounds() const noexcept {
    rect b{};
    for (std::size_t i = 0; i < count_; ++i) {
      b = b.united(rects_[i]);
    }
    return b;
  }

private:
  reloco::array<rect, N> rects_{};
  std::size_t count_{0};
};

} // namespace microview
