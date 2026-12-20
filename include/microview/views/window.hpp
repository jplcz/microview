// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file window.hpp
 * @brief `window`: a framed, titled, movable group. Children use the window's coordinates, frame included, so the
 * client area starts at (1, 1).
 *
 * Drag the title bar with the mouse to move it; click `[■]` or press Ctrl+W to close it, which takes it out of its
 * owner (the object itself stays yours).
 */

#include "view.hpp"

namespace microview {

class RELOCO_POINTER MICROVIEW_API window : public group {
public:
  MICROVIEW_OBJECT(window, group);
  void describe(description &d) noexcept override;
  /** @brief @p title must outlive the window (a literal, typically). */
  window(rect bounds, string_view title RELOCO_LIFETIMEBOUND) noexcept : group(bounds), title_(title) {
    set_focusable(true);
    set_shadow(true);
  }

  [[nodiscard]] string_view title() const noexcept { return title_; }
  void set_title(string_view t RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    title_ = t;
    invalidate({0, 0, size().width, 1});
  }
  /** @brief The area inside the frame, in the window's coordinates. */
  [[nodiscard]] rect client() const noexcept { return rect{0, 0, size().width, size().height}.inset(1); }

  [[nodiscard]] reloco::optional<window &> as_window() noexcept RELOCO_LIFETIMEBOUND override { return *this; }

  /** @brief Whether dragging the bottom-right corner (or Shift+arrows in move mode) resizes the window. */
  [[nodiscard]] bool resizable() const noexcept { return resizable_; }
  void set_resizable(bool r) noexcept {
    resizable_ = r;
    invalidate();
  }
  /** @brief Whether the window has a zoom button and answers F5 / `commands::zoom`. */
  [[nodiscard]] bool zoomable() const noexcept { return zoomable_; }
  void set_zoomable(bool z) noexcept {
    zoomable_ = z;
    invalidate();
  }
  /** @brief The smallest size resizing leaves; 8 by 3 by default. */
  void set_minimum_size(extent s) noexcept { min_size_ = s; }

  /** @brief The bounds the window has when not zoomed (those it goes back to, while zoomed). */
  [[nodiscard]] rect normal_bounds() const noexcept { return zoomed_ ? restore_ : bounds(); }
  /** @brief Whether the window fills its owner after `zoom()`. */
  [[nodiscard]] bool zoomed() const noexcept { return zoomed_; }
  /** @brief Fills the owner, or goes back to the bounds it had before. */
  void zoom() noexcept;

  /** @brief Whether the window is in keyboard move/resize mode (Ctrl+F5). */
  [[nodiscard]] bool moving() const noexcept { return moving_; }
  /** @brief Starts keyboard move/resize mode: arrows move, Shift+arrows resize, Enter keeps, Esc goes back. */
  void start_moving() noexcept {
    moving_ = true;
    move_start_ = bounds();
    invalidate();
  }

  /** @brief Takes the window out of its owner (a dialog ends with `cancel` instead). */
  virtual void close() noexcept;

  /**
   * @brief Arrow keys the focused control leaves alone (a button's, a check box's) move the focus to the nearest
   * stop that way: Up, Down, Left or Right in @p direction. False when there is none, or @p direction is not an
   * arrow.
   */
  bool focus_toward(key direction) noexcept;

  void handle_event(event &e) noexcept override;

protected:
  void draw_background(canvas &c) noexcept override;

  [[nodiscard]] const style &body_style(const theme &t RELOCO_LIFETIMEBOUND) const noexcept override;

  /** @brief Draws with the dialog styles (gray) instead of the window ones. */
  void set_dialog_look(bool d) noexcept {
    dialog_look_ = d;
    invalidate();
  }

private:
  // Title-bar dragging, corner resizing, and the close and zoom buttons. Returns whether the event was the frame's.
  bool handle_frame_mouse(event &e) noexcept;

  // Keyboard move/resize mode: every key is the mode's.
  void handle_move_key(event &e) noexcept;

  // Moves or resizes to @p r, no smaller than the minimum and with the title bar still reachable in the owner.
  void place(rect r) noexcept;

  string_view title_;
  point grab_{};
  rect restore_{};
  rect move_start_{};
  extent min_size_{8, 3};
  bool dragging_{false};
  bool resizing_{false};
  bool moving_{false};
  bool zoomed_{false};
  bool resizable_{true};
  bool zoomable_{true};
  bool dialog_look_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::window, "microview::window");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "window.ipp"
#endif
