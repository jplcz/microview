// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "palette.hpp"

namespace microview {

MICROVIEW_INLINE bool command_palette::set_entries(reloco::span<const palette_entry> extra,
                                                   reloco::span<const menu_item> menus) const noexcept {
  {
    const auto all = all_.borrow_mut();
    all->clear();
  }
  bool ok = true;
  for (const palette_entry &e : extra) {
    ok = add(e) && ok;
  }
  for (const menu_item &m : menus) {
    ok = add({m.title, m.command, m.hint}) && ok;
    for (const menu_item &i : m.items) {
      ok = add({i.title, i.command, i.hint}) && ok;
    }
  }
  (void)input_.set_text({});
  return refilter() && ok;
}

MICROVIEW_INLINE void command_palette::handle_popup_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    if (e.action == mouse_action::press && !rect::at({}, size()).contains(e.pos)) {
      finish(0);
    } else if (list_.bounds().contains(e.pos)) {
      const point origin = list_.bounds().origin();
      e.pos = e.pos - origin;
      const bool pick = e.action == mouse_action::press && e.clicks == 2;
      list_.handle_event(e);
      if (pick) {
        run_current();
      }
    }
    e.clear();
    return;
  }
  if (e.is_key(key::escape)) {
    finish(0);
  } else if (e.is_key(key::enter)) {
    run_current();
  } else if (e.is_key(key::up) || e.is_key(key::down) || e.is_key(key::page_up) || e.is_key(key::page_down)) {
    list_.handle_event(e);
  } else {
    input_.handle_event(e);
    (void)refilter();
  }
  e.clear();
}

MICROVIEW_INLINE void command_palette::draw_background(canvas &c) const noexcept {
  const theme &t = c.colors();
  c.fill(c.bounds(), U' ', t.dialog_body);
  c.frame(c.bounds(), t.dialog_frame_active, frame_kind::double_line);
  const string_view title = " Commands ";
  (void)c.text({(size().width - text_width(title)) / 2, 0}, title, t.dialog_frame_active);
  (void)c.put({1, 1}, U'>', t.dialog_body);
  for (int x = 1; x < size().width - 1; ++x) {
    (void)c.put({x, 2}, U'─', t.dialog_frame);
  }
}

MICROVIEW_INLINE bool command_palette::add(const palette_entry &e) const noexcept {
  const auto all = all_.borrow_mut();
  if (e.command == 0 || e.title.empty()) {
    return true;
  }
  for (const palette_entry &have : (*all)) {
    if (have.command == e.command) {
      return true;
    }
  }
  return all->try_push_back(e).has_value();
}

MICROVIEW_INLINE bool command_palette::refilter() const noexcept {
  bool ok = true;
  {
    const auto shown = shown_.borrow_mut();
    const auto all = all_.borrow();
    const auto query = input_.text();
    shown->clear();
    for (const palette_entry &e : (*all)) {
      if (detail::palette_matches(e.title, *query)) {
        ok = shown->try_push_back(e).has_value() && ok;
      }
    }
  }
  list_.items_changed();
  list_.set_current(0);
  invalidate();
  return ok;
}

MICROVIEW_INLINE reloco::cell_ref<string_view> command_palette::entry_list::item_text(std::size_t index) const noexcept {
  return owner().shown_.borrow().map([index](const reloco::vector<palette_entry> &shown) noexcept {
    return index < shown.size() ? shown[index].title : string_view{};
  });
}

MICROVIEW_INLINE void command_palette::entry_list::draw_item(canvas &row, std::size_t index, const style &st) const noexcept {
  const auto shown = owner().shown_.borrow();
  const palette_entry &e = (*shown)[index];
  int x = 1;
  for (std::size_t i = 0; i < e.title.size();) {
    if (e.title[i] == '~') {
      ++i;
      continue;
    }
    const reloco::utf_decoded d = reloco::decode_utf8(e.title, i);
    x += row.put({x, 0}, d.valid ? d.code_point : U'�', st);
    i += d.length > 0 ? d.length : 1;
  }
  const int hint_at = row.size().width - 1 - text_width(e.hint);
  if (!e.hint.empty() && hint_at > x) {
    (void)row.text({hint_at, 0}, e.hint, st);
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(command_palette) MICROVIEW_INLINE MICROVIEW_IMPL(command_palette::entry_list)

} // namespace microview
