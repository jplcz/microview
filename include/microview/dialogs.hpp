// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file dialogs.hpp
 * @brief Small dialogs and the views inside them: `find_replace_dialog` (over an `editor`), `date_picker` and
 * `date_dialog`, `color_picker` and `color_dialog`, and `toast`, a note that shows for a moment and goes.
 *
 * @code
 * microview::find_replace_dialog find(ed, true); // with a "Replace" field
 * app.open(find, [](microview::command_id) noexcept {});
 *
 * microview::date_dialog when("Due date");
 * when.picker().set_date({2026, 12, 14});
 * app.open(when, [&when](microview::command_id c) noexcept {
 *   if (c == microview::commands::ok) { use(when.picker().date()); }
 * });
 *
 * microview::toast note(app);
 * note.show("Saved notes.txt"); // bottom right, for 3 seconds; a click dismisses it
 * @endcode
 *
 * - **find_replace_dialog**: Find next (Enter) selects the next match in the editor and leaves the dialog open;
 *   Replace replaces the selected match and finds the next; Replace all reports how many it replaced. Check boxes
 *   choose case, whole words and direction. Esc or Close ends it.
 * - **date_picker**: a month: the arrows move by a day or a week, PgUp/PgDn by a month, Ctrl+PgUp/PgDn by a year,
 *   Home/End to the month's ends; ◄ and ► change the month with the mouse. Enter or a double click sends the select
 *   command. English names; the week starts on Monday unless `set_week_starts_sunday`.
 * - **color_picker**: the 16 basic colours as swatches, picked with the arrows or the mouse; the name of the current
 *   one shows below.
 * - **toast**: copies its text, so a temporary will do. It needs a backend that keeps time to go away by itself.
 */

#include "application.hpp"
#include "config.hpp"
#include "views/controls.hpp"
#include "views/dialog.hpp"
#include "views/editor.hpp"
#include "views/view.hpp"
#include "views/widgets.hpp"

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/value_ptr.hpp>

#include <climits>
#include <cstddef>
#include <cstdint>

namespace microview {

namespace detail::dialogs {

inline constexpr command_id find_next_command = 990;
inline constexpr command_id replace_command = 991;
inline constexpr command_id replace_all_command = 992;

/** @brief Text kept by value, cut at its size. */
template <std::size_t N> struct fixed_text {
  reloco::array<char, N> bytes{};
  std::size_t size{0};

  void assign(string_view s) noexcept {
    size = 0;
    append(s);
  }
  void append(string_view s) noexcept {
    for (const char c : s) {
      if (size < N) {
        bytes[size++] = c;
      }
    }
  }
  [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::sink::to<&fixed_text::append>(*this);
  }
  [[nodiscard]] string_view view() const & noexcept RELOCO_LIFETIMEBOUND {
    return string_view(reloco::span<const char>(bytes).first(size));
  }
  string_view view() const && = delete;
};

} // namespace detail::dialogs

/** @brief Find and, optionally, replace in an editor; the dialog stays open between searches. */
class RELOCO_OWNER MICROVIEW_API find_replace_dialog : public dialog {
public:
  MICROVIEW_OBJECT(find_replace_dialog, dialog);
  find_replace_dialog(const editor &target RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS, bool with_replace) noexcept;

  /** @brief What to find; the selected text when it is one line is a good start. */
  void set_needle(string_view needle) const noexcept { (void)find_.set_text(needle); }
  [[nodiscard]] reloco::cell_ref<string_view> needle() const noexcept RELOCO_LIFETIMEBOUND { return find_.text(); }
  [[nodiscard]] reloco::cell_ref<string_view> replacement() const noexcept RELOCO_LIFETIMEBOUND {
    return replace_.text();
  }
  [[nodiscard]] find_options options() const noexcept;
  /** @brief The last outcome shown, such as "Not found" or "3 replaced"; empty before any. */
  [[nodiscard]] reloco::cell_ref<string_view> message() const noexcept RELOCO_LIFETIMEBOUND {
    return message_.borrow().map([](const auto &t) noexcept { return t.view(); });
  }

  void handle_event(event &e) const noexcept override;

private:
  void say(string_view text) const noexcept;

  const editor &target_;
  reloco::array<char, 128> find_bytes_{};
  reloco::array<char, 128> replace_bytes_{};
  reloco::ref_cell<detail::dialogs::fixed_text<40>> message_{};
  label find_label_;
  input_line find_;
  label replace_label_;
  input_line replace_;
  check_box match_case_;
  check_box whole_words_;
  check_box backwards_;
  copied_text status_; // a copy: message_ changes in its cell
  button find_next_;
  button replace_one_;
  button replace_all_;
  button close_;
};

/** @brief A day of the proleptic Gregorian calendar. */
struct date {
  int year{2000};
  int month{1}; ///< 1 to 12.
  int day{1};   ///< 1 to the month's length.

  friend constexpr bool operator==(const date &a, const date &b) noexcept {
    return a.year == b.year && a.month == b.month && a.day == b.day;
  }
  friend constexpr bool operator!=(const date &a, const date &b) noexcept { return !(a == b); }
};

[[nodiscard]] constexpr bool is_leap_year(int year) noexcept {
  return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}
[[nodiscard]] constexpr int days_in_month(int year, int month) noexcept {
  constexpr reloco::array<int, 12> days{{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}};
  if (month < 1 || month > 12) {
    return 0;
  }
  // month is 1 to 12 here; checked_cast is not usable in constexpr.
  return month == 2 && is_leap_year(year) ? 29 : days[static_cast<std::size_t>(month - 1)];
}
/** @brief Days since 1970-01-01 (negative before it). */
[[nodiscard]] constexpr std::int64_t days_from_civil(const date &d) noexcept {
  const std::int64_t y = static_cast<std::int64_t>(d.year) - (d.month <= 2 ? 1 : 0);
  const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
  const std::int64_t yoe = y - era * 400;
  const std::int64_t mp = (d.month + 9) % 12;
  const std::int64_t doy = (153 * mp + 2) / 5 + d.day - 1;
  const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
/** @brief The date @p days after 1970-01-01. */
[[nodiscard]] constexpr date civil_from_days(std::int64_t days) noexcept {
  days += 719468;
  const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const std::int64_t doe = days - era * 146097;
  const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const std::int64_t mp = (5 * doy + 2) / 153;
  const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
  const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
  const std::int64_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
  const std::int64_t year = y < INT_MIN ? INT_MIN : (y > INT_MAX ? INT_MAX : y);
  // year is clamped, month is 1 to 12, day 1 to 31; constexpr: no checked_cast.
  return date{static_cast<int>(year), static_cast<int>(m), static_cast<int>(d)};
}
/** @brief 0 for Monday to 6 for Sunday. */
[[nodiscard]] constexpr int weekday(const date &d) noexcept {
  const std::int64_t w = (days_from_civil(d) + 3) % 7; // 1970-01-01 was a Thursday
  // 0 to 6; checked_cast is not usable in constexpr.
  return static_cast<int>(w >= 0 ? w : w + 7);
}
/** @brief @p d moved by @p months, its day clamped to the new month's length. */
[[nodiscard]] constexpr date add_months(const date &d, int months) noexcept {
  const int total = d.year * 12 + (d.month - 1) + months;
  const int year = total >= 0 ? total / 12 : (total - 11) / 12;
  const int month = total - year * 12 + 1;
  const int last = days_in_month(year, month);
  return date{year, month, d.day < last ? d.day : last};
}

/** @brief A month's calendar, 20 by 8 cells, with a current day. */
class RELOCO_POINTER MICROVIEW_API date_picker : public view {
public:
  MICROVIEW_OBJECT(date_picker, view);
  explicit date_picker(point at) noexcept : view({at.x, at.y, 20, 8}) { set_focusable(true); }

  [[nodiscard]] microview::date date() const noexcept { return date_.get(); }
  /** @brief Sets the current day (its day clamped to its month). */
  void set_date(microview::date d) const noexcept;
  void set_week_starts_sunday(bool sunday) const noexcept {
    sunday_first_.set(sunday);
    invalidate();
  }
  /** @brief The command Enter or a double click sends (0: none). */
  void set_select_command(command_id c) const noexcept { select_command_.set(c); }

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;

private:
  // The column (0..6) of weekday @p wd (0: Monday).
  [[nodiscard]] int column_of(int wd) const noexcept { return sunday_first_.get() ? (wd + 1) % 7 : wd; }
  [[nodiscard]] reloco::optional<int> day_at(point p) const noexcept;
  void move_days(int days) const noexcept;

  reloco::cell<microview::date> date_{microview::date{2000, 1, 1}};
  reloco::cell<command_id> select_command_{0};
  reloco::cell<bool> sunday_first_{false};
};

/** @brief A modal `date_picker` with OK and Cancel. */
class RELOCO_POINTER MICROVIEW_API date_dialog : public dialog {
public:
  MICROVIEW_OBJECT(date_dialog, dialog);
  ~date_dialog() override;
  date_dialog(const date_dialog &) = delete;
  date_dialog &operator=(const date_dialog &) = delete;
  date_dialog(date_dialog &&) = delete;
  date_dialog &operator=(date_dialog &&) = delete;

  explicit date_dialog(string_view title RELOCO_LIFETIMEBOUND) noexcept
      : dialog({0, 0, 26, 14}, title), picker_({3, 2}), ok_({2, 11, 10, 2}, "O~K~", commands::ok),
        cancel_({14, 11, 10, 2}, "Cancel", commands::cancel) {
    picker_.set_select_command(commands::ok);
    insert(picker_); // first: it has the focus, and Tab goes on to OK and Cancel
    insert(ok_);
    insert(cancel_);
    set_default_command(commands::ok);
  }
  [[nodiscard]] const date_picker &picker() const & noexcept RELOCO_LIFETIMEBOUND { return picker_; }

private:
  date_picker picker_;
  button ok_;
  button cancel_;
};

/** @brief The 16 basic colours as swatches, 24 by 3 cells. */
class RELOCO_POINTER MICROVIEW_API color_picker : public view {
public:
  MICROVIEW_OBJECT(color_picker, view);
  explicit color_picker(point at) noexcept : view({at.x, at.y, 24, 3}) { set_focusable(true); }

  [[nodiscard]] color value() const noexcept { return color::indexed(index_.get()); }
  /** @brief Picks @p c if it is one of the 16; otherwise leaves the choice alone and returns false. */
  bool set_value(color c) const noexcept {
    for (std::uint8_t i = 0; i < 16; ++i) {
      if (color::indexed(i) == c) {
        set_index(i);
        return true;
      }
    }
    return false;
  }
  /** @brief The command Enter or a double click sends (0: none). */
  void set_select_command(command_id c) const noexcept { select_command_.set(c); }
  /** @brief "black", "light red" and so on. */
  [[nodiscard]] static string_view name_of(std::uint8_t index) noexcept;

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;

private:
  void set_index(int i) const noexcept {
    const std::uint8_t at = reloco::checked_cast<std::uint8_t>(i).unwrap_or(index_.get());
    if (at != index_.get() && at < 16) {
      index_.set(at);
      invalidate();
    }
  }

  reloco::cell<std::uint8_t> index_{0};
  reloco::cell<command_id> select_command_{0};
};

/** @brief A modal `color_picker` with OK and Cancel. */
class RELOCO_POINTER MICROVIEW_API color_dialog : public dialog {
public:
  MICROVIEW_OBJECT(color_dialog, dialog);
  ~color_dialog() override;
  color_dialog(const color_dialog &) = delete;
  color_dialog &operator=(const color_dialog &) = delete;
  color_dialog(color_dialog &&) = delete;
  color_dialog &operator=(color_dialog &&) = delete;

  explicit color_dialog(string_view title RELOCO_LIFETIMEBOUND) noexcept
      : dialog({0, 0, 30, 9}, title), picker_({3, 2}), ok_({3, 6, 10, 2}, "O~K~", commands::ok),
        cancel_({17, 6, 10, 2}, "Cancel", commands::cancel) {
    picker_.set_select_command(commands::ok);
    insert(picker_); // first: it has the focus, and Tab goes on to OK and Cancel
    insert(ok_);
    insert(cancel_);
    set_default_command(commands::ok);
  }
  [[nodiscard]] const color_picker &picker() const & noexcept RELOCO_LIFETIMEBOUND { return picker_; }

private:
  color_picker picker_;
  button ok_;
  button cancel_;
};

/** @brief A one-line note at the bottom right of the desktop that goes after a while, or when clicked. */
class RELOCO_POINTER MICROVIEW_API toast : public view {
public:
  MICROVIEW_OBJECT(toast, view);
  explicit toast(const application &app RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : view({0, 0, 1, 1}), app_(app) {
    timer_.on_expiry([this]() noexcept { dismiss(); });
  }
  ~toast() override;
  toast(const toast &) = delete;
  toast &operator=(const toast &) = delete;
  toast(toast &&) = delete;
  toast &operator=(toast &&) = delete;

  /** @brief Shows @p text (copied) for @p ms milliseconds, replacing any note shown. */
  void show(string_view text, int ms = 3000) const noexcept;
  /** @brief Takes the note away now. */
  void dismiss() const noexcept;
  [[nodiscard]] bool shown() const noexcept { return static_cast<bool>(owner()); }
  [[nodiscard]] reloco::cell_ref<string_view> text() const noexcept RELOCO_LIFETIMEBOUND {
    return text_.borrow().map([](const auto &t) noexcept { return t.view(); });
  }

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;

private:
  const application &app_;
  reloco::ref_cell<detail::dialogs::fixed_text<120>> text_{};
  view_timer timer_{*this};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::find_replace_dialog, "microview::find_replace_dialog");
RELOCO_TYPE_ID_NAME(microview::date_picker, "microview::date_picker");
RELOCO_TYPE_ID_NAME(microview::date_dialog, "microview::date_dialog");
RELOCO_TYPE_ID_NAME(microview::color_picker, "microview::color_picker");
RELOCO_TYPE_ID_NAME(microview::color_dialog, "microview::color_dialog");
RELOCO_TYPE_ID_NAME(microview::toast, "microview::toast");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "dialogs.ipp"
#endif
