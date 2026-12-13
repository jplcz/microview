// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file event.hpp
 * @brief Input events: keys, mouse, resize, and commands views send each other.
 *
 * One flat, trivially copyable struct rather than a variant: events are small, are queued in fixed arrays by
 * backends, and are passed down the view tree by reference. A view that handles an event calls `clear()` so no one
 * else sees it, as in Turbo Vision.
 */

#include "geometry.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>

#include <cstdint>

namespace microview {

/** @brief What an event is. `focus`: the terminal window gained or lost the input focus (`event::gained`), from
 * terminals that report it. */
enum class event_kind : std::uint8_t { none, key, mouse, resize, command, focus };

enum class key : std::uint16_t {
  none,
  character, ///< A printable character: see `event::ch`.
  enter,
  escape,
  backspace,
  tab,
  back_tab,
  insert,
  del,
  home,
  end,
  page_up,
  page_down,
  up,
  down,
  left,
  right,
  f1,
  f2,
  f3,
  f4,
  f5,
  f6,
  f7,
  f8,
  f9,
  f10,
  f11,
  f12,
  menu, ///< The context-menu key (beside the right Ctrl).
};

enum class modifiers : std::uint8_t { none = 0, shift = 1, alt = 2, ctrl = 4 };

[[nodiscard]] constexpr modifiers operator|(modifiers a, modifiers b) noexcept {
  return static_cast<modifiers>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b));
}
[[nodiscard]] constexpr bool has(modifiers set, modifiers m) noexcept {
  return (static_cast<std::uint8_t>(set) & static_cast<std::uint8_t>(m)) != 0;
}

enum class mouse_button : std::uint8_t { none, left, middle, right, wheel_up, wheel_down };
enum class mouse_action : std::uint8_t { press, release, move };

/** @brief Commands are plain numbers; microview's own are below `user_commands`. */
using command_id = std::uint32_t;

namespace commands {
inline constexpr command_id quit = 1;
inline constexpr command_id close = 2;
inline constexpr command_id next_window = 3;
inline constexpr command_id ok = 4;
inline constexpr command_id cancel = 5;
inline constexpr command_id yes = 6;
inline constexpr command_id no = 7;
inline constexpr command_id cut = 8; ///< Clipboard: the focused editor's selection.
inline constexpr command_id copy = 9;
inline constexpr command_id paste = 10;
inline constexpr command_id select_all = 11;
inline constexpr command_id zoom = 12;            ///< The focused window fills its owner, or goes back.
inline constexpr command_id move_resize = 13;     ///< The focused window follows the arrow keys until Enter or Esc.
inline constexpr command_id window_list = 14;     ///< Lists the desktop's windows to pick one.
inline constexpr command_id undo = 15;            ///< The focused editor takes back its last edit.
inline constexpr command_id redo = 16;            ///< The focused editor makes the edit it took back again.
inline constexpr command_id previous_window = 17; ///< Focuses the previous window (the current one goes to the back).
inline constexpr command_id help = 18;            ///< Shows help on the focused view (`application::set_help`).
inline constexpr command_id find = 19;            ///< The focused editor searches as you type, or finds again.
inline constexpr command_id command_palette = 20; ///< Lists every command to run one (`application::set_palette`).
inline constexpr command_id context_menu = 21;    ///< The focused view's context menu (Shift+F10, the Menu key).
inline constexpr command_id focus_hints = 22;     ///< Marks every control of the window with a key that focuses it.
inline constexpr command_id user_commands = 1000;
} // namespace commands

struct RELOCO_COPYABLE event {
  event_kind kind{event_kind::none};
  key code{key::none};
  modifiers mods{modifiers::none};
  mouse_button button{mouse_button::none};
  mouse_action action{mouse_action::press};
  char32_t ch{0};         ///< For `key::character`.
  point pos{};            ///< Mouse position, in the coordinates of the view receiving the event.
  extent size{};          ///< New screen size for `event_kind::resize`.
  command_id command{};   ///< For `event_kind::command`.
  std::uint8_t clicks{1}; ///< For a mouse press: 2 for a double click, 3 for a triple one (the application counts).
  bool gained{false};     ///< For `event_kind::focus`: true when the focus came, false when it went.

  [[nodiscard]] static constexpr event key_press(key k, modifiers m = modifiers::none) noexcept {
    event e;
    e.kind = event_kind::key;
    e.code = k;
    e.mods = m;
    return e;
  }
  [[nodiscard]] static constexpr event character(char32_t c, modifiers m = modifiers::none) noexcept {
    event e = key_press(key::character, m);
    e.ch = c;
    return e;
  }
  [[nodiscard]] static constexpr event mouse(mouse_action a, mouse_button b, point p,
                                             modifiers m = modifiers::none) noexcept {
    event e;
    e.kind = event_kind::mouse;
    e.action = a;
    e.button = b;
    e.pos = p;
    e.mods = m;
    return e;
  }
  [[nodiscard]] static constexpr event resized(extent s) noexcept {
    event e;
    e.kind = event_kind::resize;
    e.size = s;
    return e;
  }
  [[nodiscard]] static constexpr event focus(bool came) noexcept {
    event e;
    e.kind = event_kind::focus;
    e.gained = came;
    return e;
  }
  [[nodiscard]] static constexpr event make_command(command_id c) noexcept {
    event e;
    e.kind = event_kind::command;
    e.command = c;
    return e;
  }

  [[nodiscard]] constexpr bool empty() const noexcept { return kind == event_kind::none; }
  /** @brief Marks the event handled. */
  constexpr void clear() noexcept { kind = event_kind::none; }

  [[nodiscard]] constexpr bool is_key(key k, modifiers m = modifiers::none) const noexcept {
    return kind == event_kind::key && code == k && mods == m;
  }
  [[nodiscard]] constexpr bool is_char(char32_t c, modifiers m = modifiers::none) const noexcept {
    return kind == event_kind::key && code == key::character && ch == c && mods == m;
  }
  [[nodiscard]] constexpr bool is_command(command_id c) const noexcept {
    return kind == event_kind::command && command == c;
  }
};

/**
 * @brief A fixed-capacity FIFO of events, for backends that decode several events from one read. When full, the
 * newest event is dropped.
 */
template <std::uint32_t Capacity> class event_queue {
  static_assert(Capacity > 0 && (Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");

public:
  bool push(const event &e) noexcept {
    if (tail_ - head_ == Capacity) {
      return false;
    }
    items_[tail_++ & (Capacity - 1)] = e;
    return true;
  }
  bool pop(event &out) noexcept {
    if (head_ == tail_) {
      return false;
    }
    out = items_[head_++ & (Capacity - 1)];
    return true;
  }
  [[nodiscard]] bool empty() const noexcept { return head_ == tail_; }

private:
  reloco::array<event, Capacity> items_{};
  std::uint32_t head_{0};
  std::uint32_t tail_{0};
};

} // namespace microview
