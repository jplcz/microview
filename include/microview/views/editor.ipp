// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "editor.hpp"

#include <reloco/array.hpp>

namespace microview {

// ---- text and undo --------------------------------------------------------------------------------------------

MICROVIEW_INLINE result<void> editor::set_text(string_view t) const noexcept {
  {
    const auto buffer = buffer_.borrow_mut();
    if (!buffer->assign(t)) {
      return reloco::unexpected(buffer->growable() ? error::allocation_failed : error::out_of_bounds);
    }
  }
  pos_.set(0);
  anchor_.set(0);
  top_.set(0);
  left_.set(0);
  syntax_at_.set(0);
  syntax_state_.set({});
  modified_.set(false);
  lines_.set(count_lines());
  {
    const auto history = history_.borrow_mut();
    history->clear();
  }
  changed();
  return {};
}

namespace detail {

namespace find {

[[nodiscard]] constexpr char fold(char c, bool match_case) noexcept {
  constexpr char to_lower = 'a' - 'A';
  if (match_case || c < 'A' || c > 'Z') {
    return c;
  }
  c += to_lower; // 'A'..'Z' to 'a'..'z'
  return c;
}

[[nodiscard]] constexpr bool word_char(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
         (static_cast<unsigned char>(c) & 0x80U) != 0;
}

[[nodiscard]] inline bool matches_at(string_view text, string_view needle, std::size_t at,
                                     const find_options &o) noexcept {
  if (reloco::saturating_sum(at, needle.size()) > text.size()) {
    return false;
  }
  for (std::size_t i = 0; i < needle.size(); ++i) {
    if (fold(text[at + i], o.match_case) != fold(needle[i], o.match_case)) {
      return false;
    }
  }
  if (o.whole_words) {
    const std::size_t end = reloco::saturating_sum(at, needle.size());
    if ((at > 0 && word_char(text[at - 1])) || (end < text.size() && word_char(text[end]))) {
      return false;
    }
  }
  return true;
}

} // namespace find

MICROVIEW_INLINE reloco::optional<std::size_t> find_text(string_view text, string_view needle, std::size_t from,
                                                         std::size_t to, const find_options &options) noexcept {
  if (needle.empty() || needle.size() > text.size()) {
    return reloco::nullopt;
  }
  const std::size_t last = text.size() - needle.size(); // the last start a match can have
  to = to <= last + 1 ? to : last + 1;
  if (from >= to) {
    return reloco::nullopt;
  }
  if (options.backwards) {
    for (std::size_t at = to; at-- > from;) {
      if (find::matches_at(text, needle, at, options)) {
        return at;
      }
    }
    return reloco::nullopt;
  }
  for (std::size_t at = from; at < to; ++at) {
    if (find::matches_at(text, needle, at, options)) {
      return at;
    }
  }
  return reloco::nullopt;
}

} // namespace detail

MICROVIEW_INLINE bool editor::find_next(string_view needle, const find_options &options) const noexcept {
  const auto all_ref = text();
  const string_view all = *all_ref;
  const std::size_t start = selection_start();
  const std::size_t end = selection_end();
  reloco::optional<std::size_t> at{};
  if (options.backwards) {
    at = detail::find_text(all, needle, 0, start, options);
    if (!at.has_value() && options.wrap) {
      at = detail::find_text(all, needle, start, all.size(), options);
    }
  } else {
    at = detail::find_text(all, needle, end > start ? start + 1 : end, all.size(), options);
    if (!at.has_value() && options.wrap) {
      at = detail::find_text(all, needle, 0, end, options);
    }
  }
  if (!at.has_value()) {
    return false;
  }
  select(*at, *at + needle.size());
  return true;
}

MICROVIEW_INLINE void editor::start_search(const find_options &options) const noexcept {
  searching_.set(true);
  search_failed_.set(false);
  search_length_.set(0);
  search_pos_.set(pos_.get());
  search_anchor_.set(anchor_.get());
  find_options forwards = options;
  forwards.backwards = false;
  search_options_.set(forwards);
  invalidate();
}

MICROVIEW_INLINE void editor::stop_search(bool restore) const noexcept {
  if (!searching_.get()) {
    return;
  }
  searching_.set(false);
  if (restore) {
    select(search_anchor_.get(), search_pos_.get());
  }
  invalidate();
}

MICROVIEW_INLINE void editor::search_from(std::size_t from) const noexcept {
  const auto buffer = buffer_.borrow();
  const std::size_t length = search_length_.get();
  if (length == 0) {
    search_failed_.set(false);
    select(search_anchor_.get(), search_pos_.get());
    return;
  }
  const std::size_t size = buffer->size();
  reloco::optional<std::size_t> at = detail::find_text(buffer->text(), *search_text(), clamp(from), size, search_options_.get());
  if (!at.has_value() && search_options_.get().wrap) {
    at = detail::find_text(buffer->text(), *search_text(), 0, clamp(from), search_options_.get());
  }
  search_failed_.set(!at.has_value());
  if (at.has_value()) {
    select(*at, *at + length);
  }
  invalidate();
}

MICROVIEW_INLINE bool editor::handle_search_key(const event &e) const noexcept {
  const std::size_t from = search_pos_.get() < search_anchor_.get() ? search_pos_.get() : search_anchor_.get();
  if (e.code == key::character && (e.mods == modifiers::none || e.mods == modifiers::shift) && e.ch >= 0x20) {
    const reloco::utf8_encoded enc = reloco::encode_utf8(e.ch);
    if (reloco::saturating_sum(search_length_.get(), enc.view().size()) <= search_capacity) {
      {
        const auto search = search_.borrow_mut();
        for (const char b : enc.view()) {
          (*search)[search_length_.get()] = b;
          search_length_.set(search_length_.get() + 1);
        }
      }
      search_from(search_failed_.get() ? from : selection_start());
    }
    return true;
  }
  if (e.is_key(key::backspace)) {
    while (search_length_.get() > 0) { // a whole character: its continuation bytes, then its first
      search_length_.set(search_length_.get() - 1);
      const auto search = search_.borrow();
      const auto b = static_cast<unsigned char>((*search)[search_length_.get()]);
      if ((b & 0xC0U) != 0x80U) {
        break;
      }
    }
    search_from(from);
    return true;
  }
  if (e.is_key(key::f3)) {
    search_from(selection_start() + 1);
    return true;
  }
  if (e.is_key(key::enter) || e.is_key(key::escape)) {
    stop_search(e.code == key::escape);
    return true;
  }
  stop_search(false);
  return false;
}

MICROVIEW_INLINE bool editor::replace_next(string_view needle, string_view replacement,
                                           const find_options &options) const noexcept {
  const std::size_t start = selection_start();
  if (selection_end() - start == needle.size() && detail::find::matches_at(*text(), needle, start, options)) {
    if (!replace_selection(replacement, edit_kind::other)) {
      return false;
    }
    const std::size_t from = options.backwards ? start : start + replacement.size(); // past what was put in
    select(from, from);
  }
  return find_next(needle, options);
}

MICROVIEW_INLINE std::size_t editor::replace_all(string_view needle, string_view replacement,
                                                 const find_options &options) const noexcept {
  find_options forward = options;
  forward.backwards = false;
  std::size_t count = 0;
  std::size_t from = 0;
  for (;;) {
    const reloco::optional<std::size_t> at = detail::find_text(*text(), needle, from, text()->size(), forward);
    if (!at.has_value()) {
      break;
    }
    select(*at, *at + needle.size());
    if (!replace_selection(replacement, edit_kind::other)) {
      break; // full
    }
    ++count;
    from = *at + replacement.size();
  }
  return count;
}

MICROVIEW_INLINE void editor::select(std::size_t from, std::size_t to) const noexcept {
  anchor_.set(clamp(from));
  pos_.set(clamp(to));
  want_column_.set(column_in_row(pos_.get()));
  {
    const auto history = history_.borrow_mut();
    history->seal();
  }
  changed();
}

MICROVIEW_INLINE bool editor::replace_selection(string_view s, edit_kind kind) const noexcept {
  if (read_only_.get()) {
    return false;
  }
  const std::size_t from = selection_start();
  const std::size_t to = selection_end();
  if (from == to && s.empty()) {
    return false;
  }
  {
    const auto buffer = buffer_.borrow_mut();
    if (!buffer->reserve(buffer->size() - (to - from) + s.size())) {
      return false; // full, or no memory
    }
    const auto history = history_.borrow_mut();
    history->record(from, buffer->text().substr(from, to - from), s, pos_.get(), anchor_.get(), kind);
  }
  apply_change(from, to - from, s);
  pos_.set(from + s.size());
  anchor_.set(pos_.get());
  want_column_.set(column_in_row(pos_.get()));
  modified_.set(true);
  changed();
  return true;
}

MICROVIEW_INLINE void editor::apply_change(std::size_t at, std::size_t remove, string_view insert) const noexcept {
  {
    const auto buffer = buffer_.borrow_mut();
    buffer->erase(at, at + remove);
    (void)buffer->insert(at, insert); // undo and redo restore a text that fitted before
  }
  lines_.set(count_lines());
  if (at < syntax_at_.get()) {
    syntax_at_.set(0);
    syntax_state_.set({});
  }
}

MICROVIEW_INLINE bool editor::undo() const noexcept {
  edit_history::change c;
  if (read_only_.get()) {
    return false;
  }
  if (const auto history = history_.borrow_mut(); !history->undo(c)) {
    return false;
  }
  apply_change(c.at, c.inserted.size(), c.removed);
  pos_.set(clamp(c.cursor));
  anchor_.set(clamp(c.anchor));
  want_column_.set(column_in_row(pos_.get()));
  modified_.set(true);
  changed();
  return true;
}

MICROVIEW_INLINE bool editor::redo() const noexcept {
  edit_history::change c;
  if (read_only_.get()) {
    return false;
  }
  if (const auto history = history_.borrow_mut(); !history->redo(c)) {
    return false;
  }
  apply_change(c.at, c.removed.size(), c.inserted);
  pos_.set(clamp(c.at + c.inserted.size()));
  anchor_.set(pos_.get());
  want_column_.set(column_in_row(pos_.get()));
  modified_.set(true);
  changed();
  return true;
}

MICROVIEW_INLINE void editor::set_word_wrap(bool wrap) const noexcept {
  wrap_.set(wrap);
  left_.set(0);
  top_.set(0);
  want_column_.set(column_in_row(pos_.get()));
  changed();
}

// ---- scroll bars ----------------------------------------------------------------------------------------------

MICROVIEW_INLINE void editor::set_scroll_bars(reloco::optional<const scroll_bar &> horizontal,
                                              reloco::optional<const scroll_bar &> vertical) const noexcept {
  unlink_bar(hbar_, horizontal.as_ptr());
  unlink_bar(vbar_, vertical.as_ptr());
  RELOCO_UNSAFE("a bar and its client unlink each other when either is destroyed (scroll_bar_gone, ~editor): the bar "
                "is null or live") {
    hbar_.set(horizontal.as_ptr());
    vbar_.set(vertical.as_ptr());
  }
  if (horizontal) {
    horizontal->set_client(*this);
  }
  if (vertical) {
    vertical->set_client(*this);
  }
  sync_bars();
}

MICROVIEW_INLINE void editor::scrolled(const scroll_bar &bar) const noexcept {
  if (&bar == vbar_.get().get()) {
    top_.set(to_size(bar.value()));
  } else if (&bar == hbar_.get().get()) {
    left_.set(wrapping() ? 0 : bar.value());
  }
  invalidate();
}

MICROVIEW_INLINE void editor::scroll_bar_gone(const scroll_bar &bar) const noexcept {
  if (&bar == vbar_.get().get()) {
    vbar_.set(nullptr);
  }
  if (&bar == hbar_.get().get()) {
    hbar_.set(nullptr);
  }
}

MICROVIEW_INLINE void editor::sync_bars() const noexcept {
  const int page = size().height > 1 ? size().height - 1 : 1;
  if (vbar_.get().get()) {
    const std::size_t rows = row_count();
    const int last = rows > to_size(size().height) ? to_int(rows - to_size(size().height)) : 0;
    vbar()->set_params(to_int(top_.get()), 0, last, page);
  }
  if (hbar_.get().get()) {
    hbar()->set_params(left_.get(), 0, wrapping() ? 0 : 255, text_columns() > 1 ? text_columns() - 1 : 1);
  }
}

MICROVIEW_INLINE void editor::unlink_bar(const reloco::cell<reloco::value_ptr<const scroll_bar>> &current,
                                         const scroll_bar *replacement) const noexcept {
  if (const reloco::value_ptr<const scroll_bar> old = current.get(); old && old.get() != replacement) {
    current.set(nullptr);
    RELOCO_UNSAFE(
        "a bar and its client unlink each other when either is destroyed (scroll_bar_gone, ~editor): old is live") {
      old->clear_client();
    }
  }
}

// ---- drawing --------------------------------------------------------------------------------------------------

MICROVIEW_INLINE int editor::gutter_width() const noexcept {
  if (!numbers_.get()) {
    return 0;
  }
  int digits = 1;
  for (std::size_t n = lines_.get(); n >= 10; n /= 10) {
    ++digits;
  }
  return (digits < 2 ? 2 : digits) + 1; // and a space before the text
}

MICROVIEW_INLINE style editor::highlighted(std::size_t at, const style &base) const noexcept {
  style s = base;
  const auto highlights = highlights_.borrow();
  for (std::size_t i = 0; i < highlight_count_.get(); ++i) { // the last mark wins
    const highlight_span &h = (*highlights)[i];
    if (at >= h.from && at < h.to) {
      s.fg = h.fg.is_default() ? base.fg : h.fg;
      s.attrs = base.attrs | h.attrs;
    }
  }
  return s;
}

namespace detail {
[[nodiscard]] inline const style &syntax_style(const theme &t RELOCO_LIFETIMEBOUND, syntax_kind kind) noexcept {
  switch (kind) {
  case syntax_kind::keyword:
    return t.syntax_keyword;
  case syntax_kind::type:
    return t.syntax_type;
  case syntax_kind::value:
    return t.syntax_value;
  case syntax_kind::string:
    return t.syntax_string;
  case syntax_kind::comment:
    return t.syntax_comment;
  case syntax_kind::directive:
    return t.syntax_directive;
  case syntax_kind::key:
    break;
  }
  return t.syntax_key;
}
} // namespace detail

MICROVIEW_INLINE syntax_state editor::syntax_before(const syntax_language &language, std::size_t at) const noexcept {
  const auto buffer = buffer_.borrow();
  const string_view text = buffer->text();
  const bool near = syntax_at_.get() <= at;
  std::size_t from = near ? syntax_at_.get() : 0;
  syntax_state state = near ? syntax_state_.get() : syntax_state{};
  while (from < at) {
    const std::size_t end = line_end(from);
    syntax_scanner line(language, text.substr(from, end - from), state);
    while (line.next()) {
    }
    state = line.state();
    from = end + 1;
  }
  syntax_at_.set(at);
  syntax_state_.set(state);
  return state;
}

MICROVIEW_INLINE void editor::draw(canvas &c) const noexcept {
  const auto paint = highlighter_.borrow_mut();
  const auto buffer = buffer_.borrow();
  const theme &t = c.colors();
  const style &st = focused() ? t.input_focused : t.input;
  c.fill(c.bounds(), U' ', st);
  const int gutter = gutter_width();
  canvas body = c.sub({gutter, 0, text_columns(), size().height});
  const style numbers = theme::overlay(st, t.muted);
  const std::size_t sel_from = selection_start();
  const std::size_t sel_to = focused() ? selection_end() : sel_from;
  std::size_t start = start_of_row(top_.get());
  std::size_t line = line_of(start);
  std::size_t highlighted_line = npos;
  bool line_begins = start == line_start(start);
  highlight_count_.set(0);
  const reloco::optional<const syntax_language &> language = syntax_.get();
  const string_view text = buffer->text();
  std::size_t scanned_line = npos;
  reloco::optional<syntax_scanner> scanner{};
  reloco::optional<syntax_part> part{};
  for (int y = 0; y < size().height; ++y) {
    if (gutter > 0 && line_begins) {
      int digits = 1;
      for (std::size_t n = line + 1; n >= 10; n /= 10) {
        ++digits;
      }
      (void)c.print({gutter - 1 - digits, y}, numbers, "{}", line + 1); // right-aligned before the space
    }
    const std::size_t first = line_start(start);
    if ((*paint) && highlighted_line != line) { // once a line, for all its rows
      const auto highlights = highlights_.borrow_mut();
      highlight_sink sink(reloco::span<highlight_span>(highlights->data(), highlights->size()));
      (*paint)(line, buffer->text().substr(first, line_end(first) - first), sink);
      highlight_count_.set(sink.count());
      highlighted_line = line;
    }
    if (language && scanned_line != line) {
      syntax_state state{};
      if (scanner) { // the line above: the rest of it
        while (scanner->next()) {
        }
        state = scanner->state();
      } else {
        state = syntax_before(*language, first);
      }
      scanner.emplace(*language, text.substr(first, line_end(first) - first), state);
      part = scanner->next();
      scanned_line = line;
    }
    const std::size_t end = row_end(start);
    std::size_t at = start;
    int x = -left_.get();
    while (at < end && x < body.size().width) {
      const reloco::utf_decoded d = reloco::decode_utf8(buffer->text(), at);
      const char32_t ch = d.valid ? d.code_point : U'�';
      while (part && at - first >= part->to) {
        part = scanner->next();
      }
      const style base =
          part && at - first >= part->from ? theme::overlay(st, detail::syntax_style(t, part->kind)) : st;
      const style cs = at >= sel_from && at < sel_to ? t.selection : highlighted(at - first, base);
      x += x >= 0 ? body.put({x, y}, ch, cs) : char_width(ch);
      at += d.length > 0 ? d.length : 1;
    }
    const bool line_break = end < buffer->size() && buffer->text()[end] == '\n';
    if (line_break && end >= sel_from && end < sel_to && x >= 0 && x < body.size().width) {
      (void)body.put({x, y}, U' ', t.selection); // the selected line break
    }
    line_begins = line_break;
    line += line_break ? 1U : 0U;
    start = next_row(start);
    if (start == npos) {
      break;
    }
  }
  if (searching_.get() && size().height > 0) { // the prompt, over the bottom row
    const int y = size().height - 1;
    c.fill({0, y, size().width, 1}, U' ', t.status);
    const int x = c.text({0, y}, search_failed_.get() ? "Not found: " : "Search: ", t.status);
    (void)c.text({x, y}, *search_text(), t.status);
  }
}

MICROVIEW_INLINE reloco::optional<point> editor::cursor() const noexcept {
  if (searching_.get() && size().height > 0) {
    const int x = text_width(search_failed_.get() ? "Not found: " : "Search: ") + text_width(*search_text());
    return point{x < size().width ? x : size().width - 1, size().height - 1};
  }
  const std::size_t row = row_of(pos_.get());
  int x = column_in_row(pos_.get()) - left_.get();
  const int columns = text_columns();
  if (wrapping() && x >= columns) {
    x = columns - 1; // after the space a row ends on, past the edge
  }
  if (row < top_.get() || row >= reloco::saturating_sum(top_.get(), to_size(size().height)) || x < 0 || x >= columns) {
    return {};
  }
  return point{x + gutter_width(), to_int(row - top_.get())};
}

// ---- input ----------------------------------------------------------------------------------------------------

MICROVIEW_INLINE void editor::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    if (searching_.get() && e.action == mouse_action::press) {
      stop_search(false);
    }
    handle_mouse(e);
    return;
  }
  const reloco::optional<const view_host &> h = host();
  const reloco::span<const key_binding> keys =
      h ? h->edit_key_bindings() : reloco::span<const key_binding>(default_edit_key_bindings);
  if (const command_id c = detail::edit_command_of(e, keys); c != 0) {
    if (searching_.get() && c != commands::find) {
      stop_search(false);
    }
    edit_command(c);
    e.clear();
    return;
  }
  if (e.kind == event_kind::focus && !e.gained) {
    stop_search(false);
  }
  if (e.kind != event_kind::key) {
    return;
  }
  if (searching_.get() && handle_search_key(e)) {
    e.clear();
    return;
  }
  if (handle_movement(e) || handle_edit(e)) {
    e.clear();
  }
}

MICROVIEW_INLINE bool editor::handle_movement(const event &e) const noexcept {
  const auto buffer = buffer_.borrow();
  const bool shift = has(e.mods, modifiers::shift);
  const bool ctrl = has(e.mods, modifiers::ctrl);
  const std::size_t page = size().height > 1 ? to_size(size().height - 1) : 1;
  const std::size_t row = row_of(pos_.get());
  const std::size_t rows = row_count();
  if (e.code == key::left) {
    move_to(ctrl ? buffer->word_left(pos_.get()) : buffer->previous(pos_.get()), shift, true);
  } else if (e.code == key::right) {
    move_to(ctrl ? buffer->word_right(pos_.get()) : buffer->next(pos_.get()), shift, true);
  } else if (e.code == key::up) {
    move_to(offset_in_row(row > 0 ? row - 1 : 0, want_column_.get()), shift, row == 0);
  } else if (e.code == key::down) {
    move_to(offset_in_row(row + 1 < rows ? row + 1 : row, want_column_.get()), shift, row + 1 >= rows);
  } else if (e.code == key::page_up) {
    top_.set(top_.get() > page ? top_.get() - page : 0);
    move_to(offset_in_row(row > page ? row - page : 0, want_column_.get()), shift, false);
  } else if (e.code == key::page_down) {
    top_.set(reloco::saturating_sum(top_.get(), page) < rows ? top_.get() + page : top_.get());
    move_to(offset_in_row(reloco::saturating_sum(row, page) < rows ? row + page : rows - 1, want_column_.get()), shift,
            false);
  } else if (e.code == key::home) {
    move_to(ctrl ? 0 : line_start(pos_.get()), shift, true);
  } else if (e.code == key::end) {
    move_to(ctrl ? buffer->size() : line_end(pos_.get()), shift, true);
  } else {
    return false;
  }
  return true;
}

MICROVIEW_INLINE bool editor::handle_edit(const event &e) const noexcept {
  if (read_only_.get()) {
    return false;
  }
  if (e.code == key::character && e.mods == modifiers::none && e.ch >= 0x20) {
    const reloco::utf8_encoded enc = reloco::encode_utf8(e.ch);
    (void)replace_selection(enc.view(), edit_kind::typing);
  } else if (e.is_key(key::enter)) {
    insert_line_break();
  } else if (e.is_key(key::backspace) || e.is_key(key::del)) {
    const bool single = selection_start() == selection_end();
    if (single) {
      const auto buffer = buffer_.borrow();
      anchor_.set(e.code == key::backspace ? buffer->previous(pos_.get()) : buffer->next(pos_.get()));
    }
    (void)replace_selection({}, single ? edit_kind::deleting : edit_kind::other);
  } else {
    return false;
  }
  return true;
}

// Enter: a line break, then the indentation of the line it breaks; one step to undo.
MICROVIEW_INLINE void editor::insert_line_break() const noexcept {
  const std::size_t start = line_start(selection_start());
  reloco::array<char, 65> text_in{};
  text_in[0] = '\n';
  std::size_t n = 1;
  {
    const auto buffer = buffer_.borrow();
    while (n < text_in.size() && start + n - 1 < buffer->size() && buffer->text()[start + n - 1] == ' ') {
      text_in[n] = ' ';
      ++n;
    }
  }
  (void)replace_selection(string_view(reloco::span<const char>(text_in).first(n)), edit_kind::other);
}

MICROVIEW_INLINE void editor::handle_mouse(event &e) const noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    const std::size_t rows = row_count();
    const std::size_t most = rows > to_size(size().height) ? rows - to_size(size().height) : 0;
    top_.set(e.button == mouse_button::wheel_up
                 ? (top_.get() > 3 ? top_.get() - 3 : 0)
                 : (reloco::saturating_sum(top_.get(), 3U) < most ? top_.get() + 3 : most));
    sync_bars();
    invalidate();
    e.clear();
    return;
  }
  if (e.button == mouse_button::right && e.action == mouse_action::press) {
    e.clear();
    (void)open_context_menu(e.pos);
    return;
  }
  if (e.button != mouse_button::left) {
    return;
  }
  const std::size_t rows = row_count();
  const std::size_t row = reloco::saturating_sum(top_.get(), e.pos.y > 0 ? to_size(e.pos.y) : 0);
  const int x = e.pos.x - gutter_width();
  const std::size_t at = offset_in_row(row < rows ? row : rows - 1, (x > 0 ? x : 0) + left_.get());
  if (e.action == mouse_action::press) {
    move_to(at, has(e.mods, modifiers::shift), true);
    if (e.clicks == 2) {
      const auto buffer = buffer_.borrow();
      anchor_.set(buffer->word_left(buffer->next(pos_.get())));
      while (pos_.get() < buffer->size() && text_buffer::is_word(buffer->text()[pos_.get()])) {
        pos_.set(pos_.get() + 1);
      }
    } else if (e.clicks >= 3) {
      anchor_.set(line_start(pos_.get()));
      const std::size_t end = line_end(pos_.get());
      const std::size_t size = clamp(~std::size_t{0});
      pos_.set(end < size ? end + 1 : size);
    }
    selecting_.set(e.clicks == 1);
    changed();
  } else if (e.action == mouse_action::move && selecting_.get()) {
    move_to(at, true, true);
  } else if (e.action == mouse_action::release) {
    selecting_.set(false);
  }
  e.clear();
}

MICROVIEW_INLINE void editor::edit_command(command_id c) const noexcept {
  const reloco::optional<const view_host &> h = host();
  if (c == commands::select_all) {
    select(0, clamp(~std::size_t{0}));
    return;
  }
  if (c == commands::find) {
    if (searching_.get()) {
      search_from(selection_start() + 1);
    } else {
      start_search();
    }
    return;
  }
  if (c == commands::undo) {
    (void)undo();
    return;
  }
  if (c == commands::redo) {
    (void)redo();
    return;
  }
  if ((c == commands::copy || c == commands::cut) && h && selection_start() != selection_end()) {
    h->copy_to_clipboard(*selected_text());
  }
  if (c == commands::cut) {
    (void)replace_selection({}, edit_kind::other);
  } else if (c == commands::paste && h) {
    const reloco::cell_ref<string_view> clip = h->clipboard();
    (void)replace_selection(*clip, edit_kind::other);
  }
}

MICROVIEW_INLINE void editor::move_to(std::size_t at, bool extend, bool new_column) const noexcept {
  pos_.set(clamp(at));
  if (!extend) {
    anchor_.set(pos_.get());
  }
  if (new_column) {
    want_column_.set(column_in_row(pos_.get()));
  }
  {
    const auto history = history_.borrow_mut();
    history->seal();
  }
  changed();
}

// Scrolls the cursor into view, then redraws and moves the bars.
MICROVIEW_INLINE void editor::changed() const noexcept {
  const std::size_t row = row_of(pos_.get());
  const std::size_t shown = size().height > 0 ? to_size(size().height) : 1;
  if (row < top_.get()) {
    top_.set(row);
  } else if (row >= reloco::saturating_sum(top_.get(), shown)) {
    top_.set(row - shown + 1);
  }
  if (wrapping()) {
    left_.set(0);
  } else {
    const int x = column_of(pos_.get());
    if (x < left_.get()) {
      left_.set(x);
    } else if (x >= left_.get() + text_columns()) {
      left_.set(x - text_columns() + 1);
    }
  }
  sync_bars();
  invalidate();
}

// ---- lines ----------------------------------------------------------------------------------------------------

MICROVIEW_INLINE std::size_t editor::count_lines() const noexcept {
  std::size_t n = 1;
  const auto all = text();
  for (const char ch : *all) {
    if (ch == '\n') {
      ++n;
    }
  }
  return n;
}

MICROVIEW_INLINE std::size_t editor::line_start(std::size_t at) const noexcept {
  const auto buffer = buffer_.borrow();
  while (at > 0 && buffer->text()[at - 1] != '\n') {
    --at;
  }
  return at;
}

MICROVIEW_INLINE std::size_t editor::line_end(std::size_t at) const noexcept {
  const auto buffer = buffer_.borrow();
  const std::size_t nl = buffer->text().find('\n', at);
  return nl == string_view::npos ? buffer->size() : nl;
}

MICROVIEW_INLINE std::size_t editor::line_of(std::size_t at) const noexcept {
  const auto buffer = buffer_.borrow();
  std::size_t n = 0;
  for (std::size_t i = 0; i < at && i < buffer->size(); ++i) {
    if (buffer->text()[i] == '\n') {
      ++n;
    }
  }
  return n;
}

MICROVIEW_INLINE int editor::column_of(std::size_t at) const noexcept {
  const std::size_t start = line_start(at);
  return text_width(text()->substr(start, at - start));
}

// ---- rows -----------------------------------------------------------------------------------------------------

// The end of the row starting at @p start: the end of its line, or with word wrap where the row breaks (which is
// where the next row starts). A row breaks after the last space that fits; a space that does not fit ends the row,
// unseen; a word wider than the view breaks where it reaches the edge, after at least one character.
MICROVIEW_INLINE std::size_t editor::row_end(std::size_t start) const noexcept {
  const std::size_t end = line_end(start);
  if (!wrapping()) {
    return end;
  }
  const int width = text_columns();
  std::size_t at = start;
  std::size_t after_space = npos;
  int x = 0;
  while (at < end) {
    const reloco::utf_decoded d = reloco::decode_utf8(*text(), at);
    const char32_t ch = d.valid ? d.code_point : U'�';
    const std::size_t n = d.length > 0 ? d.length : 1;
    const int w = char_width(ch);
    if (x + w > width) {
      if (ch == U' ') {
        return at + n;
      }
      if (after_space != npos) {
        return after_space;
      }
      return at > start ? at : at + n;
    }
    x += w;
    at += n;
    if (ch == U' ') {
      after_space = at;
    }
  }
  return end;
}

MICROVIEW_INLINE std::size_t editor::next_row(std::size_t start) const noexcept {
  const auto buffer = buffer_.borrow();
  const std::size_t end = row_end(start);
  const std::size_t eol = line_end(start);
  if (end < eol) {
    return end;
  }
  return eol < buffer->size() ? eol + 1 : npos;
}

MICROVIEW_INLINE std::size_t editor::row_start(std::size_t at) const noexcept {
  std::size_t start = line_start(at);
  const std::size_t eol = line_end(start);
  for (;;) {
    const std::size_t end = row_end(start);
    if (end >= eol || at < end) {
      return start; // the line's last row also holds the position at its end
    }
    start = end;
  }
}

MICROVIEW_INLINE std::size_t editor::row_of(std::size_t at) const noexcept {
  const std::size_t target = row_start(clamp(at));
  std::size_t n = 0;
  for (std::size_t start = 0; start < target;) {
    start = next_row(start);
    if (start == npos) {
      break;
    }
    ++n;
  }
  return n;
}

MICROVIEW_INLINE std::size_t editor::start_of_row(std::size_t row) const noexcept {
  std::size_t start = 0;
  for (std::size_t n = 0; n < row; ++n) {
    const std::size_t next = next_row(start);
    if (next == npos) {
      break; // past the last row: the last one
    }
    start = next;
  }
  return start;
}

MICROVIEW_INLINE std::size_t editor::row_count() const noexcept {
  std::size_t n = 1;
  for (std::size_t start = next_row(0); start != npos; start = next_row(start)) {
    ++n;
  }
  return n;
}

MICROVIEW_INLINE int editor::column_in_row(std::size_t at) const noexcept {
  const std::size_t start = row_start(at);
  return text_width(text()->substr(start, at - start));
}

// The byte on @p row at or left of cell @p column. A wrapped row's end is the next row's start, so the cursor stops
// before its last character.
MICROVIEW_INLINE std::size_t editor::offset_in_row(std::size_t row, int column) const noexcept {
  const auto buffer = buffer_.borrow();
  const std::size_t start = start_of_row(row);
  const std::size_t end = row_end(start);
  std::size_t at = start;
  int x = 0;
  while (at < end) {
    const reloco::utf_decoded d = reloco::decode_utf8(buffer->text(), at);
    const int w = char_width(d.valid ? d.code_point : U'�');
    if (x + w > column) {
      break;
    }
    x += w;
    at += d.length > 0 ? d.length : 1;
  }
  if (at == end && end < line_end(start) && at > start) {
    at = buffer->previous(at);
  }
  return at;
}

MICROVIEW_INLINE void editor::describe(description &d) const noexcept {
  d.add("editor");
  d.add("line");
  d.add_position(cursor_line() + 1, line_count());
}

MICROVIEW_INLINE editor::~editor() { set_scroll_bars(reloco::nullopt, reloco::nullopt); }

MICROVIEW_INLINE bool editor::open_context_menu(point local) const noexcept {
  // The menu outlives this call: the command arrives later, from the application's loop.
  return open_popup_menu(*this, local, detail::edit_menu.as_span(), [this](command_id c) noexcept {
    if (c != 0) {
      edit_command(c);
    }
  });
}

MICROVIEW_INLINE MICROVIEW_IMPL(editor)

} // namespace microview
