// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "canvas.hpp"
#include "theme_json.hpp"

#include <reloco/array.hpp>
#include <reloco/error.hpp>
#include <reloco/int_ops.hpp>

namespace microview {

namespace detail::theme_text {

inline constexpr reloco::array<string_view, 16> color_names{
    {"black", "red", "green", "brown", "blue", "magenta", "cyan", "light_gray", "dark_gray", "light_red", "light_green",
     "yellow", "light_blue", "light_magenta", "light_cyan", "white"}};

struct RELOCO_POINTER attr_name {
  string_view name{};
  attr bit{attr::none};
};

inline constexpr reloco::array<attr_name, 7> attr_names{{{"bold", attr::bold},
                                                         {"dim", attr::dim},
                                                         {"italic", attr::italic},
                                                         {"underline", attr::underline},
                                                         {"blink", attr::blink},
                                                         {"reverse", attr::reverse},
                                                         {"strike", attr::strike}}};

inline constexpr string_view hex_digits = "0123456789abcdef";

// The value of digit @p c in @p digits (ASCII letters in either case), or @p digits' size if it is none.
[[nodiscard]] constexpr std::uint32_t digit_value(char c, string_view digits) noexcept {
  std::uint32_t i = 0;
  for (const char d : digits) {
    if (equal_folded(c, d)) {
      return i;
    }
    ++i;
  }
  return i;
}

inline void to_style_json(const style &s, style_json &out) noexcept {
  color_to_text(s.fg, out.fg);
  color_to_text(s.bg, out.bg);
  out.attrs.clear();
  for (const attr_name &a : attr_names) {
    if (has(s.attrs, a.bit)) {
      reloco::inline_string<12> name;
      (void)name.try_assign(a.name); // the longest name fits
      (void)out.attrs.try_push_back(name);
    }
  }
}

[[nodiscard]] inline result<void> from_style_json(const style_json &in, style &out) noexcept {
  const result<color> fg = color_from_text(in.fg.view());
  const result<color> bg = color_from_text(in.bg.view());
  if (!fg || !bg) {
    return reloco::unexpected(error::invalid_argument);
  }
  attr attrs = attr::none;
  for (const reloco::inline_string<12> &name : in.attrs) {
    bool known = false;
    for (const attr_name &a : attr_names) {
      if (a.name == name.view()) {
        attrs = attrs | a.bit;
        known = true;
      }
    }
    if (!known) {
      return reloco::unexpected(error::invalid_argument);
    }
  }
  out = style{*fg, *bg, attrs};
  return {};
}

} // namespace detail::theme_text

MICROVIEW_INLINE void color_to_text(color c, reloco::inline_string<16> &out) noexcept {
  out.clear();
  if (c.is_default()) {
    (void)out.try_assign("default");
    return;
  }
  if (c.type() == color::kind::indexed && c.index() < 16) {
    (void)out.try_assign(detail::theme_text::color_names[c.index()]);
    return;
  }
  if (c.type() == color::kind::indexed) {
    const std::size_t i = c.index();
    if (i >= 100) {
      (void)out.try_push_back(detail::theme_text::hex_digits[i / 100]);
    }
    (void)out.try_push_back(detail::theme_text::hex_digits[i / 10 % 10]);
    (void)out.try_push_back(detail::theme_text::hex_digits[i % 10]);
    return;
  }
  (void)out.try_push_back('#');
  for (unsigned shift = 24; shift > 0;) {
    shift -= 4;
    (void)out.try_push_back(detail::theme_text::hex_digits[(c.rgb_value() >> shift) & 0xFU]);
  }
}

MICROVIEW_INLINE result<color> color_from_text(string_view text) noexcept {
  if (text == "default") {
    return color::terminal_default();
  }
  for (std::size_t i = 0; i < detail::theme_text::color_names.size(); ++i) {
    if (text == detail::theme_text::color_names[i]) {
      return color::indexed(static_cast<std::uint8_t>(i));
    }
  }
  if (text.size() == 7 && text[0] == '#') {
    std::uint32_t v = 0;
    for (std::size_t i = 1; i < 7; ++i) {
      const std::uint32_t d = detail::theme_text::digit_value(text[i], detail::theme_text::hex_digits);
      if (d >= 16) {
        return reloco::unexpected(error::invalid_argument);
      }
      v = (v << 4U) | d;
    }
    const auto byte = [v](unsigned shift) noexcept {
      return reloco::checked_cast<std::uint8_t>((v >> shift) & 0xFFU).unwrap_or(0);
    };
    return color::rgb(byte(16), byte(8), byte(0));
  }
  if (!text.empty() && text.size() <= 3) {
    std::uint32_t v = 0;
    for (const char ch : text) {
      const std::uint32_t d = detail::theme_text::digit_value(ch, detail::theme_text::hex_digits.substr(0, 10));
      if (d >= 10) {
        return reloco::unexpected(error::invalid_argument);
      }
      v = v * 10 + d;
    }
    if (v >= 16 && v <= 255) {
      return color::indexed(reloco::checked_cast<std::uint8_t>(v).unwrap_or(0));
    }
  }
  return reloco::unexpected(error::invalid_argument);
}

MICROVIEW_INLINE void to_theme_json(const theme &t, theme_json &out) noexcept {
  using detail::theme_text::to_style_json;
  to_style_json(t.desktop, out.desktop);
  to_style_json(t.window_body, out.window_body);
  to_style_json(t.window_frame, out.window_frame);
  to_style_json(t.window_frame_active, out.window_frame_active);
  to_style_json(t.label, out.label);
  to_style_json(t.status, out.status);
  to_style_json(t.status_hotkey, out.status_hotkey);
  to_style_json(t.dialog_body, out.dialog_body);
  to_style_json(t.dialog_frame, out.dialog_frame);
  to_style_json(t.dialog_frame_active, out.dialog_frame_active);
  to_style_json(t.button, out.button);
  to_style_json(t.button_focused, out.button_focused);
  to_style_json(t.button_shadow, out.button_shadow);
  to_style_json(t.cluster, out.cluster);
  to_style_json(t.cluster_focused, out.cluster_focused);
  to_style_json(t.input, out.input);
  to_style_json(t.input_focused, out.input_focused);
  to_style_json(t.list, out.list);
  to_style_json(t.list_focused, out.list_focused);
  to_style_json(t.list_selected, out.list_selected);
  to_style_json(t.scroll_bar, out.scroll_bar);
  to_style_json(t.menu, out.menu);
  to_style_json(t.menu_selected, out.menu_selected);
  to_style_json(t.menu_hotkey, out.menu_hotkey);
  to_style_json(t.shadow, out.shadow);
  to_style_json(t.selection, out.selection);
  to_style_json(t.progress, out.progress);
  to_style_json(t.tab, out.tab);
  to_style_json(t.tab_active, out.tab_active);
  to_style_json(t.hotkey, out.hotkey);
  to_style_json(t.warning, out.warning);
  to_style_json(t.error, out.error);
  to_style_json(t.muted, out.muted);
  to_style_json(t.chart, out.chart);
  to_style_json(t.hover, out.hover);
  to_style_json(t.success, out.success);
  to_style_json(t.syntax_keyword, out.syntax_keyword);
  to_style_json(t.syntax_type, out.syntax_type);
  to_style_json(t.syntax_value, out.syntax_value);
  to_style_json(t.syntax_string, out.syntax_string);
  to_style_json(t.syntax_comment, out.syntax_comment);
  to_style_json(t.syntax_directive, out.syntax_directive);
  to_style_json(t.syntax_key, out.syntax_key);
}

MICROVIEW_INLINE result<void> from_theme_json(const theme_json &in, theme &result_theme) noexcept {
  using detail::theme_text::from_style_json;
  theme out = result_theme;
  RELOCO_RETURN_IF_ERROR(from_style_json(in.desktop, out.desktop));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.window_body, out.window_body));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.window_frame, out.window_frame));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.window_frame_active, out.window_frame_active));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.label, out.label));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.status, out.status));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.status_hotkey, out.status_hotkey));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.dialog_body, out.dialog_body));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.dialog_frame, out.dialog_frame));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.dialog_frame_active, out.dialog_frame_active));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.button, out.button));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.button_focused, out.button_focused));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.button_shadow, out.button_shadow));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.cluster, out.cluster));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.cluster_focused, out.cluster_focused));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.input, out.input));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.input_focused, out.input_focused));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.list, out.list));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.list_focused, out.list_focused));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.list_selected, out.list_selected));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.scroll_bar, out.scroll_bar));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.menu, out.menu));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.menu_selected, out.menu_selected));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.menu_hotkey, out.menu_hotkey));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.shadow, out.shadow));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.selection, out.selection));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.progress, out.progress));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.tab, out.tab));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.tab_active, out.tab_active));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.hotkey, out.hotkey));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.warning, out.warning));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.error, out.error));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.muted, out.muted));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.chart, out.chart));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.hover, out.hover));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.success, out.success));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.syntax_keyword, out.syntax_keyword));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.syntax_type, out.syntax_type));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.syntax_value, out.syntax_value));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.syntax_string, out.syntax_string));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.syntax_comment, out.syntax_comment));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.syntax_directive, out.syntax_directive));
  RELOCO_RETURN_IF_ERROR(from_style_json(in.syntax_key, out.syntax_key));
  result_theme = out;
  return {};
}

} // namespace microview
