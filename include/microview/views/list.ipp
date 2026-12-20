// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "list.hpp"

namespace microview {

MICROVIEW_INLINE scroll_bar::~scroll_bar() { set_client(nullptr); }

MICROVIEW_INLINE void scroll_bar::set_params(int value, int minimum, int maximum, int page_step) noexcept {
  if (maximum < minimum) {
    maximum = minimum;
  }
  value = value < minimum ? minimum : (value > maximum ? maximum : value);
  page_step = page_step > 0 ? page_step : 1;
  if (value != value_ || minimum != min_ || maximum != max_) {
    invalidate();
  }
  value_ = value;
  min_ = minimum;
  max_ = maximum;
  page_ = page_step;
}

MICROVIEW_INLINE void scroll_bar::draw(canvas &c) noexcept {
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

MICROVIEW_INLINE void scroll_bar::handle_event(event &e) noexcept {
  if (e.kind != event_kind::mouse) {
    return;
  }
  const int along = vertical() ? e.pos.y : e.pos.x;
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    user_set(value_ + (e.button == mouse_button::wheel_up ? -3 : 3));
    e.clear();
    return;
  }
  if (e.action == mouse_action::press && e.button == mouse_button::left) {
    const int thumb = thumb_at();
    if (along <= 0 || along >= length() - 1) {
      // An arrow: one step now, then more while it is held (after a pause, as keyboards repeat).
      repeat_step_ = along <= 0 ? -1 : 1;
      repeat_over_ = true;
      user_set(value_ + repeat_step_);
      (void)repeat_.start(400);
    } else if (along == thumb) {
      dragging_ = true;
    } else {
      user_set(value_ + (along < thumb ? -page_ : page_));
    }
    e.clear();
  } else if (e.action == mouse_action::move && repeat_step_ != 0) {
    repeat_over_ = repeat_step_ < 0 ? along <= 0 : along >= length() - 1; // off the arrow: pause
    e.clear();
  } else if (e.action == mouse_action::move && dragging_) {
    const int track = length() - 2;
    if (track > 1) {
      const int at = along < 1 ? 0 : (along > track ? track - 1 : along - 1);
      user_set(min_ + (at * (max_ - min_) + (track - 1) / 2) / (track - 1));
    }
    e.clear();
  } else if (e.action == mouse_action::release) {
    dragging_ = false;
    repeat_step_ = 0;
    repeat_.stop();
    e.clear();
  }
}

MICROVIEW_INLINE int scroll_bar::thumb_at() const noexcept {
  const int track = length() - 2;
  if (track <= 0) {
    return -1;
  }
  if (max_ <= min_ || track == 1) {
    return 1;
  }
  return 1 + ((value_ - min_) * (track - 1) + (max_ - min_) / 2) / (max_ - min_);
}

MICROVIEW_INLINE void list_box::describe(description &d) noexcept {
  d.add("list");
  if (count() > 0) {
    d.add(item_text(current_));
    d.add_position(current_ + 1, count());
  }
}

MICROVIEW_INLINE list_box::~list_box() {
  if (const reloco::value_ptr<scroll_bar> bar = bar_) {
    bar_ = nullptr;
    bar->set_client(nullptr);
  }
}

MICROVIEW_INLINE void list_box::set_current(std::size_t i) noexcept {
  const std::size_t n = count();
  i = n == 0 ? 0 : (i < n ? i : n - 1);
  const std::size_t old_top = top_;
  const std::size_t old = current_;
  current_ = i;
  const std::size_t rows = size().height > 0 ? to_size(size().height) : 1;
  if (current_ < top_) {
    top_ = current_;
  } else if (current_ >= top_ + rows) {
    top_ = current_ - rows + 1;
  }
  if (current_ != old || top_ != old_top) {
    invalidate();
    sync_bar();
  }
  if (current_ != old) {
    value_changed();
  }
  link_.show_rows(top_, rows); // a model that loads lazily loads the rows coming into sight
}

MICROVIEW_INLINE void list_box::scroll_bar_gone(scroll_bar &bar) noexcept {
  if (bar_.get() == &bar) {
    bar_ = nullptr;
  }
}

MICROVIEW_INLINE bool list_box::marked(std::size_t i) const noexcept {
  if (const reloco::optional<item_model &> m = link_.model(); m && selection_) {
    return selection_->contains_row(*m, i);
  }
  return i < marks_.size() && marks_[i];
}

MICROVIEW_INLINE void list_box::set_marked(std::size_t i, bool m) noexcept {
  if (const reloco::optional<item_model &> model = link_.model(); model && selection_) {
    (void)selection_->set_row(*model, i, m); // no room for the key: the row stays as it was, which shows
    invalidate();
    return;
  }
  if (i < marks_.size() && marks_[i] != m) {
    marks_[i] = m;
    invalidate();
  }
}

MICROVIEW_INLINE void list_box::mark_range(std::size_t from, std::size_t to, bool only) noexcept {
  if (const reloco::optional<item_model &> m = link_.model(); m && selection_) {
    (void)selection_->set_rows(*m, from, to, only); // no room: as many as fitted, which shows
    invalidate();
    return;
  }
  const std::size_t lo = from < to ? from : to;
  const std::size_t hi = from < to ? to : from;
  for (std::size_t i = 0; i < marks_.size(); ++i) {
    if (i >= lo && i <= hi) {
      set_marked(i, true);
    } else if (only) {
      set_marked(i, false);
    }
  }
}

MICROVIEW_INLINE std::size_t list_box::count() const noexcept { return link_.model() ? link_.rows() : items_.size(); }

MICROVIEW_INLINE string_view list_box::item_text(std::size_t index) noexcept {
  const reloco::optional<item_model &> m = link_.model();
  if (!m) {
    return index < items_.size() ? items_[index] : string_view{};
  }
  const result<reloco::any> value = m->data(m->index(index, 0, {}), item_role::display);
  if (!value) {
    return {};
  }
  if (const reloco::value_ptr<const string_view> s = value->downcast_ref<string_view>()) {
    return *s; // points into the model, not into the any
  }
  text_length_ = 0;
  reloco::sink out;
  out.ctx = this;
  out.write_fn = [](void *ctx, string_view sv) noexcept {
    auto &self = *static_cast<list_box *>(ctx);
    for (const char c : sv) {
      if (self.text_length_ < self.text_.size()) {
        self.text_[self.text_length_++] = c;
      }
    }
  };
  if (!write_value(*value, out)) {
    return {};
  }
  return string_view(text_.data(), text_length_);
}

MICROVIEW_INLINE void list_box::set_model(item_model &model) noexcept {
  link_.follow(model);
  items_changed();
}

MICROVIEW_INLINE void list_box::clear_model() noexcept {
  link_.drop();
  items_changed();
}

MICROVIEW_INLINE reloco::optional<std::size_t> list_box::model_current_row() const noexcept {
  return count() == 0 ? reloco::optional<std::size_t>{} : reloco::optional<std::size_t>(current_);
}

MICROVIEW_INLINE void list_box::model_rows_changed(reloco::optional<std::size_t> current) noexcept {
  if (current.has_value()) {
    set_current(*current); // the same item, where it is now
  }
  items_changed(); // with the new count: clamps the current item, scrolls it into view
}

MICROVIEW_INLINE void list_box::model_values_changed() noexcept { invalidate(); }

MICROVIEW_INLINE void list_box::model_detached() noexcept { items_changed(); }

MICROVIEW_INLINE bool list_box::type_ahead(char32_t ch) noexcept {
  const reloco::utf8_encoded enc = reloco::encode_utf8(ch);
  const string_view more = enc.view();
  if (typed_length_ + more.size() > typed_.size()) {
    typed_length_ = 0;
  }
  for (const char b : more) {
    typed_[typed_length_++] = b;
  }
  (void)typed_timer_.start(1000);
  if (find_typed(typed_length_ == more.size() ? current_ + 1 : current_)) {
    return true;
  }
  typed_length_ = 0; // start again from this character alone
  for (const char b : more) {
    typed_[typed_length_++] = b;
  }
  return find_typed(current_ + 1);
}

MICROVIEW_INLINE void list_box::draw_item(canvas &row, std::size_t index, const style &st) noexcept {
  (void)row.text({1, 0}, item_text(index), st); // the model's row, a subclass's item or one of items_
}

MICROVIEW_INLINE void list_box::draw(canvas &c) noexcept {
  const theme &t = c.colors();
  const bool has_focus = focused();
  const std::size_t n = count();
  for (int y = 0; y < size().height; ++y) {
    const std::size_t i = top_ + to_size(y);
    const bool is_current = i == current_ && i < n;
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

MICROVIEW_INLINE void list_box::handle_event(event &e) noexcept {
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
  if (e.is_char(U' ') && typed_length_ > 0 && !multiple_selection()) {
    (void)type_ahead(U' ');
    e.clear();
    return;
  }
  typed_length_ = 0;
  const std::size_t page = size().height > 1 ? to_size(size().height - 1) : 1;
  const bool shift = has(e.mods, modifiers::shift);
  if (e.code == key::up) {
    move(current_ > 0 ? current_ - 1 : 0, shift);
  } else if (e.code == key::down) {
    move(current_ + 1, shift);
  } else if (e.code == key::page_up) {
    move(current_ > page ? current_ - page : 0, shift);
  } else if (e.code == key::page_down) {
    move(current_ + page, shift);
  } else if (e.code == key::home) {
    move(0, shift);
  } else if (e.code == key::end) {
    move(count(), shift);
  } else if (multiple_selection() && e.is_char(U' ')) {
    set_marked(current_, !marked(current_));
    anchor_ = current_;
  } else if (multiple_selection() && (e.is_char(U'a', modifiers::ctrl) || e.is_command(commands::select_all))) {
    mark_range(0, count() > 0 ? count() - 1 : 0);
  } else if (e.is_key(key::enter) && select_command_ != 0 && count() > 0) {
    e = event::make_command(select_command_);
    return;
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE void list_box::handle_mouse(event &e) noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    set_current(e.button == mouse_button::wheel_up ? (current_ > 3 ? current_ - 3 : 0) : current_ + 3);
    e.clear();
    return;
  }
  if (e.button != mouse_button::left || (e.action != mouse_action::press && e.action != mouse_action::move) ||
      e.pos.y < 0 || e.pos.y >= size().height) {
    return;
  }
  const std::size_t i = top_ + to_size(e.pos.y);
  if (i >= count()) {
    e.clear();
    return;
  }
  set_current(i);
  if (multiple_selection()) {
    if (e.action == mouse_action::move || has(e.mods, modifiers::shift)) {
      mark_range(anchor_, i);
    } else if (has(e.mods, modifiers::ctrl)) {
      set_marked(i, !marked(i));
      anchor_ = i;
    } else {
      mark_range(i, i);
      anchor_ = i;
    }
  }
  if (e.action == mouse_action::press && e.clicks == 2 && select_command_ != 0) {
    e = event::make_command(select_command_);
    return;
  }
  e.clear();
}

MICROVIEW_INLINE bool list_box::find_typed(std::size_t from) noexcept {
  const std::size_t n = count();
  for (std::size_t k = 0; k < n; ++k) {
    const std::size_t i = (from + k) % n;
    if (detail::starts_with_folded(item_text(i), typed())) {
      move(i, false);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void list_box::move(std::size_t i, bool extend) noexcept {
  set_current(i);
  if (!multiple_selection()) {
    return;
  }
  if (extend) {
    mark_range(anchor_, current_);
  } else {
    anchor_ = current_;
  }
}

MICROVIEW_INLINE scroll_client::~scroll_client() = default;

MICROVIEW_INLINE MICROVIEW_IMPL(scroll_bar) MICROVIEW_INLINE MICROVIEW_IMPL(list_box)

} // namespace microview
