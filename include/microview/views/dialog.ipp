// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "dialog.hpp"

namespace microview {

// Off the host's stack of open dialogs while its fields are still there (Rust's Drop): the host would keep a pointer
// to a dead dialog, and read it on the next event.
MICROVIEW_INLINE dialog::~dialog() {
  if (open_.get()) {
    if (const reloco::optional<const view_host &> h = host()) {
      h->close_dialog(*this);
    }
  }
}

MICROVIEW_INLINE void dialog::describe(description &d) const noexcept {
  d.add("dialog");
  d.add(title());
}

MICROVIEW_INLINE void dialog::handle_event(event &e) const noexcept {
  window::handle_event(e);
  if (e.is_key(key::escape)) {
    e.clear();
    end(commands::cancel);
  } else if (e.is_key(key::enter) && default_command_.get() != 0) {
    e = event::make_command(default_command_.get());
  }
  if (e.is_command(commands::ok) && !validate()) {
    e.clear(); // validate() focused the control that refused
    return;
  }
  if (e.is_command(commands::ok) || e.is_command(commands::cancel) || e.is_command(commands::yes) ||
      e.is_command(commands::no)) {
    end(e.command);
    e.clear();
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(dialog)

} // namespace microview
