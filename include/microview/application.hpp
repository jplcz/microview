// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file application.hpp
 * @brief `application`: the desktop, the status line and the loop that ties views to a backend.
 *
 * @code
 * microview::posix_terminal_backend term;
 * microview::application app(term);
 * microview::window w({5, 3, 40, 10}, "Hello");
 * microview::label text({2, 2, 30, 1}, "Alt+X quits");
 * w.insert(text);
 * app.desktop().insert(w);
 * return app.run() ? 0 : 1;
 * @endcode
 *
 * microview runs on a `reloco::io` reactor and never blocks in a loop of its own: `run()` makes a reactor and an
 * `io_driver` (io.hpp) and runs them. To run other work beside it, make the two yourself. Modal UI is callback-based
 * (`open` for dialogs, `open_popup`, `open_popup_menu`) or awaited from a coroutine (coroutine.hpp); there is no
 * nested loop. Without a reactor (tests, a superloop), call `start()`, then `pump()` whenever input may be there,
 * and `stop()`. Each pump handles every pending event and then draws once. Only the areas views invalidated are drawn
 * again (see view.hpp), and the backend sends only the cells that changed.
 *
 * Unhandled events go to `handle_unhandled`; by default Alt+X, Ctrl+Q and the `quit` command end the loop, F6
 * focuses the next window, and Alt+0 (or `commands::window_list`) lists the windows to pick one. A menu bar
 * (`set_menu_bar`) takes the top line; keys no window takes reach it (F10, Alt with a menu's hotkey), and while one of
 * its menus is open it takes all input.
 */

#include "backend.hpp"
#include "canvas.hpp"
#include "damage.hpp"
#include "model/string_list_model.hpp"
#include "screen.hpp"
#include "theme.hpp"
#include "views/dialog.hpp"
#include "views/menu.hpp"
#include "views/palette.hpp"
#include "views/popup.hpp"
#include "views/widgets.hpp"

#include <reloco/cell.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/io/platform.hpp>
#include <reloco/vector.hpp>

#include <climits>
#include <cstdint>
#include <utility>

namespace microview {

/** @brief What `application::set_help` takes (help.hpp's `help_system` is one): help topics by number. */
class MICROVIEW_API help_provider {
public:
  virtual ~help_provider();
  /** @brief Shows topic @p topic (0: the contents, when the focused view has none). */
  virtual void show_help(std::uint32_t topic) const noexcept = 0;
  /** @brief A one-line hint about topic @p topic for the status line; empty for none. */
  [[nodiscard]] virtual string_view hint(std::uint32_t topic) const noexcept = 0;

protected:
  help_provider() = default;
  help_provider(const help_provider &) = default;
  help_provider &operator=(const help_provider &) = default;
  help_provider(help_provider &&) = default;
  help_provider &operator=(help_provider &&) = default;
};

class application;

/** @brief What a `frame_overlay` is told about the frame it draws over. */
struct RELOCO_POINTER frame_info {
  reloco::span<const rect> drawn{}; ///< The areas the views drew again this frame (screen coordinates).
  std::uint64_t number{0};          ///< Frames rendered so far, this one included.
  std::uint64_t draw_ms{0};         ///< How long the views took to draw it.
  std::uint64_t now_ms{0};          ///< The application's clock as it drew.
};

/**
 * @brief Something drawn over every frame, after the views and into a copy of the frame (so the views never draw
 * again for it), and offered every event before them: an inspector (inspector.hpp), a debugging aid. While no overlay
 * is shown, frames are presented as they are. `application::add_overlay` puts one on; it takes itself off as it goes.
 */
class RELOCO_POINTER MICROVIEW_API frame_overlay {
public:
  frame_overlay() noexcept = default;
  frame_overlay(const frame_overlay &) = delete;
  frame_overlay &operator=(const frame_overlay &) = delete;
  frame_overlay(frame_overlay &&) = delete;
  frame_overlay &operator=(frame_overlay &&) = delete;
  virtual ~frame_overlay();

  /** @brief Sees @p e before any view; clearing it takes it. */
  virtual void overlay_event(event &e) noexcept = 0;
  /** @brief Draws over the frame on @p screen; called only while `overlay_shown()`. */
  virtual void draw_overlay(canvas &screen, const frame_info &frame) noexcept = 0;
  /** @brief Whether it draws anything now. */
  [[nodiscard]] virtual bool overlay_shown() const noexcept = 0;
  /** @brief @p v is leaving the screen (taken out of its group, or destroyed): forget it and what is inside it. */
  virtual void overlay_view_leaving(const view &v) noexcept { (void)v; }

  /** @brief The application it is on; null when none. */
  [[nodiscard]] reloco::optional<const application &> overlay_host() const noexcept {
    RELOCO_UNSAFE("the application and its hook unlink each other when either is destroyed: app_ is null or live") {
      return app_.as_mut();
    }
  }

private:
  friend class application;
  reloco::value_ptr<const application> app_{};
  reloco::pin_list_hook hook_; // on app_'s overlays
};

/**
 * @brief Hears of every view on screen whose value changes (`view::value_changed`) and of every view leaving the
 * screen: what binds views to data (`data_bindings`). `application::add_watcher` puts one on; it takes itself off
 * as it goes.
 */
class RELOCO_POINTER MICROVIEW_API view_watcher {
public:
  view_watcher() noexcept = default;
  view_watcher(const view_watcher &) = delete;
  view_watcher &operator=(const view_watcher &) = delete;
  view_watcher(view_watcher &&) = delete;
  view_watcher &operator=(view_watcher &&) = delete;
  virtual ~view_watcher();

  /** @brief @p v's value changed, by the user or by code. */
  virtual void watched_value_changed(const view &v) const noexcept = 0;
  /** @brief @p v is leaving the screen (taken out of its group, or destroyed): forget it and what is inside it. */
  virtual void watched_view_leaving(const view &v) const noexcept { (void)v; }

  /** @brief The application it is on; null when none. */
  [[nodiscard]] reloco::optional<const application &> watcher_host() const noexcept {
    RELOCO_UNSAFE("the application and its hook unlink each other when either is destroyed: app_ is null or live") {
      return app_.as_mut();
    }
  }

private:
  friend class application;
  reloco::value_ptr<const application> app_{};
  reloco::pin_list_hook hook_; // on app_'s watchers
};

class RELOCO_OWNER MICROVIEW_API application : public view_host {
public:
  explicit application(backend &out RELOCO_LIFETIMEBOUND,
                       reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : backend_(std::in_place, out), alloc_(alloc), links_(std::in_place, alloc), frame_(std::in_place, alloc),
        overlay_frame_(std::in_place, alloc), clipboard_(std::in_place, alloc) {
    desktop_.set_focusable(true); // the screen's focused child, so windows on it can be focused
    root_.insert(desktop_);
    root_.insert(status_);
  }
  application(const application &) = delete;
  application &operator=(const application &) = delete;
  application(application &&) = delete;
  application &operator=(application &&) = delete;
  // Not stop(): handlers of dialogs still open may use the derived application, already destroyed here.
  virtual ~application();

  // ---- view_host ----

  /**
   * @brief Shows @p p at @p screen_pos, moved to stay on screen, on top of everything; it takes all input until it
   * finishes, and then @p done gets its result. Returns at once. Popups may open popups.
   */
  // the popup is held until it finishes; the caller keeps it alive.
  void open_popup(const popup &p, point screen_pos, end_handler done RELOCO_LIFETIME_CAPTURE_BY(p)) const noexcept override;

  // only unlinks the popup; nothing of it is kept.
  void close_popup(const popup &p) const noexcept override;
  void close_dialog(const dialog &d) const noexcept override { close(d); }

  bool add_timer(const view_timer &t) const noexcept override;

  /** @brief Milliseconds until the next `view_timer` is due (0 when one is overdue), or -1 when none is armed. */
  [[nodiscard]] int next_timer_ms() const noexcept;

  /**
   * @brief Calls the handlers of the timers that are due; true if any was. `pump` does this; call it
   * yourself only from a loop of your own.
   */
  bool fire_timers() const noexcept;

  reloco::optional<const popup &>
  open_menu(reloco::span<const menu_item> items RELOCO_LIFETIME_CAPTURE_BY_THIS, point screen_pos,
            end_handler done RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept RELOCO_LIFETIMEBOUND override;

  reloco::optional<const popup &>
  open_list(reloco::span<const string_view> items RELOCO_LIFETIME_CAPTURE_BY_THIS, int width, int rows,
            std::size_t current, point screen_pos,
            pick_handler done RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept RELOCO_LIFETIMEBOUND override;

  void copy_to_clipboard(string_view text) const noexcept override;

  /** @brief The system clipboard's text where the backend can read it, else what was last copied here. */
  [[nodiscard]] reloco::cell_ref<string_view> clipboard() const noexcept RELOCO_LIFETIMEBOUND override;

  [[nodiscard]] std::uint64_t now_ms() const noexcept override {
    const auto b = backend_.borrow();
    return (*b)->now_ms();
  }
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) const noexcept override;
  void release_image(std::uint32_t id) const noexcept override;

  /**
   * @brief The application's key bindings (key_bindings.hpp); `default_key_bindings` until set. @p table must
   * outlive the application or be replaced first.
   */
  void set_key_bindings(reloco::span<const key_binding> table RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    key_bindings_.set(table);
  }
  [[nodiscard]] reloco::span<const key_binding> key_bindings() const noexcept { return key_bindings_.get(); }
  /** @brief The keys the editor and the input line read as editing commands; `default_edit_key_bindings` until set. */
  void set_edit_key_bindings(reloco::span<const key_binding> table RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    edit_key_bindings_.set(table);
  }
  RELOCO_LT_RETURN(bindings)
  [[nodiscard]] reloco::span<const key_binding> edit_key_bindings() const noexcept override;

  /**
   * @brief Help for F1 (`commands::help`) and the status line's hints; null for none. @p help must outlive the
   * application or be removed first.
   */
  void set_help(const help_provider &help RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    help_.set(help);
    status_.set_hint({});
  }
  /** @brief Takes the help provider off: F1 and the status line's hints go quiet. */
  void clear_help() const noexcept {
    help_.set(reloco::nullopt);
    status_.set_hint({});
  }
  /** @brief The help topic of the focused view (in a popup, if one is open), or 0. */
  [[nodiscard]] std::uint32_t focused_help_context() const noexcept {
    point origin;
    const reloco::optional<const view &> leaf =
        popup_ref() ? popup_ref()->focused_leaf(origin) : desktop_.focused_leaf(origin);
    if (leaf) {
      return leaf->effective_help_context();
    }
    return popup_ref() ? popup_ref()->effective_help_context() : desktop_.effective_help_context();
  }

  /** @brief How close in time (ms) two presses must be to count as a double click; 500 by default. */
  void set_double_click_time(std::uint64_t ms) const noexcept { double_click_ms_.set(ms); }

  [[nodiscard]] const class desktop &desktop() const & noexcept RELOCO_LIFETIMEBOUND { return desktop_; }
  const class desktop &desktop() const && = delete;
  [[nodiscard]] const status_line &status() const & noexcept RELOCO_LIFETIMEBOUND { return status_; }
  const status_line &status() const && = delete;

  /** @brief Puts @p bar on the top line, above the desktop; it must outlive the application or be removed first. */
  void set_menu_bar(const menu_bar &bar RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    root_.insert(bar);
    menu_.set(bar); // last: from here on the application holds bar
    layout(root_.size());
  }
  /** @brief The table the frame's links are numbered in (`cell::link`). */
  [[nodiscard]] reloco::cell_ref<const link_table &> links() const & noexcept RELOCO_LIFETIMEBOUND {
    return links_.borrow().map([](const link_table &l) noexcept -> const link_table & { return l; });
  }
  reloco::cell_ref<const link_table &> links() const && = delete;
  /** @brief The caller's backend, which the application drives: borrowed until the result goes (Rust's
   * `RefCell::borrow_mut`), so do not hold it across a call into the application. */
  [[nodiscard]] reloco::cell_ref_mut<backend &> output() const & noexcept RELOCO_LIFETIMEBOUND {
    return backend_.borrow_mut().map([](reloco::optional<backend &> &b) noexcept -> backend & { return *b; });
  }
  reloco::cell_ref_mut<backend &> output() const && = delete;

  /** @brief Draws with @p t from the next frame on; @p t must outlive the application. */
  void set_theme(const theme &t RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    theme_.set(t);
    invalidate();
  }

  /** @brief Puts @p o over the frames (on top of overlays added before); it must be taken off, or go, first. */
  void add_overlay(frame_overlay &o) const noexcept;
  /** @brief Takes @p o off. */
  // unlinks o, and keeps nothing of it.
  void remove_overlay(frame_overlay &o) const noexcept;
  /** @brief An overlay's look changed: the frame is presented again next time, the views not drawn again. */
  void overlay_changed() const noexcept { overlay_dirty_.set(true); }
  /** @brief Has @p w told of value changes and views leaving, until it is taken off (or goes). */
  void add_watcher(view_watcher &w) const noexcept;
  // unlinks w, and keeps nothing of it.
  void remove_watcher(view_watcher &w) const noexcept;
  void view_value_changed(const view &v) const noexcept override;

  /** @brief The group every view on screen is in: the desktop, the menu bar, the status line and popups. */
  [[nodiscard]] const group &screen_group() const & noexcept RELOCO_LIFETIMEBOUND { return root_; }
  const group &screen_group() && = delete;

  /** @brief Draws the whole screen again next time (for a view that changed without invalidating itself). */
  void invalidate() const noexcept { add_damage(root_.bounds()); }

#if RELOCO_IO_HAS_DEFAULT_PLATFORM
  /**
   * @brief Runs until `quit()`: a `reloco::io::reactor` with an `io_driver` for this application on it, and
   * nothing else. To run other work beside the application, make the reactor and the driver yourself (io.hpp).
   */
  [[nodiscard]] result<void> run() const noexcept;
#endif

  /** @brief Opens the backend, lays the screen out and draws the first frame. */
  [[nodiscard]] result<void> start() const noexcept {
    extent size{};
    {
      const auto b = backend_.borrow_mut();
      if (const auto r = (*b)->open(); !r) {
        return r;
      }
      size = (*b)->size();
    }
    running_.set(true);
    layout(size);
    return render();
  }

  /**
   * @brief Handles every event that is ready now, without waiting, and draws once if any came or something was
   * invalidated: for a loop that waits elsewhere (a reactor watching `backend::input_descriptor()`). Returns the
   * number of events handled; at most @p limit, so other work gets its turn under a flood of input.
   */
  [[nodiscard]] result<std::size_t> pump(std::size_t limit = 1024) const noexcept;

  /** @brief Ends the application after the current event: `run()` returns, an `io_driver` calls its quit handler. */
  void quit() const noexcept { running_.set(false); }
  [[nodiscard]] bool running() const noexcept { return running_.get(); }

  /**
   * @brief Gives the backend back (restores the terminal). Popups and dialogs still open end first, with 0 and
   * `cancel`, and their handlers are called, so nobody waits for them forever.
   */
  void stop() const noexcept;

  /** @brief Draws what was invalidated, places the cursor and presents the frame. */
  [[nodiscard]] result<void> render() const noexcept;

  /**
   * @brief Takes @p d off the screen now, if it is open, without calling its handler (it ends with `cancel`): for
   * whoever waits on it going away (a coroutine destroyed mid-wait).
   */
  // only unlinks the dialog; nothing of it is kept.
  void close(const dialog &d) const noexcept;

  /**
   * @brief Shows @p d modally and returns at once: it goes on the desktop (centred when @p center), only it gets
   * input until it ends, and then it is taken off again and @p done gets the command that ended it. Dialogs may
   * open dialogs; @p d must stay alive until it ends.
   */
  // the dialog is held until it ends; the caller keeps it alive.
  void open(const dialog &d, end_handler done RELOCO_LIFETIME_CAPTURE_BY(d) = {}, bool center = true) const noexcept {
    if (center) {
      const rect area = desktop_.bounds();
      const rect b = d.bounds();
      d.set_bounds({(area.width - b.width) / 2, (area.height - b.height) / 2, b.width, b.height});
    }
    d.restart();
    d.on_end_.set(std::move(done));
    d.open_.set(true);
    modals_.push_back(d);
    desktop_.insert(d);
    desktop_.focus(d);
  }

protected:
  /** @brief Sees events no view handled. */
  virtual void handle_unhandled(event &e) const noexcept;

public:
  /**
   * @brief Opens the command palette (palette.hpp) with `set_palette`'s entries and the menu bar's, centred near
   * the top; the command picked goes where a menu's would.
   */
  void show_palette() const noexcept;

  /** @brief Told what to say aloud: see `set_announcer`. */
  using announce_handler = function<void(string_view)>;

  /**
   * @brief Gives a screen reader (or a braille display, or a log) words for what happens on screen: at each frame,
   * when the focus moved or the focused view changed, @p h gets one line from `view::describe`. A window or dialog
   * newly on top comes first ("dialog, Open file"), with a dialog's texts; then the label naming the focused view,
   * if any, and the view ("File name, edit, notes.txt"); in a menu, its current item. An empty handler stops it.
   */
  void set_announcer(announce_handler h RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    announcer_.set(std::move(h));
    announced_top_.set(nullptr);
    announced_leaf_.set(nullptr);
    const auto announced = announced_.borrow_mut();
    announced->clear();
  }

  /**
   * @brief Marks every control of the focused window (or dialog) with a key, `1`-`9` then `a`-`z` in Tab order;
   * the next key focuses the control it marks, and any key puts the marks away (Ctrl+G, `commands::focus_hints`).
   */
  void show_focus_hints() const noexcept;

  /** @brief Whether the marks of `show_focus_hints` are shown. */
  [[nodiscard]] bool focus_hints_shown() const noexcept { return static_cast<bool>(hints_root_.get()); }

  /**
   * @brief Opens the focused view's context menu (Shift+F10, the Menu key: `commands::context_menu`): asks the
   * focused view, at its cursor, then its owners (`view::open_context_menu`). False if none has one.
   */
  bool open_context_menu() const noexcept;

  /** @brief How long the mouse pointer rests on a view before its tooltip shows (`view::set_tooltip`). */
  void set_tooltip_delay(int ms) const noexcept { tooltip_delay_ms_.set(ms > 0 ? ms : 1); }

  /** @brief The tooltip on screen, or empty. */
  [[nodiscard]] string_view tooltip_shown() const noexcept { return tooltip_text_.get(); }

  /** @brief The view under the mouse pointer (`view::hovered`), or null. */
  // A view of the screen, not the application's storage.
  [[nodiscard]] reloco::optional<const view &> hovered_view() const noexcept {
    RELOCO_UNSAFE("track_pointer and view_leaving clear hover_ before the view goes") { return hover_.get().as_mut(); }
  }

  void view_leaving(const view &v) const noexcept override;

  /** @brief Commands for the palette besides the menu bar's; @p entries must outlive the application. */
  void set_palette(reloco::span<const palette_entry> entries RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    palette_entries_.set(entries);
  }

protected:
  /** @brief Pops up a list of the desktop's windows, topmost first, and focuses the one picked. */
  void show_window_list() const noexcept;

private:
  static constexpr std::size_t damage_rects = 4;

  // The top of the view tree: the desktop and the status line. It collects what needs drawing again.
  class RELOCO_POINTER MICROVIEW_API screen_root final : public group {
  public:
    MICROVIEW_OBJECT(screen_root, group);
    ~screen_root() override;
    screen_root(const screen_root &) = delete;
    screen_root &operator=(const screen_root &) = delete;
    screen_root(screen_root &&) = delete;
    screen_root &operator=(screen_root &&) = delete;

    explicit screen_root(const application &app RELOCO_LIFETIMEBOUND) noexcept : group({}), app_(app) {}

  protected:
    void damaged(rect r) const noexcept override { app_.add_damage(r); }
    [[nodiscard]] reloco::optional<const view_host &> provide_host() const noexcept override { return app_; }

  private:
    const application &app_;
  };

  void add_damage(rect r) const noexcept {
    const auto damage = damage_.borrow_mut();
    damage->add(r);
  }
  [[nodiscard]] extent frame_size() const noexcept {
    const auto frame = frame_.borrow();
    return frame->size();
  }

  // One more column either side, within @p frame, then out to whole wide characters, so none is cut in half.
  [[nodiscard]] static rect widen(const screen_buffer &frame, rect r) noexcept;

  [[nodiscard]] bool menu_open() const noexcept { return menu_.get() && menu_ref()->active(); }

  // Tells the announcer what changed since the last frame: see set_announcer.
  void announce() const noexcept;
  void announce_to(announce_handler &announcer) const noexcept;

  // The mouse pointer is at @p p on the screen ({-1, -1}: nowhere we track): the view under it is hovered, and its
  // tooltip waits to show.
  void track_pointer(point p) const noexcept;
  void show_tooltip() const noexcept;
  void hide_tooltip() const noexcept;
  // The next key after show_focus_hints: focuses the control it marks, if any; takes the marks away.
  void pick_focus_hint(event &e) const noexcept;
  void end_focus_hints() const noexcept;
  // Tooltips and focus marks, over the frame.
  void draw_overlays(const theme &colors) const noexcept;

  // The window list's pick: focus that window, if it is still on the desktop.
  void pick_window(std::size_t i) const noexcept;

  // Takes finished popups and ended dialogs off the screen, newest first, and tells their handlers.
  void close_finished() const noexcept;

  void layout(extent s) const noexcept;

  // Appends @p sv to @p out, as much as there is room to grow it for.
  static void append_to(reloco::vector<char> &out, string_view sv) noexcept {
    if (out.try_reserve(out.size() + sv.size())) {
      for (const char ch : sv) {
        (void)out.try_push_back(ch);
      }
    }
  }

  // Counts presses of the same button at the same place in quick succession: 2 is a double click.
  void count_clicks(event &e) const noexcept;

  void dispatch(event &e) const noexcept {
    overlays_.for_each([&e](frame_overlay &o) noexcept {
      if (!e.empty()) {
        o.overlay_event(e);
      }
    });
    if (!e.empty()) {
      route(e);
    }
    close_finished();
  }

  void route(event &e) const noexcept;

  // A command from the menu goes where a button's would: the focused window, then handle_unhandled.
  void finish(event &e) const noexcept {
    if (e.kind == event_kind::command) {
      desktop_.handle_event(e);
    }
    if (!e.empty()) {
      handle_unhandled(e);
    }
  }

  void menu_close() const noexcept {
    if (menu_.get()) {
      menu_ref()->close();
    }
  }

  // The open popup, the modal dialog and the menu bar: the application holds each from opening (setting) it until it
  // closes (is replaced), and the opener keeps it alive meanwhile.
  [[nodiscard]] reloco::optional<const popup &> popup_ref() const noexcept { return popups_.back(); }
  [[nodiscard]] reloco::optional<const dialog &> modal_ref() const noexcept { return modals_.back(); }
  // The help provider, hints window and theme.
  [[nodiscard]] reloco::optional<const help_provider &> help_ref() const noexcept { return help_.get(); }
  [[nodiscard]] reloco::optional<const group &> hints_ref() const noexcept {
    RELOCO_UNSAFE("view_leaving ends the hints when their window leaves: hints_root_ is null or live") {
      return hints_root_.get().as_mut();
    }
  }
  [[nodiscard]] reloco::optional<const theme &> theme_ref() const noexcept { return theme_.get(); }
  [[nodiscard]] reloco::optional<const menu_bar &> menu_ref() const noexcept { return menu_.get(); }

  reloco::ref_cell<reloco::optional<backend &>> backend_;
  reloco::allocator_ref alloc_;
  reloco::cell<reloco::optional<const theme &>> theme_{};
  reloco::pin_list<dialog, &dialog::stack_hook_> modals_; // open dialogs, the modal one last
  reloco::cell<reloco::optional<const menu_bar &>> menu_{};
  reloco::pin_list<popup, &popup::stack_hook_> popups_;     // open popups, the top one last
  reloco::pin_list<view_timer, &view_timer::hook_> timers_;          // armed, in no order
  reloco::pin_list<view_timer, &view_timer::firing_hook_> firing_; // the one whose handler runs, until it is destroyed
  reloco::ref_cell<link_table> links_; // the addresses the frame's cells link to (canvas::linked)
  reloco::ref_cell<screen_buffer> frame_;
  reloco::ref_cell<screen_buffer> overlay_frame_; // the frame with the overlays over it, while one is shown
  reloco::pin_list<frame_overlay, &frame_overlay::hook_> overlays_; // drawn first to last
  reloco::pin_list<view_watcher, &view_watcher::hook_> watchers_;
  reloco::cell<std::uint64_t> frames_{0};
  reloco::cell<graphics_protocol> graphics_{graphics_protocol::none}; // the backend's, as of the last pump
  reloco::cell<bool> overlay_dirty_{false};
  reloco::ref_cell<reloco::vector<char>> clipboard_;
  reloco::cell<std::uint64_t> double_click_ms_{500};
  reloco::cell<reloco::span<const key_binding>> key_bindings_{default_key_bindings};
  reloco::cell<reloco::optional<const help_provider &>> help_{};
  reloco::cell<reloco::span<const key_binding>> edit_key_bindings_ RELOCO_LT(bindings){default_edit_key_bindings};
  reloco::cell<std::uint64_t> last_press_ms_{0};
  reloco::cell<point> last_press_{point{-1, -1}};
  reloco::cell<mouse_button> last_button_{mouse_button::none};
  reloco::cell<std::uint8_t> clicks_{0};
  reloco::ref_cell<damage_region<damage_rects>> damage_{};
  screen_root root_{*this}; // before the views in it: they leave it as they go
  view_timer tooltip_timer_{root_};
  reloco::cell<reloco::value_ptr<const view>> hover_{};
  reloco::cell<reloco::value_ptr<const group>> hints_root_{}; // the window whose controls are marked
  reloco::cell<point> pointer_{point{-1, -1}};
  reloco::cell<string_view> tooltip_text_{};
  reloco::cell<rect> tooltip_rect_{};
  reloco::cell<int> tooltip_delay_ms_{700};
  menu_popup menu_popup_{};
  list_popup list_popup_{};
  reloco::cell<pick_handler> list_done_{};
  string_list_model window_titles_{alloc_}; // copies: a window may go while the list is open
  reloco::cell<reloco::span<const palette_entry>> palette_entries_{};
  reloco::cell<announce_handler> announcer_{};
  reloco::cell<reloco::value_ptr<const view>> announced_top_{}; // compared only: what was announced last
  reloco::cell<reloco::value_ptr<const view>> announced_leaf_{};
  reloco::ref_cell<description> announced_{};
  command_palette palette_{alloc_};
  reloco::ref_cell<reloco::vector<reloco::value_ptr<const window>>> window_list_{std::in_place, alloc_};
  class desktop desktop_{{}};
  status_line status_{{}, "~Alt+X~ Exit  ~F6~ Next  ~Ctrl+W~ Close"};
  reloco::cell<bool> running_{false};
};

} // namespace microview

#include "io.hpp" // application::run

RELOCO_TYPE_ID_NAME(microview::application::screen_root, "microview::application::screen_root");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "application.ipp"
#endif
