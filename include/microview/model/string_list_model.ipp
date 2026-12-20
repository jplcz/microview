// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "string_list_model.hpp"

#include <utility>

namespace microview {

MICROVIEW_INLINE string_list_model::string_list_model(reloco::allocator_ref alloc) noexcept
    : list_model(alloc), entries_(alloc) {}

MICROVIEW_INLINE string_list_model::~string_list_model() = default;

MICROVIEW_INLINE string_view string_list_model::text(std::size_t row) const & noexcept {
  return row < entries_.size() ? entries_[row].text.view() : string_view();
}

MICROVIEW_INLINE result<string_list_model::entry> string_list_model::make_entry(string_view text) noexcept {
  result<reloco::string> owned = reloco::string::try_allocate(allocator(), text);
  if (!owned) {
    return reloco::unexpected(owned.error());
  }
  return entry{std::move(*owned), next_key_++};
}

MICROVIEW_INLINE result<void> string_list_model::assign(reloco::span<const string_view> texts) noexcept {
  begin_reset();
  entries_.clear();
  result<void> done = entries_.try_reserve(texts.size());
  for (std::size_t i = 0; done && i < texts.size(); ++i) {
    result<entry> e = make_entry(texts[i]);
    done = e ? entries_.try_push_back(std::move(*e)) : result<void>(reloco::unexpected(e.error()));
  }
  if (!done) {
    entries_.clear();
  }
  end_reset();
  return done;
}

MICROVIEW_INLINE result<void> string_list_model::insert(std::size_t row, string_view text) noexcept {
  if (row > entries_.size()) {
    return reloco::unexpected(error::out_of_bounds);
  }
  result<entry> e = make_entry(text);
  if (!e) {
    return reloco::unexpected(e.error());
  }
  if (const result<void> room = entries_.try_reserve(entries_.size() + 1); !room) {
    return room; // before begin_insert_rows: listeners never see a change that did not happen
  }
  begin_insert_rows({}, row, row);
  const auto placed = entries_.try_insert_at(row, std::move(*e)); // cannot fail: the room is there
  RELOCO_ASSERT(placed.has_value(), "string_list_model: reserved room was not enough");
  end_insert_rows();
  return {};
}

MICROVIEW_INLINE void string_list_model::remove(std::size_t first, std::size_t count) noexcept {
  if (first >= entries_.size() || count == 0) {
    return;
  }
  const std::size_t n = count < entries_.size() - first ? count : entries_.size() - first;
  begin_remove_rows({}, first, first + n - 1);
  (void)entries_.try_erase_range(first, n); // in range: cannot fail
  end_remove_rows();
}

MICROVIEW_INLINE void string_list_model::clear() noexcept {
  begin_reset();
  entries_.clear();
  end_reset();
}

MICROVIEW_INLINE result<void> string_list_model::set_text(std::size_t row, string_view text) noexcept {
  if (row >= entries_.size()) {
    return reloco::unexpected(error::out_of_bounds);
  }
  if (const result<void> r = entries_[row].text.try_assign(text); !r) {
    return r;
  }
  const model_index at = index(row, 0, {});
  emit_data_changed(at, at);
  return {};
}

MICROVIEW_INLINE result<reloco::any> string_list_model::data(const model_index &index, item_role role) const noexcept {
  if (!index.valid() || index.model().get() != this || index.row() >= entries_.size()) {
    return reloco::any{};
  }
  if (role == item_role::display || role == item_role::edit) {
    return make_value(entries_[index.row()].text.view());
  }
  if (role == item_role::key) {
    return make_value(entries_[index.row()].key);
  }
  return reloco::any{};
}

MICROVIEW_INLINE result<void> string_list_model::set_data(const model_index &index, reloco::any value,
                                                          item_role role) noexcept {
  if (!index.valid() || index.model().get() != this || (role != item_role::edit && role != item_role::display)) {
    return reloco::unexpected(error::unsupported_operation);
  }
  if (const reloco::optional<const string_view &> s = value.downcast_ref<string_view>()) {
    return set_text(index.row(), *s);
  }
  if (const reloco::optional<const reloco::string &> s = value.downcast_ref<reloco::string>()) {
    return set_text(index.row(), s->view());
  }
  return reloco::unexpected(error::invalid_argument);
}

MICROVIEW_INLINE item_flags string_list_model::flags(const model_index &index) const noexcept {
  item_flags f = list_model::flags(index);
  if (!f.is_empty()) {
    f.insert(item_flag::editable);
  }
  return f;
}

MICROVIEW_INLINE item_key string_list_model::key(const model_index &index) const noexcept {
  if (!index.valid() || index.model().get() != this || index.row() >= entries_.size()) {
    return {};
  }
  return {entries_[index.row()].key};
}

MICROVIEW_INLINE model_index string_list_model::find(item_key k, const model_index &root) const noexcept {
  if (root.valid()) {
    return {};
  }
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (entries_[i].key == k.value) {
      return index(i, 0, {});
    }
  }
  return {};
}

MICROVIEW_INLINE MICROVIEW_IMPL(string_list_model)

} // namespace microview
