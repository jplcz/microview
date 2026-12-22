// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file popup.hpp
 * @brief Popups: views shown on top of everything that take all input until they finish, as a context menu or the
 * drop-down list of a combo box.
 *
 * A view opens one through its host and returns at once; the result comes to a callback from the application's
 * loop, so this works under a reactor too:
 *
 * @code
 * static constexpr reloco::array<microview::menu_item, 2> items{{{"~C~opy", microview::commands::copy},
 *                                                                {"~P~aste", microview::commands::paste}}};
 * microview::open_popup_menu(*this, e.pos, items.as_span(), [this](microview::command_id c) noexcept {
 *   if (c != 0) { run(c); }
 * });
 * @endcode
 *
 * There is no blocking form: microview runs on a reactor, and a nested loop would stall its other work.
 */

#include "list.hpp"
#include "menu.hpp"
#include "view.hpp"

#include <reloco/span.hpp>

#include <cstddef>
#include <utility>

namespace microview {

/** @brief A view that runs on top until it calls `finish`. A press outside it or Esc finishes it with 0. */
class RELOCO_POINTER MICROVIEW_API popup : public group {
public:
  MICROVIEW_OBJECT(popup, group);
  explicit popup(rect bounds) noexcept : group(bounds) {
    set_focusable(true);
    set_shadow(true);
  }
  /** @brief Closes the popup if it is open, so its host does not keep pointing at it. */
  ~popup() override;
  popup(const popup &) = delete;
  popup &operator=(const popup &) = delete;
  popup(popup &&) = delete;
  popup &operator=(popup &&) = delete;

  [[nodiscard]] bool done() const noexcept { return done_.get(); }
  /** @brief What it finished with (0: cancelled). */
  [[nodiscard]] command_id result() const noexcept { return result_.get(); }
  void finish(command_id c) const noexcept {
    result_.set(c);
    done_.set(true);
  }
  /** @brief Makes the popup ready to run again (the host calls it). */
  void restart() const noexcept {
    done_.set(false);
    result_.set(0);
  }
  /** @brief Whether a host shows it (between `open_popup` and its end). */
  [[nodiscard]] bool is_open() const noexcept { return open_.get(); }

  /** @brief Gets every event while the popup runs; mouse positions are in its coordinates, possibly outside it. */
  virtual void handle_popup_event(event &e) const noexcept;

private:
  friend class application; // keeps the stack of open popups in them
  reloco::cell<end_handler> on_end_{};
  reloco::pin_list_hook stack_hook_; // on its host's stack of open popups
  reloco::cell<command_id> result_{0};
  reloco::cell<bool> done_{false};
  reloco::cell<bool> open_{false};
};

/** @brief A menu that pops up where it is asked to: Up/Down, Enter or a hotkey pick an item; so does a mouse click. */
class RELOCO_POINTER MICROVIEW_API menu_popup final : public popup {
public:
  MICROVIEW_OBJECT(menu_popup, popup);
  /** @brief @p items must outlive the popup. */
  explicit menu_popup(reloco::span<const menu_item> items RELOCO_LIFETIMEBOUND = {}) noexcept : popup({}) {
    box_.set_shadow(false); // the popup casts it
    insert(box_);
    set_items(items);
  }

  /** @brief Shows @p items (they must outlive the popup) and takes their size. */
  void set_items(reloco::span<const menu_item> items RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    const extent s = menu_box::size_for(items);
    set_bounds(rect::at(bounds().origin(), s));
    box_.set_bounds(rect::at({}, s));
    box_.set_items(items);
  }

  void handle_popup_event(event &e) const noexcept override;

private:
  [[nodiscard]] std::size_t item_with_hotkey(char32_t ch) const noexcept {
    const reloco::span<const menu_item> items = box_.items();
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (!items[i].title.empty() && hotkey_of(items[i].title) == ch) {
        return i;
      }
    }
    return menu_box::none;
  }

  [[nodiscard]] command_id command_of(std::size_t i) const noexcept {
    const reloco::span<const menu_item> items = box_.items();
    return i < items.size() ? items[i].command : 0;
  }

  void pick(std::size_t i) const noexcept {
    if (const command_id c = command_of(i); c != 0) {
      finish(c);
    }
  }

  menu_box box_;
};

/**
 * @brief Pops up a menu of @p items at @p local (in @p from's coordinates) in the application's own menu popup and
 * returns at once; @p done gets the command picked, or 0. False (and no call) outside an application or while that
 * menu is open already. Works under any loop.
 */
inline bool open_popup_menu(const view &from, point local, reloco::span<const menu_item> items, end_handler done) noexcept {
  const reloco::optional<const view_host &> h = from.host();
  return h && static_cast<bool>(h->open_menu(items, from.screen_origin() + local, std::move(done)));
}

/** @brief A list that pops up below a control (a combo box's drop-down): Enter or a click picks the current item. */
class RELOCO_POINTER MICROVIEW_API list_popup final : public popup {
public:
  MICROVIEW_OBJECT(list_popup, popup);
  /** @brief @p items must outlive the popup; it shows at most @p rows of them at a time. */
  explicit list_popup(reloco::span<const string_view> items RELOCO_LIFETIMEBOUND = {}, int width = 10,
                      int rows = 8) noexcept
      : popup({}), list_({}), bar_({}) {
    list_.set_scroll_bar(bar_);
    insert(list_);
    insert(bar_);
    focus(list_);
    configure(items, width, rows);
  }

  /** @brief Shows @p items (they must outlive the popup), @p width wide and at most @p rows tall, from the top. */
  void configure(reloco::span<const string_view> items RELOCO_LIFETIME_CAPTURE_BY_THIS, int width, int rows) const noexcept;
  /**
   * @brief Shows @p model's top-level rows (`list_box::set_model`), @p width wide and at most @p rows tall, from the
   * top. The popup and the model unlink each other when either goes.
   */
  void configure(const item_model &model, int width, int rows) const noexcept;

  /** @brief The current item: the one picked once the popup finished with `commands::ok`. */
  [[nodiscard]] std::size_t current() const noexcept { return list_.current(); }
  void set_current(std::size_t i) const noexcept { list_.set_current(i); }

  void handle_popup_event(event &e) const noexcept override;

private:
  [[nodiscard]] static int rows_for(std::size_t count, int rows) noexcept {
    const int n = to_int(count);
    return n < 1 ? 1 : (n < rows ? n : rows);
  }
  void fit(std::size_t count, int width, int rows) const noexcept;

  list_box list_;
  scroll_bar bar_;
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::popup, "microview::popup");
RELOCO_TYPE_ID_NAME(microview::menu_popup, "microview::menu_popup");
RELOCO_TYPE_ID_NAME(microview::list_popup, "microview::list_popup");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "popup.ipp"
#endif
