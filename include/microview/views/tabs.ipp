// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "tabs.hpp"

namespace microview {

MICROVIEW_INLINE void tab_view::add_page(const tab_page &page) const noexcept {
  page.set_bounds({0, 1, size().width, size().height - 1});
  page.set_anchors(anchor::all); // pages follow the tab view's size
  page.set_visible(pages() == 0);
  insert(page);
  if (const reloco::optional<const view &> shown = *this->page(current_page())) {
    focus(*shown); // insert focused the new page, which may be hidden
  }
  invalidate();
}

MICROVIEW_INLINE std::size_t tab_view::current_page() const noexcept {
  std::size_t i = 0;
  std::size_t shown = 0;
  for_each([&i, &shown](const view &v) noexcept {
    if (v.visible()) {
      shown = i;
    }
    ++i;
  });
  return shown;
}

MICROVIEW_INLINE void tab_view::show_page(std::size_t index) const noexcept {
  const reloco::optional<const view &> target = page(index);
  if (!target) {
    return;
  }
  const bool on_strip = on_tab_strip();
  for_each([&target](const view &v) noexcept { v.set_visible(&v == target.as_ptr()); });
  if (!on_strip) {
    focus(*target);
  }
  invalidate();
}

MICROVIEW_INLINE bool tab_view::enter_focus(bool forward) const noexcept {
  if (!forward) {
    if (const reloco::optional<const view &> p = page(current_page()); p && p->enter_focus(false)) {
      focus(*p);
      return true;
    }
  }
  focus_self();
  invalidate();
  return true;
}

MICROVIEW_INLINE bool tab_view::step_focus(bool forward) const noexcept {
  if (on_tab_strip()) {
    return forward && enter_page();
  }
  if (current()->step_focus(forward)) {
    return true;
  }
  if (forward) {
    return false;
  }
  focus_self();
  invalidate();
  return true;
}

MICROVIEW_INLINE void tab_view::describe(description &d) const noexcept {
  d.add("tab");
  if (const reloco::optional<const view &> p = page(current_page())) {
    d.add(title_of(*p));
  }
  d.add_position(current_page() + 1, pages());
}

MICROVIEW_INLINE reloco::optional<point> tab_view::cursor() const noexcept {
  return point{x_of_tab(current_page()) - strip_offset() + 1, 0}; // the shown tab's title, while the strip is focused
}

MICROVIEW_INLINE void tab_view::handle_event(event &e) const noexcept {
  // Ctrl+PgUp/PgDn switch pages before the page sees them: lists and editors take PgUp/PgDn whatever the modifiers.
  const std::size_t n = pages();
  if (n > 0 && (e.is_key(key::page_down, modifiers::ctrl) || e.is_key(key::page_up, modifiers::ctrl))) {
    const std::size_t at = current_page();
    show_page(e.code == key::page_down ? (at + 1) % n : (at + n - 1) % n);
    e.clear();
    return;
  }
  if (n > 0 && on_tab_strip() && e.kind == event_kind::key) {
    const std::size_t at = current_page();
    bool taken = true;
    if (e.is_key(key::left) || e.is_key(key::right)) {
      show_page(e.code == key::right ? (at + 1) % n : (at + n - 1) % n);
    } else if (e.is_key(key::home) || e.is_key(key::end)) {
      show_page(e.code == key::home ? 0 : n - 1);
    } else if (e.is_key(key::down) || e.is_key(key::enter)) {
      (void)enter_page();
    } else {
      taken = false;
    }
    if (taken) {
      e.clear();
      return;
    }
  }
  if (e.kind == event_kind::mouse && e.pos.y == 0) {
    if (e.action == mouse_action::press && e.button == mouse_button::left) {
      const std::size_t i = tab_at(e.pos.x + strip_offset());
      if (i != ~std::size_t{0}) {
        show_page(i);
      }
    }
    e.clear();
    return;
  }
  group::handle_event(e);
  (void)tab_hotkey(e); // the window skips a focused group's own hotkeys: they are asked here
}

MICROVIEW_INLINE void tab_view::handle_hotkey(event &e) const noexcept {
  if (!tab_hotkey(e)) {
    group::handle_hotkey(e);
  }
}

MICROVIEW_INLINE void tab_view::draw_background(canvas &c) const noexcept {
  const theme &t = c.colors();
  c.fill({0, 0, size().width, 1}, U' ', t.window_body);
  const int offset = strip_offset();
  int x = -offset;
  const bool strip = on_tab_strip() && focused();
  canvas titles = c.sub({0, 0, size().width, 1});
  for_each([&titles, &t, &x, strip](const view &v) noexcept {
    const style &st = v.visible() ? (strip ? t.list_focused : t.tab_active) : t.tab;
    const string_view title = title_of(v);
    const int w = hotkey_text_width(title) + 2;
    titles.fill({x, 0, w, 1}, U' ', st);
    (void)titles.hotkey_text({x + 1, 0}, title, st, theme::overlay(st, t.hotkey));
    x += w + 1;
  });
  if (offset > 0) {
    (void)c.put({0, 0}, U'◄', t.window_body);
  }
  if (x - 1 > size().width) {
    (void)c.put({size().width - 1, 0}, U'►', t.window_body);
  }
}

MICROVIEW_INLINE int tab_view::strip_offset() const noexcept {
  const std::size_t n = pages();
  if (n == 0) {
    return 0;
  }
  const int total = x_of_tab(n) - 1;
  if (total <= size().width) {
    return 0;
  }
  const std::size_t at = current_page();
  const int end = x_of_tab(at + 1) - 1; // past the current tab's title
  const int room = size().width - 1;    // the last column is for ►
  return end > room ? end - room : 0;
}

MICROVIEW_INLINE bool tab_view::tab_hotkey(event &e) const noexcept {
  if (e.kind != event_kind::key || e.code != key::character || e.mods != modifiers::alt) {
    return false;
  }
  std::size_t i = 0;
  std::size_t hit = ~std::size_t{0};
  const char32_t ch = to_lower_ascii(e.ch);
  for_each([&i, &hit, ch](const view &v) noexcept {
    if (hit == ~std::size_t{0} && hotkey_of(title_of(v)) == ch) {
      hit = i;
    }
    ++i;
  });
  if (hit == ~std::size_t{0}) {
    return false;
  }
  show_page(hit);
  e.clear();
  return true;
}

MICROVIEW_INLINE reloco::optional<const view &> tab_view::page(std::size_t index) const noexcept {
  reloco::optional<const view &> v = first_child();
  for (std::size_t i = 0; v && i < index; ++i) {
    v = v->next_sibling();
  }
  return v;
}

MICROVIEW_INLINE int tab_view::x_of_tab(std::size_t index) const noexcept {
  int x = 0;
  std::size_t i = 0;
  for_each([&x, &i, index](const view &v) noexcept {
    if (i++ < index) {
      x += hotkey_text_width(title_of(v)) + 3;
    }
  });
  return x;
}

MICROVIEW_INLINE std::size_t tab_view::tab_at(int column) const noexcept {
  std::size_t i = 0;
  std::size_t hit = ~std::size_t{0};
  int x = 0;
  for_each([&i, &hit, &x, column](const view &v) noexcept {
    const int w = hotkey_text_width(title_of(v)) + 2;
    if (column >= x && column < x + w) {
      hit = i;
    }
    x += w + 1;
    ++i;
  });
  return hit;
}

MICROVIEW_INLINE tab_page::~tab_page() = default;

MICROVIEW_INLINE MICROVIEW_IMPL(tab_page) MICROVIEW_INLINE MICROVIEW_IMPL(tab_view)

} // namespace microview
