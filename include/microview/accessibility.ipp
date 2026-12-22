// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "accessibility.hpp"

namespace microview {

MICROVIEW_INLINE string_view role_of(const view &v) noexcept {
  const char *RELOCO_STATIC_STR const name = v.type().name();
  if (name == nullptr || v.type() == reloco::type_id::of<object>()) {
    return "view";
  }
  const string_view full(name);
  const std::size_t colons = full.rfind("::");
  return colons == string_view::npos ? full : full.substr(colons + 2);
}

MICROVIEW_INLINE void walk_accessible(const view &root, function<void(const accessible_node &)> f, bool hidden_too) noexcept {
  description said;
  reloco::optional<const view &> v = root;
  std::size_t depth = 0;
  while (v) {
    const bool shown = hidden_too || v->visible();
    if (shown) {
      said.clear();
      v->describe(said);
      f(accessible_node{*v, depth, role_of(*v), said, v->focused()});
    }
    // Into the children first, then on to the next sibling, climbing until there is one (never past the root).
    const reloco::optional<const group &> g = shown ? v->as_group() : reloco::nullopt;
    if (g && g->first_child()) {
      v = g->first_child();
      ++depth;
      continue;
    }
    while (depth > 0 && !v->next_sibling()) { // depth 0: the root, never past it
      v = v->owner();
      --depth;
    }
    v = depth == 0 ? reloco::nullopt : v->next_sibling();
  }
}

MICROVIEW_INLINE void write_accessible_tree(const view &root, const reloco::sink &out, bool hidden_too) noexcept {
  walk_accessible(
      root,
      [&out](const accessible_node &n) noexcept {
        for (std::size_t i = 0; i < n.depth; ++i) {
          out.write("  ");
        }
        out.write(n.role);
        if (!n.said.empty()) {
          out.write(": ");
          out.write(n.said.text());
        }
        // Only the end of the focus chain: its owners are focused too, as the path to it.
        const reloco::optional<const group &> g = static_cast<const view &>(n.v).as_group(); // read only
        const bool leaf = !g || !g->current();
        if (n.focused && leaf) {
          out.write(", focused");
        }
        out.write("\n");
      },
      hidden_too);
}

} // namespace microview
