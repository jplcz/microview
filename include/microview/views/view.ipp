// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "view.hpp"

namespace microview {

MICROVIEW_INLINE void description::add(string_view part) noexcept {
  if (part.empty()) {
    return;
  }
  if (length_ > 0) {
    append(", ");
  }
  for (const char c : part) {
    if (c != '~') {
      append(string_view(&c, 1));
    }
  }
}

MICROVIEW_INLINE void description::add_number(std::int64_t v) noexcept {
  if (length_ > 0) {
    append(", ");
  }
  if (v < 0) {
    append("-");
  }
  // the magnitude, in modular arithmetic: exact for every int64_t value.
  append_number(v < 0 ? std::uint64_t{0} - static_cast<std::uint64_t>(v) : static_cast<std::uint64_t>(v));
}

MICROVIEW_INLINE void description::append_number(std::uint64_t v) noexcept {
  reloco::array<char, 20> digits{};
  std::size_t n = 0;
  do {
    digits[n++] = static_cast<char>('0' + v % 10);
    v /= 10;
  } while (v > 0 && n < digits.size());
  while (n > 0) {
    append(string_view(&digits[--n], 1));
  }
}

MICROVIEW_INLINE reloco::span<const key_binding> view_host::edit_key_bindings() const noexcept {
  return default_edit_key_bindings;
}

MICROVIEW_INLINE bool view::enter_focus(bool forward) noexcept {
  (void)forward;
  return true;
}

MICROVIEW_INLINE void group::insert(view &v) noexcept {
  if (v.owner_) {
    v.owner_->remove(v);
  }
  v.owner_ = this;
  v.below_ = top_;
  v.above_ = nullptr;
  if (top_) {
    top_->above_ = &v;
  } else {
    bottom_ = &v;
  }
  top_ = &v;
  v.damage_in_owner(v.footprint());
  if (v.focusable_ && (raises_focused_ || !current_)) { // a new window comes to the front; a control waits its turn
    set_current(&v);
  }
}

MICROVIEW_INLINE void group::bring_to_front(view &v) noexcept {
  if (v.owner_.get() != this || top_.get() == &v) {
    return;
  }
  unlink(v);
  v.owner_ = this;
  v.below_ = top_;
  top_->above_ = &v;
  top_ = &v;
  v.damage_in_owner(v.footprint());
}

MICROVIEW_INLINE bool group::enter_focus(bool forward) noexcept {
  for (reloco::value_ptr<view> v = forward ? bottom_ : top_; v; v = forward ? v->above_ : v->below_) {
    if (v->focusable_ && v->visible_ && v->enter_focus(forward)) {
      focus(*v);
      return true;
    }
  }
  return focusable_;
}

MICROVIEW_INLINE bool group::step_focus(bool forward) noexcept {
  if (current_ && current_->visible_ && current_->step_focus(forward)) {
    return true;
  }
  reloco::value_ptr<view> v = current_ ? (forward ? current_->above_ : current_->below_) : nullptr;
  for (; v; v = forward ? v->above_ : v->below_) {
    if (v->focusable_ && v->visible_ && v->enter_focus(forward)) {
      focus(*v);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void group::focus_next(bool forward) noexcept {
  if (raises_focused_ && !forward && current_ && current_.get() == top_.get()) {
    send_to_back(*current_);
    for (reloco::value_ptr<view> v = top_; v; v = v->below_) {
      if (v->focusable_ && v->visible_) {
        set_current(v);
        return;
      }
    }
    return;
  }
  const reloco::value_ptr<view> start = current_ ? current_ : (forward ? top_ : bottom_);
  if (!start) {
    return;
  }
  reloco::value_ptr<view> v = start;
  do {
    if (forward) {
      v = v->above_ ? v->above_ : bottom_;
    } else {
      v = v->below_ ? v->below_ : top_;
    }
    if (v->focusable_ && v->visible_) {
      focus(*v);
      return;
    }
  } while (v.get() != start.get());
}

MICROVIEW_INLINE void group::send_to_back(view &v) noexcept {
  if (v.owner_.get() != this || bottom_.get() == &v) {
    return;
  }
  unlink(v);
  v.owner_ = this;
  v.above_ = bottom_;
  bottom_->below_ = &v;
  bottom_ = &v;
  v.damage_in_owner(v.footprint());
}

MICROVIEW_INLINE reloco::optional<view &> group::focused_leaf(point &origin) const noexcept {
  origin = {};
  reloco::optional<view &> v = current();
  while (v) {
    origin = origin + v->bounds_.origin();
    const reloco::optional<group &> g = v->as_group();
    if (!g || !g->current()) {
      return v;
    }
    v = g->current();
  }
  return v;
}

MICROVIEW_INLINE void group::draw(canvas &c) noexcept {
  const rect area = c.visible_area();
  if (area.empty()) {
    return;
  }
  draw_background(c);
  for_each([&c, area](view &v) noexcept {
    if (!v.visible() || v.footprint().intersect(area).empty()) {
      return;
    }
    const rect b = v.bounds();
    canvas child = v.theme_ ? c.sub(b).with_colors(*v.theme_) : c.sub(b);
    v.draw(child);
    if (v.has_shadow()) {
      const style &st = c.colors().shadow;
      c.shade({b.right(), b.y + 1, 2, b.height}, st);
      c.shade({b.x + 2, b.bottom(), b.width, 1}, st);
    }
  });
}

MICROVIEW_INLINE result<void> group::validate() noexcept {
  for (reloco::value_ptr<view> v = bottom_; v; v = v->above_) {
    if (!v->visible_) {
      continue;
    }
    if (const result<void> r = v->validate(); !r) {
      focus(*v);
      return r;
    }
  }
  return {};
}

MICROVIEW_INLINE void group::handle_event(event &e) noexcept {
  if (e.kind == event_kind::mouse) {
    route_mouse(e);
    return;
  }
  if (current_) {
    current_->handle_event(e);
  }
  if (e.kind == event_kind::key) { // unclaimed: maybe a hotkey (a focused group already asked its children)
    for (reloco::value_ptr<view> v = bottom_; v && !e.empty(); v = v->above_) {
      if (v->visible_ && (v.get() != current_.get() || !v->as_group())) {
        v->handle_hotkey(e);
      }
    }
  }
}

MICROVIEW_INLINE void group::handle_hotkey(event &e) noexcept {
  for (reloco::value_ptr<view> v = bottom_; v && !e.empty(); v = v->above_) {
    if (v->visible_) {
      v->handle_hotkey(e);
    }
  }
}

MICROVIEW_INLINE void group::resized(extent old_size) noexcept {
  const extent now = size();
  const int dx = now.width - old_size.width;
  const int dy = now.height - old_size.height;
  for_each([dx, dy](view &v) noexcept {
    const anchor a = v.anchors();
    rect b = v.bounds();
    const auto follow = [](int &pos, int &len, int delta, bool start, bool end) noexcept {
      if (start && end) {
        len = len + delta > 0 ? len + delta : 0;
      } else if (end) {
        pos += delta;
      } else if (!start) {
        pos += delta / 2;
      }
    };
    follow(b.x, b.width, dx, has(a, anchor::left), has(a, anchor::right));
    follow(b.y, b.height, dy, has(a, anchor::top), has(a, anchor::bottom));
    v.set_bounds(b);
  });
}

MICROVIEW_INLINE void group::set_current(reloco::value_ptr<view> v) noexcept {
  if (current_.get() == v.get()) {
    return;
  }
  if (current_) {
    current_->invalidate();
  }
  current_ = v;
  if (current_) {
    current_->invalidate();
  }
}

MICROVIEW_INLINE void group::unlink(view &v) noexcept {
  if (v.below_) {
    v.below_->above_ = v.above_;
  } else {
    bottom_ = v.above_;
  }
  if (v.above_) {
    v.above_->below_ = v.below_;
  } else {
    top_ = v.below_;
  }
  v.above_ = nullptr;
  v.below_ = nullptr;
}

MICROVIEW_INLINE void group::route_mouse(event &e) noexcept {
  reloco::value_ptr<view> target = mouse_target_;
  if (!target) {
    for (reloco::value_ptr<view> v = top_; v; v = v->below_) {
      if (v->visible_ && v->bounds_.contains(e.pos)) {
        target = v;
        break;
      }
    }
  }
  if (!target) {
    return;
  }
  if (e.action == mouse_action::press && e.button != mouse_button::wheel_up && e.button != mouse_button::wheel_down) {
    mouse_target_ = target;
    focus(*target);
  } else if (e.action == mouse_action::release) {
    mouse_target_ = nullptr;
  }
  const point origin = target->bounds_.origin();
  e.pos = e.pos - origin;
  target->handle_event(e);
  e.pos = e.pos + origin;
}

MICROVIEW_INLINE view::~view() {
  if (owner_) {
    owner_->remove(*this);
  }
}

MICROVIEW_INLINE std::uint32_t view::effective_help_context() const noexcept {
  if (help_context_ != 0) {
    return help_context_;
  }
  for (reloco::value_ptr<group> g = owner_; g; g = g->owner_) {
    if (g->help_context_ != 0) {
      return g->help_context_;
    }
  }
  return 0;
}

MICROVIEW_INLINE group::~group() {
  for_each([this](view &v) noexcept { remove(v); });
}

MICROVIEW_INLINE void group::leaving_host(view_host &h) noexcept {
  for_each([&h](view &v) noexcept { v.leaving_host(h); });
}

MICROVIEW_INLINE void view::damage_in_owner(rect r) noexcept {
  reloco::value_ptr<view> v = this;
  while (v->owner_) {
    const group &g = *v->owner_;
    r = r.intersect(rect::at({}, g.size())).moved(g.bounds().origin());
    v = v->owner_;
  }
  if (!r.empty()) {
    v->damaged(r);
  }
}

MICROVIEW_INLINE void view::value_changed() noexcept {
  if (const reloco::optional<view_host &> h = host()) {
    h->view_value_changed(*this);
  }
}

MICROVIEW_INLINE point view::screen_origin() const noexcept {
  point at = bounds_.origin();
  for (reloco::value_ptr<const group> g = owner_; g; g = g->owner_) {
    at = at + g->bounds_.origin();
  }
  return at;
}

MICROVIEW_INLINE bool view_timer::start(int interval_ms, bool repeat) noexcept {
  stop();
  const reloco::optional<view_host &> h = owner_->host();
  if (!h) {
    return false;
  }
  interval_ms_ = interval_ms > 0 ? interval_ms : 1;
  repeat_ = repeat;
  deadline_ms_ = h->now_ms() + reloco::checked_cast<std::uint64_t>(interval_ms_).unwrap_or(1U);
  return h->add_timer(*this);
}

MICROVIEW_INLINE reloco::optional<view_host &> view::host() noexcept {
  reloco::value_ptr<view> v = this;
  while (v->owner_) {
    v = v->owner_;
  }
  return v->provide_host();
}

MICROVIEW_INLINE const style &view::body_style(const theme &t) const noexcept {
  return owner_ ? owner_->body_style(t) : t.window_body;
}

MICROVIEW_INLINE bool view::focused() const noexcept {
  reloco::value_ptr<const view> v = this;
  while (v->owner_) {
    if (v->owner_->current_.get() != v.get()) {
      return false;
    }
    v = v->owner_;
  }
  return true;
}

MICROVIEW_INLINE void view::take_focus() noexcept {
  for (reloco::value_ptr<view> v = this; v->owner_; v = v->owner_) {
    v->owner_->focus(*v);
  }
}

MICROVIEW_INLINE reloco::optional<view &> group::view_at(point p, point &origin) noexcept {
  if (!rect::at({}, size()).contains(p)) {
    return reloco::nullopt;
  }
  reloco::optional<view &> found{}; // the innermost child hit; none: this group itself
  reloco::optional<group &> g = *this;
  origin = {};
  while (g) {
    reloco::optional<view &> hit{};
    for (reloco::optional<view &> v = g->last_child(); v; v = v->previous_sibling()) {
      if (v->visible_ && v->bounds_.contains(p)) {
        hit = v;
        break;
      }
    }
    if (!hit) {
      break;
    }
    p = p - hit->bounds_.origin();
    origin = origin + hit->bounds_.origin();
    found = hit;
    g = hit->as_group();
  }
  if (found) {
    return found;
  }
  return *this;
}

MICROVIEW_INLINE MICROVIEW_IMPL(group)

} // namespace microview
