// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file memory_backend.hpp
 * @brief `memory_backend`: a headless backend that keeps the last frame and replays queued events. For tests, and
 * for rendering a UI offscreen.
 */

#include "../backend.hpp"
#include "../pixmap.hpp"

#include <reloco/cell.hpp>
#include <reloco/optional.hpp>
#include <reloco/span.hpp>
#include <reloco/utf.hpp>

namespace microview {

class RELOCO_OWNER MICROVIEW_API memory_backend final : public backend {
public:
  ~memory_backend() override;
  memory_backend(const memory_backend &) = delete;
  memory_backend &operator=(const memory_backend &) = delete;
  memory_backend(memory_backend &&) = delete;
  memory_backend &operator=(memory_backend &&) = delete;

  explicit memory_backend(extent size,
                          reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : size_(size), frame_(std::in_place, alloc) {}

  [[nodiscard]] MICROVIEW_API result<void> open() const noexcept override;
  void close() const noexcept override { open_.set(false); }
  [[nodiscard]] extent size() const noexcept override { return size_.get(); }
  [[nodiscard]] capabilities caps() const noexcept override { return caps_.get(); }

  [[nodiscard]] MICROVIEW_API result<void> present(const screen_buffer &frame,
                                                   reloco::optional<const link_table &> links) const noexcept override;
  MICROVIEW_API void show_cursor(point p) const noexcept override;
  void hide_cursor() const noexcept override { cursor_visible_.set(false); }

  /**
   * @brief Returns the queued events in order, then times out (never blocks). Asked to wait forever on an empty
   * queue, it fails with `try_again` instead, so a test that forgot an event ends rather than hangs.
   */
  [[nodiscard]] MICROVIEW_API result<bool> poll_event(event &out, int timeout_ms) const noexcept override;

  MICROVIEW_API void set_clipboard(string_view text) const noexcept override;

  /** @brief Keeps the picture, as an output that shows images would, while `caps().graphics` is not none. */
  // the pixels are kept until release_image, as for any backend.
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) const noexcept override {
    if (caps_.get().graphics == graphics_protocol::none || !detail::image_table<16>::fits(image, cells)) {
      return 0;
    }
    const auto images = images_.borrow_mut();
    if (const std::uint32_t oldest = images->oldest_if_full(); oldest != 0) {
      images->remove(oldest);
    }
    return images->add(image, cells);
  }
  void release_image(std::uint32_t id) const noexcept override { (void)images_.borrow_mut()->remove(id); }

  /** @brief The test's clock: 0 (no double clicks) until `set_now_ms`. */
  [[nodiscard]] std::uint64_t now_ms() const noexcept override { return now_ms_.get(); }

  // ---- test controls ----
  /** @brief Queues @p e for `poll_event`. */
  bool push(const event &e) const noexcept { return queue_.borrow_mut()->push(e); }
  /** @brief Changes the size and queues the resize event. */
  void resize(extent s) const noexcept {
    size_.set(s);
    (void)queue_.borrow_mut()->push(event::resized(s));
  }
  void set_caps(const capabilities &c) const noexcept { caps_.set(c); }
  void set_now_ms(std::uint64_t ms) const noexcept { now_ms_.set(ms); }
  /** @brief The picture attached as @p id and not released, borrowed until the result goes; empty when there is none.
   */
  [[nodiscard]] reloco::cell_ref<reloco::optional<const pixmap &>>
  image(std::uint32_t id) const & noexcept RELOCO_LIFETIMEBOUND {
    return images_.borrow().map([id](const detail::image_table<16> &t) noexcept {
      for (const detail::image_entry &e : t.entries()) {
        if (e.id == id && id != 0) {
          return reloco::optional<const pixmap &>(e.image);
        }
      }
      return reloco::optional<const pixmap &>();
    });
  }
  reloco::cell_ref<reloco::optional<const pixmap &>> image(std::uint32_t id) const && = delete;
  /** @brief How many times the application offered text to the clipboard. */
  [[nodiscard]] int clipboard_sets() const noexcept { return clipboard_sets_.get(); }

  /** @brief The last frame, borrowed until the result goes: do not hold it across a call that presents. */
  [[nodiscard]] reloco::cell_ref<const screen_buffer &> frame() const & noexcept RELOCO_LIFETIMEBOUND {
    return frame_.borrow().map([](const screen_buffer &f) noexcept -> const screen_buffer & { return f; });
  }
  reloco::cell_ref<const screen_buffer &> frame() const && = delete;
  [[nodiscard]] int presents() const noexcept { return presents_.get(); }
  [[nodiscard]] bool is_open() const noexcept { return open_.get(); }
  [[nodiscard]] bool cursor_visible() const noexcept { return cursor_visible_.get(); }
  [[nodiscard]] point cursor() const noexcept { return cursor_.get(); }

  /** @brief The characters of row @p y as UTF-8 into @p out (wide characters once); returns the bytes written. */
  std::size_t row_text(int y, reloco::span<char> out) const noexcept {
    const auto frame = frame_.borrow();
    std::size_t n = 0;
    for (int x = 0; x < frame->size().width; ++x) {
      const cell &c = frame->at({x, y});
      if (c.width == 0) {
        continue;
      }
      const reloco::utf8_encoded e = reloco::encode_utf8(c.ch);
      const string_view units = e.view();
      for (std::size_t i = 0; i < units.size() && n < out.size(); ++i) {
        out[n++] = units[i];
      }
    }
    return n;
  }

private:
  reloco::cell<extent> size_;
  reloco::ref_cell<screen_buffer> frame_;
  reloco::ref_cell<event_queue<64>> queue_{};
  reloco::cell<std::uint64_t> now_ms_{0};
  reloco::cell<int> clipboard_sets_{0};
  reloco::cell<capabilities> caps_{capabilities{color_depth::true_color, true, true}};
  reloco::ref_cell<detail::image_table<16>> images_{};
  reloco::cell<point> cursor_{};
  reloco::cell<int> presents_{0};
  reloco::cell<bool> cursor_visible_{false};
  reloco::cell<bool> open_{false};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "memory_backend.ipp"
#endif
