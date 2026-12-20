// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "autocomplete.hpp"
#include "controls.hpp"

namespace microview {

MICROVIEW_INLINE void button::describe(description &d) noexcept {
  d.add("button");
  d.add(title_);
}

MICROVIEW_INLINE void button::draw(canvas &c) noexcept {
  const theme &t = c.colors();
  const bool shadow = size().height > 1 && size().width > 2;
  const int w = shadow ? size().width - 1 : size().width;
  const style &plain = focused() ? t.button_focused : t.button;
  const style body = hovered() && !pressed_ ? theme::overlay(plain, t.hover) : plain;
  const point at = pressed_ && shadow ? point{1, 0} : point{0, 0};
  c.fill(c.bounds(), U' ', t.button_shadow);
  c.fill({at.x, at.y, w, 1}, U' ', body);
  const int x = at.x + (w - hotkey_text_width(title_)) / 2;
  (void)c.hotkey_text({x > at.x ? x : at.x, 0}, title_, body, t.hot(body));
  if (shadow && !pressed_) {
    (void)c.put({w, 0}, U'▄', t.button_shadow);
    c.fill({1, 1, w, 1}, U'▀', t.button_shadow);
  }
}

MICROVIEW_INLINE void button::handle_event(event &e) noexcept {
  if (e.kind == event_kind::mouse && e.button == mouse_button::left) {
    const bool inside = rect{0, 0, size().width, size().height}.contains(e.pos);
    if (e.action == mouse_action::press) {
      tracking_ = true;
      set_pressed(inside);
      e.clear();
    } else if (e.action == mouse_action::move) {
      set_pressed(tracking_ && inside);
      e.clear();
    } else if (e.action == mouse_action::release) {
      const bool fire = tracking_ && inside;
      set_pressed(false);
      tracking_ = false;
      if (fire) {
        press(e);
      } else {
        e.clear();
      }
    }
    return;
  }
  if (e.is_key(key::enter) || e.is_char(U' ')) {
    press(e);
  }
}

MICROVIEW_INLINE void button::handle_hotkey(event &e) noexcept {
  if (hotkey_ != 0 && e.is_char(hotkey_, modifiers::alt)) {
    press(e);
  }
}

MICROVIEW_INLINE void check_box::describe(description &d) noexcept {
  d.add("check box");
  d.add(text_);
  d.add(checked_ ? "checked" : "not checked");
}

MICROVIEW_INLINE void check_box::draw(canvas &c) noexcept {
  const theme &t = c.colors();
  const style &st = focused() ? t.cluster_focused : t.cluster;
  c.fill(c.bounds(), U' ', st);
  (void)c.text({1, 0}, checked_ ? "[X]" : "[ ]", st);
  (void)c.hotkey_text({5, 0}, text_, st, t.hot(st));
}

MICROVIEW_INLINE void check_box::handle_event(event &e) noexcept {
  if ((e.kind == event_kind::mouse && e.action == mouse_action::press && e.button == mouse_button::left) ||
      e.is_char(U' ')) {
    set_checked(!checked_);
    e.clear();
  }
}

MICROVIEW_INLINE void check_box::handle_hotkey(event &e) noexcept {
  if (hotkey_ != 0 && e.is_char(hotkey_, modifiers::alt)) {
    set_checked(!checked_);
    if (const auto o = owner()) {
      o->focus(*this);
    }
    e.clear();
  }
}

MICROVIEW_INLINE void radio_buttons::describe(description &d) noexcept {
  d.add("radio button");
  if (value_ < items_.size()) {
    d.add(items_[value_]);
    d.add_position(value_ + 1, items_.size());
  }
}

MICROVIEW_INLINE void radio_buttons::draw(canvas &c) noexcept {
  const theme &t = c.colors();
  const style &st = focused() ? t.cluster_focused : t.cluster;
  c.fill(c.bounds(), U' ', st);
  for (std::size_t i = 0; i < items_.size(); ++i) {
    const int y = to_int(i);
    (void)c.text({1, y}, i == value_ ? "(•)" : "( )", st);
    (void)c.hotkey_text({5, y}, items_[i], st, t.hot(st));
  }
}

MICROVIEW_INLINE void radio_buttons::handle_event(event &e) noexcept {
  if (e.kind == event_kind::mouse) {
    if (e.action == mouse_action::press && e.button == mouse_button::left && e.pos.y >= 0) {
      set_value(to_size(e.pos.y));
      e.clear();
    }
    return;
  }
  if (e.is_key(key::up)) {
    set_value(value_ > 0 ? value_ - 1 : 0);
    e.clear();
  } else if (e.is_key(key::down)) {
    set_value(value_ + 1);
    e.clear();
  } else if (e.is_char(U' ')) {
    e.clear();
  } else if (e.kind == event_kind::key && e.code == key::character && e.mods == modifiers::none) {
    select_hotkey(e);
  }
}

MICROVIEW_INLINE void radio_buttons::handle_hotkey(event &e) noexcept {
  if (e.kind == event_kind::key && e.code == key::character && e.mods == modifiers::alt) {
    select_hotkey(e);
  }
}

MICROVIEW_INLINE void radio_buttons::select_hotkey(event &e) noexcept {
  const char32_t ch = e.ch >= U'A' && e.ch <= U'Z' ? e.ch - U'A' + U'a' : e.ch;
  for (std::size_t i = 0; i < items_.size(); ++i) {
    if (hotkey_of(items_[i]) == ch) {
      set_value(i);
      if (const auto o = owner()) {
        o->focus(*this);
      }
      e.clear();
      return;
    }
  }
}

MICROVIEW_INLINE void input_line::describe(description &d) noexcept {
  d.add("edit");
  d.add(buffer_.text());
}

MICROVIEW_INLINE result<void> input_line::set_text(string_view t) noexcept {
  if (!buffer_.assign(t)) {
    return reloco::unexpected(error::out_of_bounds);
  }
  pos_ = buffer_.size();
  anchor_ = pos_;
  scroll_ = 0;
  history_.clear();
  scroll_to_cursor();
  invalidate();
  value_changed();
  return {};
}

MICROVIEW_INLINE bool input_line::undo() noexcept {
  edit_history::change c;
  if (!history_.undo(c)) {
    return false;
  }
  buffer_.erase(c.at, c.at + c.inserted.size());
  (void)buffer_.insert(c.at, c.removed); // the text before the edit fitted
  pos_ = c.cursor < buffer_.size() ? c.cursor : buffer_.size();
  anchor_ = c.anchor < buffer_.size() ? c.anchor : buffer_.size();
  scroll_to_cursor();
  invalidate();
  value_changed();
  return true;
}

MICROVIEW_INLINE bool input_line::redo() noexcept {
  edit_history::change c;
  if (!history_.redo(c)) {
    return false;
  }
  buffer_.erase(c.at, c.at + c.removed.size());
  (void)buffer_.insert(c.at, c.inserted); // the text after the edit fitted
  pos_ = c.at + c.inserted.size();
  anchor_ = pos_;
  scroll_to_cursor();
  invalidate();
  value_changed();
  return true;
}

MICROVIEW_INLINE result<void> input_line::validate() noexcept {
  return validator_ ? validator_->check(text()) : result<void>{};
}

MICROVIEW_INLINE void input_line::draw(canvas &c) noexcept {
  const theme &t = c.colors();
  const style &st = focused() ? t.input_focused : t.input;
  c.fill(c.bounds(), U' ', st);
  const string_view shown = text().substr(scroll_);
  const std::size_t from = selection_start();
  const std::size_t to = selection_end();
  if (from == to || !focused()) {
    (void)c.text({1, 0}, shown, st);
  } else {
    // Three runs: before, inside and after the selection (each clipped to what is scrolled into view).
    const std::size_t a = from > scroll_ ? from - scroll_ : 0;
    const std::size_t b = to > scroll_ ? to - scroll_ : 0;
    int x = 1;
    x += c.text({x, 0}, shown.substr(0, a), st);
    x += c.text({x, 0}, shown.substr(a, b - a), t.selection);
    (void)c.text({x, 0}, shown.substr(b), st);
  }
  if (scroll_ > 0) {
    (void)c.put({0, 0}, U'◄', st);
  }
  if (text_width(shown) > size().width - 2 - reserved_) {
    (void)c.put({size().width - 1 - reserved_, 0}, U'►', st);
  }
}

MICROVIEW_INLINE reloco::optional<point> input_line::cursor() const noexcept {
  return point{1 + text_width(text().substr(scroll_, pos_ - scroll_)), 0};
}

MICROVIEW_INLINE void input_line::handle_event(event &e) noexcept {
  if (e.kind == event_kind::mouse) {
    handle_mouse(e);
    return;
  }
  // With a completion list: Down or Ctrl+Space opens it; edits ask it again, below.
  const bool asks = completion_ && e.kind == event_kind::key &&
                    (e.is_key(key::down) || (e.code == key::character && e.ch == U' ' && e.mods == modifiers::ctrl));
  if (asks && completion()->open()) {
    e.clear();
    return;
  }
  const bool edits = completion_ && e.kind == event_kind::key &&
                     ((e.code == key::character && e.mods == modifiers::none && e.ch >= 0x20) ||
                      e.is_key(key::backspace) || e.is_key(key::del));
  const reloco::optional<view_host &> h = host();
  const reloco::span<const key_binding> keys =
      h ? h->edit_key_bindings() : reloco::span<const key_binding>(default_edit_key_bindings);
  if (const command_id c = detail::edit_command_of(e, keys); c != 0 && c != commands::find) {
    edit_command(c);
    e.clear();
    return;
  }
  if (e.kind != event_kind::key) {
    return;
  }
  const bool shift = has(e.mods, modifiers::shift);
  const bool ctrl = has(e.mods, modifiers::ctrl);
  bool handled = true;
  if (e.code == key::character && e.mods == modifiers::none && e.ch >= 0x20) {
    const reloco::utf8_encoded enc = reloco::encode_utf8(e.ch);
    (void)replace_selection(enc.view(), edit_kind::typing);
  } else if (e.is_key(key::backspace)) {
    const bool single = selection_start() == selection_end();
    if (single && pos_ > 0) {
      anchor_ = buffer_.previous(pos_);
    }
    (void)replace_selection({}, single ? edit_kind::deleting : edit_kind::other);
  } else if (e.is_key(key::del)) {
    const bool single = selection_start() == selection_end();
    if (single && pos_ < buffer_.size()) {
      anchor_ = buffer_.next(pos_);
    }
    (void)replace_selection({}, single ? edit_kind::deleting : edit_kind::other);
  } else if (e.code == key::left) {
    move_to(ctrl ? buffer_.word_left(pos_) : buffer_.previous(pos_), shift);
  } else if (e.code == key::right) {
    move_to(ctrl ? buffer_.word_right(pos_) : buffer_.next(pos_), shift);
  } else if (e.code == key::home) {
    move_to(0, shift);
  } else if (e.code == key::end) {
    move_to(buffer_.size(), shift);
  } else {
    handled = false;
  }
  if (handled) {
    scroll_to_cursor();
    invalidate();
    e.clear();
    if (edits) {
      completion()->text_changed();
    }
  }
}

MICROVIEW_INLINE input_line::~input_line() {
  if (const reloco::optional<autocomplete &> list = completion()) {
    list->line_gone(); // the list outlives the line: it forgets it
  }
}

MICROVIEW_INLINE bool input_line::replace_text(string_view t) noexcept {
  anchor_ = 0;
  pos_ = buffer_.size();
  history_.seal();
  const bool done = replace_selection(t, edit_kind::other);
  if (!done) {
    anchor_ = pos_; // nothing changed: no selection either
  }
  scroll_to_cursor();
  invalidate();
  return done;
}

MICROVIEW_INLINE void input_line::handle_mouse(event &e) noexcept {
  if (e.button == mouse_button::right && e.action == mouse_action::press) {
    e.clear();
    (void)open_context_menu(e.pos);
    return;
  }
  if (e.button != mouse_button::left) {
    return;
  }
  if (e.action == mouse_action::press) {
    move_to(offset_at(e.pos.x - 1), false);
    if (e.clicks == 2) {
      anchor_ = buffer_.word_left(buffer_.next(pos_));
      pos_ = word_end(pos_);
    } else if (e.clicks >= 3) {
      anchor_ = 0;
      pos_ = buffer_.size();
    }
    selecting_ = e.clicks == 1;
  } else if (e.action == mouse_action::move && selecting_) {
    move_to(offset_at(e.pos.x - 1), true);
  } else if (e.action == mouse_action::release) {
    selecting_ = false;
  }
  scroll_to_cursor();
  invalidate();
  e.clear();
}

MICROVIEW_INLINE void input_line::edit_command(command_id c) noexcept {
  const reloco::optional<view_host &> h = host();
  if (c == commands::select_all) {
    select(0, buffer_.size());
    return;
  }
  if (c == commands::undo || c == commands::redo) {
    (void)(c == commands::undo ? undo() : redo());
    return;
  }
  if ((c == commands::copy || c == commands::cut) && h && selection_start() != selection_end()) {
    h->copy_to_clipboard(selected_text());
  }
  if (c == commands::cut) {
    (void)replace_selection({}, edit_kind::other);
  } else if (c == commands::paste && h) {
    // The clipboard's text stays valid until the next clipboard call; only its first line goes in.
    string_view clip = h->clipboard();
    const std::size_t eol = clip.find_first_of("\r\n");
    clip = clip.substr(0, eol);
    (void)replace_selection(clip, edit_kind::other);
  }
  scroll_to_cursor();
  invalidate();
}

MICROVIEW_INLINE bool input_line::replace_selection(string_view s, edit_kind kind) noexcept {
  const std::size_t from = selection_start();
  const std::size_t to = selection_end();
  if (from == to && s.empty()) {
    return false;
  }
  if (buffer_.size() - (to - from) + s.size() > buffer_.capacity()) {
    return false; // full
  }
  if (validator_ && !accepts_after(from, to, s)) {
    return false;
  }
  history_.record(from, text().substr(from, to - from), s, pos_, anchor_, kind);
  buffer_.erase(from, to);
  (void)buffer_.insert(from, s);
  pos_ = from + s.size();
  if (validator_ && !s.empty()) {
    for (char lit = validator_->next_literal(pos_); lit != '\0' && pos_ == buffer_.size();
         lit = validator_->next_literal(pos_)) {
      if (buffer_.size() >= buffer_.capacity()) {
        break;
      }
      history_.record(pos_, {}, string_view(&lit, 1), pos_, pos_, edit_kind::attach);
      (void)buffer_.insert(pos_, string_view(&lit, 1));
      ++pos_;
    }
  }
  anchor_ = pos_;
  value_changed();
  return true;
}

MICROVIEW_INLINE bool input_line::accepts_after(std::size_t from, std::size_t to, string_view s) noexcept {
  if (from == to && s.empty()) {
    return true;
  }
  // Make the edit, ask, and undo it if refused: the buffer has room (checked by the caller).
  reloco::array<char, 64> removed{};
  const std::size_t cut = to - from;
  if (cut > removed.size()) {
    return validator_->accepts(text()); // too big to undo cheaply; only the old text is judged
  }
  for (std::size_t i = 0; i < cut; ++i) {
    removed[i] = text()[from + i];
  }
  buffer_.erase(from, to);
  (void)buffer_.insert(from, s);
  const bool ok = validator_->accepts(text());
  buffer_.erase(from, from + s.size());
  (void)buffer_.insert(from, string_view(removed.data(), cut));
  return ok;
}

MICROVIEW_INLINE std::size_t input_line::offset_at(int column) const noexcept {
  std::size_t at = scroll_;
  int x = 0;
  while (at < buffer_.size()) {
    const reloco::utf_decoded d = reloco::decode_utf8(text(), at);
    const int w = char_width(d.valid ? d.code_point : U'�');
    if (x + w > column) {
      break;
    }
    x += w;
    at += d.length;
  }
  return at;
}

MICROVIEW_INLINE bool input_line::open_context_menu(point local) noexcept {
  // The menu outlives this call: the command arrives later, from the application's loop.
  return open_popup_menu(*this, local, detail::edit_menu.as_span(), [this](command_id c) noexcept {
    if (c != 0) {
      edit_command(c);
    }
  });
}

MICROVIEW_INLINE MICROVIEW_IMPL(button) MICROVIEW_INLINE MICROVIEW_IMPL(check_box) MICROVIEW_INLINE
    MICROVIEW_IMPL(radio_buttons) MICROVIEW_INLINE MICROVIEW_IMPL(input_line)

} // namespace microview
