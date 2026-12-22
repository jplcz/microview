// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file object.hpp
 * @brief `object`, the base of microview's polymorphic classes (views, item models, validators, cell painters):
 * each tells its very class (`object::type`, a `reloco::type_id`) and the classes it derives from
 * (`object::is_a`), as RTTI would, without it.
 *
 * A class declares its type and its base in its body, and defines it next to its other functions:
 * @code
 * // gauge.hpp
 * class gauge final : public microview::view {
 * public:
 *   MICROVIEW_OBJECT(gauge, microview::view);
 *   ...
 * };
 * RELOCO_TYPE_ID_NAME(gauge, "gauge"); // at global scope, in the header: a name, and one identity across modules
 *
 * // gauge.cpp
 * MICROVIEW_IMPL(gauge)
 * @endcode
 *
 * `object_cast<T>` then gets a `T` back from an `object` that is one, or derives from one: a dialog is a window. An
 * abstract class declares only its base, with `MICROVIEW_ABSTRACT(cls, base)`: it has no objects of its own, but
 * casts reach it. Each class names its direct base, and the base must have declared itself, which is checked when the
 * class is defined (`MICROVIEW_IMPL`), so a chain cannot skip a class.
 *
 * Every microview class declares itself, and the concrete ones are named (`microview::button`, ...). `object`
 * reports its own type, and abstract classes declare none, so a class that forgets to declare its type reports
 * `object` (and casts reach only `object`). A class derived from a concrete one without declaring its own reports
 * that one's: nothing can tell, so derive with the line.
 *
 * Templates (`vector_table_model<T>`, `node_tree_model<T>`) declare their type but are not named: a name is per
 * instantiation, so an application names those it uses when it wants a name or one identity across modules:
 * `RELOCO_TYPE_ID_NAME(microview::vector_table_model<row>, "app::row_model");`.
 */

#include "config.hpp"

#include <reloco/type_id.hpp>
#include <reloco/value_ptr.hpp>

#include <type_traits>

namespace microview {

/** @brief A class, as `object::of_class` gives it: its type and its base's record (none for `object`). */
struct RELOCO_POINTER object_class {
  reloco::type_id type{};
  reloco::value_ptr<const object_class> base{}; ///< Set only by `object_class_of`: a static record.

  /** @brief Its base's record; none for `object`. */
  [[nodiscard]] reloco::optional<const object_class &> base_class() const noexcept {
    RELOCO_UNSAFE("base is null or object_class_of<...>::value of the base, a static record") { return base.as_mut(); }
  }
};

class object;

} // namespace microview

// Named before its type id is first taken, below.
RELOCO_TYPE_ID_NAME(microview::object, "microview::object");

namespace microview {

namespace detail {

template <typename T> struct object_class_of {
  static_assert(std::is_same_v<typename T::object_self, T>,
                "a class in the chain declares no MICROVIEW_OBJECT or MICROVIEW_ABSTRACT of its own");
  static_assert(std::is_base_of_v<typename T::object_base, T>, "the base named is not a base of the class");
  static constexpr object_class value{reloco::type_id::of<T>(), &object_class_of<typename T::object_base>::value};
};

template <> struct object_class_of<object> {
  static constexpr object_class value{reloco::type_id::of<object>(), nullptr};
};

} // namespace detail

class MICROVIEW_API object {
public:
  using object_self = object;

  /** @brief Its class's record: the most derived class that declares its type; `object`'s when none does. */
  [[nodiscard]] virtual const object_class &of_class() const noexcept;

  /** @brief Its very class: the most derived that declares its type; `object` when none does. */
  [[nodiscard]] reloco::type_id type() const noexcept { return of_class().type; }

  /** @brief Whether it is a @p t: its very class, or one that class derives from. */
  [[nodiscard]] bool is_a(reloco::type_id t) const noexcept {
    for (reloco::optional<const object_class &> c = of_class(); c; c = c->base_class()) {
      if (c->type == t) {
        return true;
      }
    }
    return false;
  }

protected:
  object() noexcept = default;
  object(const object &) = default;
  object &operator=(const object &) = default;
  object(object &&) = default;
  object &operator=(object &&) = default;
  ~object() = default;
};

/** @brief @p o as a @p T when it is one, or derives from one (`object::is_a`); nothing otherwise (Rust's
 * `downcast_ref`). */
template <typename T> [[nodiscard]] reloco::optional<T &> object_cast(object &o RELOCO_LIFETIMEBOUND) noexcept {
  static_assert(std::is_base_of_v<object, T>, "object_cast: T must be a microview::object");
  if (!o.is_a(reloco::type_id::of<std::remove_cv_t<T>>())) { // object_cast<const T> is a cast to T
    return reloco::nullopt;
  }
  RELOCO_UNSAFE("is_a says o is a T or derives from one, so the downcast is to its real type") {
    return static_cast<T &>(o);
  }
}

template <typename T>
[[nodiscard]] reloco::optional<const T &> object_cast(const object &o RELOCO_LIFETIMEBOUND) noexcept {
  static_assert(std::is_base_of_v<object, T>, "object_cast: T must be a microview::object");
  if (!o.is_a(reloco::type_id::of<std::remove_cv_t<T>>())) { // object_cast<const T> is a cast to T
    return reloco::nullopt;
  }
  RELOCO_UNSAFE("is_a says o is a T or derives from one, so the downcast is to its real type") {
    return static_cast<const T &>(o);
  }
}

} // namespace microview

/** @brief In the body of the class @p cls, derived from @p base: declares that its objects are @p cls. */
#define MICROVIEW_OBJECT(cls, base)                                                                                    \
  using object_self = cls;                                                                                             \
  using object_base = base;                                                                                            \
  [[nodiscard]] const ::microview::object_class &of_class() const noexcept override

/** @brief In the body of the abstract class @p cls, derived from @p base: casts reach it; it declares no type. */
#define MICROVIEW_ABSTRACT(cls, base)                                                                                  \
  using object_self = cls;                                                                                             \
  using object_base = base

/**
 * @brief Defines what `MICROVIEW_OBJECT(cls, base)` declared, out of the class: in a source file, or `inline` (or
 * `MICROVIEW_INLINE`) in a header; `template <typename T> MICROVIEW_IMPL(node<T>)` for a template.
 */
#define MICROVIEW_IMPL(cls)                                                                                            \
  const ::microview::object_class &cls::of_class() const noexcept {                                                    \
    return ::microview::detail::object_class_of<cls>::value;                                                           \
  }

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "object.ipp"
#endif
