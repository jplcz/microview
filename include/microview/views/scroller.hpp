// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file scroller.hpp
 * @brief `scroller`: a window onto a view larger than the space it has.
 *
 * @code
 * microview::group form({0, 0, 60, 40});   // a tall form, its controls inserted into it
 * microview::scroller view({1, 1, 30, 10});
 * microview::scroll_bar vbar({31, 1, 1, 10});
 * view.set_content(form);
 * view.set_scroll_bars(reloco::nullopt, vbar);
 * @endcode
 *
 * The content keeps its size and moves under the scroller. The wheel scrolls it (Shift: sideways), and so do the
 * arrows and PgUp/PgDn the content leaves alone; moving the focus inside the content scrolls the focused view into
 * sight.
 */

#include "list.hpp"
#include "view.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/value_ptr.hpp>

namespace microview {

class RELOCO_POINTER MICROVIEW_API scroller : public group, public scroll_client {
public:
  MICROVIEW_OBJECT(scroller, group);
  explicit scroller(rect bounds) noexcept : group(bounds) { set_focusable(true); }
  ~scroller() override;
  scroller(const scroller &) = delete;
  scroller &operator=(const scroller &) = delete;
  scroller(scroller &&) = delete;
  scroller &operator=(scroller &&) = delete;

  /**
   * @brief Shows @p child (the size it has now), scrolled to its top left; it becomes the scroller's child, and
   * focusable, so that keys reach the controls in it.
   */
  // a child, unlinked by the group when either is destroyed.
  void set_content(view &child) noexcept;

  /** @brief The content: the scroller's child (found, not kept, so it may be destroyed first). */
  [[nodiscard]] reloco::optional<view &> content() noexcept { return first_child(); }

  /** @brief The top-left point of the content shown. */
  [[nodiscard]] point offset() const noexcept { return offset_; }

  /** @brief Scrolls so that @p p of the content is at the top left (clamped so no space shows past its end). */
  void scroll_to(point p) noexcept;

  /** @brief Scrolls the least that brings @p r (in the content's coordinates) into sight. */
  void scroll_into_view(rect r) noexcept;

  /** @brief Follows and moves @p horizontal and @p vertical (either may be null) until any of them is destroyed. */
  // the scroller and its bars unlink each other when either is destroyed.
  void set_scroll_bars(reloco::optional<scroll_bar &> horizontal RELOCO_LIFETIME_CAPTURE_BY_THIS,
                       reloco::optional<scroll_bar &> vertical RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;

  void scrolled(scroll_bar &bar) noexcept override;

  void scroll_bar_gone(scroll_bar &bar) noexcept override;

  void handle_event(event &e) noexcept override;

private:
  // Brings the focused view inside the content into sight, after the focus may have moved.
  void follow_focus() noexcept;

  void sync_bars() noexcept;

  // Takes @p current (whose bar is @p old) off its bar, unless that bar is @p replacement.
  static void unlink_bar(reloco::value_ptr<scroll_bar> &current, reloco::optional<scroll_bar &> old,
                         const scroll_bar *replacement) noexcept {
    if (old && old.as_ptr() != replacement) {
      current = nullptr;
      old->clear_client();
    }
  }

  [[nodiscard]] reloco::optional<scroll_bar &> hbar() const noexcept {
    RELOCO_UNSAFE("a bar and its client unlink each other when either is destroyed (scroll_bar_gone, ~scroller): the "
                  "bar is null or live") {
      return hbar_.as_mut();
    }
  }
  [[nodiscard]] reloco::optional<scroll_bar &> vbar() const noexcept {
    RELOCO_UNSAFE("a bar and its client unlink each other when either is destroyed (scroll_bar_gone, ~scroller): the "
                  "bar is null or live") {
      return vbar_.as_mut();
    }
  }
  reloco::value_ptr<scroll_bar> hbar_{};
  reloco::value_ptr<scroll_bar> vbar_{};
  point offset_{};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::scroller, "microview::scroller");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "scroller.ipp"
#endif
