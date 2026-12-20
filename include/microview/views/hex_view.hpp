// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file hex_view.hpp
 * @brief `hex_view`: bytes as hex and as text, side by side, and edited in place.
 *
 * @code
 * reloco::array<std::uint8_t, 256> memory{};
 * microview::hex_view hex({1, 1, 76, 12}, memory);
 * hex.set_base_address(0x2000'0000); // the offsets shown start there
 * @endcode
 *
 * Each row shows its offset, then 16 bytes (8 or 4 when narrower) in hex, then as text (`.` for anything not
 * printable). The arrows move by byte and row, PgUp/PgDn by page, Home/End to the row's ends, Ctrl+Home/End to the
 * data's. In the hex column two digits overwrite a byte, high half first; Ctrl+T switches to the text column, where
 * a printable character overwrites it. Ctrl+Z undoes, Ctrl+Y redoes (the last 64 changes). Read-only views
 * (`set_read_only`) only move.
 */

#include "view.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

class RELOCO_POINTER MICROVIEW_API hex_view : public view {
public:
  MICROVIEW_OBJECT(hex_view, view);
  /** @brief Shows and edits @p data, which must outlive the view. */
  hex_view(rect bounds, reloco::span<std::uint8_t> data RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;

  ~hex_view() override;
  hex_view(const hex_view &) = delete;
  hex_view &operator=(const hex_view &) = delete;
  hex_view(hex_view &&) = delete;
  hex_view &operator=(hex_view &&) = delete;

  /** @brief Shows @p data instead (it must outlive the view); forgets the undo history. */
  void set_data(reloco::span<std::uint8_t> data RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;

  /** @brief Whether typing changes nothing. */
  void set_read_only(bool r) noexcept { read_only_ = r; }
  [[nodiscard]] bool read_only() const noexcept { return read_only_; }

  /** @brief The address the first byte is shown at. */
  void set_base_address(std::uint64_t a) noexcept {
    base_ = a;
    invalidate();
  }

  /** @brief The byte the cursor is on. */
  [[nodiscard]] std::size_t offset() const noexcept { return offset_; }

  /** @brief Moves the cursor to byte @p offset (clamped) and scrolls it into view. */
  void set_offset(std::size_t offset) noexcept;

  /** @brief Whether the cursor is in the text column (else the hex one). */
  [[nodiscard]] bool in_text() const noexcept { return in_text_; }

  /** @brief Bytes per row at the current width: 16, 8 or 4. */
  [[nodiscard]] std::size_t bytes_per_row() const noexcept;

  /** @brief Takes back the last change, or makes the last one taken back again; false if there is none. */
  bool undo() noexcept;
  bool redo() noexcept;

  void draw(canvas &c) noexcept override;
  void handle_event(event &e) noexcept override;
  void describe(description &d) noexcept override;
  [[nodiscard]] reloco::optional<point> cursor() const noexcept override;

private:
  struct change {
    std::size_t offset{0};
    std::uint8_t before{0};
    std::uint8_t after{0};
  };

  [[nodiscard]] int hex_x(std::size_t column) const noexcept;  // where byte @p column of a row starts in hex
  [[nodiscard]] int text_x(std::size_t column) const noexcept; // and in text
  [[nodiscard]] std::size_t rows() const noexcept;
  // Records the change; @p merge folds it into the last one at the same offset (a byte's second hex digit).
  void write(std::size_t offset, std::uint8_t value, bool merge = false) noexcept;
  bool handle_key(const event &e) noexcept;
  void handle_mouse(event &e) noexcept;
  void scroll_to_cursor() noexcept;

  static constexpr std::size_t history_size = 64;

  reloco::span<std::uint8_t> data_;
  reloco::array<change, history_size> history_{};
  std::uint64_t base_{0};
  std::size_t offset_{0};
  std::size_t top_{0};     // the first row shown
  std::size_t changes_{0}; // in history_: how many are kept (oldest first, from first_)
  std::size_t first_{0};   // ring start
  std::size_t undone_{0};  // of the newest, how many are taken back
  bool in_text_{false};
  bool low_nibble_{false}; // the next hex digit is the byte's low half
  bool read_only_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::hex_view, "microview::hex_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "hex_view.ipp"
#endif
