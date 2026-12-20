// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file form.hpp
 * @brief `form`: labelled fields in two aligned columns, with a validation message under a field that fails.
 *
 * @code
 * microview::form f({2, 1, 40, 8});
 * microview::form_field name_row("~N~ame"), port_row("~P~ort");
 * f.add(name_row, name_input);
 * f.add(port_row, port_input);
 * port_row.check([&port_input](microview::string_view &message) noexcept {
 *   message = port_input.text().empty() ? "Give a port" : microview::string_view{};
 * });
 * dlg.insert(f);
 * @endcode
 *
 * The labels go in the left column, as wide as the widest of them, the fields right of them, filling the rest of
 * the form, one under the other. Alt with a label's hotkey focuses its field. `validate()` (which a dialog's `ok`
 * runs) asks each field's check: those that fail show their message on a row of its own under the field, in the
 * theme's error look, and the first of them gets the focus; then the fields' own validators run. A message stays
 * until the next `validate()` or `clear_messages()`.
 */

#include "views/view.hpp"
#include "views/widgets.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/pin_list.hpp>
#include <reloco/value_ptr.hpp>

namespace microview {

class form;

/** @brief One row of a form: the label, the field it names and the field's message; it leaves its form as it goes. */
class RELOCO_POINTER form_field {
public:
  /** @brief Sets `message` to what is wrong with the field, or leaves it empty when nothing is. */
  using checker = function<void(string_view &message)>;

  /** @brief @p caption (with an optional `~` hotkey) must outlive the field. */
  explicit form_field(string_view caption) noexcept : caption_({}, caption), message_({}) {}
  form_field(const form_field &) = delete;
  form_field &operator=(const form_field &) = delete;
  form_field(form_field &&) = delete;
  form_field &operator=(form_field &&) = delete;
  ~form_field() = default;

  /** @brief Sets the check `validate()` runs; none by default. */
  template <typename F> void check(F &&f) noexcept { check_ = std::forward<F>(f); }

  /** @brief The message shown under the field (empty: none). */
  [[nodiscard]] string_view message() const noexcept { return message_.text(); }
  [[nodiscard]] reloco::optional<view &> control() const noexcept {
    RELOCO_UNSAFE("form::add captures the control by the row: it outlives the row") { return control_.as_mut(); }
  }
  [[nodiscard]] const label &caption() const & noexcept RELOCO_LIFETIMEBOUND { return caption_; }
  const label &caption() const && = delete;

private:
  friend class form;

  // The message: text in the theme's error look over the form's body.
  class RELOCO_POINTER MICROVIEW_API message_view final : public view {
  public:
    MICROVIEW_OBJECT(message_view, view);
    explicit message_view(rect bounds) noexcept : view(bounds) {}
    void set_text(string_view t) noexcept {
      text_ = t;
      invalidate();
    }
    [[nodiscard]] string_view text() const noexcept { return text_; }
    void describe(description &d) noexcept override { d.add(text_); }
    void draw(canvas &c) noexcept override;

  private:
    string_view text_{};
  };

  label caption_;
  message_view message_;
  checker check_{};
  reloco::value_ptr<view> control_{};
  reloco::pin_list_hook hook_; // on its form's rows
  int height_{1};
};

class RELOCO_POINTER MICROVIEW_API form : public group {
public:
  MICROVIEW_OBJECT(form, group);
  explicit form(rect bounds, int gap = 1) noexcept : group(bounds), gap_(gap > 0 ? gap : 0) { set_focusable(true); }

  /**
   * @brief Adds @p row with @p control (@p height rows tall) under the rows before it. Both become the form's
   * (the control a child of it); a row leaves the form as it goes.
   */
  // the control is linked into the row; the row leaves the form as it goes.
  void add(form_field &row, view &control RELOCO_LIFETIME_CAPTURE_BY(row), int height = 1) noexcept;

  /** @brief The width of the label column: the widest label's. */
  [[nodiscard]] int label_width() const noexcept {
    int w = 0;
    for (reloco::optional<form_field &> r = rows_.front(); r; r = rows_.next(*r)) {
      const int rw = hotkey_text_width(r->caption_.text());
      w = rw > w ? rw : w;
    }
    return w;
  }

  /** @brief Places the rows again: after a message or a row's height changed. */
  void relayout() noexcept;

  /** @brief Takes every message away. */
  void clear_messages() noexcept {
    for (reloco::optional<form_field &> r = rows_.front(); r; r = rows_.next(*r)) {
      r->message_.set_text({});
    }
    relayout();
  }

  /**
   * @brief Runs each row's check and shows the messages; focuses the first failing field and fails with
   * `invalid_argument`. With every check passed, the fields' own validators decide.
   */
  [[nodiscard]] result<void> validate() noexcept override;

protected:
  void resized(extent old_size) noexcept override;

private:
  reloco::pin_list<form_field, &form_field::hook_> rows_; // top to bottom
  int gap_{1};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::form, "microview::form");
RELOCO_TYPE_ID_NAME(microview::form_field::message_view, "microview::form_field::message_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "form.ipp"
#endif
