// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file links.hpp
 * @brief `link_table`: the addresses cells link to (`cell::link`), which terminals show as hyperlinks (OSC 8).
 *
 * A view draws a link with a linked canvas: `c.linked("https://example.org").text(p, "example", st)`. Each cell keeps
 * a small number, and the application's table keeps the address, copied, so the view's text need not stay. The table
 * holds `link_table::capacity` addresses at once; after each frame is shown the application forgets those no cell
 * shows any more. With the table full, or out of memory, the text is drawn without its link.
 */

#include "config.hpp"
#include "screen.hpp"

#include <reloco/array.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/vector.hpp>

#include <cstdint>

namespace microview {

class RELOCO_OWNER link_table {
public:
  /** @brief How many addresses the table holds at once; cells number them 1 to this. */
  static constexpr std::size_t capacity = 64;
  /** @brief The longest address kept, in bytes; longer ones are drawn without a link. */
  static constexpr std::size_t max_length = 2048;

  explicit link_table(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : text_(alloc) {}

  /**
   * @brief The number for @p uri: the one it already has, or a new one. 0, no link, for an empty or too long address,
   * with the table full, or out of memory.
   */
  [[nodiscard]] std::uint16_t intern(string_view uri) noexcept {
    if (uri.empty() || uri.size() > max_length) {
      return 0;
    }
    std::size_t free = capacity;
    for (std::size_t i = 0; i < capacity; ++i) {
      if (!entries_[i].used) {
        free = free == capacity ? i : free;
      } else if (text_of(entries_[i]) == uri) {
        return number_of(i);
      }
    }
    if (free == capacity) {
      return 0;
    }
    const std::size_t offset = text_.size();
    if (!text_.try_append(reloco::span<const char>(uri.data(), uri.size()))) {
      return 0;
    }
    entries_[free] = entry{offset, uri.size(), true};
    return number_of(free);
  }

  /** @brief The address numbered @p id; empty for 0 or one not in the table. */
  [[nodiscard]] string_view at(std::uint16_t id) const noexcept RELOCO_LIFETIMEBOUND {
    if (id == 0 || id > capacity || !entries_[id - 1U].used) {
      return {};
    }
    return text_of(entries_[id - 1U]);
  }

  [[nodiscard]] bool empty() const noexcept {
    for (const entry &e : entries_) {
      if (e.used) {
        return false;
      }
    }
    return true;
  }

  /** @brief The numbers the cells of @p frame use, a bit each (bit 0 for number 1). */
  [[nodiscard]] static std::uint64_t used_in(const screen_buffer &frame) noexcept {
    std::uint64_t used = 0;
    const extent s = frame.size();
    for (int y = 0; y < s.height; ++y) {
      for (int x = 0; x < s.width; ++x) {
        const std::uint16_t id = frame.at({x, y}).link;
        if (id != 0 && id <= capacity) {
          used |= std::uint64_t{1} << (id - 1U);
        }
      }
    }
    return used;
  }

  /** @brief Forgets every address whose bit is clear in @p used, and gives back the room their text took. */
  void keep(std::uint64_t used) noexcept {
    std::size_t end = 0; // the kept text, moved down in the order it was added
    for (;;) {
      std::size_t next = capacity; // the kept entry with the lowest offset not yet moved
      for (std::size_t i = 0; i < capacity; ++i) {
        const entry &e = entries_[i];
        if (e.used && ((used >> i) & 1U) != 0 && e.offset >= end &&
            (next == capacity || e.offset < entries_[next].offset)) {
          next = i;
        }
      }
      if (next == capacity) {
        break;
      }
      entry &e = entries_[next];
      for (std::size_t k = 0; k < e.size; ++k) {
        text_[end + k] = text_[e.offset + k];
      }
      e.offset = end;
      end += e.size;
    }
    for (std::size_t i = 0; i < capacity; ++i) {
      if (((used >> i) & 1U) == 0) {
        entries_[i] = entry{};
      }
    }
    (void)text_.try_resize(end); // shrinking does not allocate
  }

  /** @brief Forgets every address. */
  void clear() noexcept {
    entries_ = {};
    text_.clear();
  }

private:
  struct entry {
    std::size_t offset{0};
    std::size_t size{0};
    bool used{false};
  };

  [[nodiscard]] string_view text_of(const entry &e) const noexcept RELOCO_LIFETIMEBOUND {
    const reloco::span<const char> text = reloco::span<const char>(text_).subspan(e.offset, e.size);
    return string_view(text.data(), text.size());
  }
  [[nodiscard]] static std::uint16_t number_of(std::size_t index) noexcept {
    return reloco::checked_cast<std::uint16_t>(index + 1).unwrap_or(std::uint16_t{0}); // below capacity: fits
  }

  reloco::array<entry, capacity> entries_{};
  reloco::vector<char> text_;
};

} // namespace microview
