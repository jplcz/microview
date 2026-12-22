// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "json_tree_model.hpp"

namespace microview {

namespace detail::json_tree {

// FNV-1a, 64 bits: a row's key is its parent's, then a tag and its name or index.
constexpr std::uint64_t fnv_basis = 0xcbf29ce484222325ULL;
constexpr std::uint64_t fnv_prime = 0x100000001b3ULL;

[[nodiscard]] constexpr std::uint64_t mix(std::uint64_t h, std::uint8_t byte) noexcept {
  return (h ^ byte) * fnv_prime;
}

[[nodiscard]] constexpr std::uint64_t member_key(std::uint64_t parent, string_view name) noexcept {
  std::uint64_t h = mix(parent, 'm');
  for (const char c : name) {
    h = mix(h, static_cast<std::uint8_t>(c));
  }
  return mix(h, 0); // ends the name: "ab" under "c" is not "a" under "bc"
}

[[nodiscard]] constexpr std::uint64_t element_key(std::uint64_t parent, std::size_t index) noexcept {
  std::uint64_t h = mix(parent, 'e');
  for (std::size_t i = 0; i < sizeof(std::uint64_t); ++i) {
    h = mix(h, static_cast<std::uint8_t>((static_cast<std::uint64_t>(index) >> (8 * i)) & 0xffU));
  }
  return h;
}

[[nodiscard]] constexpr string_view type_name(reloco::json_type t) noexcept {
  switch (t) {
  case reloco::json_type::null:
    return "null";
  case reloco::json_type::boolean:
    return "boolean";
  case reloco::json_type::number_integer:
  case reloco::json_type::number_unsigned:
  case reloco::json_type::number_float:
    return "number";
  case reloco::json_type::text:
    return "string";
  case reloco::json_type::binary:
    return "binary";
  case reloco::json_type::array:
    return "array";
  case reloco::json_type::object:
    return "object";
  }
  return {};
}

} // namespace detail::json_tree

MICROVIEW_INLINE json_tree_model::json_tree_model(reloco::allocator_ref alloc) noexcept
    : item_model(alloc), entries_(std::in_place, alloc) {}

MICROVIEW_INLINE json_tree_model::~json_tree_model() = default;

MICROVIEW_INLINE result<void> json_tree_model::set_document(const reloco::json &document) const noexcept {
  begin_reset();
  const result<void> made = build(document);
  if (!made) {
    const auto entries = entries_.borrow_mut();
    entries->clear();
  }
  end_reset();
  return made;
}

MICROVIEW_INLINE void json_tree_model::clear() const noexcept {
  begin_reset();
  {
    const auto entries = entries_.borrow_mut();
    entries->clear();
  }
  end_reset();
}

MICROVIEW_INLINE result<void> json_tree_model::build(const reloco::json &document) const noexcept {
  const auto entries = entries_.borrow_mut();
  entries->clear();
  if (const result<void> r = entries->try_push_back(entry{document, {}, none, 0, 0, 0, detail::json_tree::fnv_basis});
      !r) {
    return r;
  }
  // Breadth first: each entry's values go at the end, together, so the table is its own queue.
  for (std::size_t at = 0; at < entries->size(); ++at) {
    const reloco::json &v = (*entries)[at].node.value();
    if (!v.is_structured()) {
      continue;
    }
    const std::uint64_t key = (*entries)[at].key;
    const bool members = v.is_object();
    (*entries)[at].first = entries->size();
    std::size_t row = 0;
    for (auto it = v.begin(); it != v.end(); ++it, ++row) {
      const std::uint64_t k =
          members ? detail::json_tree::member_key(key, it.key()) : detail::json_tree::element_key(key, row);
      if (const result<void> r = entries->try_push_back(entry{*it, it.key(), at, row, 0, 0, k}); !r) {
        return r;
      }
    }
    (*entries)[at].count = row;
  }
  return {};
}

MICROVIEW_INLINE std::size_t json_tree_model::entry_of(const model_index &at) const noexcept {
  const auto entries = entries_.borrow();
  if (!at.valid() || at.model().as_ptr() != this || at.column() >= column_total) {
    return none;
  }
  const std::size_t e = at.internal_id();
  return e > 0 && e < entries->size() ? e : none;
}

MICROVIEW_INLINE reloco::optional<const reloco::json &> json_tree_model::value(const model_index &at) const noexcept {
  const auto entries = entries_.borrow();
  const std::size_t e = entry_of(at);
  return e == none ? reloco::optional<const reloco::json &>{} : (*entries)[e].node;
}

MICROVIEW_INLINE model_index json_tree_model::index(std::size_t row, std::size_t column,
                                                    const model_index &parent) const noexcept {
  const auto entries = entries_.borrow();
  const std::size_t up = parent.valid() ? entry_of(parent) : 0;
  if (up == none || up >= entries->size() || row >= (*entries)[up].count || column >= column_total) {
    return {};
  }
  return make_index(row, column, (*entries)[up].first + row);
}

MICROVIEW_INLINE model_index json_tree_model::parent(const model_index &child) const noexcept {
  const auto entries = entries_.borrow();
  const std::size_t e = entry_of(child);
  if (e == none || (*entries)[e].parent == 0) {
    return {};
  }
  const std::size_t up = (*entries)[e].parent;
  return make_index((*entries)[up].row, 0, up);
}

MICROVIEW_INLINE std::size_t json_tree_model::row_count(const model_index &parent) const noexcept {
  const auto entries = entries_.borrow();
  if (!parent.valid()) {
    return entries->empty() ? 0 : (*entries)[0].count;
  }
  const std::size_t e = entry_of(parent);
  return e == none || parent.column() != 0 ? 0 : (*entries)[e].count;
}

MICROVIEW_INLINE std::size_t json_tree_model::column_count(const model_index & /*parent*/) const noexcept {
  return column_total;
}

MICROVIEW_INLINE bool json_tree_model::has_children(const model_index &parent) const noexcept {
  return row_count(parent) > 0;
}

MICROVIEW_INLINE result<item_ref> json_tree_model::data(const model_index &at, item_role role) const noexcept {
  auto entries = entries_.borrow();
  // Read while the rows are borrowed, then lent with that borrow.
  result<item_value> value = [&]() noexcept -> result<item_value> {
    const std::size_t e = entry_of(at);
    if (e == none) {
      return item_value{};
    }
    const entry &n = (*entries)[e];
    if (role == item_role::key) {
      return make_value(n.key);
    }
    if (role != item_role::display) {
      return item_value{};
    }
    const reloco::json &v = n.node.value();
    switch (at.column()) {
    case name_column:
      return (*entries)[n.parent].node->is_object() ? make_value(n.name) : make_value(n.row);
    case type_column:
      return make_value(detail::json_tree::type_name(v.type()));
    default:
      break;
    }
    switch (v.type()) {
    case reloco::json_type::null:
      return make_value(string_view("null"));
    case reloco::json_type::boolean:
      return make_value(v.get<bool>().value_or(false));
    case reloco::json_type::number_integer:
      return make_value(v.get<std::int64_t>().value_or(0));
    case reloco::json_type::number_unsigned:
      return make_value(v.get<std::uint64_t>().value_or(0));
    case reloco::json_type::number_float:
  #ifdef RELOCO_ENABLE_FLOAT
      return make_value(v.get<double>().value_or(0.0));
  #else
      return make_value(string_view("number"));
  #endif
    case reloco::json_type::text:
      return make_value(v.get<string_view>().value_or(string_view{}));
    case reloco::json_type::binary:
      return make_value(string_view("…"));
    case reloco::json_type::array:
      return make_value(string_view("[…]"));
    case reloco::json_type::object:
      return make_value(string_view("{…}"));
    }
    return item_value{};
  }();
  return lend(std::move(entries), std::move(value));
}

MICROVIEW_INLINE result<item_value> json_tree_model::header_data(std::size_t section, orientation o,
                                                                 item_role role) const noexcept {
  if (o == orientation::horizontal && role == item_role::display && section < column_total) {
    return make_value(string_view(section == name_column ? "Name" : section == value_column ? "Value" : "Type"));
  }
  return item_model::header_data(section, o, role);
}

MICROVIEW_INLINE item_key json_tree_model::key(const model_index &at) const noexcept {
  const auto entries = entries_.borrow();
  const std::size_t e = entry_of(at);
  return e == none ? item_key{} : item_key{(*entries)[e].key};
}

MICROVIEW_INLINE model_index json_tree_model::find(item_key k, const model_index &root) const noexcept {
  const auto entries = entries_.borrow();
  const std::size_t under = root.valid() ? entry_of(root) : 0;
  if (under == none) {
    return {};
  }
  for (std::size_t e = 1; e < entries->size(); ++e) {
    if ((*entries)[e].key != k.value) {
      continue;
    }
    std::size_t up = (*entries)[e].parent;
    while (up != 0 && up != under) {
      up = (*entries)[up].parent;
    }
    return up == under ? make_index((*entries)[e].row, 0, e) : model_index{};
  }
  return {};
}

MICROVIEW_INLINE MICROVIEW_IMPL(json_tree_model)

} // namespace microview
