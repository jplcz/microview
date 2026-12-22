// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "cell_editor.hpp"

#include <utility>

namespace microview {

MICROVIEW_INLINE cell_editor::cell_editor() noexcept
    : popup({}), line_({}, reloco::span<char>(buffer_.data(), buffer_.size())) {
  set_shadow(false); // it sits in the cell, as part of the table
  insert(line_);
  focus(line_);
}

MICROVIEW_INLINE cell_editor::~cell_editor() { close(); }

MICROVIEW_INLINE bool cell_editor::open(const view &from, rect cell, string_view text, end_handler done) const noexcept {
  const reloco::optional<const view_host &> h = from.host();
  if (!h || is_open()) {
    return false;
  }
  set_bounds({0, 0, cell.width, 1});
  line_.set_bounds({0, 0, cell.width, 1});
  if (!line_.set_text(text)) {
    (void)line_.set_text({}); // too long for the editor: start empty rather than cut a character in half
  }
  line_.select(0, line_.text()->size());
  h->open_popup(*this, from.screen_origin() + cell.origin(), std::move(done));
  return true;
}

MICROVIEW_INLINE void cell_editor::close() const noexcept {
  if (const reloco::optional<const view_host &> h = host(); h && is_open()) { // the host it is open in
    h->close_popup(*this);
  }
}

MICROVIEW_INLINE void cell_editor::handle_popup_event(event &e) const noexcept {
  if (e.is_key(key::enter) || e.is_key(key::tab)) {
    finish(commands::ok);
    e.clear();
    return;
  }
  popup::handle_popup_event(e);
}

MICROVIEW_INLINE MICROVIEW_IMPL(cell_editor)

} // namespace microview
