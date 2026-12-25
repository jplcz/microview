// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file concat_proxy.hpp
 * @brief `concat_proxy`: the top-level rows of several models, one model after another, as one flat model.
 *
 * Each model joins through a `concat_proxy::part`, an object of the caller's that links them; parts show in the order
 * they were made, and nothing is allocated. Either side may go first: a part that goes takes its rows with it, a
 * model that goes leaves its part empty, and a proxy that goes leaves its parts unattached.
 *
 * ```cpp
 * microview::concat_proxy all;
 * microview::concat_proxy::part mine(all, local_files), theirs(all, remote_files);
 * table.set_model(all);
 * ```
 *
 * The proxy has as many columns as the narrowest model, and takes its titles from the first. Values, edits, flags
 * and loading more rows go to the model a row comes from. A row's key mixes the part's number (never reused) with
 * the row's own key, so rows of two models with the same keys stay apart.
 *
 * A change of values in a model is passed on for the same cells; any other change (rows or columns coming or going,
 * a reset) is a reset of the proxy, begun before the model changes and ended after.
 */

#include "item_model.hpp"

#include <reloco/pin_list.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief Several models' rows, one after another; see the file comment. */
class RELOCO_POINTER MICROVIEW_API concat_proxy final : public item_model {
public:
  MICROVIEW_OBJECT(concat_proxy, item_model);
  /** @brief A model's place in a `concat_proxy`: its rows show while the part lives. */
  class RELOCO_POINTER MICROVIEW_API part final : public model_listener {
  public:
    /**
     * @brief Shows @p source's rows after those of the parts made before (a reset of @p owner). Neither need outlive
     * the part: each takes it off as it goes (Pin + Drop), and the part then shows nothing.
     */
    part(const concat_proxy &owner, const item_model &source) noexcept;
    ~part() override;
    part(const part &) = delete;
    part &operator=(const part &) = delete;
    part(part &&) = delete;
    part &operator=(part &&) = delete;

    /** @brief The model shown; none once it went. */
    [[nodiscard]] reloco::optional<const item_model &> source() const noexcept { return listened(); }
    /** @brief How many rows it shows. */
    [[nodiscard]] std::size_t rows() const noexcept;

  private:
    friend class concat_proxy;

    void data_changed(const model_index &first, const model_index &last) const noexcept override;
    void header_changed(orientation o, std::size_t first, std::size_t last) const noexcept override;
    void rows_inserting(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void rows_inserted(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void rows_removing(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void rows_removed(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void columns_inserting(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void columns_inserted(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void columns_removing(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void columns_removed(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
    void model_resetting() const noexcept override;
    void model_reset() const noexcept override;
    void model_gone() const noexcept override;

    // The proxy, while it lives: it clears the link as it goes, and the part leaves it as it does.
    [[nodiscard]] reloco::optional<const concat_proxy &> owner() const noexcept {
      RELOCO_UNSAFE("~concat_proxy clears owner_ of every part, and a part leaves its proxy as it goes: owner_ is "
                    "null or live") {
        return owner_.get().as_mut();
      }
    }

    // A change below the top level: not shown, so not passed on.
    [[nodiscard]] static bool hidden(const model_index &parent) noexcept { return parent.valid(); }

    reloco::cell<reloco::value_ptr<const concat_proxy>> owner_{}; // null once the proxy went
    reloco::pin_list_hook hook_;             // on owner_'s parts
    reloco::cell<std::uint64_t> number_{0};
  };

  explicit concat_proxy(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : item_model(alloc) {}
  concat_proxy(const concat_proxy &) = delete;
  concat_proxy &operator=(const concat_proxy &) = delete;
  concat_proxy(concat_proxy &&) = delete;
  concat_proxy &operator=(concat_proxy &&) = delete;
  ~concat_proxy() override;

  /** @brief The part row @p row comes from, and in @p source_row its row there; none past the end. */
  [[nodiscard]] reloco::optional<const part &> part_of(std::size_t row, std::size_t &source_row) const noexcept;

  /** @brief The source cell behind @p proxy (invalid for none). */
  [[nodiscard]] model_index map_to_source(const model_index &proxy) const noexcept;

  [[nodiscard]] model_index index(std::size_t row, std::size_t column,
                                  const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] model_index parent(const model_index &child) const noexcept override;
  [[nodiscard]] std::size_t row_count(const model_index &parent) const noexcept override;
  [[nodiscard]] std::size_t column_count(const model_index &parent) const noexcept override;
  [[nodiscard]] bool has_children(const model_index &parent) const noexcept override;
  [[nodiscard]] result<item_ref> data(const model_index &at, item_role role) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] result<void> set_data(const model_index &at, item_value value, item_role role) const noexcept override;
  [[nodiscard]] result<item_value> header_data(std::size_t section, orientation o,
                                               item_role role) const noexcept override;
  [[nodiscard]] item_flags flags(const model_index &at) const noexcept override;
  [[nodiscard]] item_key key(const model_index &at) const noexcept override;
  [[nodiscard]] model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] bool can_fetch_more(const model_index &parent) const noexcept override;
  [[nodiscard]] result<void> fetch_more(const model_index &parent) const noexcept override;

private:
  // The first row of part @p p.
  [[nodiscard]] std::size_t offset_of(const part &p) const noexcept;
  // a part links itself in and out, and leaves before it goes.
  void join(const part &p) const noexcept;
  void leave(const part &p) const noexcept;

  reloco::pin_list<part, &part::hook_> parts_; // in the order they show
  reloco::cell<std::uint64_t> next_number_{1};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::concat_proxy, "microview::concat_proxy");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "concat_proxy.ipp"
#endif
