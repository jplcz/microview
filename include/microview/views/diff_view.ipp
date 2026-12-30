// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "diff_view.hpp"

#include <reloco/int_ops.hpp>

#include <cstddef>

namespace microview {

MICROVIEW_INLINE diff_view::diff_view(rect bounds, reloco::allocator_ref alloc) noexcept
    : view(bounds), left_(std::in_place, alloc), right_(std::in_place, alloc), rows_(std::in_place, alloc) {
  set_focusable(true);
}

MICROVIEW_INLINE diff_view::~diff_view() = default;

MICROVIEW_INLINE result<void> diff_view::split(string_view text, reloco::vector<string_view> &lines) const noexcept {
  lines.clear();
  std::size_t from = 0;
  while (from < text.size()) {
    std::size_t to = text.find('\n', from);
    const std::size_t next = to == string_view::npos ? text.size() : to + 1;
    to = to == string_view::npos ? text.size() : to;
    const std::size_t end = to > from && text[to - 1] == '\r' ? to - 1 : to;
    RELOCO_RETURN_IF_ERROR(lines.try_push_back(text.substr(from, end - from)));
    from = next;
  }
  return {};
}

MICROVIEW_INLINE result<void> diff_view::set_texts(string_view left, string_view right) const noexcept {
  current_.set(0);
  top_.set(0);
  scroll_.set(0);
  invalidate();
  {
    const auto left_ref = left_.borrow_mut();
    const auto right_ref = right_.borrow_mut();
    result<void> r = split(left, (*left_ref));
    if (r) {
      r = split(right, (*right_ref));
    }
    if (!r) {
      const auto rows = rows_.borrow_mut();
      rows->clear();
      return r;
    }
  }
  if (const result<void> r = compare(); !r) {
    const auto left_ref = left_.borrow_mut();
    const auto right_ref = right_.borrow_mut();
    const auto rows = rows_.borrow_mut();
    left_ref->clear();
    right_ref->clear();
    rows->clear();
    return r;
  }
  return {};
}

// Myers' O(ND) algorithm: for each number of differences d, the furthest each diagonal k = x - y reaches. Every d's
// furthest points are kept (diagonals -d-1 to d+1) to walk the path back from the end.
MICROVIEW_INLINE result<void> diff_view::compare() const noexcept {
  const auto right_ref = right_.borrow();
  const auto left_ref = left_.borrow();
  const auto rows = rows_.borrow_mut();
  using index = std::ptrdiff_t;
  rows->clear();
  const reloco::allocator_ref alloc = rows->get_allocator();
  const result<index> left_count = reloco::checked_cast<index>(left_ref->size());
  const result<index> right_count = reloco::checked_cast<index>(right_ref->size());
  if (!left_count || !right_count) {
    return reloco::unexpected(error::out_of_range);
  }
  const index n = *left_count;
  const index m = *right_count;
  const index most = n + m;
  const auto at = [most](index k) noexcept { return to_size(k + most + 1); };
  reloco::vector<index> reach(alloc);
  RELOCO_RETURN_IF_ERROR(reach.try_resize(to_size(2 * most + 3), 0));
  reloco::vector<index> trace(alloc);
  index found = -1;
  for (index d = 0; d <= most && found < 0; ++d) {
    for (index k = -d - 1; k <= d + 1; ++k) {
      RELOCO_RETURN_IF_ERROR(trace.try_push_back(reach[at(k)]));
    }
    for (index k = -d; k <= d; k += 2) {
      index x = k == -d || (k != d && reach[at(k - 1)] < reach[at(k + 1)]) ? reach[at(k + 1)] : reach[at(k - 1)] + 1;
      index y = x - k;
      while (x < n && y < m && (*left_ref)[to_size(x)] == (*right_ref)[to_size(y)]) {
        ++x;
        ++y;
      }
      reach[at(k)] = x;
      if (x >= n && y >= m) {
        found = d;
        break;
      }
    }
  }
  // Back from the end: each d's step, then the diagonal run before it. The rows come out last first.
  reloco::vector<diff_row> path(alloc);
  index x = n;
  index y = m;
  for (index d = found; d >= 0; --d) {
    const std::size_t base = to_size(d * d + 2 * d);
    const auto seen = [&trace, base, d](index k) noexcept { return trace[base + to_size(k + d + 1)]; };
    const index k = x - y;
    const index prev_k = k == -d || (k != d && seen(k - 1) < seen(k + 1)) ? k + 1 : k - 1;
    const index prev_x = seen(prev_k);
    const index prev_y = prev_x - prev_k;
    while (x > prev_x && y > prev_y) {
      RELOCO_RETURN_IF_ERROR(path.try_push_back({to_size(x - 1), to_size(y - 1), diff_kind::same}));
      --x;
      --y;
    }
    if (d > 0) {
      RELOCO_RETURN_IF_ERROR(path.try_push_back(x == prev_x ? diff_row{none, to_size(y - 1), diff_kind::added}
                                                            : diff_row{to_size(x - 1), none, diff_kind::removed}));
    }
    x = prev_x;
    y = prev_y;
  }
  // In order, with each run of removed and added lines paired up as changed ones.
  RELOCO_RETURN_IF_ERROR(rows->try_reserve(path.size()));
  std::size_t i = path.size();
  while (i > 0) {
    if (path[i - 1].kind == diff_kind::same) {
      RELOCO_RETURN_IF_ERROR(rows->try_push_back(path[--i]));
      continue;
    }
    std::size_t end = i; // the run is path[end, i), last first
    while (end > 0 && path[end - 1].kind != diff_kind::same) {
      --end;
    }
    // Removed lines in order, then added ones; pair them.
    std::size_t removed = 0;
    std::size_t added = 0;
    for (std::size_t j = end; j < i; ++j) {
      (path[j].kind == diff_kind::removed ? removed : added) += 1;
    }
    const std::size_t paired = removed < added ? removed : added;
    std::size_t r = 0; // the next removed and added rows to take, counted from the run's start
    std::size_t a = 0;
    const auto nth = [&path, end, i](diff_kind kind, std::size_t which) noexcept {
      std::size_t seen_count = 0;
      for (std::size_t j = i; j > end; --j) {
        if (path[j - 1].kind == kind && seen_count++ == which) {
          return path[j - 1];
        }
      }
      return diff_row{};
    };
    for (; r < paired; ++r, ++a) {
      RELOCO_RETURN_IF_ERROR(
          rows->try_push_back({nth(diff_kind::removed, r).left, nth(diff_kind::added, a).right, diff_kind::changed}));
    }
    for (; r < removed; ++r) {
      RELOCO_RETURN_IF_ERROR(rows->try_push_back(nth(diff_kind::removed, r)));
    }
    for (; a < added; ++a) {
      RELOCO_RETURN_IF_ERROR(rows->try_push_back(nth(diff_kind::added, a)));
    }
    i = end;
  }
  return {};
}

MICROVIEW_INLINE std::size_t diff_view::change_count() const noexcept {
  const auto rows = rows_.borrow();
  std::size_t n = 0;
  for (std::size_t i = 0; i < rows->size(); ++i) {
    n += starts_change(i) ? std::size_t{1} : std::size_t{0};
  }
  return n;
}

MICROVIEW_INLINE void diff_view::set_current_row(std::size_t row) const noexcept {
  const auto rows = rows_.borrow();
  current_.set(rows->empty() ? 0 : (row < rows->size() ? row : rows->size() - 1));
  const std::size_t height = to_size(size().height > 0 ? size().height : 1);
  if (current_.get() < top_.get()) {
    top_.set(current_.get());
  } else if (current_.get() >= reloco::saturating_sum(top_.get(), height)) {
    top_.set(current_.get() - height + 1);
  }
  invalidate();
}

MICROVIEW_INLINE bool diff_view::next_change() const noexcept {
  const auto rows = rows_.borrow();
  for (std::size_t i = current_.get() + 1; i < rows->size(); ++i) {
    if (starts_change(i)) {
      set_current_row(i);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE bool diff_view::previous_change() const noexcept {
  for (std::size_t i = current_.get(); i > 0; --i) {
    if (starts_change(i - 1)) {
      set_current_row(i - 1);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE bool diff_view::handle_key(const event &e) const noexcept {
  const auto rows = rows_.borrow();
  const std::size_t page = to_size(size().height > 1 ? size().height - 1 : 1);
  if (e.is_key(key::up)) {
    set_current_row(current_.get() > 0 ? current_.get() - 1 : 0);
  } else if (e.is_key(key::down)) {
    set_current_row(current_.get() + 1);
  } else if (e.is_key(key::page_up)) {
    set_current_row(current_.get() > page ? current_.get() - page : 0);
  } else if (e.is_key(key::page_down)) {
    set_current_row(current_.get() + page);
  } else if (e.is_key(key::home) || e.is_key(key::home, modifiers::ctrl)) {
    set_current_row(0);
  } else if (e.is_key(key::end) || e.is_key(key::end, modifiers::ctrl)) {
    set_current_row(rows->size());
  } else if (e.is_key(key::left)) {
    scroll_.set(scroll_.get() > 4 ? scroll_.get() - 4 : 0);
    invalidate();
  } else if (e.is_key(key::right)) {
    scroll_.set(scroll_.get() + (4));
    invalidate();
  } else if (e.is_char(U'n') || e.is_key(key::f7)) {
    (void)next_change();
  } else if (e.is_char(U'p') || e.is_key(key::f7, modifiers::shift)) {
    (void)previous_change();
  } else {
    return false;
  }
  return true;
}

MICROVIEW_INLINE void diff_view::handle_event(event &e) const noexcept {
  const auto rows = rows_.borrow();
  if (e.kind == event_kind::mouse) {
    if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
      const std::size_t height = to_size(size().height);
      const std::size_t most = rows->size() > height ? rows->size() - height : 0;
      top_.set(e.button == mouse_button::wheel_up
                   ? (top_.get() > 3 ? top_.get() - 3 : 0)
                   : (reloco::saturating_sum(top_.get(), 3U) < most ? top_.get() + 3 : most));
      invalidate();
      e.clear();
    } else if (e.button == mouse_button::left && e.action == mouse_action::press && e.pos.y >= 0) {
      set_current_row(top_.get() + to_size(e.pos.y));
      e.clear();
    }
    return;
  }
  if (e.kind == event_kind::key && handle_key(e)) {
    e.clear();
  }
}

MICROVIEW_INLINE void diff_view::draw_side(canvas &c, int y, std::size_t line, bool left, const style &st,
                                           int number_width) const noexcept {
  const style number = theme::overlay(st, c.colors().muted);
  c.fill({0, y, c.size().width, 1}, U' ', st);
  if (line == none) {
    return;
  }
  (void)c.print({0, y}, number, "{:>{}}", line + 1, number_width);
  canvas text = c.sub({number_width + 1, y, c.size().width - number_width - 1, 1});
  const string_view s = left ? left_line(line) : right_line(line);
  // Sideways scroll by whole bytes, at a character boundary.
  std::size_t from = to_size(scroll_.get());
  while (from < s.size() && (static_cast<unsigned char>(s[from]) & 0xc0U) == 0x80U) {
    ++from;
  }
  (void)text.text({0, 0}, from < s.size() ? s.substr(from) : string_view{}, st);
}

MICROVIEW_INLINE void diff_view::draw(canvas &c) const noexcept {
  const auto right_ref = right_.borrow();
  const auto left_ref = left_.borrow();
  const auto rows = rows_.borrow();
  const theme &t = c.colors();
  const int half = (size().width - 1) / 2;
  const std::size_t lines = left_ref->size() > right_ref->size() ? left_ref->size() : right_ref->size();
  int number_width = 3;
  for (std::size_t n = 1000; n <= lines; n *= 10) {
    ++number_width;
  }
  canvas left_side = c.sub({0, 0, half, size().height});
  canvas right_side = c.sub({half + 1, 0, size().width - half - 1, size().height});
  c.fill(c.bounds(), U' ', t.list);
  for (int y = 0; y < size().height; ++y) {
    (void)c.put({half, y}, U'│', t.list);
    const std::size_t i = reloco::saturating_sum(top_.get(), to_size(y));
    if (i >= rows->size()) {
      continue;
    }
    const diff_row &r = (*rows)[i];
    const style &body = i == current_.get() ? (focused() ? t.list_focused : t.list_selected) : t.list;
    const style &mark = r.kind == diff_kind::changed ? t.warning : (r.kind == diff_kind::same ? t.muted : t.error);
    const style left_style = r.kind == diff_kind::same ? body : theme::overlay(body, mark);
    const style right_style =
        r.kind == diff_kind::same ? body : theme::overlay(body, r.kind == diff_kind::changed ? t.warning : t.success);
    draw_side(left_side, y, r.left, true, left_style, number_width);
    draw_side(right_side, y, r.right, false, right_style, number_width);
  }
}

MICROVIEW_INLINE void diff_view::describe(description &d) const noexcept {
  const auto rows = rows_.borrow();
  d.add("diff");
  if (rows->empty()) {
    return;
  }
  const diff_row &r = (*rows)[current_.get()];
  d.add("row");
  d.add_position(current_.get() + 1, rows->size());
  if (r.kind != diff_kind::same) {
    d.add(r.kind == diff_kind::removed ? "removed" : (r.kind == diff_kind::added ? "added" : "changed"));
  }
  if (r.left != none) {
    d.add(left_line(r.left));
  }
  if (r.right != none && r.kind != diff_kind::same) {
    d.add(right_line(r.right));
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(diff_view)

} // namespace microview
