// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file list.hpp
 * @brief `scroll_bar` and `list_box`.
 *
 * A list box shows items it does not own: a span of strings by default, or anything at all when a subclass
 * overrides `count()` and `draw_item()`, so a list of a million records costs nothing until rows are drawn. Linked
 * to a scroll bar, the two follow each other: the bar's value is the current item.
 *
 * @code
 * static constexpr reloco::array<reloco::string_view, 3> fruit{{"Apple", "Banana", "Cherry"}};
 * microview::list_box list({1, 1, 20, 6}, fruit.as_span());
 * microview::scroll_bar bar({21, 1, 1, 6});
 * list.set_scroll_bar(bar);
 * window.insert(list);
 * window.insert(bar);
 * @endcode
 */

#include "../model/key_selection.hpp"
#include "model_link.hpp"
#include "view.hpp"
#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/utf.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

class scroll_bar;

/** @brief Told when the user moves a scroll bar. */
class MICROVIEW_API scroll_client {
public:
  virtual ~scroll_client();
  virtual void scrolled(scroll_bar &bar) noexcept = 0;
  /** @brief @p bar is being destroyed, or now reports to another client: forget it. */
  virtual void scroll_bar_gone(scroll_bar &bar) noexcept { (void)bar; }

protected:
  scroll_client() = default;
  scroll_client(const scroll_client &) = default;
  scroll_client &operator=(const scroll_client &) = default;
  scroll_client(scroll_client &&) = default;
  scroll_client &operator=(scroll_client &&) = default;
};

/**
 * @brief A value between `minimum()` and `maximum()`, shown as a thumb on a track with an arrow at each end:
 * vertical when taller than wide. Click an arrow for a step (held, it repeats), the track for a page, or drag the
 * thumb. Only the user's changes reach the client; `set_params` does not.
 */
class MICROVIEW_API scroll_bar : public view {
public:
  MICROVIEW_OBJECT(scroll_bar, view);
  explicit scroll_bar(rect bounds) noexcept : view(bounds) {
    repeat_.on_expiry([this]() noexcept {
      if (repeat_over_) {
        user_set(value_ + repeat_step_);
      }
      if (!repeat_.pending()) {
        (void)repeat_.start(50, true); // the pause is over: repeat quickly
      }
    });
  }
  ~scroll_bar() override;
  scroll_bar(const scroll_bar &) = delete;
  scroll_bar &operator=(const scroll_bar &) = delete;
  scroll_bar(scroll_bar &&) = delete;
  scroll_bar &operator=(scroll_bar &&) = delete;

  [[nodiscard]] bool vertical() const noexcept { return size().height >= size().width; }
  [[nodiscard]] int value() const noexcept { return value_; }
  [[nodiscard]] int minimum() const noexcept { return min_; }
  [[nodiscard]] int maximum() const noexcept { return max_; }
  [[nodiscard]] int page_step() const noexcept { return page_; }

  /** @brief Sets everything at once; @p value is clamped to the range. */
  void set_params(int value, int minimum, int maximum, int page_step = 1) noexcept;
  void set_value(int v) noexcept { set_params(v, min_, max_, page_); }

  /** @brief Who hears about the user's changes. The previous client is told it lost the bar, and so is this one when
   * the bar is destroyed, so either side may go first. */
  void set_client(scroll_client &c) noexcept {
    const reloco::optional<scroll_client &> old = client();
    RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed") {
      client_ = &c;
    }
    if (old && old.as_ptr() != &c) {
      old->scroll_bar_gone(*this);
    }
  }
  /** @brief Takes the client off; it is told it lost the bar. */
  void clear_client() noexcept {
    const reloco::optional<scroll_client &> old = client();
    client_ = nullptr;
    if (old) {
      old->scroll_bar_gone(*this);
    }
  }

  void draw(canvas &c) noexcept override;

  void handle_event(event &e) noexcept override;

private:
  [[nodiscard]] int length() const noexcept { return vertical() ? size().height : size().width; }

  // Where the thumb is along the bar; -1 when there is no room for it.
  [[nodiscard]] int thumb_at() const noexcept;

  void user_set(int v) noexcept {
    const int old = value_;
    set_value(v);
    if (value_ != old && client_) {
      client()->scrolled(*this);
    }
  }

  [[nodiscard]] reloco::optional<scroll_client &> client() const noexcept {
    RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed: "
                  "client_ is null or live") {
      return client_.as_mut();
    }
  }

  reloco::value_ptr<scroll_client> client_{};
  int value_{0};
  int min_{0};
  int max_{0};
  int page_{1};
  bool dragging_{false};
  int repeat_step_{0}; // -1 or 1 while an arrow is held
  bool repeat_over_{false};
  view_timer repeat_{*this};
};

namespace detail {

/** @brief Whether @p text starts with @p prefix, ASCII letters in either case. */
[[nodiscard]] constexpr bool starts_with_folded(string_view text, string_view prefix) noexcept {
  if (prefix.size() > text.size()) {
    return false;
  }
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (!equal_folded(text[i], prefix[i])) {
      return false;
    }
  }
  return true;
}

} // namespace detail

/**
 * @brief A column of items, one of them current. Up/Down, PgUp/PgDn, Home/End, the wheel and clicks move it; Enter
 * or a double click sends the select command, if one is set. Typing goes to the next item starting with what was
 * typed (in either case); a pause of a second, or any other key, starts afresh.
 *
 * Given storage for marks (`set_marks`), it lets several items be picked: Space or Ctrl+click toggles one, Shift with
 * a movement key or a click marks the range from where it started, a plain click marks only the item clicked, and
 * Ctrl+A marks them all.
 *
 * Given an `item_model` (`set_model`), it shows the model's top-level rows, column 0's display text, instead of its
 * items; the current item stays on the same row, by key, while rows come, go or are sorted. Marks for a model's rows
 * go in a `key_selection` (`set_selection`), by key, so they stay on their rows too; marks given as a span of
 * `bool`s (`set_marks`) belong to positions, and are for items.
 */
class RELOCO_POINTER MICROVIEW_API list_box : public view, public scroll_client, private model_client {
public:
  MICROVIEW_OBJECT(list_box, view);
  void describe(description &d) noexcept override;
  explicit list_box(rect bounds, reloco::span<const string_view> items RELOCO_LIFETIMEBOUND = {}) noexcept
      : view(bounds), items_(items) {
    set_focusable(true);
    typed_timer_.on_expiry([this]() noexcept { typed_length_ = 0; });
  }
  ~list_box() override;
  list_box(const list_box &) = delete;
  list_box &operator=(const list_box &) = delete;
  list_box(list_box &&) = delete;
  list_box &operator=(list_box &&) = delete;

  /** @brief Shows @p items instead (they must outlive the list); the current item stays if it still exists. */
  void set_items(reloco::span<const string_view> items RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    items_ = items;
    items_changed();
  }

  /**
   * @brief Shows @p model's top-level rows instead of the items; see the class comment. The model must outlive the
   * list or be destroyed first (the list then shows no rows).
   */
  // the list and the model unlink each other when either goes.
  void set_model(item_model &model) noexcept;

  /** @brief Stops showing a model: the items again. */
  void clear_model() noexcept;

  /** @brief The model shown; none when it shows none. */
  [[nodiscard]] reloco::optional<item_model &> model() const noexcept { return link_.model(); }

  /** @brief Call after the number of items changed, for a subclass overriding `count()`. */
  void items_changed() noexcept {
    set_current(current_);
    sync_bar();
    invalidate();
  }

  /** @brief The items it shows without a model. */
  [[nodiscard]] reloco::span<const string_view> items() const noexcept { return items_; }
  [[nodiscard]] reloco::optional<scroll_bar &> attached_scroll_bar() const noexcept {
    RELOCO_UNSAFE("the view and its bar unlink each other when either is destroyed: bar_ is null or live") {
      return bar_.as_mut();
    }
  }
  [[nodiscard]] std::size_t current() const noexcept { return current_; }
  /** @brief Makes item @p i (clamped) current and scrolls it into view. */
  void set_current(std::size_t i) noexcept;
  /** @brief The first item shown. */
  [[nodiscard]] std::size_t top() const noexcept { return top_; }

  /** @brief Follows @p bar and moves it along, until either of them is destroyed. */
  // the list and the bar unlink each other when either is destroyed.
  void set_scroll_bar(scroll_bar &bar) noexcept {
    if (const reloco::optional<scroll_bar &> old = attached_scroll_bar(); old && old.as_ptr() != &bar) {
      bar_ = nullptr;
      old->clear_client();
    }
    RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed") {
      bar_ = &bar;
    }
    bar.set_client(*this);
    sync_bar();
  }

  void scroll_bar_gone(scroll_bar &bar) noexcept override;

  /** @brief The command Enter or a double click sends (0: none). */
  void set_select_command(command_id c) noexcept { select_command_ = c; }

  /**
   * @brief Turns on multiple selection, with a mark per item in @p marks (one per item, the caller's: it must
   * outlive the list); an empty span turns it off. Items past the end of @p marks cannot be marked.
   */
  void set_marks(reloco::span<bool> marks RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    marks_ = marks;
    selection_.reset();
    anchor_ = current_;
    invalidate();
  }

  /**
   * @brief Turns on multiple selection of a model's rows, kept by key in @p selection (the caller's: it must outlive
   * the list, or be cleared with `clear_selection`); it replaces any marks.
   */
  void set_selection(key_selection &selection RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    selection_ = selection;
    marks_ = {};
    anchor_ = current_;
    invalidate();
  }
  /** @brief Turns multiple selection off (marks or a selection). */
  void clear_selection() noexcept {
    selection_.reset();
    marks_ = {};
    invalidate();
  }

  [[nodiscard]] bool multiple_selection() const noexcept { return !marks_.empty() || (selection_ && link_.model()); }
  [[nodiscard]] bool marked(std::size_t i) const noexcept;
  void set_marked(std::size_t i, bool m) noexcept;
  /** @brief Marks items @p from to @p to (in either order), and with @p only, unmarks the rest. */
  void mark_range(std::size_t from, std::size_t to, bool only = true) noexcept;

  /** @brief The number of items (the model's rows, given one). */
  [[nodiscard]] virtual std::size_t count() const noexcept;

  /**
   * @brief The text of item @p index, which typing matches; a subclass overriding `count()` should say. A model's
   * value that is not text is written into the list's own buffer (at most 64 bytes), valid until the next call.
   */
  [[nodiscard]] virtual string_view item_text(std::size_t index) noexcept RELOCO_LIFETIMEBOUND;

  /** @brief What was typed to find an item, until the pause that forgets it. */
  [[nodiscard]] string_view typed() const & noexcept RELOCO_LIFETIMEBOUND {
    return string_view(typed_.data(), typed_length_);
  }
  string_view typed() const && = delete;

  /**
   * @brief Adds @p ch to what was typed and makes the next item starting with it current (from the current one,
   * which still matches a longer prefix); if none does, just @p ch from the next item. False if nothing matches.
   */
  bool type_ahead(char32_t ch) noexcept;

  /** @brief Draws item @p index into @p row (one line, already filled with @p st). */
  virtual void draw_item(canvas &row, std::size_t index, const style &st) noexcept;

  void draw(canvas &c) noexcept override;

  void handle_event(event &e) noexcept override;

  void scrolled(scroll_bar &bar) noexcept override { set_current(to_size(bar.value())); }

protected:
  void handle_mouse(event &e) noexcept;

  // Makes the first item from @p from on (going round) that starts with `typed()` current.
  bool find_typed(std::size_t from) noexcept;

  // Moves the current item; with @p extend (Shift) in a multiple selection, marks from the anchor to it.
  void move(std::size_t i, bool extend) noexcept;

private:
  [[nodiscard]] reloco::optional<std::size_t> model_current_row() const noexcept override;
  void model_rows_changed(reloco::optional<std::size_t> current) noexcept override;
  void model_values_changed() noexcept override;
  void model_detached() noexcept override;

  void sync_bar() noexcept {
    if (const reloco::optional<scroll_bar &> bar = attached_scroll_bar()) {
      const std::size_t n = count();
      bar->set_params(to_int(current_), 0, n > 0 ? to_int(n - 1) : 0, size().height > 1 ? size().height - 1 : 1);
    }
  }

  reloco::span<const string_view> items_;
  reloco::value_ptr<scroll_bar> bar_{};
  reloco::span<bool> marks_{};
  reloco::optional<key_selection &> selection_{};
  std::size_t current_{0};
  std::size_t top_{0};
  std::size_t anchor_{0}; // where a Shift selection started
  command_id select_command_{0};
  reloco::array<char, 32> typed_{}; // what was typed to find an item
  std::size_t typed_length_{0};
  view_timer typed_timer_{*this};
  model_link link_{*this, *this};
  // Appends what fits of @p sv to text_.
  void append_text(string_view sv) noexcept {
    for (const char c : sv) {
      if (text_length_ < text_.size()) {
        text_[text_length_++] = c;
      }
    }
  }

  reloco::array<char, 64> text_{}; // a model value that is not text, as text
  std::size_t text_length_{0};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::scroll_bar, "microview::scroll_bar");
RELOCO_TYPE_ID_NAME(microview::list_box, "microview::list_box");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "list.ipp"
#endif
