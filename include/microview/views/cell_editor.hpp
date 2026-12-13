// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file cell_editor.hpp
 * @brief `cell_editor`: a one-line editor that pops up over a cell, as a table edits a model's cell.
 *
 * It is a popup holding an `input_line` over its own buffer (`capacity` bytes), so it takes the keys while it is open,
 * cut, copy and paste work, and a press outside it or Esc ends it without a change. Enter (or Tab) ends it with
 * `commands::ok`; the handler given to `open` then reads `text()`.
 */

#include "controls.hpp"
#include "popup.hpp"

#include <reloco/array.hpp>

#include <cstddef>

namespace microview {

/** @brief A one-line editor popping up over a cell; see the file comment. */
class RELOCO_POINTER MICROVIEW_API cell_editor final : public popup {
public:
  MICROVIEW_OBJECT(cell_editor, popup);
  /** @brief The most bytes of text it edits. */
  static constexpr std::size_t capacity = 256;

  cell_editor() noexcept;
  cell_editor(const cell_editor &) = delete;
  cell_editor &operator=(const cell_editor &) = delete;
  cell_editor(cell_editor &&) = delete;
  cell_editor &operator=(cell_editor &&) = delete;
  ~cell_editor() override;

  /**
   * @brief Pops up over @p cell (in @p from's coordinates) holding @p text, all selected; @p done gets
   * `commands::ok` or 0. False (and no call) outside an application or while it is open already.
   */
  bool open(view &from, rect cell, string_view text, end_handler done) noexcept;

  /** @brief Takes it off the screen, if it is open, without calling its handler. */
  void close() noexcept;

  /** @brief The text (valid until it is edited or opened again). */
  [[nodiscard]] string_view text() const noexcept { return line_.text(); }

  void handle_popup_event(event &e) noexcept override;

private:
  reloco::array<char, capacity> buffer_{};
  input_line line_;
  reloco::value_ptr<view_host> host_{}; // the one it is open in
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::cell_editor, "microview::cell_editor");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "cell_editor.ipp"
#endif
