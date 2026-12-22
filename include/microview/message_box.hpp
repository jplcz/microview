// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file message_box.hpp
 * @brief `message_box_dialog`: a question or a notice in a modal dialog, answered by callback or awaited from a
 * coroutine.
 *
 * @code
 * using microview::message_buttons;
 * // Keep a box (a member of your application, say) and get the answer later.
 * box.show(app, "Quit", "Save changes first?", message_buttons::yes_no_cancel,
 *          [this](microview::command_id c) noexcept { if (c == microview::commands::yes) { ... } });
 *
 * // C++20 (<microview/coroutine.hpp>): wait in line from a reloco::task.
 * if (co_await microview::show_message(app, box, "Quit", "Save changes first?", message_buttons::yes_no) == ...)
 * @endcode
 *
 * The dialog is sized to the text (wrapped to fit the screen) and centred; the first button is the default for
 * Enter. Nothing allocates: a `message_box_dialog` is yours to place, and one box can serve every question that is
 * not shown at the same time as another.
 */

#include "application.hpp"
#include "views/controls.hpp"
#include "views/dialog.hpp"
#include "views/widgets.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

enum class message_buttons : std::uint8_t {
  ok = 1,
  cancel = 2,
  yes = 4,
  no = 8,
  ok_cancel = 3,
  yes_no = 12,
  yes_no_cancel = 14,
};

[[nodiscard]] constexpr message_buttons operator|(message_buttons a, message_buttons b) noexcept {
  return static_cast<message_buttons>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b));
}
[[nodiscard]] constexpr bool has(message_buttons set, message_buttons b) noexcept {
  return (static_cast<std::uint8_t>(set) & static_cast<std::uint8_t>(b)) != 0;
}

/**
 * @brief A message box to keep and show again: the text and the buttons asked for, laid out each time it is shown.
 * The title and the text must stay valid while it is on the screen.
 */
class RELOCO_POINTER MICROVIEW_API message_box_dialog : public dialog {
public:
  MICROVIEW_OBJECT(message_box_dialog, dialog);
  ~message_box_dialog() override;
  message_box_dialog(const message_box_dialog &) = delete;
  message_box_dialog &operator=(const message_box_dialog &) = delete;
  message_box_dialog(message_box_dialog &&) = delete;
  message_box_dialog &operator=(message_box_dialog &&) = delete;

  message_box_dialog() noexcept : dialog({0, 0, 30, 8}, {}) {
    insert(body_);
    insert(yes_);
    insert(no_);
    insert(ok_);
    insert(cancel_);
  }

  /**
   * @brief Lays the box out for @p title, @p text and @p buttons (`ok` when none), as wide as the text's longest
   * line but no wider than @p area allows. Does nothing while the box is open.
   */
  void prepare(string_view title RELOCO_LIFETIME_CAPTURE_BY_THIS, string_view text RELOCO_LIFETIME_CAPTURE_BY_THIS,
               message_buttons buttons, extent area) const noexcept;

  /**
   * @brief Shows the box from @p app, centred, and calls @p done with the button pressed (`commands::ok`, `cancel`,
   * `yes` or `no`; Esc and the close box give `cancel`). Returns at once: under any loop. A box already open
   * stays as it is, and @p done gets `cancel` at once.
   */
  void show(const application &app, string_view title RELOCO_LIFETIME_CAPTURE_BY_THIS,
            string_view text RELOCO_LIFETIME_CAPTURE_BY_THIS, message_buttons buttons,
            end_handler done RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept;

private:
  // Button @p i of yes, no, ok and cancel, in that order.
  [[nodiscard]] const button &button_at(std::size_t i) const noexcept RELOCO_LIFETIMEBOUND {
    switch (i) {
    case 0:
      return yes_;
    case 1:
      return no_;
    case 2:
      return ok_;
    default:
      return cancel_;
    }
  }

  static_text body_{{2, 2, 1, 1}, {}};
  button yes_{{}, "~Y~es", commands::yes};
  button no_{{}, "~N~o", commands::no};
  button ok_{{}, "O~K~", commands::ok};
  button cancel_{{}, "~C~ancel", commands::cancel};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::message_box_dialog, "microview::message_box_dialog");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "message_box.ipp"
#endif
