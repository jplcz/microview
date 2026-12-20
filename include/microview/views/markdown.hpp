// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file markdown.hpp
 * @brief `markdown_view`: Markdown text, wrapped to the view and scrolled, for help pages, READMEs and notes.
 *
 * @code
 * microview::markdown_view page({1, 1, 58, 18}, "# Help\n\nPress **F1** for help, `Esc` to close.\n\n"
 *                                               "- See [the manual](manual.md)\n");
 * microview::scroll_bar bar({59, 1, 1, 18});
 * page.set_scroll_bar(bar);
 * page.on_link([](microview::string_view url) noexcept { open_page(url); });
 * @endcode
 *
 * What it reads: `#` to `######` headings; paragraphs (lines joined, a blank line between); `-`, `*` and `+`
 * bullets and `1.` numbered items, nested by two spaces; `>` quotes; fenced code blocks (```` ``` ````, not
 * wrapped); `---`, `***` and `___` rules. Within text: `**bold**`, `__bold__`, `*italic*`, `_italic_` (not inside
 * words), `` `code` ``, `[links](url)` and backslash escapes. Nothing else (no tables, no HTML): it shows as written.
 *
 * Up, Down, Page Up, Page Down, Home, End and the wheel scroll; Tab and Shift+Tab go from link to link, and Enter or
 * a click follows one (`on_link`). The text is yours: it must outlive the view. Nothing is stored for the layout,
 * which is worked out again as it is drawn, so very long texts draw in proportion to their length.
 */

#include "list.hpp"
#include "view.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

namespace detail::md {

// What a character of laid-out Markdown is.
enum class role : std::uint8_t { text, heading1, heading, code_block, quote, rule, bullet };

struct RELOCO_POINTER glyph {
  char32_t ch{U' '};
  role kind{role::text};
  bool bold{false};
  bool italic{false};
  bool code{false};
  int link{-1}; // the link's number, counted from 0 through the text; -1 outside links
  string_view url{};
};

// Sees what a layout makes: each line's role as it starts (for a background), then its characters.
class layout_visitor {
public:
  virtual void line(int y, role kind) noexcept = 0;
  virtual void put(point at, const glyph &g) noexcept = 0;
  // Whether lines past @p y are wanted (false: the layout stops).
  [[nodiscard]] virtual bool wants(int y) const noexcept {
    (void)y;
    return true;
  }

protected:
  layout_visitor() noexcept = default;
  layout_visitor(const layout_visitor &) = default;
  layout_visitor &operator=(const layout_visitor &) = default;
  layout_visitor(layout_visitor &&) = default;
  layout_visitor &operator=(layout_visitor &&) = default;
  ~layout_visitor() = default;
};

struct layout_totals {
  int lines{0};
  int links{0};
};

// Lays @p text out @p width columns wide, telling @p v; returns the lines and links there are.
MICROVIEW_API layout_totals lay_out(string_view text, int width, layout_visitor &v) noexcept;

} // namespace detail::md

class RELOCO_POINTER MICROVIEW_API markdown_view : public view, public scroll_client {
public:
  MICROVIEW_OBJECT(markdown_view, view);
  using link_handler = function<void(string_view url)>;

  explicit markdown_view(rect bounds, string_view text RELOCO_LIFETIMEBOUND = {}) noexcept;
  ~markdown_view() override;
  markdown_view(const markdown_view &) = delete;
  markdown_view &operator=(const markdown_view &) = delete;
  markdown_view(markdown_view &&) = delete;
  markdown_view &operator=(markdown_view &&) = delete;

  /** @brief Shows @p text (it must outlive the view), from its top. */
  void set_text(string_view text RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  [[nodiscard]] string_view text() const noexcept { return text_; }

  /** @brief Called with a link's URL when it is followed. */
  template <typename F> void on_link(F &&f) noexcept { on_link_ = std::forward<F>(f); }

  /** @brief Lines the text takes at the view's width. */
  [[nodiscard]] int line_count() const noexcept { return lines_; }
  /** @brief Links in the text. */
  [[nodiscard]] int link_count() const noexcept { return links_; }
  /** @brief The line shown at the top. */
  [[nodiscard]] int top_line() const noexcept { return top_; }
  /** @brief Scrolls so that @p line is at the top (clamped: no space past the end shows). */
  void scroll_to(int line) noexcept;

  /** @brief The link Tab went to, which Enter follows; -1 for none. */
  [[nodiscard]] int current_link() const noexcept { return link_; }
  /** @brief Goes to link @p i (-1: none), scrolling it into sight. */
  void set_current_link(int i) noexcept;
  /** @brief The URL of link @p i; empty when there is none. */
  [[nodiscard]] string_view link_url(int i) const noexcept;
  /** @brief Follows link @p i: `on_link` with its URL. */
  void follow_link(int i) noexcept;

  /** @brief Follows and moves @p bar until either is destroyed. */
  // the view and its bar unlink each other when either is destroyed.
  void set_scroll_bar(scroll_bar &bar) noexcept;
  /** @brief The scroll bar it moves; null when none. */
  [[nodiscard]] reloco::optional<scroll_bar &> attached_scroll_bar() const noexcept {
    RELOCO_UNSAFE("the view and its bar unlink each other when either is destroyed: bar_ is null or live") {
      return bar_.as_mut();
    }
  }
  void scrolled(scroll_bar &bar) noexcept override;
  void scroll_bar_gone(scroll_bar &bar) noexcept override;

  void draw(canvas &c) noexcept override;
  void handle_event(event &e) noexcept override;
  void describe(description &d) noexcept override;

protected:
  void resized(extent old_size) noexcept override;

private:
  void reflow() noexcept;
  void sync_bar() noexcept;
  // The first line link @p i is on, and the link at @p p of the view; -1 when none.
  [[nodiscard]] int line_of_link(int i) const noexcept;
  [[nodiscard]] int link_at(point p) const noexcept;

  string_view text_;
  link_handler on_link_{};
  reloco::value_ptr<scroll_bar> bar_{};
  int top_{0};
  int lines_{0};
  int links_{0};
  int link_{-1};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::markdown_view, "microview::markdown_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "markdown.ipp"
#endif
