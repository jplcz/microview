// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file view.hpp
 * @brief `view` and `group`: the Turbo Vision-style tree of things on screen.
 *
 * A view has bounds in its owner's coordinates, draws itself through a canvas whose (0, 0) is its top-left corner,
 * and handles events. A group is a view holding other views in Z order (later inserted is on top) and one focused
 * child. Groups do not own their children: they are linked intrusively, so inserting never allocates; a view
 * unlinks itself when destroyed, and a group lets its children go when it is destroyed.
 *
 * Events travel down: keys and commands to the focused child first, mouse events to the topmost child under the
 * pointer (with its position made local to the child), and, once a child takes a button press, every mouse event
 * until the release (so dragging keeps working outside the child). A view that handles an event calls
 * `event::clear()`.
 *
 * Only what changed is drawn again. A view whose look changes calls `invalidate()`; moving, showing, hiding,
 * inserting, removing, restacking and focusing views invalidate on their own. The damaged area travels up to the
 * view at the top of the tree (`damaged()`), which the application turns into the cells it redraws: there, every
 * view the area touches is drawn again, clipped to it, bottom to top, so overlapping views stay right.
 */

#include "../canvas.hpp"
#include "../event.hpp"
#include "../geometry.hpp"
#include "../key_bindings.hpp"
#include "../object.hpp"
#include "../pixmap.hpp"

#include <reloco/array.hpp>
#include <reloco/expected.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/optional.hpp>
#include <reloco/pin_list.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

#include <utility>

#include <cstddef>
#include <cstdint>

namespace microview {

class group;
class popup;
class dialog;
class window;
struct menu_item;
class view;
class view_timer;

/** @brief Told what a dialog or popup ended with: a command, or 0 for a popup closed without a pick. */
using end_handler = function<void(command_id)>;
/** @brief Told the item picked from a list popup, or `no_pick`. */
using pick_handler = function<void(std::size_t)>;
inline constexpr std::size_t no_pick = ~std::size_t{0};

/**
 * @brief What a view says about itself to a screen reader (`view::describe`, `application::set_announcer`): parts
 * joined with ", ", hotkey marks (`~`) left out, cut short past 255 bytes.
 */
class MICROVIEW_API description {
public:
  /** @brief Adds @p part (nothing if it is empty). */
  void add(string_view part) noexcept;
  /** @brief Adds "@p i of @p n" (1-based @p i). */
  void add_position(std::size_t i, std::size_t n) noexcept {
    if (length_ > 0) {
      append(", ");
    }
    append_number(i);
    append(" of ");
    append_number(n);
  }
  /** @brief Adds the number @p v. */
  void add_number(std::int64_t v) noexcept;
  [[nodiscard]] string_view text() const & noexcept RELOCO_LIFETIMEBOUND {
    RELOCO_UNSAFE("the characters are this object's own, and the length counts those written") {
      return {bytes_.data(), length_};
    }
  }
  string_view text() const && = delete;
  [[nodiscard]] bool empty() const noexcept { return length_ == 0; }
  void clear() noexcept { length_ = 0; }

private:
  void append(string_view s) noexcept {
    for (const char c : s) {
      if (length_ < bytes_.size()) {
        bytes_[length_++] = c;
      }
    }
  }
  void append_number(std::uint64_t v) noexcept;

  reloco::array<char, 255> bytes_{};
  std::size_t length_{0};
};

/**
 * @brief What the application offers the views in its tree: popups, the clipboard and the time. A view reaches it
 * with `view::host()`; outside an application there is none, and views do without (no popup opens, the clipboard
 * stays empty).
 */
/**
 * @brief The edges of its owner a view keeps its distance to when the owner is resized: left and top by default
 * (it stays put). Left and right together stretch it with the owner; right alone moves it along; neither keeps it
 * centred. The same for top and bottom.
 */
enum class anchor : std::uint8_t { none = 0, left = 1, top = 2, right = 4, bottom = 8, all = 15 };

[[nodiscard]] constexpr anchor operator|(anchor a, anchor b) noexcept {
  return static_cast<anchor>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b));
}
[[nodiscard]] constexpr bool has(anchor set, anchor a) noexcept {
  return (static_cast<std::uint8_t>(set) & static_cast<std::uint8_t>(a)) != 0;
}

class MICROVIEW_API view_host {
public:
  /**
   * @brief Shows @p p at @p screen_pos (moved to stay on screen) and returns at once; @p done is called with its
   * result when it finishes. @p p must stay alive until then. Works under any loop, the reactor's included.
   */
  virtual void open_popup(const popup &p, point screen_pos, end_handler done) const noexcept = 0;
  /**
   * @brief Takes @p p off the screen now, if it is open, without calling its handler: for whoever waits on it
   * going away (a coroutine destroyed mid-wait). Popups it opened stay open.
   */
  virtual void close_popup(const popup &p) const noexcept = 0;
  /** @brief Takes @p d off the screen now, if it is open, without calling its handler: for a dialog destroyed open. */
  virtual void close_dialog(const dialog &d) const noexcept = 0;
  /** @brief The keys editing views read as cut, copy, paste, select all, undo and redo (key_bindings.hpp). */
  [[nodiscard]] virtual reloco::span<const key_binding> edit_key_bindings() const noexcept;
  /**
   * @brief Pops up a menu of @p items (they must outlive it) at @p screen_pos, in a popup the host owns; @p done
   * gets the command picked, or 0. Returns that popup (for `close_popup`), or null, and no call, when the host's
   * menu is already open or @p items is empty.
   */
  virtual reloco::optional<const popup &> open_menu(reloco::span<const menu_item> items RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                              point screen_pos,
                                              end_handler done RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept = 0;
  /**
   * @brief Pops up a list of @p items (they must outlive it) @p width wide and at most @p rows tall at
   * @p screen_pos, with @p current highlighted, in a popup the host owns; @p done gets the index picked, or
   * `no_pick`. Returns that popup, or null, and no call, when the host's list is already open or @p items is empty.
   */
  virtual reloco::optional<const popup &> open_list(reloco::span<const string_view> items RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                              int width, int rows, std::size_t current, point screen_pos,
                                              pick_handler done RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept = 0;
  /** @brief Replaces the clipboard's text. */
  virtual void copy_to_clipboard(string_view text) const noexcept = 0;
  /** @brief The clipboard's text, valid until the next clipboard call. */
  [[nodiscard]] virtual reloco::cell_ref<string_view> clipboard() const noexcept RELOCO_LIFETIMEBOUND = 0;
  /** @brief Milliseconds on a steady clock (0 when there is none). */
  [[nodiscard]] virtual std::uint64_t now_ms() const noexcept = 0;
  /** @brief Arms @p t (already set up by `view_timer::start`); false when the host keeps no time. A timer disarms
   * itself (`view_timer::stop`, or as it goes). */
  virtual bool add_timer(const view_timer &t) const noexcept = 0;
  /** @brief @p v is leaving the screen (taken out of its group): the host forgets it, and whatever is inside it. */
  virtual void view_leaving(const view &v) const noexcept { (void)v; }
  /**
   * @brief Makes @p image known to the output, to show over @p cells (columns, rows): its id for `image_cell`s, or 0
   * when the output shows no images (`image_view` then draws half blocks). The pixels must stay as they are while
   * any cell of the frame shows the id; `release_image` lets the output forget them.
   */
  [[nodiscard]] virtual std::uint32_t attach_image(const pixmap &image, extent cells) const noexcept {
    (void)image;
    (void)cells;
    return 0;
  }
  virtual void release_image(std::uint32_t id) const noexcept { (void)id; }
  /** @brief @p v's value changed (`view::value_changed`). Nothing by default. */
  virtual void view_value_changed(const view &v) const noexcept { (void)v; }

protected:
  view_host() noexcept = default;
  view_host(const view_host &) = default;
  view_host &operator=(const view_host &) = default;
  view_host(view_host &&) = default;
  view_host &operator=(view_host &&) = default;
  ~view_host() = default;
};

/**
 * @brief A timer a view owns: calls its handler from the application's loop (the blocking one or a reactor's)
 * once @p interval_ms passed, and again every @p interval_ms if it repeats. For animations and auto-repeat.
 *
 * It needs the view on a screen whose backend keeps time (`now_ms() != 0`): `start` returns false otherwise.
 * Destroying the timer, or the application, disarms it; nothing is allocated. The handler runs like an event
 * handler: views it changes are drawn afterwards, and it may start or stop timers, its own included.
 */
class RELOCO_POINTER MICROVIEW_API view_timer {
public:
  using handler = function<void()>;

  /** @brief A timer of @p owner, which it is usually a member of: it runs in the application @p owner is in. */
  explicit view_timer(const view &owner RELOCO_LIFETIMEBOUND) noexcept : owner_(owner) {}
  ~view_timer() { stop(); }
  view_timer(const view_timer &) = delete;
  view_timer &operator=(const view_timer &) = delete;
  view_timer(view_timer &&) = delete;
  view_timer &operator=(view_timer &&) = delete;

  /** @brief Sets what runs when the timer expires; from its own handler too, which then runs no more. */
  template <typename F> void on_expiry(F &&f) const noexcept { handler_.set(handler(std::forward<F>(f))); }

  /** @brief Arms the timer, replacing an earlier start; false when its view is on no screen that keeps time. */
  bool start(int interval_ms, bool repeat = false) const noexcept;
  void stop() const noexcept { hook_.unlink(); }
  [[nodiscard]] bool pending() const noexcept { return hook_.linked(); }

private:
  friend class application;
  // A cell (Rust: `Cell<Option<Box<dyn FnMut()>>>`): the application takes the handler out to run it, so the handler
  // may set another or destroy the timer, and puts it back if the timer is still there (firing_hook_).
  reloco::cell<handler> handler_{};

  const view &owner_;
  reloco::pin_list_hook hook_;        // on its host's armed timers while pending
  reloco::pin_list_hook firing_hook_; // on its host's firing list while its handler runs
  reloco::cell<std::uint64_t> deadline_ms_{0U};
  reloco::cell<int> interval_ms_{0};
  reloco::cell<bool> repeat_{false};
};

/**
 * @brief A link from one view to another that the other clears when it is destroyed, so it never dangles: what a
 * label names (`label::set_link`). The holder must not move (copy and move are deleted).
 */
class RELOCO_PIN_LINK MICROVIEW_API view_link {
public:
  view_link() noexcept = default;
  view_link(const view_link &) = delete;
  view_link &operator=(const view_link &) = delete;
  view_link(view_link &&) = delete;
  view_link &operator=(view_link &&) = delete;
  ~view_link() { hook_.unlink(); }

  /** @brief The view linked to; none when unlinked, or once it is gone. */
  [[nodiscard]] reloco::optional<const view &> get() const noexcept {
    RELOCO_UNSAFE("a view clears the links to it when it is destroyed (~view): target_ is null or live") {
      return target_.as_mut();
    }
  }
  /** @brief Links to @p v (unlinking from the view linked before). */
  void set(const view &v) noexcept;
  void reset() noexcept {
    hook_.unlink();
    target_ = nullptr;
  }

private:
  friend class view;
  reloco::value_ptr<const view> target_{};
  reloco::pin_list_hook hook_; // on target_'s links
};

// A pinned link (tokio's intrusive nodes under Pin and Drop): a view does not move, and as it goes it leaves its
// group and clears the links naming it, as a group unlinks its children; so the pointers to it stay valid.
class RELOCO_PIN_LINK RELOCO_POINTER MICROVIEW_API view : public object {
public:
  MICROVIEW_ABSTRACT(view, object);
  explicit view(rect bounds) noexcept : bounds_(bounds) {}
  view(const view &) = delete;
  view &operator=(const view &) = delete;
  view(view &&) = delete;
  view &operator=(view &&) = delete;
  virtual ~view();

  [[nodiscard]] rect bounds() const noexcept { return bounds_.get(); }
  [[nodiscard]] extent size() const noexcept { return bounds_.get().size(); }
  /** @brief Moves or resizes the view (in its owner's coordinates); a new size calls `resized`. */
  void set_bounds(rect r) const noexcept {
    if (r != bounds_.get()) {
      damage_in_owner(footprint());
      const extent old = bounds_.get().size();
      bounds_.set(r);
      damage_in_owner(footprint());
      if (old != r.size()) {
        resized(old);
      }
    }
  }

  /** @brief Which edges of the owner the view follows when the owner is resized (see `anchor`). */
  [[nodiscard]] anchor anchors() const noexcept { return anchors_.get(); }
  void set_anchors(anchor a) const noexcept { anchors_.set(a); }

  /**
   * @brief How a `box` (layout.hpp) sizes the view along its direction: @p size cells, plus a @p weight share of
   * what is left over after every child's size (0: none).
   */
  void set_layout_hint(int size, int weight = 0) const noexcept {
    hint_size_.set(size > 0 ? size : 0);
    hint_weight_.set(weight > 0 ? weight : 0);
  }
  [[nodiscard]] int layout_size() const noexcept { return hint_size_.get(); }

  /** @brief The help topic for this view (help.hpp); 0, the default, means "ask the owner". */
  void set_help_context(std::uint32_t topic) const noexcept { help_context_.set(topic); }
  [[nodiscard]] std::uint32_t help_context() const noexcept { return help_context_.get(); }
  /** @brief This view's help topic, or the first one set on the way up its owners; 0 if none. */
  [[nodiscard]] std::uint32_t effective_help_context() const noexcept;
  [[nodiscard]] int layout_weight() const noexcept { return hint_weight_.get(); }

  [[nodiscard]] bool visible() const noexcept { return visible_.get(); }
  void set_visible(bool v) const noexcept {
    if (v != visible_.get()) {
      visible_.set(v);
      damage_in_owner(footprint());
    }
  }

  /** @brief Whether the view casts a shadow: two columns to its right and a row below it, darkening what is there. */
  [[nodiscard]] bool has_shadow() const noexcept { return shadow_.get(); }
  void set_shadow(bool s) const noexcept {
    if (s != shadow_.get()) {
      damage_in_owner(footprint());
      shadow_.set(s);
      damage_in_owner(footprint());
    }
  }
  /**
   * @brief Draws the view, and the views inside it, with @p t (it must outlive the view) instead of the theme around
   * it: a warning dialog in red, a panel in other colors. Popups the view opens keep the application's theme.
   */
  void set_theme(const theme &t RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    theme_.set(t);
    invalidate();
  }
  /** @brief Draws the view with the theme around it again. */
  void clear_theme() const noexcept {
    theme_.set(reloco::nullopt);
    invalidate();
  }
  /** @brief The theme set with `set_theme`; null when the view draws with the theme around it. */
  [[nodiscard]] reloco::optional<const theme &> own_theme() const noexcept { return theme_.get(); }
  /** @brief What the view covers in its owner's coordinates: its bounds, and its shadow if it has one. */
  [[nodiscard]] rect footprint() const noexcept {
    const rect b = bounds_.get();
    return shadow_.get() ? rect{b.x, b.y, b.width + 2, b.height + 1} : b;
  }

  /** @brief Where the view's (0, 0) is in the coordinates of the top of its tree (the screen, in an application). */
  [[nodiscard]] point screen_origin() const noexcept;

  /** @brief The application's services, or null outside an application. */
  RELOCO_LT_RETURN(host) [[nodiscard]] reloco::optional<const view_host &> host() const noexcept;

  /** @brief Marks the whole view for drawing again. */
  void invalidate() const noexcept { invalidate({0, 0, size().width, size().height}); }
  /** @brief Marks @p local (in the view's own coordinates) for drawing again. */
  void invalidate(rect local) const noexcept {
    damage_in_owner(local.intersect(rect::at({}, size())).moved(bounds_.get().origin()));
  }
  [[nodiscard]] bool focusable() const noexcept { return focusable_.get(); }
  void set_focusable(bool f) const noexcept { focusable_.set(f); }
  /** @brief Whether this view is its owner's focused child, all the way up. */
  [[nodiscard]] bool focused() const noexcept;

  /** @brief Focuses this view: each owner on the way up focuses the one below it (each must be focusable). */
  void take_focus() const noexcept;

  /**
   * @brief A line of text shown by the mouse pointer once it rests on the view (or on a view inside it without
   * one); it must outlive the view. Empty, the default: none.
   */
  void set_tooltip(string_view text RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept { tooltip_.set(text); }
  [[nodiscard]] string_view tooltip() const noexcept { return tooltip_.get(); }

  /** @brief Whether the mouse pointer is over this view, and over no view inside it. */
  [[nodiscard]] bool hovered() const noexcept { return hovered_.get(); }

  [[nodiscard]] reloco::optional<const group &> owner() const noexcept {
    RELOCO_UNSAFE("a group unlinks its children before it is destroyed: owner_ is null or the live group, which the "
                  "tree hands out as its views are linked, mutably") {
      const group *const o = owner_.get();
      if (o == nullptr) {
        return reloco::nullopt;
      }
      return const_cast<const group &>(*o);
    }
  }
  /** @brief The child of the owner above this one (bottom to top, the order `group::for_each` goes in); null at the
   * top. */
  [[nodiscard]] reloco::optional<const view &> next_sibling() const noexcept;
  /** @brief The sibling below in Z order (towards the bottom), if any. */
  [[nodiscard]] reloco::optional<const view &> previous_sibling() const noexcept;

  /** @brief Draws the whole view; @p c is clipped to the view and to everything above it on screen. */
  virtual void draw(canvas &c) const noexcept = 0;
  virtual void handle_event(event &e) const noexcept { (void)e; }

  /**
   * @brief Sees key events the focused view left alone, so a view can react to its hotkey (Alt+letter on a
   * button) without having the focus. Groups pass it on to their children.
   */
  virtual void handle_hotkey(event &e) const noexcept { (void)e; }

  /**
   * @brief Says what the view is and holds, for a screen reader: its kind ("button"), its name and its value, in
   * that order. Nothing by default.
   */
  virtual void describe(description &d) const noexcept { (void)d; }
  /** @brief The view this one names (a label's link), or null. */
  [[nodiscard]] virtual reloco::optional<const view &> names() const noexcept RELOCO_LIFETIMEBOUND {
    return reloco::nullopt;
  }

  /**
   * @brief Opens the view's context menu at @p local (its own coordinates), as a right click would: for Shift+F10 and
   * the Menu key, which ask the focused view, then its owners. False, the default, when it has none.
   */
  virtual bool open_context_menu(point local) const noexcept {
    (void)local;
    return false;
  }

  /** @brief Where to show the text cursor while this view has the focus, in its own coordinates; none by default. */
  [[nodiscard]] virtual reloco::optional<point> cursor() const noexcept { return reloco::nullopt; }

  /** @brief The style of the surface this view sits on (text on a window or dialog); asks the owner by default. */
  [[nodiscard]] virtual const style &body_style(const theme &t RELOCO_LIFETIMEBOUND) const noexcept;

  /** @brief This view as a group, or null (instead of RTTI). */
  [[nodiscard]] virtual reloco::optional<const group &> as_group() const noexcept { return reloco::nullopt; }
  /** @brief This view as a window, or null (instead of RTTI). */
  [[nodiscard]] virtual reloco::optional<const window &> as_window() const noexcept { return reloco::nullopt; }

  /**
   * @brief Tab: takes the focus from outside, at its first tab stop (its last, for Shift+Tab). A control is a stop
   * itself; a group goes into its children. False if there is no stop in it. Its owner then focuses it.
   */
  [[nodiscard]] virtual bool enter_focus(bool forward) const noexcept;
  /** @brief Tab: moves the focus to the next stop inside this view (the previous, backwards); false past its last. */
  [[nodiscard]] virtual bool step_focus(bool forward) const noexcept {
    (void)forward;
    return false;
  }

  /**
   * @brief Whether the view's contents are acceptable, before a dialog ends with `ok`: an input line asks its
   * validator. A group asks its children and stops at the first failure, which it focuses.
   */
  [[nodiscard]] virtual result<void> validate() const noexcept { return {}; }

protected:
  /**
   * @brief Tells the host the view's value changed (text typed, a box checked, an item picked), by the user or by
   * code: what binds views to data (`data_bindings`) hears it. Controls call it; nothing happens outside a host.
   */
  void value_changed() const noexcept;

  /** @brief The view's size changed from @p old_size (by `set_bounds`); a group moves its anchored children. */
  virtual void resized(extent old_size) const noexcept { (void)old_size; }

  /**
   * @brief Called on the view at the top of a tree (one without an owner) when @p r, in the coordinates its own
   * bounds are in, needs drawing again. Nothing by default; the application's screen collects it.
   */
  virtual void damaged(rect r) const noexcept { (void)r; }

  /** @brief Called on the view at the top of a tree by `host()`; the application's screen answers. */
  [[nodiscard]] virtual reloco::optional<const view_host &> provide_host() const noexcept { return reloco::nullopt; }

  /** @brief The mouse pointer came over the view or left it (`hovered()`); nothing by default. */
  virtual void hover_changed() const noexcept {}

  /**
   * @brief The view is being taken out of @p h's tree, on its own or inside a group that is: let go of what the host
   * keeps for it (`image_view` releases its picture). Nothing by default; a group tells its children.
   */
  virtual void leaving_host(const view_host &h) const noexcept { (void)h; }

private:
  friend class group;
  friend class application; // sets hovered_
  friend class view_link;   // joins linked_from_

  // Reports @p r, in the owner's coordinates, up to the top of the tree; each group on the way clips it.
  void damage_in_owner(rect r) const noexcept;

  // The view's state is in cells (gtk-rs' model: a view is changed through shared access, so a view can be linked
  // into the group that holds it as a member, and its handlers can reach the view around them).
  reloco::cell<rect> bounds_;
  reloco::cell<const group *> owner_ RELOCO_LT(host){nullptr};
  reloco::pin_list_hook sibling_hook_;                           // on owner_'s children
  reloco::pin_list<view_link, &view_link::hook_> linked_from_{}; // links to this view, cleared as it goes
  reloco::cell<string_view> tooltip_{};
  reloco::cell<reloco::optional<const theme &>> theme_{};
  reloco::cell<int> hint_size_{0};
  reloco::cell<int> hint_weight_{0};
  reloco::cell<std::uint32_t> help_context_{0U};
  reloco::cell<anchor> anchors_{anchor::left | anchor::top};
  reloco::cell<bool> visible_{true};
  reloco::cell<bool> focusable_{false};
  reloco::cell<bool> shadow_{false};
  reloco::cell<bool> hovered_{false};
  reloco::cell<bool> current_in_owner_{false};      // its group's focused child (`group::current`)
  reloco::cell<bool> mouse_target_in_owner_{false}; // its group sends it the mouse until the button is released
};

class MICROVIEW_API group : public view {
public:
  MICROVIEW_OBJECT(group, view);
  using view::view;
  ~group() override;
  group(const group &) = delete;
  group &operator=(const group &) = delete;
  group(group &&) = delete;
  group &operator=(group &&) = delete;

  /** @brief Adds @p v on top; it takes the focus if it can. @p v must not be in a group already. */
  void insert(const view &v) const noexcept;

  /** @brief Takes @p v out of this group (the focus moves to the next focusable child). */
  void remove(const view &v) const noexcept {
    if (v.owner_.get() != this) {
      return;
    }
    if (v.current_in_owner_.get()) {
      focus_next(false); // to the one below, as when a window closes
      v.current_in_owner_.set(false);
    }
    v.mouse_target_in_owner_.set(false);
    if (const reloco::optional<const view_host &> h = host()) {
      h->view_leaving(v); // the application forgets the view under the mouse, if it is v or inside it
      v.leaving_host(*h);
    }
    v.damage_in_owner(v.footprint()); // what it covered shows again
    children_.remove(v);
    v.owner_.set(nullptr);
  }

  /** @brief Moves @p v to the top of the Z order. */
  void bring_to_front(const view &v) const noexcept;

  /** @brief Focuses @p v (a focusable child); in a group that raises its focused child, brings it to the front. */
  void focus(const view &v) const noexcept {
    if (v.owner_.get() == this && v.focusable_.get()) {
      set_current(v);
      if (raises_focused_.get()) {
        bring_to_front(v);
      }
    }
  }

  /**
   * @brief Goes into the children in insertion order: the first that takes the focus gets it. A focusable group
   * with no stop inside (a control made of views) is a stop itself.
   */
  [[nodiscard]] bool enter_focus(bool forward) const noexcept override;

  /** @brief Inside the focused child first, then on through the children after it (before it, backwards). */
  [[nodiscard]] bool step_focus(bool forward) const noexcept override;

  /**
   * @brief Moves the focus to the next focusable child (F6), or the previous one, wrapping around; one level only
   * (Tab goes through every level: `step_focus`).
   *
   * Children are in insertion order, so Tab follows the order controls were inserted. In a group that raises its
   * focused child (the desktop), the order is the stacking order instead: forward brings up the bottom window,
   * backward sends the current one to the bottom, so every window gets its turn.
   */
  void focus_next(bool forward = true) const noexcept;

  /** @brief Moves @p v to the bottom of the Z order. */
  void send_to_back(const view &v) const noexcept;

  /**
   * @brief The innermost visible view at @p p (in this group's own coordinates): a child, a view inside it, or this
   * group itself where no child is; null outside the group. @p origin gets that view's origin in the same coordinates.
   */
  // A view the group is linked to, not its storage.
  [[nodiscard]] reloco::optional<const view &> view_at(point p, point &origin) const noexcept RELOCO_LIFETIMEBOUND;

  /**
   * @brief Calls `f(view &)` for every Tab stop inside this group, in Tab order: visible focusable views, inside
   * visible focusable groups (a group with no stop inside is a stop itself).
   */
  template <typename F> void for_each_focus_stop(F &&f) const noexcept {
    reloco::optional<const view &> pending{}; // a group: a stop unless a stop inside it follows
    reloco::optional<const view &> v = first_child();
    while (v) {
      if (v->visible_.get() && v->focusable_.get()) {
        if (pending && !inside(*v, *pending)) {
          RELOCO_UNSAFE("each stop is handed out once, and the walk does not change the tree, so the views f may "
                        "keep are distinct (Rust's IterMut)") {
            f(*pending);
          }
        }
        pending = reloco::nullopt;
        const reloco::optional<const group &> g = v->as_group();
        if (g && g->first_child()) {
          pending = v;
          v = g->first_child();
          continue;
        }
        RELOCO_UNSAFE("each stop is handed out once, and the walk does not change the tree, so the views f may keep "
                      "are distinct (Rust's IterMut)") {
          f(*v);
        }
      }
      while (v && !v->next_sibling()) { // past the last child: on after its group
        v = v->owner().as_ptr() == this ? reloco::nullopt : reloco::optional<const view &>(v->owner());
      }
      if (v) {
        v = v->next_sibling();
      }
    }
    if (pending) {
      RELOCO_UNSAFE("each stop is handed out once, and the walk does not change the tree, so the views f may keep "
                    "are distinct (Rust's IterMut)") {
        f(*pending);
      }
    }
  }

  /** @brief The focused view at the end of the focus chain from here, and its origin in this group's coordinates. */
  // A view the group is linked to, not its storage.
  [[nodiscard]] reloco::optional<const view &> focused_leaf(point &origin) const noexcept;

  // A view the group is linked to, not its storage.
  [[nodiscard]] reloco::optional<const view &> current() const noexcept {
    for (reloco::optional<const view &> v = last_child(); v; v = children_.prev(*v)) { // a raised one is on top
      if (v->current_in_owner_.get()) {
        return v;
      }
    }
    return reloco::nullopt;
  }

  /** @brief The bottom child, the first `for_each` visits; null when there is none. */
  // children are linked, not owned.
  [[nodiscard]] reloco::optional<const view &> first_child() const noexcept { return children_.front(); }
  /** @brief The topmost child, if any. */
  [[nodiscard]] reloco::optional<const view &> last_child() const noexcept { return children_.back(); }
  /** @brief Calls `f(view &)` for every child, bottom to top. */
  template <typename F> void for_each(F &&f) const noexcept {
    children_.for_each(std::forward<F>(f)); // f may remove any child
  }

  /** @brief Draws the background, then every visible child (and its shadow) that reaches into the canvas' clip. */
  void draw(canvas &c) const noexcept override;

  /** @brief Asks every child to validate, in insertion order; focuses the first that fails and returns its error. */
  [[nodiscard]] result<void> validate() const noexcept override;

  void handle_event(event &e) const noexcept override;

  void handle_hotkey(event &e) const noexcept override;

  [[nodiscard]] reloco::optional<const group &> as_group() const noexcept RELOCO_LIFETIMEBOUND override {
    return *this;
  }

protected:
  friend class view;

  /** @brief Takes the focus off the children: the group itself is the focused view (a tab view's strip). */
  void focus_self() const noexcept { set_current(reloco::nullopt); }

  /** @brief Whether focusing a child also brings it to the front (the desktop's windows); off for controls. */
  void set_raises_focused(bool raise) const noexcept { raises_focused_.set(raise); }

  void leaving_host(const view_host &h) const noexcept override;

  /** @brief Draws what is behind the children; nothing by default. */
  virtual void draw_background(canvas &c) const noexcept { (void)c; }

  /** @brief Moves and stretches the children by their anchors, to follow the group's new size. */
  void resized(extent old_size) const noexcept override;

private:
  // Whether @p v is inside @p outer (at any depth).
  [[nodiscard]] static bool inside(const view &v, const view &outer) noexcept {
    for (reloco::optional<const group &> o = v.owner(); o; o = o->owner()) {
      if (o.as_ptr() == &outer) {
        return true;
      }
    }
    return false;
  }

  // The focused child changes look (and so does everything in them): both are drawn again.
  void set_current(reloco::optional<const view &> v) const noexcept;

  void route_mouse(event &e) const noexcept;
  // The child that gets the mouse until its button is released; none when no button is held.
  [[nodiscard]] reloco::optional<const view &> mouse_target() const noexcept {
    for (reloco::optional<const view &> v = last_child(); v; v = children_.prev(*v)) {
      if (v->mouse_target_in_owner_.get()) {
        return v;
      }
    }
    return reloco::nullopt;
  }

  reloco::pin_list<view, &view::sibling_hook_> children_; // bottom to top
  reloco::cell<bool> raises_focused_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::group, "microview::group");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "view.ipp"
#endif
