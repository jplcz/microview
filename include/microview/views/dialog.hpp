// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file dialog.hpp
 * @brief `dialog`: a gray window that ends with a command, shown modally with `application::open`.
 *
 * @code
 * microview::dialog d({0, 0, 40, 9}, "Save changes?");
 * microview::button yes({5, 5, 10, 2}, "~Y~es", microview::commands::yes);
 * microview::button no({16, 5, 10, 2}, "~N~o", microview::commands::no);
 * d.insert(yes);
 * d.insert(no);
 * app.open(d, [](microview::command_id c) noexcept { if (c == microview::commands::yes) { ... } });
 * @endcode
 *
 * The `ok`, `cancel`, `yes` and `no` commands (from buttons, typically) end it; Esc and the close button end it
 * with `cancel`; Enter not taken by a control sends the default command, if one is set. Before ending with `ok` it
 * asks its controls to `validate()`: if one refuses, the dialog stays open with that control focused.
 */

#include "window.hpp"

namespace microview {

class RELOCO_POINTER MICROVIEW_API dialog : public window {
public:
  MICROVIEW_OBJECT(dialog, window);
  void describe(description &d) const noexcept override;
  dialog(rect bounds, string_view title RELOCO_LIFETIMEBOUND) noexcept : window(bounds, title) {
    set_dialog_look(true);
    set_resizable(false);
    set_zoomable(false);
  }
  /** @brief Closes the dialog if it is open, so its application does not keep pointing at it. */
  ~dialog() override;
  dialog(const dialog &) = delete;
  dialog &operator=(const dialog &) = delete;
  dialog(dialog &&) = delete;
  dialog &operator=(dialog &&) = delete;

  /** @brief The command Enter sends when the focused control does not take it (0: none). */
  void set_default_command(command_id c) const noexcept { default_command_.set(c); }

  [[nodiscard]] bool ended() const noexcept { return ended_.get(); }
  /** @brief The command that ended the dialog. */
  [[nodiscard]] command_id result() const noexcept { return result_.get(); }
  /** @brief Ends the dialog with @p c (the handler given to `application::open` gets it). */
  void end(command_id c) const noexcept {
    result_.set(c);
    ended_.set(true);
  }
  /** @brief Makes the dialog ready to run again. */
  void restart() const noexcept { ended_.set(false); }

  /** @brief Whether an application shows it modally (between `open` and its end). */
  [[nodiscard]] bool is_open() const noexcept { return open_.get(); }

  void close() const noexcept override { end(commands::cancel); }

  void handle_event(event &e) const noexcept override;

private:
  friend class application; // keeps the stack of open dialogs in them
  reloco::cell<end_handler> on_end_{};
  reloco::pin_list_hook stack_hook_; // on its application's stack of modal dialogs
  reloco::cell<bool> open_{false};
  reloco::cell<command_id> default_command_{0};
  reloco::cell<command_id> result_{commands::cancel};
  reloco::cell<bool> ended_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::dialog, "microview::dialog");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "dialog.ipp"
#endif
