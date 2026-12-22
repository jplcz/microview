// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file autocomplete.hpp
 * @brief `autocomplete`: a list of completions under an input line that follows what is typed.
 *
 * @code
 * static reloco::array<char, 1024> found_text{};
 * static reloco::array<microview::string_view, 32> found{};
 * microview::completions storage(found_text.as_span(), found.as_span());
 * microview::autocomplete names(line, storage); // after the line: it goes first
 * names.set_source([](microview::string_view typed, microview::completions &out) noexcept {
 *   for (const microview::string_view n : known_names) {
 *     if (n.substr(0, typed.size()) == typed && !out.add(n)) {
 *       break; // full
 *     }
 *   }
 * });
 * @endcode
 *
 * Typing asks the source again and shows what it gives below the line (none: the list closes); Down or Ctrl+Space
 * opens it without typing. While it is open, Up, Down, Page Up and Page Down move in it, Enter or Tab (or a click)
 * puts the current completion in the line, as an edit Ctrl+Z takes back, and Esc closes it; every other key goes to
 * the line, whose cursor stays where it was. A completion replaces the whole text, so a source completing the last
 * word of it gives the text with that word completed.
 */

#include "controls.hpp"
#include "list.hpp"
#include "popup.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

/** @brief Completions, in storage you provide: @p text their bytes, @p entries one view each. */
class RELOCO_POINTER MICROVIEW_API completions {
public:
  completions(reloco::span<char> text RELOCO_LIFETIMEBOUND,
              reloco::span<string_view> entries RELOCO_LIFETIMEBOUND) noexcept
      : text_(text), entries_(entries) {}
  completions(const completions &) = delete;
  completions &operator=(const completions &) = delete;
  completions(completions &&) = delete;
  completions &operator=(completions &&) = delete;
  ~completions() = default;

  /** @brief Adds a copy of @p s; false (and nothing added) when the storage is full. */
  bool add(string_view s) noexcept;
  void clear() noexcept {
    count_ = 0;
    used_ = 0;
  }
  /** @brief The completions, in the order added; valid until the next `clear`. */
  [[nodiscard]] reloco::span<const string_view> entries() const noexcept {
    return reloco::span<const string_view>(entries_.data(), count_);
  }
  [[nodiscard]] bool empty() const noexcept { return count_ == 0; }

private:
  reloco::span<char> text_;
  reloco::span<string_view> entries_;
  std::size_t count_{0};
  std::size_t used_{0};
};

namespace detail {

// Stands in the completion list for the line's cursor, so it stays on screen while the list has the keys.
class RELOCO_POINTER MICROVIEW_API completion_caret final : public view {
public:
  MICROVIEW_OBJECT(completion_caret, view);
  completion_caret() noexcept : view({}) { set_focusable(true); }
  void draw(canvas &c) const noexcept override;
  [[nodiscard]] reloco::optional<point> cursor() const noexcept override;
};

} // namespace detail

/** @brief The list `autocomplete` shows: it keeps the line's cursor, and passes it the keys it does not use. */
class RELOCO_POINTER MICROVIEW_API completion_popup final : public popup {
public:
  MICROVIEW_OBJECT(completion_popup, popup);
  explicit completion_popup(autocomplete &owner RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  completion_popup(const completion_popup &) = delete;
  completion_popup &operator=(const completion_popup &) = delete;
  completion_popup(completion_popup &&) = delete;
  completion_popup &operator=(completion_popup &&) = delete;
  ~completion_popup() override = default;

  /** @brief Shows @p items (they must outlive the list), @p width wide and at most @p rows tall. */
  void configure(reloco::span<const string_view> items RELOCO_LIFETIME_CAPTURE_BY_THIS, int width, int rows) const noexcept;
  [[nodiscard]] std::size_t current() const noexcept { return list_.current(); }
  void set_current(std::size_t i) const noexcept { list_.set_current(i); }
  /** @brief The line it completes; null once the line is gone. */
  RELOCO_LT_RETURN(owner) [[nodiscard]] reloco::optional<const input_line &> line() const noexcept;

  void handle_popup_event(event &e) const noexcept override;

private:
  // The autocomplete this popup is a member of.
  [[nodiscard]] autocomplete &owner() const noexcept {
    RELOCO_UNSAFE("owner_ is the autocomplete this popup is a member of: it lives as long as the popup") {
      return *owner_;
    }
  }

  reloco::value_ptr<autocomplete> owner_ RELOCO_LT(owner);
  list_box list_;
  scroll_bar bar_;
  detail::completion_caret caret_;
};

/** @brief Completions for an input line; see the file comment. */
class RELOCO_POINTER MICROVIEW_API autocomplete {
public:
  using source = function<void(string_view text, completions &out)>;

  /** @brief Completes @p line (it must outlive this object) with completions kept in @p storage. */
  autocomplete(const input_line &line RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS,
               completions &storage RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  ~autocomplete();
  autocomplete(const autocomplete &) = delete;
  autocomplete &operator=(const autocomplete &) = delete;
  autocomplete(autocomplete &&) = delete;
  autocomplete &operator=(autocomplete &&) = delete;

  /** @brief Asked for the completions of the line's text: `f(string_view text, completions &out)`. */
  template <typename F> void set_source(F &&f) noexcept { source_ = std::forward<F>(f); }
  /** @brief How many completions show at once; 8 by default. */
  void set_rows(int rows) noexcept { rows_ = rows > 0 ? rows : 1; }
  /** @brief How long the text must be before typing opens the list; 1 by default (0: always). */
  void set_min_length(std::size_t n) noexcept { min_length_ = n; }
  /** @brief Whether typing opens the list (true), or only Down and Ctrl+Space do. */
  void set_as_you_type(bool on) noexcept { as_you_type_ = on; }

  /** @brief Asks the source and shows its completions; false when there are none (or no application). */
  bool open() noexcept;
  void close() noexcept;
  [[nodiscard]] bool is_open() const noexcept { return popup_.is_open(); }
  /** @brief The completions shown, or last asked for. */
  [[nodiscard]] reloco::span<const string_view> candidates() const noexcept { return list_.entries(); }
  /** @brief Puts completion @p i in the line. */
  void accept(std::size_t i) noexcept;
  [[nodiscard]] reloco::optional<const input_line &> line() const noexcept {
    RELOCO_UNSAFE("a line tells its autocomplete (line_gone) when it is destroyed: line_ is null or live") {
      return line_.as_mut();
    }
  }

private:
  friend class input_line;
  friend class completion_popup;

  // The line's text changed by typing: the list follows it (opens, changes, closes).
  void text_changed() noexcept;
  // Asks the source; true when it gave any.
  bool ask() noexcept;
  void line_gone() noexcept;

  reloco::value_ptr<const input_line> line_;
  completions &list_;
  source source_{};
  int rows_{8};
  std::size_t min_length_{1};
  bool as_you_type_{true};
  completion_popup popup_{*this};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::detail::completion_caret, "microview::detail::completion_caret");
RELOCO_TYPE_ID_NAME(microview::completion_popup, "microview::completion_popup");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "autocomplete.ipp"
#endif
