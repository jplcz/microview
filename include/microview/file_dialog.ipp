// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "file_dialog.hpp"

#if MICROVIEW_HAS_FILE_DIALOG

namespace microview {

MICROVIEW_INLINE file_dialog::~file_dialog() = default;

MICROVIEW_INLINE result<void> directory_listing::unsafe_read(string_view suffix) noexcept {
  const auto path_ref = path_.borrow();
  RELOCO_UNSAFE("full is NUL-terminated before each C call; readdir's entry is read before the next readdir, and the "
                "directory handle is closed once, on every path past opendir") {
    reloco::vector<char> full(path_ref->get_allocator()); // path + '/' + name + NUL, for stat
    if (!append(full, *path()) || !append(full, "/")) {
      return reloco::unexpected(error::allocation_failed);
    }
    const std::size_t dir_len = full.size();
    if (!append(full, string_view("\0", 1))) {
      return reloco::unexpected(error::allocation_failed);
    }
    DIR *const d = opendir(full.data()); // the C directory handle, closed below.
    if (d == nullptr) {
      return reloco::unexpected(error::not_found);
    }
    reloco::vector<std::size_t> ends(path_ref->get_allocator()); // where each name ends in names_
    bool ok = true;
    // readdir's own entry, valid until the next call.
    for (const dirent *e = readdir(d); e != nullptr && ok; e = readdir(d)) {
      const string_view name(&e->d_name[0]); // the C struct's name field.
      if (name == "." || (name.size() > 1 && name[0] == '.' && name != "..")) {
        continue; // hidden files stay hidden; ".." is how to go up
      }
      full.truncate(dir_len);
      ok = append(full, name) && append(full, string_view("\0", 1));
      struct stat st{};
      const bool dir = ok && stat(full.data(), &st) == 0 && S_ISDIR(st.st_mode);
      if (!dir && !suffix.empty() &&
          (name.size() < suffix.size() || name.substr(name.size() - suffix.size()) != suffix)) {
        continue;
      }
      ok = ok && append(names_, name) && (!dir || append(names_, "/")) && ends.try_push_back(names_.size()).has_value();
    }
    closedir(d);
    if (!ok || !entries_.try_reserve(ends.size())) {
      return reloco::unexpected(error::allocation_failed);
    }
    std::size_t start = 0;
    for (const std::size_t end : ends) {
      (void)entries_.try_push_back(string_view(names_.data() + start, end - start));
      start = end;
    }
    return {};
  }
}

MICROVIEW_INLINE void directory_listing::sort() noexcept {
  for (std::size_t i = 1; i < entries_.size(); ++i) {
    const string_view e = entries_[i];
    std::size_t j = i;
    while (j > 0 && before(e, entries_[j - 1])) {
      const string_view prev = entries_[j - 1];
      entries_[j] = prev;
      --j;
    }
    entries_[j] = e;
  }
}

MICROVIEW_INLINE bool directory_listing::before(string_view a, string_view b) noexcept {
  const bool da = is_directory_entry(a);
  const bool db = is_directory_entry(b);
  if (da != db) {
    return da;
  }
  if (a == "../") {
    return b != "../";
  }
  return b != "../" && a < b;
}

MICROVIEW_INLINE void file_dialog::handle_event(event &e) const noexcept {
  if (e.is_key(key::enter) && name_.focused()) {
    e.clear();
    if (pick_name(*name_.text())) {
      end(commands::ok);
    }
    return;
  }
  if (e.is_command(commands::ok)) {
    if (!pick_name(*name_.text())) {
      e.clear(); // a directory was opened, or there is no name yet
      return;
    }
  }
  dialog::handle_event(e);
  if (e.is_command(open_entry)) { // from the list: Enter or a double click
    e.clear();
    open_current();
  }
}

MICROVIEW_INLINE void file_dialog::open_current() const noexcept {
  const auto listing = listing_.borrow();
  const std::size_t i = list_.current();
  if (i >= listing->entries().size()) {
    return;
  }
  if (entry_is_directory(i)) {
    enter_entry(i);
  } else if (pick_entry(i)) {
    end(commands::ok);
  }
}

MICROVIEW_INLINE void file_dialog::enter_entry(std::size_t i) const noexcept {
  const auto path = path_.borrow_mut();
  const auto listing = listing_.borrow();
  const std::size_t parent = parent_length();
  const bool separator = needs_separator();
  {
    const reloco::span<const string_view> entries = listing->entries();
    const string_view name = entries[i].substr(0, entries[i].size() - 1); // lives in listing_, read before reload
    if (name == ".." && parent != string_view::npos) {
      path->truncate(parent);
    } else {
      (void)((!separator || directory_listing_append((*path), "/")) && directory_listing_append((*path), name));
    }
  }
  if (path->empty()) {
    (void)directory_listing_append((*path), ".");
  }
  (void)reload();
}

MICROVIEW_INLINE void file_dialog::enter(string_view name) const noexcept {
  const auto path = path_.borrow_mut();
  const std::size_t parent = name == ".." ? parent_length() : string_view::npos;
  if (parent != string_view::npos) {
    path->truncate(parent);
    if (path->empty()) {
      (void)directory_listing_append((*path), ".");
    }
  } else {
    if (needs_separator()) {
      (void)directory_listing_append((*path), "/");
    }
    (void)directory_listing_append((*path), name);
  }
  (void)reload();
}

MICROVIEW_INLINE bool file_dialog::pick_name(string_view name) const noexcept {
  const auto selected = selected_.borrow_mut();
  const auto listing = listing_.borrow();
  if (name.empty()) {
    return false;
  }
  const reloco::span<const string_view> entries = listing->entries();
  for (const string_view e : entries) {
    if (directory_listing::is_directory_entry(e) && e.substr(0, e.size() - 1) == name) {
      enter(name);
      (void)name_.set_text({});
      return false;
    }
  }
  selected->clear();
  const auto dir_ref = directory();
  const string_view dir = *dir_ref;
  const bool ok = directory_listing_append((*selected), dir) &&
                  (dir.empty() || dir.back() == '/' || directory_listing_append((*selected), "/")) &&
                  directory_listing_append((*selected), name);
  return ok;
}

MICROVIEW_INLINE MICROVIEW_IMPL(file_dialog) MICROVIEW_INLINE MICROVIEW_IMPL(file_dialog::entry_list)

} // namespace microview

#endif // MICROVIEW_HAS_FILE_DIALOG
