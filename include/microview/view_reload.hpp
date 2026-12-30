// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file view_reload.hpp
 * @brief Views from a JSON document that can be loaded again while the application runs: `live_document`, and on
 * POSIX `document_file`, which loads a file again whenever it changes.
 *
 * @code
 * microview::live_document find(app.desktop());
 * find.on_loaded([&model](microview::view_set &views) noexcept {
 *   if (const auto list = views.find<microview::list_box>("results")) {
 *     list->set_model(model); // the views are new: models and handlers go on here, on every load
 *   }
 * });
 * find.on_error([](const microview::view_load_error &e) noexcept { ... }); // the views shown stay
 * microview::document_file file(find, "find.json");
 * (void)file.start(); // loads it now, then again each time it is saved
 * @endcode
 *
 * Loading is all or nothing: a document with a mistake leaves the views shown as they are, so a half-saved file does
 * no harm, and the next save tries again. A load that works replaces the views: `on_loaded` gets the new ones first
 * (pointers to the old ones from `find` die with them), then the new root goes into the place, where the old one
 * was, and the view that had the focus, if it had an id, hands it to the new view of that id.
 */

#include "view_json.hpp"
#include "views/view.hpp"

#include <reloco/allocator.hpp>
#include <reloco/array.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/inline_string.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief The options a `live_document` loads with when given none. */
inline constexpr view_load_options default_live_options{};

/** @brief The views of a document, shown in a group, that a new version of the document replaces. */
class RELOCO_POINTER MICROVIEW_API live_document {
public:
  using loaded_fn = function<void(view_set &views)>; ///< The new views; their root is `views.root()`.
  using error_fn = function<void(const view_load_error &error)>;

  /**
   * @brief Shows the document's views in @p place (it must outlive this object), loading with @p options (which
   * must too) and @p alloc.
   */
  explicit live_document(
      const group &place RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS,
      const view_load_options &options RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS = default_live_options,
      reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  ~live_document();
  live_document(const live_document &) = delete;
  live_document &operator=(const live_document &) = delete;
  live_document(live_document &&) = delete;
  live_document &operator=(live_document &&) = delete;

  /** @brief Called with every load's views, before they are shown: where models and handlers go on. */
  template <typename F> void on_loaded(F &&f) noexcept { loaded_ = std::forward<F>(f); }
  /** @brief Called when a version of the document has a mistake; the views shown stay. */
  template <typename F> void on_error(F &&f) noexcept { error_ = std::forward<F>(f); }

  /** @brief Loads @p doc and, if it loads, shows its views in place of those shown. */
  [[nodiscard]] result<void> apply(const reloco::json &doc) noexcept;
  /** @brief `apply` of the JSON text @p text. */
  [[nodiscard]] result<void> apply(string_view text) noexcept;

  /** @brief The views shown; empty before the first load that worked. */
  [[nodiscard]] const view_set &views() const & noexcept RELOCO_LIFETIMEBOUND { return sets_[current_]; }
  const view_set &views() const && = delete;
  /** @brief The root shown; null before the first load that worked. */
  [[nodiscard]] reloco::optional<const view &> root() const noexcept {
    RELOCO_UNSAFE("root_ is null or the root of the current set, which this document owns") { return root_.as_mut(); }
  }
  /** @brief The group the views are shown in. */
  [[nodiscard]] const group &place() const noexcept RELOCO_LIFETIMEBOUND { return place_; }
  /** @brief The last mistake told (empty after a load that worked). */
  [[nodiscard]] const view_load_error &last_error() const & noexcept RELOCO_LIFETIMEBOUND { return last_error_; }
  const view_load_error &last_error() const && = delete;

private:
  // The id of the view at the end of the focus chain under the root shown; empty when it has none.
  [[nodiscard]] string_view focused_id() const noexcept RELOCO_LIFETIMEBOUND;
  // Focuses the view @p id of the views shown, and the groups on the way to it.
  void focus_id(string_view id) noexcept;

  const group &place_;
  const view_load_options &options_;
  reloco::array<view_set, 2> sets_;
  std::size_t current_{0};
  reloco::value_ptr<const view> root_{};
  loaded_fn loaded_{};
  error_fn error_{};
  view_load_error last_error_{};
};

} // namespace microview

// Where the headers exist; define MICROVIEW_HAS_DOCUMENT_FILE to 0 to leave it out.
#if !defined(MICROVIEW_HAS_DOCUMENT_FILE) && defined(__has_include)
#if __has_include(<sys/stat.h>) && __has_include(<fcntl.h>) && __has_include(<unistd.h>)
#define MICROVIEW_HAS_DOCUMENT_FILE 1
#endif
#endif

#if MICROVIEW_HAS_DOCUMENT_FILE

namespace microview {

/**
 * @brief A file a `live_document` shows, loaded again when it changes: its modification time, size or inode (an
 * editor that saves by renaming), looked at every `interval_ms` on a timer of the document's place, or by `poll`.
 */
class RELOCO_POINTER MICROVIEW_API document_file {
public:
  /** @brief Shows @p path (copied; at most 255 bytes) in @p doc (it must outlive this object). */
  document_file(live_document &doc RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS, string_view path,
                int interval_ms = 500) noexcept;
  ~document_file() = default;
  document_file(const document_file &) = delete;
  document_file &operator=(const document_file &) = delete;
  document_file(document_file &&) = delete;
  document_file &operator=(document_file &&) = delete;

  /** @brief Loads the file now, and looks at it again every interval while the place is on a screen. */
  [[nodiscard]] result<void> start() noexcept;
  void stop() noexcept { timer_.stop(); }
  /** @brief Loads the file again if it changed since it was last read; true if it did (loaded or not). */
  bool poll() noexcept;
  /** @brief Reads the file and applies it; `not_found` when it cannot be read, or what `apply` gives. */
  [[nodiscard]] result<void> reload() noexcept;

  [[nodiscard]] string_view path() const & noexcept RELOCO_LIFETIMEBOUND {
    RELOCO_UNSAFE("the characters are this object's own, and the length counts those written") {
      return {path_.data(), length_};
    }
  }
  string_view path() const && = delete;
  /** @brief The document shown, read-only: this file holds it to change it, so reach it through here meanwhile. */
  [[nodiscard]] const live_document &document() const & noexcept RELOCO_LIFETIMEBOUND { return doc_; }
  const live_document &document() const && = delete;

private:
  struct stamp {
    std::int64_t seconds{0};
    std::int64_t nanoseconds{0};
    std::int64_t size{-1};
    std::uint64_t inode{0};
    [[nodiscard]] bool operator==(const stamp &o) const noexcept {
      return seconds == o.seconds && nanoseconds == o.nanoseconds && size == o.size && inode == o.inode;
    }
    [[nodiscard]] bool operator!=(const stamp &o) const noexcept { return !(*this == o); }
  };
  [[nodiscard]] stamp look() const noexcept;

  live_document &doc_;
  reloco::array<char, 257> path_{}; // ends in a zero, for the system's calls
  std::size_t length_{0};
  view_timer timer_;
  stamp seen_{};
  int interval_ms_{500};
};

} // namespace microview

#endif // MICROVIEW_HAS_DOCUMENT_FILE

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "view_reload.ipp"
#endif
