// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "autocomplete.hpp"

namespace microview {

MICROVIEW_INLINE bool completions::add(string_view s) noexcept {
  if (count_ >= entries_.size() || s.size() > text_.size() - used_) {
    return false;
  }
  reloco::span<char>(text_).subspan(used_, s.size()).copy_from(reloco::span<const char>(s));
  entries_[count_++] = string_view(text_.subspan(used_, s.size()));
  used_ += s.size();
  return true;
}

MICROVIEW_INLINE void detail::completion_caret::draw(canvas &c) const noexcept { (void)c; }

MICROVIEW_INLINE reloco::optional<point> detail::completion_caret::cursor() const noexcept {
  const reloco::optional<const completion_popup &> list = owner() ? object_cast<completion_popup>(*owner()) : reloco::nullopt;
  const reloco::optional<const input_line &> line = list ? list->line() : reloco::nullopt;
  if (!line) {
    return {};
  }
  const reloco::optional<point> at = line->cursor();
  if (!at.has_value()) {
    return {};
  }
  // The line's cursor, from the list's corner (where this zero-sized view stands).
  const point screen = line->screen_origin() + *at;
  const point corner = list->screen_origin();
  return point{screen.x - corner.x, screen.y - corner.y};
}

MICROVIEW_INLINE completion_popup::completion_popup(autocomplete &owner) noexcept
    : popup({}), owner_(&owner), list_({}), bar_({}) {
  list_.set_scroll_bar(bar_);
  list_.set_focusable(false); // the caret has the focus, and with it the cursor
  insert(list_);
  insert(bar_);
  insert(caret_);
  focus(caret_);
}

MICROVIEW_INLINE reloco::optional<const input_line &> completion_popup::line() const noexcept { return owner().line(); }

MICROVIEW_INLINE void completion_popup::configure(reloco::span<const string_view> items, int width, int rows) const noexcept {
  const int count = to_int(items.size());
  const int h = count < 1 ? 1 : (count < rows ? count : rows);
  const bool scrolls = count > h;
  set_bounds({bounds().x, bounds().y, width, h});
  list_.set_bounds({0, 0, scrolls ? width - 1 : width, h});
  bar_.set_bounds({width - 1, 0, 1, h});
  bar_.set_visible(scrolls);
  list_.set_items(items);
  list_.set_current(0);
  invalidate();
}

MICROVIEW_INLINE void completion_popup::handle_popup_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    const bool inside = rect::at({}, size()).contains(e.pos);
    if (e.action == mouse_action::press && !inside) {
      finish(0);
    } else {
      const bool on_list = list_.bounds().contains(e.pos);
      handle_event(e);
      if (e.action == mouse_action::release && on_list) {
        finish(commands::ok);
      }
    }
    e.clear();
    return;
  }
  if (e.kind != event_kind::key) {
    return;
  }
  if (e.is_key(key::enter) || e.is_key(key::tab)) {
    finish(commands::ok);
  } else if (e.is_key(key::escape)) {
    finish(0);
  } else if (e.is_key(key::up) || e.is_key(key::down) || e.is_key(key::page_up) || e.is_key(key::page_down)) {
    list_.handle_event(e);
  } else if (const reloco::optional<const input_line &> line = owner().line()) {
    line->handle_event(e); // typing goes on in the line, which asks the list to follow
  }
  e.clear();
}

MICROVIEW_INLINE autocomplete::autocomplete(const input_line &line, completions &storage) noexcept
    : line_(&line), list_(storage) {
  if (const reloco::optional<autocomplete &> before = line.completion()) {
    before->line_gone();
  }
  RELOCO_UNSAFE("~autocomplete clears it, and ~input_line tells this object (line_gone): completion_ is null or live") {
    line.completion_.set(reloco::value_ptr<autocomplete>(this));
  }
}

MICROVIEW_INLINE autocomplete::~autocomplete() {
  close();
  if (const reloco::optional<const input_line &> l = line()) {
    l->completion_.set(nullptr);
  }
}

MICROVIEW_INLINE void autocomplete::line_gone() noexcept {
  close();
  line_ = nullptr;
}

MICROVIEW_INLINE bool autocomplete::ask() noexcept {
  list_.clear();
  const reloco::optional<const input_line &> l = line();
  if (l && source_) {
    source_(*l->text(), list_);
  }
  return !list_.empty();
}

MICROVIEW_INLINE bool autocomplete::open() noexcept {
  const reloco::optional<const input_line &> l = line();
  const reloco::optional<const view_host &> h = l ? l->host() : reloco::nullopt;
  if (!h || !ask()) {
    close();
    return false;
  }
  popup_.configure(list_.entries(), l->size().width, rows_);
  if (popup_.is_open()) {
    return true;
  }
  // The handler reaches this object through a raw pointer, as its popup's host holds it (Rust: Pin + Drop).
  RELOCO_UNSAFE("this object does not move (moves are deleted), and its destructor closes the popup, which ends the "
                "handler") {
    autocomplete *const self = this;
    h->open_popup(popup_, l->screen_origin() + point{0, 1}, [self](command_id c) noexcept {
      if (c == commands::ok) {
        self->accept(self->popup_.current());
      }
    });
  }
  return true;
}

MICROVIEW_INLINE void autocomplete::close() noexcept {
  if (!popup_.is_open()) {
    return;
  }
  if (const reloco::optional<const view_host &> h = popup_.host()) {
    h->close_popup(popup_);
  }
}

MICROVIEW_INLINE void autocomplete::text_changed() noexcept {
  const reloco::optional<const input_line &> l = line();
  if (!l) {
    return;
  }
  if (l->text()->size() < min_length_ || (!as_you_type_ && !popup_.is_open())) {
    close();
    return;
  }
  (void)open(); // closes when nothing completes the text
}

MICROVIEW_INLINE void autocomplete::accept(std::size_t i) noexcept {
  const reloco::span<const string_view> found = list_.entries();
  const reloco::optional<const input_line &> l = line();
  if (l && i < found.size()) {
    (void)l->replace_text(found[i]);
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(detail::completion_caret) MICROVIEW_INLINE MICROVIEW_IMPL(completion_popup)

} // namespace microview
