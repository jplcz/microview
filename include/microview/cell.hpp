// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file cell.hpp
 * @brief One character cell of the screen, and how many columns a character takes.
 */

#include "style.hpp"

#include <reloco/lifetime.hpp>

#include <structo/hw/console_width.hpp>

#include <cstdint>

namespace microview {

struct RELOCO_COPYABLE cell {
  char32_t ch{U' '};
  style st{};
  /** @brief Columns this cell's character covers: 1, 2 for a wide character, 0 for the cell a wide one covers. */
  std::uint8_t width{1};
  /** @brief The address the cell links to, numbered in the frame's `link_table` (links.hpp); 0 for none. */
  std::uint16_t link{0};

  [[nodiscard]] friend constexpr bool operator==(const cell &a, const cell &b) noexcept {
    return a.ch == b.ch && a.st == b.st && a.width == b.width && a.link == b.link;
  }
  [[nodiscard]] friend constexpr bool operator!=(const cell &a, const cell &b) noexcept { return !(a == b); }
};

/**
 * @brief Columns a code point takes in a terminal, from Unicode's tables: 0 for controls, combining marks and format
 * characters, 2 for East Asian wide and fullwidth characters and emoji, otherwise 1. structo's `console_char_width`,
 * so microview and structo's terminal emulator agree on every character's width.
 */
[[nodiscard]] constexpr int char_width(char32_t cp) noexcept { return structo::hw::console_char_width(cp); }

} // namespace microview
