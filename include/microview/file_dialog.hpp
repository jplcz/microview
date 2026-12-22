// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file file_dialog.hpp
 * @brief `file_dialog`: pick a file in a modal dialog (POSIX: it reads directories with `opendir`).
 *
 * @code
 * microview::file_dialog open("Open");
 * if (open.set_directory(".")) {
 *   app.open(open, [&open](microview::command_id c) noexcept {
 *     if (c == microview::commands::ok) { use(open.selected_path()); } // "./notes.txt"
 *   });
 * }
 * @endcode
 *
 * The list shows the directories first (with a `/`), then the files, sorted. Enter or a double click on a directory
 * opens it (`../` goes up); on a file it picks it. Typing a name and Enter picks it, or opens it if it is a
 * directory. With a filter (`set_filter(".txt")`) only the files ending in it show.
 *
 * `directory_listing` does the reading and may be used alone.
 */

// Where <dirent.h> and <sys/stat.h> exist; define MICROVIEW_HAS_FILE_DIALOG to 0 to leave it out (a cross build for
// a board, whose toolchain has the headers but no file system).
#if !defined(MICROVIEW_HAS_FILE_DIALOG) && defined(__has_include)
#if __has_include(<dirent.h>) && __has_include(<sys/stat.h>)
#define MICROVIEW_HAS_FILE_DIALOG 1
#endif
#endif

#if MICROVIEW_HAS_FILE_DIALOG

#include "views/controls.hpp"
#include "views/dialog.hpp"
#include "views/list.hpp"
#include "views/widgets.hpp"

#include <reloco/allocator.hpp>
#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/vector.hpp>

#include <dirent.h>
#include <sys/stat.h>

#include <cstddef>

namespace microview {

/** @brief The entries of a directory, directories first, each group sorted; names of directories end in `/`. */
class RELOCO_OWNER MICROVIEW_API directory_listing {
public:
  explicit directory_listing(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : path_(alloc), names_(alloc), entries_(alloc) {}
  // Pinned: the entries are views of names_.
  directory_listing(const directory_listing &) = delete;
  directory_listing &operator=(const directory_listing &) = delete;
  directory_listing(directory_listing &&) = delete;
  directory_listing &operator=(directory_listing &&) = delete;
  ~directory_listing() = default;

  /**
   * @brief Reads @p path, keeping only files that end in @p suffix (all when empty). On failure (`not_found`,
   * `allocation_failed`) the listing is left empty but keeps the path.
   */
  [[nodiscard]] result<void> read(string_view path, string_view suffix = {}) noexcept {
    entries_.clear(); // the views first, then what they view
    names_.clear();
    path_.clear();
    if (!append(path_, path)) {
      return reloco::unexpected(error::allocation_failed);
    }
    result<void> r{};
    RELOCO_UNSAFE("unsafe_read lists path_, a NUL-terminated copy this object owns, through the C directory API") {
      r = unsafe_read(suffix);
    }
    if (!r) {
      entries_.clear();
      names_.clear();
      return r;
    }
    sort();
    return {};
  }

  /** @brief The directory read last, as given. */
  [[nodiscard]] string_view path() const & noexcept RELOCO_LIFETIMEBOUND { return chars_of(path_); }
  string_view path() const && = delete;
  /** @brief The entries; valid until the next `read`. */
  [[nodiscard]] reloco::span<const string_view> entries() const & noexcept RELOCO_LIFETIMEBOUND {
    return entries_.empty() ? reloco::span<const string_view>()
                            : reloco::span<const string_view>(entries_.data(), entries_.size());
  }
  reloco::span<const string_view> entries() const && = delete;
  [[nodiscard]] static bool is_directory_entry(string_view e) noexcept { return !e.empty() && e.back() == '/'; }

  /** @brief The characters of @p v (vector::data() may not be asked of an empty vector). */
  [[nodiscard]] static string_view chars_of(const reloco::vector<char> &v RELOCO_LIFETIMEBOUND) noexcept {
    return v.empty() ? string_view() : string_view(v.data(), v.size());
  }

private:
  [[nodiscard]] static bool append(reloco::vector<char> &out, string_view s) noexcept {
    if (!out.try_reserve(out.size() + s.size())) {
      return false;
    }
    for (const char ch : s) {
      (void)out.try_push_back(ch);
    }
    return true;
  }

  // Runs the C directory calls; names are packed into names_, and entries_ is filled once names_ stops growing.
  [[nodiscard]] result<void> unsafe_read(string_view suffix) noexcept;

  // Directories first, then by name: an insertion sort, as listings are short and it needs no extra space.
  void sort() noexcept;

  [[nodiscard]] static bool before(string_view a, string_view b) noexcept;

  reloco::vector<char> path_;
  reloco::vector<char> names_;
  reloco::vector<string_view> entries_;
};

/** @brief A modal dialog to pick a file: the directory, a name line, and the list of entries. */
class RELOCO_OWNER MICROVIEW_API file_dialog : public dialog {
public:
  MICROVIEW_OBJECT(file_dialog, dialog);
  ~file_dialog() override;
  file_dialog(const file_dialog &) = delete;
  file_dialog &operator=(const file_dialog &) = delete;
  file_dialog(file_dialog &&) = delete;
  file_dialog &operator=(file_dialog &&) = delete;

  static constexpr command_id open_entry = commands::user_commands - 1; // the list's select command, internal

  /** @brief A 50 by 18 dialog (centred by `application::open`). */
  explicit file_dialog(string_view title RELOCO_LIFETIMEBOUND,
                       reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : dialog({0, 0, 50, 18}, title), listing_(std::in_place, alloc), path_(std::in_place, alloc), selected_(std::in_place, alloc),
        name_({8, 1, 40, 1}, name_text_.as_span()), list_({1, 4, 46, 10}, *this), bar_({47, 4, 1, 10}),
        directory_({1, 3, 47, 1}, {}), ok_({24, 15, 11, 2}, "~O~K", commands::ok),
        cancel_({36, 15, 11, 2}, "Cancel", commands::cancel) {
    list_.set_scroll_bar(bar_);
    list_.set_select_command(open_entry);
    name_label_.set_link(name_);
    insert(name_label_);
    insert(name_);
    insert(directory_);
    insert(list_);
    insert(bar_);
    insert(ok_);
    insert(cancel_);
    focus(name_);
    set_default_command(commands::ok);
  }

  /** @brief Only files ending in @p suffix show (directories always do); @p suffix must outlive the dialog. */
  void set_filter(string_view suffix RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept { filter_.set(suffix); }

  /** @brief Lists @p path; `not_found` when it cannot be read (the dialog then shows nothing). */
  [[nodiscard]] microview::result<void> set_directory(string_view path) const noexcept {
    {
      const auto path_ref = path_.borrow_mut();
      path_ref->clear();
      if (!directory_listing_append((*path_ref), path)) {
        return reloco::unexpected(error::allocation_failed);
      }
    }
    return reload();
  }

  /** @brief The directory shown. */
  [[nodiscard]] reloco::cell_ref<string_view> directory() const & noexcept RELOCO_LIFETIMEBOUND {
    return path_.borrow().map([](const reloco::vector<char> &chars) noexcept { return directory_listing::chars_of(chars); });
  }
  reloco::cell_ref<string_view> directory() const && = delete;

  /** @brief After the dialog ended with `ok`: the directory, a `/`, and the name picked. */
  [[nodiscard]] reloco::cell_ref<string_view> selected_path() const & noexcept RELOCO_LIFETIMEBOUND {
    return selected_.borrow().map([](const reloco::vector<char> &chars) noexcept { return directory_listing::chars_of(chars); });
  }
  reloco::cell_ref<string_view> selected_path() const && = delete;

  MICROVIEW_API void handle_event(event &e) const noexcept override;

private:
  [[nodiscard]] static bool directory_listing_append(reloco::vector<char> &out, string_view s) noexcept {
    if (!out.try_reserve(out.size() + s.size())) {
      return false;
    }
    for (const char ch : s) {
      (void)out.try_push_back(ch);
    }
    return true;
  }

  [[nodiscard]] microview::result<void> reload() const noexcept {
    microview::result<void> r;
    {
      const auto dir = directory();
      const auto listing = listing_.borrow_mut();
      r = listing->read(*dir, filter_.get());
    }
    list_.items_changed();
    list_.set_current(0);
    directory_.set_text(*directory());
    invalidate();
    return r;
  }

  // Enter on the list: a directory opens, a file is picked.
  MICROVIEW_API void open_current() const noexcept;

  [[nodiscard]] bool entry_is_directory(std::size_t i) const noexcept {
    const auto listing = listing_.borrow();
    const reloco::span<const string_view> entries = listing->entries();
    return i < entries.size() && directory_listing::is_directory_entry(entries[i]);
  }

  // Opens directory entry @p i: ".." goes up, any other name (without its '/') is appended to the path.
  MICROVIEW_API void enter_entry(std::size_t i) const noexcept;

  // Selects file entry @p i of the listing.
  [[nodiscard]] bool pick_entry(std::size_t i) const noexcept {
    const auto listing = listing_.borrow();
    const reloco::span<const string_view> entries = listing->entries();
    return i < entries.size() && select_file(entries[i]);
  }

  // How long the path is without its last part, when ".." can go up by cutting it (npos otherwise).
  [[nodiscard]] std::size_t parent_length() const noexcept {
    const auto dir_ref = directory();
    const string_view dir = *dir_ref;
    if (dir.empty() || dir == "/" || dir == "." || dir.substr(dir.rfind('/') + 1) == "..") {
      return string_view::npos;
    }
    const std::size_t slash = dir.rfind('/');
    return slash == string_view::npos ? 0 : (slash == 0 ? 1 : slash);
  }

  [[nodiscard]] bool needs_separator() const noexcept {
    const auto dir_ref = directory();
    const string_view dir = *dir_ref;
    return !dir.empty() && dir.back() != '/';
  }

  // Goes into @p name, a directory of the one shown ("..": up a level).
  MICROVIEW_API void enter(string_view name) const noexcept;

  // Picks the name typed: true when it is a file (the selection is set); a directory opens instead, and the name
  // typed is cleared.
  MICROVIEW_API bool pick_typed() const noexcept;

  // Whether @p name is a directory the listing shows.
  [[nodiscard]] bool names_directory(string_view name) const noexcept {
    const auto listing = listing_.borrow();
    for (const string_view e : listing->entries()) {
      if (directory_listing::is_directory_entry(e) && e.substr(0, e.size() - 1) == name) {
        return true;
      }
    }
    return false;
  }

  // Sets the selection to the directory shown, a `/`, and @p name.
  [[nodiscard]] bool select_file(string_view name) const noexcept {
    const auto dir_ref = directory();
    const string_view dir = *dir_ref;
    const auto selected = selected_.borrow_mut();
    selected->clear();
    return directory_listing_append((*selected), dir) &&
           (dir.empty() || dir.back() == '/' || directory_listing_append((*selected), "/")) &&
           directory_listing_append((*selected), name);
  }

  // The entries of the listing, read from it at each call: the listing is in a cell, so no span of it outlives a
  // borrow (Rust: a list cannot keep a slice out of a `Ref`).
  class RELOCO_POINTER MICROVIEW_API entry_list final : public list_box {
  public:
    MICROVIEW_OBJECT(entry_list, list_box);
    entry_list(rect bounds, const file_dialog &owner RELOCO_LIFETIMEBOUND) noexcept : list_box(bounds), owner_(&owner) {}
    [[nodiscard]] std::size_t count() const noexcept override {
      const auto listing = owner().listing_.borrow();
      return listing->entries().size();
    }
    RELOCO_LT_RETURN(owner)
    [[nodiscard]] reloco::cell_ref<string_view> item_text(std::size_t index) const noexcept override {
      return owner().listing_.borrow().map([index](const directory_listing &l) noexcept {
        return index < l.entries().size() ? l.entries()[index] : string_view{};
      });
    }

  private:
    // The dialog this list is a member of.
    [[nodiscard]] const file_dialog &owner() const noexcept {
      RELOCO_UNSAFE("owner_ is the dialog this list is a member of: it lives as long as the list") { return *owner_; }
    }

    reloco::value_ptr<const file_dialog> owner_ RELOCO_LT(owner);
  };

  reloco::ref_cell<directory_listing> listing_{};
  reloco::ref_cell<reloco::vector<char>> path_{};
  reloco::ref_cell<reloco::vector<char>> selected_{};
  reloco::array<char, 256> name_text_{};
  reloco::cell<string_view> filter_{};
  label name_label_{{1, 1, 6, 1}, "~N~ame"};
  input_line name_;
  entry_list list_;
  scroll_bar bar_;
  copied_text directory_; // a copy: path_ changes in its cell
  button ok_;
  button cancel_;
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::file_dialog, "microview::file_dialog");

#endif // MICROVIEW_HAS_FILE_DIALOG

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "file_dialog.ipp"
#endif
