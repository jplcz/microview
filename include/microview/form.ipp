// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "form.hpp"

namespace microview {

MICROVIEW_INLINE void form_field::message_view::draw(canvas &c) noexcept {
  const style st = theme::overlay(body_style(c.colors()), c.colors().error);
  c.fill(c.bounds(), U' ', st);
  (void)c.text({0, 0}, text_, st);
}

MICROVIEW_INLINE void form::add(form_field &row, view &control, int height) noexcept {
  row.control_ = &control;
  row.height_ = height > 0 ? height : 1;
  row.next_ = nullptr;
  row.caption_.set_link(control);
  if (!first_) {
    first_ = &row;
  } else {
    reloco::value_ptr<form_field> last = first_;
    while (last->next_) {
      last = last->next_;
    }
    last->next_ = &row;
  }
  insert(row.caption_);
  insert(control);
  insert(row.message_);
  relayout();
}

MICROVIEW_INLINE void form::relayout() noexcept {
  const int labels = label_width();
  const int x = labels + gap_;
  const int width = size().width - x > 0 ? size().width - x : 0;
  int y = 0;
  for (reloco::value_ptr<form_field> r = first_; r; r = r->next_) {
    r->caption_.set_bounds({0, y, labels, 1});
    r->control_->set_bounds({x, y, width, r->height_});
    y += r->height_;
    const bool shown = !r->message_.text().empty();
    r->message_.set_bounds({x, y, width, shown ? 1 : 0});
    r->message_.set_visible(shown);
    y += shown ? 1 : 0;
  }
  invalidate();
}

MICROVIEW_INLINE result<void> form::validate() noexcept {
  reloco::value_ptr<view> first_bad{};
  for (reloco::value_ptr<form_field> r = first_; r; r = r->next_) {
    string_view message{};
    if (r->check_) {
      r->check_(message);
    }
    r->message_.set_text(message);
    if (!message.empty() && !first_bad) {
      first_bad = r->control_;
    }
  }
  relayout();
  if (first_bad) {
    focus(*first_bad);
    for (reloco::optional<view &> v = *this; v->owner(); v = v->owner()) { // and the form, up to its window
      v->owner()->focus(*v);
      if (v->as_window()) {
        break;
      }
    }
    return reloco::unexpected(error::invalid_argument);
  }
  return group::validate();
}

MICROVIEW_INLINE void form::resized(extent old_size) noexcept {
  (void)old_size;
  relayout();
}

MICROVIEW_INLINE MICROVIEW_IMPL(form) MICROVIEW_INLINE MICROVIEW_IMPL(form_field::message_view)

} // namespace microview
