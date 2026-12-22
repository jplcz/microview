// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "help.hpp"

namespace microview {

MICROVIEW_INLINE void help_viewer::show(std::uint32_t id) const noexcept {
  const reloco::optional<const help_topic &> t = find(id);
  const std::uint32_t real = t ? t->id : 0;
  if (shown_.get() && real != current_.get()) {
    if (depth_.get() == history_.size()) { // full: the oldest goes
      for (std::size_t i = 1; i < history_.size(); ++i) {
        history_[i - 1].set(history_[i].get());
      }
      depth_.set(depth_.get() - 1);
    }
    history_[depth_.get()].set(current_.get());
    depth_.set(depth_.get() + 1);
  }
  open(real);
}

MICROVIEW_INLINE void help_viewer::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = body_style(t);
  c.fill(c.bounds(), U' ', body);
  const bool has_focus = focused();
  const int top = top_.get();
  const std::size_t link = link_.get();
  lay_out([&c, &t, &body, top, link, has_focus](const detail::help::run &r) noexcept {
    if (r.y < top) {
      return;
    }
    const style &st = !r.link ? body : (r.link_index == link && has_focus ? t.list_focused : t.hot(body));
    (void)c.text({r.x + 1, r.y - top}, r.text, st);
  });
}

MICROVIEW_INLINE void help_viewer::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    handle_mouse(e);
    return;
  }
  if (e.kind != event_kind::key) {
    return;
  }
  const int page = size().height > 1 ? size().height - 1 : 1;
  const std::size_t links = link_count();
  if (e.is_key(key::tab) && links > 0) {
    select_link((link_.get() + 1) % links);
  } else if ((e.is_key(key::back_tab) || e.is_key(key::tab, modifiers::shift)) && links > 0) {
    select_link((link_.get() + links - 1) % links);
  } else if (e.is_key(key::enter) && links > 0) {
    follow(link_.get());
  } else if (e.is_key(key::backspace) || e.is_key(key::left, modifiers::alt)) {
    (void)back();
  } else if (e.is_key(key::up)) {
    scroll_to(top_.get() - 1);
  } else if (e.is_key(key::down)) {
    scroll_to(top_.get() + 1);
  } else if (e.is_key(key::page_up)) {
    scroll_to(top_.get() - page);
  } else if (e.is_key(key::page_down)) {
    scroll_to(top_.get() + page);
  } else if (e.is_key(key::home)) {
    scroll_to(0);
  } else if (e.is_key(key::end)) {
    scroll_to(rows());
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE void help_viewer::open(std::uint32_t id) const noexcept {
  current_.set(id);
  shown_.set(true);
  link_.set(0);
  top_.set(0);
  invalidate();
  // Taken out while it runs (Rust's Cell::take): a topic it shows does not call it again, and one it sets stays.
  if (function<void(std::uint32_t)> f = on_topic_.take()) {
    f(id);
    function<void(std::uint32_t)> set_meanwhile = on_topic_.take();
    on_topic_.set(set_meanwhile ? std::move(set_meanwhile) : std::move(f));
  }
}

MICROVIEW_INLINE void help_viewer::select_link(std::size_t i) const noexcept {
  link_.set(i);
  int row = 0;
  lay_out([i, &row](const detail::help::run &r) noexcept {
    if (r.link && r.link_index == i) {
      row = r.y;
    }
  });
  if (row < top_.get()) {
    scroll_to(row);
  } else if (row >= top_.get() + size().height) {
    scroll_to(row - size().height + 1);
  }
  invalidate();
}

MICROVIEW_INLINE void help_viewer::follow(std::size_t i) const noexcept {
  std::uint32_t target = 0;
  bool found = false;
  lay_out([i, &target, &found](const detail::help::run &r) noexcept {
    if (r.link && r.link_index == i) {
      target = r.target;
      found = true;
    }
  });
  if (found) {
    show(target);
  }
}

MICROVIEW_INLINE void help_viewer::handle_mouse(event &e) const noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    scroll_to(top_.get() + (e.button == mouse_button::wheel_up ? -3 : 3));
    e.clear();
    return;
  }
  if (e.button != mouse_button::left || e.action != mouse_action::press) {
    return;
  }
  const point at{e.pos.x - 1, e.pos.y + top_.get()};
  reloco::optional<std::size_t> hit{};
  lay_out([at, &hit](const detail::help::run &r) noexcept {
    if (r.link && r.y == at.y && at.x >= r.x && at.x < r.x + text_width(r.text)) {
      hit = r.link_index;
    }
  });
  if (hit.has_value()) {
    link_.set(*hit);
    follow(*hit);
  }
  e.clear();
}

MICROVIEW_INLINE help_system::~help_system() {
  if (window_.is_open()) {
    app_.close(window_);
  }
  app_.clear_help();
}

MICROVIEW_INLINE void help_system::show_help(std::uint32_t topic) const noexcept {
  if (!window_.is_open()) {
    viewer_.clear_history();
    app_.open(window_);
  }
  viewer_.show(topic);
}

MICROVIEW_INLINE string_view help_system::hint(std::uint32_t topic) const noexcept {
  if (topic == 0) {
    return {};
  }
  for (const help_topic &t : topics_) {
    if (t.id == topic) {
      return t.hint;
    }
  }
  return {};
}

MICROVIEW_INLINE MICROVIEW_IMPL(help_viewer)

} // namespace microview
