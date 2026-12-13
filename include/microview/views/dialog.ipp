// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "dialog.hpp"

namespace microview {

MICROVIEW_INLINE void dialog::describe(description &d) noexcept {
  d.add("dialog");
  d.add(title());
}

MICROVIEW_INLINE void dialog::handle_event(event &e) noexcept {
  window::handle_event(e);
  if (e.is_key(key::escape)) {
    e.clear();
    end(commands::cancel);
  } else if (e.is_key(key::enter) && default_command_ != 0) {
    e = event::make_command(default_command_);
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
