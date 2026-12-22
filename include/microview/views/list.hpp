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
  virtual void scrolled(const scroll_bar &bar) const noexcept = 0;
  /** @brief @p bar is being destroyed, or now reports to another client: forget it. */
  virtual void scroll_bar_gone(const scroll_bar &bar) const noexcept { (void)bar; }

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
      if (repeat_over_.get()) {
        user_set(value_.get() + repeat_step_.get());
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
  [[nodiscard]] int value() const noexcept { return value_.get(); }
  [[nodiscard]] int minimum() const noexcept { return min_.get(); }
  [[nodiscard]] int maximum() const noexcept { return max_.get(); }
  [[nodiscard]] int page_step() const noexcept { return page_.get(); }

  /** @brief Sets everything at once; @p value is clamped to the range. */
  void set_params(int value, int minimum, int maximum, int page_step = 1) const noexcept;
  void set_value(int v) const noexcept { set_params(v, min_.get(), max_.get(), page_.get()); }

  /** @brief Who hears about the user's changes. The previous client is told it lost the bar, and so is this one when
   * the bar is destroyed, so either side may go first. */
  void set_client(const scroll_client &c) const noexcept {
    const reloco::optional<const scroll_client &> old = client();
    RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed") {
      client_.set(&c);
    }
    if (old && old.as_ptr() != &c) {
      old->scroll_bar_gone(*this);
    }
  }
  /** @brief Takes the client off; it is told it lost the bar. */
  void clear_client() const noexcept {
    const reloco::optional<const scroll_client &> old = client();
    client_.set(nullptr);
    if (old) {
      old->scroll_bar_gone(*this);
    }
  }

  void draw(canvas &c) const noexcept override;

  void handle_event(event &e) const noexcept override;

private:
  [[nodiscard]] int length() const noexcept { return vertical() ? size().height : size().width; }

  // Where the thumb is along the bar; -1 when there is no room for it.
  [[nodiscard]] int thumb_at() const noexcept;

  void user_set(int v) const noexcept {
    const int old = value_.get();
    set_value(v);
    if (value_.get() != old && client_.get()) {
      client()->scrolled(*this);
    }
  }

  [[nodiscard]] reloco::optional<const scroll_client &> client() const noexcept {
    RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed: "
                  "client_ is null or live") {
      return client_.get().as_mut();
    }
  }

  reloco::cell<reloco::value_ptr<const scroll_client>> client_{};
  reloco::cell<int> value_{0};
  reloco::cell<int> min_{0};
  reloco::cell<int> max_{0};
  reloco::cell<int> page_{1};
  reloco::cell<bool> dragging_{false};
  reloco::cell<int> repeat_step_{0}; // -1 or 1 while an arrow is held
  reloco::cell<bool> repeat_over_{false};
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
  void describe(description &d) const noexcept override;
  explicit list_box(rect bounds, reloco::span<const string_view> items RELOCO_LIFETIMEBOUND = {}) noexcept
      : view(bounds), items_(items) {
    set_focusable(true);
    typed_timer_.on_expiry([this]() noexcept { typed_length_.set(0); });
  }
  ~list_box() override;
  list_box(const list_box &) = delete;
  list_box &operator=(const list_box &) = delete;
  list_box(list_box &&) = delete;
  list_box &operator=(list_box &&) = delete;

  /** @brief Shows @p items instead (they must outlive the list); the current item stays if it still exists. */
  void set_items(reloco::span<const string_view> items RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    items_.set(items);
    items_changed();
  }

  /**
   * @brief Shows @p model's top-level rows instead of the items; see the class comment. The model must outlive the
   * list or be destroyed first (the list then shows no rows).
   */
  // the list and the model unlink each other when either goes.
  void set_model(const item_model &model) const noexcept;

  /** @brief Stops showing a model: the items again. */
  void clear_model() const noexcept;

  /** @brief The model shown; none when it shows none. */
  [[nodiscard]] reloco::optional<const item_model &> model() const noexcept { return link_.model(); }

  /** @brief Call after the number of items changed, for a subclass overriding `count()`. */
  void items_changed() const noexcept {
    set_current(current_.get());
    sync_bar();
    invalidate();
  }

  /** @brief The items it shows without a model. */
  [[nodiscard]] reloco::span<const string_view> items() const noexcept { return items_.get(); }
  [[nodiscard]] reloco::optional<const scroll_bar &> attached_scroll_bar() const noexcept {
    RELOCO_UNSAFE("the view and its bar unlink each other when either is destroyed: bar_ is null or live") {
      return bar_.get().as_mut();
    }
  }
  [[nodiscard]] std::size_t current() const noexcept { return current_.get(); }
  /** @brief Makes item @p i (clamped) current and scrolls it into view. */
  void set_current(std::size_t i) const noexcept;
  /** @brief The first item shown. */
  [[nodiscard]] std::size_t top() const noexcept { return top_.get(); }

  /** @brief Follows @p bar and moves it along, until either of them is destroyed. */
  // the list and the bar unlink each other when either is destroyed.
  void set_scroll_bar(const scroll_bar &bar) const noexcept {
    if (const reloco::optional<const scroll_bar &> old = attached_scroll_bar(); old && old.as_ptr() != &bar) {
      bar_.set(nullptr);
      old->clear_client();
    }
    RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed") {
      bar_.set(&bar);
    }
    bar.set_client(*this);
    sync_bar();
  }

  void scroll_bar_gone(const scroll_bar &bar) const noexcept override;

  /** @brief The command Enter or a double click sends (0: none). */
  void set_select_command(command_id c) const noexcept { select_command_.set(c); }

  /**
   * @brief Turns on multiple selection, with a mark per item in @p marks (one per item, the caller's: it must
   * outlive the list); an empty span turns it off. Items past the end of @p marks cannot be marked.
   */
  void set_marks(reloco::span<bool> marks RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    marks_.set(marks);
    selection_.set(reloco::nullopt);
    anchor_.set(current_.get());
    invalidate();
  }

  /**
   * @brief Turns on multiple selection of a model's rows, kept by key in @p selection (the caller's: it must outlive
   * the list, or be cleared with `clear_selection`); it replaces any marks.
   */
  void set_selection(key_selection &selection RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    selection_.set(selection);
    marks_.set({});
    anchor_.set(current_.get());
    invalidate();
  }
  /** @brief Turns multiple selection off (marks or a selection). */
  void clear_selection() const noexcept {
    selection_.set(reloco::nullopt);
    marks_.set({});
    invalidate();
  }

  [[nodiscard]] bool multiple_selection() const noexcept { return !marks_.get().empty() || (selection_.get() && link_.model()); }
  [[nodiscard]] bool marked(std::size_t i) const noexcept;
  void set_marked(std::size_t i, bool m) const noexcept;
  /** @brief Marks items @p from to @p to (in either order), and with @p only, unmarks the rest. */
  void mark_range(std::size_t from, std::size_t to, bool only = true) const noexcept;

  /** @brief The number of items (the model's rows, given one). */
  [[nodiscard]] virtual std::size_t count() const noexcept;

  /**
   * @brief The text of item @p index, which typing matches; a subclass overriding `count()` should say. A model's
   * value that is not text is written into the list's own buffer (at most 64 bytes), valid until the next call.
   */
  [[nodiscard]] virtual reloco::cell_ref<string_view> item_text(std::size_t index) const noexcept RELOCO_LIFETIMEBOUND;

  /** @brief What was typed to find an item, until the pause that forgets it. */
  [[nodiscard]] reloco::cell_ref<string_view> typed() const & noexcept RELOCO_LIFETIMEBOUND {
    const std::size_t n = typed_length_.get();
    return typed_.borrow().map([n](const reloco::array<char, 32> &t) noexcept { return string_view(t.data(), n); });
  }
  reloco::cell_ref<string_view> typed() const && = delete;

  /**
   * @brief Adds @p ch to what was typed and makes the next item starting with it current (from the current one,
   * which still matches a longer prefix); if none does, just @p ch from the next item. False if nothing matches.
   */
  bool type_ahead(char32_t ch) const noexcept;

  /** @brief Draws item @p index into @p row (one line, already filled with @p st). */
  virtual void draw_item(canvas &row, std::size_t index, const style &st) const noexcept;

  void draw(canvas &c) const noexcept override;

  void handle_event(event &e) const noexcept override;

  void scrolled(const scroll_bar &bar) const noexcept override { set_current(to_size(bar.value())); }

protected:
  void handle_mouse(event &e) const noexcept;

  // Makes the first item from @p from on (going round) that starts with `typed()` current.
  bool find_typed(std::size_t from) const noexcept;

  // Moves the current item; with @p extend (Shift) in a multiple selection, marks from the anchor to it.
  void move(std::size_t i, bool extend) const noexcept;

private:
  [[nodiscard]] reloco::optional<std::size_t> model_current_row() const noexcept override;
  void model_rows_changed(reloco::optional<std::size_t> current) const noexcept override;
  void model_values_changed() const noexcept override;
  void model_detached() const noexcept override;

  void sync_bar() const noexcept {
    if (const reloco::optional<const scroll_bar &> bar = attached_scroll_bar()) {
      const std::size_t n = count();
      bar->set_params(to_int(current_.get()), 0, n > 0 ? to_int(n - 1) : 0, size().height > 1 ? size().height - 1 : 1);
    }
  }

  reloco::cell<reloco::span<const string_view>> items_{};
  reloco::cell<reloco::value_ptr<const scroll_bar>> bar_{};
  reloco::cell<reloco::span<bool>> marks_{};
  reloco::cell<reloco::optional<key_selection &>> selection_{};
  reloco::cell<std::size_t> current_{0};
  reloco::cell<std::size_t> top_{0};
  reloco::cell<std::size_t> anchor_{0}; // where a Shift selection started
  reloco::cell<command_id> select_command_{0};
  reloco::ref_cell<reloco::array<char, 32>> typed_{}; // what was typed to find an item
  reloco::cell<std::size_t> typed_length_{0};
  view_timer typed_timer_{*this};
  model_link link_{*this, *this};
  // A model value that is not text, as text.
  struct scratch {
    reloco::array<char, 64> bytes{};
    std::size_t size = 0;
    // Appends what fits of @p sv.
    void append(string_view sv) noexcept {
      for (const char c : sv) {
        if (size < bytes.size()) {
          bytes[size++] = c;
        }
      }
    }
  };
  reloco::ref_cell<scratch> text_{};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::scroll_bar, "microview::scroll_bar");
RELOCO_TYPE_ID_NAME(microview::list_box, "microview::list_box");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "list.ipp"
#endif
