// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "application.hpp"

namespace microview {

namespace detail {
inline constexpr string_view focus_hints_hint = "Press a mark to focus its control; any other key goes back";

// The mark of the @p i-th control: 1-9, then a-z; none past those.
inline constexpr reloco::array<char32_t, 35> focus_hint_marks = []() noexcept {
  reloco::array<char32_t, 35> marks{};
  char32_t mark = U'1';
  for (std::size_t i = 0; i < marks.size(); ++i, ++mark) {
    marks[i] = i == 9 ? (mark = U'a') : mark;
  }
  return marks;
}();

[[nodiscard]] constexpr char32_t focus_hint_mark(std::size_t i) noexcept {
  return i < focus_hint_marks.size() ? focus_hint_marks[i] : U'\0';
}

// The tooltip of @p v, or of the first view around it that has one.
[[nodiscard]] inline string_view tooltip_of(const view &v) noexcept {
  if (!v.tooltip().empty()) {
    return v.tooltip();
  }
  for (reloco::optional<group &> g = v.owner(); g; g = g->owner()) {
    if (!g->tooltip().empty()) {
      return g->tooltip();
    }
  }
  return {};
}
} // namespace detail

MICROVIEW_INLINE application::~application() {
  while (const reloco::optional<popup &> p = popup_ref()) { // open popups and dialogs outliving it forget it
    close_popup(*p);
  }
  while (const reloco::optional<dialog &> d = modal_ref()) {
    close(*d);
  }
  while (const reloco::optional<frame_overlay &> o = overlays_.front()) { // overlays outliving it forget it
    remove_overlay(*o);
  }
  while (const reloco::optional<view_watcher &> w = watchers_.front()) {
    remove_watcher(*w);
  }
  running_ = false;
  timers_.clear();
  backend_.close();
}

MICROVIEW_INLINE void application::open_popup(popup &p, point screen_pos, end_handler done) noexcept {
  const extent screen = root_.size();
  const rect fp = rect::at(screen_pos, p.size());
  const int extra_w = p.has_shadow() ? 2 : 0;
  const int extra_h = p.has_shadow() ? 1 : 0;
  const int x = fp.right() + extra_w > screen.width ? screen.width - fp.width - extra_w : fp.x;
  const int y = fp.bottom() + extra_h > screen.height ? screen.height - fp.height - extra_h : fp.y;
  p.set_bounds({x > 0 ? x : 0, y > 0 ? y : 0, fp.width, fp.height});
  p.restart();
  p.on_end_ = std::move(done);
  p.open_ = true;
  popups_.push_back(p);
  root_.insert(p);
  root_.focus(p);
}

MICROVIEW_INLINE void application::close_popup(popup &p) noexcept {
  if (!p.open_) {
    return;
  }
  p.on_end_ = {};
  popups_.remove(p);
  p.open_ = false;
  root_.remove(p);
  root_.focus(popup_ref() ? static_cast<view &>(*popup_ref()) : static_cast<view &>(desktop_));
}

MICROVIEW_INLINE bool application::add_timer(view_timer &t) noexcept {
  if (backend_.now_ms() == 0) {
    return false;
  }
  timers_.push_front(t); // off any other host's list first
  return true;
}

MICROVIEW_INLINE int application::next_timer_ms() const noexcept {
  if (timers_.empty()) {
    return -1;
  }
  std::uint64_t first = UINT64_MAX;
  for (reloco::optional<view_timer &> q = timers_.front(); q; q = timers_.next(*q)) {
    first = q->deadline_ms_ < first ? q->deadline_ms_ : first;
  }
  const std::uint64_t now = backend_.now_ms();
  return reloco::checked_cast<int>(first > now ? first - now : 0U).unwrap_or(INT_MAX);
}

MICROVIEW_INLINE bool application::fire_timers() noexcept {
  const std::uint64_t now = backend_.now_ms();
  bool fired = false;
  for (;;) {
    reloco::optional<view_timer &> due{};
    for (reloco::optional<view_timer &> q = timers_.front(); q; q = timers_.next(*q)) {
      if (q->deadline_ms_ <= now) {
        due = q;
        break;
      }
    }
    if (!due) {
      break;
    }
    fired = true;
    timers_.remove(*due);
    if (due->repeat_) {
      const std::uint64_t every = reloco::checked_cast<std::uint64_t>(due->interval_ms_).unwrap_or(1U);
      due->deadline_ms_ = due->deadline_ms_ + every > now ? due->deadline_ms_ + every : now + every;
      timers_.push_front(*due); // relinked without add_timer's clock check
    }
    if (due->handler_) {
      due->handler_(); // may stop, restart or destroy the timer: nothing of *due afterwards
    }
    close_finished();
  }
  return fired;
}

MICROVIEW_INLINE reloco::optional<popup &> application::open_menu(reloco::span<const menu_item> items, point screen_pos,
                                                                  end_handler done) noexcept {
  if (menu_popup_.is_open() || items.empty()) {
    return reloco::nullopt;
  }
  menu_popup_.set_items(items);
  open_popup(menu_popup_, screen_pos, std::move(done));
  return menu_popup_;
}

MICROVIEW_INLINE reloco::optional<popup &> application::open_list(reloco::span<const string_view> items, int width,
                                                                  int rows, std::size_t current, point screen_pos,
                                                                  pick_handler done) noexcept {
  if (list_popup_.is_open() || items.empty()) {
    return reloco::nullopt;
  }
  list_popup_.configure(items, width, rows);
  list_popup_.set_current(current);
  list_done_ = std::move(done);
  open_popup(list_popup_, screen_pos, [this](command_id c) noexcept {
    pick_handler handler = std::exchange(list_done_, pick_handler{});
    if (handler) {
      handler(c == commands::ok ? list_popup_.current() : no_pick);
    }
  });
  return list_popup_;
}

MICROVIEW_INLINE void application::copy_to_clipboard(string_view text) noexcept {
  clipboard_.clear();
  if (clipboard_.try_reserve(text.size())) {
    for (const char ch : text) {
      (void)clipboard_.try_push_back(ch);
    }
  }
  backend_.set_clipboard(text);
}

MICROVIEW_INLINE string_view application::clipboard() noexcept {
  reloco::vector<char> fresh(clipboard_.get_allocator());
  reloco::sink into;
  into.ctx = &fresh;
  into.write_fn = &append_to;
  if (backend_.read_clipboard(into)) {
    clipboard_ = std::move(fresh);
  }
  return clipboard_.empty() ? string_view() : string_view(clipboard_.data(), clipboard_.size());
}

MICROVIEW_INLINE reloco::span<const key_binding> application::edit_key_bindings() const noexcept {
  return edit_key_bindings_;
}

MICROVIEW_INLINE result<std::size_t> application::pump(std::size_t limit) noexcept {
  std::size_t handled = 0;
  event e;
  while (handled < limit && running_) {
    const auto got = backend_.poll_event(e, 0);
    if (!got) {
      return reloco::unexpected(got.error());
    }
    if (!*got) {
      break;
    }
    dispatch(e);
    ++handled;
  }
  const bool fired = running_ && fire_timers();
  if (const graphics_protocol g = backend_.caps().graphics; g != graphics_) {
    graphics_ = g; // pictures drawn with half blocks may be shown otherwise now (the terminal said, late)
    invalidate();
  }
  if (backend_.take_redraw()) {
    invalidate(); // the output's own copy of the screen is gone (an inline terminal's rows moved)
  }
  if (handled > 0 || fired || !damage_.rects().empty() || overlay_dirty_) {
    if (const auto r = render(); !r) {
      return reloco::unexpected(r.error());
    }
  }
  return handled;
}

MICROVIEW_INLINE void application::stop() noexcept {
  running_ = false;
  popups_.for_each_reverse([](popup &p) noexcept {
    if (!p.done()) {
      p.finish(0);
    }
  });
  modals_.for_each_reverse([](dialog &d) noexcept {
    if (!d.ended()) {
      d.end(commands::cancel);
    }
  });
  close_finished();
  backend_.close();
}

MICROVIEW_INLINE result<void> application::render() noexcept {
  announce();
  if (hints_root_) {
    status_.set_hint(detail::focus_hints_hint);
  } else if (help_) {
    status_.set_hint(help_ref()->hint(focused_help_context()));
  } else if (status_.hint().data() == detail::focus_hints_hint.data()) {
    status_.set_hint({});
  }
  if (frame_.size() != backend_.size()) {
    if (const auto r = frame_.resize(backend_.size()); !r) {
      return r;
    }
    links_.clear(); // every cell is drawn again
    damage_.clear();
    damage_.add(frame_.bounds());
  }
  reloco::array<rect, damage_rects> areas{}; // taken out first: a view invalidating while drawing waits a frame
  const reloco::span<const rect> pending = damage_.rects();
  const std::size_t count = pending.size();
  for (std::size_t i = 0; i < count; ++i) {
    areas[i] = pending[i];
  }
  damage_.clear();
  const theme &colors = theme_ ? *theme_ref() : default_theme;
  const std::uint64_t started = now_ms();
  for (std::size_t i = 0; i < count; ++i) {
    canvas screen = canvas(frame_, colors).with_links(links_).clipped(widen(areas[i]));
    root_.draw(screen);
  }
  draw_overlays(colors);
  ++frames_;
  overlay_dirty_ = false;
  // Overlays draw into a copy, so what they cover is the views' again next frame without drawing them.
  bool overlaid = false;
  overlays_.for_each([&overlaid](frame_overlay &o) noexcept { overlaid = overlaid || o.overlay_shown(); });
  if (overlaid && overlay_frame_.assign(frame_)) {
    const std::uint64_t now = now_ms();
    const frame_info info{reloco::span<const rect>(areas.data(), count), frames_, now - started, now};
    canvas screen = canvas(overlay_frame_, colors).with_links(links_);
    overlays_.for_each([&screen, &info](frame_overlay &o) noexcept {
      if (o.overlay_shown()) {
        o.draw_overlay(screen, info);
      }
    });
  } else {
    overlaid = false;
  }
  point origin;
  const reloco::optional<group &> focus_root =
      popup_ref() ? reloco::optional<group &>(popup_ref()) : reloco::optional<group &>(desktop_);
  const reloco::optional<view &> leaf = menu_open() ? reloco::nullopt : focus_root->focused_leaf(origin);
  const reloco::optional<point> at = leaf ? leaf->cursor() : reloco::optional<point>();
  if (at.has_value()) {
    backend_.show_cursor(focus_root->bounds().origin() + origin + *at);
  } else {
    backend_.hide_cursor();
  }
  const result<void> shown = backend_.present(overlaid ? overlay_frame_ : frame_, links_);
  if (!links_.empty()) { // the backend has the frame: links no cell shows any more go, and their numbers come free
    links_.keep(link_table::used_in(frame_) | (overlaid ? link_table::used_in(overlay_frame_) : std::uint64_t{0}));
  }
  return shown;
}

MICROVIEW_INLINE std::uint32_t application::attach_image(const pixmap &image, extent cells) noexcept {
  return backend_.attach_image(image, cells);
}

MICROVIEW_INLINE void application::release_image(std::uint32_t id) noexcept { backend_.release_image(id); }

MICROVIEW_INLINE view_watcher::~view_watcher() {
  if (app_) {
    watcher_host()->remove_watcher(*this);
  }
}

MICROVIEW_INLINE void application::add_watcher(view_watcher &w) noexcept {
  if (w.app_) {
    w.watcher_host()->remove_watcher(w);
  }
  RELOCO_UNSAFE(
      "~application takes every watcher off, clearing app_, and a watcher leaves as it goes: app_ is null or live") {
    w.app_ = this;
  }
  watchers_.push_front(w);
}

MICROVIEW_INLINE void application::remove_watcher(view_watcher &w) noexcept {
  if (w.app_.get() != this) {
    return;
  }
  watchers_.remove(w);
  w.app_ = nullptr;
}

MICROVIEW_INLINE void application::view_value_changed(view &v) noexcept {
  watchers_.for_each([&v](view_watcher &w) noexcept { w.watched_value_changed(v); }); // one may leave as it hears
}

MICROVIEW_INLINE frame_overlay::~frame_overlay() {
  if (app_) {
    overlay_host()->remove_overlay(*this);
  }
}

MICROVIEW_INLINE void application::add_overlay(frame_overlay &o) noexcept {
  if (o.app_) {
    o.overlay_host()->remove_overlay(o);
  }
  // Drawn in order: the one added last goes last, on top; events go the same way, so it sees them after.
  overlay_dirty_ = true;
  RELOCO_UNSAFE(
      "~application takes every overlay off, clearing app_, and an overlay leaves as it goes: app_ is null or live") {
    o.app_ = this;
  }
  overlays_.push_back(o);
}

MICROVIEW_INLINE void application::remove_overlay(frame_overlay &o) noexcept {
  if (o.app_.get() != this) {
    return;
  }
  overlays_.remove(o);
  o.app_ = nullptr;
  overlay_dirty_ = true;
}

MICROVIEW_INLINE void application::close(dialog &d) noexcept {
  if (!d.open_) {
    return;
  }
  d.on_end_ = {};
  if (!d.ended()) {
    d.end(commands::cancel);
  }
  modals_.remove(d);
  d.open_ = false;
  desktop_.remove(d);
}

MICROVIEW_INLINE void application::handle_unhandled(event &e) noexcept {
  if (e.is_command(commands::quit)) {
    e.clear();
    quit();
  } else if (!modal_ref() && e.is_command(commands::next_window)) {
    e.clear();
    desktop_.focus_next(true);
  } else if (!modal_ref() && e.is_command(commands::previous_window)) {
    e.clear();
    desktop_.focus_next(false);
  } else if (e.is_command(commands::help)) {
    e.clear();
    if (help_) {
      help_ref()->show_help(focused_help_context());
    }
  } else if (!modal_ref() && e.is_command(commands::window_list)) {
    e.clear();
    show_window_list();
  } else if (e.is_command(commands::command_palette)) {
    e.clear();
    show_palette();
  } else if (e.is_command(commands::context_menu)) {
    e.clear();
    (void)open_context_menu();
  } else if (e.is_command(commands::focus_hints)) {
    e.clear();
    show_focus_hints();
  }
}

MICROVIEW_INLINE void application::show_palette() noexcept {
  if (palette_.is_open()) {
    return;
  }
  const reloco::span<const menu_item> menus = menu_ ? menu_ref()->menus() : reloco::span<const menu_item>{};
  (void)palette_.set_entries(palette_entries_, menus);
  if (palette_.shown().empty()) {
    return;
  }
  const extent area = desktop_.size();
  const int width = area.width > 60 ? 60 : area.width;
  const int rows = area.height > 8 ? (area.height - 6 < 12 ? area.height - 6 : 12) : 2;
  palette_.configure(width, rows);
  const point at = desktop_.bounds().origin() + point{(area.width - palette_.size().width) / 2, 1};
  open_popup(palette_, at, [this](command_id c) noexcept {
    if (c != 0) {
      event e = event::make_command(c);
      finish(e);
    }
  });
}

MICROVIEW_INLINE void application::show_window_list() noexcept {
  if (list_popup_.is_open()) {
    return;
  }
  reloco::vector<string_view> titles(clipboard_.get_allocator());
  reloco::vector<reloco::value_ptr<window>> windows(clipboard_.get_allocator());
  bool ok = true;
  desktop_.for_each([&titles, &windows, &ok](view &v) noexcept {
    if (const reloco::optional<window &> w = v.as_window(); w && v.visible()) {
      ok = ok && titles.try_push_back(w->title()).has_value() && windows.try_push_back(w.as_ptr()).has_value();
    }
  });
  if (!ok || titles.empty()) {
    return;
  }
  // for_each runs bottom to top: show the topmost first.
  for (std::size_t i = 0, j = titles.size() - 1; i < j; ++i, --j) {
    const string_view ti = titles[i];
    const string_view tj = titles[j];
    titles[i] = tj;
    titles[j] = ti;
    const reloco::value_ptr<window> wi = windows[i];
    const reloco::value_ptr<window> wj = windows[j];
    windows[i] = wj;
    windows[j] = wi;
  }
  int width = 10;
  for (const string_view t : titles) {
    width = text_width(t) + 3 > width ? text_width(t) + 3 : width;
  }
  const extent area = desktop_.size();
  width = width > area.width ? area.width : width;
  const int rows = area.height > 4 ? area.height - 4 : 1;
  const point at = desktop_.bounds().origin() + point{(area.width - width) / 2, 2};
  window_titles_ = std::move(titles);
  window_list_ = std::move(windows);
  (void)open_list(reloco::span<const string_view>(window_titles_.data(), window_titles_.size()), width, rows, 0, at,
                  [this](std::size_t i) noexcept { pick_window(i); });
}

MICROVIEW_INLINE rect application::widen(rect r) const noexcept {
  r = rect{r.x - 1, r.y, r.width + 2, r.height}.intersect(frame_.bounds());
  if (r.empty()) {
    return r;
  }
  bool grow_left = false;
  bool grow_right = false;
  for (int y = r.y; y < r.bottom(); ++y) {
    grow_left = grow_left || (r.x > 0 && frame_.at({r.x, y}).width == 0);
    grow_right = grow_right || (r.right() < frame_.size().width && frame_.at({r.right() - 1, y}).width == 2);
  }
  return {grow_left ? r.x - 1 : r.x, r.y, r.width + (grow_left ? 1 : 0) + (grow_right ? 1 : 0), r.height};
}

MICROVIEW_INLINE void application::announce() noexcept {
  if (!announcer_) {
    return;
  }
  point origin;
  const reloco::optional<view &> top = popup_ref() ? reloco::optional<view &>(popup_ref()) : desktop_.current();
  reloco::optional<view &> leaf{};
  description now;
  if (menu_open()) {
    leaf = menu_ref();
    menu_ref()->describe(now);
  } else {
    const reloco::optional<group &> root =
        popup_ref() ? reloco::optional<group &>(popup_ref()) : reloco::optional<group &>(desktop_);
    leaf = root->focused_leaf(origin);
    if (leaf && leaf.as_ptr() != top.as_ptr()) {
      if (const reloco::optional<group &> o = leaf->owner()) {
        o->for_each([&now, &leaf](view &v) noexcept {
          if (v.names().as_ptr() == leaf.as_ptr()) {
            v.describe(now);
          }
        });
      }
      leaf->describe(now);
    }
  }
  const bool new_top = top.as_ptr() != announced_top_.get();
  if (!new_top && leaf.as_ptr() == announced_leaf_.get() && now.text() == announced_.text()) {
    return;
  }
  announced_top_ = top.as_ptr();
  announced_leaf_ = leaf.as_ptr();
  announced_ = now;
  description line;
  if (new_top && top) {
    top->describe(line);
    if (top.as_ptr() == modal_ref().as_ptr()) {
      if (const reloco::optional<group &> g = top->as_group()) {
        g->for_each([&line](view &v) noexcept {
          if (!v.focusable() && !v.names()) {
            v.describe(line); // the dialog's texts: a message box's message
          }
        });
      }
    }
  }
  line.add(now.text());
  if (!line.empty()) {
    announcer_(line.text());
  }
}

MICROVIEW_INLINE void application::pick_window(std::size_t i) noexcept {
  // The list was made when it opened: its windows are found again on the desktop, not followed (one may be gone).
  const view *wanted = i < window_list_.size() ? window_list_[i].get() : nullptr;
  reloco::optional<view &> w{};
  desktop_.for_each([&w, wanted](view &v) noexcept {
    if (&v == wanted) {
      w = v;
    }
  });
  window_titles_.clear();
  window_list_.clear();
  if (w) {
    desktop_.bring_to_front(*w);
    desktop_.focus(*w);
  }
}

MICROVIEW_INLINE void application::close_finished() noexcept {
  while (popup_ref() && popup_ref()->done()) {
    const reloco::optional<popup &> p = popup_ref();
    popups_.remove(*p);
    p->open_ = false;
    root_.remove(*p);
    root_.focus(popup_ref() ? static_cast<view &>(*popup_ref()) : static_cast<view &>(desktop_));
    end_handler handler = std::move(p->on_end_);
    p->on_end_ = {};
    if (handler) {
      handler(p->result());
    }
  }
  while (modal_ref() && modal_ref()->ended()) {
    const reloco::optional<dialog &> d = modal_ref();
    modals_.remove(*d);
    d->open_ = false;
    desktop_.remove(*d);
    end_handler handler = std::move(d->on_end_);
    d->on_end_ = {};
    if (handler) {
      handler(d->result());
    }
  }
}

MICROVIEW_INLINE void application::layout(extent s) noexcept {
  root_.set_bounds({0, 0, s.width, s.height});
  const int status_h = s.height > 1 ? 1 : 0;
  const int menu_h = menu_ && s.height > 2 ? 1 : 0;
  if (menu_) {
    menu_ref()->set_bounds({0, 0, s.width, menu_h});
  }
  desktop_.set_bounds({0, menu_h, s.width, s.height - menu_h - status_h});
  status_.set_bounds({0, s.height - status_h, s.width, status_h});
}

MICROVIEW_INLINE void application::count_clicks(event &e) noexcept {
  if (e.kind != event_kind::mouse || e.action != mouse_action::press || e.button == mouse_button::wheel_up ||
      e.button == mouse_button::wheel_down) {
    return;
  }
  const std::uint64_t now = backend_.now_ms();
  const bool again =
      now != 0 && e.button == last_button_ && e.pos == last_press_ && now - last_press_ms_ <= double_click_ms_;
  clicks_ = !again ? std::uint8_t{1} : (clicks_ >= 2 ? std::uint8_t{3} : std::uint8_t{2});
  last_button_ = e.button;
  last_press_ = e.pos;
  last_press_ms_ = now;
  e.clicks = clicks_;
}

MICROVIEW_INLINE void application::route(event &e) noexcept {
  count_clicks(e);
  if (e.kind == event_kind::resize) {
    menu_close();
    if (popup_ref()) {
      popup_ref()->finish(0);
    }
    end_focus_hints();
    track_pointer({-1, -1});
    layout(e.size);
    return;
  }
  if (e.kind == event_kind::key) {
    hide_tooltip();
    if (hints_root_) {
      pick_focus_hint(e);
      return;
    }
  }
  if (e.kind == event_kind::mouse) {
    end_focus_hints();
    const bool covered = popup_ref() || menu_open(); // they take the mouse: nothing below is hovered
    track_pointer(covered ? point{-1, -1} : e.pos);
    if (e.action == mouse_action::press) {
      hide_tooltip();
    }
    if (!covered && e.action == mouse_action::move && e.button == mouse_button::none) {
      return; // the pointer passing over: hover only (views take moves as drags); an open menu or popup follows it
    }
  }
  if (popup_ref()) {
    if (e.kind == event_kind::mouse) {
      e.pos = e.pos - popup_ref()->bounds().origin();
    }
    popup_ref()->handle_popup_event(e); // takes everything
    return;
  }
  if (menu_open()) {
    menu_ref()->handle_menu_event(e); // takes everything; a picked item leaves its command
    finish(e);
    return;
  }
  if (menu_ && !modal_ref() && e.kind == event_kind::mouse && menu_ref()->bounds().contains(e.pos)) {
    e.pos = e.pos - menu_ref()->bounds().origin();
    menu_ref()->handle_event(e);
    finish(e);
    return;
  }
  if (modal_ref() && e.kind == event_kind::mouse &&
      !modal_ref()->bounds().moved(desktop_.bounds().origin()).contains(e.pos) && e.action == mouse_action::press) {
    return; // a modal dialog takes all input
  }
  if (const command_id global = bound_command(key_bindings_, e, binding_scope::global); global != 0) {
    e = event::make_command(global); // before any view sees the key
  }
  if (e.kind == event_kind::mouse && !desktop_.bounds().contains(e.pos)) {
    e.pos = e.pos - status_.bounds().origin(); // in the status line's own coordinates
    status_.handle_event(e);
    if (e.kind == event_kind::key) {
      route(e); // a key hint was clicked: its key goes where a typed one would
      return;
    }
  } else {
    if (e.kind == event_kind::mouse) {
      e.pos = e.pos - desktop_.bounds().origin(); // in the desktop's coordinates: below the menu bar, if any
    }
    desktop_.handle_event(e);
  }
  if (menu_ && !modal_ref() && e.kind == event_kind::key) {
    menu_ref()->handle_hotkey(e); // F10, Alt+F: may open a menu or send a command
    if (e.kind == event_kind::command) {
      finish(e);
      return;
    }
  }
  if (const command_id bound = bound_command(key_bindings_, e, binding_scope::unhandled); bound != 0) {
    e = event::make_command(bound); // a key no view took: its command goes the way a button's does
    finish(e);
    return;
  }
  if (!e.empty()) {
    handle_unhandled(e);
  }
}

MICROVIEW_INLINE help_provider::~help_provider() = default;

MICROVIEW_INLINE application::screen_root::~screen_root() = default;

MICROVIEW_INLINE void application::show_focus_hints() noexcept {
  if (popup_ref() || menu_open()) {
    return;
  }
  const reloco::optional<view &> top = modal_ref() ? reloco::optional<view &>(modal_ref()) : desktop_.current();
  const reloco::optional<group &> root = top ? top->as_group() : reloco::nullopt;
  if (!root) {
    return;
  }
  std::size_t stops = 0;
  root->for_each_focus_stop([&stops](view &) noexcept { ++stops; });
  if (stops == 0) {
    return;
  }
  hide_tooltip();
  hints_root_ = root.as_ptr();
  damage_.add(frame_.bounds());
}

MICROVIEW_INLINE void application::end_focus_hints() noexcept {
  if (hints_root_) {
    hints_root_ = nullptr;
    damage_.add(frame_.bounds());
  }
}

MICROVIEW_INLINE void application::pick_focus_hint(event &e) noexcept {
  const reloco::optional<group &> root = hints_ref();
  end_focus_hints();
  if (e.code == key::character && e.mods == modifiers::none) {
    const char32_t ch = e.ch >= U'A' && e.ch <= U'Z' ? e.ch - U'A' + U'a' : e.ch;
    std::size_t i = 0;
    reloco::optional<view &> picked{};
    root->for_each_focus_stop([&i, &picked, ch](view &v) noexcept {
      if (detail::focus_hint_mark(i++) == ch) {
        picked = v;
      }
    });
    if (picked) {
      picked->take_focus();
    }
  }
  e.clear(); // any key puts the marks away
}

MICROVIEW_INLINE bool application::open_context_menu() noexcept {
  if (popup_ref() || menu_open()) {
    return false;
  }
  point origin;
  const reloco::optional<view &> leaf = desktop_.focused_leaf(origin);
  for (reloco::optional<view &> v = leaf; v && v.as_ptr() != &desktop_; v = v->owner()) {
    const reloco::optional<point> at = v.as_ptr() == leaf.as_ptr() ? v->cursor() : reloco::optional<point>();
    if (v->open_context_menu(at.value_or(point{0, 0}))) {
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void application::track_pointer(point p) noexcept {
  pointer_ = p;
  const rect status = status_.bounds();
  status_.set_pointer(status.contains(p) ? p.x - status.x : -1);
  reloco::optional<view &> target{};
  if (desktop_.bounds().contains(p)) {
    point origin;
    target = desktop_.view_at(p - desktop_.bounds().origin(), origin);
  } else if (status.contains(p)) {
    target = status_;
  }
  if (target.as_ptr() == hover_.get()) {
    return;
  }
  hide_tooltip();
  if (const reloco::optional<view &> old = hovered_view()) {
    hover_ = nullptr;
    old->hovered_ = false;
    old->hover_changed();
  }
  hover_ = target.as_ptr();
  if (target) {
    target->hovered_ = true;
    target->hover_changed();
    if (!detail::tooltip_of(*target).empty()) {
      tooltip_timer_.on_expiry([this]() noexcept { show_tooltip(); });
      (void)tooltip_timer_.start(tooltip_delay_ms_);
    }
  }
}

MICROVIEW_INLINE void application::show_tooltip() noexcept {
  if (!hover_ || popup_ref() || menu_open()) {
    return;
  }
  const string_view text = detail::tooltip_of(*hovered_view());
  const extent screen = frame_.size();
  const int width = text_width(text) + 2 < screen.width ? text_width(text) + 2 : screen.width;
  int x = pointer_.x + 1;
  int y = pointer_.y + 1;
  if (x + width > screen.width) {
    x = screen.width - width;
  }
  if (y >= screen.height) {
    y = pointer_.y - 1;
  }
  tooltip_text_ = text;
  tooltip_rect_ = {x > 0 ? x : 0, y > 0 ? y : 0, width, 1};
  damage_.add(tooltip_rect_);
}

MICROVIEW_INLINE void application::hide_tooltip() noexcept {
  tooltip_timer_.stop();
  if (!tooltip_text_.empty()) {
    tooltip_text_ = {};
    damage_.add(tooltip_rect_);
  }
}

MICROVIEW_INLINE void application::view_leaving(view &v) noexcept {
  overlays_.for_each([&v](frame_overlay &o) noexcept { o.overlay_view_leaving(v); });
  watchers_.for_each([&v](view_watcher &w) noexcept { w.watched_view_leaving(v); });
  const auto within = [&v](reloco::optional<view &> w) noexcept {
    for (; w; w = w->owner()) {
      if (w.as_ptr() == &v) {
        return true;
      }
    }
    return false;
  };
  bool hover_within = false;
  bool hints_within = false;
  RELOCO_UNSAFE("hover_ and hints_root_ are cleared when their view leaves, which is here: they are live until then") {
    hover_within = within(hover_.as_mut());
    hints_within = within(hints_root_.as_mut());
  }
  if (hover_within) {
    hovered_view()->hovered_ = false;
    hover_ = nullptr;
    hide_tooltip();
  }
  if (hints_within) {
    end_focus_hints();
  }
}

MICROVIEW_INLINE void application::draw_overlays(const theme &colors) noexcept {
  const canvas screen = canvas(frame_, colors).with_links(links_);
  if (hints_root_) {
    const style mark = theme::overlay(colors.menu_selected, {{}, {}, attr::bold});
    std::size_t i = 0;
    hints_ref()->for_each_focus_stop([&screen, &mark, &i](view &v) noexcept {
      const char32_t m = detail::focus_hint_mark(i++);
      if (m != U'\0') {
        (void)screen.put(v.screen_origin(), m, mark);
      }
    });
  }
  if (!tooltip_text_.empty()) {
    screen.fill(tooltip_rect_, U' ', colors.menu);
    (void)screen.text({tooltip_rect_.x + 1, tooltip_rect_.y}, tooltip_text_, colors.menu);
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(application::screen_root)

} // namespace microview
