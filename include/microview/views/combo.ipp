// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "combo.hpp"

namespace microview {

MICROVIEW_INLINE void history::add(string_view s) noexcept {
  if (s.empty() || s.size() > text_.size() || entries_.empty()) {
    return;
  }
  for (std::size_t i = 0; i < count_; ++i) {
    if (entries_[i] == s) {
      remove(i);
      break;
    }
  }
  while (count_ > 0 && (count_ == entries_.size() || used() + s.size() > text_.size())) {
    remove(count_ - 1);
  }
  // The bytes are packed oldest first, so the newest entry's bytes come last.
  const std::size_t at = used();
  reloco::span<char>(text_).subspan(at, s.size()).copy_from(reloco::span<const char>(s));
  for (std::size_t i = count_; i > 0; --i) {
    const string_view older = entries_[i - 1];
    entries_[i] = older;
  }
  const reloco::span<char> bytes = text_.subspan(at, s.size());
  entries_[0] = string_view(bytes.data(), bytes.size());
  ++count_;
}

MICROVIEW_INLINE void history::remove(std::size_t i) noexcept {
  const std::size_t from = offset_of(i);
  const std::size_t gone = entries_[i].size();
  const std::size_t end = used();
  for (std::size_t j = from + gone; j < end; ++j) {
    const char ch = text_[j];
    text_[j - gone] = ch;
  }
  for (std::size_t j = i; reloco::saturating_sum(j, 1U) < count_; ++j) {
    const string_view next = entries_[j + 1];
    entries_[j] = next;
  }
  --count_;
  for (std::size_t j = 0; j < count_; ++j) {
    const reloco::span<char> bytes = text_.subspan(offset_of(j), entries_[j].size());
    entries_[j] = string_view(bytes.data(), bytes.size());
  }
}

MICROVIEW_INLINE void combo_box::open_list() const noexcept {
  const reloco::span<const string_view> items = history_.get() ? history_.get()->entries() : items_.get();
  if (items.empty()) {
    return;
  }
  std::size_t current = 0;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (items[i] == *text()) {
      current = i;
    }
  }
  if (const reloco::optional<const view_host &> h = host()) {
    // The pick arrives later, from the application's loop; the items do not change while the list is open.
    (void)h->open_list(items, size().width, rows_.get(), current, screen_origin() + point{0, 1},
                       [this](std::size_t i) noexcept { picked(i); });
  }
}

MICROVIEW_INLINE void combo_box::draw(canvas &c) const noexcept {
  input_line::draw(c);
  (void)c.put({size().width - 1, 0}, U'▼', c.colors().button);
}

MICROVIEW_INLINE void combo_box::handle_event(event &e) const noexcept {
  if ((e.kind == event_kind::mouse && e.action == mouse_action::press && e.button == mouse_button::left &&
       e.pos.x == size().width - 1) ||
      e.is_key(key::down, modifiers::alt) || e.is_key(key::f4)) {
    e.clear();
    open_list();
    return;
  }
  if (e.is_key(key::enter) && history_.get()) {
    history_.get()->add(*text()); // and Enter goes on, to the dialog's default command
  }
  input_line::handle_event(e);
}

MICROVIEW_INLINE MICROVIEW_IMPL(combo_box)

} // namespace microview
