// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "window.hpp"

namespace microview {

MICROVIEW_INLINE void window::describe(description &d) const noexcept {
  d.add("window");
  d.add(title_.get());
}

MICROVIEW_INLINE void window::zoom() const noexcept {
  const auto o = owner();
  if (!o || !zoomable_.get()) {
    return;
  }
  if (zoomed_.get()) {
    zoomed_.set(false);
    set_bounds(restore_.get());
  } else {
    restore_.set(bounds());
    zoomed_.set(true);
    set_bounds(rect::at({}, o->size()));
  }
}

MICROVIEW_INLINE void window::close() const noexcept {
  if (const auto o = owner()) {
    o->remove(*this);
  }
}

MICROVIEW_INLINE void window::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse && handle_frame_mouse(e)) {
    return;
  }
  if (moving_.get() && e.kind == event_kind::key) {
    handle_move_key(e);
    return;
  }
  group::handle_event(e);
  if (e.is_key(key::f5) || e.is_command(commands::zoom)) {
    if (zoomable_.get()) {
      e.clear();
      zoom();
    }
    return;
  }
  if (e.is_key(key::f5, modifiers::ctrl) || e.is_command(commands::move_resize)) {
    e.clear();
    start_moving();
    return;
  }
  const bool back = e.is_key(key::back_tab, modifiers::shift) || e.is_key(key::tab, modifiers::shift);
  if (e.is_key(key::tab) || back) { // every stop, inside groups too, round from the last to the first
    e.clear();
    if (!step_focus(!back)) {
      (void)enter_focus(!back);
    }
  } else if (e.is_char(U'w', modifiers::ctrl) || e.is_command(commands::close)) {
    e.clear();
    close();
  } else if ((e.is_key(key::up) || e.is_key(key::down) || e.is_key(key::left) || e.is_key(key::right)) &&
             focus_toward(e.code)) {
    e.clear();
  }
}

MICROVIEW_INLINE bool window::focus_toward(key direction) const noexcept {
  const bool vertical = direction == key::up || direction == key::down;
  const bool forward = direction == key::down || direction == key::right;
  if (!vertical && direction != key::left && direction != key::right) {
    return false;
  }
  point at;
  const reloco::optional<const view &> from = focused_leaf(at);
  if (!from || from.as_ptr() == this) {
    return false;
  }
  const point base = screen_origin();
  const rect here = rect::at(from->screen_origin() - base, from->size());
  // Along: how far past this control's edge; across: how far apart sideways (0 when they overlap that way).
  const auto gap = [](int a0, int a1, int b0, int b1) noexcept {
    return b1 <= a0 ? a0 - b1 : (a1 <= b0 ? b0 - a1 : 0);
  };
  reloco::optional<const view &> best{};
  int best_score = 0;
  for_each_focus_stop([&from, base, vertical, forward, here, &gap, &best, &best_score](const view &v) noexcept {
    if (&v == from.as_ptr()) {
      return;
    }
    const rect r = rect::at(v.screen_origin() - base, v.size());
    const int lead = vertical ? (forward ? r.y - here.y : here.y - r.y) : (forward ? r.x - here.x : here.x - r.x);
    if (lead <= 0) {
      return; // not that way
    }
    const int along =
        vertical ? gap(here.y, here.bottom(), r.y, r.bottom()) : gap(here.x, here.right(), r.x, r.right());
    const int across =
        vertical ? gap(here.x, here.right(), r.x, r.right()) : gap(here.y, here.bottom(), r.y, r.bottom());
    const int score = across * 8 + along; // in line first, then the nearest
    if (!best || score < best_score) {
      best = v;
      best_score = score;
    }
  });
  if (!best) {
    return false;
  }
  best->take_focus();
  return true;
}

MICROVIEW_INLINE void window::draw_background(canvas &c) const noexcept {
  const bool active = focused();
  const theme &t = c.colors();
  const style &frame = dialog_look_.get() ? (active ? t.dialog_frame_active : t.dialog_frame)
                                    : (active ? t.window_frame_active : t.window_frame);
  c.fill(c.bounds(), U' ', dialog_look_.get() ? t.dialog_body : t.window_body);
  c.frame(c.bounds(), frame, active ? frame_kind::double_line : frame_kind::single_line);
  if (!title_.get().empty()) {
    const int width = text_width(title_.get()) + 2;
    const int x = (size().width - width) / 2;
    if (x > 4) {
      (void)c.put({x, 0}, U' ', frame);
      (void)c.text({x + 1, 0}, title_.get(), frame);
      (void)c.put({x + width - 1, 0}, U' ', frame);
    }
  }
  if (active && size().width > 6) {
    (void)c.text({2, 0}, "[■]", frame);
  }
  if (active && zoomable_.get() && size().width > 12) {
    (void)c.text({size().width - 5, 0}, zoomed_.get() ? "[↕]" : "[↑]", frame);
  }
  if (active && resizable_.get() && size().width > 2 && size().height > 2) {
    (void)c.put({size().width - 1, size().height - 1}, U'┘', frame);
  }
  if (moving_.get()) {
    c.frame(c.bounds(), frame, frame_kind::single_line); // a thin frame says "moving"
  }
}

MICROVIEW_INLINE const style &window::body_style(const theme &t) const noexcept {
  return dialog_look_.get() ? t.dialog_body : t.window_body;
}

MICROVIEW_INLINE bool window::handle_frame_mouse(event &e) const noexcept {
  if (dragging_.get() || resizing_.get()) {
    if (e.action == mouse_action::release) {
      dragging_.set(false);
      resizing_.set(false);
    } else if (dragging_.get()) {
      place(bounds().moved(e.pos - grab_.get()));
    } else {
      place({bounds().x, bounds().y, e.pos.x + 1 + grab_.get().x, e.pos.y + 1 + grab_.get().y});
    }
    e.clear();
    return true;
  }
  if (e.action != mouse_action::press || e.button != mouse_button::left) {
    return false;
  }
  const int w = size().width;
  const int h = size().height;
  if (resizable_.get() && e.pos.x == w - 1 && e.pos.y == h - 1) {
    resizing_.set(true);
    grab_.set({w - 1 - e.pos.x, h - 1 - e.pos.y});
    e.clear();
    return true;
  }
  if (e.pos.y != 0) {
    return false;
  }
  if (e.pos.x >= 2 && e.pos.x <= 4) {
    e.clear();
    close();
    return true;
  }
  if (zoomable_.get() && w > 12 && e.pos.x >= w - 5 && e.pos.x <= w - 3) {
    e.clear();
    zoom();
    return true;
  }
  if (e.clicks == 2 && zoomable_.get()) {
    e.clear();
    zoom();
    return true;
  }
  dragging_.set(true);
  grab_.set(e.pos);
  e.clear();
  return true;
}

MICROVIEW_INLINE void window::handle_move_key(event &e) const noexcept {
  const rect b = bounds();
  const bool grow = has(e.mods, modifiers::shift) && resizable_.get();
  const int dx = e.code == key::left ? -1 : (e.code == key::right ? 1 : 0);
  const int dy = e.code == key::up ? -1 : (e.code == key::down ? 1 : 0);
  if (dx != 0 || dy != 0) {
    place(grow ? rect{b.x, b.y, b.width + dx, b.height + dy} : b.moved({dx, dy}));
  } else if (e.is_key(key::enter)) {
    moving_.set(false);
    invalidate();
  } else if (e.is_key(key::escape)) {
    moving_.set(false);
    set_bounds(move_start_.get());
    invalidate();
  }
  e.clear();
}

MICROVIEW_INLINE void window::place(rect r) const noexcept {
  r.width = r.width < min_size_.get().width ? min_size_.get().width : r.width;
  r.height = r.height < min_size_.get().height ? min_size_.get().height : r.height;
  if (const auto o = owner()) {
    const extent area = o->size();
    r.x = r.x > area.width - 4 ? area.width - 4 : (r.x < 4 - r.width ? 4 - r.width : r.x);
    r.y = r.y > area.height - 1 ? area.height - 1 : (r.y < 0 ? 0 : r.y);
  }
  zoomed_.set(false);
  set_bounds(r);
}

MICROVIEW_INLINE MICROVIEW_IMPL(window)

} // namespace microview
