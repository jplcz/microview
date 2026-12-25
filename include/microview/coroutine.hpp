// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file coroutine.hpp
 * @brief `co_await` on dialogs, popups, menus and lists from a `reloco::task` (C++20): a thin layer over the
 * callback forms (`application::open`, `view_host::open_popup`, `open_menu`, `open_list`).
 *
 * @code
 * reloco::task<void> save_flow(microview::application &app, microview::dialog &ask) {
 *   const microview::command_id c = co_await microview::show(app, ask);
 *   if (c != microview::commands::ok) co_return {};
 *   // ... save ...
 *   co_return {};
 * }
 *
 * (void)reloco::io::spawn(reactor, save_flow(app, ask)); // with an io_driver running the application
 * @endcode
 *
 * The coroutine resumes from the application, right after the event that ended the dialog or popup (which is
 * already off the screen), on the thread that handles input. A dialog or popup that is still open when the
 * application stops ends with `cancel` (dialogs) or 0 (popups), so no coroutine waits forever. Destroying a
 * coroutine that waits takes its dialog or popup off the screen.
 *
 * Nothing here needs a reactor: the waits work under `application::run` as well, for a task started by hand.
 *
 * Empty unless `RELOCO_HAS_COROUTINES`.
 */

#include <reloco/coroutine.hpp>

#if RELOCO_HAS_COROUTINES

#include "application.hpp"
#include "message_box.hpp"
#include "views/popup.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

#include <coroutine>
#include <cstddef>

namespace microview {

namespace detail {

/** @brief The part every wait shares: the coroutine to resume and whether it still waits. */
template <typename T> class modal_wait {
public:
  modal_wait() noexcept = default;
  modal_wait(const modal_wait &) = delete;
  modal_wait &operator=(const modal_wait &) = delete;
  modal_wait(modal_wait &&) = delete;
  modal_wait &operator=(modal_wait &&) = delete;

  [[nodiscard]] bool await_ready() const noexcept { return false; }
  [[nodiscard]] T await_resume() const noexcept { return value_; }

protected:
  ~modal_wait() = default;

  void suspend(std::coroutine_handle<> h RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    handle_ = h;
    waiting_ = true;
  }
  void done(T value) noexcept {
    value_ = value;
    waiting_ = false;
    handle_.resume(); // nothing of *this afterwards: the coroutine may have ended and freed it
  }

  T value_{};
  bool waiting_{false};

private:
  std::coroutine_handle<> handle_{};
};

} // namespace detail

/** @brief Awaitable of `show(application&, dialog&)`. */
class [[nodiscard]] RELOCO_POINTER dialog_wait : public detail::modal_wait<command_id> {
public:
  dialog_wait(const application &app RELOCO_LIFETIMEBOUND, const dialog &d RELOCO_LIFETIMEBOUND, bool center) noexcept
      : app_(app), dialog_(d), center_(center) {}
  ~dialog_wait() {
    if (waiting_) {
      app_.close(dialog_);
    }
  }
  dialog_wait(const dialog_wait &) = delete;
  dialog_wait &operator=(const dialog_wait &) = delete;
  dialog_wait(dialog_wait &&) = delete;
  dialog_wait &operator=(dialog_wait &&) = delete;

  bool await_suspend(std::coroutine_handle<> h RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    if (dialog_.is_open()) {
      value_ = commands::cancel; // already shown by someone else: nothing to wait for
      return false;
    }
    suspend(h);
    app_.open(dialog_, [this](command_id c) noexcept { done(c); }, center_);
    return true;
  }

private:
  const application &app_;
  const dialog &dialog_;
  bool center_{true};
};

/** @brief Awaitable of `show_popup`, `show_menu` and `pick`: one popup, whose result becomes @p T. */
template <typename T> class [[nodiscard]] RELOCO_POINTER popup_wait : public detail::modal_wait<T> {
public:
  ~popup_wait() {
    if (this->waiting_ && shown_) {
      host_->close_popup(*shown_);
    }
  }
  popup_wait(const popup_wait &) = delete;
  popup_wait &operator=(const popup_wait &) = delete;
  popup_wait(popup_wait &&) = delete;
  popup_wait &operator=(popup_wait &&) = delete;

protected:
  popup_wait(reloco::optional<const view_host &> host RELOCO_LIFETIMEBOUND, T none) noexcept : host_(host) {
    this->value_ = none;
  }

  // The popup the host showed, null when it showed none (the wait then ends at once with `none`).
  bool shown(reloco::optional<const popup &> p RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    if (!p) {
      return false;
    }
    shown_ = p;
    return true;
  }
  void arm(std::coroutine_handle<> h RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept { this->suspend(h); }
  void finish(T value) noexcept {
    shown_.reset();
    this->done(value);
  }

  reloco::optional<const view_host &> host_;
  reloco::optional<const popup &> shown_{};
};

/** @brief Awaitable of `show_popup(view_host&, popup&, point)`. */
class [[nodiscard]] RELOCO_POINTER own_popup_wait : public popup_wait<command_id> {
public:
  own_popup_wait(const view_host &host RELOCO_LIFETIMEBOUND, const popup &p RELOCO_LIFETIMEBOUND, point at) noexcept
      : popup_wait(host, 0), popup_(p), at_(at) {}

  bool await_suspend(std::coroutine_handle<> h RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    if (popup_.is_open()) {
      return false; // already shown by someone else: 0
    }
    arm(h);
    host_->open_popup(popup_, at_, [this](command_id c) noexcept { finish(c); });
    return shown(popup_);
  }

private:
  const popup &popup_;
  point at_;
};

/** @brief Awaitable of `show_menu`. */
class [[nodiscard]] RELOCO_POINTER menu_wait : public popup_wait<command_id> {
public:
  menu_wait(reloco::optional<const view_host &> host RELOCO_LIFETIMEBOUND,
            reloco::span<const menu_item> items RELOCO_LIFETIMEBOUND, point at) noexcept
      : popup_wait(host, 0), items_(items), at_(at) {}

  bool await_suspend(std::coroutine_handle<> h RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    if (!host_) {
      return false;
    }
    arm(h);
    const reloco::optional<const popup &> p = host_->open_menu(items_, at_, [this](command_id c) noexcept { finish(c); });
    if (!p) {
      waiting_ = false;
    }
    return shown(p);
  }

private:
  reloco::span<const menu_item> items_;
  point at_;
};

/** @brief Awaitable of `pick`. */
class [[nodiscard]] RELOCO_POINTER list_wait : public popup_wait<std::size_t> {
public:
  list_wait(const view_host &host RELOCO_LIFETIMEBOUND, reloco::span<const string_view> items RELOCO_LIFETIMEBOUND,
            int width, int rows, std::size_t current, point at) noexcept
      : popup_wait(host, no_pick), items_(items), width_(width), rows_(rows), current_(current), at_(at) {}

  bool await_suspend(std::coroutine_handle<> h RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    arm(h);
    const reloco::optional<const popup &> p =
        host_->open_list(items_, width_, rows_, current_, at_, [this](std::size_t i) noexcept { finish(i); });
    if (!p) {
      waiting_ = false;
    }
    return shown(p);
  }

private:
  reloco::span<const string_view> items_;
  int width_{0};
  int rows_{0};
  std::size_t current_{0};
  point at_;
};

/**
 * @brief `co_await`: shows @p d (centred unless @p center is false) and gives the command that ended it, `cancel`
 * if the application stopped first or if @p d was already open.
 */
inline dialog_wait show(const application &app RELOCO_LIFETIMEBOUND, const dialog &d RELOCO_LIFETIMEBOUND,
                        bool center = true) noexcept {
  return {app, d, center};
}

/**
 * @brief `co_await`: shows @p box with @p title, @p text and @p buttons (see `message_box_dialog`) and gives the button
 * pressed, `cancel` if the application stopped first or if @p box was already open.
 */
inline dialog_wait show_message(const application &app RELOCO_LIFETIMEBOUND, const message_box_dialog &box RELOCO_LIFETIMEBOUND,
                                string_view title RELOCO_LIFETIME_CAPTURE_BY(box),
                                string_view text RELOCO_LIFETIME_CAPTURE_BY(box),
                                message_buttons buttons = message_buttons::ok) noexcept {
  box.prepare(title, text, buttons, app.desktop().size());
  return {app, box, true};
}

/** @brief `co_await`: shows @p p at @p screen_pos and gives its result: 0 if it was already open, or on stop. */
inline own_popup_wait show_popup(const view_host &host RELOCO_LIFETIMEBOUND, const popup &p RELOCO_LIFETIMEBOUND,
                                 point screen_pos) noexcept {
  return {host, p, screen_pos};
}

/**
 * @brief `co_await`: pops up a menu of @p items at @p local in @p from and gives the command picked: 0 for none,
 * or when @p from is not on a screen or the host's menu is already open. @p items must outlive the wait.
 */
inline menu_wait show_menu(const view &from, point local, reloco::span<const menu_item> items RELOCO_LIFETIMEBOUND) noexcept {
  return {from.host(), items, from.screen_origin() + local};
}

/**
 * @brief `co_await`: pops up a list of @p items (which must outlive the wait) @p width wide and at most @p rows
 * tall at @p screen_pos and gives the index picked: `no_pick` for none, or when the host's list is already open.
 */
inline list_wait pick(const view_host &host RELOCO_LIFETIMEBOUND,
                      reloco::span<const string_view> items RELOCO_LIFETIMEBOUND, int width, int rows,
                      std::size_t current, point screen_pos) noexcept {
  return {host, items, width, rows, current, screen_pos};
}

} // namespace microview

#endif // RELOCO_HAS_COROUTINES
