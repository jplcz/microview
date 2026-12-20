// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "scroller.hpp"

namespace microview {

MICROVIEW_INLINE scroller::~scroller() { set_scroll_bars(reloco::nullopt, reloco::nullopt); }

MICROVIEW_INLINE void scroller::set_content(view &child) noexcept {
  if (const reloco::optional<view &> old = content()) {
    remove(*old);
  }
  child.set_bounds(rect::at({}, child.size()));
  child.set_focusable(true); // keys reach the content's controls through it
  insert(child);
  focus(child);
  scroll_to({0, 0});
}

MICROVIEW_INLINE void scroller::scroll_to(point p) noexcept {
  const reloco::optional<view &> v = content();
  if (!v) {
    return;
  }
  const extent c = v->size();
  const int most_x = c.width > size().width ? c.width - size().width : 0;
  const int most_y = c.height > size().height ? c.height - size().height : 0;
  p.x = p.x < 0 ? 0 : (p.x > most_x ? most_x : p.x);
  p.y = p.y < 0 ? 0 : (p.y > most_y ? most_y : p.y);
  offset_ = p;
  v->set_bounds({-p.x, -p.y, c.width, c.height});
  sync_bars();
}

MICROVIEW_INLINE void scroller::scroll_into_view(rect r) noexcept {
  point p = offset_;
  if (r.right() > p.x + size().width) {
    p.x = r.right() - size().width;
  }
  if (r.x < p.x) {
    p.x = r.x;
  }
  if (r.bottom() > p.y + size().height) {
    p.y = r.bottom() - size().height;
  }
  if (r.y < p.y) {
    p.y = r.y;
  }
  if (p != offset_) {
    scroll_to(p);
  }
}

MICROVIEW_INLINE void scroller::set_scroll_bars(reloco::optional<scroll_bar &> horizontal,
                                                reloco::optional<scroll_bar &> vertical) noexcept {
  unlink_bar(hbar_, hbar(), horizontal.as_ptr());
  unlink_bar(vbar_, vbar(), vertical.as_ptr());
  RELOCO_UNSAFE("a bar and its client unlink each other when either is destroyed (scroll_bar_gone, ~scroller): the bar "
                "is null or live") {
    hbar_ = horizontal.as_ptr();
    vbar_ = vertical.as_ptr();
  }
  if (horizontal) {
    horizontal->set_client(*this);
  }
  if (vertical) {
    vertical->set_client(*this);
  }
  sync_bars();
}

MICROVIEW_INLINE void scroller::scrolled(scroll_bar &bar) noexcept {
  scroll_to(&bar == vbar_.get() ? point{offset_.x, bar.value()} : point{bar.value(), offset_.y});
}

MICROVIEW_INLINE void scroller::scroll_bar_gone(scroll_bar &bar) noexcept {
  if (&bar == vbar_.get()) {
    vbar_ = nullptr;
  }
  if (&bar == hbar_.get()) {
    hbar_ = nullptr;
  }
}

MICROVIEW_INLINE void scroller::handle_event(event &e) noexcept {
  if (e.kind == event_kind::mouse && (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down)) {
    const int d = e.button == mouse_button::wheel_up ? -3 : 3;
    scroll_to(has(e.mods, modifiers::shift) ? point{offset_.x + d, offset_.y} : point{offset_.x, offset_.y + d});
    e.clear();
    return;
  }
  group::handle_event(e);
  if (e.kind == event_kind::key) {
    const int page = size().height > 1 ? size().height - 1 : 1;
    if (e.is_key(key::up) || e.is_key(key::down)) {
      scroll_to({offset_.x, offset_.y + (e.code == key::up ? -1 : 1)});
    } else if (e.is_key(key::left) || e.is_key(key::right)) {
      scroll_to({offset_.x + (e.code == key::left ? -1 : 1), offset_.y});
    } else if (e.is_key(key::page_up) || e.is_key(key::page_down)) {
      scroll_to({offset_.x, offset_.y + (e.code == key::page_up ? -page : page)});
    } else {
      follow_focus();
      return;
    }
    e.clear();
  } else {
    follow_focus();
  }
}

MICROVIEW_INLINE void scroller::follow_focus() noexcept {
  const reloco::optional<view &> v = content();
  const reloco::optional<group &> g = v ? v->as_group() : reloco::nullopt;
  if (!g) {
    return;
  }
  point origin;
  if (const reloco::optional<view &> leaf = g->focused_leaf(origin); leaf && leaf.as_ptr() != g.as_ptr()) {
    scroll_into_view(rect::at(origin, leaf->size()));
  }
}

MICROVIEW_INLINE void scroller::sync_bars() noexcept {
  const reloco::optional<view &> v = content();
  if (!v) {
    return;
  }
  const extent c = v->size();
  if (vbar_) {
    const int most = c.height > size().height ? c.height - size().height : 0;
    vbar()->set_params(offset_.y, 0, most, size().height > 1 ? size().height - 1 : 1);
  }
  if (hbar_) {
    const int most = c.width > size().width ? c.width - size().width : 0;
    hbar()->set_params(offset_.x, 0, most, size().width > 1 ? size().width - 1 : 1);
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(scroller)

} // namespace microview
