// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "view_reload.hpp"

#if MICROVIEW_HAS_DOCUMENT_FILE
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace microview {

MICROVIEW_INLINE live_document::live_document(const group &place, const view_load_options &options,
                                              reloco::allocator_ref alloc) noexcept
    : place_(place), options_(options), sets_{{view_set(alloc), view_set(alloc)}} {}

MICROVIEW_INLINE live_document::~live_document() {
  if (const reloco::optional<const view &> shown = root()) {
    place_.remove(*shown); // before the set that owns it goes
  }
}

MICROVIEW_INLINE string_view live_document::focused_id() const noexcept {
  reloco::optional<const view &> v = root();
  if (!v || !v->focused()) {
    return {};
  }
  for (reloco::optional<const group &> g = v->as_group(); g && g->current(); g = v->as_group()) {
    v = g->current();
  }
  return sets_[current_].id_of(*v);
}

MICROVIEW_INLINE void live_document::focus_id(string_view id) noexcept {
  const reloco::optional<const view &> target = id.empty() ? reloco::nullopt : sets_[current_].find<view>(id);
  if (!target) {
    return;
  }
  // Each group on the way up focuses the child that leads to the target.
  for (reloco::optional<const view &> v = target; v && v.as_ptr() != &place_; v = v->owner()) {
    if (const reloco::optional<const group &> owner = v->owner()) {
      owner->focus(*v);
    }
  }
}

MICROVIEW_INLINE result<void> live_document::apply(const reloco::json &doc) noexcept {
  view_set &spare = sets_[1 - current_];
  spare.clear();
  if (const result<const view &> made = spare.load(doc, last_error_, options_); !made) {
    if (error_) {
      error_(last_error_);
    }
    return reloco::unexpected(made.error());
  }
  if (loaded_) {
    loaded_(spare);
  }
  // The id of the focused view outlives the old set: it is copied before that goes.
  reloco::inline_string<64> focus{};
  (void)focus.try_assign(focused_id());
  if (const reloco::optional<const view &> shown = root()) {
    place_.remove(*shown);
  }
  sets_[current_].clear();
  current_ = 1 - current_;
  const view &made = sets_[current_].root().value(); // the load above worked
  root_ = &made;
  place_.insert(made);
  focus_id(focus.view());
  return {};
}

MICROVIEW_INLINE result<void> live_document::apply(string_view text) noexcept {
  view_set &spare = sets_[1 - current_];
  const result<reloco::json> doc = reloco::json::parse(text, spare.get_allocator());
  if (!doc) {
    last_error_.where.clear();
    last_error_.message.clear();
    (void)last_error_.message.try_assign("not JSON");
    if (error_) {
      error_(last_error_);
    }
    return reloco::unexpected(doc.error());
  }
  return apply(*doc);
}

#if MICROVIEW_HAS_DOCUMENT_FILE

MICROVIEW_INLINE document_file::document_file(live_document &doc, string_view path, int interval_ms) noexcept
    : doc_(doc), timer_(doc.place()), interval_ms_(interval_ms) {
  length_ = path.size() < path_.size() - 1 ? path.size() : path_.size() - 1;
  reloco::span<char>(path_).first(length_).copy_from(reloco::span<const char>(path).first(length_));
  // The handler reaches this object through a raw pointer, as its member holds it (Rust: Pin + Drop).
  RELOCO_UNSAFE("the file does not move (moves are deleted), and its timer dies with it") {
    document_file *const self = this;
    timer_.on_expiry([self]() noexcept { (void)self->poll(); });
  }
}

MICROVIEW_INLINE document_file::stamp document_file::look() const noexcept {
  RELOCO_UNSAFE("path_ is NUL-terminated (the constructor copies at most its size - 1 bytes into zeroed storage); stat "
                "writes the local struct") {
    struct stat st{};
    if (::stat(path_.data(), &st) != 0) {
      return {};
    }
    stamp s;
    s.seconds = static_cast<std::int64_t>(st.st_mtime);
#if defined(__APPLE__)
    s.nanoseconds = static_cast<std::int64_t>(st.st_mtimespec.tv_nsec);
#elif defined(__linux__) || defined(__FreeBSD__) || defined(__HAIKU__) || defined(__NetBSD__) || defined(__OpenBSD__)
    s.nanoseconds = static_cast<std::int64_t>(st.st_mtim.tv_nsec);
#endif
    s.size = static_cast<std::int64_t>(st.st_size);
    s.inode = static_cast<std::uint64_t>(st.st_ino);
    return s;
  }
}

MICROVIEW_INLINE result<void> document_file::reload() noexcept {
  RELOCO_UNSAFE("path_ is NUL-terminated (see look); read writes at most chunk.size() bytes into chunk, and the "
                "descriptor opened here is closed once") {
    seen_ = look();
    if (seen_.size < 0) {
      return reloco::unexpected(error::not_found);
    }
    const int fd = ::open(path_.data(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
      return reloco::unexpected(error::not_found);
    }
    reloco::string text(doc_.views().get_allocator());
    reloco::array<char, 512> chunk{};
    bool ok = true;
    for (;;) {
      const ::ssize_t n = ::read(fd, chunk.data(), chunk.size());
      if (n < 0) {
        ok = false;
        break;
      }
      if (n == 0) {
        break;
      }
      if (!text.try_append(string_view(chunk.data(), reloco::checked_cast<std::size_t>(n).unwrap_or(0)))) {
        ok = false;
        break;
      }
    }
    (void)::close(fd);
    if (!ok) {
      return reloco::unexpected(error::not_found);
    }
    return doc_.apply(string_view(text.data(), text.size()));
  }
}

MICROVIEW_INLINE bool document_file::poll() noexcept {
  if (look() == seen_) {
    return false;
  }
  (void)reload(); // a mistake is told through the document, and the views shown stay
  return true;
}

MICROVIEW_INLINE result<void> document_file::start() noexcept {
  const result<void> r = reload();
  (void)timer_.start(interval_ms_, true); // none without a screen: then `poll` is the way
  return r;
}

#endif // MICROVIEW_HAS_DOCUMENT_FILE

} // namespace microview
