// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file theme_json.hpp
 * @brief Themes saved as JSON and read back, without allocating: `save_theme`, `load_theme`.
 *
 * @code
 * static microview::theme mine = microview::theme::classic();
 * static microview::theme_json work; // some 7 KiB: keep it off the stack
 * if (load_theme(text_of_file, work, mine)) app.set_theme(mine);
 * @endcode
 *
 * Each style is an object of `fg`, `bg` and `attrs`:
 * `{"fg": "yellow", "bg": "#1e1e2e", "attrs": ["bold", "underline"]}`. A color is `"default"` (the terminal's),
 * one of the 16 names (`black`, `red`, `green`, `brown`, `blue`, `magenta`, `cyan`, `light_gray`, `dark_gray`,
 * `light_red`, `light_green`, `yellow`, `light_blue`, `light_magenta`, `light_cyan`, `white`), a palette index
 * 16-255 as a decimal string, or `#rrggbb`. The attributes are `bold`, `dim`, `italic`, `underline`, `blink`,
 * `reverse` and `strike`. Styles and members missing from the text keep the values of the theme it is read over.
 */

#include "config.hpp"
#include "theme.hpp"

#include <reloco/inline_string.hpp>
#include <reloco/inline_vector.hpp>
#include <reloco/json_serialize.hpp>
#include <reloco/span.hpp>

#include <cstddef>

namespace microview {

/** @brief A style as text. */
struct style_json {
  reloco::inline_string<16> fg{};
  reloco::inline_string<16> bg{};
  reloco::inline_vector<reloco::inline_string<12>, 7> attrs{};
};

/** @brief A theme as text: what `save_theme` writes and `load_theme` reads. */
struct theme_json {
  style_json desktop{};
  style_json window_body{};
  style_json window_frame{};
  style_json window_frame_active{};
  style_json label{};
  style_json status{};
  style_json status_hotkey{};
  style_json dialog_body{};
  style_json dialog_frame{};
  style_json dialog_frame_active{};
  style_json button{};
  style_json button_focused{};
  style_json button_shadow{};
  style_json cluster{};
  style_json cluster_focused{};
  style_json input{};
  style_json input_focused{};
  style_json list{};
  style_json list_focused{};
  style_json list_selected{};
  style_json scroll_bar{};
  style_json menu{};
  style_json menu_selected{};
  style_json menu_hotkey{};
  style_json shadow{};
  style_json selection{};
  style_json progress{};
  style_json tab{};
  style_json tab_active{};
  style_json hotkey{};
  style_json warning{};
  style_json error{};
  style_json muted{};
  style_json chart{};
  style_json hover{};
  style_json success{};
  style_json syntax_keyword{};
  style_json syntax_type{};
  style_json syntax_value{};
  style_json syntax_string{};
  style_json syntax_comment{};
  style_json syntax_directive{};
  style_json syntax_key{};
};

// reloco's macro declares ADL tag functions taking `const Type *`.
RELOCO_JSON_FIELDS_WITH_DEFAULTS(style_json, fg, bg, attrs)
// reloco's macro declares ADL tag functions taking `const Type *`.
RELOCO_JSON_FIELDS_WITH_DEFAULTS(theme_json, desktop, window_body, window_frame, window_frame_active, label, status,
                                 status_hotkey, dialog_body, dialog_frame, dialog_frame_active, button, button_focused,
                                 button_shadow, cluster, cluster_focused, input, input_focused, list, list_focused,
                                 list_selected, scroll_bar, menu, menu_selected, menu_hotkey, shadow, selection,
                                 progress, tab, tab_active, hotkey, warning, error, muted, chart, hover, success,
                                 syntax_keyword, syntax_type, syntax_value, syntax_string, syntax_comment,
                                 syntax_directive, syntax_key)

/** @brief @p c as text: `default`, a name, a palette index or `#rrggbb`. */
MICROVIEW_API void color_to_text(color c, reloco::inline_string<16> &out) noexcept;
/** @brief The color @p text names; `invalid_argument` if it names none. */
[[nodiscard]] MICROVIEW_API result<color> color_from_text(string_view text) noexcept;

/** @brief Fills @p out with @p t as text. */
MICROVIEW_API void to_theme_json(const theme &t, theme_json &out) noexcept;
/** @brief Makes @p out of @p in; on a bad color or attribute (`invalid_argument`), @p out is left alone. */
[[nodiscard]] MICROVIEW_API result<void> from_theme_json(const theme_json &in, theme &out) noexcept;

/** @brief Writes @p t as JSON into @p out, through @p work; returns the length written. */
[[nodiscard]] inline result<std::size_t> save_theme(const theme &t, theme_json &work, reloco::span<char> out,
                                                    int indent = -1) noexcept {
  to_theme_json(t, work);
  return reloco::write_json(work, out, indent);
}

/**
 * @brief Reads a theme from @p json over @p t (what the text leaves out stays), through @p work. On a failure
 * (bad JSON, an unknown color or attribute) @p t does not change.
 */
[[nodiscard]] inline result<void> load_theme(string_view json, theme_json &work, theme &t) noexcept {
  to_theme_json(t, work);
  if (const auto r = reloco::read_json(json, work); !r) {
    return r;
  }
  return from_theme_json(work, t);
}

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "theme_json.ipp"
#endif
