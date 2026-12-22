// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "string_list_model.hpp"

#include <utility>

namespace microview {

MICROVIEW_INLINE string_list_model::string_list_model(reloco::allocator_ref alloc) noexcept
    : list_model(alloc), entries_(std::in_place, alloc) {}

MICROVIEW_INLINE string_list_model::~string_list_model() = default;

MICROVIEW_INLINE reloco::cell_ref<string_view> string_list_model::text(std::size_t row) const & noexcept {
  return entries_.borrow().map([row](const reloco::vector<entry> &entries) noexcept {
    return row < entries.size() ? entries[row].text.view() : string_view();
  });
}

MICROVIEW_INLINE result<string_list_model::entry>
string_list_model::make_entry(reloco::allocator_ref alloc, string_view text, std::uint64_t key) noexcept {
  result<reloco::string> owned = reloco::string::try_allocate(alloc, text);
  if (!owned) {
    return reloco::unexpected(owned.error());
  }
  return entry{std::move(*owned), key};
}

MICROVIEW_INLINE result<void> string_list_model::assign(reloco::span<const string_view> texts) const noexcept {
  begin_reset();
  result<void> done;
  {
    const auto entries = entries_.borrow_mut();
    entries->clear();
    done = entries->try_reserve(texts.size());
    for (std::size_t i = 0; done && i < texts.size(); ++i) {
      result<entry> e = make_entry(allocator(), texts[i], next_key_.get());
      done = e ? entries->try_push_back(std::move(*e)) : result<void>(reloco::unexpected(e.error()));
      next_key_.set(next_key_.get() + (done ? 1U : 0U));
    }
    if (!done) {
      entries->clear();
    }
  }
  end_reset();
  return done;
}

MICROVIEW_INLINE result<void> string_list_model::insert(std::size_t row, string_view text) const noexcept {
  result<entry> e = make_entry(allocator(), text, next_key_.get());
  {
    const auto entries = entries_.borrow_mut();
    if (row > entries->size()) {
      return reloco::unexpected(error::out_of_bounds);
    }
    if (!e) {
      return reloco::unexpected(e.error());
    }
    if (const result<void> room = entries->try_reserve(entries->size() + 1); !room) {
      return room; // before begin_insert_rows: listeners never see a change that did not happen
    }
  }
  next_key_.set(next_key_.get() + 1);
  begin_insert_rows({}, row, row);
  {
    const auto entries = entries_.borrow_mut();
    const auto placed = entries->try_insert_at(row, std::move(*e)); // cannot fail: the room is there
    RELOCO_ASSERT(placed.has_value(), "string_list_model: reserved room was not enough");
  }
  end_insert_rows();
  return {};
}

MICROVIEW_INLINE void string_list_model::remove(std::size_t first, std::size_t count) const noexcept {
  std::size_t n = 0;
  {
    const auto entries = entries_.borrow();
    if (first >= entries->size() || count == 0) {
      return;
    }
    n = count < entries->size() - first ? count : entries->size() - first;
  }
  begin_remove_rows({}, first, first + n - 1);
  {
    const auto entries = entries_.borrow_mut();
    (void)entries->try_erase_range(first, n); // in range: cannot fail
  }
  end_remove_rows();
}

MICROVIEW_INLINE void string_list_model::clear() const noexcept {
  begin_reset();
  {
    const auto entries = entries_.borrow_mut();
    entries->clear();
  }
  end_reset();
}

MICROVIEW_INLINE result<void> string_list_model::set_text(std::size_t row, string_view text) const noexcept {
  {
    const auto entries = entries_.borrow_mut();
    if (row >= entries->size()) {
      return reloco::unexpected(error::out_of_bounds);
    }
    if (const result<void> r = (*entries)[row].text.try_assign(text); !r) {
      return r;
    }
  }
  const model_index at = index(row, 0, {});
  emit_data_changed(at, at);
  return {};
}

MICROVIEW_INLINE result<item_ref> string_list_model::data(const model_index &index, item_role role) const noexcept {
  auto entries = entries_.borrow();
  // Read while the rows are borrowed, then lent with that borrow.
  result<item_value> value = [&]() noexcept -> result<item_value> {
    if (!index.valid() || index.model().as_ptr() != this || index.row() >= entries->size()) {
      return item_value{};
    }
    if (role == item_role::display || role == item_role::edit) {
      return make_value((*entries)[index.row()].text.view());
    }
    if (role == item_role::key) {
      return make_value((*entries)[index.row()].key);
    }
    return item_value{};
  }();
  return lend(std::move(entries), std::move(value));
}

MICROVIEW_INLINE result<void> string_list_model::set_data(const model_index &index, item_value value,
                                                          item_role role) const noexcept {
  if (!index.valid() || index.model().as_ptr() != this || (role != item_role::edit && role != item_role::display)) {
    return reloco::unexpected(error::unsupported_operation);
  }
  if (const reloco::optional<string_view> s = value.text()) {
    return set_text(index.row(), *s);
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
  const auto entries = entries_.borrow();
  if (!index.valid() || index.model().as_ptr() != this || index.row() >= entries->size()) {
    return {};
  }
  return {(*entries)[index.row()].key};
}

MICROVIEW_INLINE model_index string_list_model::find(item_key k, const model_index &root) const noexcept {
  const auto entries = entries_.borrow();
  if (root.valid()) {
    return {};
  }
  for (std::size_t i = 0; i < entries->size(); ++i) {
    if ((*entries)[i].key == k.value) {
      return index(i, 0, {});
    }
  }
  return {};
}

MICROVIEW_INLINE MICROVIEW_IMPL(string_list_model)

} // namespace microview
