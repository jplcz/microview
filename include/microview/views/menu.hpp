// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file menu.hpp
 * @brief `menu_bar`: the line of menus at the top of the screen, with their pull-downs.
 *
 * Menus are constant tables of `menu_item`s, usually `static constexpr`, so they cost no RAM and nothing is built
 * at run time:
 *
 * @code
 * static constexpr reloco::array<microview::menu_item, 3> file_items{{
 *     {"~O~pen...", cmd_open, "F3"},
 *     {}, // a separator
 *     {"E~x~it", microview::commands::quit, "Alt+X"},
 * }};
 * static constexpr reloco::array<microview::menu_item, 2> menus{{
 *     {"~F~ile", 0, {}, file_items.as_span()},
 *     {"~A~bout", cmd_about}, // no items: picking the menu itself sends the command
 * }};
 * microview::menu_bar bar({}, menus.as_span());
 * app.set_menu_bar(bar);
 * @endcode
 *
 * F10 or Alt with a menu's hotkey opens it. While a menu is open it takes all input: Left/Right go to the next
 * menu, Up/Down through the items, Enter or an item's hotkey picks one, Esc closes. With the mouse, press on a
 * menu and release on an item, or click one then the other. Picking an item sends its command like a button does:
 * to the focused window first, then to the application.
 */

#include "view.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>

#include <cstddef>

namespace microview {

struct RELOCO_POINTER menu_item {
  string_view title{};                   ///< `"~O~pen..."`; empty for a separator line.
  command_id command{0};                 ///< Sent when picked.
  string_view hint{};                    ///< A key shown on the right, as `"F3"`.
  reloco::span<const menu_item> items{}; ///< For an entry of the menu bar: its pull-down.
};

/** @brief A pull-down menu: a framed column of items. The menu bar shows one while a menu is open. */
class RELOCO_POINTER MICROVIEW_API menu_box : public view {
public:
  MICROVIEW_OBJECT(menu_box, view);
  void describe(description &d) noexcept override;
  static constexpr std::size_t none = ~std::size_t{0};

  menu_box() noexcept : view({}) { set_shadow(true); }

  /** @brief The size a menu of @p items needs, frame included. */
  [[nodiscard]] static extent size_for(reloco::span<const menu_item> items) noexcept {
    int width = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
      const int hint = items[i].hint.empty() ? 0 : 2 + text_width(items[i].hint);
      const int w = hotkey_text_width(items[i].title) + hint;
      width = w > width ? w : width;
    }
    return {width + 4, to_int(items.size()) + 2};
  }

  void set_items(reloco::span<const menu_item> items RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    items_ = items;
    current_ = none;
    move(true);
    invalidate();
  }
  [[nodiscard]] reloco::span<const menu_item> items() const noexcept { return items_; }

  /** @brief The highlighted item, or `none`. */
  [[nodiscard]] std::size_t current() const noexcept { return current_; }
  void set_current(std::size_t i) noexcept {
    if (i != current_ && (i == none || selectable(i))) {
      current_ = i;
      invalidate();
    }
  }

  /** @brief Highlights the next (or previous) item, skipping separators and wrapping around. */
  void move(bool down) noexcept;

  /** @brief The item at @p local (in the menu's coordinates), or `none` for the frame and separators. */
  [[nodiscard]] std::size_t item_at(point local) const noexcept {
    if (local.x < 1 || local.x >= size().width - 1 || local.y < 1) {
      return none;
    }
    const std::size_t i = to_size(local.y - 1);
    return i < items_.size() && selectable(i) ? i : none;
  }

  void draw(canvas &c) noexcept override;

private:
  [[nodiscard]] bool selectable(std::size_t i) const noexcept { return i < items_.size() && !items_[i].title.empty(); }

  reloco::span<const menu_item> items_{};
  std::size_t current_{none};
};

class RELOCO_POINTER MICROVIEW_API menu_bar : public view {
public:
  MICROVIEW_OBJECT(menu_bar, view);
  static constexpr std::size_t none = ~std::size_t{0};

  /** @brief @p menus (and everything they point to) must outlive the bar. */
  menu_bar(rect bounds, reloco::span<const menu_item> menus RELOCO_LIFETIMEBOUND) noexcept
      : view(bounds), menus_(menus) {}

  /** @brief The open menu's current item, as its pull-down describes it. */
  void describe(description &d) noexcept override;

  /** @brief The menus, each with its pull-down's items. */
  [[nodiscard]] reloco::span<const menu_item> menus() const noexcept { return menus_; }

  /** @brief Whether a menu is open (it then takes all input). */
  [[nodiscard]] bool active() const noexcept { return open_ != none; }
  /** @brief The open menu, or `none`. */
  [[nodiscard]] std::size_t open_menu() const noexcept { return open_; }
  [[nodiscard]] const menu_box &pull_down() const & noexcept RELOCO_LIFETIMEBOUND { return popup_; }
  const menu_box &pull_down() const && = delete;

  /** @brief Opens menu @p i; its pull-down goes into the bar's owner, on top of everything. */
  void open(std::size_t i) noexcept;

  /** @brief Closes the open menu. */
  void close() noexcept {
    if (open_ != none) {
      open_ = none;
      invalidate();
    }
    hide_popup();
  }

  void draw(canvas &c) noexcept override;

  /** @brief F10, or Alt and a menu's hotkey, when nothing else took the key. */
  void handle_hotkey(event &e) noexcept override;

  /** @brief A click on the bar while no menu is open (the position in the bar's coordinates). */
  void handle_event(event &e) noexcept override;

  /**
   * @brief Every key and mouse event while a menu is open, mouse positions in the owner's coordinates. Takes them
   * all; picking an item turns the event into the item's command.
   */
  void handle_menu_event(event &e) noexcept {
    if (e.kind == event_kind::mouse) {
      menu_mouse(e);
    } else if (e.kind == event_kind::key) {
      menu_key(e);
    }
  }

private:
  [[nodiscard]] int title_width(std::size_t i) const noexcept { return hotkey_text_width(menus_[i].title) + 2; }

  [[nodiscard]] int title_x(std::size_t i) const noexcept {
    int x = 1;
    for (std::size_t j = 0; j < i; ++j) {
      x += title_width(j);
    }
    return x;
  }

  [[nodiscard]] std::size_t menu_at(int x) const noexcept {
    for (std::size_t i = 0; i < menus_.size(); ++i) {
      const int left = title_x(i);
      if (x >= left && x < left + title_width(i)) {
        return i;
      }
    }
    return none;
  }

  [[nodiscard]] std::size_t menu_with_hotkey(char32_t ch) const noexcept {
    ch = ch >= U'A' && ch <= U'Z' ? ch - U'A' + U'a' : ch;
    for (std::size_t i = 0; i < menus_.size(); ++i) {
      if (hotkey_of(menus_[i].title) == ch) {
        return i;
      }
    }
    return none;
  }

  // Opens menu i, or sends its command at once when it has no items.
  void activate(std::size_t i, event &e) noexcept {
    if (menus_[i].items.empty()) {
      close();
      send(menus_[i].command, e);
    } else {
      open(i);
      e.clear();
    }
  }

  void send(command_id c, event &e) noexcept {
    if (c != 0) {
      e = event::make_command(c);
    } else {
      e.clear();
    }
  }

  void pick(std::size_t item, event &e) noexcept {
    const reloco::span<const menu_item> items = popup_.items();
    const command_id c = items[item].command;
    close();
    send(c, e);
  }

  void hide_popup() noexcept {
    if (const auto o = popup_.owner()) {
      o->remove(popup_);
    }
  }

  void menu_key(event &e) noexcept;

  void menu_mouse(event &e) noexcept;

  reloco::span<const menu_item> menus_;
  menu_box popup_{};
  std::size_t open_{none};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::menu_box, "microview::menu_box");
RELOCO_TYPE_ID_NAME(microview::menu_bar, "microview::menu_bar");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "menu.ipp"
#endif
