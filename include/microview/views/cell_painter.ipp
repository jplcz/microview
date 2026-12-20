// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "cell_painter.hpp"

#include <microfmt/microfmt.hpp>

namespace microview {

namespace detail::painter {

// Draws @p t in @p area, placed as @p align says.
inline void aligned(const canvas &area, string_view t, text_align align, const style &st) noexcept {
  const int room = area.size().width;
  const int w = text_width(t);
  int start = 0;
  if (w < room && align == text_align::right) {
    start = room - w;
  } else if (w < room && align == text_align::center) {
    start = (room - w) / 2;
  }
  (void)area.text({start, 0}, t, st);
}

} // namespace detail::painter

MICROVIEW_INLINE cell_painter::~cell_painter() = default;

MICROVIEW_INLINE bool cell_painter::activate(item_model & /*model*/, const model_index & /*at*/) noexcept {
  return false;
}

MICROVIEW_INLINE void paint_cell_text(const canvas &area, const painted_cell &cell, const style &st) noexcept {
  detail::cell_text t;
  (void)cell.model.write_text(cell.at, t.as_sink(), item_role::display); // a value it cannot write: empty
  detail::painter::aligned(area, t.view(), cell.align, st);
}

MICROVIEW_INLINE void check_painter::paint(const canvas &area, const painted_cell &cell) noexcept {
  const result<reloco::any> v = cell.model.data(cell.at, item_role::checked);
  const reloco::optional<const bool &> on = v ? v->downcast_ref<bool>() : reloco::nullopt;
  (void)area.text({0, 0}, on && *on ? "[x]" : "[ ]", cell.st);
  if (area.size().width > 4) {
    paint_cell_text(area.sub({4, 0, area.size().width - 4, 1}), cell, cell.st);
  }
}

MICROVIEW_INLINE bool check_painter::activate(item_model &model, const model_index &at) noexcept {
  return toggle_checked(model, at).has_value();
}

MICROVIEW_INLINE void progress_painter::paint(const canvas &area, const painted_cell &cell) noexcept {
  const result<reloco::any> v = cell.model.data(cell.at, item_role::display);
  const reloco::optional<std::int64_t> n = v ? value_as_integer(*v) : reloco::nullopt;
  if (!n.has_value()) {
    paint_cell_text(area, cell, cell.st); // not a number: as text
    return;
  }
  const std::int64_t value = *n < 0 ? 0 : (*n > maximum_ ? maximum_ : *n);
  const std::int64_t percent = value * 100 / maximum_;
  detail::cell_text label;
  microfmt::format_to(label.as_sink(), " {}%", percent);
  const int width = area.size().width;
  const int bar = width - text_width(label.view()) > 0 ? width - text_width(label.view()) : width;
  const int filled = to_int(to_size(value * bar / maximum_)); // value <= maximum_: at most bar
  for (int x = 0; x < bar; ++x) {
    (void)area.put({x, 0}, x < filled ? U'█' : U'░', cell.st);
  }
  if (bar < width) {
    (void)area.text({bar, 0}, label.view(), cell.st);
  }
}

MICROVIEW_INLINE void styled_text_painter::paint(const canvas &area, const painted_cell &cell) noexcept {
  paint_cell_text(area, cell, pick_ ? pick_(cell.model, cell.at, cell.st) : cell.st);
}

MICROVIEW_INLINE MICROVIEW_IMPL(check_painter) MICROVIEW_INLINE MICROVIEW_IMPL(progress_painter) MICROVIEW_INLINE
    MICROVIEW_IMPL(styled_text_painter)

} // namespace microview
