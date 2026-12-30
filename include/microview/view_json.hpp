// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

/**
 * @file view_json.hpp
 * @brief Views made from JSON: a document describes a tree of views (a window, its layout boxes, labels, buttons,
 * lists, tables, ...), and a `view_set` makes them and owns them.
 *
 * ```json
 * { "type": "dialog", "title": "Find", "bounds": [10, 4, 40, 9], "children": [
 *   { "type": "label", "text": "~T~ext:", "bounds": [2, 2, 6, 1], "link": "text" },
 *   { "type": "input", "id": "text", "bounds": [8, 2, 28, 1], "capacity": 80 },
 *   { "type": "button", "text": "~O~K", "command": "ok", "bounds": [8, 5, 10, 2] } ] }
 * ```
 * ```cpp
 * microview::view_set views;
 * microview::view_load_error error;
 * const auto root = views.load(text, error); // error.where: "/children/2/command", error.message: what is wrong
 * if (root) {
 *   app.desktop().insert(root->get());
 *   views.find<microview::input_line>("text")->set_text("hello");
 * }
 * ```
 *
 * The document is the views' structure and text; their behaviour stays in code: models, callbacks and handlers are
 * set on the views once they are made, found by `id`. Every string the views show is copied into the set, so the
 * document can go once loaded; everything the set makes comes from its allocator.
 *
 * A view is an object with a `type` and the type's properties, and these, which every type has:
 * - `id`: a name to `find` it by, unique in the set;
 * - `bounds`: `[x, y, width, height]` in its owner (default all 0, for views a `box`, `grid` or `splitter` places);
 * - `size`, `weight`: its layout hint in a `box` (`view::set_layout_hint`);
 * - `visible` (default true), `shadow`, `tooltip`, `help` (a help topic number), `anchors` (`["right", "bottom"]`);
 * - `bind`: a JSON Pointer (`/user/name`) to the value it shows, which `data_bindings::bind_all` binds it to;
 * - `theme`: the theme it and the views in it draw with (`view::set_theme`): a name (`view_load_options::themes`,
 *   then `builtin_themes`: `"dark"`), or an object of the styles it changes, by `theme_json`'s names, over
 *   `view_load_options::base_theme` or a named `base`: `{"base": "dark", "button": {"fg": "white", "bg": "red"}}`;
 * - `children`: the views in it, for the types that take any.
 *
 * The types microview knows; controls add their own by registering them (`view_type_registration`, which
 * `view_type::of` fills from the control's `json_name`, `from_json` and `adopt_json`), and a load can add more
 * (`view_load_options::types`):
 * - `group`, `window` and `dialog` (`title`): their children go in, in order;
 * - `box` (`direction`: `"row"` or `"column"`, the default; `gap`): lines its children up;
 * - `grid` (`columns` and `rows`: `[{"size": 10}, {"weight": 1}]`; `cells`: `[{"column": 0, "row": 1, "columns": 2,
 *   "rows": 1}]`, the children's in order, the rest flowing on; `gap` between columns, `row_gap` between rows);
 * - `splitter` (`direction`, `position`, `minimums: [first, second]`): exactly two children, its panes;
 * - `label` (`text`, `link`: the id of the view its hot key focuses), `text` (static text), `status` (a status line);
 * - `markdown` (`text`; `scroll_bar`: the id of its scroll bar): Markdown, wrapped and scrolled;
 * - `button` (`text`, `command`), `check` (`text`, `checked`), `radio` (`items`: strings, `value`);
 * - `input` (`capacity`: bytes, default 256; `text`; `validator`: `{"range": [min, max]}`, `{"filter": "chars"}` or
 *   `{"picture": "###-###"}`);
 * - `list` (`items`, `scroll_bar`: the id of its scroll bar), `scroll_bar`;
 * - `table` (`columns`, `scroll_bar`), `tree` (`nodes`) and `tree_table` (`columns`, `nodes`), where a column is
 *   `{"title", "width", "min_width", "align": "left"/"right"/"center", "sortable", "painter", "maximum"}` (the
 *   painters `"check"` and `"progress"`, to `maximum`, are built in; more come from `view_load_options::painters`)
 *   and a node is `{"text", "open", "nodes": [...]}`.
 *
 * A command is a number or a name: the caller's (`view_load_options::commands`), or a standard one: `ok`, `cancel`,
 * `yes`, `no`, `close`, `quit`, `help`, `cut`, `copy`, `paste`, `undo`, `redo`, `find`, `select_all`, `zoom`.
 *
 * Loading is all or nothing: a document with a mistake (an unknown type or property, a value of the wrong kind, an
 * id used twice or linked to but missing) makes nothing, and `view_load_error` says where, as a JSON Pointer, and
 * what. Documents nest views and tree nodes without recursion, up to `view_load_options::max_depth` deep.
 */

#pragma once

#include "config.hpp"
#include "event.hpp"
#include "theme_json.hpp"
#include "views/cell_painter.hpp"
#include "views/view.hpp"

#include <reloco/allocator.hpp>
#include <reloco/boxed_slice.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/flat_hash_map.hpp>
#include <reloco/guarded_mutex.hpp>
#include <reloco/inline_string.hpp>
#include <reloco/json.hpp>
#include <reloco/json_serialize.hpp>
#include <reloco/keyed_hash.hpp>
#include <reloco/pin_list.hpp>
#include <reloco/ptr.hpp>
#include <reloco/send_sync.hpp>
#include <reloco/type_id.hpp>
#include <reloco/typed_arena.hpp>
#include <reloco/unique_polymorphic_ptr.hpp>
#include <reloco/unique_ptr.hpp>
#include <reloco/vector.hpp>

#include <cstdint>
#include <functional>
#include <type_traits>
#include <utility>

namespace microview {

class view_builder;
class view_set;
class view_writer;

/** @brief A command's name in documents. */
struct RELOCO_POINTER command_name {
  string_view name{};
  command_id id{0};
};

/** @brief A cell painter's name in documents (a table column's `painter`); the painter must outlive the views. */
struct RELOCO_POINTER painter_name {
  string_view name{};
  reloco::optional<const cell_painter &> painter{};
};

/** @brief A theme's name in documents (a view's `theme`); the theme must outlive the views. */
struct RELOCO_POINTER theme_name {
  string_view name{};
  reloco::optional<const theme &> colors{};
};

/**
 * @brief A kind of view documents can name: `make` reads the view's properties through the builder and makes it
 * (`view_builder::make`); `adopt`, for types that take children, puts them in once they are made, in order;
 * `save` writes the properties back (`view_set::save`), its state as it is now included.
 */
struct RELOCO_POINTER view_type {
  using make_fn = result<const view &> (*)(view_builder &b) noexcept;
  using adopt_fn = result<void> (*)(view_builder &b, const view &parent,
                                    reloco::span<const reloco::optional<const view &>> children) noexcept;
  using save_fn = result<void> (*)(view_writer &w, const view &v) noexcept;
  string_view name{};
  make_fn make = nullptr;
  adopt_fn adopt = nullptr; ///< None: the type takes no children.
  save_fn save = nullptr;   ///< None: only what every view has is saved.
  reloco::type_id type{};   ///< The class `make` makes: saving checks a view is one (none: not checked).

  /**
   * @brief The type of the control @p T, which describes itself: `T::json_name`, the name documents use;
   * `T::from_json`, its `make`; if it takes children, `T::adopt_json`, its `adopt`; and, if it saves more than what
   * every view has, `T::to_json`, its `save`.
   */
  template <typename T> [[nodiscard]] static constexpr view_type of() noexcept;
};

namespace detail::view_json {
template <typename T, typename = void> struct has_adopt : std::false_type {};
template <typename T> struct has_adopt<T, std::void_t<decltype(&T::adopt_json)>> : std::true_type {};
template <typename T, typename = void> struct has_save : std::false_type {};
template <typename T> struct has_save<T, std::void_t<decltype(&T::to_json)>> : std::true_type {};
} // namespace detail::view_json

template <typename T> constexpr view_type view_type::of() noexcept {
  view_type t{T::json_name, &T::from_json, nullptr, nullptr, reloco::type_id::of<T>()};
  if constexpr (detail::view_json::has_adopt<T>::value) {
    t.adopt = &T::adopt_json;
  }
  if constexpr (detail::view_json::has_save<T>::value) {
    t.save = &T::to_json;
  }
  return t;
}

class view_type_registry;

/** @brief The application's registry: the types controls registered themselves in. */
[[nodiscard]] MICROVIEW_API const view_type_registry &view_types() noexcept;

/**
 * @brief A type registered while this lives: one line next to a control makes documents able to name it.
 *
 * ```cpp
 * class gauge : public microview::view {
 * public:
 *   MICROVIEW_OBJECT(gauge, microview::view);
 *   static constexpr microview::string_view json_name = "gauge";
 *   static microview::result<microview::view &> from_json(microview::view_builder &b) noexcept;
 *   ...
 * };
 * inline const microview::view_type_registration gauge_type{microview::view_type::of<gauge>()};
 * ```
 *
 * A registration at namespace scope registers at start-up and stays; one in a scope (a test's) unregisters as the
 * scope ends. A type registered last hides the types of its name registered before it, microview's own included
 * (registries come before them), until it goes. A registration in a library's source file the program never refers
 * to may be left out by the linker: keep it in a header the program includes, or register in code.
 */
class RELOCO_POINTER MICROVIEW_API view_type_registration {
public:
  explicit view_type_registration(const view_type &type, const view_type_registry &registry RELOCO_LIFETIMEBOUND
                                                             RELOCO_LIFETIME_CAPTURE_BY_THIS = view_types()) noexcept;
  ~view_type_registration();
  view_type_registration(const view_type_registration &) = delete;
  view_type_registration &operator=(const view_type_registration &) = delete;
  view_type_registration(view_type_registration &&) = delete;
  view_type_registration &operator=(view_type_registration &&) = delete;

  [[nodiscard]] const view_type &type() const noexcept RELOCO_LIFETIMEBOUND { return type_; }

private:
  friend class view_type_registry;
  view_type type_;
  reloco::value_ptr<const view_type> self_{&type_}; // what `find` hands out
  const view_type_registry &registry_;
  reloco::pin_list_hook hook_; // on registry_'s list, which ~view_type_registration leaves under its lock
};

/**
 * @brief Types documents can name, registered by the controls themselves (`view_type_registration`); `view_types()`
 * is the application's, which `view_set::load` looks in unless told another.
 *
 * Registering allocates nothing and cannot fail (registrations link themselves in, at start-up say, before any
 * allocator is chosen); the first lookup after registrations changed indexes them by name, with the registry's
 * allocator, and later lookups use the index. Without memory for it, lookups walk the registrations instead. A
 * registry is thread-safe: registrations and lookups take its lock (`reloco::guarded_mutex`). A type found must
 * stay registered while it is used, as it does when registered at start-up.
 */
class RELOCO_OWNER MICROVIEW_API view_type_registry {
public:
  explicit view_type_registry(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : state_(std::in_place, alloc) {}
  view_type_registry(const view_type_registry &) = delete;
  view_type_registry &operator=(const view_type_registry &) = delete;
  view_type_registry(view_type_registry &&) = delete;
  view_type_registry &operator=(view_type_registry &&) = delete;
  ~view_type_registry() = default; // registrations must not outlive it (`view_types()` outlives them all)

  /** @brief The type named @p name, the one registered last when several are; null when none is. */
  [[nodiscard]] reloco::optional<const view_type &> find(string_view name) const & noexcept RELOCO_LIFETIMEBOUND;
  reloco::optional<const view_type &> find(string_view name) const && = delete;
  /** @brief The type that makes views of the class @p type (`view_type::type`), the one registered last. */
  [[nodiscard]] reloco::optional<const view_type &> find(reloco::type_id type) const & noexcept RELOCO_LIFETIMEBOUND;
  reloco::optional<const view_type &> find(reloco::type_id type) const && = delete;

private:
  friend class view_type_registration;
  struct RELOCO_OWNER state {
    explicit state(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept : index(alloc), by_class(alloc) {}
    reloco::pin_list<view_type_registration, &view_type_registration::hook_> registrations; // newest first
    reloco::flat_hash_map<string_view, reloco::value_ptr<const view_type>> index; // of registrations, if not stale
    reloco::flat_hash_map<reloco::type_id, reloco::value_ptr<const view_type>> by_class; // by `view_type::type`
    bool stale{true};
    bool indexed{false}; // false: no memory for the index, lookups walk the list

    void changed() noexcept {
      stale = true;
      index.clear(); // its entries point at registrations, one of which may be going
      by_class.clear();
    }
    void reindex() noexcept;
  };

  // the index a lookup rebuilds changes in const lookups, under the lock (Rust's Mutex<T> through &self).
  reloco::guarded_mutex<state> state_;
};

/**
 * @brief What a document may name besides microview's own: types, commands and painters. Types are looked for in
 * `types`, then in the registry, then among microview's own.
 */
struct RELOCO_POINTER view_load_options {
  reloco::span<const view_type> types{};
  reloco::optional<const view_type_registry &> registry{}; ///< None: `view_types()`, the application's.
  reloco::span<const command_name> commands{};
  reloco::span<const painter_name> painters{};
  /// Themes a view's `theme` may name, before microview's own (`builtin_themes`: classic, dark, ...).
  reloco::span<const theme_name> themes{};
  /// What a view's `theme` object changes, unless it names a `base`; none: `default_theme`.
  reloco::optional<const theme &> base_theme{};
  std::size_t max_depth = 32; ///< How deep views, and tree nodes, nest.
};

/** @brief Where a document is wrong (a JSON Pointer such as `/children/2/command`; empty: the whole) and how. */
struct view_load_error {
  reloco::data_path where{};
  reloco::inline_string<96> message{};
};

namespace detail::view_json {
// What a set keeps for its views (validators, painters, text): each in its own allocation, of its own class.
struct holding {};
template <typename T> struct kept_as final : holding {
  template <typename... Args> explicit kept_as(Args &&...args) noexcept : value(std::forward<Args>(args)...) {}
  T value;
};
// What a set knows of a view it made, by the view's place among them.
struct view_entry {
  string_view id{};
  string_view type_name{}; // what the document named: none for views a type's make made besides its own
  string_view bind{};      // its `bind`: a JSON Pointer into the data it shows (`data_bindings`)
};
} // namespace detail::view_json

/**
 * @brief What a view type's `make` (and `adopt`) reads the document with and makes views with: it reads the
 * properties of the view's object (or of one nested in it, after `enter`), checking their kinds, and remembers which
 * it read: a property nothing read is a mistake in the document.
 */
class MICROVIEW_API view_builder {
public:
  view_builder(const view_builder &) = delete;
  view_builder &operator=(const view_builder &) = delete;
  view_builder(view_builder &&) = delete;
  view_builder &operator=(view_builder &&) = delete;
  ~view_builder() = default;

  /** @brief The view's `bounds`. */
  [[nodiscard]] rect bounds() const noexcept { return bounds_; }
  /** @brief The view's `type`. */
  [[nodiscard]] string_view type() const noexcept { return type_; }
  [[nodiscard]] const view_load_options &options() const noexcept RELOCO_LIFETIMEBOUND { return options_; }

  /** @brief Whether the object has @p key (reading nothing). */
  [[nodiscard]] bool has(string_view key) const noexcept;
  /** @brief The string @p key, as it is in the document: for names used while loading (it is not copied). */
  RELOCO_LT_RETURN(document)
  [[nodiscard]] result<string_view> name(string_view key, string_view fallback RELOCO_LIFETIMEBOUND = {}) noexcept;
  /** @brief The string @p key, copied into the set; @p fallback (not copied) when absent. */
  RELOCO_LT_RETURN(set)
  [[nodiscard]] result<string_view> text(string_view key, string_view fallback RELOCO_LIFETIMEBOUND = {}) noexcept;
  /** @brief The integer @p key in [@p least, @p most]; @p fallback when absent. */
  [[nodiscard]] result<std::int64_t> integer(string_view key, std::int64_t fallback, std::int64_t least,
                                             std::int64_t most) noexcept;
  /** @brief `integer` as an `int`, by default a screen's size: [0, 32767]. */
  [[nodiscard]] result<int> number(string_view key, int fallback, int least = 0, int most = 32767) noexcept;
  [[nodiscard]] result<bool> flag(string_view key, bool fallback) noexcept;
  /** @brief The string @p key, one of @p names, as its index there; @p fallback when absent. */
  [[nodiscard]] result<std::size_t> pick(string_view key, reloco::span<const string_view> names,
                                         std::size_t fallback) noexcept;
  /** @brief The command @p key: a number or a name (`view_load_options::commands`, or a standard one); needed. */
  [[nodiscard]] result<command_id> command(string_view key) noexcept;
  /** @brief The array of strings @p key, copied into the set; empty when absent. */
  RELOCO_LT_RETURN(set) [[nodiscard]] result<reloco::span<const string_view>> texts(string_view key) noexcept;
  /**
   * @brief The array of `out.size()` integers @p key, each in [@p least, @p most], into @p out; false (and @p out
   * as it was) when absent.
   */
  [[nodiscard]] result<bool> integers(string_view key, reloco::span<std::int64_t> out, std::int64_t least,
                                      std::int64_t most) noexcept;
  /** @brief The length of the array @p key; 0 when absent. */
  [[nodiscard]] result<std::size_t> count(string_view key) noexcept;

  /** @brief Reads the object at @p key from now on (until `leave`). */
  [[nodiscard]] result<void> enter(string_view key RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  /** @brief Reads the object at element @p index of the array @p key from now on (until `leave`). */
  [[nodiscard]] result<void> enter(string_view key RELOCO_LIFETIME_CAPTURE_BY_THIS, std::size_t index) noexcept;
  /** @brief Back to the object `enter` left; fails if the one it leaves has a property nothing read. */
  [[nodiscard]] result<void> leave() noexcept;

  /** @brief Makes a view, owned by the set: the view of the object the type is making (`make` returns it). */
  template <typename T, typename... Args> RELOCO_LT_RETURN(set) [[nodiscard]] result<T &> make(Args &&...args) noexcept;
  /** @brief Makes something the views use (a validator, a painter), owned by the set and destroyed after them. */
  template <typename T, typename... Args> RELOCO_LT_RETURN(set) [[nodiscard]] result<T &> keep(Args &&...args) noexcept;
  /** @brief @p n default values the views use, owned by the set. */
  template <typename T> RELOCO_LT_RETURN(set) [[nodiscard]] result<reloco::span<T>> keep_array(std::size_t n) noexcept;
  /** @brief @p s, copied into the set. */
  RELOCO_LT_RETURN(set) [[nodiscard]] result<string_view> copy(string_view s) noexcept;

  /**
   * @brief Joins two views by id once all are made: calls @p join(from, the view the string @p key names), which
   * must be a @p T (or derive from one: `object_cast`). Nothing when @p key is absent.
   */
  using join_fn = void (*)(const view &from, const view &to) noexcept;
  template <typename T = view> [[nodiscard]] result<void> link(const view &from, string_view key, join_fn join) noexcept {
    return link_to(from, key, reloco::type_id::of<T>(), std::is_same_v<T, view>, join);
  }

  /** @brief A mistake at @p key (empty: the object): fills the error and returns `error::invalid_argument`. */
  [[nodiscard]] reloco::unexpected<reloco::error> fail(string_view key, string_view message) noexcept;
  /** @brief A failure of @p e (out of memory, mostly) at @p key. */
  [[nodiscard]] reloco::unexpected<reloco::error> fail(string_view key, reloco::error e) noexcept;

private:
  friend class view_set;

  struct RELOCO_POINTER scope {
    reloco::optional<const reloco::json &> object{};
    string_view key{};    // the step to it from the object below
    std::size_t index{0}; // and an element of that array
    bool indexed{false};
    std::uint64_t read{0}; // the properties read, by their place in the object
  };
  struct RELOCO_POINTER link_request {
    std::size_t from{0}; // the view linking, by its place in the set
    string_view id{};
    reloco::type_id type{};
    bool any{false};
    join_fn join = nullptr;
    reloco::data_path where{};
  };

  // A builder lives inside view_set::load, which its arguments outlive. It makes views and what they use in the
  // set's arenas, which it borrows shared (what it makes borrows only them), and writes the set's entries and ids.
  view_builder(
      const reloco::typed_arena<view> &views RELOCO_LIFETIMEBOUND,
      const reloco::typed_arena<detail::view_json::holding> &kept RELOCO_LIFETIMEBOUND,
      reloco::vector<detail::view_json::view_entry> &entries RELOCO_LIFETIMEBOUND,
      reloco::flat_hash_map<string_view, std::size_t, reloco::keyed_hash<string_view>> &ids RELOCO_LIFETIMEBOUND,
      reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND, const view_load_options &options RELOCO_LIFETIMEBOUND) noexcept;

  RELOCO_LT_RETURN(document) [[nodiscard]] reloco::optional<const reloco::json &> field(string_view key) noexcept;
  [[nodiscard]] result<void> push(const reloco::json &object RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                  string_view key RELOCO_LIFETIME_CAPTURE_BY_THIS, std::size_t index,
                                  bool indexed) noexcept;
  [[nodiscard]] result<void> unread() noexcept;
  [[nodiscard]] result<void> link_to(const view &from, string_view key, reloco::type_id type RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                     bool any, join_fn join) noexcept;
  // Where @p key is in the scopes @p scopes: static, so the error's path, a field of this builder, may be written
  // while the scopes are read (Rust: disjoint fields).
  static void locate(const reloco::vector<scope> &scopes, reloco::data_path &where, string_view key) noexcept;
  static void prefix(const reloco::vector<scope> &scopes, reloco::data_path &where) noexcept;
  [[nodiscard]] reloco::unexpected<reloco::error> fail_at(string_view key, std::size_t index,
                                                          string_view message) noexcept;
  [[nodiscard]] reloco::unexpected<reloco::error> fail_with(string_view key, string_view message,
                                                            string_view detail) noexcept;
  RELOCO_LT_RETURN(set) [[nodiscard]] result<const view &> make_node(reloco::optional<const view_type &> &type) noexcept;
  [[nodiscard]] result<void> set_common(const view &v) noexcept;
  [[nodiscard]] result<void> set_theme(const view &v) noexcept;
  [[nodiscard]] result<void> merge_style(reloco::json &into, const reloco::json &style RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                         string_view key RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  // Makes the views of @p doc; the root's place in the set goes in root_. Links are left to the set (links_).
  [[nodiscard]] result<void> build(const reloco::json &doc RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  // When checking: tells the mistake made, forgets it and the scopes past @p depth, and says to go on.
  [[nodiscard]] bool recover(std::size_t depth) noexcept;

  const reloco::typed_arena<view> &views_ RELOCO_LT(set);
  const reloco::typed_arena<detail::view_json::holding> &kept_ RELOCO_LT(set);
  reloco::vector<detail::view_json::view_entry> &entries_;
  reloco::flat_hash_map<string_view, std::size_t, reloco::keyed_hash<string_view>>
      &ids_; // a view's id to its place; the ids are kept
  reloco::allocator_ref alloc_ RELOCO_LT(set);
  view_load_error error_{}; // the mistake told last; the set takes it when the builder is done
  const view_load_options &options_;
  reloco::vector<scope> scopes_ RELOCO_LT(document);
  reloco::vector<link_request> links_;
  rect bounds_{};
  string_view type_{};
  reloco::error code_{reloco::error::invalid_argument}; // the first failure's
  bool failed_{false};
  function<void(const view_load_error &)> report_{}; // checking (`view_set::check`): told every mistake
  std::size_t mistakes_{0};
  reloco::optional<std::size_t> root_{}; // the root's place in the set, once made
};

/**
 * @brief What a view type's `save` writes the view's properties with: into the view's object (or one nested in
 * it, after `enter`), as `view_builder` reads them.
 */
class MICROVIEW_API view_writer {
public:
  view_writer(const view_writer &) = delete;
  view_writer &operator=(const view_writer &) = delete;
  view_writer(view_writer &&) = delete;
  view_writer &operator=(view_writer &&) = delete;
  ~view_writer() = default;

  [[nodiscard]] const view_load_options &options() const noexcept RELOCO_LIFETIMEBOUND { return options_; }
  /** @brief The allocator of the document being written (the `view_set`'s), for JSON values a saver builds. */
  RELOCO_LT_RETURN(set) [[nodiscard]] reloco::allocator_ref allocator() const noexcept;

  [[nodiscard]] result<void> text(string_view key, string_view value) noexcept;
  [[nodiscard]] result<void> integer(string_view key, std::int64_t value) noexcept;
  [[nodiscard]] result<void> flag(string_view key, bool value) noexcept;
  /** @brief @p names[@p index] at @p key: the name of a choice (`view_builder::pick`). */
  [[nodiscard]] result<void> pick(string_view key, reloco::span<const string_view> names, std::size_t index) noexcept;
  [[nodiscard]] result<void> texts(string_view key, reloco::span<const string_view> values) noexcept;
  [[nodiscard]] result<void> integers(string_view key, reloco::span<const std::int64_t> values) noexcept;
  /** @brief The command @p id: its name when it has one (`view_load_options::commands`, or a standard one). */
  [[nodiscard]] result<void> command(string_view key, command_id id) noexcept;
  /** @brief The id of @p target, a view of the set with an id (`view_builder::link`, read back). */
  [[nodiscard]] result<void> link(string_view key, const view &target) noexcept;

  /** @brief Writes into a new object at @p key from now on (until `leave`). */
  [[nodiscard]] result<void> enter(string_view key RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  /** @brief Writes into a new object appended to the array @p key (made if it is not there) from now on. */
  [[nodiscard]] result<void> enter_item(string_view key RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  void leave() noexcept;
  /** @brief The object written now, for what the methods above do not cover; values take its allocator. */
  [[nodiscard]] reloco::json &object() & noexcept RELOCO_LIFETIMEBOUND {
    RELOCO_UNSAFE("the scopes nest: only the innermost object is written, and an outer one changes only once the "
                  "scopes inside it are left, so the innermost object is live and nothing else refers to it") {
      return *scopes_.back().object;
    }
  }
  reloco::json &object() && = delete;

  /** @brief What cannot be saved, at @p key: fills the error and returns `error::invalid_argument`. */
  [[nodiscard]] reloco::unexpected<reloco::error> fail(string_view key, string_view message) noexcept;
  [[nodiscard]] reloco::unexpected<reloco::error> fail(string_view key, reloco::error e) noexcept;

private:
  friend class view_set;

  struct RELOCO_POINTER scope {
    reloco::value_ptr<reloco::json> object{};
    string_view key{};
    std::size_t index{0};
    bool indexed{false};
  };

  // a writer lives inside view_set::save, which its arguments outlive.
  view_writer(const view_set &set RELOCO_LIFETIMEBOUND, view_load_error &error RELOCO_LIFETIMEBOUND,
              const view_load_options &options RELOCO_LIFETIMEBOUND) noexcept;

  [[nodiscard]] result<void> put(string_view key, reloco::json value) noexcept;
  // Enters @p object, an object or array inside the innermost one, held by address (Rust's `&raw mut`): its scope
  // ends before the one around it changes again.
  [[nodiscard]] result<void> push(reloco::value_ptr<reloco::json> object RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                  string_view key RELOCO_LIFETIME_CAPTURE_BY_THIS,
                                  std::size_t index, bool indexed) noexcept;
  RELOCO_LT_RETURN(options) [[nodiscard]] result<const view_type &> save_node(const view &v) noexcept;
  [[nodiscard]] result<void> save_common(const view &v) noexcept;
  [[nodiscard]] result<void> save_theme(const view &v) noexcept;
  [[nodiscard]] result<void> run(const view &root, reloco::json &doc RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;
  RELOCO_LT_RETURN(set) [[nodiscard]] string_view id_of(const view &v) const noexcept;

  const view_set &set_ RELOCO_LT(set);
  view_load_error &error_;
  const view_load_options &options_ RELOCO_LT(options);
  reloco::vector<scope> scopes_;
  reloco::error code_{reloco::error::invalid_argument};
  bool failed_{false};
};

/**
 * @brief Views made from JSON documents (`load`), and what they use: it owns them, destroying the views in the
 * order opposite to the one made in (children first), then the rest. A view of the set may be inserted anywhere, a
 * desktop say; destroying it takes it out.
 */
class MICROVIEW_API view_set {
public:
  explicit view_set(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  ~view_set();
  view_set(const view_set &) = delete;
  view_set &operator=(const view_set &) = delete;
  view_set(view_set &&) = delete;
  view_set &operator=(view_set &&) = delete;

  /** @brief Makes the views @p doc describes, adding them to the set; their root, or nothing made and @p error. */
  [[nodiscard]] result<const view &> load(const reloco::json &doc, view_load_error &error,
                                          const view_load_options &options = {}) noexcept RELOCO_LIFETIMEBOUND;
  /**
   * @brief Tells @p each mistake in @p doc, not only the first: the number of them (0: it loads). Views are made as
   * `load` makes them, in this set, and go again before it returns, so the set is left as it was. After a mistake in
   * a view's object the view is left out and checking goes on with the next; its container's own checks (a
   * splitter's two panes) are left out too, as the view missing would fail them. Links to ids are all checked. A
   * mistake in the root's own object ends the check, there being nothing to go on with. Fails only when memory runs
   * out, or when a type's `make` fails without telling a mistake.
   */
  [[nodiscard]] result<std::size_t> check(const reloco::json &doc, function<void(const view_load_error &)> each,
                                          const view_load_options &options = {}) noexcept;
  /** @brief `check` of the JSON text @p text; text that is not JSON is one mistake. */
  [[nodiscard]] result<std::size_t> check(string_view text, function<void(const view_load_error &)> each,
                                          const view_load_options &options = {}) noexcept;
  /** @brief `load` of the JSON text @p text, parsed with the set's allocator. */
  [[nodiscard]] result<const view &> load(string_view text, view_load_error &error,
                                          const view_load_options &options = {}) noexcept RELOCO_LIFETIMEBOUND;

  /**
   * @brief The document of @p root and the views in it, as they are now (their text, values and positions), with
   * the set's allocator; or @p error. Every view in it must be one the set made: the set knows their types (views
   * code put in are not in documents), and a type of the caller's saves what is its own through its `save`.
   */
  RELOCO_LT_RETURN(alloc)
  [[nodiscard]] result<reloco::json> save(const view &root, view_load_error &error,
                                          const view_load_options &options = {}) const noexcept;

  /** @brief The view named @p id; null when none is, or when it is not a @p T (`object_cast`: a dialog is a window). */
  template <typename T>
  [[nodiscard]] reloco::optional<const T &> find(string_view id) const noexcept RELOCO_LIFETIMEBOUND;
  /** @brief The root of the last `load` that worked; none before one, or once its views are gone (`clear`). */
  [[nodiscard]] reloco::optional<const view &> root() const & noexcept RELOCO_LIFETIMEBOUND;
  reloco::optional<const view &> root() const && = delete;
  /** @brief How many views the set owns. */
  [[nodiscard]] std::size_t size() const noexcept { return views_.size(); }
  /** @brief Destroys every view, then the rest. */
  void clear() noexcept;
  /** @brief The id @p v was given in its document; empty when it has none or the set did not make it. */
  [[nodiscard]] string_view id_of(const view &v) const noexcept RELOCO_LIFETIMEBOUND;
  /** @brief The `bind` @p v was given in its document (a JSON Pointer); empty when none. */
  [[nodiscard]] string_view binding_of(const view &v) const noexcept RELOCO_LIFETIMEBOUND;
  /** @brief Calls `f(const view &v, string_view pointer)` for each view its document bound (`data_bindings::bind_all`).
   */
  template <typename F> void for_each_binding(F &&f) const noexcept {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
      if (!entries_[i].bind.empty()) {
        f(views_.at(i), entries_[i].bind);
      }
    }
  }
  [[nodiscard]] reloco::allocator_ref get_allocator() const noexcept { return alloc_; }

private:
  friend class view_builder;
  friend class view_writer;

  using entry = detail::view_json::view_entry;
  using link_request = view_builder::link_request;

  // Makes the views of @p doc, then joins their links; the root's place, or the failure (mistakes counted).
  [[nodiscard]] result<std::size_t> run(const reloco::json &doc, view_load_error &error,
                                        const view_load_options &options,
                                        function<void(const view_load_error &)> &report, std::size_t &mistakes,
                                        reloco::error &code) noexcept;
  // Checks that each link names a view of the kind wanted: tells each that does not, as the builder tells mistakes.
  [[nodiscard]] result<void> check_links(reloco::span<const link_request> links, view_load_error &error,
                                         function<void(const view_load_error &)> &report,
                                         std::size_t &mistakes) const noexcept;
  // The place of the view named @p id; none when none is, or when it is not a @p type (unless @p any).
  [[nodiscard]] reloco::optional<std::size_t> named(string_view id, reloco::type_id type, bool any) const noexcept;
  void truncate(std::size_t views, std::size_t kept) noexcept;

  reloco::allocator_ref alloc_ RELOCO_LT(alloc);
  reloco::typed_arena<detail::view_json::holding> kept_; // before views_: destroyed after them
  reloco::typed_arena<view> views_;
  reloco::vector<entry> entries_;                       // one per view, by its place
  reloco::flat_hash_map<string_view, std::size_t, reloco::keyed_hash<string_view>>
      ids_;                                             // a view's id to its place; the ids are in kept_
  reloco::optional<std::size_t> root_{};                // the last load's root, by its place
};

template <typename T> reloco::optional<const T &> view_set::find(string_view id) const noexcept {
  static_assert(std::is_base_of_v<view, T>, "view_set::find: T must be a view");
  const result<const std::size_t &> at = ids_.try_at(id);
  if (!at) {
    return reloco::nullopt;
  }
  const view &v = views_.at(*at);
  if constexpr (std::is_same_v<T, view>) {
    return v;
  } else {
    return object_cast<T>(v);
  }
}

template <typename T, typename... Args> result<T &> view_builder::make(Args &&...args) noexcept {
  static_assert(std::is_base_of_v<view, T>, "view_builder::make: T must be a view");
  // The entry first: a view is never in the set without one.
  if (!entries_.try_push_back(detail::view_json::view_entry{})) {
    return fail({}, reloco::error::allocation_failed);
  }
  result<T &> made = views_.template try_alloc<T>(std::forward<Args>(args)...);
  if (!made) {
    (void)entries_.try_pop_back();
    return fail({}, made.error());
  }
  if (made->type() != reloco::type_id::of<T>()) {
    return fail({}, "its class declares no type of its own (MICROVIEW_OBJECT)");
  }
  return made;
}

template <typename T, typename... Args> result<T &> view_builder::keep(Args &&...args) noexcept {
  result<detail::view_json::kept_as<T> &> kept =
      kept_.template try_alloc<detail::view_json::kept_as<T>>(std::forward<Args>(args)...);
  if (!kept) {
    return fail({}, kept.error());
  }
  return kept->value;
}

template <typename T> result<reloco::span<T>> view_builder::keep_array(std::size_t n) noexcept {
  if (n == 0) {
    return reloco::span<T>{};
  }
  result<reloco::boxed_slice<T>> slice = reloco::boxed_slice<T>::try_allocate(alloc_, n);
  if (!slice) {
    return fail({}, slice.error());
  }
  const result<reloco::boxed_slice<T> &> kept = keep<reloco::boxed_slice<T>>(std::move(*slice));
  if (!kept) {
    return reloco::unexpected(kept.error());
  }
  return reloco::span<T>(kept->data(), kept->size());
}

} // namespace microview

// The registry is shared between threads (Sync through its lock), so its list's nodes must be Send.
template <>
struct RELOCO_UNSAFE("its hook changes only under the registry's lock: registering, lookups and its destructor take it")
    reloco::is_send<microview::view_type_registration> : std::true_type {};

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "view_json.ipp"
#endif
