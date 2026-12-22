// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file help.hpp
 * @brief Context help: topics with links between them, F1 to show the focused view's, and a hint for it on the
 * status line.
 *
 * @code
 * enum : std::uint32_t { contents = 1, editing, files };
 * static constexpr microview::help_topic topics[] = {
 *     {contents, "Contents", "", "Welcome. See {Editing:2} and {Files:3}."},
 *     {editing, "Editing", "Type to edit; Ctrl+Z undoes", "Ctrl+Z undoes, Ctrl+Y redoes.\n\nBack to {Contents:1}."},
 *     {files, "Files", "Pick a file", "Enter opens the file."},
 * };
 * microview::help_system help(app, topics); // registers itself with the application
 * editor.set_help_context(editing);          // F1 in the editor shows "Editing"
 * @endcode
 *
 * Views carry a topic number (`view::set_help_context`); a view without one uses its owner's. F1 (bound to
 * `commands::help` in `default_key_bindings`) shows the focused view's topic in a modal help window, or the first
 * topic when there is none. While a view has the focus, the status line shows its topic's hint.
 *
 * Topic text is wrapped to the window. `{label:number}` is a link to another topic; a line break starts a new line
 * and an empty line a paragraph. In the help window, Tab and Shift+Tab pick a link, Enter or a click follows it,
 * Backspace or Alt+Left goes back, the arrows and PgUp/PgDn scroll, and Esc closes it.
 */

#include "application.hpp"
#include "views/dialog.hpp"
#include "views/view.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/span.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

/** @brief One help topic: its number (not 0), title, status-line hint and text. */
struct RELOCO_POINTER help_topic {
  std::uint32_t id{0};
  string_view title{};
  string_view hint{};
  string_view text{};
};

namespace detail::help {

/** @brief A piece of laid-out topic text: a word or a link at a row and column. */
struct RELOCO_POINTER run {
  int x{0};
  int y{0};
  string_view text{};
  bool link{false};
  std::uint32_t target{0};
  std::size_t link_index{0};
};

/**
 * @brief Lays @p text out @p width columns wide, calling `f(const run &)` for each word and link in order. Returns
 * the number of rows.
 */
// Where the next word goes, and whether a space comes before it.
struct pen {
  int x{0};
  int y{0};
  bool space{false};
};

// Puts @p r, @p w columns wide, at @p at (or at the start of the next row when it does not fit), and moves past it.
template <typename F> void place(pen &at, int width, F &f, run r, int w) noexcept {
  const int gap = at.x > 0 && at.space ? 1 : 0;
  if (at.x > 0 && at.x + gap + w > width) {
    ++at.y;
    at.x = 0;
  } else {
    at.x += gap;
  }
  r.x = at.x;
  r.y = at.y;
  f(static_cast<const run &>(r));
  at.x += w;
  at.space = false;
}

template <typename F> int lay_out(string_view text, int width, F &&f) noexcept {
  pen at;
  std::size_t links = 0;
  std::size_t i = 0;
  while (i < text.size()) {
    const char c = text[i];
    if (c == '\n') {
      ++at.y;
      at.x = 0;
      at.space = false;
      ++i;
    } else if (c == ' ' || c == '\t') {
      at.space = true;
      ++i;
    } else if (c == '{') {
      const std::size_t close = text.find('}', i);
      const std::size_t colon = text.find(':', i);
      if (close == string_view::npos || colon == string_view::npos || colon > close) {
        place(at, width, f, run{0, 0, text.substr(i, 1), false, 0, 0}, 1); // not a link: just the brace
        ++i;
        continue;
      }
      std::uint32_t target = 0;
      for (std::size_t k = colon + 1; k < close; ++k) {
        if (text[k] >= '0' && text[k] <= '9') {
          target = target * 10U + (std::uint32_t{static_cast<unsigned char>(text[k])} - std::uint32_t{'0'});
        }
      }
      const string_view label = text.substr(i + 1, colon - i - 1);
      place(at, width, f, run{0, 0, label, true, target, links++}, text_width(label));
      i = close + 1;
    } else {
      std::size_t end = i;
      while (end < text.size() && text[end] != ' ' && text[end] != '\t' && text[end] != '\n' && text[end] != '{') {
        ++end;
      }
      const string_view word = text.substr(i, end - i);
      place(at, width, f, run{0, 0, word, false, 0, 0}, text_width(word));
      i = end;
    }
  }
  return at.y + 1;
}

} // namespace detail::help

/** @brief Shows help topics, with their links; the view inside `help_system`'s window. */
class RELOCO_POINTER MICROVIEW_API help_viewer : public view {
public:
  MICROVIEW_OBJECT(help_viewer, view);
  help_viewer(rect bounds,
              reloco::span<const help_topic> topics RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : view(bounds), topics_(topics) {
    set_focusable(true);
  }

  /** @brief The topic numbered @p id, or the first one when there is none such; none if there are no topics. */
  RELOCO_LT_RETURN(topics) [[nodiscard]] reloco::optional<const help_topic &> find(std::uint32_t id) const noexcept {
    for (const help_topic &t : topics_) {
      if (t.id == id) {
        return t;
      }
    }
    return topics_.empty() ? reloco::nullopt : reloco::optional<const help_topic &>(topics_[0]);
  }

  /** @brief Shows topic @p id, remembering the one shown before for `back`. */
  void show(std::uint32_t id) const noexcept;
  /** @brief Goes back to the topic shown before; false if there is none. */
  bool back() const noexcept {
    if (depth_.get() == 0) {
      return false;
    }
    depth_.set(depth_.get() - 1);
    open(history_[depth_.get()].get());
    return true;
  }
  /** @brief Called with the topic's number whenever another topic is shown. */
  template <typename F> void on_topic(F &&f) const noexcept { on_topic_.set(std::forward<F>(f)); }

  /** @brief Forgets the topics shown before. */
  void clear_history() const noexcept { depth_.set(0); }

  [[nodiscard]] std::uint32_t current() const noexcept { return current_.get(); }
  [[nodiscard]] std::size_t selected_link() const noexcept { return link_.get(); }
  [[nodiscard]] std::size_t link_count() const noexcept {
    std::size_t n = 0;
    lay_out([&n](const detail::help::run &r) noexcept { n += r.link ? 1U : 0U; });
    return n;
  }
  [[nodiscard]] int top() const noexcept { return top_.get(); }

  void draw(canvas &c) const noexcept override;

  void handle_event(event &e) const noexcept override;

private:
  [[nodiscard]] string_view text() const noexcept {
    const reloco::optional<const help_topic &> t = find(current_.get());
    return t ? t->text : string_view("No help is available.");
  }
  // The text laid out inside a one-column margin on each side.
  template <typename F> int lay_out(F &&f) const noexcept {
    const int width = size().width > 2 ? size().width - 2 : 1;
    return detail::help::lay_out(text(), width, std::forward<F>(f));
  }
  [[nodiscard]] int rows() const noexcept {
    return lay_out([](const detail::help::run &) noexcept {});
  }

  void open(std::uint32_t id) const noexcept;

  void scroll_to(int top) const noexcept {
    const int last = rows() - size().height;
    top = top > last ? last : top;
    top = top < 0 ? 0 : top;
    if (top != top_.get()) {
      top_.set(top);
      invalidate();
    }
  }

  void select_link(std::size_t i) const noexcept;

  void follow(std::size_t i) const noexcept;

  void handle_mouse(event &e) const noexcept;

  reloco::span<const help_topic> topics_ RELOCO_LT(topics);
  reloco::cell<function<void(std::uint32_t)>> on_topic_{};
  reloco::array<reloco::cell<std::uint32_t>, 16> history_{};
  reloco::cell<std::size_t> depth_{0};
  reloco::cell<std::uint32_t> current_{0};
  reloco::cell<std::size_t> link_{0};
  reloco::cell<int> top_{0};
  reloco::cell<bool> shown_{false};
};

/**
 * @brief Help for an application: the topics, a modal window to show them, and the status-line hints. It registers
 * itself with @p app, and takes itself off again when destroyed.
 */
class RELOCO_POINTER MICROVIEW_API help_system final : public help_provider {
public:
  help_system(const application &app RELOCO_LIFETIMEBOUND,
              reloco::span<const help_topic> topics RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS,
              extent size = {60, 18}) noexcept
      : app_(app), window_({0, 0, size.width, size.height}, "Help"),
        viewer_({1, 1, size.width - 2, size.height - 2}, topics), topics_(topics) {
    viewer_.set_anchors(anchor::all);
    viewer_.on_topic([this](std::uint32_t id) noexcept {
      const reloco::optional<const help_topic &> t = viewer_.find(id);
      window_.set_title(t ? t->title : string_view("Help"));
    });
    window_.insert(viewer_);
    app.set_help(*this);
  }
  ~help_system() override;
  help_system(const help_system &) = delete;
  help_system &operator=(const help_system &) = delete;
  help_system(help_system &&) = delete;
  help_system &operator=(help_system &&) = delete;

  void show_help(std::uint32_t topic) const noexcept override;

  RELOCO_LT_RETURN(topics) [[nodiscard]] string_view hint(std::uint32_t topic) const noexcept override;

  [[nodiscard]] const dialog &window() const & noexcept RELOCO_LIFETIMEBOUND { return window_; }
  const dialog &window() const && = delete;
  [[nodiscard]] const help_viewer &viewer() const & noexcept RELOCO_LIFETIMEBOUND { return viewer_; }
  const help_viewer &viewer() const && = delete;

private:
  const application &app_;
  dialog window_;
  help_viewer viewer_;
  reloco::span<const help_topic> topics_ RELOCO_LT(topics);
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::help_viewer, "microview::help_viewer");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "help.ipp"
#endif
