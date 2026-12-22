// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file palette.hpp
 * @brief `command_palette`: every command by name, filtered as you type, to run one without its menu or key.
 *
 * The application opens it for `commands::command_palette` (Ctrl+Shift+P by default) with the menu bar's items and
 * the entries given to `application::set_palette`, and sends the command picked where a menu's would go.
 * Typing keeps the entries whose titles hold the typed characters in order, in either case (`"sa"` finds
 * "~S~ave ~a~s..."); Up, Down, PgUp and PgDn move in the list, Enter runs the current entry and Esc closes it.
 */

#include "controls.hpp"
#include "list.hpp"
#include "menu.hpp"
#include "popup.hpp"

#include <reloco/allocator.hpp>
#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/vector.hpp>

namespace microview {

/** @brief A command for the palette: its title (`~` hotkey marks are left out), command and key hint. */
struct RELOCO_POINTER palette_entry {
  string_view title{};
  command_id command{0};
  string_view hint{}; ///< A key, as `"Ctrl+S"`; shown on the right.
};

namespace detail {

/** @brief Whether every byte of @p query is in @p title in order, ASCII letters in either case, `~` left out. */
[[nodiscard]] constexpr bool palette_matches(string_view title, string_view query) noexcept {
  std::size_t q = 0;
  for (std::size_t i = 0; i < title.size() && q < query.size(); ++i) {
    if (title[i] != '~' && equal_folded(title[i], query[q])) {
      ++q;
    }
  }
  return q == query.size();
}

} // namespace detail

class RELOCO_OWNER MICROVIEW_API command_palette final : public popup {
public:
  MICROVIEW_OBJECT(command_palette, popup);
  explicit command_palette(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : popup({}), all_(std::in_place, alloc), shown_(std::in_place, alloc), input_({}, query_.as_span()), list_(*this) {
    insert(input_);
    insert(list_);
    focus(input_);
  }

  /**
   * @brief The entries: @p extra first, then each item of @p menus (a menu bar's) and their pull-downs that has a
   * command, each command once. False if there was no memory for them all.
   */
  [[nodiscard]] bool set_entries(reloco::span<const palette_entry> extra RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                 reloco::span<const menu_item> menus RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept;

  /** @brief Takes @p width columns and at most @p rows of entries. */
  void configure(int width, int rows) const noexcept {
    width = width < 12 ? 12 : width;
    rows = rows < 1 ? 1 : rows;
    set_bounds(rect::at(bounds().origin(), {width, rows + 4}));
    input_.set_bounds({2, 1, width - 4, 1});
    list_.set_bounds({1, 3, width - 2, rows});
    list_.items_changed();
  }

  /** @brief What was typed. */
  [[nodiscard]] reloco::cell_ref<string_view> query() const noexcept RELOCO_LIFETIMEBOUND { return input_.text(); }
  /** @brief The entries that match it, in order. */
  [[nodiscard]] reloco::cell_ref<reloco::span<const palette_entry>> shown() const & noexcept RELOCO_LIFETIMEBOUND {
    return shown_.borrow().map([](const reloco::vector<palette_entry> &shown) noexcept {
      return reloco::span<const palette_entry>(shown.data(), shown.size());
    });
  }
  reloco::span<const palette_entry> shown() const && = delete;
  [[nodiscard]] std::size_t current() const noexcept { return list_.current(); }

  void handle_popup_event(event &e) const noexcept override;

protected:
  void draw_background(canvas &c) const noexcept override;

private:
  // The list of matching entries: each title without its `~` marks, its key on the right.
  class RELOCO_POINTER MICROVIEW_API entry_list final : public list_box {
  public:
    MICROVIEW_OBJECT(entry_list, list_box);
    explicit entry_list(const command_palette &owner RELOCO_LIFETIMEBOUND) noexcept : list_box({}), owner_(&owner) {
      set_focusable(false); // the input line keeps the focus; keys reach the list through the palette
    }
    [[nodiscard]] std::size_t count() const noexcept override { const auto shown = owner().shown_.borrow();
      return shown->size();
    }
    RELOCO_LT_RETURN(owner)
    [[nodiscard]] reloco::cell_ref<string_view> item_text(std::size_t index) const noexcept override;
    void draw_item(canvas &row, std::size_t index, const style &st) const noexcept override;

  private:
    // The palette this list is a member of.
    [[nodiscard]] const command_palette &owner() const noexcept {
      RELOCO_UNSAFE("owner_ is the palette this list is a member of: it lives as long as the list") { return *owner_; }
    }

    reloco::value_ptr<const command_palette> owner_ RELOCO_LT(owner);
  };

  [[nodiscard]] bool add(const palette_entry &e) const noexcept;

  // Shows the entries matching what was typed, the first of them current.
  bool refilter() const noexcept;

  void run_current() const noexcept {
    const auto shown = shown_.borrow();
    if (list_.current() < shown->size()) {
      finish((*shown)[list_.current()].command);
    }
  }

  reloco::ref_cell<reloco::vector<palette_entry>> all_{};
  reloco::ref_cell<reloco::vector<palette_entry>> shown_{};
  reloco::array<char, 64> query_{};
  input_line input_;
  entry_list list_;
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::command_palette, "microview::command_palette");
RELOCO_TYPE_ID_NAME(microview::command_palette::entry_list, "microview::command_palette::entry_list");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "palette.ipp"
#endif
