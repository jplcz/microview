// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file proxy_model.hpp
 * @brief `proxy_model`: a model that shows another one (its source) rearranged.
 *
 * A proxy maps its own indexes to the source's and back (`map_to_source`, `map_from_source`), and passes everything
 * else through: values, setting them, flags, header titles, keys (a row's key is its source row's, so a view keeps its
 * current row across a proxy as across its source), lazy loading.
 *
 * When the source changes, a proxy's mapping may no longer hold; so by default it announces every change of the
 * source, values included, as a reset of its own: begun before the source changes (`model_resetting`, while the old
 * mapping still names the right rows), ended after it, once `rebuild` has made a new mapping. Views keep their
 * current row by key, so to the user a reset costs nothing. (Translating each change instead is easy to get wrong:
 * the rows a source adds are not the proxy's rows, and a changed value can move a sorted row.)
 *
 * The source must outlive the proxy or be destroyed first: the proxy then shows nothing.
 */

#include "item_model.hpp"

namespace microview {

/** @brief A model over another model; see the file comment. */
class RELOCO_POINTER MICROVIEW_API proxy_model : public item_model {
public:
  MICROVIEW_ABSTRACT(proxy_model, item_model);
  explicit proxy_model(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : item_model(alloc), follower_(*this) {}
  proxy_model(const proxy_model &) = delete;
  proxy_model &operator=(const proxy_model &) = delete;
  proxy_model(proxy_model &&) = delete;
  proxy_model &operator=(proxy_model &&) = delete;
  ~proxy_model() override;

  /** @brief Shows @p source (a reset). */
  // the proxy and the source unlink each other when either goes.
  void set_source(const item_model &source) const noexcept;

  /** @brief Shows nothing (a reset). */
  void clear_source() const noexcept;

  /** @brief The model shown; none when it shows none. */
  RELOCO_LT_RETURN(source)
  [[nodiscard]] reloco::optional<const item_model &> source() const noexcept { return follower_.listened(); }

  /** @brief The source's index for proxy index @p proxy; invalid for an invalid one. */
  [[nodiscard]] virtual model_index map_to_source(const model_index &proxy) const noexcept = 0;

  /** @brief The proxy's index for source index @p source; invalid when the proxy does not show it. */
  [[nodiscard]] virtual model_index map_from_source(const model_index &source) const noexcept = 0;

  [[nodiscard]] result<item_ref> data(const model_index &index, item_role role) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] result<void> set_data(const model_index &index, item_value value, item_role role) const noexcept override;
  [[nodiscard]] result<item_value> header_data(std::size_t section, orientation o,
                                               item_role role) const noexcept override;
  [[nodiscard]] item_flags flags(const model_index &index) const noexcept override;
  [[nodiscard]] item_key key(const model_index &index) const noexcept override;
  [[nodiscard]] model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] bool can_fetch_more(const model_index &parent) const noexcept override;
  [[nodiscard]] result<void> fetch_more(const model_index &parent) const noexcept override;

protected:
  /** @brief Makes the mapping anew from the source (or for none); called within a reset. */
  virtual void rebuild() const noexcept = 0;

  /** @brief Rebuilds within a reset of the proxy: for a change of the proxy's own (a new filter, a new order). */
  void refresh() const noexcept;

private:
  // Hears the source and turns each of its changes into a reset of the proxy.
  class RELOCO_POINTER follower final : public model_listener {
  public:
    // the proxy owns its follower, so outlives it.
    explicit follower(const proxy_model &owner RELOCO_LIFETIMEBOUND) noexcept : owner_(&owner) {}
    ~follower() override;
    follower(const follower &) = delete;
    follower &operator=(const follower &) = delete;
    follower(follower &&) = delete;
    follower &operator=(follower &&) = delete;

  private:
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

    // The proxy this follower is a member of.
    [[nodiscard]] const proxy_model &owner() const noexcept {
      RELOCO_UNSAFE("owner_ is the proxy this follower is a member of: it lives as long as the follower") {
        return *owner_;
      }
    }

    reloco::value_ptr<const proxy_model> owner_;
  };

  void source_changing() const noexcept;
  void source_changed() const noexcept;

  follower follower_ RELOCO_LT(source);
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "proxy_model.ipp"
#endif
