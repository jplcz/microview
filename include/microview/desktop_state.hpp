// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file desktop_state.hpp
 * @brief Saving the desktop's layout (where each window is, whether it is open or zoomed, their order and which has
 * the focus) as JSON, and laying the desktop out again from it, with reloco's `RELOCO_JSON_FIELDS`.
 *
 * @code
 * microview::tracked_window windows[] = {{"editor", editor_window}, {"log", log_window}};
 * static microview::desktop_state work; // ~3 KB: keep it off the stack
 *
 * reloco::array<char, 4096> text{};
 * auto n = microview::save_desktop(app, windows, work, text.as_span()); // {"version":1,"windows":[...],...}
 * ...
 * if (!microview::load_desktop(app, windows, string_view(text.data(), *n), work)) { use_the_default_layout(); }
 * @endcode
 *
 * Windows are known by an id you give them, so a title can change between runs; windows the state does not name are
 * left as they are, and ids it names that you do not track are skipped. Bounds are fitted to the desktop as it is
 * now, so a layout saved on a bigger screen still shows every window. Everything is fixed-capacity, so neither
 * saving nor loading allocates: at most 32 windows, ids of at most 32 bytes.
 */

#include "application.hpp"
#include "config.hpp"
#include "views/window.hpp"

#include <reloco/inline_string.hpp>
#include <reloco/inline_vector.hpp>
#include <reloco/json_serialize.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief A window whose layout is saved, under @p id. */
struct RELOCO_POINTER RELOCO_COPYABLE tracked_window {
  string_view id{};
  reloco::value_ptr<window> target{};

  tracked_window() = default;
  tracked_window(string_view i, window &w RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept : id(i), target(&w) {}
};

/** @brief One window in a saved layout. */
struct RELOCO_COPYABLE window_state {
  reloco::inline_string<32> id{};
  int x{0};
  int y{0};
  int width{0};
  int height{0};
  bool open{false};
  bool zoomed{false};
  int z{0}; ///< 0 at the bottom.
};

/** @brief A saved layout; the version is 1. */
struct RELOCO_COPYABLE desktop_state {
  std::uint32_t version{1};
  reloco::inline_vector<window_state, 32> windows{};
  reloco::inline_string<32> focused{}; ///< The id of the focused window; empty for none tracked.
};

// NOLINTNEXTLINE(reloco-no-raw-pointer): reloco's macro declares ADL tag functions taking `const Type *`.
RELOCO_JSON_FIELDS_WITH_DEFAULTS(window_state, id, x, y, width, height, open, zoomed, z)
// NOLINTNEXTLINE(reloco-no-raw-pointer): reloco's macro declares ADL tag functions taking `const Type *`.
RELOCO_JSON_FIELDS_WITH_DEFAULTS(desktop_state, version, windows, focused)

/** @brief Fills @p out with the layout of @p windows on @p app's desktop. */
MICROVIEW_API void capture_desktop(application &app, reloco::span<const tracked_window> windows,
                                   desktop_state &out) noexcept;
/** @brief Lays @p windows out on @p app's desktop as @p state says. */
MICROVIEW_API void apply_desktop(application &app, reloco::span<const tracked_window> windows,
                                 const desktop_state &state) noexcept;

/** @brief Captures the layout into @p work and writes it as JSON into @p out; returns the length written. */
[[nodiscard]] inline result<std::size_t> save_desktop(application &app, reloco::span<const tracked_window> windows,
                                                      desktop_state &work, reloco::span<char> out,
                                                      int indent = -1) noexcept {
  capture_desktop(app, windows, work);
  return reloco::write_json(work, out, indent);
}

/**
 * @brief Reads a layout from @p json into @p work and applies it. On a failure (bad JSON, or a version other than
 * 1) nothing changes.
 */
[[nodiscard]] inline result<void> load_desktop(application &app, reloco::span<const tracked_window> windows,
                                               string_view json, desktop_state &work) noexcept {
  work = desktop_state{};
  if (const auto r = reloco::read_json(json, work); !r) {
    return r;
  }
  if (work.version != 1) {
    return reloco::unexpected(error::unsupported_operation);
  }
  apply_desktop(app, windows, work);
  return {};
}

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "desktop_state.ipp"
#endif
