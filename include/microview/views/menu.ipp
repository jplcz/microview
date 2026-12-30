// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "menu.hpp"

namespace microview {

MICROVIEW_INLINE void menu_box::describe(description &d) const noexcept {
  d.add("menu");
  if (current_.get() < items_.get().size()) {
    d.add(items_.get()[current_.get()].title);
    d.add(items_.get()[current_.get()].hint);
  }
}

MICROVIEW_INLINE void menu_box::move(bool down) const noexcept {
  const std::size_t n = items_.get().size();
  std::size_t i = current_.get();
  for (std::size_t step = 0; step < n; ++step) {
    if (down) {
      i = i == none || i + 1 >= n ? 0 : i + 1;
    } else {
      i = i == none || i == 0 ? n - 1 : i - 1;
    }
    if (selectable(i)) {
      set_current(i);
      return;
    }
  }
}

MICROVIEW_INLINE void menu_box::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  c.fill(c.bounds(), U' ', t.menu);
  c.frame(c.bounds(), t.menu);
  const int w = size().width;
  for (std::size_t i = 0; i < items_.get().size(); ++i) {
    const int y = to_int(i) + 1;
    const menu_item &item = items_.get()[i];
    if (item.title.empty()) {
      (void)c.put({0, y}, U'├', t.menu);
      c.fill({1, y, w - 2, 1}, U'─', t.menu);
      (void)c.put({w - 1, y}, U'┤', t.menu);
      continue;
    }
    const style &st = i == current_.get() ? t.menu_selected : t.menu;
    c.fill({1, y, w - 2, 1}, U' ', st);
    (void)c.hotkey_text({2, y}, item.title, st, theme::overlay(st, t.menu_hotkey));
    if (!item.hint.empty()) {
      (void)c.text({w - 2 - text_width(item.hint), y}, item.hint, st);
    }
  }
}

MICROVIEW_INLINE void menu_bar::describe(description &d) const noexcept {
  if (active()) {
    popup_.describe(d);
  }
}

MICROVIEW_INLINE void menu_bar::open(std::size_t i) const noexcept {
  if (i >= menus_.size()) {
    return;
  }
  open_.set(i);
  invalidate();
  const reloco::span<const menu_item> items = menus_[i].items;
  if (items.empty()) {
    hide_popup();
    return;
  }
  popup_.set_items(items);
  const extent s = menu_box::size_for(items);
  int x = bounds().x + title_x(i);
  if (const auto o = owner()) {
    if (x + s.width > o->size().width) {
      x = o->size().width - s.width > 0 ? o->size().width - s.width : 0;
    }
    popup_.set_bounds({x, bounds().bottom(), s.width, s.height});
    if (!popup_.owner()) {
      o->insert(popup_);
    } else {
      o->bring_to_front(popup_);
    }
  }
}

MICROVIEW_INLINE void menu_bar::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  c.fill(c.bounds(), U' ', t.menu);
  for (std::size_t i = 0; i < menus_.size(); ++i) {
    const int x = title_x(i);
    const style &st = i == open_.get() ? t.menu_selected : t.menu;
    c.fill({x, 0, title_width(i), 1}, U' ', st);
    (void)c.hotkey_text({x + 1, 0}, menus_[i].title, st, theme::overlay(st, t.menu_hotkey));
  }
}

MICROVIEW_INLINE void menu_bar::handle_hotkey(event &e) const noexcept {
  if (e.is_key(key::f10)) {
    open(0);
    e.clear();
  } else if (e.kind == event_kind::key && e.code == key::character && e.mods == modifiers::alt) {
    const std::size_t i = menu_with_hotkey(e.ch);
    if (i != none) {
      activate(i, e);
    }
  }
}

MICROVIEW_INLINE void menu_bar::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse && e.action == mouse_action::press && e.button == mouse_button::left) {
    const std::size_t i = menu_at(e.pos.x);
    if (i != none) {
      activate(i, e);
    } else {
      e.clear();
    }
  }
}

MICROVIEW_INLINE void menu_bar::menu_key(event &e) const noexcept {
  const std::size_t n = menus_.size();
  const bool has_items = popup_.owner() && !popup_.items().empty();
  if (e.is_key(key::escape) || e.is_key(key::f10)) {
    close();
  } else if (e.is_key(key::left)) {
    open(open_.get() == 0 ? n - 1 : open_.get() - 1);
  } else if (e.is_key(key::right)) {
    open(reloco::saturating_sum(open_.get(), 1U) >= n ? 0 : open_.get() + 1);
  } else if (e.is_key(key::up) && has_items) {
    popup_.move(false);
  } else if (e.is_key(key::down) && has_items) {
    popup_.move(true);
  } else if (e.is_key(key::enter)) {
    if (!has_items) {
      const command_id c = menus_[open_.get()].command;
      close();
      send(c, e);
      return;
    }
    if (popup_.current() != menu_box::none) {
      pick(popup_.current(), e);
      return;
    }
  } else if (e.kind == event_kind::key && e.code == key::character &&
             (e.mods == modifiers::none || e.mods == modifiers::alt)) {
    const char32_t ch = e.ch >= U'A' && e.ch <= U'Z' ? e.ch - U'A' + U'a' : e.ch;
    const reloco::span<const menu_item> items = popup_.items();
    for (std::size_t i = 0; has_items && i < items.size(); ++i) {
      if (!items[i].title.empty() && hotkey_of(items[i].title) == ch) {
        pick(i, e);
        return;
      }
    }
    const std::size_t m = e.mods == modifiers::alt ? menu_with_hotkey(ch) : none;
    if (m != none) {
      activate(m, e);
      return;
    }
  }
  e.clear(); // a menu takes every key while it is open
}

MICROVIEW_INLINE void menu_bar::menu_mouse(event &e) const noexcept {
  if (bounds().contains(e.pos)) {
    const std::size_t i = menu_at(e.pos.x - bounds().x);
    if (e.action == mouse_action::press && e.button == mouse_button::left) {
      if (i == open_.get()) {
        close();
      } else if (i != none) {
        activate(i, e);
        return;
      }
    } else if (e.action == mouse_action::move && i != none && i != open_.get()) {
      open(i); // sliding along the bar with the button down
    }
    e.clear();
    return;
  }
  if (popup_.owner() && popup_.bounds().contains(e.pos)) {
    const std::size_t item = popup_.item_at(e.pos - popup_.bounds().origin());
    if (item != menu_box::none) {
      popup_.set_current(item);
      if (e.action == mouse_action::release) {
        pick(item, e);
        return;
      }
    }
    e.clear();
    return;
  }
  if (e.action == mouse_action::press) {
    close(); // a click anywhere else closes the menu, and goes no further
  }
  e.clear();
}

MICROVIEW_INLINE MICROVIEW_IMPL(menu_box) MICROVIEW_INLINE MICROVIEW_IMPL(menu_bar)

} // namespace microview
