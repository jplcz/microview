// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "accessibility.hpp"
#include "inspector.hpp"

namespace microview {

namespace detail::inspecting {

inline constexpr int panel_width = 44;
inline constexpr int page = 10;

[[nodiscard]] inline string_view class_name(const view &v) noexcept {
  const char *RELOCO_STATIC_STR const name = v.type().name();
  return name != nullptr ? string_view(name) : string_view("(a class with no name)");
}

[[nodiscard]] inline bool is_char(const event &e, char32_t c) noexcept {
  return e.kind == event_kind::key && e.code == key::character && e.ch == c && e.mods == modifiers::none;
}

} // namespace detail::inspecting

MICROVIEW_INLINE inspector::inspector(application &app) noexcept : app_(app) { app.add_overlay(*this); }

MICROVIEW_INLINE void inspector::show() noexcept {
  if (shown_) {
    return;
  }
  shown_ = true;
  if (!selected_) {
    point origin;
    const reloco::optional<view &> focused = top().focused_leaf(origin);
    selected_ = focused ? focused.as_ptr() : &top();
  }
  app_.overlay_changed();
}

MICROVIEW_INLINE void inspector::hide() noexcept {
  shown_ = false;
  app_.overlay_changed();
}

MICROVIEW_INLINE void inspector::set_damage_shown(bool on) noexcept {
  damage_ = on;
  app_.overlay_changed();
}

MICROVIEW_INLINE void inspector::select(view &v) noexcept {
  selected_ = &v;
  app_.overlay_changed();
}

MICROVIEW_INLINE void inspector::overlay_view_leaving(view &v) noexcept {
  for (reloco::optional<view &> w = selected(); w; w = w->owner()) {
    if (w.as_ptr() == &v) {
      selected_ = v.owner().as_ptr(); // its owner stays on screen
      app_.overlay_changed();
      return;
    }
  }
}

MICROVIEW_INLINE std::size_t inspector::depth_of(const view &v) const noexcept {
  std::size_t depth = 0;
  for (reloco::optional<group &> g = v.owner(); g && g.as_ptr() != &top(); g = g->owner()) {
    ++depth;
  }
  return &v == &top() ? 0 : depth + 1;
}

MICROVIEW_INLINE reloco::optional<view &> inspector::next_of(view &v) const noexcept {
  if (const reloco::optional<group &> g = v.as_group(); g && g->first_child()) {
    return g->first_child();
  }
  reloco::optional<view &> w = v;
  while (w && w.as_ptr() != &top() && !w->next_sibling()) {
    w = w->owner();
  }
  return !w || w.as_ptr() == &top() ? reloco::optional<view &>(top()) : w->next_sibling();
}

MICROVIEW_INLINE reloco::optional<view &> inspector::previous_of(view &v) const noexcept {
  reloco::optional<view &> w{};
  if (&v == &top()) {
    w = top(); // the last of all: down the last children
  } else {
    const reloco::optional<group &> owner = v.owner();
    if (!owner) {
      return top(); // not in the tree: start again at its top
    }
    w = v.previous_sibling();
    if (!w) {
      return owner;
    }
  }
  // The last view inside w, parents before children: its last child's, and so on down.
  for (reloco::optional<group &> g = w->as_group(); g && g->last_child(); g = w->as_group()) {
    w = g->last_child();
  }
  return w;
}

MICROVIEW_INLINE void inspector::step(std::size_t n, bool forward) noexcept {
  for (std::size_t i = 0; i < n && selected_; ++i) {
    selected_ = (forward ? next_of(*selected()) : previous_of(*selected())).as_ptr();
  }
  app_.overlay_changed();
}

MICROVIEW_INLINE void inspector::pick_at(point p) noexcept {
  point origin;
  const reloco::optional<view &> v = top().view_at(p - top().bounds().origin(), origin);
  if (v) {
    select(*v);
  }
}

MICROVIEW_INLINE void inspector::overlay_event(event &e) noexcept {
  const bool toggle = e.kind == event_kind::key && e.code == toggle_ && e.mods == toggle_mods_;
  if (!shown_) {
    if (toggle) {
      show();
      e.clear();
    }
    return;
  }
  // Shown, it takes everything: the views under it see nothing until it hides.
  if (e.kind == event_kind::mouse) {
    if (e.action == mouse_action::press && e.button == mouse_button::left) {
      pick_at(e.pos);
    }
  } else if (toggle || e.is_key(key::escape)) {
    hide();
  } else if (!selected_) {
    selected_ = &top();
  } else if (e.is_key(key::down)) {
    step(1, true);
  } else if (e.is_key(key::up)) {
    step(1, false);
  } else if (e.is_key(key::page_down)) {
    step(detail::inspecting::page, true);
  } else if (e.is_key(key::page_up)) {
    step(detail::inspecting::page, false);
  } else if (e.is_key(key::home)) {
    select(top());
  } else if (e.is_key(key::left)) {
    if (selected()->owner() && selected_.get() != &top()) {
      select(*selected()->owner());
    }
  } else if (e.is_key(key::right)) {
    if (const reloco::optional<group &> g = selected()->as_group(); g && g->first_child()) {
      select(*g->first_child());
    }
  } else if (detail::inspecting::is_char(e, U'f')) {
    point origin;
    if (const reloco::optional<view &> focused = top().focused_leaf(origin)) {
      select(*focused);
    }
  } else if (detail::inspecting::is_char(e, U'd')) {
    set_damage_shown(!damage_);
  } else if (detail::inspecting::is_char(e, U'p')) {
    panel_left_ = !panel_left_;
    app_.overlay_changed();
  }
  if (e.kind != event_kind::resize) {
    e.clear();
  }
}

MICROVIEW_INLINE void inspector::draw_overlay(canvas &screen, const frame_info &frame) noexcept {
  const theme &t = screen.colors();
  if (damage_) {
    for (const rect &r : frame.drawn) {
      screen.shade(r, t.warning);
    }
  }
  if (selected_) {
    const point at = selected()->screen_origin();
    screen.tint(rect::at(at, selected()->size()), style{{}, {}, attr::reverse});
  }
  const extent s = screen.size();
  const int width = s.width < detail::inspecting::panel_width ? s.width : detail::inspecting::panel_width;
  const rect panel{panel_left_ ? 0 : s.width - width, 0, width, s.height};
  screen.fill(panel, U' ', t.menu);
  screen.frame(panel, t.menu_selected);
  (void)screen.text({panel.x + 2, 0}, " Inspector ", t.menu_selected);
  draw_panel(screen.sub({panel.x + 1, 1, panel.width - 2, panel.height - 2}), frame);
}

MICROVIEW_INLINE void inspector::draw_panel(const canvas &panel, const frame_info &frame) noexcept {
  const theme &t = panel.colors();
  const style &st = t.menu;
  const style label = theme::overlay(st, t.muted);
  const int rows = panel.size().height;
  int y = 0;
  // The name of the line at @p row; the column its value starts at.
  const auto line = [&panel, &label](string_view name, int row) noexcept {
    (void)panel.text({0, row}, name, label);
    return 8;
  };
  if (selected_) {
    view &v = *selected();
    (void)panel.text({line("class", y), y++}, detail::inspecting::class_name(v), st);
    const string_view id = namer_ ? namer_(v) : string_view{};
    if (!id.empty()) {
      (void)panel.text({line("id", y), y++}, id, st);
    }
    description said;
    v.describe(said);
    (void)panel.text({line("says", y), y++}, said.empty() ? string_view("-") : said.text(), st);
    const rect b = v.bounds();
    const point at = v.screen_origin();
    (void)panel.print({line("bounds", y), y++}, st, "{},{} {}x{}  on screen {},{}", b.x, b.y, b.width, b.height, at.x,
                      at.y);
    (void)panel.print({line("flags", y), y++}, st, "{}{}{}{}", v.visible() ? "visible" : "hidden",
                      v.focusable() ? " focusable" : "", v.focused() ? " focused" : "",
                      v.has_shadow() ? " shadow" : "");
    const anchor a = v.anchors();
    (void)panel.print({line("layout", y), y++}, st, "size {} weight {}  anchors {}{}{}{}", v.layout_size(),
                      v.layout_weight(), has(a, anchor::left) ? "l" : "-", has(a, anchor::top) ? "t" : "-",
                      has(a, anchor::right) ? "r" : "-", has(a, anchor::bottom) ? "b" : "-");
    (void)panel.text({line("theme", y), y++}, v.own_theme() ? "its own" : "the one around it", st);
    if (!v.tooltip().empty()) {
      (void)panel.text({line("tooltip", y), y++}, v.tooltip(), st);
    }
    if (v.help_context() != 0) {
      (void)panel.print({line("help", y), y++}, st, "topic {}", v.help_context());
    }
  }
  ++y;
  const int footer = 3;
  draw_tree(panel, y, rows - y - footer);
  std::uint64_t cells = 0;
  for (const rect &r : frame.drawn) {
    cells += to_size(r.width) * to_size(r.height);
  }
  (void)panel.print({0, rows - 3}, label, "frame {}: {} areas, {} cells, {} ms", frame.number, frame.drawn.size(),
                    cells, frame.draw_ms);
  (void)panel.text({0, rows - 2}, "Up/Down Left/Right  click: pick", label);
  (void)panel.print({0, rows - 1}, label, "f focused  d drawn {}  p side  Esc", damage_ ? "on" : "off");
}

MICROVIEW_INLINE void inspector::draw_tree(const canvas &panel, int top_row, int rows) noexcept {
  if (rows <= 0 || !selected_) {
    return;
  }
  // The rows before the picked view: about a third of the room, fewer near the top of the tree.
  const int before_wanted = rows / 3;
  reloco::optional<view &> first = selected();
  int before = 0;
  while (before < before_wanted && first.as_ptr() != &top()) {
    first = previous_of(*first);
    ++before;
  }
  const theme &t = panel.colors();
  reloco::optional<view &> v = first;
  for (int row = 0; row < rows && v; ++row) {
    const bool picked = v.as_ptr() == selected_.get();
    const style st = picked ? t.menu_selected : (v->visible() ? t.menu : theme::overlay(t.menu, t.muted));
    const int indent = to_int(depth_of(*v) > 12 ? 12 : depth_of(*v));
    panel.fill({0, top_row + row, panel.size().width, 1}, U' ', st);
    int x = indent;
    x += panel.text({x, top_row + row}, role_of(*v), st);
    const string_view id = namer_ ? namer_(*v) : string_view{};
    if (!id.empty()) {
      x += panel.text({x, top_row + row}, " #", st);
      (void)panel.text({x, top_row + row}, id, st);
    }
    v = next_of(*v);
    if (v.as_ptr() == &top()) {
      break; // round to the start: the tree has been shown
    }
  }
}

} // namespace microview
