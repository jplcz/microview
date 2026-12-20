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
    v.owner()->remove(v);
  }
  RELOCO_UNSAFE("a view leaves its group as it goes, and a group its children: owner_ is null or live") {
    v.owner_ = this;
  }
  children_.push_back(v);
  v.damage_in_owner(v.footprint());
  if (v.focusable_ && (raises_focused_ || !current())) { // a new window comes to the front; a control waits its turn
    set_current(v);
  }
}

MICROVIEW_INLINE void group::bring_to_front(view &v) noexcept {
  if (v.owner_.get() != this || last_child().as_ptr() == &v) {
    return;
  }
  children_.push_back(v);
  v.damage_in_owner(v.footprint());
}

MICROVIEW_INLINE bool group::enter_focus(bool forward) noexcept {
  for (reloco::optional<view &> v = forward ? first_child() : last_child(); v;
       v = forward ? v->next_sibling() : v->previous_sibling()) {
    if (v->focusable_ && v->visible_ && v->enter_focus(forward)) {
      focus(*v);
      return true;
    }
  }
  return focusable_;
}

MICROVIEW_INLINE bool group::step_focus(bool forward) noexcept {
  if (current() && current()->visible_ && current()->step_focus(forward)) {
    return true;
  }
  reloco::optional<view &> v =
      current() ? (forward ? current()->next_sibling() : current()->previous_sibling()) : reloco::nullopt;
  for (; v; v = forward ? v->next_sibling() : v->previous_sibling()) {
    if (v->focusable_ && v->visible_ && v->enter_focus(forward)) {
      focus(*v);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void group::focus_next(bool forward) noexcept {
  if (raises_focused_ && !forward && current() && current().as_ptr() == last_child().as_ptr()) {
    send_to_back(*current());
    for (reloco::optional<view &> v = last_child(); v; v = v->previous_sibling()) {
      if (v->focusable_ && v->visible_) {
        set_current(v);
        return;
      }
    }
    return;
  }
  const reloco::optional<view &> start = current() ? current() : (forward ? last_child() : first_child());
  if (!start) {
    return;
  }
  reloco::optional<view &> v = start;
  do {
    if (forward) {
      v = v->next_sibling() ? v->next_sibling() : first_child();
    } else {
      v = v->previous_sibling() ? v->previous_sibling() : last_child();
    }
    if (v->focusable_ && v->visible_) {
      focus(*v);
      return;
    }
  } while (v.as_ptr() != start.as_ptr());
}

MICROVIEW_INLINE void group::send_to_back(view &v) noexcept {
  if (v.owner_.get() != this || first_child().as_ptr() == &v) {
    return;
  }
  children_.push_front(v);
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
  for (reloco::optional<view &> v = first_child(); v; v = v->next_sibling()) {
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
  if (current()) {
    current()->handle_event(e);
  }
  if (e.kind == event_kind::key) { // unclaimed: maybe a hotkey (a focused group already asked its children)
    for (reloco::optional<view &> v = first_child(); v && !e.empty(); v = v->next_sibling()) {
      if (v->visible_ && (v.as_ptr() != current().as_ptr() || !v->as_group())) {
        v->handle_hotkey(e);
      }
    }
  }
}

MICROVIEW_INLINE void group::handle_hotkey(event &e) noexcept {
  for (reloco::optional<view &> v = first_child(); v && !e.empty(); v = v->next_sibling()) {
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

MICROVIEW_INLINE void group::set_current(reloco::optional<view &> v) noexcept {
  const reloco::optional<view &> old = current();
  if (old.as_ptr() == v.as_ptr()) {
    return;
  }
  if (old) {
    old->current_in_owner_ = false;
    old->invalidate();
  }
  if (v) {
    v->current_in_owner_ = true;
    v->invalidate();
  }
}

MICROVIEW_INLINE reloco::optional<view &> view::next_sibling() const noexcept {
  const reloco::optional<group &> o = owner();
  return o ? o->children_.next(*this) : reloco::optional<view &>{};
}

MICROVIEW_INLINE reloco::optional<view &> view::previous_sibling() const noexcept {
  const reloco::optional<group &> o = owner();
  return o ? o->children_.prev(*this) : reloco::optional<view &>{};
}

MICROVIEW_INLINE void group::route_mouse(event &e) noexcept {
  const reloco::optional<view &> held = mouse_target();
  reloco::optional<view &> target = held;
  if (!target) {
    for (reloco::optional<view &> v = last_child(); v; v = v->previous_sibling()) {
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
    if (held) {
      held->mouse_target_in_owner_ = false;
    }
    target->mouse_target_in_owner_ = true;
    focus(*target);
  } else if (e.action == mouse_action::release) {
    target->mouse_target_in_owner_ = false;
  }
  const point origin = target->bounds_.origin();
  e.pos = e.pos - origin;
  target->handle_event(e);
  e.pos = e.pos + origin;
}

MICROVIEW_INLINE view::~view() {
  while (const reloco::optional<view_link &> l = linked_from_.front()) {
    linked_from_.remove(*l);
    l->target_ = nullptr;
  }
  if (owner_) {
    owner()->remove(*this);
  }
}

MICROVIEW_INLINE void view_link::set(view &v) noexcept {
  v.linked_from_.push_back(*this); // off the list of the view linked before
  RELOCO_UNSAFE("~view clears the links on its list, and a link leaves it as it goes: target_ is null or live") {
    target_ = &v;
  }
}

MICROVIEW_INLINE std::uint32_t view::effective_help_context() const noexcept {
  if (help_context_ != 0) {
    return help_context_;
  }
  for (reloco::optional<group &> g = owner(); g; g = g->owner()) {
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
  reloco::optional<view &> v = *this;
  while (v->owner_) {
    const group &g = *v->owner();
    r = r.intersect(rect::at({}, g.size())).moved(g.bounds().origin());
    v = v->owner();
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
  for (reloco::optional<const group &> g = owner(); g; g = g->owner()) {
    at = at + g->bounds_.origin();
  }
  return at;
}

MICROVIEW_INLINE bool view_timer::start(int interval_ms, bool repeat) noexcept {
  stop();
  const reloco::optional<view_host &> h = owner_.host();
  if (!h) {
    return false;
  }
  interval_ms_ = interval_ms > 0 ? interval_ms : 1;
  repeat_ = repeat;
  deadline_ms_ = h->now_ms() + reloco::checked_cast<std::uint64_t>(interval_ms_).unwrap_or(1U);
  return h->add_timer(*this);
}

MICROVIEW_INLINE reloco::optional<view_host &> view::host() noexcept {
  reloco::optional<view &> v = *this;
  while (v->owner_) {
    v = v->owner();
  }
  return v->provide_host();
}

MICROVIEW_INLINE const style &view::body_style(const theme &t) const noexcept {
  return owner_ ? owner()->body_style(t) : t.window_body;
}

MICROVIEW_INLINE bool view::focused() const noexcept {
  reloco::optional<const view &> v = *this;
  while (v->owner_) {
    if (!v->current_in_owner_) {
      return false;
    }
    v = v->owner();
  }
  return true;
}

MICROVIEW_INLINE void view::take_focus() noexcept {
  for (reloco::optional<view &> v = *this; v->owner(); v = v->owner()) {
    v->owner()->focus(*v);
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
