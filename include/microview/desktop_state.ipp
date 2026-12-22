// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "desktop_state.hpp"

namespace microview {

namespace detail::desktop_state {

[[nodiscard]] inline reloco::optional<const window &> find(reloco::span<const tracked_window> windows,
                                                     string_view id) noexcept {
  for (const tracked_window &t : windows) {
    if (t.target && t.id == id) {
      return t.target;
    }
  }
  return reloco::nullopt;
}

// @p r fitted to @p area: no bigger than it, and inside it.
[[nodiscard]] inline rect fit(rect r, extent area) noexcept {
  r.width = r.width < area.width ? r.width : area.width;
  r.height = r.height < area.height ? r.height : area.height;
  r.width = r.width < 1 ? 1 : r.width;
  r.height = r.height < 1 ? 1 : r.height;
  r.x = r.x + r.width > area.width ? area.width - r.width : r.x;
  r.y = r.y + r.height > area.height ? area.height - r.height : r.y;
  r.x = r.x < 0 ? 0 : r.x;
  r.y = r.y < 0 ? 0 : r.y;
  return r;
}

} // namespace detail::desktop_state

MICROVIEW_INLINE void capture_desktop(const application &app, reloco::span<const tracked_window> windows,
                                      desktop_state &out) noexcept {
  out = desktop_state{};
  const class desktop &d = app.desktop(); // read only
  // The desktop's children from the bottom: their place in that order is z.
  int z = 0;
  d.for_each([&windows, &out, &z, &d](const view &v) noexcept {
    for (const tracked_window &t : windows) {
      if (!t.target || t.target.as_ptr() != &v || out.windows.full()) {
        continue;
      }
      window_state s;
      (void)s.id.try_assign(t.id);
      const rect b = t.target->normal_bounds();
      s.x = b.x;
      s.y = b.y;
      s.width = b.width;
      s.height = b.height;
      s.open = true;
      s.zoomed = t.target->zoomed();
      s.z = z;
      (void)out.windows.try_push_back(s);
      if (d.current().as_ptr() == &v) {
        (void)out.focused.try_assign(t.id);
      }
    }
    ++z;
  });
  for (const tracked_window &t : windows) { // the closed ones, with the bounds they had
    if (!t.target || t.target->owner().as_ptr() == &d || out.windows.full()) {
      continue;
    }
    window_state s;
    (void)s.id.try_assign(t.id);
    const rect b = t.target->normal_bounds();
    s.x = b.x;
    s.y = b.y;
    s.width = b.width;
    s.height = b.height;
    (void)out.windows.try_push_back(s);
  }
}

MICROVIEW_INLINE void apply_desktop(const application &app, reloco::span<const tracked_window> windows,
                                    const desktop_state &state) noexcept {
  const class desktop &d = app.desktop();
  const extent area = d.size();
  // Bottom first, so that bringing each to the front leaves them in order.
  int next = -1;
  for (;;) {
    int lowest = 0;
    bool found = false;
    for (const window_state &s : state.windows) { // the lowest z above the last one placed
      if (s.z > next && (!found || s.z < lowest)) {
        lowest = s.z;
        found = true;
      }
    }
    if (!found) {
      break;
    }
    for (const window_state &s : state.windows) {
      if (s.z != lowest) {
        continue;
      }
      const reloco::optional<const window &> w = detail::desktop_state::find(windows, s.id.view());
      if (!w) {
        continue;
      }
      if (w->zoomed()) {
        w->zoom(); // back to normal, to place it
      }
      w->set_bounds(detail::desktop_state::fit({s.x, s.y, s.width, s.height}, area));
      if (!s.open) {
        if (w->owner().as_ptr() == &d) {
          d.remove(*w);
        }
        continue;
      }
      if (w->owner().as_ptr() == &d) {
        d.bring_to_front(*w);
      } else {
        d.insert(*w);
      }
      if (s.zoomed) {
        w->zoom();
      }
    }
    next = lowest;
  }
  if (const reloco::optional<const window &> w = detail::desktop_state::find(windows, state.focused.view());
      w && w->owner().as_ptr() == &d) {
    d.focus(*w);
  }
}

} // namespace microview
