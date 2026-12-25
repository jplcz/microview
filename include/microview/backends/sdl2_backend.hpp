// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file sdl2_backend.hpp
 * @brief `sdl2_backend`: a desktop window drawn with the framebuffer renderer. Link `jplcz_microview::sdl2`.
 *
 * The cells are rendered into a `framebuffer_surface` and uploaded as one streaming texture, so no SDL_ttf is
 * needed; supply a `bitmap_font`. Closing the window sends the `quit` command.
 */

#include "../backend.hpp"
#include "framebuffer.hpp"

#include <reloco/cell.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/utf.hpp>

#include <SDL2/SDL.h>

namespace microview {

struct RELOCO_POINTER sdl2_options {
  // SDL takes a C string; the caller keeps it alive until open().
  const char *title{"microview"};
  extent cells{80, 25}; ///< Initial window size, in cells.
  int scale{1};         ///< Pixels per font pixel.
};

namespace detail::sdl2 {

// What a sdl2_backend changes as it draws and reads (Rust: its RefCell's contents), lent per call.
class RELOCO_OWNER backend_state {
public:
  explicit backend_state(const bitmap_font &font RELOCO_LIFETIMEBOUND, const sdl2_options &options = {},
                         reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : options_(options), surface_(font, pixel_format::xrgb8888, alloc) {}
  ~backend_state() { close(); }
  backend_state(const backend_state &) = delete;
  backend_state &operator=(const backend_state &) = delete;

  [[nodiscard]] result<void> open() noexcept {
    RELOCO_UNSAFE("SDL video calls on the handles this backend creates and owns; each is null-checked before use") {
      if (window_ != nullptr) {
        return {};
      }
      if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        return reloco::unexpected(error::unsupported_operation);
      }
      const int scale = options_.scale > 0 ? options_.scale : 1;
      window_ = SDL_CreateWindow(options_.title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                 options_.cells.width * surface_.font().width * scale,
                                 options_.cells.height * surface_.font().height * scale,
                                 SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
      renderer_ = window_ != nullptr ? SDL_CreateRenderer(window_, -1, 0) : nullptr;
      if (renderer_ == nullptr) {
        close();
        return reloco::unexpected(error::unsupported_operation);
      }
      SDL_StartTextInput();
      return resize_to_window();
    }
  }

  void close() noexcept {
    RELOCO_UNSAFE("destroys only the handles open() created, each once, and nulls it after") {
      if (texture_ != nullptr) {
        SDL_DestroyTexture(texture_);
        texture_ = nullptr;
      }
      if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
      }
      if (window_ != nullptr) {
        SDL_StopTextInput();
        SDL_DestroyWindow(window_);
        window_ = nullptr;
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
      }
    }
  }

  [[nodiscard]] extent size() const noexcept { return surface_.cells(); }
  [[nodiscard]] capabilities caps() const noexcept {
    return {color_depth::true_color, true, true, graphics_protocol::pixels};
  }
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) noexcept {
    return surface_.attach_image(image, cells);
  }
  void release_image(std::uint32_t id) noexcept { surface_.release_image(id); }

  void set_clipboard(string_view text) noexcept {
    RELOCO_UNSAFE("copy is text.size() + 1 bytes from SDL_malloc, null-checked, written in bounds and freed once") {
      // SDL wants a C string: copy into SDL's own memory, which it frees nowhere but here.
      // SDL_malloc'd C string, freed below.
      char *const copy = static_cast<char *>(SDL_malloc(text.size() + 1));
      if (copy == nullptr) {
        return;
      }
      // copying into the C buffer SDL takes.
      SDL_memcpy(copy, text.data(), text.size());
      copy[text.size()] = '\0'; // within the size + 1 bytes allocated.
      (void)SDL_SetClipboardText(copy);
      SDL_free(copy);
    }
  }

  [[nodiscard]] bool read_clipboard(const reloco::sink &out) noexcept {
    RELOCO_UNSAFE("SDL's clipboard string is null-checked, read as a C string and freed once") {
      if (SDL_HasClipboardText() == SDL_FALSE) {
        return false;
      }
      // SDL's C string, freed below.
      char *const text = SDL_GetClipboardText();
      if (text == nullptr) {
        return false;
      }
      out.write(string_view(text));
      SDL_free(text);
      return true;
    }
  }

  [[nodiscard]] result<void> present(const screen_buffer &frame,
                                     reloco::optional<const link_table &> /*links*/) noexcept {
    RELOCO_UNSAFE("texture_ and renderer_ are live while open; each dirty rect lies inside the surface, so offset and "
                  "the rect stay within its bytes") {
      auto changed = surface_.render(frame);
      if (!changed) {
        return reloco::unexpected(changed.error());
      }
      if (cursor_visible_) {
        surface_.draw_cursor(cursor_);
      }
      const reloco::span<const std::uint8_t> bytes = surface_.bytes();
      const reloco::span<const rect> dirty = surface_.dirty();
      const int pitch = surface_.pitch();
      for (std::size_t i = 0; i < dirty.size(); ++i) { // only what changed goes to the texture
        const rect r = dirty[i];
        const SDL_Rect area{r.x, r.y, r.width, r.height};
        const std::size_t offset = to_size(r.y) * to_size(pitch) + to_size(r.x) * 4U;
        (void)SDL_UpdateTexture(texture_, &area, bytes.data() + offset, pitch);
      }
      (void)SDL_RenderClear(renderer_);
      (void)SDL_RenderCopy(renderer_, texture_, nullptr, nullptr);
      SDL_RenderPresent(renderer_);
      return {};
    }
  }

  void show_cursor(point p) noexcept {
    cursor_ = p;
    cursor_visible_ = true;
  }
  void hide_cursor() noexcept { cursor_visible_ = false; }

  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) noexcept {
    RELOCO_UNSAFE("e is a local SDL_Event that SDL fills") {
      while (queue_.empty()) {
        SDL_Event e{};
        if (SDL_WaitEventTimeout(&e, timeout_ms < 0 ? -1 : timeout_ms) == 0) {
          return false;
        }
        translate(e);
        timeout_ms = 0; // the rest are only those already queued
      }
      return queue_.pop(out);
    }
  }

private:
  [[nodiscard]] static modifiers mods_of(int m) noexcept {
    modifiers r = modifiers::none;
    if ((m & KMOD_SHIFT) != 0) {
      r = r | modifiers::shift;
    }
    if ((m & KMOD_ALT) != 0) {
      r = r | modifiers::alt;
    }
    if ((m & KMOD_CTRL) != 0) {
      r = r | modifiers::ctrl;
    }
    return r;
  }

  [[nodiscard]] static key key_of(SDL_Keycode k) noexcept {
    switch (k) {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      return key::enter;
    case SDLK_ESCAPE:
      return key::escape;
    case SDLK_BACKSPACE:
      return key::backspace;
    case SDLK_TAB:
      return key::tab;
    case SDLK_INSERT:
      return key::insert;
    case SDLK_DELETE:
      return key::del;
    case SDLK_HOME:
      return key::home;
    case SDLK_END:
      return key::end;
    case SDLK_PAGEUP:
      return key::page_up;
    case SDLK_PAGEDOWN:
      return key::page_down;
    case SDLK_UP:
      return key::up;
    case SDLK_DOWN:
      return key::down;
    case SDLK_LEFT:
      return key::left;
    case SDLK_RIGHT:
      return key::right;
    case SDLK_F1:
      return key::f1;
    case SDLK_F2:
      return key::f2;
    case SDLK_F3:
      return key::f3;
    case SDLK_F4:
      return key::f4;
    case SDLK_F5:
      return key::f5;
    case SDLK_F6:
      return key::f6;
    case SDLK_F7:
      return key::f7;
    case SDLK_F8:
      return key::f8;
    case SDLK_F9:
      return key::f9;
    case SDLK_F10:
      return key::f10;
    case SDLK_F11:
      return key::f11;
    case SDLK_F12:
      return key::f12;
    case SDLK_APPLICATION:
      return key::menu;
    default:
      return key::none;
    }
  }

  // Window coordinates to cells (the window may be scaled or high-DPI).
  [[nodiscard]] point cell_at(float x, float y) const noexcept {
    RELOCO_UNSAFE("window_ is live while open; SDL writes the two ints it is given") {
      int ww = 0;
      int wh = 0;
      SDL_GetWindowSize(window_, &ww, &wh);
      const extent cells = surface_.cells();
      if (ww <= 0 || wh <= 0) {
        return {};
      }
      return {static_cast<int>(x * static_cast<float>(cells.width) / static_cast<float>(ww)),
              static_cast<int>(y * static_cast<float>(cells.height) / static_cast<float>(wh))};
    }
  }

  void translate(const SDL_Event &e) noexcept {
    RELOCO_UNSAFE("e.type names the member of the SDL_Event union SDL filled; each case reads only that member, and "
                  "text input is a NUL-terminated string") {
      switch (e.type) {
      case SDL_QUIT:
        (void)queue_.push(event::make_command(commands::quit));
        break;
      case SDL_WINDOWEVENT:
        if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && resize_to_window()) {
          (void)queue_.push(event::resized(surface_.cells()));
        }
        break;
      case SDL_KEYDOWN: {
        const modifiers m = mods_of(e.key.keysym.mod);
        const SDL_Keycode sym = e.key.keysym.sym;
        const key k = key_of(sym);
        if (k != key::none) {
          (void)queue_.push(event::key_press(k, m));
        } else if ((has(m, modifiers::ctrl) || has(m, modifiers::alt)) && sym >= 'a' && sym <= 'z') {
          (void)queue_.push(event::character(static_cast<char32_t>(sym & 0x7F), m)); // no text input comes for these
          skip_text_ = has(m, modifiers::alt);
        }
        break;
      }
      case SDL_TEXTINPUT:
        if (skip_text_) {
          skip_text_ = false;
          break;
        }
        for (string_view text(e.text.text); !text.empty();) {
          const reloco::utf_decoded d = reloco::decode_utf8(text, 0);
          (void)queue_.push(event::character(d.valid ? d.code_point : U'�'));
          text = text.substr(d.length);
        }
        break;
      case SDL_MOUSEBUTTONDOWN:
      case SDL_MOUSEBUTTONUP: {
        mouse_button b = mouse_button::none;
        if (e.button.button == SDL_BUTTON_LEFT) {
          b = mouse_button::left;
        } else if (e.button.button == SDL_BUTTON_MIDDLE) {
          b = mouse_button::middle;
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
          b = mouse_button::right;
        }
        (void)queue_.push(event::mouse(e.type == SDL_MOUSEBUTTONDOWN ? mouse_action::press : mouse_action::release, b,
                                       cell_at(static_cast<float>(e.button.x), static_cast<float>(e.button.y)),
                                       mods_of(SDL_GetModState())));
        break;
      }
      case SDL_MOUSEMOTION: {
        const point p = cell_at(static_cast<float>(e.motion.x), static_cast<float>(e.motion.y));
        if (p != last_mouse_) { // one event per cell: a drag, or the pointer passing over (hover)
          last_mouse_ = p;
          (void)queue_.push(
              event::mouse(mouse_action::move, e.motion.state != 0 ? mouse_button::left : mouse_button::none, p));
        }
        break;
      }
      case SDL_MOUSEWHEEL:
        if (e.wheel.y != 0) {
          int mx = 0;
          int my = 0;
          (void)SDL_GetMouseState(&mx, &my);
          (void)queue_.push(event::mouse(mouse_action::press,
                                         e.wheel.y > 0 ? mouse_button::wheel_up : mouse_button::wheel_down,
                                         cell_at(static_cast<float>(mx), static_cast<float>(my))));
        }
        break;
      default:
        break;
      }
    }
  }

  [[nodiscard]] result<void> resize_to_window() noexcept {
    RELOCO_UNSAFE("window_ and renderer_ are live while open; the old texture is destroyed once and replaced") {
      int w = 0;
      int h = 0;
      if (SDL_GetRendererOutputSize(renderer_, &w, &h) != 0) {
        SDL_GetWindowSize(window_, &w, &h);
      }
      const int scale = options_.scale > 0 ? options_.scale : 1;
      if (const auto r = surface_.resize(w / scale, h / scale); !r) {
        return r;
      }
      if (texture_ != nullptr) {
        SDL_DestroyTexture(texture_);
      }
      const extent px = surface_.pixel_size();
      texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING,
                                   px.width > 0 ? px.width : 1, px.height > 0 ? px.height : 1);
      if (texture_ == nullptr) {
        return reloco::unexpected(error::allocation_failed);
      }
      (void)SDL_SetTextureScaleMode(texture_, SDL_ScaleModeNearest);
      return {};
    }
  }

  // SDL handles: interop with a C library.
  sdl2_options options_;
  framebuffer_surface surface_;
  event_queue<64> queue_{};
  SDL_Window *window_{nullptr};     // an SDL handle this backend owns.
  SDL_Renderer *renderer_{nullptr}; // an SDL handle this backend owns.
  SDL_Texture *texture_{nullptr};   // an SDL handle this backend owns.
  point cursor_{};
  point last_mouse_{-1, -1};
  bool cursor_visible_{false};
  bool skip_text_{false};
};

} // namespace detail::sdl2

/** @brief Shared, as every `backend`: its state is in a `ref_cell` lent to each call. */
class sdl2_backend final : public backend {
public:
  explicit sdl2_backend(const bitmap_font &font RELOCO_LIFETIMEBOUND, const sdl2_options &options = {},
                        reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : s_(std::in_place, font, options, alloc) {}
  ~sdl2_backend() override = default;
  sdl2_backend(const sdl2_backend &) = delete;
  sdl2_backend &operator=(const sdl2_backend &) = delete;
  sdl2_backend(sdl2_backend &&) = delete;
  sdl2_backend &operator=(sdl2_backend &&) = delete;

  [[nodiscard]] result<void> open() const noexcept override { return s_.borrow_mut()->open(); }
  void close() const noexcept override { s_.borrow_mut()->close(); }
  [[nodiscard]] extent size() const noexcept override { return s_.borrow()->size(); }
  [[nodiscard]] capabilities caps() const noexcept override { return s_.borrow()->caps(); }
  [[nodiscard]] result<void> present(const screen_buffer &frame,
                                     reloco::optional<const link_table &> links) const noexcept override {
    return s_.borrow_mut()->present(frame, links);
  }
  void show_cursor(point p) const noexcept override { s_.borrow_mut()->show_cursor(p); }
  void hide_cursor() const noexcept override { s_.borrow_mut()->hide_cursor(); }
  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) const noexcept override {
    return s_.borrow_mut()->poll_event(out, timeout_ms);
  }
  void set_clipboard(string_view text) const noexcept override { s_.borrow_mut()->set_clipboard(text); }
  [[nodiscard]] bool read_clipboard(const reloco::sink &out) const noexcept override {
    return s_.borrow_mut()->read_clipboard(out);
  }
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) const noexcept override {
    return s_.borrow_mut()->attach_image(image, cells);
  }
  void release_image(std::uint32_t id) const noexcept override { s_.borrow_mut()->release_image(id); }

private:
  reloco::ref_cell<detail::sdl2::backend_state> s_;
};

} // namespace microview
