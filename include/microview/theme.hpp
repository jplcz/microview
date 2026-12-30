// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file theme.hpp
 * @brief `theme`: the styles views draw with. A canvas carries the theme, so views need no global palette.
 */

#include "config.hpp"
#include "style.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>

namespace microview {

struct theme {
  style desktop;
  style window_body;
  style window_frame;        ///< An inactive window's frame and title.
  style window_frame_active; ///< The focused window's frame and title.
  style label;
  style status;
  style status_hotkey;
  style dialog_body;
  style dialog_frame;
  style dialog_frame_active;
  style button;
  style button_focused;
  style button_shadow;
  style cluster; ///< Check boxes and radio buttons.
  style cluster_focused;
  style input;
  style input_focused;
  style list;          ///< List box items.
  style list_focused;  ///< The current item while the list has the focus.
  style list_selected; ///< The current item while it does not.
  style scroll_bar;    ///< Arrows, track and thumb.
  style menu;          ///< The menu bar and pull-down menus.
  style menu_selected; ///< The highlighted menu or item.
  style menu_hotkey;   ///< Laid over menu text for `~` hotkeys, as `hotkey` is elsewhere.
  style shadow;        ///< Cells under the shadow of a window, dialog or menu (their characters stay).
  style selection;     ///< Selected text in input lines and editors.
  style progress;      ///< The done part of a progress bar (the rest uses `list`).
  style tab;           ///< A tab title of a tab view.
  style tab_active;    ///< The shown page's tab title.
  // Overlays, like `hotkey`: their `fg` (unless default) and `attrs` go over the style beneath.
  style warning; ///< Warnings: a gauge past its warning threshold, warning lines in a log view.
  style error;   ///< Errors: a gauge past its critical threshold, error lines in a log view.
  style muted;   ///< Secondary text: debug lines in a log view, an editor's line numbers.
  style chart;   ///< Bars and lines of charts and gauges (a default `fg`: the `progress` background).
  style hover;   ///< Under the mouse pointer: a button, a status-line key hint.
  style success; ///< Good news: lines a diff adds, a check that passed.
  // Source code in an editor (`editor::set_syntax`).
  style syntax_keyword;
  style syntax_type;
  style syntax_value; ///< Numbers, named constants and a shell's variables.
  style syntax_string;
  style syntax_comment;
  style syntax_directive; ///< `#include`, decorators, the heads of TOML tables.
  style syntax_key;       ///< The name before `:` or `=`.
  /** @brief How a `~` hotkey letter differs from its surroundings: its `fg` (unless default) and `attrs` are applied
   * over whatever style the text has. */
  style hotkey;

  /** @brief @p base with the hotkey look on top. */
  [[nodiscard]] constexpr style hot(const style &base) const noexcept { return overlay(base, hotkey); }
  /** @brief Whether every style of @p a and @p b is the same. */
  [[nodiscard]] friend constexpr bool operator==(const theme &a, const theme &b) noexcept {
    return a.desktop == b.desktop && a.window_body == b.window_body && a.window_frame == b.window_frame &&
           a.window_frame_active == b.window_frame_active && a.label == b.label && a.status == b.status &&
           a.status_hotkey == b.status_hotkey && a.dialog_body == b.dialog_body && a.dialog_frame == b.dialog_frame &&
           a.dialog_frame_active == b.dialog_frame_active && a.button == b.button &&
           a.button_focused == b.button_focused && a.button_shadow == b.button_shadow && a.cluster == b.cluster &&
           a.cluster_focused == b.cluster_focused && a.input == b.input && a.input_focused == b.input_focused &&
           a.list == b.list && a.list_focused == b.list_focused && a.list_selected == b.list_selected &&
           a.scroll_bar == b.scroll_bar && a.menu == b.menu && a.menu_selected == b.menu_selected &&
           a.menu_hotkey == b.menu_hotkey && a.shadow == b.shadow && a.selection == b.selection &&
           a.progress == b.progress && a.tab == b.tab && a.tab_active == b.tab_active && a.warning == b.warning &&
           a.error == b.error && a.muted == b.muted && a.chart == b.chart && a.hover == b.hover &&
           a.success == b.success && a.syntax_keyword == b.syntax_keyword && a.syntax_type == b.syntax_type &&
           a.syntax_value == b.syntax_value && a.syntax_string == b.syntax_string &&
           a.syntax_comment == b.syntax_comment && a.syntax_directive == b.syntax_directive &&
           a.syntax_key == b.syntax_key && a.hotkey == b.hotkey;
  }
  [[nodiscard]] friend constexpr bool operator!=(const theme &a, const theme &b) noexcept { return !(a == b); }

  /** @brief The colour charts draw with: `chart`'s, else the `progress` background. */
  [[nodiscard]] constexpr color chart_color() const noexcept { return chart.fg.is_default() ? progress.bg : chart.fg; }

  /** @brief @p base with @p over's `fg` (unless default) and `attrs` on top. */
  [[nodiscard]] static constexpr style overlay(const style &base, const style &over) noexcept {
    style s = base;
    if (!over.fg.is_default()) {
      s.fg = over.fg;
    }
    s.attrs = s.attrs | over.attrs;
    return s;
  }

  /** @brief The classic blue-and-gray look, in the 16 basic colors. */
  [[nodiscard]] static constexpr theme classic() noexcept {
    theme t{};
    t.desktop = {color::blue(), color::light_gray(), attr::none};
    t.window_body = {color::yellow(), color::blue(), attr::none};
    t.window_frame = {color::light_gray(), color::blue(), attr::none};
    t.window_frame_active = {color::white(), color::blue(), attr::bold};
    t.label = {color::yellow(), color::blue(), attr::none};
    t.status = {color::black(), color::light_gray(), attr::none};
    t.status_hotkey = {color::red(), color::light_gray(), attr::none};
    t.dialog_body = {color::black(), color::light_gray(), attr::none};
    t.dialog_frame = {color::black(), color::light_gray(), attr::none};
    t.dialog_frame_active = {color::white(), color::light_gray(), attr::bold};
    t.button = {color::black(), color::green(), attr::none};
    t.button_focused = {color::white(), color::green(), attr::bold};
    t.button_shadow = {color::black(), color::light_gray(), attr::none};
    t.cluster = {color::black(), color::cyan(), attr::none};
    t.cluster_focused = {color::white(), color::cyan(), attr::bold};
    t.input = {color::white(), color::blue(), attr::none};
    t.input_focused = {color::yellow(), color::blue(), attr::bold};
    t.list = {color::black(), color::cyan(), attr::none};
    t.list_focused = {color::white(), color::green(), attr::bold};
    t.list_selected = {color::yellow(), color::cyan(), attr::none};
    t.scroll_bar = {color::blue(), color::cyan(), attr::none};
    t.menu = {color::black(), color::light_gray(), attr::none};
    t.menu_selected = {color::black(), color::green(), attr::none};
    t.menu_hotkey = {color::red(), {}, attr::none};
    t.shadow = {color::dark_gray(), color::black(), attr::none};
    t.selection = {color::blue(), color::light_gray(), attr::none};
    t.progress = {color::white(), color::blue(), attr::none};
    t.tab = {color::black(), color::light_gray(), attr::none};
    t.tab_active = {color::white(), color::blue(), attr::bold};
    t.hotkey = {color::yellow(), {}, attr::none};
    t.warning = {color::brown(), {}, attr::none};
    t.error = {color::red(), {}, attr::bold};
    t.muted = {color::dark_gray(), {}, attr::none};
    t.hover = {{}, {}, attr::underline};
    t.success = {color::green(), {}, attr::none};
    t.chart = {color::blue(), {}, attr::none};
    t.syntax_keyword = {color::white(), {}, attr::bold};
    t.syntax_type = {color::light_cyan(), {}, attr::none};
    t.syntax_value = {color::light_magenta(), {}, attr::none};
    t.syntax_string = {color::light_green(), {}, attr::none};
    t.syntax_comment = {color::light_gray(), {}, attr::none};
    t.syntax_directive = {color::light_red(), {}, attr::none};
    t.syntax_key = {color::light_cyan(), {}, attr::none};
    return t;
  }

  /** @brief Light text on black and dark gray, cyan accents: for dark rooms and dark terminal profiles. */
  [[nodiscard]] static constexpr theme dark() noexcept {
    theme t{};
    t.desktop = {color::dark_gray(), color::black(), attr::none};
    t.window_body = {color::light_gray(), color::black(), attr::none};
    t.window_frame = {color::dark_gray(), color::black(), attr::none};
    t.window_frame_active = {color::light_cyan(), color::black(), attr::bold};
    t.label = {color::light_gray(), color::black(), attr::none};
    t.status = {color::light_gray(), color::dark_gray(), attr::none};
    t.status_hotkey = {color::light_cyan(), color::dark_gray(), attr::none};
    t.dialog_body = {color::light_gray(), color::dark_gray(), attr::none};
    t.dialog_frame = {color::light_gray(), color::dark_gray(), attr::none};
    t.dialog_frame_active = {color::light_cyan(), color::dark_gray(), attr::bold};
    t.button = {color::black(), color::cyan(), attr::none};
    t.button_focused = {color::white(), color::cyan(), attr::bold};
    t.button_shadow = {color::black(), color::dark_gray(), attr::none};
    t.cluster = {color::light_gray(), color::dark_gray(), attr::none};
    t.cluster_focused = {color::white(), color::dark_gray(), attr::bold};
    t.input = {color::light_gray(), color::dark_gray(), attr::none};
    t.input_focused = {color::white(), color::dark_gray(), attr::bold};
    t.list = {color::light_gray(), color::black(), attr::none};
    t.list_focused = {color::black(), color::cyan(), attr::none};
    t.list_selected = {color::light_cyan(), color::black(), attr::none};
    t.scroll_bar = {color::dark_gray(), color::black(), attr::none};
    t.menu = {color::light_gray(), color::dark_gray(), attr::none};
    t.menu_selected = {color::black(), color::cyan(), attr::none};
    t.menu_hotkey = {color::light_cyan(), {}, attr::none};
    t.shadow = {color::dark_gray(), color::black(), attr::none};
    t.selection = {color::black(), color::light_gray(), attr::none};
    t.progress = {color::black(), color::cyan(), attr::none};
    t.tab = {color::light_gray(), color::dark_gray(), attr::none};
    t.tab_active = {color::black(), color::cyan(), attr::bold};
    t.hotkey = {color::light_cyan(), {}, attr::none};
    t.warning = {color::yellow(), {}, attr::none};
    t.error = {color::light_red(), {}, attr::bold};
    t.muted = {color::dark_gray(), {}, attr::none};
    t.hover = {{}, {}, attr::underline};
    t.success = {color::light_green(), {}, attr::none};
    t.chart = {color::cyan(), {}, attr::none};
    t.syntax_keyword = {color::light_cyan(), {}, attr::bold};
    t.syntax_type = {color::light_green(), {}, attr::none};
    t.syntax_value = {color::light_magenta(), {}, attr::none};
    t.syntax_string = {color::yellow(), {}, attr::none};
    t.syntax_comment = {color::cyan(), {}, attr::none};
    t.syntax_directive = {color::light_red(), {}, attr::none};
    t.syntax_key = {color::light_cyan(), {}, attr::none};
    return t;
  }

  /** @brief White and yellow on black, black on white for what is focused: the most legible of the themes. */
  [[nodiscard]] static constexpr theme high_contrast() noexcept {
    theme t{};
    const style plain{color::white(), color::black(), attr::none};
    const style strong{color::yellow(), color::black(), attr::bold};
    const style inverse{color::black(), color::white(), attr::none};
    const style inverse_hot{color::black(), color::yellow(), attr::bold};
    t.desktop = plain;
    t.window_body = plain;
    t.window_frame = plain;
    t.window_frame_active = strong;
    t.label = plain;
    t.status = inverse;
    t.status_hotkey = {color::blue(), color::white(), attr::bold};
    t.dialog_body = plain;
    t.dialog_frame = plain;
    t.dialog_frame_active = strong;
    t.button = inverse;
    t.button_focused = inverse_hot;
    t.button_shadow = plain;
    t.cluster = plain;
    t.cluster_focused = strong;
    t.input = {color::white(), color::black(), attr::underline};
    t.input_focused = {color::yellow(), color::black(), attr::underline | attr::bold};
    t.list = plain;
    t.list_focused = inverse_hot;
    t.list_selected = inverse;
    t.scroll_bar = plain;
    t.menu = inverse;
    t.menu_selected = inverse_hot;
    t.menu_hotkey = {color::blue(), {}, attr::bold};
    t.shadow = {color::dark_gray(), color::black(), attr::none};
    t.selection = inverse;
    t.progress = inverse;
    t.tab = plain;
    t.tab_active = inverse_hot;
    t.hotkey = {color::yellow(), {}, attr::underline};
    t.warning = {color::yellow(), {}, attr::bold};
    t.error = {color::light_red(), {}, attr::bold | attr::underline};
    t.muted = {color::light_gray(), {}, attr::none};
    t.hover = {{}, {}, attr::underline | attr::bold};
    t.success = {color::light_green(), {}, attr::bold};
    t.chart = {color::yellow(), {}, attr::none};
    t.syntax_keyword = {color::light_cyan(), {}, attr::bold};
    t.syntax_type = {color::light_green(), {}, attr::none};
    t.syntax_value = {color::light_magenta(), {}, attr::none};
    t.syntax_string = {color::light_green(), {}, attr::none};
    t.syntax_comment = {color::light_gray(), {}, attr::none};
    t.syntax_directive = {color::light_red(), {}, attr::none};
    t.syntax_key = {color::light_cyan(), {}, attr::none};
    return t;
  }

  /** @brief No colors at all: attributes only, for monochrome terminals and LCDs. */
  [[nodiscard]] static constexpr theme monochrome() noexcept {
    theme t{};
    t.window_frame = {{}, {}, attr::dim};
    t.window_frame_active = {{}, {}, attr::bold};
    t.status = {{}, {}, attr::reverse};
    t.status_hotkey = {{}, {}, attr::reverse | attr::bold};
    t.dialog_frame = {{}, {}, attr::dim};
    t.dialog_frame_active = {{}, {}, attr::bold};
    t.button = {{}, {}, attr::reverse};
    t.button_focused = {{}, {}, attr::reverse | attr::bold};
    t.hotkey = {{}, {}, attr::underline};
    t.cluster_focused = {{}, {}, attr::bold};
    t.input = {{}, {}, attr::underline};
    t.input_focused = {{}, {}, attr::underline | attr::bold};
    t.list_focused = {{}, {}, attr::reverse | attr::bold};
    t.list_selected = {{}, {}, attr::reverse};
    t.scroll_bar = {{}, {}, attr::dim};
    t.menu = {{}, {}, attr::reverse};
    t.menu_selected = {{}, {}, attr::bold};
    t.menu_hotkey = {{}, {}, attr::underline};
    t.shadow = {{}, {}, attr::dim};
    t.selection = {{}, {}, attr::reverse};
    t.progress = {{}, {}, attr::reverse};
    t.tab = {{}, {}, attr::dim};
    t.tab_active = {{}, {}, attr::reverse | attr::bold};
    t.warning = {{}, {}, attr::bold};
    t.error = {{}, {}, attr::bold | attr::underline};
    t.muted = {{}, {}, attr::dim};
    t.hover = {{}, {}, attr::underline};
    t.success = {{}, {}, attr::bold};
    t.syntax_keyword = {{}, {}, attr::bold};
    t.syntax_comment = {{}, {}, attr::dim};
    return t;
  }
};

static_assert(sizeof(theme) == 43 * sizeof(style), "theme: a style added must be compared in operator==");

inline constexpr theme default_theme = theme::classic();

/** @brief A built-in theme and its name, for a theme menu or a setting. */
struct RELOCO_POINTER named_theme {
  string_view name;
  theme colors;
};

/** @brief The built-in themes, `classic` first. Pass one to `application::set_theme` (they live forever). */
inline constexpr reloco::array<named_theme, 4> builtin_themes{{{"classic", theme::classic()},
                                                               {"dark", theme::dark()},
                                                               {"high contrast", theme::high_contrast()},
                                                               {"monochrome", theme::monochrome()}}};

} // namespace microview
