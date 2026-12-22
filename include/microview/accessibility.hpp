// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file accessibility.hpp
 * @brief A tree of views as a screen reader, or a test, reads it: each view's role (its class), what it says about
 * itself (`view::describe`), how deep it is and whether it has the focus.
 *
 * @code
 * microview::write_accessible_tree(find_window, out);
 * // window: window, Find
 * //   label: Text:
 * //   input_line: edit, plum, focused
 * //   button: button, OK
 * @endcode
 *
 * The walk goes without recursion, bottom child first (as `group::for_each`), so a deep tree costs no stack. Hidden
 * views and what is inside them are left out unless asked for. A view's role is its class's name without the
 * namespace (`microview::button` reads `button`; `RELOCO_TYPE_ID_NAME`), or `view` for a class with no name.
 */

#include "config.hpp"
#include "views/view.hpp"

#include <reloco/fmt.hpp>

#include <cstddef>

namespace microview {

/** @brief One view as `walk_accessible` hands it over. */
struct RELOCO_POINTER accessible_node {
  const view &v;
  std::size_t depth{0};    ///< 0 for the root, 1 for its children, ...
  string_view role{};      ///< Its class, without the namespace (`role_of`).
  const description &said; ///< What it says about itself; valid during the call.
  bool focused{false};     ///< Whether it is on the focus chain.
};

/** @brief @p v's role: its class's name without the namespace, or `view` for a class with no name. */
[[nodiscard]] MICROVIEW_API string_view role_of(const view &v) noexcept;

/**
 * @brief Calls @p f for @p root and every view inside it, parents before their children, bottom child first;
 * hidden views and what they hold only when @p hidden_too.
 */
MICROVIEW_API void walk_accessible(const view &root, function<void(const accessible_node &)> f,
                                   bool hidden_too = false) noexcept;

/**
 * @brief Writes the tree under @p root to @p out, a line per view: two spaces per level, the role, `: ` and what it
 * says (`walk_accessible`), and `, focused` for the focused view at the end of the focus chain.
 */
MICROVIEW_API void write_accessible_tree(const view &root, const reloco::sink &out, bool hidden_too = false) noexcept;

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "accessibility.ipp"
#endif
