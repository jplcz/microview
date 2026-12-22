// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "message_box.hpp"

namespace microview {

MICROVIEW_INLINE void message_box_dialog::prepare(string_view title RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                                  string_view text RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                                  message_buttons buttons, extent area) const noexcept {
  if (is_open()) {
    return;
  }
  constexpr int button_width = 10;
  constexpr int gap = 2;
  const reloco::array<message_buttons, 4> flags{
      {message_buttons::yes, message_buttons::no, message_buttons::ok, message_buttons::cancel}};
  int count = 0;
  for (std::size_t i = 0; i < flags.size(); ++i) {
    count += has(buttons, flags[i]) ? 1 : 0;
  }
  if (count == 0) {
    buttons = message_buttons::ok;
    count = 1;
  }
  const int row_width = count * button_width + (count - 1) * gap;

  // As wide as the longest line (or the buttons, or the title), no wider than the area allows.
  int natural = 0;
  for_each_wrapped_line(text, 1 << 20, [&natural](string_view line) noexcept {
    const int w = text_width(line);
    natural = w > natural ? w : natural;
  });
  int inner = natural > row_width ? natural : row_width;
  inner = inner > text_width(title) + 6 ? inner : text_width(title) + 6;
  inner = inner < 24 ? 24 : inner;
  inner = inner > area.width - 8 ? area.width - 8 : inner;
  inner = inner < 1 ? 1 : inner;
  const int lines = wrapped_line_count(text, inner);
  const int width = inner + 4;
  const int height = lines + 6;

  set_title(title);
  set_bounds({0, 0, width, height});
  body_.set_text(text);
  body_.set_bounds({2, 2, inner, lines});
  int x = (width - row_width) / 2;
  reloco::optional<std::size_t> first{};
  for (std::size_t i = 0; i < flags.size(); ++i) {
    const bool shown = has(buttons, flags[i]);
    button_at(i).set_visible(shown);
    if (!shown) {
      continue;
    }
    button_at(i).set_bounds({x, height - 3, button_width, 2});
    x += button_width + gap;
    if (!first) {
      first = i;
    }
  }
  const std::size_t shown_first = first.value_or(2); // count > 0: one is shown
  set_default_command(button_at(shown_first).command());
  focus(button_at(shown_first));
}

MICROVIEW_INLINE void message_box_dialog::show(const application &app, string_view title RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                               string_view text RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                               message_buttons buttons, end_handler done) const noexcept {
  if (is_open()) {
    if (done) {
      done(commands::cancel);
    }
    return;
  }
  prepare(title, text, buttons, app.desktop().size());
  app.open(*this, std::move(done));
}

MICROVIEW_INLINE message_box_dialog::~message_box_dialog() = default;

MICROVIEW_INLINE MICROVIEW_IMPL(message_box_dialog)

} // namespace microview
