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
      : size_(size), frame_(alloc) {}

  [[nodiscard]] MICROVIEW_API result<void> open() noexcept override;
  void close() noexcept override { open_ = false; }
  [[nodiscard]] extent size() const noexcept override { return size_; }
  [[nodiscard]] capabilities caps() const noexcept override { return caps_; }

  [[nodiscard]] MICROVIEW_API result<void> present(const screen_buffer &frame,
                                                   reloco::optional<const link_table &> links) noexcept override;
  MICROVIEW_API void show_cursor(point p) noexcept override;
  void hide_cursor() noexcept override { cursor_visible_ = false; }

  /**
   * @brief Returns the queued events in order, then times out (never blocks). Asked to wait forever on an empty
   * queue, it fails with `try_again` instead, so a test that forgot an event ends rather than hangs.
   */
  [[nodiscard]] MICROVIEW_API result<bool> poll_event(event &out, int timeout_ms) noexcept override;

  MICROVIEW_API void set_clipboard(string_view text) noexcept override;

  /** @brief Keeps the picture, as an output that shows images would, while `caps().graphics` is not none. */
  // the pixels are kept until release_image, as for any backend.
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) noexcept override {
    if (caps_.graphics == graphics_protocol::none || !detail::image_table<16>::fits(image, cells)) {
      return 0;
    }
    if (const std::uint32_t oldest = images_.oldest_if_full(); oldest != 0) {
      images_.remove(oldest);
    }
    return images_.add(image, cells);
  }
  void release_image(std::uint32_t id) noexcept override { (void)images_.remove(id); }

  /** @brief The test's clock: 0 (no double clicks) until `set_now_ms`. */
  [[nodiscard]] std::uint64_t now_ms() const noexcept override { return now_ms_; }

  // ---- test controls ----
  /** @brief Queues @p e for `poll_event`. */
  bool push(const event &e) noexcept { return queue_.push(e); }
  /** @brief Changes the size and queues the resize event. */
  void resize(extent s) noexcept {
    size_ = s;
    (void)queue_.push(event::resized(s));
  }
  void set_caps(const capabilities &c) noexcept { caps_ = c; }
  void set_now_ms(std::uint64_t ms) noexcept { now_ms_ = ms; }
  /** @brief The picture attached as @p id and not released; null when there is none. */
  [[nodiscard]] reloco::value_ptr<const pixmap> image(std::uint32_t id) const & noexcept RELOCO_LIFETIMEBOUND {
    for (const detail::image_entry &e : images_.entries()) {
      if (e.id == id && id != 0) {
        return &e.image;
      }
    }
    return nullptr;
  }
  reloco::value_ptr<const pixmap> image(std::uint32_t id) const && = delete;
  /** @brief How many times the application offered text to the clipboard. */
  [[nodiscard]] int clipboard_sets() const noexcept { return clipboard_sets_; }

  [[nodiscard]] const screen_buffer &frame() const & noexcept RELOCO_LIFETIMEBOUND { return frame_; }
  const screen_buffer &frame() const && = delete;
  [[nodiscard]] int presents() const noexcept { return presents_; }
  [[nodiscard]] bool is_open() const noexcept { return open_; }
  [[nodiscard]] bool cursor_visible() const noexcept { return cursor_visible_; }
  [[nodiscard]] point cursor() const noexcept { return cursor_; }

  /** @brief The characters of row @p y as UTF-8 into @p out (wide characters once); returns the bytes written. */
  template <typename Span> std::size_t row_text(int y, Span &&out) const noexcept {
    std::size_t n = 0;
    for (int x = 0; x < frame_.size().width; ++x) {
      const cell &c = frame_.at({x, y});
      if (c.width == 0) {
        continue;
      }
      const reloco::utf8_encoded e = reloco::encode_utf8(c.ch);
      const string_view units = e.view();
      for (std::size_t i = 0; i < units.size() && n < out.size(); ++i) {
        // Span is the caller's buffer type; n < out.size() is checked above.
        out[n++] = units[i];
      }
    }
    return n;
  }

private:
  extent size_;
  screen_buffer frame_;
  event_queue<64> queue_{};
  std::uint64_t now_ms_{0};
  int clipboard_sets_{0};
  capabilities caps_{color_depth::true_color, true, true};
  detail::image_table<16> images_{};
  point cursor_{};
  int presents_{0};
  bool cursor_visible_{false};
  bool open_{false};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "memory_backend.ipp"
#endif
