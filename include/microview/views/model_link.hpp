// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file model_link.hpp
 * @brief `model_link`: keeps a view that shows a flat `item_model` in step with it.
 *
 * A view that shows a model's top-level rows (`table_view`, `list_box`) owns a `model_link` and implements
 * `model_client`. The link follows the model and tells the view, in its own terms, what happened: rows came or went
 * (with where the current row is now), values changed, or the model went away.
 *
 * The current row is followed by key: before rows are inserted, removed or reset, the link asks the view which row is
 * current and remembers its `item_key`; after, it looks the key up again. So the cursor stays on the same item when
 * rows are added above it, the model is sorted, or it is filtered, and is reported gone when its row went.
 *
 * Rows load as they are needed: the view tells the link which rows it shows (`show_rows`), and while those reach
 * within a page of the last row and the model can load more at the top level (`item_model::can_fetch_more`), the
 * link asks it to (`fetch_more`). A model may load at once, or start loading and add the rows later (answering
 * `can_fetch_more` with false until they came); either way the view asks again once they are in. The link also passes
 * the shown rows on to the model as a hint (`item_model::rows_shown`). A view asking while the model is telling of a
 * change (its rows came) is answered from the application's loop, by a timer of the view's: a model must not change
 * while it tells of a change. Without a clock, the next move or scroll asks instead.
 */

#include "../model/item_model.hpp"
#include "view.hpp"

#include <reloco/int_ops.hpp>
#include <reloco/optional.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

/** @brief What a view does when the flat model it shows changes; see the file comment. */
class MICROVIEW_API model_client {
public:
  model_client() noexcept = default;
  model_client(const model_client &) = delete;
  model_client &operator=(const model_client &) = delete;
  model_client(model_client &&) = delete;
  model_client &operator=(model_client &&) = delete;
  virtual ~model_client();

  /** @brief The row the view has current; none when it has no rows. */
  [[nodiscard]] virtual reloco::optional<std::size_t> model_current_row() const noexcept = 0;

  /** @brief Rows came or went; @p current is where the current row is now, none when it went. */
  virtual void model_rows_changed(reloco::optional<std::size_t> current) const noexcept = 0;

  /** @brief Values or header titles changed: draw again. */
  virtual void model_values_changed() const noexcept = 0;

  /** @brief The model is being destroyed: show no rows. */
  virtual void model_detached() const noexcept = 0;
};

/** @brief Follows a model for a `model_client`; see the file comment. */
class RELOCO_POINTER MICROVIEW_API model_link final : public model_listener {
public:
  /** @brief A link for @p client, which is @p owner (the view whose timer loads rows later); both own the link. */
  // the client owns the link, so outlives it.
  model_link(const model_client &client RELOCO_LIFETIMEBOUND, const view &owner RELOCO_LIFETIMEBOUND) noexcept
      : client_(&client), later_(owner) {
    later_.on_expiry([this]() noexcept { show_rows(shown_first_.get(), shown_count_.get()); });
  }
  ~model_link() override;
  model_link(const model_link &) = delete;
  model_link &operator=(const model_link &) = delete;
  model_link(model_link &&) = delete;
  model_link &operator=(model_link &&) = delete;

  /** @brief Follows @p model (it must outlive the link, or tell it when it goes, which models do). */
  void follow(const item_model &model) const noexcept { model.listen(*this); }

  /** @brief Stops following the model. */
  void drop() const noexcept;

  /** @brief The model followed; none when it follows none. */
  [[nodiscard]] reloco::optional<const item_model &> model() const noexcept { return listened(); }

  /** @brief The model's row count at the top level; 0 without a model. */
  [[nodiscard]] std::size_t rows() const noexcept;

  /** @brief The view shows @p visible rows from @p first: loads more rows if those come near the end. */
  void show_rows(std::size_t first, std::size_t visible) const noexcept;

private:
  void data_changed(const model_index &first, const model_index &last) const noexcept override;
  void header_changed(orientation o, std::size_t first, std::size_t last) const noexcept override;
  void rows_inserting(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
  void rows_inserted(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
  void rows_removing(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
  void rows_removed(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
  void columns_inserted(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
  void columns_removed(const model_index &parent, std::size_t first, std::size_t last) const noexcept override;
  void model_resetting() const noexcept override;
  void model_reset() const noexcept override;
  void model_gone() const noexcept override;

  // Remembers the key of the client's current row, before a change.
  void remember() const noexcept;
  // Finds that row again and tells the client, after a change.
  void restore() const noexcept;

  // The view this link is a member of.
  [[nodiscard]] const model_client &client() const noexcept {
    RELOCO_UNSAFE("client_ is the view this link is a member of (list_box, table_view): it lives as long as the link") {
      return *client_;
    }
  }

  reloco::value_ptr<const model_client> client_;
  reloco::cell<item_key> key_{};
  reloco::cell<bool> keyed_{false};
  view_timer later_;            // loads rows asked for while the model told of a change
  reloco::cell<std::size_t> shown_first_{0}; // what the view showed when it last asked
  reloco::cell<std::size_t> shown_count_{0};
  reloco::cell<bool> fetching_{false}; // in show_rows: the model's changes call the view, which calls show_rows again
  reloco::cell<bool> telling_{false};  // in a call to the client, from a model's notification
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "model_link.ipp"
#endif
