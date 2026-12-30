// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file text_buffer.hpp
 * @brief `text_buffer`: UTF-8 text in storage the caller provides, or that grows through an allocator, as the input
 * line and the editor keep it; and the context menu they share.
 */

#include "../config.hpp"
#include "../event.hpp"
#include "../key_bindings.hpp"
#include "menu.hpp"

#include <reloco/allocator.hpp>
#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/utf.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/**
 * @brief UTF-8 text, in one of two kinds of storage:
 * - a span the caller provides: it never allocates, so it holds at most `capacity()` bytes;
 * - growing from an allocator, doubling as needed, up to a limit. It never shrinks, so text that fitted once (as undo
 *   restores) fits again.
 */
class RELOCO_OWNER MICROVIEW_API text_buffer {
public:
  explicit text_buffer(reloco::span<char> storage RELOCO_LIFETIMEBOUND) noexcept : given_(storage) {}
  /** @brief Growing storage from @p alloc, at most @p limit bytes; nothing is allocated until text comes. */
  explicit text_buffer(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND, std::size_t limit = SIZE_MAX) noexcept
      : owned_(alloc), limit_(limit), growable_(true) {}

  /** @brief The text, valid until the next change. */
  [[nodiscard]] string_view text() const & noexcept RELOCO_LIFETIMEBOUND {
    return string_view(reloco::span<const char>(storage()).first(length_));
  }
  string_view text() const && = delete;
  [[nodiscard]] std::size_t size() const noexcept { return length_; }
  /** @brief The bytes it holds without allocating. */
  [[nodiscard]] std::size_t capacity() const noexcept { return storage().size(); }
  [[nodiscard]] bool empty() const noexcept { return length_ == 0; }
  [[nodiscard]] bool growable() const noexcept { return growable_; }

  /** @brief Makes room for @p n bytes in all, growing if it can; false if it cannot. */
  [[nodiscard]] bool reserve(std::size_t n) noexcept;

  /** @brief Inserts @p s at byte @p at; false (and no change) when it does not fit. */
  [[nodiscard]] bool insert(std::size_t at, string_view s) noexcept;

  /** @brief Removes the bytes from @p from to @p to. */
  void erase(std::size_t from, std::size_t to) noexcept;

  /** @brief Replaces the whole text; false (and no change) when it does not fit. */
  [[nodiscard]] bool assign(string_view s) noexcept {
    if (!reserve(s.size())) {
      return false;
    }
    length_ = 0;
    return insert(0, s);
  }

  /** @brief The start of the character before byte @p at (0 at the start). */
  [[nodiscard]] std::size_t previous(std::size_t at) const noexcept {
    if (at == 0) {
      return 0;
    }
    do {
      --at;
    } while (at > 0 && (static_cast<unsigned char>(storage()[at]) & 0xC0U) == 0x80U);
    return at;
  }

  /** @brief The start of the character after the one at byte @p at (`size()` at the end). */
  [[nodiscard]] std::size_t next(std::size_t at) const noexcept {
    if (at >= length_) {
      return length_;
    }
    const std::size_t n = reloco::decode_utf8(text(), at).length;
    return at + (n > 0 ? n : 1);
  }

  /** @brief The start of the word before byte @p at. */
  [[nodiscard]] std::size_t word_left(std::size_t at) const noexcept {
    while (at > 0 && !is_word(storage()[at - 1])) {
      --at;
    }
    while (at > 0 && is_word(storage()[at - 1])) {
      --at;
    }
    return at;
  }

  /** @brief The start of the next word after byte @p at. */
  [[nodiscard]] std::size_t word_right(std::size_t at) const noexcept {
    while (at < length_ && is_word(storage()[at])) {
      ++at;
    }
    while (at < length_ && !is_word(storage()[at])) {
      ++at;
    }
    return at;
  }

  /** @brief Whether byte @p ch belongs to a word: letters, digits, `_` and every byte of a non-ASCII character. */
  [[nodiscard]] static bool is_word(char ch) noexcept {
    const auto c = static_cast<unsigned char>(ch);
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80U;
  }

private:
  // The storage: the caller's span, or (growable) owned_; storage() picks.
  [[nodiscard]] reloco::span<char> storage() & noexcept RELOCO_LIFETIMEBOUND {
    return growable_ ? reloco::span<char>(owned_) : given_;
  }
  [[nodiscard]] reloco::span<const char> storage() const & noexcept RELOCO_LIFETIMEBOUND {
    return growable_ ? reloco::span<const char>(owned_) : reloco::span<const char>(given_);
  }

  reloco::vector<char> owned_{}; // growable storage
  reloco::span<char> given_{};   // the caller's storage
  std::size_t length_{0};
  std::size_t limit_{0};
  bool growable_{false};
};

/** @brief How an edit may join the one before it in an `edit_history`, so one undo takes back the whole run. */
enum class edit_kind : std::uint8_t {
  other,    ///< Never joins: a paste, a cut, a line break.
  typing,   ///< Typed characters join while they continue the last insertion, word by word.
  deleting, ///< Backspace and Delete join while they continue the last deletion.
  attach,   ///< Always joins an insertion it continues (the literals a validator adds after typing).
};

/**
 * @brief Undo and redo for text edits, kept in storage the caller provides (it never allocates), or growing from an
 * allocator up to a limit. Either way, the oldest steps make way when the history is full.
 *
 * Each edit is a record: where it happened, the bytes it removed and the bytes it inserted, and where the cursor and
 * the selection's anchor were before it. When the storage is full the oldest records go; an edit bigger than the
 * whole storage clears the history. Recording after an undo drops what could have been redone.
 */
class RELOCO_OWNER MICROVIEW_API edit_history {
public:
  /** @brief One edit to apply, as `undo` and `redo` give it; its views point into the storage until the next change. */
  struct RELOCO_POINTER change {
    std::size_t at{0};      ///< The byte offset of the edit.
    string_view removed{};  ///< For `undo`: the bytes to put back; for `redo`: the bytes to remove again.
    string_view inserted{}; ///< For `undo`: the bytes to remove; for `redo`: the bytes to insert again.
    std::size_t cursor{0};  ///< For `undo`: the cursor before the edit.
    std::size_t anchor{0};  ///< For `undo`: the selection's anchor before the edit.
  };

  edit_history() noexcept = default;
  edit_history(const edit_history &) = delete;
  edit_history &operator=(const edit_history &) = delete;
  edit_history(edit_history &&) = delete;
  edit_history &operator=(edit_history &&) = delete;
  ~edit_history() = default;

  /** @brief Keeps the history in @p storage (it must outlive this object); empty storage turns undo off. */
  void set_storage(reloco::span<char> storage RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    given_ = storage;
    growable_ = false;
    clear();
  }
  /**
   * @brief Keeps the history in memory from @p alloc, growing as edits come, at most @p limit bytes; nothing is
   * allocated until the first edit.
   */
  void set_allocator(reloco::allocator_ref alloc RELOCO_LIFETIME_CAPTURE_BY_THIS,
                     std::size_t limit = std::size_t{1} << 20U) noexcept {
    given_ = {};
    owned_ = reloco::vector<char>(alloc);
    limit_ = limit;
    growable_ = limit > 0;
    clear();
  }
  /** @brief The bytes the history holds now. */
  [[nodiscard]] std::size_t capacity() const noexcept { return storage().size(); }
  void clear() noexcept {
    used_ = 0;
    undo_end_ = 0;
    sealed_ = true;
  }
  [[nodiscard]] bool enabled() const noexcept { return growable_ || !storage().empty(); }
  [[nodiscard]] bool can_undo() const noexcept { return undo_end_ > 0; }
  [[nodiscard]] bool can_redo() const noexcept { return undo_end_ < used_; }
  /** @brief The next edit starts a step of its own (the cursor moved, the view lost the focus, ...). */
  void seal() noexcept { sealed_ = true; }

  /**
   * @brief Records that @p removed at byte @p at is being replaced by @p inserted, with the cursor at @p cursor and
   * the anchor at @p anchor before the edit. Call it before changing the text: @p removed is read now.
   */
  void record(std::size_t at, string_view removed, string_view inserted, std::size_t cursor, std::size_t anchor,
              edit_kind kind) noexcept;
  /** @brief Steps back: @p out says what to undo (remove `inserted` at `at`, put `removed` back). False if none. */
  bool undo(change &out) noexcept;
  /** @brief Steps forward again: @p out says what to redo (remove `removed` at `at`, insert `inserted`). */
  bool redo(change &out) noexcept;

private:
  static constexpr std::size_t header_size = 21; // at, removed, inserted, cursor, anchor (4 bytes each), kind
  static constexpr std::size_t trailer_size = 4; // the record's whole size, to walk back from the end

  [[nodiscard]] std::uint32_t get(std::size_t at) const noexcept;
  void put(std::size_t at, std::size_t value) noexcept;
  [[nodiscard]] change read(std::size_t start) const & noexcept RELOCO_LIFETIMEBOUND;
  change read(std::size_t start) const && = delete;
  [[nodiscard]] std::size_t size_at(std::size_t start) const noexcept {
    return header_size + get(start + 4) + get(start + 8) + trailer_size;
  }
  void drop_oldest() noexcept;
  bool try_merge(std::size_t at, string_view removed, string_view inserted, edit_kind kind) noexcept;
  bool grow(std::size_t &start, std::size_t offset, string_view bytes) noexcept;
  // Grows the storage, if it may, so that @p n more bytes fit after `used_`; false if they still do not.
  bool make_room(std::size_t n) noexcept;
  [[nodiscard]] std::size_t capacity_limit() const noexcept { return growable_ ? limit_ : storage().size(); }

  // The storage: the caller's span, or (growable) owned_; storage() picks.
  [[nodiscard]] reloco::span<char> storage() & noexcept RELOCO_LIFETIMEBOUND {
    return growable_ ? reloco::span<char>(owned_) : given_;
  }
  [[nodiscard]] reloco::span<const char> storage() const & noexcept RELOCO_LIFETIMEBOUND {
    return growable_ ? reloco::span<const char>(owned_) : reloco::span<const char>(given_);
  }

  reloco::vector<char> owned_{}; // growing storage
  reloco::span<char> given_{};   // the caller's storage
  std::size_t limit_{0};
  bool growable_{false};
  std::size_t used_{0};     // bytes holding records
  std::size_t undo_end_{0}; // records before this undo; those after it redo
  bool sealed_{true};
};

namespace detail {

/** @brief The context menu of the input line and the editor. */
inline constexpr reloco::array<menu_item, 8> edit_menu{{
    {"Cu~t~", commands::cut, "Ctrl+X"},
    {"~C~opy", commands::copy, "Ctrl+C"},
    {"~P~aste", commands::paste, "Ctrl+V"},
    {},
    {"Select ~a~ll", commands::select_all, "Ctrl+A"},
    {},
    {"~U~ndo", commands::undo, "Ctrl+Z"},
    {"~R~edo", commands::redo, "Ctrl+Y"},
}};

/** @brief The editing command @p e stands for in @p table (or is, as a command event), or 0. */
[[nodiscard]] inline command_id edit_command_of(const event &e, reloco::span<const key_binding> table) noexcept {
  if (e.kind == event_kind::command) {
    const command_id c = e.command;
    return c == commands::cut || c == commands::copy || c == commands::paste || c == commands::select_all ||
                   c == commands::undo || c == commands::redo || c == commands::find
               ? c
               : 0;
  }
  return bound_command(table, e, binding_scope::unhandled);
}

} // namespace detail

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "text_buffer.ipp"
#endif
