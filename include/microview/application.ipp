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
  for (reloco::optional<const group &> g = v.owner(); g; g = g->owner()) {
    if (!g->tooltip().empty()) {
      return g->tooltip();
    }
  }
  return {};
}
} // namespace detail

MICROVIEW_INLINE application::~application() {
  while (const reloco::optional<const popup &> p = popup_ref()) { // open popups and dialogs outliving it forget it
    close_popup(*p);
  }
  while (const reloco::optional<const dialog &> d = modal_ref()) {
    close(*d);
  }
  while (const reloco::optional<frame_overlay &> o = overlays_.front()) { // overlays outliving it forget it
    remove_overlay(*o);
  }
  while (const reloco::optional<view_watcher &> w = watchers_.front()) {
    remove_watcher(*w);
  }
  running_.set(false);
  timers_.clear();
  const auto b = backend_.borrow_mut();
  (*b)->close();
}

MICROVIEW_INLINE void application::open_popup(const popup &p, point screen_pos, end_handler done) const noexcept {
  const extent screen = root_.size();
  const rect fp = rect::at(screen_pos, p.size());
  const int extra_w = p.has_shadow() ? 2 : 0;
  const int extra_h = p.has_shadow() ? 1 : 0;
  const int x = fp.right() + extra_w > screen.width ? screen.width - fp.width - extra_w : fp.x;
  const int y = fp.bottom() + extra_h > screen.height ? screen.height - fp.height - extra_h : fp.y;
  p.set_bounds({x > 0 ? x : 0, y > 0 ? y : 0, fp.width, fp.height});
  p.restart();
  p.on_end_.set(std::move(done));
  p.open_.set(true);
  popups_.push_back(p);
  root_.insert(p);
  root_.focus(p);
}

MICROVIEW_INLINE void application::close_popup(const popup &p) const noexcept {
  if (!p.open_.get()) {
    return;
  }
  p.on_end_.set({});
  popups_.remove(p);
  p.open_.set(false);
  root_.remove(p);
  root_.focus(popup_ref() ? static_cast<const view &>(*popup_ref()) : static_cast<const view &>(desktop_));
}

MICROVIEW_INLINE bool application::add_timer(const view_timer &t) const noexcept {
  if (now_ms() == 0) {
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
    first = q->deadline_ms_.get() < first ? q->deadline_ms_.get() : first;
  }
  const std::uint64_t now = now_ms();
  return reloco::checked_cast<int>(first > now ? first - now : 0U).unwrap_or(INT_MAX);
}

MICROVIEW_INLINE bool application::fire_timers() const noexcept {
  const std::uint64_t now = now_ms();
  bool fired = false;
  for (;;) {
    reloco::optional<view_timer &> due{};
    for (reloco::optional<view_timer &> q = timers_.front(); q; q = timers_.next(*q)) {
      if (q->deadline_ms_.get() <= now) {
        due = q;
        break;
      }
    }
    if (!due) {
      break;
    }
    fired = true;
    timers_.remove(*due);
    if (due->repeat_.get()) {
      const std::uint64_t every = reloco::checked_cast<std::uint64_t>(due->interval_ms_.get()).unwrap_or(1U);
      const std::uint64_t at = due->deadline_ms_.get();
      due->deadline_ms_.set(at + every > now ? at + every : now + every);
      timers_.push_front(*due); // relinked without add_timer's clock check
    }
    // The handler runs taken out of the timer: it may stop, restart or destroy the timer, or set another handler.
    // It goes back if the timer is still there (still on firing_) and got no other.
    view_timer::handler run = due->handler_.take();
    firing_.push_back(*due);
    if (run) {
      run();
    }
    if (const reloco::optional<view_timer &> still = firing_.front()) {
      firing_.remove(*still);
      view_timer::handler set_meanwhile = still->handler_.take();
      still->handler_.set(set_meanwhile ? std::move(set_meanwhile) : std::move(run));
    }
    close_finished();
  }
  return fired;
}

MICROVIEW_INLINE reloco::optional<const popup &> application::open_menu(reloco::span<const menu_item> items, point screen_pos,
                                                                  end_handler done) const noexcept {
  if (menu_popup_.is_open() || items.empty()) {
    return reloco::nullopt;
  }
  menu_popup_.set_items(items);
  open_popup(menu_popup_, screen_pos, std::move(done));
  return menu_popup_;
}

MICROVIEW_INLINE reloco::optional<const popup &> application::open_list(reloco::span<const string_view> items, int width,
                                                                  int rows, std::size_t current, point screen_pos,
                                                                  pick_handler done) const noexcept {
  if (list_popup_.is_open() || items.empty()) {
    return reloco::nullopt;
  }
  list_popup_.configure(items, width, rows);
  list_popup_.set_current(current);
  list_done_.set(std::move(done));
  open_popup(list_popup_, screen_pos, [this](command_id c) noexcept {
    pick_handler handler = list_done_.take();
    if (handler) {
      handler(c == commands::ok ? list_popup_.current() : no_pick);
    }
  });
  return list_popup_;
}

MICROVIEW_INLINE void application::copy_to_clipboard(string_view text) const noexcept {
  {
    const auto clip = clipboard_.borrow_mut();
    clip->clear();
    if (clip->try_reserve(text.size())) {
      for (const char ch : text) {
        (void)clip->try_push_back(ch);
      }
    }
  }
  const auto b = backend_.borrow_mut();
  (*b)->set_clipboard(text);
}

MICROVIEW_INLINE reloco::cell_ref<string_view> application::clipboard() const noexcept {
  reloco::vector<char> fresh(alloc_);
  bool read = false;
  {
    const auto b = backend_.borrow_mut();
    read = (*b)->read_clipboard(reloco::sink::to<&application::append_to>(fresh));
  }
  if (read) {
    const auto clip = clipboard_.borrow_mut();
    *clip = std::move(fresh);
  }
  return clipboard_.borrow().map([](const reloco::vector<char> &clip) noexcept {
    return clip.empty() ? string_view() : string_view(clip.data(), clip.size());
  });
}

MICROVIEW_INLINE reloco::span<const key_binding> application::edit_key_bindings() const noexcept {
  return edit_key_bindings_.get();
}

MICROVIEW_INLINE result<std::size_t> application::pump(std::size_t limit) const noexcept {
  std::size_t handled = 0;
  event e;
  while (handled < limit && running_.get()) {
    const auto got = [this, &e]() noexcept {
      const auto b = output();
      return b->poll_event(e, 0);
    }();
    if (!got) {
      return reloco::unexpected(got.error());
    }
    if (!*got) {
      break;
    }
    dispatch(e);
    ++handled;
  }
  const bool fired = running_.get() && fire_timers();
  graphics_protocol g{};
  bool redraw = false;
  {
    const auto b = backend_.borrow_mut();
    g = (*b)->caps().graphics;
    redraw = (*b)->take_redraw();
  }
  if (g != graphics_.get()) {
    graphics_.set(g); // pictures drawn with half blocks may be shown otherwise now (the terminal said, late)
    invalidate();
  }
  if (redraw) {
    invalidate(); // the output's own copy of the screen is gone (an inline terminal's rows moved)
  }
  bool damaged = false;
  {
    const auto damage = damage_.borrow();
    damaged = !damage->empty();
  }
  if (handled > 0 || fired || damaged || overlay_dirty_.get()) {
    if (const auto r = render(); !r) {
      return reloco::unexpected(r.error());
    }
  }
  return handled;
}

MICROVIEW_INLINE void application::stop() const noexcept {
  running_.set(false);
  popups_.for_each_reverse([](const popup &p) noexcept {
    if (!p.done()) {
      p.finish(0);
    }
  });
  modals_.for_each_reverse([](const dialog &d) noexcept {
    if (!d.ended()) {
      d.end(commands::cancel);
    }
  });
  close_finished();
  const auto b = backend_.borrow_mut();
  (*b)->close();
}

MICROVIEW_INLINE result<void> application::render() const noexcept {
  announce();
  if (hints_root_.get()) {
    status_.set_hint(detail::focus_hints_hint);
  } else if (help_.get()) {
    status_.set_hint(help_ref()->hint(focused_help_context()));
  } else if (status_.hint().data() == detail::focus_hints_hint.data()) {
    status_.set_hint({});
  }
  extent size{};
  {
    const auto b = backend_.borrow();
    size = (*b)->size();
  }
  if (frame_size() != size) {
    {
      const auto frame = frame_.borrow_mut();
      if (const auto r = frame->resize(size); !r) {
        return r;
      }
    }
    const auto links = links_.borrow_mut();
    links->clear(); // every cell is drawn again
    const auto damage = damage_.borrow_mut();
    damage->clear();
    damage->add(rect::at({}, size));
  }
  reloco::array<rect, damage_rects> areas{}; // taken out first: a view invalidating while drawing waits a frame
  std::size_t count = 0;
  {
    const auto damage = damage_.borrow_mut();
    const reloco::span<const rect> pending = damage->rects();
    count = pending.size();
    for (std::size_t i = 0; i < count; ++i) {
      areas[i] = pending[i];
    }
    damage->clear();
  }
  const theme &colors = theme_.get() ? *theme_ref() : default_theme;
  const std::uint64_t started = now_ms();
  for (std::size_t i = 0; i < count; ++i) {
    const auto frame = frame_.borrow_mut();
    const auto links = links_.borrow_mut();
    const rect area = widen(*frame, areas[i]);
    canvas screen = canvas(*frame, colors).with_links(*links).clipped(area);
    root_.draw(screen);
  }
  draw_overlays(colors);
  frames_.set(frames_.get() + 1);
  overlay_dirty_.set(false);
  // Overlays draw into a copy, so what they cover is the views' again next frame without drawing them.
  bool overlaid = false;
  overlays_.for_each([&overlaid](frame_overlay &o) noexcept { overlaid = overlaid || o.overlay_shown(); });
  if (overlaid) {
    const auto overlay_frame = overlay_frame_.borrow_mut();
    const auto frame = frame_.borrow();
    overlaid = overlay_frame->assign(*frame).has_value();
  }
  if (overlaid) {
    const std::uint64_t now = now_ms();
    const frame_info info{reloco::span<const rect>(areas.data(), count), frames_.get(), now - started, now};
    const auto overlay_frame = overlay_frame_.borrow_mut();
    const auto links = links_.borrow_mut();
    canvas screen = canvas(*overlay_frame, colors).with_links(*links);
    overlays_.for_each([&screen, &info](frame_overlay &o) noexcept {
      if (o.overlay_shown()) {
        o.draw_overlay(screen, info);
      }
    });
  } else {
    overlaid = false;
  }
  point origin;
  const reloco::optional<const group &> focus_root =
      popup_ref() ? reloco::optional<const group &>(popup_ref()) : reloco::optional<const group &>(desktop_);
  const reloco::optional<const view &> leaf = menu_open() ? reloco::nullopt : focus_root->focused_leaf(origin);
  const reloco::optional<point> at = leaf ? leaf->cursor() : reloco::optional<point>();
  const auto b = backend_.borrow_mut();
  if (at.has_value()) {
    (*b)->show_cursor(focus_root->bounds().origin() + origin + *at);
  } else {
    (*b)->hide_cursor();
  }
  const auto frame = frame_.borrow();
  const auto overlay_frame = overlay_frame_.borrow();
  const auto links = links_.borrow_mut();
  const result<void> shown = (*b)->present(overlaid ? *overlay_frame : *frame, *links);
  if (!links->empty()) { // the backend has the frame: links no cell shows any more go, and their numbers come free
    links->keep(link_table::used_in(*frame) | (overlaid ? link_table::used_in(*overlay_frame) : std::uint64_t{0}));
  }
  return shown;
}

MICROVIEW_INLINE std::uint32_t application::attach_image(const pixmap &image, extent cells) const noexcept {
  const auto b = backend_.borrow_mut();
  return (*b)->attach_image(image, cells);
}

MICROVIEW_INLINE void application::release_image(std::uint32_t id) const noexcept {
  const auto b = backend_.borrow_mut();
  (*b)->release_image(id);
}

MICROVIEW_INLINE view_watcher::~view_watcher() {
  if (app_) {
    watcher_host()->remove_watcher(*this);
  }
}

MICROVIEW_INLINE void application::add_watcher(view_watcher &w) const noexcept {
  if (w.app_) {
    w.watcher_host()->remove_watcher(w);
  }
  RELOCO_UNSAFE(
      "~application takes every watcher off, clearing app_, and a watcher leaves as it goes: app_ is null or live") {
    w.app_ = this;
  }
  watchers_.push_front(w);
}

MICROVIEW_INLINE void application::remove_watcher(view_watcher &w) const noexcept {
  if (w.app_.get() != this) {
    return;
  }
  watchers_.remove(w);
  w.app_ = nullptr;
}

MICROVIEW_INLINE void application::view_value_changed(const view &v) const noexcept {
  watchers_.for_each([&v](view_watcher &w) noexcept { w.watched_value_changed(v); }); // one may leave as it hears
}

MICROVIEW_INLINE frame_overlay::~frame_overlay() {
  if (app_) {
    overlay_host()->remove_overlay(*this);
  }
}

MICROVIEW_INLINE void application::add_overlay(frame_overlay &o) const noexcept {
  if (o.app_) {
    o.overlay_host()->remove_overlay(o);
  }
  // Drawn in order: the one added last goes last, on top; events go the same way, so it sees them after.
  overlay_dirty_.set(true);
  RELOCO_UNSAFE(
      "~application takes every overlay off, clearing app_, and an overlay leaves as it goes: app_ is null or live") {
    o.app_ = this;
  }
  overlays_.push_back(o);
}

MICROVIEW_INLINE void application::remove_overlay(frame_overlay &o) const noexcept {
  if (o.app_.get() != this) {
    return;
  }
  overlays_.remove(o);
  o.app_ = nullptr;
  overlay_dirty_.set(true);
}

MICROVIEW_INLINE void application::close(const dialog &d) const noexcept {
  if (!d.open_.get()) {
    return;
  }
  d.on_end_.set({});
  if (!d.ended()) {
    d.end(commands::cancel);
  }
  modals_.remove(d);
  d.open_.set(false);
  desktop_.remove(d);
}

MICROVIEW_INLINE void application::handle_unhandled(event &e) const noexcept {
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
    if (help_.get()) {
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

MICROVIEW_INLINE void application::show_palette() const noexcept {
  if (palette_.is_open()) {
    return;
  }
  const reloco::span<const menu_item> menus = menu_.get() ? menu_ref()->menus() : reloco::span<const menu_item>{};
  (void)palette_.set_entries(palette_entries_.get(), menus);
  if (palette_.shown()->empty()) {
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

MICROVIEW_INLINE void application::show_window_list() const noexcept {
  if (list_popup_.is_open()) {
    return;
  }
  // The titles are copied: a window may go while the list is open (pick_window finds the one picked again).
  reloco::vector<reloco::value_ptr<const window>> windows(alloc_);
  window_titles_.clear();
  bool ok = true;
  int width = 10;
  desktop_.for_each([this, &windows, &ok, &width](const view &v) noexcept {
    if (const reloco::optional<const window &> w = v.as_window(); ok && w && v.visible()) {
      // for_each runs bottom to top: each goes first, so the topmost is first.
      ok = window_titles_.insert(0, w->title()).has_value() && windows.try_push_back(w.as_ptr()).has_value();
      width = text_width(w->title()) + 3 > width ? text_width(w->title()) + 3 : width;
    }
  });
  if (!ok || windows.empty()) {
    window_titles_.clear();
    return;
  }
  for (std::size_t i = 0, j = windows.size() - 1; i < j; ++i, --j) {
    const reloco::value_ptr<const window> wi = windows[i];
    const reloco::value_ptr<const window> wj = windows[j];
    windows[i] = wj;
    windows[j] = wi;
  }
  const extent area = desktop_.size();
  width = width > area.width ? area.width : width;
  const int rows = area.height > 4 ? area.height - 4 : 1;
  const point at = desktop_.bounds().origin() + point{(area.width - width) / 2, 2};
  {
    const auto list = window_list_.borrow_mut();
    *list = std::move(windows);
  }
  list_popup_.configure(window_titles_, width, rows);
  open_popup(list_popup_, at, [this](command_id c) noexcept {
    if (c == commands::ok) {
      pick_window(list_popup_.current());
    } else {
      window_titles_.clear();
      const auto list = window_list_.borrow_mut();
      list->clear();
    }
  });
}

MICROVIEW_INLINE rect application::widen(const screen_buffer &frame, rect r) noexcept {
  r = rect{r.x - 1, r.y, r.width + 2, r.height}.intersect(frame.bounds());
  if (r.empty()) {
    return r;
  }
  bool grow_left = false;
  bool grow_right = false;
  for (int y = r.y; y < r.bottom(); ++y) {
    grow_left = grow_left || (r.x > 0 && frame.at({r.x, y}).width == 0);
    grow_right = grow_right || (r.right() < frame.size().width && frame.at({r.right() - 1, y}).width == 2);
  }
  return {grow_left ? r.x - 1 : r.x, r.y, r.width + (grow_left ? 1 : 0) + (grow_right ? 1 : 0), r.height};
}

MICROVIEW_INLINE void application::announce() const noexcept {
  // Taken out while it runs (Rust's Cell::take): it goes back unless it set another meanwhile.
  announce_handler announcer = announcer_.take();
  if (!announcer) {
    return;
  }
  announce_to(announcer);
  announce_handler set_meanwhile = announcer_.take();
  announcer_.set(set_meanwhile ? std::move(set_meanwhile) : std::move(announcer));
}

MICROVIEW_INLINE void application::announce_to(announce_handler &announcer) const noexcept {
  point origin;
  const reloco::optional<const view &> top = popup_ref() ? reloco::optional<const view &>(popup_ref()) : desktop_.current();
  reloco::optional<const view &> leaf{};
  description now;
  if (menu_open()) {
    leaf = menu_ref();
    menu_ref()->describe(now);
  } else {
    const reloco::optional<const group &> root =
        popup_ref() ? reloco::optional<const group &>(popup_ref()) : reloco::optional<const group &>(desktop_);
    leaf = root->focused_leaf(origin);
    if (leaf && leaf.as_ptr() != top.as_ptr()) {
      if (const reloco::optional<const group &> o = leaf->owner()) {
        o->for_each([&now, &leaf](const view &v) noexcept {
          if (v.names().as_ptr() == leaf.as_ptr()) {
            v.describe(now);
          }
        });
      }
      leaf->describe(now);
    }
  }
  const bool new_top = top.as_ptr() != announced_top_.get().get();
  {
    const auto announced = announced_.borrow_mut();
    if (!new_top && leaf.as_ptr() == announced_leaf_.get().get() && now.text() == announced->text()) {
      return;
    }
    *announced = now;
  }
  announced_top_.set(top.as_ptr());
  announced_leaf_.set(leaf.as_ptr());
  description line;
  if (new_top && top) {
    top->describe(line);
    if (top.as_ptr() == modal_ref().as_ptr()) {
      if (const reloco::optional<const group &> g = top->as_group()) {
        g->for_each([&line](const view &v) noexcept {
          if (!v.focusable() && !v.names()) {
            v.describe(line); // the dialog's texts: a message box's message
          }
        });
      }
    }
  }
  line.add(now.text());
  if (!line.empty()) {
    announcer(line.text());
  }
}

MICROVIEW_INLINE void application::pick_window(std::size_t i) const noexcept {
  // The list was made when it opened: its windows are found again on the desktop, not followed (one may be gone).
  const view *wanted = nullptr;
  {
    const auto list = window_list_.borrow();
    wanted = i < list->size() ? (*list)[i].get() : nullptr;
  }
  reloco::optional<const view &> w{};
  desktop_.for_each([&w, wanted](const view &v) noexcept {
    if (&v == wanted) {
      w = v;
    }
  });
  window_titles_.clear();
  {
    const auto list = window_list_.borrow_mut();
    list->clear();
  }
  if (w) {
    desktop_.bring_to_front(*w);
    desktop_.focus(*w);
  }
}

MICROVIEW_INLINE void application::close_finished() const noexcept {
  while (popup_ref() && popup_ref()->done()) {
    const reloco::optional<const popup &> p = popup_ref();
    popups_.remove(*p);
    p->open_.set(false);
    root_.remove(*p);
    root_.focus(popup_ref() ? static_cast<const view &>(*popup_ref()) : static_cast<const view &>(desktop_));
    end_handler handler = p->on_end_.take(); // Rust's Cell::take
    if (handler) {
      handler(p->result());
    }
  }
  while (modal_ref() && modal_ref()->ended()) {
    const reloco::optional<const dialog &> d = modal_ref();
    modals_.remove(*d);
    d->open_.set(false);
    desktop_.remove(*d);
    end_handler handler = d->on_end_.take(); // Rust's Cell::take
    if (handler) {
      handler(d->result());
    }
  }
}

MICROVIEW_INLINE void application::layout(extent s) const noexcept {
  root_.set_bounds({0, 0, s.width, s.height});
  const int status_h = s.height > 1 ? 1 : 0;
  const int menu_h = menu_.get() && s.height > 2 ? 1 : 0;
  if (menu_.get()) {
    menu_ref()->set_bounds({0, 0, s.width, menu_h});
  }
  desktop_.set_bounds({0, menu_h, s.width, s.height - menu_h - status_h});
  status_.set_bounds({0, s.height - status_h, s.width, status_h});
}

MICROVIEW_INLINE void application::count_clicks(event &e) const noexcept {
  if (e.kind != event_kind::mouse || e.action != mouse_action::press || e.button == mouse_button::wheel_up ||
      e.button == mouse_button::wheel_down) {
    return;
  }
  const std::uint64_t now = now_ms();
  const bool again =
      now != 0 && e.button == last_button_.get() && e.pos == last_press_.get() && now - last_press_ms_.get() <= double_click_ms_.get();
  clicks_.set(!again ? std::uint8_t{1} : (clicks_.get() >= 2 ? std::uint8_t{3} : std::uint8_t{2}));
  last_button_.set(e.button);
  last_press_.set(e.pos);
  last_press_ms_.set(now);
  e.clicks = clicks_.get();
}

MICROVIEW_INLINE void application::route(event &e) const noexcept {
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
    if (hints_root_.get()) {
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
  if (menu_.get() && !modal_ref() && e.kind == event_kind::mouse && menu_ref()->bounds().contains(e.pos)) {
    e.pos = e.pos - menu_ref()->bounds().origin();
    menu_ref()->handle_event(e);
    finish(e);
    return;
  }
  if (modal_ref() && e.kind == event_kind::mouse &&
      !modal_ref()->bounds().moved(desktop_.bounds().origin()).contains(e.pos) && e.action == mouse_action::press) {
    return; // a modal dialog takes all input
  }
  if (const command_id global = bound_command(key_bindings_.get(), e, binding_scope::global); global != 0) {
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
  if (menu_.get() && !modal_ref() && e.kind == event_kind::key) {
    menu_ref()->handle_hotkey(e); // F10, Alt+F: may open a menu or send a command
    if (e.kind == event_kind::command) {
      finish(e);
      return;
    }
  }
  if (const command_id bound = bound_command(key_bindings_.get(), e, binding_scope::unhandled); bound != 0) {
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

MICROVIEW_INLINE void application::show_focus_hints() const noexcept {
  if (popup_ref() || menu_open()) {
    return;
  }
  const reloco::optional<const view &> top = modal_ref() ? reloco::optional<const view &>(modal_ref()) : desktop_.current();
  const reloco::optional<const group &> root = top ? top->as_group() : reloco::nullopt;
  if (!root) {
    return;
  }
  std::size_t stops = 0;
  root->for_each_focus_stop([&stops](const view &) noexcept { ++stops; });
  if (stops == 0) {
    return;
  }
  hide_tooltip();
  hints_root_.set(root.as_ptr());
  invalidate();
}

MICROVIEW_INLINE void application::end_focus_hints() const noexcept {
  if (hints_root_.get()) {
    hints_root_.set(nullptr);
    invalidate();
  }
}

MICROVIEW_INLINE void application::pick_focus_hint(event &e) const noexcept {
  const reloco::optional<const group &> root = hints_ref();
  end_focus_hints();
  if (e.code == key::character && e.mods == modifiers::none) {
    const char32_t ch = e.ch >= U'A' && e.ch <= U'Z' ? e.ch - U'A' + U'a' : e.ch;
    std::size_t i = 0;
    reloco::optional<const view &> picked{};
    root->for_each_focus_stop([&i, &picked, ch](const view &v) noexcept {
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

MICROVIEW_INLINE bool application::open_context_menu() const noexcept {
  if (popup_ref() || menu_open()) {
    return false;
  }
  point origin;
  const reloco::optional<const view &> leaf = desktop_.focused_leaf(origin);
  for (reloco::optional<const view &> v = leaf; v && v.as_ptr() != &desktop_; v = v->owner()) {
    const reloco::optional<point> at = v.as_ptr() == leaf.as_ptr() ? v->cursor() : reloco::optional<point>();
    if (v->open_context_menu(at.value_or(point{0, 0}))) {
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE void application::track_pointer(point p) const noexcept {
  pointer_.set(p);
  const rect status = status_.bounds();
  status_.set_pointer(status.contains(p) ? p.x - status.x : -1);
  reloco::optional<const view &> target{};
  if (desktop_.bounds().contains(p)) {
    point origin;
    target = desktop_.view_at(p - desktop_.bounds().origin(), origin);
  } else if (status.contains(p)) {
    target = status_;
  }
  if (target.as_ptr() == hover_.get().get()) {
    return;
  }
  hide_tooltip();
  if (const reloco::optional<const view &> old = hovered_view()) {
    hover_.set(nullptr);
    old->hovered_.set(false);
    old->hover_changed();
  }
  hover_.set(target.as_ptr());
  if (target) {
    target->hovered_.set(true);
    target->hover_changed();
    if (!detail::tooltip_of(*target).empty()) {
      tooltip_timer_.on_expiry([this]() noexcept { show_tooltip(); });
      (void)tooltip_timer_.start(tooltip_delay_ms_.get());
    }
  }
}

MICROVIEW_INLINE void application::show_tooltip() const noexcept {
  if (!hover_.get() || popup_ref() || menu_open()) {
    return;
  }
  const string_view text = detail::tooltip_of(*hovered_view());
  const extent screen = frame_size();
  const int width = text_width(text) + 2 < screen.width ? text_width(text) + 2 : screen.width;
  int x = pointer_.get().x + 1;
  int y = pointer_.get().y + 1;
  if (x + width > screen.width) {
    x = screen.width - width;
  }
  if (y >= screen.height) {
    y = pointer_.get().y - 1;
  }
  tooltip_text_.set(text);
  tooltip_rect_.set({x > 0 ? x : 0, y > 0 ? y : 0, width, 1});
  add_damage(tooltip_rect_.get());
}

MICROVIEW_INLINE void application::hide_tooltip() const noexcept {
  tooltip_timer_.stop();
  if (!tooltip_text_.get().empty()) {
    tooltip_text_.set({});
    add_damage(tooltip_rect_.get());
  }
}

MICROVIEW_INLINE void application::view_leaving(const view &v) const noexcept {
  overlays_.for_each([&v](frame_overlay &o) noexcept { o.overlay_view_leaving(v); });
  watchers_.for_each([&v](view_watcher &w) noexcept { w.watched_view_leaving(v); });
  const auto within = [&v](reloco::optional<const view &> w) noexcept {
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
    hover_within = within(hover_.get().as_mut());
    hints_within = within(hints_root_.get().as_mut());
  }
  if (hover_within) {
    hovered_view()->hovered_.set(false);
    hover_.set(nullptr);
    hide_tooltip();
  }
  if (hints_within) {
    end_focus_hints();
  }
}

MICROVIEW_INLINE void application::draw_overlays(const theme &colors) const noexcept {
  const auto frame = frame_.borrow_mut();
  const auto links = links_.borrow_mut();
  canvas screen = canvas(*frame, colors).with_links(*links);
  if (hints_root_.get()) {
    const style mark = theme::overlay(colors.menu_selected, {{}, {}, attr::bold});
    std::size_t i = 0;
    hints_ref()->for_each_focus_stop([&screen, &mark, &i](const view &v) noexcept {
      const char32_t m = detail::focus_hint_mark(i++);
      if (m != U'\0') {
        (void)screen.put(v.screen_origin(), m, mark);
      }
    });
  }
  if (!tooltip_text_.get().empty()) {
    screen.fill(tooltip_rect_.get(), U' ', colors.menu);
    (void)screen.text({tooltip_rect_.get().x + 1, tooltip_rect_.get().y}, tooltip_text_.get(), colors.menu);
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(application::screen_root)

} // namespace microview
