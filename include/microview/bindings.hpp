// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file bindings.hpp
 * @brief `data_bindings`: views kept in step with values in a JSON document, both ways.
 *
 * @code
 * microview::data_bindings data(app);
 * (void)data.set("/user/name", reloco::json::try_string("Ada").value()); // the bound views show it
 * (void)data.bind(name_input, "/user/name");                            // or "bind" in a view's document
 * (void)data.bind_all(views);                                           // every "bind" of a view_set
 * data.on_change([](microview::string_view pointer) noexcept { save_later(pointer); });
 * @endcode
 *
 * A view is bound to a JSON Pointer (`/user/name`, `/items/0`) in the bindings' document. Binding shows the value
 * there in the view, or, when there is none, puts the view's value there. From then on, what the user (or code)
 * does to the view goes into the document, and `on_change` is told; what `set` puts in the document is shown by the
 * views bound to it or within it. A view goes from the bindings when it leaves the screen, so bound views must be on
 * the application's screen (or unbound before they go).
 *
 * The views it knows (`binding_kind`): input lines and masked input (strings), check boxes (booleans), radio
 * buttons, lists (the current item's index) and spin boxes (integers), shown both ways; static texts, labels and
 * progress bars, only shown. Others are added with `set_kinds`. Text shown from the document points into it: after
 * changing `data()` in place, call `refresh()`.
 */

#include "application.hpp"
#include "view_json.hpp"
#include "views/view.hpp"

#include <reloco/json.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/string.hpp>
#include <reloco/type_id.hpp>
#include <reloco/value_ptr.hpp>
#include <reloco/vector.hpp>

namespace microview {

/** @brief How the views of a class show a value, for `data_bindings`. */
struct binding_kind {
  reloco::type_id type{}; ///< Views that are one (`object::is_a`).
  /** @brief The view's value as JSON, made with @p alloc; an error for a view that only shows (a static text). */
  result<reloco::json> (*read)(const view &v, reloco::allocator_ref alloc) noexcept = nullptr;
  /** @brief Shows @p value in the view; false when it does not suit the view (a number for a check box). */
  bool (*write)(const view &v, const reloco::json &value) noexcept = nullptr;
};

/** @brief The views microview binds: see the file comment. */
MICROVIEW_API reloco::span<const binding_kind> builtin_binding_kinds() noexcept;

/** @brief The value at the JSON Pointer @p pointer in @p doc; null when there is none. */
[[nodiscard]] MICROVIEW_API reloco::optional<const reloco::json &>
find_pointer(const reloco::json &doc RELOCO_LIFETIMEBOUND, string_view pointer) noexcept;

class RELOCO_OWNER MICROVIEW_API data_bindings final : public view_watcher {
public:
  using change_handler = function<void(string_view pointer)>;

  /** @brief Binds views on @p app's screen to an empty document made with @p alloc. */
  explicit data_bindings(application &app,
                         reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  ~data_bindings() override;
  data_bindings(const data_bindings &) = delete;
  data_bindings &operator=(const data_bindings &) = delete;
  data_bindings(data_bindings &&) = delete;
  data_bindings &operator=(data_bindings &&) = delete;

  /** @brief The document. Changed in place, it is shown after `refresh()`. */
  [[nodiscard]] const reloco::json &data() const & noexcept RELOCO_LIFETIMEBOUND { return data_; }
  const reloco::json &data() const && = delete;
  [[nodiscard]] reloco::json &data() & noexcept RELOCO_LIFETIMEBOUND { return data_; }
  reloco::json &data() && = delete;
  /** @brief Replaces the document with a copy of @p doc (in the bindings' allocator); the views show it. */
  [[nodiscard]] result<void> set_data(const reloco::json &doc) noexcept;

  /** @brief The value at @p pointer; null when there is none. */
  [[nodiscard]] reloco::optional<const reloco::json &> get(string_view pointer) const noexcept RELOCO_LIFETIMEBOUND {
    return find_pointer(data_, pointer);
  }
  /**
   * @brief Puts @p value at @p pointer, making the objects on the way that are not there, and shows it in the views
   * bound to it, or within it, or around it. Fails for a pointer through a value that is not an object or an
   * array, or past an array's end.
   */
  [[nodiscard]] result<void> set(string_view pointer, const reloco::json &value) noexcept;

  /** @brief Binds @p v to @p pointer (instead of anything else it was bound to); see the file comment. */
  [[nodiscard]] result<void> bind(const view &v RELOCO_LIFETIME_CAPTURE_BY_THIS, string_view pointer) noexcept;
  /** @brief Binds every view of @p set whose document gave it a `bind`. */
  [[nodiscard]] result<void> bind_all(view_set &set) noexcept;
  void unbind(const view &v) noexcept;
  /** @brief The pointer @p v is bound to; empty when it is not bound. */
  [[nodiscard]] string_view pointer_of(const view &v) const noexcept RELOCO_LIFETIMEBOUND;
  /** @brief How many views are bound. */
  [[nodiscard]] std::size_t size() const noexcept { return bound_.size(); }

  /** @brief Every bound view shows its value again (after `data()` was changed in place). */
  void refresh() noexcept;

  /** @brief Called with the pointer a view put a new value at (the user typed, checked, picked). */
  template <typename F> void on_change(F &&f) noexcept { on_change_ = std::forward<F>(f); }
  /** @brief Kinds of view tried before microview's own (they must outlive the bindings). */
  // kept, as documented; the caller keeps them alive.
  void set_kinds(reloco::span<const binding_kind> kinds RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept { kinds_ = kinds; }

  void watched_value_changed(const view &v) noexcept override;
  void watched_view_leaving(const view &v) noexcept override;

private:
  struct RELOCO_OWNER binding {
    reloco::value_ptr<const view> v{};
    reloco::string pointer;
    reloco::optional<const binding_kind &> kind{};
  };

  RELOCO_LT_RETURN(kinds) [[nodiscard]] reloco::optional<const binding_kind &> kind_of(const view &v) const noexcept;
  // The view @p b binds: bound views are watched, and one leaving is unbound before it goes.
  [[nodiscard]] static const view &view_of(const binding &b) noexcept {
    RELOCO_UNSAFE("a bound view is watched, and watched_view_leaving unbinds it before it goes") { return *b.v; }
  }
  // Shows in @p b's view the value at its pointer, if there is one.
  void show(binding &b) noexcept;
  // Puts @p b's view's value at its pointer; @p tell: `on_change` hears of it.
  [[nodiscard]] result<void> take(binding &b, bool tell) noexcept;

  reloco::json data_;
  reloco::vector<binding> bound_;
  reloco::span<const binding_kind> kinds_ RELOCO_LT(kinds){};
  change_handler on_change_{};
  bool showing_{false}; // a view is being shown a value: its change is not news
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "bindings.ipp"
#endif
