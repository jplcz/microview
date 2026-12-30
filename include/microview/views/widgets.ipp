// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "widgets.hpp"

#include <reloco/array.hpp>
#include <reloco/utf.hpp>

namespace microview {

MICROVIEW_INLINE void status_line::draw(canvas &c) const noexcept {
  const style &normal = c.colors().status;
  const style &hot = c.colors().status_hotkey;
  c.fill(c.bounds(), U' ', normal);
  const int end = 1 + c.hotkey_text({1, 0}, text_.get(), normal, hot);
  if (!hint_.get().empty()) {
    const int x = end + 1;
    (void)c.put({x, 0}, U'│', normal);
    (void)c.text({x + 2, 0}, hint_.get(), normal);
  }
  if (const reloco::optional<std::pair<int, int>> h = hint_at(pointer_.get())) {
    c.tint({h->first, 0, h->second - h->first, 1}, c.colors().hover);
  }
}

MICROVIEW_INLINE void status_line::set_pointer(int x) const noexcept {
  const reloco::optional<std::pair<int, int>> was = hint_at(pointer_.get());
  pointer_.set(x);
  const reloco::optional<std::pair<int, int>> now = hint_at(pointer_.get());
  if (was.has_value() != now.has_value() || (was && was->first != now->first)) {
    invalidate();
  }
}

// From column 1: a hint starts at its opening `~` and ends at its last character before the next hint's.
MICROVIEW_INLINE reloco::optional<std::pair<int, int>> status_line::hint_at(int x) const noexcept {
  if (x < 1) {
    return reloco::nullopt;
  }
  int col = 1;
  int start = -1;    // the hint being walked
  int last_end = -1; // past its last character other than a space
  bool in_key = false;
  for (std::size_t i = 0; i < text_.get().size();) {
    if (text_.get()[i] == '~') {
      if (!in_key) {
        if (start >= 0 && x >= start && x < last_end) {
          return std::pair<int, int>{start, last_end};
        }
        start = col;
        last_end = col;
      }
      in_key = !in_key;
      ++i;
      continue;
    }
    const reloco::utf_decoded d = reloco::decode_utf8(text_.get(), i);
    const int w = char_width(d.valid ? d.code_point : U'?');
    col += w;
    if (text_.get()[i] != ' ') {
      last_end = col;
    }
    i += d.length > 0 ? d.length : 1;
  }
  if (start >= 0 && x >= start && x < last_end) {
    return std::pair<int, int>{start, last_end};
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE void status_line::handle_event(event &e) const noexcept {
  if (e.kind != event_kind::mouse || e.button != mouse_button::left) {
    return;
  }
  if (e.action == mouse_action::press) {
    if (const reloco::optional<event> k = key_at(e.pos.x)) {
      e = *k; // the application sends it on as a key
      return;
    }
  }
  e.clear();
}

// The text is drawn from column 1. A hint runs from its `~` to the next hint's; its key is between the `~`s, and
// alternatives in it ("PgUp/PgDn") share the modifiers of the first ("Ctrl+").
MICROVIEW_INLINE reloco::optional<event> status_line::key_at(int x) const noexcept {
  int col = 1;
  bool in_key = false;
  std::size_t key_from = 0; // the key text of the hint being walked
  std::size_t key_to = 0;
  int key_col = 0;          // where that key starts on screen
  std::size_t hit_from = 0; // the hint clicked: its key text, and the column clicked within the key (-1: on
  std::size_t hit_to = 0;   // its words)
  int hit_offset = -1;
  bool hit = false;
  bool seen = false; // a hint has begun
  for (std::size_t i = 0; i < text_.get().size();) {
    if (text_.get()[i] == '~') {
      if (!in_key) {
        if (seen && hit) {
          break; // the clicked hint ended here
        }
        seen = true;
        key_from = i + 1;
        key_col = col;
      } else {
        key_to = i;
      }
      in_key = !in_key;
      ++i;
      continue;
    }
    const reloco::utf_decoded d = reloco::decode_utf8(text_.get(), i);
    const int w = char_width(d.valid ? d.code_point : U'?');
    if (seen && x >= col && x < col + w) {
      hit = true;
      hit_from = key_from;
      hit_to = in_key ? text_.get().size() : key_to; // still inside the key: it ends at the next `~`
      hit_offset = in_key ? col - key_col : -1;
    }
    col += w;
    i += d.length > 0 ? d.length : 1;
  }
  if (!hit) {
    return reloco::nullopt;
  }
  string_view keys = text_.get().substr(hit_from, hit_to - hit_from);
  if (const std::size_t close = keys.find('~'); close != string_view::npos) {
    keys = keys.substr(0, close);
  }
  // The alternative under the click (the first when the words were clicked), with the first one's modifiers.
  const std::size_t last_plus = keys.substr(0, keys.find('/')).rfind('+');
  const string_view prefix = last_plus == string_view::npos ? string_view{} : keys.substr(0, last_plus + 1);
  std::size_t from = 0;
  int at = 0;
  for (;;) {
    const std::size_t slash = keys.find('/', from);
    const std::size_t to = slash == string_view::npos ? keys.size() : slash;
    const int width = text_width(keys.substr(from, to - from));
    if (slash == string_view::npos || hit_offset < 0 || hit_offset < at + width) {
      const string_view alt = keys.substr(from, to - from);
      if (from == 0 || alt.find('+') != string_view::npos || prefix.empty()) {
        return key_event_of(alt);
      }
      reloco::array<char, 48> joined{};
      std::size_t n = 0;
      for (const string_view part : {prefix, alt}) {
        for (const char ch : part) {
          if (n < joined.size()) {
            joined[n++] = ch;
          }
        }
      }
      return key_event_of(string_view(reloco::span<const char>(joined).first(n)));
    }
    at += width + 1;
    from = to + 1;
  }
}

MICROVIEW_INLINE void label::draw(canvas &c) const noexcept {
  const style &st = body_style(c.colors());
  c.fill(c.bounds(), U' ', st);
  (void)c.hotkey_text({0, 0}, text_.get(), st, c.colors().hot(st));
}

MICROVIEW_INLINE void label::handle_event(event &e) const noexcept {
  const auto link = link_.borrow();
  if (link->get() && e.kind == event_kind::mouse && e.action == mouse_action::press && e.button == mouse_button::left) {
    focus_link();
    e.clear();
  }
}

MICROVIEW_INLINE void label::handle_hotkey(event &e) const noexcept {
  const auto link = link_.borrow();
  if (link->get() && hotkey_.get() != 0 && e.is_char(hotkey_.get(), modifiers::alt)) {
    focus_link();
    e.clear();
  }
}

MICROVIEW_INLINE void static_text::draw(canvas &c) const noexcept {
  const style &st = body_style(c.colors());
  c.fill(c.bounds(), U' ', st);
  int y = 0;
  for_each_wrapped_line(text_.get(), size().width,
                        [&c, &st, &y](string_view line) noexcept { (void)c.text({0, y++}, line, st); });
}

MICROVIEW_INLINE void copied_text::set_text(string_view t) const noexcept {
  {
    const auto stored = text_.borrow_mut();
    stored->size = t.size() < capacity ? t.size() : capacity;
    stored->bytes.as_span().first(stored->size).copy_from(reloco::span<const char>(t).first(stored->size));
  }
  invalidate();
}

MICROVIEW_INLINE reloco::cell_ref<string_view> copied_text::text() const noexcept {
  return text_.borrow().map(
      [](const copy &c) noexcept { return string_view(reloco::span<const char>(c.bytes).first(c.size)); });
}

MICROVIEW_INLINE void copied_text::describe(description &d) const noexcept { d.add(*text()); }

MICROVIEW_INLINE void copied_text::draw(canvas &c) const noexcept {
  const style &st = body_style(c.colors());
  c.fill(c.bounds(), U' ', st);
  const auto shown = text();
  int y = 0;
  for_each_wrapped_line(*shown, size().width,
                        [&c, &st, &y](string_view line) noexcept { (void)c.text({0, y++}, line, st); });
}

MICROVIEW_INLINE desktop::~desktop() = default;

MICROVIEW_INLINE MICROVIEW_IMPL(label) MICROVIEW_INLINE MICROVIEW_IMPL(static_text) MICROVIEW_INLINE
    MICROVIEW_IMPL(copied_text) MICROVIEW_INLINE
    MICROVIEW_IMPL(desktop) MICROVIEW_INLINE MICROVIEW_IMPL(status_line)

} // namespace microview
