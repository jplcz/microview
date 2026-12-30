// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "list.hpp"

namespace microview {

MICROVIEW_INLINE scroll_bar::~scroll_bar() { clear_client(); }

MICROVIEW_INLINE void scroll_bar::set_client(const scroll_client &c) const noexcept {
  const reloco::optional<const scroll_client &> old = client();
  RELOCO_UNSAFE("a client is a pinned link: it takes itself off this bar as it goes (~scroll_client)") {
    client_.set(&c);
  }
  c.bars_.push_back(*this); // off the old client's list
  if (old && old.as_ptr() != &c) {
    old->scroll_bar_gone(*this);
  }
}

MICROVIEW_INLINE void scroll_bar::clear_client() const noexcept {
  const reloco::optional<const scroll_client &> old = client();
  client_.set(nullptr);
  if (old) {
    old->bars_.remove(*this);
    old->scroll_bar_gone(*this);
  }
}

MICROVIEW_INLINE void scroll_bar::user_set(int v) const noexcept {
  const int old = value_.get();
  set_value(v);
  if (value_.get() != old) {
    if (const reloco::optional<const scroll_client &> c = client()) {
      c->scrolled(*this);
    }
  }
}

MICROVIEW_INLINE void scroll_bar::set_params(int value, int minimum, int maximum, int page_step) const noexcept {
  if (maximum < minimum) {
    maximum = minimum;
  }
  value = value < minimum ? minimum : (value > maximum ? maximum : value);
  page_step = page_step > 0 ? page_step : 1;
  if (value != value_.get() || minimum != min_.get() || maximum != max_.get()) {
    invalidate();
  }
  value_.set(value);
  min_.set(minimum);
  max_.set(maximum);
  page_.set(page_step);
}

MICROVIEW_INLINE void scroll_bar::draw(canvas &c) const noexcept {
  const style &st = c.colors().scroll_bar;
  const int len = length();
  const int thumb = thumb_at();
  for (int i = 0; i < len; ++i) {
    char32_t ch = U'░';
    if (i == 0) {
      ch = vertical() ? U'▲' : U'◄';
    } else if (i == len - 1) {
      ch = vertical() ? U'▼' : U'►';
    } else if (i == thumb) {
      ch = U'■';
    }
    (void)c.put(vertical() ? point{0, i} : point{i, 0}, ch, st);
  }
}

MICROVIEW_INLINE void scroll_bar::handle_event(event &e) const noexcept {
  if (e.kind != event_kind::mouse) {
    return;
  }
  const int along = vertical() ? e.pos.y : e.pos.x;
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    user_set(value_.get() + (e.button == mouse_button::wheel_up ? -3 : 3));
    e.clear();
    return;
  }
  if (e.action == mouse_action::press && e.button == mouse_button::left) {
    const int thumb = thumb_at();
    if (along <= 0 || along >= length() - 1) {
      // An arrow: one step now, then more while it is held (after a pause, as keyboards repeat).
      repeat_step_.set(along <= 0 ? -1 : 1);
      repeat_over_.set(true);
      user_set(value_.get() + repeat_step_.get());
      (void)repeat_.start(400);
    } else if (along == thumb) {
      dragging_.set(true);
    } else {
      user_set(value_.get() + (along < thumb ? -page_.get() : page_.get()));
    }
    e.clear();
  } else if (e.action == mouse_action::move && repeat_step_.get() != 0) {
    repeat_over_.set(repeat_step_.get() < 0 ? along <= 0 : along >= length() - 1); // off the arrow: pause
    e.clear();
  } else if (e.action == mouse_action::move && dragging_.get()) {
    const int track = length() - 2;
    if (track > 1) {
      const int at = along < 1 ? 0 : (along > track ? track - 1 : along - 1);
      user_set(min_.get() + (at * (max_.get() - min_.get()) + (track - 1) / 2) / (track - 1));
    }
    e.clear();
  } else if (e.action == mouse_action::release) {
    dragging_.set(false);
    repeat_step_.set(0);
    repeat_.stop();
    e.clear();
  }
}

MICROVIEW_INLINE int scroll_bar::thumb_at() const noexcept {
  const int track = length() - 2;
  if (track <= 0) {
    return -1;
  }
  if (max_.get() <= min_.get() || track == 1) {
    return 1;
  }
  return 1 + ((value_.get() - min_.get()) * (track - 1) + (max_.get() - min_.get()) / 2) / (max_.get() - min_.get());
}

MICROVIEW_INLINE void list_box::describe(description &d) const noexcept {
  d.add("list");
  if (count() > 0) {
    d.add(*item_text(current_.get()));
    d.add_position(current_.get() + 1, count());
  }
}

MICROVIEW_INLINE list_box::~list_box() {
  if (const reloco::optional<const scroll_bar &> bar = attached_scroll_bar()) {
    bar_.set(nullptr);
    bar->clear_client();
  }
}

MICROVIEW_INLINE void list_box::set_current(std::size_t i) const noexcept {
  const std::size_t n = count();
  i = n == 0 ? 0 : (i < n ? i : n - 1);
  const std::size_t old_top = top_.get();
  const std::size_t old = current_.get();
  current_.set(i);
  const std::size_t rows = size().height > 0 ? to_size(size().height) : 1;
  if (current_.get() < top_.get()) {
    top_.set(current_.get());
  } else if (current_.get() >= reloco::saturating_sum(top_.get(), rows)) {
    top_.set(current_.get() - rows + 1);
  }
  if (current_.get() != old || top_.get() != old_top) {
    invalidate();
    sync_bar();
  }
  if (current_.get() != old) {
    value_changed();
  }
  link_.show_rows(top_.get(), rows); // a model that loads lazily loads the rows coming into sight
}

MICROVIEW_INLINE void list_box::scroll_bar_gone(const scroll_bar &bar) const noexcept {
  if (bar_.get().get() == &bar) {
    bar_.set(nullptr);
  }
}

MICROVIEW_INLINE bool list_box::marked(std::size_t i) const noexcept {
  if (const reloco::optional<const item_model &> m = link_.model(); m && selection_.get()) {
    return selection_.get()->contains_row(*m, i);
  }
  return i < marks_.get().size() && marks_.get()[i];
}

MICROVIEW_INLINE void list_box::set_marked(std::size_t i, bool m) const noexcept {
  if (const reloco::optional<const item_model &> model = link_.model(); model && selection_.get()) {
    (void)selection_.get()->set_row(*model, i, m); // no room for the key: the row stays as it was, which shows
    invalidate();
    return;
  }
  if (i < marks_.get().size() && marks_.get()[i] != m) {
    marks_.get()[i] = m;
    invalidate();
  }
}

MICROVIEW_INLINE void list_box::mark_range(std::size_t from, std::size_t to, bool only) const noexcept {
  if (const reloco::optional<const item_model &> m = link_.model(); m && selection_.get()) {
    (void)selection_.get()->set_rows(*m, from, to, only); // no room: as many as fitted, which shows
    invalidate();
    return;
  }
  const std::size_t lo = from < to ? from : to;
  const std::size_t hi = from < to ? to : from;
  for (std::size_t i = 0; i < marks_.get().size(); ++i) {
    if (i >= lo && i <= hi) {
      set_marked(i, true);
    } else if (only) {
      set_marked(i, false);
    }
  }
}

MICROVIEW_INLINE std::size_t list_box::count() const noexcept { return link_.model() ? link_.rows() : items_.get().size(); }

MICROVIEW_INLINE reloco::cell_ref<string_view> list_box::item_text(std::size_t index) const noexcept {
  using text_ref = reloco::cell_ref<string_view>;
  const reloco::optional<const item_model &> m = link_.model();
  if (!m) {
    return text_ref::unborrowed(index < items_.get().size() ? items_.get()[index] : string_view{});
  }
  result<item_ref> value = m->data(m->index(index, 0, {}), item_role::display);
  if (!value) {
    return text_ref::unborrowed({});
  }
  if ((*value)->lent_text()) { // the model's text, with the model's borrow
    return std::move(*value).map([](const item_value &v) noexcept { return *v.lent_text(); });
  }
  {
    const auto text = text_.borrow_mut();
    text->size = 0;
    if (!write_value(**value, reloco::sink::to<&scratch::append>(*text))) {
      return text_ref::unborrowed({});
    }
  }
  return text_.borrow().map(
      [](const scratch &s) noexcept { return string_view(reloco::span<const char>(s.bytes).first(s.size)); });
}

MICROVIEW_INLINE void list_box::set_model(const item_model &model) const noexcept {
  link_.follow(model);
  items_changed();
}

MICROVIEW_INLINE void list_box::clear_model() const noexcept {
  link_.drop();
  items_changed();
}

MICROVIEW_INLINE reloco::optional<std::size_t> list_box::model_current_row() const noexcept {
  return count() == 0 ? reloco::optional<std::size_t>{} : reloco::optional<std::size_t>(current_.get());
}

MICROVIEW_INLINE void list_box::model_rows_changed(reloco::optional<std::size_t> current) const noexcept {
  if (current.has_value()) {
    set_current(*current); // the same item, where it is now
  }
  items_changed(); // with the new count: clamps the current item, scrolls it into view
}

MICROVIEW_INLINE void list_box::model_values_changed() const noexcept { invalidate(); }

MICROVIEW_INLINE void list_box::model_detached() const noexcept { items_changed(); }

MICROVIEW_INLINE bool list_box::type_ahead(char32_t ch) const noexcept {
  const reloco::utf8_encoded enc = reloco::encode_utf8(ch);
  const string_view more = enc.view();
  {
    const auto typed = typed_.borrow_mut();
    if (reloco::saturating_sum(typed_length_.get(), more.size()) > typed->size()) {
      typed_length_.set(0);
    }
    for (const char b : more) {
      (*typed)[typed_length_.get()] = b;
      typed_length_.set(typed_length_.get() + 1);
    }
  }
  (void)typed_timer_.start(1000);
  if (find_typed(typed_length_.get() == more.size() ? current_.get() + 1 : current_.get())) {
    return true;
  }
  typed_length_.set(0); // start again from this character alone
  {
    const auto typed = typed_.borrow_mut();
    for (const char b : more) {
      (*typed)[typed_length_.get()] = b;
      typed_length_.set(typed_length_.get() + 1);
    }
  }
  return find_typed(current_.get() + 1);
}

MICROVIEW_INLINE void list_box::draw_item(canvas &row, std::size_t index, const style &st) const noexcept {
  (void)row.text({1, 0}, *item_text(index), st); // the model's row, a subclass's item or one of items_
}

MICROVIEW_INLINE void list_box::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const bool has_focus = focused();
  const std::size_t n = count();
  for (int y = 0; y < size().height; ++y) {
    const std::size_t i = reloco::saturating_sum(top_.get(), to_size(y));
    const bool is_current = i == current_.get() && i < n;
    const style &st = is_current ? (has_focus ? t.list_focused : t.list_selected) : (marked(i) ? t.selection : t.list);
    canvas row = c.sub({0, y, size().width, 1});
    row.fill(row.bounds(), U' ', st);
    if (i < n) {
      draw_item(row, i, st);
      if (marked(i)) {
        (void)row.put({0, 0}, U'■', st);
      }
    }
  }
}

MICROVIEW_INLINE void list_box::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    handle_mouse(e);
    return;
  }
  if (e.kind != event_kind::key && !e.is_command(commands::select_all)) {
    return;
  }
  if (e.code == key::character && (e.mods == modifiers::none || e.mods == modifiers::shift) && e.ch > 0x20) {
    (void)type_ahead(e.ch);
    e.clear();
    return;
  }
  if (e.is_char(U' ') && typed_length_.get() > 0 && !multiple_selection()) {
    (void)type_ahead(U' ');
    e.clear();
    return;
  }
  typed_length_.set(0);
  const std::size_t page = size().height > 1 ? to_size(size().height - 1) : 1;
  const bool shift = has(e.mods, modifiers::shift);
  if (e.code == key::up) {
    move(current_.get() > 0 ? current_.get() - 1 : 0, shift);
  } else if (e.code == key::down) {
    move(current_.get() + 1, shift);
  } else if (e.code == key::page_up) {
    move(current_.get() > page ? current_.get() - page : 0, shift);
  } else if (e.code == key::page_down) {
    move(current_.get() + page, shift);
  } else if (e.code == key::home) {
    move(0, shift);
  } else if (e.code == key::end) {
    move(count(), shift);
  } else if (multiple_selection() && e.is_char(U' ')) {
    set_marked(current_.get(), !marked(current_.get()));
    anchor_.set(current_.get());
  } else if (multiple_selection() && (e.is_char(U'a', modifiers::ctrl) || e.is_command(commands::select_all))) {
    mark_range(0, count() > 0 ? count() - 1 : 0);
  } else if (e.is_key(key::enter) && select_command_.get() != 0 && count() > 0) {
    e = event::make_command(select_command_.get());
    return;
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE void list_box::handle_mouse(event &e) const noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    set_current(e.button == mouse_button::wheel_up ? (current_.get() > 3 ? current_.get() - 3 : 0) : current_.get() + 3);
    e.clear();
    return;
  }
  if (e.button != mouse_button::left || (e.action != mouse_action::press && e.action != mouse_action::move) ||
      e.pos.y < 0 || e.pos.y >= size().height) {
    return;
  }
  const std::size_t i = reloco::saturating_sum(top_.get(), to_size(e.pos.y));
  if (i >= count()) {
    e.clear();
    return;
  }
  set_current(i);
  if (multiple_selection()) {
    if (e.action == mouse_action::move || has(e.mods, modifiers::shift)) {
      mark_range(anchor_.get(), i);
    } else if (has(e.mods, modifiers::ctrl)) {
      set_marked(i, !marked(i));
      anchor_.set(i);
    } else {
      mark_range(i, i);
      anchor_.set(i);
    }
  }
  if (e.action == mouse_action::press && e.clicks == 2 && select_command_.get() != 0) {
    e = event::make_command(select_command_.get());
    return;
  }
  e.clear();
}

MICROVIEW_INLINE bool list_box::find_typed(std::size_t from) const noexcept {
  const std::size_t n = count();
  for (std::size_t k = 0; k < n; ++k) {
    const std::size_t i = (from + k) % n;
    if (detail::starts_with_folded(*item_text(i), *typed())) {
      move(i, false);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void list_box::move(std::size_t i, bool extend) const noexcept {
  set_current(i);
  if (!multiple_selection()) {
    return;
  }
  if (extend) {
    mark_range(anchor_.get(), current_.get());
  } else {
    anchor_.set(current_.get());
  }
}

MICROVIEW_INLINE scroll_client::~scroll_client() {
  while (const reloco::optional<scroll_bar &> b = bars_.front()) {
    b->clear_client(); // takes it off bars_
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(scroll_bar) MICROVIEW_INLINE MICROVIEW_IMPL(list_box)

} // namespace microview
