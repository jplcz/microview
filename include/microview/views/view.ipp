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

MICROVIEW_INLINE bool view::enter_focus(bool forward) const noexcept {
  (void)forward;
  return true;
}

MICROVIEW_INLINE void group::insert(const view &v) const noexcept {
  if (const reloco::optional<const group &> o = v.owner()) {
    o->remove(v);
  }
  v.owner_.set(this); // a view leaves its group as it goes, and a group its children (owner())
  children_.push_back(v);
  v.damage_in_owner(v.footprint());
  if (v.focusable_.get() && (raises_focused_.get() || !current())) { // a new window comes to the front; a control waits its turn
    set_current(v);
  }
}

MICROVIEW_INLINE void group::bring_to_front(const view &v) const noexcept {
  if (v.owner_.get() != this || last_child().as_ptr() == &v) {
    return;
  }
  children_.push_back(v);
  v.damage_in_owner(v.footprint());
}

MICROVIEW_INLINE bool group::enter_focus(bool forward) const noexcept {
  for (reloco::optional<const view &> v = forward ? first_child() : last_child(); v;
       v = forward ? v->next_sibling() : v->previous_sibling()) {
    if (v->focusable_.get() && v->visible_.get() && v->enter_focus(forward)) {
      focus(*v);
      return true;
    }
  }
  return focusable_.get();
}

MICROVIEW_INLINE bool group::step_focus(bool forward) const noexcept {
  if (current() && current()->visible_.get() && current()->step_focus(forward)) {
    return true;
  }
  reloco::optional<const view &> v =
      current() ? (forward ? current()->next_sibling() : current()->previous_sibling()) : reloco::nullopt;
  for (; v; v = forward ? v->next_sibling() : v->previous_sibling()) {
    if (v->focusable_.get() && v->visible_.get() && v->enter_focus(forward)) {
      focus(*v);
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void group::focus_next(bool forward) const noexcept {
  if (raises_focused_.get() && !forward && current() && current().as_ptr() == last_child().as_ptr()) {
    send_to_back(*current());
    for (reloco::optional<const view &> v = last_child(); v; v = v->previous_sibling()) {
      if (v->focusable_.get() && v->visible_.get()) {
        set_current(v);
        return;
      }
    }
    return;
  }
  const reloco::optional<const view &> start = current() ? current() : (forward ? last_child() : first_child());
  if (!start) {
    return;
  }
  reloco::optional<const view &> v = start;
  do {
    if (forward) {
      v = v->next_sibling() ? v->next_sibling() : first_child();
    } else {
      v = v->previous_sibling() ? v->previous_sibling() : last_child();
    }
    if (v->focusable_.get() && v->visible_.get()) {
      focus(*v);
      return;
    }
  } while (v.as_ptr() != start.as_ptr());
}

MICROVIEW_INLINE void group::send_to_back(const view &v) const noexcept {
  if (v.owner_.get() != this || first_child().as_ptr() == &v) {
    return;
  }
  children_.push_front(v);
  v.damage_in_owner(v.footprint());
}

MICROVIEW_INLINE reloco::optional<const view &> group::focused_leaf(point &origin) const noexcept {
  origin = {};
  reloco::optional<const view &> v = current();
  while (v) {
    origin = origin + v->bounds().origin();
    const reloco::optional<const group &> g = v->as_group();
    if (!g || !g->current()) {
      return v;
    }
    v = g->current();
  }
  return v;
}

MICROVIEW_INLINE void group::draw(canvas &c) const noexcept {
  const rect area = c.visible_area();
  if (area.empty()) {
    return;
  }
  draw_background(c);
  for_each([&c, area](const view &v) noexcept {
    if (!v.visible() || v.footprint().intersect(area).empty()) {
      return;
    }
    const rect b = v.bounds();
    const reloco::optional<const theme &> own = v.own_theme();
    canvas child = own ? c.sub(b).with_colors(*own) : c.sub(b);
    v.draw(child);
    if (v.has_shadow()) {
      const style &st = c.colors().shadow;
      c.shade({b.right(), b.y + 1, 2, b.height}, st);
      c.shade({b.x + 2, b.bottom(), b.width, 1}, st);
    }
  });
}

MICROVIEW_INLINE result<void> group::validate() const noexcept {
  for (reloco::optional<const view &> v = first_child(); v; v = v->next_sibling()) {
    if (!v->visible_.get()) {
      continue;
    }
    if (const result<void> r = v->validate(); !r) {
      focus(*v);
      return r;
    }
  }
  return {};
}

MICROVIEW_INLINE void group::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    route_mouse(e);
    return;
  }
  if (current()) {
    current()->handle_event(e);
  }
  if (e.kind == event_kind::key) { // unclaimed: maybe a hotkey (a focused group already asked its children)
    for (reloco::optional<const view &> v = first_child(); v && !e.empty(); v = v->next_sibling()) {
      if (v->visible_.get() && (v.as_ptr() != current().as_ptr() || !v->as_group())) {
        v->handle_hotkey(e);
      }
    }
  }
}

MICROVIEW_INLINE void group::handle_hotkey(event &e) const noexcept {
  for (reloco::optional<const view &> v = first_child(); v && !e.empty(); v = v->next_sibling()) {
    if (v->visible_.get()) {
      v->handle_hotkey(e);
    }
  }
}

MICROVIEW_INLINE void group::resized(extent old_size) const noexcept {
  const extent now = size();
  const int dx = now.width - old_size.width;
  const int dy = now.height - old_size.height;
  for_each([dx, dy](const view &v) noexcept {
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

MICROVIEW_INLINE void group::set_current(reloco::optional<const view &> v) const noexcept {
  const reloco::optional<const view &> old = current();
  if (old.as_ptr() == v.as_ptr()) {
    return;
  }
  if (old) {
    old->current_in_owner_.set(false);
    old->invalidate();
  }
  if (v) {
    v->current_in_owner_.set(true);
    v->invalidate();
  }
}

MICROVIEW_INLINE reloco::optional<const view &> view::next_sibling() const noexcept {
  const reloco::optional<const group &> o = owner();
  return o ? o->children_.next(*this) : reloco::optional<const view &>{};
}

MICROVIEW_INLINE reloco::optional<const view &> view::previous_sibling() const noexcept {
  const reloco::optional<const group &> o = owner();
  return o ? o->children_.prev(*this) : reloco::optional<const view &>{};
}

MICROVIEW_INLINE void group::route_mouse(event &e) const noexcept {
  const reloco::optional<const view &> held = mouse_target();
  reloco::optional<const view &> target = held;
  if (!target) {
    for (reloco::optional<const view &> v = last_child(); v; v = v->previous_sibling()) {
      if (v->visible_.get() && v->bounds().contains(e.pos)) {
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
      held->mouse_target_in_owner_.set(false);
    }
    target->mouse_target_in_owner_.set(true);
    focus(*target);
  } else if (e.action == mouse_action::release) {
    target->mouse_target_in_owner_.set(false);
  }
  const point origin = target->bounds().origin();
  e.pos = e.pos - origin;
  target->handle_event(e);
  e.pos = e.pos + origin;
}

MICROVIEW_INLINE view::~view() {
  while (const reloco::optional<view_link &> l = linked_from_.front()) {
    linked_from_.remove(*l);
    l->target_ = nullptr;
  }
  if (const reloco::optional<const group &> o = owner()) {
    o->remove(*this);
  }
}

MICROVIEW_INLINE void view_link::set(const view &v) noexcept {
  v.linked_from_.push_back(*this); // off the list of the view linked before
  RELOCO_UNSAFE("~view clears the links on its list, and a link leaves it as it goes: target_ is null or live") {
    target_ = &v;
  }
}

MICROVIEW_INLINE std::uint32_t view::effective_help_context() const noexcept {
  if (help_context_.get() != 0) {
    return help_context_.get();
  }
  for (reloco::optional<const group &> g = owner(); g; g = g->owner()) {
    if (g->help_context_.get() != 0) {
      return g->help_context_.get();
    }
  }
  return 0;
}

MICROVIEW_INLINE group::~group() {
  while (const reloco::optional<const view &> v = first_child()) {
    remove(*v);
  }
}

MICROVIEW_INLINE void group::leaving_host(const view_host &h) const noexcept {
  children_.for_each([&h](const view &v) noexcept { v.leaving_host(h); });
}

MICROVIEW_INLINE void view::damage_in_owner(rect r) const noexcept {
  reloco::optional<const view &> v = *this;
  while (v->owner()) {
    const group &g = *v->owner();
    r = r.intersect(rect::at({}, g.size())).moved(g.bounds().origin());
    v = v->owner();
  }
  if (!r.empty()) {
    v->damaged(r);
  }
}

MICROVIEW_INLINE void view::value_changed() const noexcept {
  if (const reloco::optional<const view_host &> h = host()) {
    h->view_value_changed(*this);
  }
}

MICROVIEW_INLINE point view::screen_origin() const noexcept {
  point at = bounds().origin();
  for (reloco::optional<const group &> g = owner(); g; g = g->owner()) {
    at = at + g->bounds().origin();
  }
  return at;
}

MICROVIEW_INLINE bool view_timer::start(int interval_ms, bool repeat) const noexcept {
  stop();
  const reloco::optional<const view_host &> h = owner_.host();
  if (!h) {
    return false;
  }
  interval_ms_.set(interval_ms > 0 ? interval_ms : 1);
  repeat_.set(repeat);
  deadline_ms_.set(h->now_ms() + reloco::checked_cast<std::uint64_t>(interval_ms_.get()).unwrap_or(1U));
  return h->add_timer(*this);
}

MICROVIEW_INLINE reloco::optional<const view_host &> view::host() const noexcept {
  reloco::optional<const view &> v = *this;
  while (v->owner()) {
    v = v->owner();
  }
  return v->provide_host();
}

MICROVIEW_INLINE const style &view::body_style(const theme &t) const noexcept {
  const reloco::optional<const group &> o = owner();
  return o ? o->body_style(t) : t.window_body;
}

MICROVIEW_INLINE bool view::focused() const noexcept {
  reloco::optional<const view &> v = *this;
  while (v->owner()) {
    if (!v->current_in_owner_.get()) {
      return false;
    }
    v = v->owner();
  }
  return true;
}

MICROVIEW_INLINE void view::take_focus() const noexcept {
  for (reloco::optional<const view &> v = *this; v->owner(); v = v->owner()) {
    v->owner()->focus(*v);
  }
}

MICROVIEW_INLINE reloco::optional<const view &> group::view_at(point p, point &origin) const noexcept {
  if (!rect::at({}, size()).contains(p)) {
    return reloco::nullopt;
  }
  reloco::optional<const view &> found{}; // the innermost child hit; none: this group itself
  reloco::optional<const group &> g = *this;
  origin = {};
  while (g) {
    reloco::optional<const view &> hit{};
    for (reloco::optional<const view &> v = g->last_child(); v; v = v->previous_sibling()) {
      if (v->visible_.get() && v->bounds().contains(p)) {
        hit = v;
        break;
      }
    }
    if (!hit) {
      break;
    }
    p = p - hit->bounds().origin();
    origin = origin + hit->bounds().origin();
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
