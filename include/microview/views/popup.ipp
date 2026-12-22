// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "popup.hpp"

namespace microview {

// Off the host's stack of open popups while its fields are still there (Rust's Drop): the host would keep a pointer
// to a dead popup, and read it on the next event.
MICROVIEW_INLINE popup::~popup() {
  if (open_.get()) {
    if (const reloco::optional<const view_host &> h = host()) {
      h->close_popup(*this);
    }
  }
}

MICROVIEW_INLINE void popup::handle_popup_event(event &e) const noexcept {
  if ((e.kind == event_kind::mouse && e.action == mouse_action::press && !rect::at({}, size()).contains(e.pos)) ||
      e.is_key(key::escape)) {
    finish(0);
    e.clear();
    return;
  }
  handle_event(e);
}

MICROVIEW_INLINE void menu_popup::handle_popup_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    const std::size_t i = box_.item_at(e.pos);
    if (e.action == mouse_action::move || (e.action == mouse_action::press && i != menu_box::none)) {
      box_.set_current(i);
    }
    if (e.action == mouse_action::release && i != menu_box::none) {
      pick(i);
    } else if (e.action == mouse_action::press && !rect::at({}, size()).contains(e.pos)) {
      finish(0);
    }
    e.clear();
    return;
  }
  if (e.is_key(key::up) || e.is_key(key::down)) {
    box_.move(e.is_key(key::down));
  } else if (e.is_key(key::enter) && box_.current() != menu_box::none) {
    pick(box_.current());
  } else if (e.is_key(key::escape)) {
    finish(0);
  } else if (e.kind == event_kind::key && e.code == key::character) {
    pick(item_with_hotkey(to_lower_ascii(e.ch)));
  }
  e.clear();
}

MICROVIEW_INLINE void list_popup::fit(std::size_t count, int width, int rows) const noexcept {
  const int h = rows_for(count, rows);
  const bool scrolls = count > to_size(h);
  set_bounds({bounds().x, bounds().y, width, h});
  list_.set_bounds({0, 0, scrolls ? width - 1 : width, h});
  bar_.set_bounds({width - 1, 0, 1, h});
  bar_.set_visible(scrolls);
}

MICROVIEW_INLINE void list_popup::configure(reloco::span<const string_view> items, int width, int rows) const noexcept {
  fit(items.size(), width, rows);
  list_.clear_model();
  list_.set_items(items);
  list_.set_current(0);
}

MICROVIEW_INLINE void list_popup::configure(const item_model &model, int width, int rows) const noexcept {
  list_.set_model(model);
  fit(list_.count(), width, rows);
  list_.set_current(0);
}

MICROVIEW_INLINE void list_popup::handle_popup_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    const bool inside = rect::at({}, size()).contains(e.pos);
    if (e.action == mouse_action::press && !inside) {
      finish(0);
      e.clear();
      return;
    }
    const bool on_list = list_.bounds().contains(e.pos);
    handle_event(e);
    if (e.action == mouse_action::release && on_list) {
      finish(commands::ok);
    }
    e.clear();
    return;
  }
  if (e.is_key(key::enter)) {
    finish(commands::ok);
  } else if (e.is_key(key::escape)) {
    finish(0);
  } else {
    handle_event(e);
  }
  e.clear();
}

MICROVIEW_INLINE MICROVIEW_IMPL(popup) MICROVIEW_INLINE MICROVIEW_IMPL(menu_popup) MICROVIEW_INLINE
    MICROVIEW_IMPL(list_popup)

} // namespace microview
