// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file json_tree_model.hpp
 * @brief `json_tree_model`: a `reloco::json` document as a read-only tree of three columns: name, value and type.
 *
 * The top-level rows are the document's members (or elements); each object or array has its own as rows under it.
 * An object member's name is its key, an array element's its index (a number); a value shows as itself (text,
 * a number, `true`/`false`, `null`), an object or array as `{…}` or `[…]`, binary as `…`. Floats show with
 * `RELOCO_ENABLE_FLOAT`, and as `number` without. A document that is neither an object nor an array has no rows.
 *
 * The model reads the document, which must outlive it and not change while shown: after changing it, call
 * `set_document` again. Each value gets one entry in a table from the model's allocator, made with a loop over the
 * document (no recursion) when it is set; finding a row's rows or its parent is then a lookup.
 *
 * A row's key is a hash of its path (each member's name, each element's index), so it is the same in a new copy of
 * the document: shown by a tree view, the nodes that were open stay open when the document is loaded again. (Two
 * members with the same name in one object have the same key.)
 *
 * ```cpp
 * auto doc = reloco::json::parse(R"({"name":"eth0","addrs":["10.0.0.1"]})");
 * microview::json_tree_model model;
 * if (doc && model.set_document(*doc)) { tree.set_model(model); }
 * ```
 */

#include "item_model.hpp"

#include <reloco/json.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief A JSON document as a tree; see the file comment. */
class RELOCO_OWNER MICROVIEW_API json_tree_model final : public item_model {
public:
  MICROVIEW_OBJECT(json_tree_model, item_model);
  /** @brief The columns, in order. */
  enum field : std::uint8_t { name_column, value_column, type_column, column_total };

  explicit json_tree_model(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  json_tree_model(const json_tree_model &) = delete;
  json_tree_model &operator=(const json_tree_model &) = delete;
  json_tree_model(json_tree_model &&) = delete;
  json_tree_model &operator=(json_tree_model &&) = delete;
  ~json_tree_model() override;

  /**
   * @brief Shows @p document (a reset); it must outlive the model, or be replaced or cleared first. Fails when its
   * table cannot be had, and then shows nothing.
   */
  [[nodiscard]] result<void> set_document(const reloco::json &document RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept;

  /** @brief Shows nothing (a reset). */
  void clear() const noexcept;

  /** @brief The value row @p at names (column ignored); none for an invalid index. */
  RELOCO_LT_RETURN(document)
  [[nodiscard]] reloco::optional<const reloco::json &> value(const model_index &at) const noexcept;

  [[nodiscard]] model_index index(std::size_t row, std::size_t column,
                                  const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] model_index parent(const model_index &child) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] std::size_t row_count(const model_index &parent) const noexcept override;
  [[nodiscard]] std::size_t column_count(const model_index &parent) const noexcept override;
  [[nodiscard]] bool has_children(const model_index &parent) const noexcept override;
  [[nodiscard]] result<item_ref> data(const model_index &at, item_role role) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] result<item_value> header_data(std::size_t section, orientation o,
                                               item_role role) const noexcept override;
  [[nodiscard]] item_key key(const model_index &at) const noexcept override;
  [[nodiscard]] model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND override;

private:
  static constexpr std::size_t none = ~std::size_t{0};

  // One value of the document. Entry 0 is the document itself, which shows as no row; an entry's rows are the
  // `count` entries from `first`, so the table is the document breadth first.
  struct RELOCO_POINTER entry {
    reloco::optional<const reloco::json &> node; // set for every entry
    string_view name;                            // the member's key; empty for an element
    std::size_t parent = none;
    std::size_t row = 0;
    std::size_t first = 0;
    std::size_t count = 0;
    std::uint64_t key = 0;
  };

  [[nodiscard]] result<void> build(const reloco::json &document) const noexcept;
  // The entry @p at names; `none` when it names none of this model's rows.
  [[nodiscard]] std::size_t entry_of(const model_index &at) const noexcept;

  reloco::ref_cell<reloco::vector<entry>> entries_ RELOCO_LT(document){};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::json_tree_model, "microview::json_tree_model");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "json_tree_model.ipp"
#endif
