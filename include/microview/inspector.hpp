// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file inspector.hpp
 * @brief `inspector`: a debugging overlay that shows the tree of views on screen, the one picked (its class, id,
 * bounds, flags, layout hints, theme, what it says), where each frame drew, and how long the views took.
 *
 * @code
 * microview::inspector debug(app);  // F12 shows and hides it
 * debug.set_namer([&views](const microview::view &v) noexcept { return views.id_of(v); }); // ids, if any
 * @endcode
 *
 * While shown it takes the keyboard and the mouse: a click picks the view under the pointer; Up and Down go through
 * the tree, Left to the owner, Right to the first child; `f` picks the focused view; `d` shows the areas each frame
 * drew again; `p` moves the panel to the other side; Esc or F12 hides it. It draws over a copy of the frame
 * (`frame_overlay`), so the views never draw again for it, and the areas it shows are theirs alone.
 */

#include "application.hpp"
#include "views/view.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

class RELOCO_POINTER MICROVIEW_API inspector final : public frame_overlay {
public:
  using namer = function<string_view(const view &v)>;

  /** @brief Puts the inspector on @p app, hidden until its key (F12) is pressed. */
  explicit inspector(const application &app RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  ~inspector() override = default;
  inspector(const inspector &) = delete;
  inspector &operator=(const inspector &) = delete;
  inspector(inspector &&) = delete;
  inspector &operator=(inspector &&) = delete;

  /** @brief The key that shows and hides it; F12 by default. */
  void set_toggle_key(key k, modifiers mods = modifiers::none) noexcept {
    toggle_ = k;
    toggle_mods_ = mods;
  }
  /** @brief Names views by their ids (`view_set::id_of`), shown next to them. */
  template <typename F> void set_namer(F &&f) noexcept { namer_ = std::forward<F>(f); }

  void show() noexcept;
  void hide() noexcept;
  [[nodiscard]] bool shown() const noexcept { return shown_; }
  /** @brief Whether the areas each frame drew are shown. */
  void set_damage_shown(bool on) noexcept;
  [[nodiscard]] bool damage_shown() const noexcept { return damage_; }

  /** @brief Picks @p v (it must be on screen). */
  void select(const view &v) noexcept;
  [[nodiscard]] reloco::optional<const view &> selected() const noexcept {
    RELOCO_UNSAFE("overlay_view_leaving moves the selection off a view before it goes: selected_ is null or live") {
      return selected_.as_mut();
    }
  }

  /** @brief The view after @p v in the tree, parents before children (the first after the last). */
  RELOCO_LT_RETURN(app) [[nodiscard]] reloco::optional<const view &> next_of(const view &v) const noexcept;
  /** @brief The view before @p v in the same order (the last before the first). */
  RELOCO_LT_RETURN(app) [[nodiscard]] reloco::optional<const view &> previous_of(const view &v) const noexcept;

  void overlay_event(event &e) noexcept override;
  void draw_overlay(canvas &screen, const frame_info &frame) noexcept override;
  [[nodiscard]] bool overlay_shown() const noexcept override { return shown_; }
  void overlay_view_leaving(const view &v) noexcept override;

private:
  // The application's tree: it borrows the application, not this inspector (Rust: `fn top(&self) -> &'app Group`).
  RELOCO_LT_RETURN(app) [[nodiscard]] const group &top() const noexcept { return app_.screen_group(); }
  [[nodiscard]] std::size_t depth_of(const view &v) const noexcept;
  void step(std::size_t n, bool forward) noexcept;
  void pick_at(point p) noexcept;
  void draw_panel(canvas &panel, const frame_info &frame) noexcept;
  void draw_tree(canvas &panel, int top_row, int rows) noexcept;

  const application &app_ RELOCO_LT(app);
  reloco::value_ptr<const view> selected_{};
  namer namer_{};
  key toggle_{key::f12};
  modifiers toggle_mods_{modifiers::none};
  bool shown_{false};
  bool damage_{false};
  bool panel_left_{false};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "inspector.ipp"
#endif
