// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file style.hpp
 * @brief Colors, text attributes and the conversions backends need to show them with fewer colors.
 *
 * A `color` is the terminal's default, one of the 256 xterm palette entries (0-15 are the classic 16 colors), or a
 * 24-bit RGB value. Views say what they want; each backend degrades it to what it can show (`downgrade`).
 */

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>

#include <cstdint>

namespace microview {

/** @brief How many colors an output can show. */
enum class color_depth : std::uint8_t {
  mono,       ///< Attributes only (bold, reverse, ...).
  ansi8,      ///< The 8 basic colors.
  ansi16,     ///< 8 colors plus their bright variants.
  palette256, ///< The xterm 256-color palette.
  true_color, ///< 24-bit RGB.
};

class RELOCO_COPYABLE color {
public:
  enum class kind : std::uint8_t { terminal_default, indexed, rgb };

  constexpr color() noexcept = default;

  [[nodiscard]] static constexpr color terminal_default() noexcept { return color(); }
  [[nodiscard]] static constexpr color indexed(std::uint8_t index) noexcept { return color(kind::indexed, index); }
  [[nodiscard]] static constexpr color rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept {
    return color(kind::rgb, (std::uint32_t{r} << 16U) | (std::uint32_t{g} << 8U) | b);
  }

  // The classic 16 colors (palette indices 0-15).
  [[nodiscard]] static constexpr color black() noexcept { return indexed(0); }
  [[nodiscard]] static constexpr color red() noexcept { return indexed(1); }
  [[nodiscard]] static constexpr color green() noexcept { return indexed(2); }
  [[nodiscard]] static constexpr color brown() noexcept { return indexed(3); }
  [[nodiscard]] static constexpr color blue() noexcept { return indexed(4); }
  [[nodiscard]] static constexpr color magenta() noexcept { return indexed(5); }
  [[nodiscard]] static constexpr color cyan() noexcept { return indexed(6); }
  [[nodiscard]] static constexpr color light_gray() noexcept { return indexed(7); }
  [[nodiscard]] static constexpr color dark_gray() noexcept { return indexed(8); }
  [[nodiscard]] static constexpr color light_red() noexcept { return indexed(9); }
  [[nodiscard]] static constexpr color light_green() noexcept { return indexed(10); }
  [[nodiscard]] static constexpr color yellow() noexcept { return indexed(11); }
  [[nodiscard]] static constexpr color light_blue() noexcept { return indexed(12); }
  [[nodiscard]] static constexpr color light_magenta() noexcept { return indexed(13); }
  [[nodiscard]] static constexpr color light_cyan() noexcept { return indexed(14); }
  [[nodiscard]] static constexpr color white() noexcept { return indexed(15); }

  [[nodiscard]] constexpr kind type() const noexcept { return kind_; }
  [[nodiscard]] constexpr bool is_default() const noexcept { return kind_ == kind::terminal_default; }
  /** @brief The palette index; only for `kind::indexed`. */
  [[nodiscard]] constexpr std::uint8_t index() const noexcept { return static_cast<std::uint8_t>(value_ & 0xFFU); }
  /** @brief 0xRRGGBB; only for `kind::rgb`. */
  [[nodiscard]] constexpr std::uint32_t rgb_value() const noexcept { return value_; }

  [[nodiscard]] friend constexpr bool operator==(color a, color b) noexcept {
    return a.kind_ == b.kind_ && a.value_ == b.value_;
  }
  [[nodiscard]] friend constexpr bool operator!=(color a, color b) noexcept { return !(a == b); }

private:
  constexpr color(kind k, std::uint32_t v) noexcept : value_(v), kind_(k) {}

  std::uint32_t value_{0};
  kind kind_{kind::terminal_default};
};

/** @brief Text attributes; combine with `|`. */
enum class attr : std::uint16_t {
  none = 0,
  bold = 1U << 0U,
  dim = 1U << 1U,
  italic = 1U << 2U,
  underline = 1U << 3U,
  blink = 1U << 4U,
  reverse = 1U << 5U,
  strike = 1U << 6U,
};

[[nodiscard]] constexpr attr operator|(attr a, attr b) noexcept {
  return static_cast<attr>((static_cast<std::uint16_t>(a) | static_cast<std::uint16_t>(b)) & 0xFFFF);
}
[[nodiscard]] constexpr attr operator&(attr a, attr b) noexcept {
  return static_cast<attr>((static_cast<std::uint16_t>(a) & static_cast<std::uint16_t>(b)) & 0xFFFF);
}
[[nodiscard]] constexpr bool has(attr set, attr a) noexcept { return (set & a) != attr::none; }

struct RELOCO_COPYABLE style {
  color fg{};
  color bg{};
  attr attrs{attr::none};

  [[nodiscard]] friend constexpr bool operator==(const style &a, const style &b) noexcept {
    return a.fg == b.fg && a.bg == b.bg && a.attrs == b.attrs;
  }
  [[nodiscard]] friend constexpr bool operator!=(const style &a, const style &b) noexcept { return !(a == b); }
};

// ---- conversions ------------------------------------------------------------------------------------------------

namespace detail {

[[nodiscard]] constexpr std::uint8_t cube_level(std::uint8_t v) noexcept {
  // xterm cube levels: 0, 95, 135, 175, 215, 255.
  if (v < 48) {
    return 0;
  }
  if (v < 115) {
    return 1;
  }
  return static_cast<std::uint8_t>(((v - 35) / 40) % 6); // 2 to 5 here
}

[[nodiscard]] constexpr std::uint8_t cube_value(std::uint8_t level) noexcept {
  return level == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(55 + (level % 6) * 40);
}

[[nodiscard]] constexpr std::uint32_t channel_distance(std::uint32_t a, std::uint32_t b, unsigned shift) noexcept {
  const std::uint32_t x = (a >> shift) & 0xFFU;
  const std::uint32_t y = (b >> shift) & 0xFFU;
  const std::uint32_t d = x > y ? x - y : y - x;
  return d * d;
}

[[nodiscard]] constexpr std::uint32_t distance2(std::uint32_t a, std::uint32_t b) noexcept {
  return channel_distance(a, b, 16U) + channel_distance(a, b, 8U) + channel_distance(a, b, 0U);
}

} // namespace detail

/** @brief 0xRRGGBB of an xterm palette entry (VGA-like values for 0-15). */
[[nodiscard]] constexpr std::uint32_t palette_rgb(std::uint8_t index) noexcept {
  constexpr reloco::array<std::uint32_t, 16> base{{0x000000, 0xAA0000, 0x00AA00, 0xAA5500, 0x0000AA, 0xAA00AA, 0x00AAAA,
                                                   0xAAAAAA, 0x555555, 0xFF5555, 0x55FF55, 0xFFFF55, 0x5555FF, 0xFF55FF,
                                                   0x55FFFF, 0xFFFFFF}};
  if (index < 16) {
    return base[index];
  }
  if (index < 232) {
    const unsigned i = static_cast<unsigned>(index) - 16U;
    const std::uint32_t r = detail::cube_value(static_cast<std::uint8_t>((i / 36) % 6));
    const std::uint32_t g = detail::cube_value(static_cast<std::uint8_t>((i / 6) % 6));
    const std::uint32_t b = detail::cube_value(static_cast<std::uint8_t>(i % 6));
    return (r << 16U) | (g << 8U) | b;
  }
  const std::uint32_t v = 8U + 10U * ((std::uint32_t{index} - 232U) % 24U);
  return (v << 16U) | (v << 8U) | v;
}

/** @brief The nearest of the first @p count palette entries (16 or 8) to an RGB value. */
[[nodiscard]] constexpr std::uint8_t nearest_basic(std::uint32_t rgb, int count) noexcept {
  std::uint8_t best = 0;
  std::uint32_t best_d = ~std::uint32_t{0};
  for (int i = 0; i < count; ++i) {
    const std::uint32_t d = detail::distance2(rgb, palette_rgb(static_cast<std::uint8_t>(i & 0xFF)));
    if (d < best_d) {
      best_d = d;
      best = static_cast<std::uint8_t>(i & 0xFF);
    }
  }
  return best;
}

/** @brief The nearest xterm 256-palette entry to an RGB value (cube or gray ramp). */
[[nodiscard]] constexpr std::uint8_t nearest_256(std::uint32_t rgb) noexcept {
  const auto r = static_cast<std::uint8_t>((rgb >> 16U) & 0xFFU);
  const auto g = static_cast<std::uint8_t>((rgb >> 8U) & 0xFFU);
  const auto b = static_cast<std::uint8_t>(rgb & 0xFFU);
  const auto cube = static_cast<std::uint8_t>(16 + 36 * (detail::cube_level(r) % 6) + 6 * (detail::cube_level(g) % 6) +
                                              detail::cube_level(b) % 6);
  const unsigned avg = (unsigned{r} + g + b) / 3U;
  const unsigned step = avg > 8U ? (avg - 8U) / 10U : 0U; // 24 gray levels from 8 to 238
  const auto gray = static_cast<std::uint8_t>(232U + (step > 23U ? 23U : step) % 24U);
  return detail::distance2(rgb, palette_rgb(gray)) < detail::distance2(rgb, palette_rgb(cube)) ? gray : cube;
}

/** @brief @p c as the nearest color an output of @p depth can show (the default color stays the default). */
[[nodiscard]] constexpr color downgrade(color c, color_depth depth) noexcept {
  if (c.is_default() || depth == color_depth::true_color) {
    return c;
  }
  if (depth == color_depth::mono) {
    return color::terminal_default();
  }
  if (c.type() == color::kind::indexed && c.index() >= 8 && c.index() < 16 && depth == color_depth::ansi8) {
    return color::indexed(static_cast<std::uint8_t>((c.index() - 8) & 0x7)); // a bright color's plain counterpart
  }
  const std::uint32_t rgb = c.type() == color::kind::rgb ? c.rgb_value() : palette_rgb(c.index());
  switch (depth) {
  case color_depth::palette256:
    return c.type() == color::kind::indexed ? c : color::indexed(nearest_256(rgb));
  case color_depth::ansi16:
    return c.type() == color::kind::indexed && c.index() < 16 ? c : color::indexed(nearest_basic(rgb, 16));
  case color_depth::ansi8:
  case color_depth::mono:
  case color_depth::true_color:
    break;
  }
  return c.type() == color::kind::indexed && c.index() < 8 ? c : color::indexed(nearest_basic(rgb, 8));
}

/** @brief 0xRRGGBB to draw @p c with; @p fallback for the default color. */
[[nodiscard]] constexpr std::uint32_t to_rgb(color c, std::uint32_t fallback) noexcept {
  switch (c.type()) {
  case color::kind::rgb:
    return c.rgb_value();
  case color::kind::indexed:
    return palette_rgb(c.index());
  case color::kind::terminal_default:
    break;
  }
  return fallback;
}

} // namespace microview
