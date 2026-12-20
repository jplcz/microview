// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file widgets.hpp
 * @brief Simple views: `label`, `static_text`, `desktop` and `status_line`.
 */

#include "../key_bindings.hpp"
#include "view.hpp"

#include <utility>

namespace microview {

/**
 * @brief One line of text. The text must outlive the label. Linked to a control (`set_link`), the label's `~`
 * hotkey or a click on it focuses the control, as `"~N~ame:"` beside an input line.
 */
class RELOCO_POINTER MICROVIEW_API label : public view {
public:
  MICROVIEW_OBJECT(label, view);
  void describe(description &d) noexcept override { d.add(text_); }
  [[nodiscard]] reloco::optional<view &> names() const noexcept override { return link_.get(); }
  label(rect bounds, string_view text RELOCO_LIFETIMEBOUND) noexcept
      : view(bounds), text_(text), hotkey_(hotkey_of(text)) {}

  /** @brief The control (in the same group) the label names; the link clears itself when the control goes. */
  void set_link(view &v) noexcept { link_.set(v); }

  void set_text(string_view t RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    text_ = t;
    hotkey_ = hotkey_of(t);
    invalidate();
  }
  [[nodiscard]] string_view text() const noexcept { return text_; }

  void draw(canvas &c) noexcept override;

  void handle_event(event &e) noexcept override;

  void handle_hotkey(event &e) noexcept override;

private:
  void focus_link() noexcept {
    const reloco::optional<view &> v = link_.get();
    if (const auto o = v ? v->owner() : reloco::nullopt) {
      o->focus(*v);
    }
  }

  string_view text_;
  view_link link_;
  char32_t hotkey_{0};
};

/** @brief Text over several lines, wrapped at spaces and at `'\n'`. The text must outlive the view. */
class RELOCO_POINTER MICROVIEW_API static_text : public view {
public:
  MICROVIEW_OBJECT(static_text, view);
  void describe(description &d) noexcept override { d.add(text_); }
  static_text(rect bounds, string_view text RELOCO_LIFETIMEBOUND) noexcept : view(bounds), text_(text) {}

  void set_text(string_view t RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    text_ = t;
    invalidate();
  }
  [[nodiscard]] string_view text() const noexcept { return text_; }

  void draw(canvas &c) noexcept override;

private:
  string_view text_;
};

/** @brief The background the windows sit on. */
class MICROVIEW_API desktop : public group {
public:
  MICROVIEW_OBJECT(desktop, group);
  ~desktop() override;
  desktop(const desktop &) = delete;
  desktop &operator=(const desktop &) = delete;
  desktop(desktop &&) = delete;
  desktop &operator=(desktop &&) = delete;

  explicit desktop(rect bounds) noexcept : group(bounds) { set_raises_focused(true); }

protected:
  void draw_background(canvas &c) noexcept override { c.fill(c.bounds(), U'░', c.colors().desktop); }
};

/**
 * @brief The bottom line: key hints such as `"~Alt+X~ Exit  ~F10~ Menu"` (each `~` key in the hotkey style), then a
 * hint about the focused view. A click on a key hint presses its key; the hint under the mouse pointer shows in the
 * `hover` style. The text must outlive the view.
 */
class RELOCO_POINTER MICROVIEW_API status_line : public view {
public:
  MICROVIEW_OBJECT(status_line, view);
  status_line(rect bounds, string_view text RELOCO_LIFETIMEBOUND) noexcept : view(bounds), text_(text) {}

  void set_text(string_view t RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    text_ = t;
    invalidate();
  }
  /** @brief A hint about the focused view, shown after the key hints (help.hpp sets it); empty for none. */
  void set_hint(string_view h RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    if (h.data() != hint_.data() || h.size() != hint_.size()) {
      hint_ = h;
      invalidate();
    }
  }
  [[nodiscard]] string_view text() const noexcept { return text_; }
  [[nodiscard]] string_view hint() const noexcept { return hint_; }

  void draw(canvas &c) noexcept override;

  /**
   * @brief A click on a key hint (`"~F10~ Menu"`: the key or its words) presses that key: the event becomes the key
   * (`key_event_of`), and the application sends it on as if typed. In `"~Ctrl+PgUp/PgDn~"` each half is its own key.
   */
  void handle_event(event &e) noexcept override;

  /** @brief The key of the hint at column @p x, if any. */
  [[nodiscard]] reloco::optional<event> key_at(int x) const noexcept;

  /** @brief The columns [first, second) of the key hint at column @p x, from its key to its last word; none if none. */
  [[nodiscard]] reloco::optional<std::pair<int, int>> hint_at(int x) const noexcept;

  /** @brief Where the mouse pointer is on the line (its column), or -1 when it is elsewhere: shows that hint hovered.
   */
  void set_pointer(int x) noexcept;

private:
  string_view text_;
  string_view hint_{};
  int pointer_{-1};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::label, "microview::label");
RELOCO_TYPE_ID_NAME(microview::static_text, "microview::static_text");
RELOCO_TYPE_ID_NAME(microview::desktop, "microview::desktop");
RELOCO_TYPE_ID_NAME(microview::status_line, "microview::status_line");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "widgets.ipp"
#endif
