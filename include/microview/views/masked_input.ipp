// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "masked_input.hpp"

namespace microview {

namespace detail::masks {

[[nodiscard]] constexpr bool is_digit(char32_t c) noexcept { return c >= U'0' && c <= U'9'; }
[[nodiscard]] constexpr bool is_letter(char32_t c) noexcept {
  return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z');
}
[[nodiscard]] constexpr bool is_slot(char m) noexcept { return m == '9' || m == 'A' || m == 'X' || m == '*'; }

// The ASCII character @p c, as a byte (0 for anything else).
[[nodiscard]] constexpr char ascii(char32_t c) noexcept {
  constexpr string_view table =
      " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~";
  return c >= U' ' && c <= U'~' ? table[c - U' '] : '\0';
}

// The code of ASCII byte @p c (anything else: 0, which no position takes).
[[nodiscard]] constexpr char32_t code_of(char c) noexcept {
  for (char32_t k = U' '; k <= U'~'; ++k) {
    if (ascii(k) == c) {
      return k;
    }
  }
  return 0;
}

} // namespace detail::masks

MICROVIEW_INLINE masked_input::masked_input(rect bounds, string_view mask, reloco::span<char> storage) noexcept
    : view(bounds), mask_(mask), text_(storage), length_(mask.size() < storage.size() ? mask.size() : storage.size()) {
  set_focusable(true);
  clear();
}

MICROVIEW_INLINE masked_input::~masked_input() = default;

MICROVIEW_INLINE bool masked_input::is_slot(std::size_t i) const noexcept {
  return i < length_ && detail::masks::is_slot(mask_[i]);
}

MICROVIEW_INLINE bool masked_input::accepts(std::size_t i, char32_t c) const noexcept {
  if (!is_slot(i) || c < U' ' || c > U'~') {
    return false;
  }
  const char m = mask_[i];
  if (m == '9') {
    return detail::masks::is_digit(c);
  }
  if (m == 'A') {
    return detail::masks::is_letter(c);
  }
  if (m == 'X') {
    return detail::masks::is_digit(c) || detail::masks::is_letter(c);
  }
  return true;
}

MICROVIEW_INLINE void masked_input::clear() const noexcept {
  const auto history = history_.borrow_mut();
  for (std::size_t i = 0; i < length_; ++i) {
    text_[i] = is_slot(i) ? placeholder_.get() : mask_[i];
  }
  cursor_.set(next_slot(0));
  history->clear();
  invalidate();
  value_changed();
}

MICROVIEW_INLINE void masked_input::commit(std::size_t at, string_view bytes) const noexcept {
  const auto history = history_.borrow_mut();
  if (bytes.empty() || string_view(reloco::span<const char>(text_).subspan(at, bytes.size())) == bytes) {
    return;
  }
  history->seal(); // positions are replaced, never inserted: each change is a step of its own
  history->record(at, string_view(reloco::span<const char>(text_).subspan(at, bytes.size())), bytes, cursor_.get(),
                  cursor_.get(), edit_kind::other);
  reloco::span<char>(text_).subspan(at, bytes.size()).copy_from(reloco::span<const char>(bytes));
  invalidate();
  value_changed();
}

MICROVIEW_INLINE void masked_input::put(std::size_t at, char ch) const noexcept { commit(at, string_view(&ch, 1)); }

MICROVIEW_INLINE void masked_input::clear_recorded() const noexcept {
  reloco::array<char, 32> chunk{};
  for (std::size_t at = 0; at < length_; at += chunk.size()) {
    const std::size_t n = length_ - at < chunk.size() ? length_ - at : chunk.size();
    for (std::size_t i = 0; i < n; ++i) {
      chunk[i] = is_slot(at + i) ? placeholder_.get() : mask_[at + i];
    }
    commit(at, string_view(reloco::span<const char>(chunk).first(n)));
  }
  cursor_.set(next_slot(0));
}

MICROVIEW_INLINE void masked_input::paste(string_view text) const noexcept {
  reloco::array<char, 32> chunk{};
  std::size_t at = cursor_.get();
  std::size_t from = 0; // the next character of text to place
  while (at < length_ && from < text.size()) {
    const std::size_t start = at;
    const std::size_t n = length_ - start < chunk.size() ? length_ - start : chunk.size();
    reloco::span<char>(chunk).first(n).copy_from(reloco::span<const char>(text_).subspan(start, n));
    // Places characters until the chunk or the text runs out: literals in the text are skipped, as in set_text.
    while (at < reloco::saturating_sum(start, n) && from < text.size()) {
      if (!is_slot(at)) {
        ++at;
        continue;
      }
      const char ch = text[from++];
      if (accepts(at, detail::masks::code_of(ch))) {
        chunk[at - start] = ch;
        ++at;
      }
    }
    commit(start, string_view(reloco::span<const char>(chunk).first(at - start)));
  }
  const std::size_t n = next_slot(at);
  cursor_.set(n < length_ ? n : previous_slot(length_));
}

MICROVIEW_INLINE bool masked_input::undo() const noexcept {
  const auto history = history_.borrow_mut();
  edit_history::change c;
  if (!history->undo(c)) {
    return false;
  }
  for (std::size_t i = 0; i < c.removed.size() && reloco::saturating_sum(c.at, i) < length_; ++i) {
    text_[c.at + i] = c.removed[i];
  }
  cursor_.set(c.cursor < length_ ? c.cursor : previous_slot(length_));
  invalidate();
  value_changed();
  return true;
}

MICROVIEW_INLINE bool masked_input::redo() const noexcept {
  const auto history = history_.borrow_mut();
  edit_history::change c;
  if (!history->redo(c)) {
    return false;
  }
  for (std::size_t i = 0; i < c.inserted.size() && reloco::saturating_sum(c.at, i) < length_; ++i) {
    text_[c.at + i] = c.inserted[i];
  }
  const std::size_t n = next_slot(c.at + c.inserted.size());
  cursor_.set(n < length_ ? n : previous_slot(length_));
  invalidate();
  value_changed();
  return true;
}

MICROVIEW_INLINE void masked_input::edit_command(command_id c) const noexcept {
  const reloco::optional<const view_host &> h = host();
  if (c == commands::undo || c == commands::redo) {
    (void)(c == commands::undo ? undo() : redo());
  } else if ((c == commands::copy || c == commands::cut) && h && !empty()) {
    h->copy_to_clipboard(text());
    if (c == commands::cut) {
      clear_recorded();
    }
  } else if (c == commands::paste && h) {
    // Only the clipboard's first line goes in.
    const reloco::cell_ref<string_view> clip = h->clipboard();
    paste(clip->substr(0, clip->find_first_of("\r\n")));
  }
}

MICROVIEW_INLINE void masked_input::set_placeholder(char c) const noexcept {
  for (std::size_t i = 0; i < length_; ++i) {
    if (is_slot(i) && text_[i] == placeholder_.get()) {
      text_[i] = c;
    }
  }
  placeholder_.set(c);
  invalidate();
}

MICROVIEW_INLINE void masked_input::set_text(string_view value) const noexcept {
  clear();
  std::size_t at = next_slot(0);
  for (const char ch : value) {
    if (at >= length_) {
      break;
    }
    if (accepts(at, detail::masks::code_of(ch))) {
      text_[at] = ch;
      at = next_slot(at + 1);
    }
  }
  cursor_.set(at < length_ ? at : previous_slot(length_));
  invalidate();
  value_changed();
}

MICROVIEW_INLINE bool masked_input::complete() const noexcept {
  for (std::size_t i = 0; i < length_; ++i) {
    if (is_slot(i) && text_[i] == placeholder_.get()) {
      return false;
    }
  }
  return true;
}

MICROVIEW_INLINE bool masked_input::empty() const noexcept {
  for (std::size_t i = 0; i < length_; ++i) {
    if (is_slot(i) && text_[i] != placeholder_.get()) {
      return false;
    }
  }
  return true;
}

MICROVIEW_INLINE std::size_t masked_input::next_slot(std::size_t i) const noexcept {
  while (i < length_ && !is_slot(i)) {
    ++i;
  }
  return i;
}

MICROVIEW_INLINE std::size_t masked_input::previous_slot(std::size_t i) const noexcept {
  for (std::size_t j = i; j > 0; --j) {
    if (is_slot(j - 1)) {
      return j - 1;
    }
  }
  return i;
}

MICROVIEW_INLINE void masked_input::move_to(std::size_t i) const noexcept {
  const auto history = history_.borrow_mut();
  if (i != cursor_.get()) {
    history->seal();
    cursor_.set(i);
    invalidate();
  }
}

MICROVIEW_INLINE bool masked_input::handle_key(const event &e) const noexcept {
  if (e.is_key(key::left)) {
    move_to(previous_slot(cursor_.get()));
  } else if (e.is_key(key::right)) {
    const std::size_t n = next_slot(cursor_.get() + 1);
    move_to(n < length_ ? n : cursor_.get());
  } else if (e.is_key(key::home)) {
    move_to(next_slot(0));
  } else if (e.is_key(key::end)) {
    move_to(previous_slot(length_));
  } else if (e.is_key(key::backspace)) {
    // The cursor stays on the last position once it is filled: Backspace then clears that one.
    const bool last_filled = cursor_.get() == previous_slot(length_) && is_slot(cursor_.get()) && text_[cursor_.get()] != placeholder_.get();
    const std::size_t at = last_filled ? cursor_.get() : previous_slot(cursor_.get());
    if (at != cursor_.get() || last_filled) {
      put(at, placeholder_.get());
      cursor_.set(at);
      invalidate();
    }
  } else if (e.is_key(key::del)) {
    if (is_slot(cursor_.get())) {
      put(cursor_.get(), placeholder_.get());
    }
  } else if (e.code == key::character && !has(e.mods, modifiers::ctrl) && !has(e.mods, modifiers::alt)) {
    // A literal typed where it stands (or just after the cursor) moves past it.
    for (std::size_t i = cursor_.get(); i < length_ && !is_slot(i); ++i) {
      if (detail::masks::ascii(e.ch) == mask_[i]) {
        move_to(next_slot(i + 1) < length_ ? next_slot(i + 1) : cursor_.get());
        return true;
      }
    }
    if (cursor_.get() > 0 && cursor_.get() - 1 < length_ && !is_slot(cursor_.get() - 1) &&
        detail::masks::ascii(e.ch) == mask_[cursor_.get() - 1]) {
      return true; // just went past it
    }
    if (!accepts(cursor_.get(), e.ch)) {
      return true; // taken, and refused: nothing else should see it
    }
    put(cursor_.get(), detail::masks::ascii(e.ch));
    const std::size_t n = next_slot(cursor_.get() + 1);
    cursor_.set(n < length_ ? n : cursor_.get());
    invalidate();
  } else {
    return false;
  }
  return true;
}

MICROVIEW_INLINE void masked_input::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    if (e.button == mouse_button::left && e.action == mouse_action::press) {
      const std::size_t at = to_size(e.pos.x > 1 ? e.pos.x - 1 : 0);
      const std::size_t slot = next_slot(at < length_ ? at : length_);
      move_to(slot < length_ ? slot : previous_slot(length_));
      e.clear();
    }
    return;
  }
  const reloco::optional<const view_host &> h = host();
  const reloco::span<const key_binding> keys =
      h ? h->edit_key_bindings() : reloco::span<const key_binding>(default_edit_key_bindings);
  if (const command_id c = detail::edit_command_of(e, keys);
      c != 0 && c != commands::find && c != commands::select_all) {
    edit_command(c);
    e.clear();
    return;
  }
  if (e.kind == event_kind::key && handle_key(e)) {
    e.clear();
  }
}

MICROVIEW_INLINE void masked_input::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &st = focused() ? t.input_focused : t.input;
  const style blank = theme::overlay(st, t.muted);
  c.fill(c.bounds(), U' ', st);
  int x = 1;
  for (std::size_t i = 0; i < length_; ++i, ++x) {
    const bool unfilled = is_slot(i) && text_[i] == placeholder_.get();
    (void)c.text({x, 0}, string_view(&text_[i], 1), unfilled || !is_slot(i) ? blank : st);
  }
}

MICROVIEW_INLINE reloco::optional<point> masked_input::cursor() const noexcept {
  return point{1 + reloco::checked_cast<int>(cursor_.get()).unwrap_or(0), 0};
}

MICROVIEW_INLINE result<void> masked_input::validate() const noexcept {
  if (empty() || complete()) {
    return {};
  }
  return reloco::unexpected(error::invalid_argument);
}

MICROVIEW_INLINE void masked_input::describe(description &d) const noexcept {
  d.add("edit");
  d.add(empty() ? string_view("blank") : text());
  if (!empty() && !complete()) {
    d.add("incomplete");
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(masked_input)

} // namespace microview
