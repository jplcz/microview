// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file tabs.hpp
 * @brief `tab_view`: pages on top of each other, one shown, picked by the tabs above them.
 *
 * @code
 * microview::tab_view tabs({1, 1, 40, 12});
 * microview::tab_page general("~G~eneral");
 * microview::tab_page advanced("~A~dvanced");
 * general.insert(some_check_box);   // in the page's coordinates: (0, 0) is just below the tabs
 * tabs.add_page(general);
 * tabs.add_page(advanced);
 * @endcode
 *
 * Ctrl+PgUp/PgDn, a click on a tab or Alt with a tab's hotkey shows another page. Tab moves the focus through a page's
 * controls, then on to the window's next control.
 */

#include "view.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

/** @brief One page of a tab view: a group with a title for its tab. Tab goes through its controls in order. */
class RELOCO_POINTER MICROVIEW_API tab_page : public group {
public:
  MICROVIEW_OBJECT(tab_page, group);
  ~tab_page() override;
  tab_page(const tab_page &) = delete;
  tab_page &operator=(const tab_page &) = delete;
  tab_page(tab_page &&) = delete;
  tab_page &operator=(tab_page &&) = delete;

  /** @brief @p title, as `"~G~eneral"`, must outlive the page. */
  explicit tab_page(string_view title RELOCO_LIFETIMEBOUND) noexcept : group({}), title_(title) { set_focusable(true); }

  [[nodiscard]] string_view title() const noexcept { return title_; }

private:
  string_view title_;
};

class RELOCO_POINTER MICROVIEW_API tab_view : public group {
public:
  MICROVIEW_OBJECT(tab_view, group);
  explicit tab_view(rect bounds) noexcept : group(bounds) { set_focusable(true); }

  /** @brief Adds @p page (it becomes a child) after the others; the first page added is shown. */
  // a child, unlinked by the group when either is destroyed.
  void add_page(const tab_page &page) const noexcept;

  /** @brief The number of pages. */
  [[nodiscard]] std::size_t pages() const noexcept {
    std::size_t n = 0;
    for_each([&n](const view &) noexcept { ++n; });
    return n;
  }

  /** @brief The page shown, counted from 0 in the order they were added. */
  [[nodiscard]] std::size_t current_page() const noexcept;

  /** @brief Shows page @p index (ignored when there is no such page) and focuses it, unless the strip has the focus. */
  void show_page(std::size_t index) const noexcept;

  /** @brief Whether the strip of tabs has the focus, not the page: then Left and Right change the page. */
  [[nodiscard]] bool on_tab_strip() const noexcept { return !current(); }

  /** @brief Tab comes in on the strip (Shift+Tab on the page's last control). */
  [[nodiscard]] bool enter_focus(bool forward) const noexcept override;

  /** @brief From the strip into the page; through the page; back from its first control onto the strip. */
  [[nodiscard]] bool step_focus(bool forward) const noexcept override;

  void describe(description &d) const noexcept override;

  [[nodiscard]] reloco::optional<point> cursor() const noexcept override;

  void handle_event(event &e) const noexcept override;

  void handle_hotkey(event &e) const noexcept override;

protected:
  void draw_background(canvas &c) const noexcept override;

private:
  // Alt with a tab's hotkey shows its page.
  bool tab_hotkey(event &e) const noexcept;

  using group::insert; // pages go in through add_page only

  // Pages are tab_pages: add_page is the only way in.
  [[nodiscard]] static string_view title_of(const view &v RELOCO_LIFETIMEBOUND) noexcept {
    const reloco::optional<const tab_page &> page = object_cast<tab_page>(v);
    return page ? page->title() : string_view{};
  }

  [[nodiscard]] reloco::optional<const view &> page(std::size_t index) const noexcept;

  // Focuses the shown page's first stop; false if it has none.
  bool enter_page() const noexcept {
    const reloco::optional<const view &> p = page(current_page());
    if (p && p->enter_focus(true)) {
      focus(*p);
      return true;
    }
    return false;
  }

  // Where tab @p index starts on the strip.
  [[nodiscard]] int x_of_tab(std::size_t index) const noexcept;

  [[nodiscard]] std::size_t tab_at(int column) const noexcept;

  /**
   * @brief How far the strip is scrolled, in cells: when the titles are wider than the view, enough to show the
   * current page's tab (with room for the ◄ and ► that mark hidden tabs); 0 when they fit.
   */
  [[nodiscard]] int strip_offset() const noexcept;
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::tab_page, "microview::tab_page");
RELOCO_TYPE_ID_NAME(microview::tab_view, "microview::tab_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "tabs.ipp"
#endif
