// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file key_bindings.hpp
 * @brief Key bindings: tables that turn keys into commands, which a program can replace.
 *
 * @code
 * static constexpr microview::key_binding my_keys[] = {
 *     microview::bind_char(U'x', microview::modifiers::alt, microview::commands::quit),
 *     microview::bind_key(microview::key::f2, microview::modifiers::none, save_command,
 * microview::binding_scope::global), microview::bind_key(microview::key::f6, microview::modifiers::none,
 * microview::commands::next_window),
 * };
 * app.set_key_bindings(my_keys);
 * @endcode
 *
 * There are two tables:
 *
 * - **The application's** (`application::set_key_bindings`, `default_key_bindings` to start with). A `global`
 *   binding turns the key into its command before any view sees it, so it works even in an editor or a terminal
 *   view. Any other binding applies only to a key no view took. The command then goes to the focused window first,
 *   like a button's, and on to `application::handle_unhandled`.
 * - **The editing keys** (`application::set_edit_key_bindings`, `default_edit_key_bindings`): what the editor and
 *   the input line read as cut, copy, paste, select all, undo and redo. They also take those commands directly,
 *   so a global binding of the application can send them too.
 *
 * A binding matches a key with exactly the modifiers given. Characters typed with Ctrl or Alt arrive as the
 * character with that modifier (`Ctrl+Q` is `bind_char(U'q', modifiers::ctrl, ...)`).
 */

#include "config.hpp"
#include "event.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/span.hpp>

namespace microview {

/** @brief When a binding applies: before the views see the key, or only to a key none of them took. */
enum class binding_scope : std::uint8_t { unhandled, global };

/** @brief One key and the command it stands for. */
struct RELOCO_COPYABLE key_binding {
  key code{key::none}; ///< `key::character` for a character, with `ch`.
  char32_t ch{0};
  modifiers mods{modifiers::none};
  command_id command{0};
  binding_scope scope{binding_scope::unhandled};

  /** @brief Whether @p e is this key with exactly these modifiers. */
  [[nodiscard]] constexpr bool matches(const event &e) const noexcept {
    if (e.kind != event_kind::key || e.mods != mods || e.code != code) {
      return false;
    }
    return code != key::character || e.ch == ch;
  }
};

[[nodiscard]] constexpr key_binding bind_key(key k, modifiers m, command_id c,
                                             binding_scope scope = binding_scope::unhandled) noexcept {
  return key_binding{k, 0, m, c, scope};
}
[[nodiscard]] constexpr key_binding bind_char(char32_t ch, modifiers m, command_id c,
                                              binding_scope scope = binding_scope::unhandled) noexcept {
  return key_binding{key::character, ch, m, c, scope};
}

/** @brief The command @p e is bound to in @p table with @p scope, or 0; the first match wins. */
[[nodiscard]] constexpr command_id bound_command(reloco::span<const key_binding> table, const event &e,
                                                 binding_scope scope) noexcept {
  for (const key_binding &b : table) {
    if (b.scope == scope && b.matches(e)) {
      return b.command;
    }
  }
  return 0;
}

/** @brief The first binding of @p command in @p table, for showing the shortcut (in a menu, say); none if none. */
[[nodiscard]] inline reloco::optional<key_binding> binding_of(reloco::span<const key_binding> table,
                                                              command_id command) noexcept {
  for (const key_binding &b : table) {
    if (b.command == command) {
      return b;
    }
  }
  return reloco::nullopt;
}

/** @brief The application's keys by default: Alt+X and Ctrl+Q quit, F6 and Shift+F6 cycle windows, Alt+0 lists
 * them, F1 shows help, Ctrl+Shift+P opens the command palette, Shift+F10 or the Menu key the focused view's context
 * menu, Ctrl+G marks the window's controls to jump to one. */
inline constexpr reloco::array<key_binding, 11> default_key_bindings{{
    bind_key(key::f10, modifiers::shift, commands::context_menu),
    bind_key(key::menu, modifiers::none, commands::context_menu),
    bind_char(U'g', modifiers::ctrl, commands::focus_hints),
    bind_key(key::f1, modifiers::none, commands::help),
    bind_char(U'p', modifiers::ctrl | modifiers::shift, commands::command_palette),
    bind_char(U'P', modifiers::ctrl | modifiers::shift, commands::command_palette),
    bind_char(U'x', modifiers::alt, commands::quit),
    bind_char(U'q', modifiers::ctrl, commands::quit),
    bind_key(key::f6, modifiers::none, commands::next_window),
    bind_key(key::f6, modifiers::shift, commands::previous_window),
    bind_char(U'0', modifiers::alt, commands::window_list),
}};

/** @brief The editing keys by default: Ctrl+X/C/V/A, Shift+Del, Ctrl+Ins, Shift+Ins, Ctrl+Z, Ctrl+Y or
 * Ctrl+Shift+Z, and Ctrl+F to search as you type (again: the next match). */
inline constexpr reloco::array<key_binding, 12> default_edit_key_bindings{{
    bind_char(U'f', modifiers::ctrl, commands::find),
    bind_char(U'z', modifiers::ctrl, commands::undo),
    bind_char(U'y', modifiers::ctrl, commands::redo),
    bind_char(U'z', modifiers::ctrl | modifiers::shift, commands::redo),
    bind_char(U'Z', modifiers::ctrl | modifiers::shift, commands::redo),
    bind_char(U'x', modifiers::ctrl, commands::cut),
    bind_key(key::del, modifiers::shift, commands::cut),
    bind_char(U'c', modifiers::ctrl, commands::copy),
    bind_key(key::insert, modifiers::ctrl, commands::copy),
    bind_char(U'v', modifiers::ctrl, commands::paste),
    bind_key(key::insert, modifiers::shift, commands::paste),
    bind_char(U'a', modifiers::ctrl, commands::select_all),
}};

/**
 * @brief The key a name such as `"F10"`, `"Alt+X"` or `"Ctrl+PgUp"` stands for, as a key event: the names a status line
 * shows. Modifiers `Ctrl+`, `Alt+`, `Shift+`; keys `F1`-`F12`, `Enter`, `Esc`, `Tab`, `Backspace`, `Ins`, `Del`,
 * `Home`, `End`, `PgUp`, `PgDn`, `Menu`, the arrows (`Up`, `Down`, `Left`, `Right`), `Space`, or one character (a
 * letter with Ctrl or Alt in lower case, as bindings take it). Case does not matter. None for anything else.
 */
[[nodiscard]] MICROVIEW_API reloco::optional<event> key_event_of(string_view name) noexcept;

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "key_bindings.ipp"
#endif
