// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "layout.hpp"
#include "view_json.hpp"
#include "views/controls.hpp"
#include "views/dialog.hpp"
#include "views/list.hpp"
#include "views/markdown.hpp"
#include "views/table.hpp"
#include "views/tree.hpp"
#include "views/tree_table.hpp"
#include "views/validator.hpp"
#include "views/widgets.hpp"
#include "views/window.hpp"

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>

#include <cstdint>
#include <limits>

namespace microview {

namespace detail::view_json {

using made = result<const view &>;
using children = reloco::span<const reloco::optional<const view &>>;

inline constexpr reloco::array<command_name, 15> standard_commands{{{"ok", commands::ok},
                                                                    {"cancel", commands::cancel},
                                                                    {"yes", commands::yes},
                                                                    {"no", commands::no},
                                                                    {"close", commands::close},
                                                                    {"quit", commands::quit},
                                                                    {"help", commands::help},
                                                                    {"cut", commands::cut},
                                                                    {"copy", commands::copy},
                                                                    {"paste", commands::paste},
                                                                    {"undo", commands::undo},
                                                                    {"redo", commands::redo},
                                                                    {"find", commands::find},
                                                                    {"select_all", commands::select_all},
                                                                    {"zoom", commands::zoom}}};

inline constexpr reloco::array<string_view, 2> directions{{"row", "column"}};
inline constexpr reloco::array<string_view, 3> alignments{{"left", "right", "center"}};
inline constexpr reloco::array<string_view, 4> anchor_names{{"left", "top", "right", "bottom"}};
inline constexpr reloco::array<anchor, 4> anchor_bits{{anchor::left, anchor::top, anchor::right, anchor::bottom}};

template <typename T> [[nodiscard]] made as_view(result<T &> r) noexcept {
  if (!r) {
    return reloco::unexpected(r.error());
  }
  return static_cast<const view &>(*r);
}

[[nodiscard]] inline result<box_direction> direction(view_builder &b, std::size_t fallback) noexcept {
  const result<std::size_t> d = b.pick("direction", directions, fallback);
  if (!d) {
    return reloco::unexpected(d.error());
  }
  return *d == 0 ? box_direction::row : box_direction::column;
}

// The columns of a table: `columns`, an array of objects.
[[nodiscard]] inline result<reloco::span<table_column>> columns(view_builder &b) noexcept {
  const result<std::size_t> n = b.count("columns");
  if (!n) {
    return reloco::unexpected(n.error());
  }
  const result<reloco::span<table_column>> cols = b.keep_array<table_column>(*n);
  if (!cols) {
    return cols;
  }
  for (std::size_t i = 0; i < *n; ++i) {
    if (const result<void> in = b.enter("columns", i); !in) {
      return reloco::unexpected(in.error());
    }
    table_column &c = (*cols)[i];
    const result<string_view> title = b.text("title");
    const result<int> width = b.number("width", 8, 1);
    const result<int> least = b.number("min_width", 3, 1);
    const result<std::size_t> align = b.pick("align", alignments, 0);
    const result<bool> sortable = b.flag("sortable", true);
    const result<string_view> painter = b.name("painter");
    if (!title || !width || !least || !align || !sortable || !painter) {
      return reloco::unexpected(error::invalid_argument);
    }
    c.title = *title;
    c.width = *width;
    c.min_width = *least;
    c.align = *align == 0 ? text_align::left : (*align == 1 ? text_align::right : text_align::center);
    c.sortable = *sortable;
    for (const painter_name &p : b.options().painters) {
      if (!c.painter && p.name == *painter) {
        c.painter = p.painter;
      }
    }
    if (!c.painter && *painter == "check") {
      const result<const check_painter &> made_painter = b.keep<check_painter>();
      if (!made_painter) {
        return reloco::unexpected(made_painter.error());
      }
      c.painter = made_painter.value();
    } else if (!c.painter && *painter == "progress") {
      const result<std::int64_t> most = b.integer("maximum", 100, 1, std::numeric_limits<std::int64_t>::max());
      if (!most) {
        return reloco::unexpected(most.error());
      }
      const result<const progress_painter &> made_painter = b.keep<progress_painter>(*most);
      if (!made_painter) {
        return reloco::unexpected(made_painter.error());
      }
      c.painter = made_painter.value();
    } else if (!c.painter && !painter->empty()) {
      return b.fail("painter", "unknown painter");
    }
    if (const result<void> out = b.leave(); !out) {
      return reloco::unexpected(out.error());
    }
  }
  return cols;
}

// The nodes of a tree: `nodes`, each with `nodes` of its own, flattened in order, depth first, without recursion.
[[nodiscard]] inline result<reloco::span<tree_node>> nodes(view_builder &b) noexcept {
  struct level {
    std::size_t next{0};
    std::size_t count{0};
  };
  reloco::vector<tree_node> flat;
  reloco::vector<level> levels;
  const result<std::size_t> top = b.count("nodes");
  if (!top) {
    return reloco::unexpected(top.error());
  }
  if (*top > 0 && !levels.try_push_back(level{0, *top})) {
    return b.fail("nodes", error::allocation_failed);
  }
  while (!levels.empty()) {
    level &l = levels.back();
    if (l.next == l.count) {
      (void)levels.try_pop_back();
      if (!levels.empty()) {
        if (const result<void> out = b.leave(); !out) { // the node whose nodes these were
          return reloco::unexpected(out.error());
        }
      }
      continue;
    }
    const std::size_t i = l.next++;
    const std::size_t depth = levels.size() - 1;
    if (const result<void> in = b.enter("nodes", i); !in) {
      return reloco::unexpected(in.error());
    }
    if (depth > std::numeric_limits<std::uint8_t>::max()) {
      return b.fail({}, "nested too deep");
    }
    const result<string_view> text = b.text("text");
    const result<bool> open = b.flag("open", false);
    const result<std::size_t> below = b.count("nodes");
    if (!text || !open || !below) {
      return reloco::unexpected(error::invalid_argument);
    }
    if (!flat.try_push_back(tree_node{*text, reloco::checked_cast<std::uint8_t>(depth).unwrap_or(0), *open})) {
      return b.fail({}, error::allocation_failed);
    }
    if (*below > 0) {
      if (!levels.try_push_back(level{0, *below})) { // stays in the node until its nodes are read
        return b.fail("nodes", error::allocation_failed);
      }
    } else if (const result<void> out = b.leave(); !out) {
      return reloco::unexpected(out.error());
    }
  }
  const result<reloco::span<tree_node>> kept = b.keep_array<tree_node>(flat.size());
  if (!kept) {
    return kept;
  }
  kept->copy_from(reloco::span<const tree_node>(flat));
  return kept;
}

[[nodiscard]] inline result<void> insert_all(view_builder & /*b*/, const view &parent, children kids) noexcept {
  for (const reloco::optional<const view &> &k : kids) {
    object_cast<group>(parent).value().insert(*k);
  }
  return {};
}

[[nodiscard]] inline result<void> add_all(view_builder & /*b*/, const view &parent, children kids) noexcept {
  for (const reloco::optional<const view &> &k : kids) {
    object_cast<box>(parent).value().add(*k);
  }
  return {};
}

[[nodiscard]] inline result<void> set_panes(view_builder &b, const view &parent, children kids) noexcept {
  if (kids.size() != 2) {
    return b.fail("children", "a splitter takes two views");
  }
  auto &split = object_cast<splitter>(parent).value();
  // two views, each made once: the set's entries never repeat.
  split.set_panes(*kids.front(), *kids.back());
  reloco::array<std::int64_t, 2> least{{1, 1}};
  const result<bool> has_least = b.integers("minimums", least, 0, 32767);
  const result<int> position = b.number("position", split.position());
  if (!has_least || !position) {
    return reloco::unexpected(error::invalid_argument);
  }
  split.set_minimums(reloco::checked_cast<int>(least[0]).unwrap_or(1),
                     reloco::checked_cast<int>(least[1]).unwrap_or(1));
  split.set_position(*position);
  return {};
}

[[nodiscard]] inline made make_group(view_builder &b) noexcept { return as_view(b.make<group>(b.bounds())); }

[[nodiscard]] inline made make_window(view_builder &b) noexcept {
  const result<string_view> title = b.text("title");
  if (!title) {
    return reloco::unexpected(title.error());
  }
  return as_view(b.make<window>(b.bounds(), *title));
}

[[nodiscard]] inline made make_dialog(view_builder &b) noexcept {
  const result<string_view> title = b.text("title");
  if (!title) {
    return reloco::unexpected(title.error());
  }
  return as_view(b.make<dialog>(b.bounds(), *title));
}

[[nodiscard]] inline made make_box(view_builder &b) noexcept {
  const result<box_direction> d = direction(b, 1);
  const result<int> gap = b.number("gap", 0);
  if (!d || !gap) {
    return reloco::unexpected(error::invalid_argument);
  }
  return as_view(b.make<box>(b.bounds(), *d, *gap));
}

// The tracks @p key of a grid, `{"size": n, "weight": n}` each, kept in the set.
[[nodiscard]] inline result<reloco::span<const grid_track>>
grid_tracks(view_builder &b, string_view key RELOCO_LIFETIME_CAPTURE_BY(b)) noexcept {
  const result<std::size_t> n = b.count(key);
  if (!n) {
    return reloco::unexpected(n.error());
  }
  const result<reloco::span<grid_track>> kept = b.keep_array<grid_track>(*n);
  if (!kept) {
    return reloco::unexpected(kept.error());
  }
  for (std::size_t i = 0; i < *n; ++i) {
    if (const result<void> in = b.enter(key, i); !in) {
      return reloco::unexpected(in.error());
    }
    const result<int> size = b.number("size", 0);
    const result<int> weight = b.number("weight", 0);
    if (!size || !weight) {
      return reloco::unexpected(error::invalid_argument);
    }
    (*kept)[i] = grid_track{*size, *weight};
    if (const result<void> out = b.leave(); !out) {
      return reloco::unexpected(out.error());
    }
  }
  return reloco::span<const grid_track>(*kept);
}

[[nodiscard]] inline result<reloco::span<const grid_cell>> grid_cells(view_builder &b) noexcept {
  const result<std::size_t> n = b.count("cells");
  if (!n) {
    return reloco::unexpected(n.error());
  }
  const result<reloco::span<grid_cell>> kept = b.keep_array<grid_cell>(*n);
  if (!kept) {
    return reloco::unexpected(kept.error());
  }
  for (std::size_t i = 0; i < *n; ++i) {
    if (const result<void> in = b.enter("cells", i); !in) {
      return reloco::unexpected(in.error());
    }
    const result<int> column = b.number("column", 0);
    const result<int> row = b.number("row", 0);
    const result<int> columns = b.number("columns", 1, 1);
    const result<int> rows = b.number("rows", 1, 1);
    if (!column || !row || !columns || !rows) {
      return reloco::unexpected(error::invalid_argument);
    }
    (*kept)[i] = grid_cell{*column, *row, *columns, *rows};
    if (const result<void> out = b.leave(); !out) {
      return reloco::unexpected(out.error());
    }
  }
  return reloco::span<const grid_cell>(*kept);
}

[[nodiscard]] inline made make_grid(view_builder &b) noexcept {
  const result<reloco::span<const grid_track>> columns = grid_tracks(b, "columns");
  const result<reloco::span<const grid_track>> rows = grid_tracks(b, "rows");
  const result<reloco::span<const grid_cell>> cells = grid_cells(b);
  const result<int> gap = b.number("gap", 0);
  const result<int> row_gap = b.number("row_gap", 0);
  if (!columns || !rows || !cells || !gap || !row_gap) {
    return reloco::unexpected(error::invalid_argument);
  }
  const result<const grid &> g = b.make<grid>(b.bounds(), *columns, *rows, *gap);
  if (!g) {
    return reloco::unexpected(g.error());
  }
  g->set_gap(*gap, *row_gap);
  g->set_cells(*cells);
  return as_view(g);
}

[[nodiscard]] inline result<void> add_to_grid(view_builder & /*b*/, const view &parent, children kids) noexcept {
  for (const reloco::optional<const view &> &k : kids) {
    object_cast<grid>(parent).value().add(*k);
  }
  return {};
}

[[nodiscard]] inline made make_splitter(view_builder &b) noexcept {
  const result<box_direction> d = direction(b, 0);
  if (!d) {
    return reloco::unexpected(d.error());
  }
  return as_view(b.make<splitter>(b.bounds(), *d));
}

[[nodiscard]] inline made make_label(view_builder &b) noexcept {
  const result<string_view> text = b.text("text");
  if (!text) {
    return reloco::unexpected(text.error());
  }
  const result<const label &> l = b.make<label>(b.bounds(), *text);
  if (!l) {
    return reloco::unexpected(l.error());
  }
  if (const result<void> r =
          b.link(*l, "link", [](const view &from, const view &to) noexcept { object_cast<label>(from).value().set_link(to); });
      !r) {
    return reloco::unexpected(r.error());
  }
  return as_view(l);
}

[[nodiscard]] inline made make_static_text(view_builder &b) noexcept {
  const result<string_view> text = b.text("text");
  if (!text) {
    return reloco::unexpected(text.error());
  }
  return as_view(b.make<static_text>(b.bounds(), *text));
}

[[nodiscard]] inline made make_markdown(view_builder &b) noexcept {
  const result<string_view> text = b.text("text");
  if (!text) {
    return reloco::unexpected(text.error());
  }
  const result<const markdown_view &> md = b.make<markdown_view>(b.bounds(), *text);
  if (!md) {
    return reloco::unexpected(md.error());
  }
  if (const result<void> r = b.link<scroll_bar>(*md, "scroll_bar",
                                                [](const view &from, const view &to) noexcept {
                                                  object_cast<markdown_view>(from).value().set_scroll_bar(
                                                      object_cast<scroll_bar>(to).value());
                                                });
      !r) {
    return reloco::unexpected(r.error());
  }
  return as_view(md);
}

[[nodiscard]] inline made make_status(view_builder &b) noexcept {
  const result<string_view> text = b.text("text");
  if (!text) {
    return reloco::unexpected(text.error());
  }
  return as_view(b.make<status_line>(b.bounds(), *text));
}

[[nodiscard]] inline made make_button(view_builder &b) noexcept {
  const result<string_view> text = b.text("text");
  const result<command_id> command = b.command("command");
  if (!text || !command) {
    return reloco::unexpected(error::invalid_argument);
  }
  return as_view(b.make<button>(b.bounds(), *text, *command));
}

[[nodiscard]] inline made make_check(view_builder &b) noexcept {
  const result<string_view> text = b.text("text");
  const result<bool> checked = b.flag("checked", false);
  if (!text || !checked) {
    return reloco::unexpected(error::invalid_argument);
  }
  return as_view(b.make<check_box>(b.bounds(), *text, *checked));
}

[[nodiscard]] inline made make_radio(view_builder &b) noexcept {
  const result<reloco::span<const string_view>> items = b.texts("items");
  if (!items) {
    return reloco::unexpected(items.error());
  }
  const std::int64_t last = items->empty() ? 0 : reloco::checked_cast<std::int64_t>(items->size() - 1).unwrap_or(0);
  const result<std::int64_t> value = b.integer("value", 0, 0, last);
  if (!value) {
    return reloco::unexpected(value.error());
  }
  return as_view(b.make<radio_buttons>(b.bounds(), *items, reloco::checked_cast<std::size_t>(*value).unwrap_or(0)));
}

[[nodiscard]] inline result<reloco::optional<const validator &>> make_validator(view_builder &b) noexcept {
  if (!b.has("validator")) {
    return reloco::optional<const validator &>{};
  }
  if (const result<void> in = b.enter("validator"); !in) {
    return reloco::unexpected(in.error());
  }
  reloco::optional<const validator &> v{};
  if (b.has("range")) {
    reloco::array<std::int64_t, 2> range{};
    const result<bool> read =
        b.integers("range", range, std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max());
    if (!read) {
      return reloco::unexpected(read.error());
    }
    if (range[0] > range[1]) {
      return b.fail("range", "the least is more than the most");
    }
    const std::int64_t least = range[0];
    const std::int64_t most = range[1];
    const result<range_validator &> r = b.keep<range_validator>(least, most);
    if (!r) {
      return reloco::unexpected(r.error());
    }
    v = r.value();
  } else if (b.has("filter")) {
    const result<string_view> allowed = b.text("filter");
    if (!allowed) {
      return reloco::unexpected(allowed.error());
    }
    const result<filter_validator &> r = b.keep<filter_validator>(*allowed);
    if (!r) {
      return reloco::unexpected(r.error());
    }
    v = r.value();
  } else if (b.has("picture")) {
    const result<string_view> picture = b.text("picture");
    if (!picture) {
      return reloco::unexpected(picture.error());
    }
    const result<picture_validator &> r = b.keep<picture_validator>(*picture);
    if (!r) {
      return reloco::unexpected(r.error());
    }
    v = r.value();
  } else {
    return b.fail({}, "expected range, filter or picture");
  }
  if (const result<void> out = b.leave(); !out) {
    return reloco::unexpected(out.error());
  }
  return v;
}

[[nodiscard]] inline made make_input(view_builder &b) noexcept {
  const result<std::int64_t> capacity = b.integer("capacity", 256, 1, std::int64_t{1} << 24);
  const result<string_view> text = b.name("text");
  if (!capacity || !text) {
    return reloco::unexpected(error::invalid_argument);
  }
  const result<reloco::span<char>> storage =
      b.keep_array<char>(reloco::checked_cast<std::size_t>(*capacity).unwrap_or(1));
  if (!storage) {
    return reloco::unexpected(storage.error());
  }
  const result<const input_line &> in = b.make<input_line>(b.bounds(), *storage);
  if (!in) {
    return reloco::unexpected(in.error());
  }
  if (!in->set_text(*text)) {
    return b.fail("text", "longer than the capacity");
  }
  const result<reloco::optional<const validator &>> v = make_validator(b);
  if (!v) {
    return reloco::unexpected(v.error());
  }
  if (*v) {
    in->set_validator(**v);
  }
  return as_view(in);
}

template <typename T> [[nodiscard]] result<void> link_bar(view_builder &b, T &v) noexcept {
  return b.link<scroll_bar>(v, "scroll_bar", [](const view &from, const view &to) noexcept {
    object_cast<T>(from).value().set_scroll_bar(object_cast<scroll_bar>(to).value());
  });
}

[[nodiscard]] inline made make_list(view_builder &b) noexcept {
  const result<reloco::span<const string_view>> items = b.texts("items");
  if (!items) {
    return reloco::unexpected(items.error());
  }
  const result<const list_box &> l = b.make<list_box>(b.bounds(), *items);
  if (!l) {
    return reloco::unexpected(l.error());
  }
  if (const result<void> r = link_bar(b, *l); !r) {
    return reloco::unexpected(r.error());
  }
  return as_view(l);
}

[[nodiscard]] inline made make_scroll_bar(view_builder &b) noexcept { return as_view(b.make<scroll_bar>(b.bounds())); }

[[nodiscard]] inline made make_table(view_builder &b) noexcept {
  const result<reloco::span<table_column>> cols = columns(b);
  if (!cols) {
    return reloco::unexpected(cols.error());
  }
  const result<const table_view &> t = b.make<table_view>(b.bounds(), *cols);
  if (!t) {
    return reloco::unexpected(t.error());
  }
  if (const result<void> r = link_bar(b, *t); !r) {
    return reloco::unexpected(r.error());
  }
  return as_view(t);
}

[[nodiscard]] inline made make_tree(view_builder &b) noexcept {
  const result<reloco::span<tree_node>> n = nodes(b);
  if (!n) {
    return reloco::unexpected(n.error());
  }
  return as_view(b.make<tree_view>(b.bounds(), *n));
}

[[nodiscard]] inline made make_tree_table(view_builder &b) noexcept {
  const result<reloco::span<table_column>> cols = columns(b);
  if (!cols) {
    return reloco::unexpected(cols.error());
  }
  const result<reloco::span<tree_node>> n = nodes(b);
  if (!n) {
    return reloco::unexpected(n.error());
  }
  return as_view(b.make<tree_table>(b.bounds(), *cols, *n));
}

// ---- saving: each type writes back what its make reads ----

[[nodiscard]] inline result<void> done(bool ok) noexcept {
  if (!ok) {
    return reloco::unexpected(error::invalid_argument); // the writer has the failure
  }
  return {};
}

[[nodiscard]] inline result<void> save_window(view_writer &w, const view &v) noexcept {
  return w.text("title", object_cast<window>(v).value().title());
}

[[nodiscard]] inline result<void> save_box(view_writer &w, const view &v) noexcept {
  const auto &b = object_cast<box>(v).value();
  return done(w.pick("direction", directions, b.direction() == box_direction::row ? std::size_t{0} : std::size_t{1}) &&
              (b.gap() == 0 || w.integer("gap", b.gap())));
}

[[nodiscard]] inline result<void> save_tracks(view_writer &w, string_view key RELOCO_LIFETIME_CAPTURE_BY(w),
                                              reloco::span<const grid_track> tracks) noexcept {
  for (const grid_track &t : tracks) {
    if (const result<void> in = w.enter_item(key); !in) {
      return in;
    }
    const bool ok = (t.size == 0 || w.integer("size", t.size)) && (t.weight == 0 || w.integer("weight", t.weight));
    w.leave();
    if (!ok) {
      return reloco::unexpected(error::invalid_argument);
    }
  }
  return {};
}

[[nodiscard]] inline result<void> save_grid(view_writer &w, const view &v) noexcept {
  const auto &g = object_cast<grid>(v).value();
  if (!save_tracks(w, "columns", g.columns()) || !save_tracks(w, "rows", g.rows())) {
    return reloco::unexpected(error::invalid_argument);
  }
  for (const grid_cell &c : g.cells()) {
    if (const result<void> in = w.enter_item("cells"); !in) {
      return in;
    }
    const bool ok = (c.column == 0 || w.integer("column", c.column)) && (c.row == 0 || w.integer("row", c.row)) &&
                    (c.columns == 1 || w.integer("columns", c.columns)) && (c.rows == 1 || w.integer("rows", c.rows));
    w.leave();
    if (!ok) {
      return reloco::unexpected(error::invalid_argument);
    }
  }
  return done((g.column_gap() == 0 || w.integer("gap", g.column_gap())) &&
              (g.row_gap() == 0 || w.integer("row_gap", g.row_gap())));
}

[[nodiscard]] inline result<void> save_splitter(view_writer &w, const view &v) noexcept {
  const auto &split = object_cast<splitter>(v).value();
  const reloco::array<std::int64_t, 2> least{{split.first_minimum(), split.second_minimum()}};
  return done(
      w.pick("direction", directions, split.direction() == box_direction::row ? std::size_t{0} : std::size_t{1}) &&
      w.integer("position", split.position()) && ((least[0] == 1 && least[1] == 1) || w.integers("minimums", least)));
}

[[nodiscard]] inline result<void> save_label(view_writer &w, const view &v) noexcept {
  const auto &l = object_cast<label>(v).value();
  const reloco::optional<const view &> to = l.names();
  return done(w.text("text", l.text()) && (!to || w.link("link", *to)));
}

[[nodiscard]] inline result<void> save_static_text(view_writer &w, const view &v) noexcept {
  return w.text("text", object_cast<static_text>(v).value().text());
}

[[nodiscard]] inline result<void> save_status(view_writer &w, const view &v) noexcept {
  return w.text("text", object_cast<status_line>(v).value().text());
}

[[nodiscard]] inline result<void> save_button(view_writer &w, const view &v) noexcept {
  const auto &b = object_cast<button>(v).value();
  return done(w.text("text", b.title()) && w.command("command", b.command()));
}

[[nodiscard]] inline result<void> save_check(view_writer &w, const view &v) noexcept {
  const auto &c = object_cast<check_box>(v).value();
  return done(w.text("text", c.text()) && (!c.checked() || w.flag("checked", true)));
}

[[nodiscard]] inline result<void> save_radio(view_writer &w, const view &v) noexcept {
  const auto &r = object_cast<radio_buttons>(v).value();
  return done(w.texts("items", r.items()) &&
              (r.value() == 0 || w.integer("value", reloco::checked_cast<std::int64_t>(r.value()).unwrap_or(0))));
}

[[nodiscard]] inline result<void> save_validator(view_writer &w, const validator &v) noexcept {
  if (!w.enter("validator")) {
    return reloco::unexpected(error::invalid_argument);
  }
  bool ok = false;
  if (const reloco::optional<const range_validator &> r = object_cast<range_validator>(v)) {
    const reloco::array<std::int64_t, 2> range{{r->minimum(), r->maximum()}};
    ok = static_cast<bool>(w.integers("range", range));
  } else if (const reloco::optional<const filter_validator &> f = object_cast<filter_validator>(v)) {
    ok = static_cast<bool>(w.text("filter", f->allowed()));
  } else if (const reloco::optional<const picture_validator &> p = object_cast<picture_validator>(v)) {
    ok = static_cast<bool>(w.text("picture", p->picture()));
  } else {
    return w.fail({}, "a validator of the caller's: documents describe microview's only");
  }
  w.leave();
  return done(ok);
}

[[nodiscard]] inline result<void> save_input(view_writer &w, const view &v) noexcept {
  const auto &in = object_cast<input_line>(v).value();
  const reloco::optional<const validator &> check = in.current_validator();
  return done(w.integer("capacity", reloco::checked_cast<std::int64_t>(in.capacity()).unwrap_or(0)) &&
              (in.text()->empty() || w.text("text", *in.text())) && (!check || save_validator(w, *check)));
}

template <typename T> [[nodiscard]] result<void> save_bar(view_writer &w, const T &v) noexcept {
  const reloco::optional<const scroll_bar &> bar = v.attached_scroll_bar();
  if (!bar) {
    return {};
  }
  return w.link("scroll_bar", *bar);
}

[[nodiscard]] inline result<void> save_markdown(view_writer &w, const view &v) noexcept {
  const auto &md = object_cast<markdown_view>(v).value();
  if (const result<void> r = w.text("text", md.text()); !r) {
    return r;
  }
  return save_bar(w, md);
}

[[nodiscard]] inline result<void> save_list(view_writer &w, const view &v) noexcept {
  const auto &l = object_cast<list_box>(v).value();
  return done((l.items().empty() || w.texts("items", l.items())) && save_bar(w, l));
}

[[nodiscard]] inline result<void> save_painter(view_writer &w, const cell_painter &p) noexcept {
  for (const painter_name &named : w.options().painters) {
    if (named.painter.as_ptr() == &p) {
      return w.text("painter", named.name);
    }
  }
  if (object_cast<check_painter>(p)) {
    return w.text("painter", "check");
  }
  if (const reloco::optional<const progress_painter &> progress = object_cast<progress_painter>(p)) {
    const std::int64_t most = progress->maximum();
    return done(w.text("painter", "progress") && (most == 100 || w.integer("maximum", most)));
  }
  return w.fail("painter", "a painter with no name: name it in view_load_options::painters");
}

[[nodiscard]] inline result<void> save_columns(view_writer &w, reloco::span<const table_column> columns) noexcept {
  for (const table_column &c : columns) {
    if (!w.enter_item("columns")) {
      return reloco::unexpected(error::invalid_argument);
    }
    const std::size_t align =
        c.align == text_align::left ? std::size_t{0} : (c.align == text_align::right ? std::size_t{1} : std::size_t{2});
    const bool ok = w.text("title", c.title) && w.integer("width", c.width) &&
                    (c.min_width == 3 || w.integer("min_width", c.min_width)) &&
                    (align == 0 || w.pick("align", alignments, align)) && (c.sortable || w.flag("sortable", false)) &&
                    (!c.painter || save_painter(w, *c.painter));
    if (!ok) {
      return reloco::unexpected(error::invalid_argument);
    }
    w.leave();
  }
  return {};
}

// Fills @p top with @p nodes, nested by their depth: each array holds the nodes one deeper than the node whose array
// it is. False when out of memory.
[[nodiscard]] inline bool fill_nodes(reloco::json &top, reloco::span<const tree_node> nodes,
                                     reloco::allocator_ref alloc) noexcept {
  reloco::vector<reloco::value_ptr<reloco::json>> levels(alloc); // the open arrays, outermost first
  if (!levels.try_push_back(&top)) {
    return false;
  }
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const tree_node &n = nodes[i];
    while (levels.size() > std::size_t{n.depth} + 1) {
      (void)levels.try_pop_back();
    }
    RELOCO_UNSAFE("only the innermost open array grows while deeper ones are listed, and an array grows (moving its "
                  "elements) only once the arrays inside it are popped: every listed array is live") {
      const result<reloco::json &> item = levels.back()->try_push_back(reloco::json::object(alloc));
      if (!item || !item->try_set("text", n.text) || (n.open && !item->try_set("open", true))) {
        return false;
      }
      if (i + 1 < nodes.size() && nodes[i + 1].depth > n.depth) {
        const result<reloco::json &> below = item->try_set("nodes", reloco::json::array(alloc));
        if (!below || !levels.try_push_back(&below.value())) {
          return false;
        }
      }
    }
  }
  return true;
}

[[nodiscard]] inline result<void> save_nodes(view_writer &w, reloco::span<const tree_node> nodes) noexcept {
  if (nodes.empty()) {
    return {};
  }
  // alloc refers to the set's allocator, which outlives the writer, not to it.
  const reloco::allocator_ref alloc = w.allocator();
  const result<reloco::json &> top = w.object().try_set("nodes", reloco::json::array(alloc));
  if (!top || !fill_nodes(*top, nodes, alloc)) {
    return w.fail("nodes", error::allocation_failed);
  }
  return {};
}

[[nodiscard]] inline result<void> save_table(view_writer &w, const view &v) noexcept {
  const auto &t = object_cast<table_view>(v).value();
  return done(save_columns(w, t.columns()) && save_bar(w, t));
}

[[nodiscard]] inline result<void> save_tree(view_writer &w, const view &v) noexcept {
  return save_nodes(w, object_cast<tree_view>(v).value().nodes());
}

[[nodiscard]] inline result<void> save_tree_table(view_writer &w, const view &v) noexcept {
  const auto &t = object_cast<tree_table>(v).value();
  return done(save_columns(w, t.columns()) && save_nodes(w, t.nodes()));
}

template <typename T> [[nodiscard]] constexpr reloco::type_id id() noexcept { return reloco::type_id::of<T>(); }

inline constexpr reloco::array<view_type, 19> built_in{{
    {"group", make_group, insert_all, nullptr, id<group>()},
    {"window", make_window, insert_all, save_window, id<window>()},
    {"dialog", make_dialog, insert_all, save_window, id<dialog>()},
    {"box", make_box, add_all, save_box, id<box>()},
    {"grid", make_grid, add_to_grid, save_grid, id<grid>()},
    {"splitter", make_splitter, set_panes, save_splitter, id<splitter>()},
    {"label", make_label, nullptr, save_label, id<label>()},
    {"text", make_static_text, nullptr, save_static_text, id<static_text>()},
    {"status", make_status, nullptr, save_status, id<status_line>()},
    {"markdown", make_markdown, nullptr, save_markdown, id<markdown_view>()},
    {"button", make_button, nullptr, save_button, id<button>()},
    {"check", make_check, nullptr, save_check, id<check_box>()},
    {"radio", make_radio, nullptr, save_radio, id<radio_buttons>()},
    {"input", make_input, nullptr, save_input, id<input_line>()},
    {"list", make_list, nullptr, save_list, id<list_box>()},
    {"scroll_bar", make_scroll_bar, nullptr, nullptr, id<scroll_bar>()},
    {"table", make_table, nullptr, save_table, id<table_view>()},
    {"tree", make_tree, nullptr, save_tree, id<tree_view>()},
    {"tree_table", make_tree_table, nullptr, save_tree_table, id<tree_table>()},
}};

// The theme named @p name: the load's own, then microview's.
[[nodiscard]] inline reloco::optional<const theme &> find_theme(const view_load_options &options,
                                                                string_view name) noexcept {
  for (const theme_name &t : options.themes) {
    if (t.name == name) {
      return t.colors;
    }
  }
  for (const named_theme &t : builtin_themes) {
    if (t.name == name) {
      return t.colors;
    }
  }
  return reloco::nullopt;
}

// @p t as a JSON object of styles, as `save_theme` writes it.
[[nodiscard]] inline result<reloco::json> theme_as_json(const theme &t,
                                                        reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept {
  result<reloco::unique_ptr<theme_json>> work = reloco::unique_ptr<theme_json>::try_allocate(alloc); // some 6 KiB
  if (!work) {
    return reloco::unexpected(work.error());
  }
  to_theme_json(t, **work);
  reloco::string text(alloc);
  if (const result<void> r = reloco::write_json(**work, text, -1, alloc); !r) {
    return reloco::unexpected(r.error());
  }
  return reloco::json::parse(string_view(text.data(), text.size()), alloc);
}

// Reads the styles of @p j into @p out; `invalid_argument` for an attribute no style has.
[[nodiscard]] inline result<void> theme_from_json(const reloco::json &j, theme &out,
                                                  reloco::allocator_ref alloc) noexcept {
  result<reloco::unique_ptr<theme_json>> work = reloco::unique_ptr<theme_json>::try_allocate(alloc);
  if (!work) {
    return reloco::unexpected(work.error());
  }
  const result<reloco::string> text = j.dump();
  if (!text) {
    return reloco::unexpected(text.error());
  }
  if (const result<void> r = reloco::read_json(string_view(text->data(), text->size()), **work, alloc); !r) {
    return r;
  }
  return from_theme_json(**work, out);
}

// The type that makes views of the class @p type: the load's own, then the registry's, then microview's.
[[nodiscard]] inline reloco::optional<const view_type &> find_type_of(const view_load_options &options,
                                                                      reloco::type_id type) noexcept {
  if (!type || type == reloco::type_id::of<object>()) {
    return reloco::nullopt; // a class that declares no type of its own
  }
  for (const view_type &t : options.types) {
    if (t.type == type) {
      return t;
    }
  }
  const reloco::optional<const view_type &> registered =
      (options.registry ? *options.registry : view_types()).find(type);
  if (registered) {
    return registered;
  }
  for (const view_type &t : built_in) {
    if (t.type == type) {
      return t;
    }
  }
  return reloco::nullopt;
}

// The type named @p name: the load's own, then the registry's, then microview's.
[[nodiscard]] inline reloco::optional<const view_type &> find_type(const view_load_options &options,
                                                                   string_view name) noexcept {
  for (const view_type &t : options.types) {
    if (t.name == name) {
      return t;
    }
  }
  const reloco::optional<const view_type &> registered =
      (options.registry ? *options.registry : view_types()).find(name);
  if (registered) {
    return registered;
  }
  for (const view_type &t : built_in) {
    if (t.name == name) {
      return t;
    }
  }
  return reloco::nullopt;
}

} // namespace detail::view_json

// ---- registry ----------------------------------------------------------------------------------------------------

MICROVIEW_INLINE const view_type_registry &view_types() noexcept {
  // Made by its first use, a registration's at start-up say, so it outlives every registration made after it.
  // the application's registry, used by the UI's thread.
  static const view_type_registry registry; // shared: changed only under its lock
  return registry;
}

MICROVIEW_INLINE void view_type_registry::state::reindex() noexcept {
  stale = false;
  indexed = false;
  index.clear();
  by_class.clear();
  for (reloco::optional<view_type_registration &> r = registrations.front(); r; r = registrations.next(*r)) {
    // Newest first: a name already in hides those registered before it, and so does a class.
    const bool named = index.contains(r->type_.name) || index.try_insert(r->type_.name, r->self_);
    const bool classed =
        !r->type_.type || by_class.contains(r->type_.type) || by_class.try_insert(r->type_.type, r->self_);
    if (!named || !classed) {
      index.clear(); // no memory: lookups walk the registrations until they change again
      by_class.clear();
      return;
    }
  }
  indexed = true;
}

MICROVIEW_INLINE reloco::optional<const view_type &> view_type_registry::find(string_view name) const & noexcept {
  const reloco::guarded_mutex<state>::guard s = state_.lock();
  if (s->stale) {
    s->reindex();
  }
  if (s->indexed) {
    const result<reloco::value_ptr<const view_type> &> at = s->index.try_at(name);
    if (!at) {
      return reloco::nullopt;
    }
    RELOCO_UNSAFE(
        "a registration unlinks itself (and marks the index stale) before it goes: the ones listed are live") {
      return at->as_ref();
    }
  }
  for (reloco::optional<view_type_registration &> r = s->registrations.front(); r; r = s->registrations.next(*r)) {
    if (r->type_.name == name) {
      RELOCO_UNSAFE(
          "a registration unlinks itself (and marks the index stale) before it goes: the ones listed are live") {
        return r->self_.as_ref();
      }
    }
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE reloco::optional<const view_type &> view_type_registry::find(reloco::type_id type) const & noexcept {
  const reloco::guarded_mutex<state>::guard s = state_.lock();
  if (s->stale) {
    s->reindex();
  }
  if (s->indexed) {
    const result<reloco::value_ptr<const view_type> &> at = s->by_class.try_at(type);
    if (!at) {
      return reloco::nullopt;
    }
    RELOCO_UNSAFE(
        "a registration unlinks itself (and marks the index stale) before it goes: the ones listed are live") {
      return at->as_ref();
    }
  }
  for (reloco::optional<view_type_registration &> r = s->registrations.front(); r; r = s->registrations.next(*r)) {
    if (r->type_.type && r->type_.type == type) {
      RELOCO_UNSAFE(
          "a registration unlinks itself (and marks the index stale) before it goes: the ones listed are live") {
        return r->self_.as_ref();
      }
    }
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE view_type_registration::view_type_registration(const view_type &type,
                                                                const view_type_registry &registry) noexcept
    : type_(type), registry_(registry) {
  const reloco::guarded_mutex<view_type_registry::state>::guard s = registry.state_.lock();
  s->registrations.push_front(*this); // the last registered is found first
  s->changed();
}

MICROVIEW_INLINE view_type_registration::~view_type_registration() {
  const reloco::guarded_mutex<view_type_registry::state>::guard s = registry_.state_.lock();
  s->changed();
  s->registrations.remove(*this); // under the lock: the hook's own unlink would race the registry's other users
}

// ---- view_builder ----------------------------------------------------------------------------------------------

MICROVIEW_INLINE view_builder::view_builder(const reloco::typed_arena<view> &views,
                                            const reloco::typed_arena<detail::view_json::holding> &kept,
                                            reloco::vector<detail::view_json::view_entry> &entries,
                                            reloco::flat_hash_map<string_view, std::size_t, reloco::keyed_hash<string_view>> &ids,
                                            reloco::allocator_ref alloc, const view_load_options &options) noexcept
    : views_(views), kept_(kept), entries_(entries), ids_(ids), alloc_(alloc), options_(options), scopes_(alloc),
      links_(alloc) {}

MICROVIEW_INLINE reloco::optional<const reloco::json &> view_builder::field(string_view key) noexcept {
  scope &s = scopes_.back();
  std::size_t place = 0;
  for (const auto &item : s.object->items()) {
    if (item.key() == key) {
      s.read |= std::uint64_t{1} << place; // objects have at most 64 properties
      return item.value();
    }
    ++place;
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE bool view_builder::has(string_view key) const noexcept { return scopes_.back().object->contains(key); }

MICROVIEW_INLINE result<void> view_builder::push(const reloco::json &object, string_view key, std::size_t index,
                                                 bool indexed) noexcept {
  if (!scopes_.try_push_back(scope{object, key, index, indexed, 0})) {
    return fail({}, error::allocation_failed);
  }
  if (!object.is_object()) {
    return fail({}, "expected an object");
  }
  if (object.size() > 64) {
    return fail({}, "more than 64 properties");
  }
  if (scopes_.size() > options_.max_depth) {
    return fail({}, "nested too deep");
  }
  return {};
}

MICROVIEW_INLINE result<void> view_builder::unread() noexcept {
  const scope &s = scopes_.back();
  std::size_t place = 0;
  for (const auto &item : s.object->items()) {
    if ((s.read & (std::uint64_t{1} << place)) == 0) {
      return fail(item.key(), "unknown property");
    }
    ++place;
  }
  return {};
}

MICROVIEW_INLINE result<void> view_builder::enter(string_view key) noexcept {
  const reloco::optional<const reloco::json &> f = field(key);
  if (!f) {
    return fail(key, "missing");
  }
  return push(*f, key, 0, false);
}

MICROVIEW_INLINE result<void> view_builder::enter(string_view key, std::size_t index) noexcept {
  const reloco::optional<const reloco::json &> f = field(key);
  if (!f || !f->is_array() || index >= f->size()) {
    return fail(key, "missing");
  }
  const result<const reloco::json &> item = f->try_at(index);
  if (!item) {
    return fail_at(key, index, "missing");
  }
  return push(*item, key, index, true);
}

MICROVIEW_INLINE result<void> view_builder::leave() noexcept {
  if (const result<void> r = unread(); !r) {
    return r;
  }
  (void)scopes_.try_pop_back();
  return {};
}

MICROVIEW_INLINE void view_builder::locate(const reloco::vector<scope> &scopes, reloco::data_path &where,
                                           string_view key) noexcept {
  where.clear();
  if (!key.empty()) {
    where.prepend_key(key);
  }
  prefix(scopes, where);
}

MICROVIEW_INLINE void view_builder::prefix(const reloco::vector<scope> &scopes, reloco::data_path &where) noexcept {
  for (std::size_t i = scopes.size(); i-- > 0;) {
    const scope &s = scopes[i];
    if (s.indexed) {
      where.prepend_index(s.index);
    }
    if (!s.key.empty()) {
      where.prepend_key(s.key);
    }
  }
}

MICROVIEW_INLINE reloco::unexpected<reloco::error> view_builder::fail(string_view key, string_view message) noexcept {
  return fail_with(key, message, {});
}

MICROVIEW_INLINE reloco::unexpected<reloco::error> view_builder::fail_with(string_view key, string_view message,
                                                                           string_view detail) noexcept {
  if (!failed_) { // the first mistake is the one told
    failed_ = true;
    code_ = error::invalid_argument;
    locate(scopes_, error_.where, key);
    error_.message.clear();
    const std::size_t room = error_.message.capacity();
    (void)error_.message.try_assign(message.substr(0, room));
    (void)error_.message.try_append(detail.substr(0, room - error_.message.size()));
  }
  return reloco::unexpected(error::invalid_argument);
}

MICROVIEW_INLINE reloco::unexpected<reloco::error> view_builder::fail_at(string_view key, std::size_t index,
                                                                         string_view message) noexcept {
  if (!failed_) {
    (void)fail(key, message);
    error_.where.clear();
    error_.where.prepend_index(index);
    error_.where.prepend_key(key);
    prefix(scopes_, error_.where);
  }
  return reloco::unexpected(error::invalid_argument);
}

MICROVIEW_INLINE reloco::unexpected<reloco::error> view_builder::fail(string_view key, reloco::error e) noexcept {
  if (!failed_) {
    (void)fail(key, e == error::allocation_failed ? string_view("out of memory") : string_view("failed"));
    code_ = e;
  }
  return reloco::unexpected(e);
}

MICROVIEW_INLINE result<string_view> view_builder::name(string_view key, string_view fallback) noexcept {
  const reloco::optional<const reloco::json &> f = field(key);
  if (!f) {
    return fallback;
  }
  const result<string_view> s = f->get<string_view>();
  if (!s) {
    return fail(key, "expected a string");
  }
  return *s;
}

MICROVIEW_INLINE result<string_view> view_builder::copy(string_view s) noexcept {
  if (s.empty()) {
    return string_view{};
  }
  const result<reloco::span<char>> chars = keep_array<char>(s.size());
  if (!chars) {
    return reloco::unexpected(chars.error());
  }
  chars->copy_from(reloco::span<const char>(s));
  return string_view(chars->data(), chars->size());
}

MICROVIEW_INLINE result<string_view> view_builder::text(string_view key, string_view fallback) noexcept {
  if (!has(key)) {
    return fallback;
  }
  const result<string_view> s = name(key);
  if (!s) {
    return reloco::unexpected(s.error());
  }
  return copy(*s);
}

MICROVIEW_INLINE result<std::int64_t> view_builder::integer(string_view key, std::int64_t fallback, std::int64_t least,
                                                            std::int64_t most) noexcept {
  const reloco::optional<const reloco::json &> f = field(key);
  if (!f) {
    return fallback;
  }
  const result<std::int64_t> v = f->get<std::int64_t>();
  if (!v) {
    return fail(key, "expected an integer");
  }
  if (*v < least || *v > most) {
    return fail(key, "out of range");
  }
  return *v;
}

MICROVIEW_INLINE result<int> view_builder::number(string_view key, int fallback, int least, int most) noexcept {
  const result<std::int64_t> v = integer(key, fallback, least, most);
  if (!v) {
    return reloco::unexpected(v.error());
  }
  return reloco::checked_cast<int>(*v).unwrap_or(fallback); // in [least, most]: it fits
}

MICROVIEW_INLINE result<bool> view_builder::flag(string_view key, bool fallback) noexcept {
  const reloco::optional<const reloco::json &> f = field(key);
  if (!f) {
    return fallback;
  }
  const result<bool> v = f->get<bool>();
  if (!v) {
    return fail(key, "expected true or false");
  }
  return *v;
}

MICROVIEW_INLINE result<std::size_t> view_builder::pick(string_view key, reloco::span<const string_view> names,
                                                        std::size_t fallback) noexcept {
  const result<string_view> s = name(key);
  if (!s) {
    return reloco::unexpected(s.error());
  }
  if (!has(key)) {
    return fallback;
  }
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (names[i] == *s) {
      return i;
    }
  }
  reloco::inline_string<64> expected;
  for (const string_view n : names) {
    (void)expected.try_append(expected.empty() ? "" : ", ");
    (void)expected.try_append(n);
  }
  return fail_with(key, "expected one of: ", expected.view());
}

MICROVIEW_INLINE result<command_id> view_builder::command(string_view key) noexcept {
  const reloco::optional<const reloco::json &> f = field(key);
  if (!f) {
    return fail(key, "missing");
  }
  if (const result<std::uint32_t> id = f->get<std::uint32_t>()) {
    return *id;
  }
  const result<string_view> s = f->get<string_view>();
  if (!s) {
    return fail(key, "expected a command's number or name");
  }
  for (const command_name &c : options_.commands) {
    if (c.name == *s) {
      return c.id;
    }
  }
  for (const command_name &c : detail::view_json::standard_commands) {
    if (c.name == *s) {
      return c.id;
    }
  }
  return fail_with(key, "unknown command: ", *s);
}

MICROVIEW_INLINE result<std::size_t> view_builder::count(string_view key) noexcept {
  const reloco::optional<const reloco::json &> f = field(key);
  if (!f) {
    return std::size_t{0};
  }
  if (!f->is_array()) {
    return fail(key, "expected an array");
  }
  return f->size();
}

MICROVIEW_INLINE result<reloco::span<const string_view>> view_builder::texts(string_view key) noexcept {
  const result<std::size_t> n = count(key);
  if (!n) {
    return reloco::unexpected(n.error());
  }
  const result<reloco::span<string_view>> items = keep_array<string_view>(*n);
  if (!items) {
    return reloco::unexpected(items.error());
  }
  const reloco::optional<const reloco::json &> f = field(key);
  for (std::size_t i = 0; i < *n; ++i) {
    const result<const reloco::json &> item = f->try_at(i);
    const result<string_view> s = item ? item->get<string_view>() : result<string_view>(string_view{});
    if (!item || !s) {
      return fail_at(key, i, "expected a string");
    }
    const result<string_view> copied = copy(*s);
    if (!copied) {
      return reloco::unexpected(copied.error());
    }
    (*items)[i] = *copied;
  }
  return reloco::span<const string_view>(items->data(), items->size());
}

MICROVIEW_INLINE result<bool> view_builder::integers(string_view key, reloco::span<std::int64_t> out,
                                                     std::int64_t least, std::int64_t most) noexcept {
  const result<std::size_t> n = count(key);
  if (!n) {
    return reloco::unexpected(n.error());
  }
  if (!has(key)) {
    return false;
  }
  if (*n != out.size()) {
    reloco::inline_string<24> size;
    (void)size.try_push_back(static_cast<char>('0' + out.size() % 10)); // a few: one digit
    return fail_with(key, "expected this many integers: ", size.view());
  }
  const reloco::optional<const reloco::json &> f = field(key);
  for (std::size_t i = 0; i < out.size(); ++i) {
    const result<const reloco::json &> item = f->try_at(i);
    const result<std::int64_t> v = item ? item->get<std::int64_t>() : result<std::int64_t>(std::int64_t{0});
    if (!item || !v) {
      return fail_at(key, i, "expected an integer");
    }
    if (*v < least || *v > most) {
      return fail_at(key, i, "out of range");
    }
    out[i] = *v;
  }
  return true;
}

MICROVIEW_INLINE result<void> view_builder::link_to(const view &from, string_view key, reloco::type_id type, bool any,
                                                    join_fn join) noexcept {
  const result<string_view> id = name(key);
  if (!id) {
    return reloco::unexpected(id.error());
  }
  if (!has(key)) {
    return {};
  }
  const reloco::optional<std::size_t> at = views_.index_of(from);
  if (!at) {
    return fail(key, "the view linking is not one the set made");
  }
  link_request l{*at, *id, type, any, join, {}};
  locate(scopes_, l.where, key);
  if (!links_.try_push_back(std::move(l))) {
    return fail(key, error::allocation_failed);
  }
  return {};
}

MICROVIEW_INLINE result<void> view_builder::set_common(const view &v) noexcept {
  const result<int> size = number("size", 0);
  const result<int> weight = number("weight", 0);
  const result<bool> visible = flag("visible", true);
  const result<bool> shadow = flag("shadow", v.has_shadow());
  const result<string_view> tooltip = text("tooltip");
  const result<std::int64_t> help = integer("help", 0, 0, std::numeric_limits<std::uint32_t>::max());
  const result<std::size_t> anchors = count("anchors");
  if (!size || !weight || !visible || !shadow || !tooltip || !help || !anchors) {
    return reloco::unexpected(code_);
  }
  if (has("size") || has("weight")) {
    v.set_layout_hint(*size, *weight);
  }
  if (!*visible) {
    v.set_visible(false);
  }
  v.set_shadow(*shadow);
  if (!tooltip->empty()) {
    v.set_tooltip(*tooltip);
  }
  if (has("help")) {
    v.set_help_context(reloco::checked_cast<std::uint32_t>(*help).unwrap_or(0)); // in range: read so
  }
  if (has("anchors")) {
    const reloco::optional<const reloco::json &> list = field("anchors");
    anchor a = anchor::none;
    for (std::size_t i = 0; i < *anchors; ++i) {
      const result<const reloco::json &> item = list->try_at(i);
      const result<string_view> s = item ? item->get<string_view>() : result<string_view>(string_view{});
      std::size_t which = detail::view_json::anchor_names.size();
      for (std::size_t k = 0; s && k < detail::view_json::anchor_names.size(); ++k) {
        which = detail::view_json::anchor_names[k] == *s ? k : which;
      }
      if (which == detail::view_json::anchor_names.size()) {
        return fail_at("anchors", i, "expected left, top, right or bottom");
      }
      a = a | detail::view_json::anchor_bits[which];
    }
    v.set_anchors(a);
  }
  return set_theme(v);
}

MICROVIEW_INLINE result<void> view_builder::set_theme(const view &v) noexcept {
  const reloco::optional<const reloco::json &> t = field("theme");
  if (!t) {
    return {};
  }
  if (t->is_string()) {
    const result<string_view> text_of = t->get<string_view>();
    const string_view name = text_of ? *text_of : string_view{};
    const reloco::optional<const theme &> named = detail::view_json::find_theme(options_, name);
    if (!named) {
      return fail_with("theme", "unknown theme: ", name);
    }
    v.set_theme(*named);
    return {};
  }
  if (!t->is_object()) {
    return fail("theme", "expected a theme's name or an object of styles");
  }
  if (!push(*t, "theme", 0, false)) {
    return reloco::unexpected(code_);
  }
  reloco::optional<const theme &> base(options_.base_theme.value_or(default_theme));
  if (const reloco::optional<const reloco::json &> b = field("base")) {
    const result<string_view> name = b->get<string_view>();
    if (!name) {
      return fail("base", "expected a theme's name");
    }
    base = detail::view_json::find_theme(options_, *name);
    if (!base) {
      return fail_with("base", "unknown theme: ", *name);
    }
  }
  result<reloco::json> styles = detail::view_json::theme_as_json(*base, alloc_);
  if (!styles) {
    return fail({}, styles.error());
  }
  for (const auto &item : t->items()) {
    if (item.key() == "base") {
      continue;
    }
    (void)field(item.key());
    const result<reloco::json &> into = styles->try_at(item.key());
    if (!into) {
      return fail(item.key(), "unknown property");
    }
    if (const result<void> r = merge_style(*into, item.value(), item.key()); !r) {
      return r;
    }
  }
  const result<theme &> made = keep<theme>(*base);
  if (!made) {
    return reloco::unexpected(made.error());
  }
  if (!detail::view_json::theme_from_json(*styles, *made, alloc_)) {
    return fail({}, "an attribute no style has (bold, dim, italic, underline, blink, reverse, strike)");
  }
  if (const result<void> r = leave(); !r) {
    return r;
  }
  v.set_theme(*made);
  return {};
}

MICROVIEW_INLINE result<void> view_builder::merge_style(reloco::json &into, const reloco::json &style,
                                                        string_view key) noexcept {
  if (!style.is_object()) {
    return fail(key, "expected an object of fg, bg and attrs");
  }
  if (!push(style, key, 0, false)) {
    return reloco::unexpected(code_);
  }
  for (const auto &part : style.items()) {
    (void)field(part.key());
    if (!into.contains(part.key())) {
      return fail(part.key(), "unknown property");
    }
    if (part.key() != "attrs") {
      const result<string_view> c = part.value().get<string_view>();
      if (!c || !color_from_text(*c)) {
        return fail(part.key(), "expected a color: default, a name, a palette index or #rrggbb");
      }
    } else if (!part.value().is_array()) {
      return fail(part.key(), "expected an array of attributes");
    }
    result<reloco::json> copy = part.value().try_clone(alloc_);
    if (!copy || !into.try_set(part.key(), std::move(*copy))) {
      return fail(part.key(), error::allocation_failed);
    }
  }
  return leave();
}

MICROVIEW_INLINE result<const view &> view_builder::make_node(reloco::optional<const view_type &> &type) noexcept {
  const result<string_view> name_of = name("type");
  if (!name_of) {
    return reloco::unexpected(name_of.error());
  }
  if (!has("type")) {
    return fail("type", "missing");
  }
  type = detail::view_json::find_type(options_, *name_of);
  if (!type) {
    return fail_with("type", "unknown type: ", *name_of);
  }
  const result<string_view> id = name("id");
  if (!id) {
    return reloco::unexpected(id.error());
  }
  if (!id->empty() && ids_.try_at(*id)) {
    return fail_with("id", "used twice: ", *id);
  }
  reloco::array<std::int64_t, 4> b{{0, 0, 0, 0}};
  if (const result<bool> got = integers("bounds", b, -32768, 32767); !got) {
    return reloco::unexpected(got.error());
  }
  if (b[2] < 0 || b[3] < 0) {
    return fail("bounds", "a negative size");
  }
  const auto cell = [](std::int64_t c) noexcept { return reloco::checked_cast<int>(c).unwrap_or(0); }; // in range
  bounds_ = rect{cell(b[0]), cell(b[1]), cell(b[2]), cell(b[3])};
  type_ = *name_of;
  if (has("children") && type->adopt == nullptr) {
    return fail_with("children", "this type takes no views: ", *name_of);
  }
  const std::size_t before = views_.size();
  const detail::view_json::made v = type->make(*this);
  if (!v) {
    return reloco::unexpected(failed_ ? code_ : v.error());
  }
  const view &made_view = *v;
  const reloco::optional<std::size_t> found = views_.index_of(made_view);
  if (!found || *found < before) {
    return fail("type", "the view was not made by view_builder::make");
  }
  const std::size_t at = *found;
  const result<string_view> type_name = copy(*name_of);
  if (!type_name) {
    return reloco::unexpected(type_name.error());
  }
  entries_[at].type_name = *type_name;
  if (!id->empty()) {
    const result<string_view> kept = copy(*id);
    if (!kept) {
      return reloco::unexpected(kept.error());
    }
    if (!ids_.try_insert(*kept, at)) {
      return fail("id", error::allocation_failed);
    }
    entries_[at].id = *kept;
  }
  const result<string_view> bind = text("bind");
  if (!bind) {
    return reloco::unexpected(bind.error());
  }
  if (!bind->empty() && (*bind)[0] != '/') {
    return fail("bind", "expected a JSON Pointer, such as /user/name");
  }
  entries_[at].bind = *bind;
  if (const result<void> r = set_common(made_view); !r) {
    return reloco::unexpected(r.error());
  }
  return made_view;
}

MICROVIEW_INLINE bool view_builder::recover(std::size_t depth) noexcept {
  if (!report_ || !failed_ || code_ == error::allocation_failed) {
    return false;
  }
  report_(error_);
  ++mistakes_;
  failed_ = false;
  code_ = error::invalid_argument;
  error_.where.clear();
  error_.message.clear();
  scopes_.truncate(depth);
  return true;
}

MICROVIEW_INLINE result<void> view_builder::build(const reloco::json &doc) noexcept {
  struct frame {
    reloco::optional<const view &> v{};
    reloco::optional<const view_type &> type{};
    reloco::optional<const reloco::json &> kids{};
    std::size_t count{0};
    std::size_t next{0};
    std::size_t base{0};  // where its children start in `pending`
    std::size_t depth{0}; // the scopes, its object's included
    bool broken{false};   // checking: a child was left out, so it is not put together
  };
  reloco::vector<frame> frames(alloc_);
  reloco::vector<reloco::optional<const view &>> pending(alloc_); // children made, not yet adopted
  // Checking, a view left out breaks its container; the root's mistakes end the check (there is nothing else).
  const auto left_out = [](reloco::vector<frame> &open, bool is_root) noexcept {
    if (!is_root && !open.empty()) {
      open.back().broken = true;
    }
    return !is_root;
  };
  if (const result<void> r = push(doc, {}, 0, false); !r) {
    (void)recover(0);
    return reloco::unexpected(error::invalid_argument);
  }
  // Each view's object: make the view, then its children (depth first), then put them in it.
  for (bool first = true; first || !frames.empty(); first = false) {
    std::size_t depth = 0; // the scopes before this view's object
    if (!first) {
      frame &f = frames.back();
      if (f.next == f.count) {
        const reloco::optional<const view &> done = f.v;
        const std::size_t own_depth = f.depth;
        bool broken = f.broken;
        if (!broken) {
          using detail::view_json::children;
          const children kids = f.count == 0 ? children{} : children(pending).subspan(f.base);
          if (const result<void> r = f.type->adopt(*this, *done, kids); !r) {
            if (!recover(own_depth)) {
              return reloco::unexpected(failed_ ? code_ : r.error());
            }
            broken = true;
          }
        }
        pending.truncate(f.base);
        (void)frames.try_pop_back();
        if (!leave()) {
          if (!recover(own_depth - 1)) {
            return reloco::unexpected(code_);
          }
          broken = true;
        }
        if (broken) {
          if (!left_out(frames, frames.empty())) {
            break;
          }
          continue;
        }
        if (!frames.empty() && !pending.try_push_back(done)) {
          return fail({}, error::allocation_failed);
        }
        continue;
      }
      const std::size_t i = f.next++;
      depth = scopes_.size();
      const result<const reloco::json &> item = f.kids->try_at(i);
      if (!item) {
        (void)fail_at("children", i, "missing");
        if (!recover(depth)) {
          return reloco::unexpected(code_);
        }
        (void)left_out(frames, false);
        continue;
      }
      if (!push(*item, "children", i, true)) {
        if (!recover(depth)) {
          return reloco::unexpected(code_);
        }
        (void)left_out(frames, false);
        continue;
      }
    }
    reloco::optional<const view_type &> type{};
    const result<const view &> v = make_node(type);
    if (!v) {
      if (!recover(depth) || !left_out(frames, first)) {
        return reloco::unexpected(failed_ ? code_ : (mistakes_ > 0 ? error::invalid_argument : v.error()));
      }
      continue;
    }
    if (first) {
      root_ = views_.index_of(*v);
    }
    if (type->adopt != nullptr) {
      const reloco::optional<const reloco::json &> kids = field("children");
      if (kids && !kids->is_array()) {
        (void)fail("children", "expected an array");
        if (!recover(depth) || !left_out(frames, first)) {
          return reloco::unexpected(error::invalid_argument);
        }
        continue;
      }
      if (!frames.try_push_back(
              frame{v.value(), type, kids, kids ? kids->size() : 0, 0, pending.size(), scopes_.size(), false})) {
        return fail({}, error::allocation_failed);
      }
    } else {
      if (!leave()) {
        if (!recover(depth) || !left_out(frames, first)) {
          return reloco::unexpected(code_);
        }
        continue;
      }
      if (!frames.empty() && !pending.try_push_back(v.value())) {
        return fail({}, error::allocation_failed);
      }
    }
  }
  return {};
}

// ---- view_set --------------------------------------------------------------------------------------------------

MICROVIEW_INLINE view_set::view_set(reloco::allocator_ref alloc) noexcept
    : alloc_(alloc), kept_(alloc), views_(alloc), entries_(alloc), ids_(alloc) {}

MICROVIEW_INLINE view_set::~view_set() { clear(); }

MICROVIEW_INLINE void view_set::clear() noexcept { truncate(0, 0); }

MICROVIEW_INLINE void view_set::truncate(std::size_t views, std::size_t kept) noexcept {
  while (entries_.size() > views) {
    if (!entries_.back().id.empty()) {
      (void)ids_.try_remove(entries_.back().id); // there: every id of an entry is
    }
    (void)entries_.try_pop_back();
  }
  views_.truncate(views); // the last made first: children before their owners
  kept_.truncate(kept);
  if (root_ && *root_ >= views) {
    root_.reset();
  }
}

MICROVIEW_INLINE reloco::optional<const view &> view_set::root() const & noexcept {
  if (!root_) {
    return reloco::nullopt;
  }
  return views_.at(*root_);
}

MICROVIEW_INLINE reloco::optional<std::size_t> view_set::named(string_view id, reloco::type_id type,
                                                               bool any) const noexcept {
  const result<const std::size_t &> at = ids_.try_at(id);
  if (!at) {
    return reloco::nullopt;
  }
  const std::size_t place = *at;
  if (!any && !views_.at(place).is_a(type)) {
    return reloco::nullopt;
  }
  return place;
}

MICROVIEW_INLINE result<void> view_set::check_links(reloco::span<const link_request> links, view_load_error &error,
                                                    function<void(const view_load_error &)> &report,
                                                    std::size_t &mistakes) const noexcept {
  for (const link_request &l : links) {
    const reloco::optional<std::size_t> to = named(l.id, l.type, l.any);
    if (to && *to != l.from) {
      continue;
    }
    error.where = reloco::data_path(l.where);
    error.message.clear();
    const bool exists = static_cast<bool>(named(l.id, {}, true));
    (void)error.message.try_assign(to       ? string_view("a view cannot link to itself: ")
                                   : exists ? string_view("not the kind of view wanted: ")
                                            : string_view("no view has this id: "));
    (void)error.message.try_append(l.id.substr(0, error.message.capacity() - error.message.size()));
    if (!report) {
      return reloco::unexpected(error::not_found);
    }
    report(error);
    ++mistakes;
    error.where.clear();
    error.message.clear();
  }
  return {};
}

MICROVIEW_INLINE result<std::size_t> view_set::run(const reloco::json &doc, view_load_error &error,
                                                   const view_load_options &options,
                                                   function<void(const view_load_error &)> &report,
                                                   std::size_t &mistakes, reloco::error &code) noexcept {
  reloco::vector<link_request> links(alloc_);
  reloco::optional<std::size_t> root{};
  result<void> built{};
  {
    // The builder borrows the arenas shared while it makes: what it makes borrows only them.
    view_builder b(views_, kept_, entries_, ids_, alloc_, options);
    b.report_ = std::exchange(report, {});
    built = b.build(doc);
    error = std::exchange(b.error_, {});
    links = std::exchange(b.links_, reloco::vector<link_request>(alloc_));
    report = std::exchange(b.report_, {});
    root = b.root_;
    mistakes = b.mistakes_;
    code = b.code_;
  }
  if (!built) {
    return reloco::unexpected(built.error());
  }
  if (const result<void> r = check_links(links, error, report, mistakes); !r) {
    code = r.error();
    return reloco::unexpected(r.error());
  }
  if (mistakes > 0 || !root) {
    return reloco::unexpected(error::invalid_argument);
  }
  for (const link_request &l : links) { // each to another view, checked above
    const auto [from, to] = views_.at_pair(l.from, named(l.id, l.type, l.any).value());
    l.join(from, to);
  }
  return *root;
}

MICROVIEW_INLINE result<const view &> view_set::load(const reloco::json &doc, view_load_error &error,
                                               const view_load_options &options) noexcept {
  error.where.clear();
  error.message.clear();
  const std::size_t views = views_.size();
  const std::size_t kept = kept_.size();
  function<void(const view_load_error &)> none{};
  std::size_t mistakes = 0;
  reloco::error code = error::invalid_argument;
  const result<std::size_t> root = run(doc, error, options, none, mistakes, code);
  if (!root) {
    truncate(views, kept); // all or nothing
    return reloco::unexpected(root.error());
  }
  root_ = *root;
  return views_.at(*root);
}

MICROVIEW_INLINE string_view view_set::binding_of(const view &v) const noexcept {
  const reloco::optional<std::size_t> at = views_.index_of(v);
  return at ? entries_[*at].bind : string_view{};
}

MICROVIEW_INLINE string_view view_set::id_of(const view &v) const noexcept {
  const reloco::optional<std::size_t> at = views_.index_of(v);
  return at ? entries_[*at].id : string_view{};
}

MICROVIEW_INLINE result<std::size_t> view_set::check(const reloco::json &doc,
                                                     function<void(const view_load_error &)> each,
                                                     const view_load_options &options) noexcept {
  view_load_error error;
  const std::size_t views = views_.size();
  const std::size_t kept = kept_.size();
  std::size_t mistakes = 0;
  reloco::error code = error::invalid_argument;
  const result<std::size_t> root = run(doc, error, options, each, mistakes, code);
  truncate(views, kept); // a check leaves nothing behind
  if (!root && (mistakes == 0 || code == error::allocation_failed)) {
    return reloco::unexpected(root.error());
  }
  return mistakes;
}

MICROVIEW_INLINE result<std::size_t> view_set::check(string_view text, function<void(const view_load_error &)> each,
                                                     const view_load_options &options) noexcept {
  const result<reloco::json> doc = reloco::json::parse(text, alloc_);
  if (!doc) {
    view_load_error error;
    (void)error.message.try_assign("not JSON");
    each(error);
    return std::size_t{1};
  }
  return check(*doc, std::move(each), options);
}

MICROVIEW_INLINE result<const view &> view_set::load(string_view text, view_load_error &error,
                                               const view_load_options &options) noexcept {
  const result<reloco::json> doc = reloco::json::parse(text, alloc_);
  if (!doc) {
    error.where.clear();
    error.message.clear();
    (void)error.message.try_assign("not JSON");
    return reloco::unexpected(doc.error());
  }
  return load(*doc, error, options);
}

// ---- view_writer -----------------------------------------------------------------------------------------------

MICROVIEW_INLINE view_writer::view_writer(const view_set &set, view_load_error &error,
                                          const view_load_options &options) noexcept
    : set_(set), error_(error), options_(options), scopes_(set.alloc_) {}

MICROVIEW_INLINE reloco::unexpected<reloco::error> view_writer::fail(string_view key, string_view message) noexcept {
  if (!failed_) { // the first failure is the one told
    failed_ = true;
    code_ = error::invalid_argument;
    error_.where.clear();
    if (!key.empty()) {
      error_.where.prepend_key(key);
    }
    for (std::size_t i = scopes_.size(); i-- > 0;) {
      const scope &sc = scopes_[i];
      if (sc.indexed) {
        error_.where.prepend_index(sc.index);
      }
      if (!sc.key.empty()) {
        error_.where.prepend_key(sc.key);
      }
    }
    error_.message.clear();
    (void)error_.message.try_assign(message.substr(0, error_.message.capacity()));
  }
  return reloco::unexpected(code_);
}

MICROVIEW_INLINE reloco::unexpected<reloco::error> view_writer::fail(string_view key, reloco::error e) noexcept {
  if (!failed_) {
    (void)fail(key, e == error::allocation_failed ? string_view("out of memory") : string_view("failed"));
    code_ = e;
  }
  return reloco::unexpected(code_);
}

MICROVIEW_INLINE result<void> view_writer::put(string_view key, reloco::json value) noexcept {
  if (!object().try_set(key, std::move(value))) {
    return fail(key, error::allocation_failed);
  }
  return {};
}

MICROVIEW_INLINE reloco::allocator_ref view_writer::allocator() const noexcept { return set_.alloc_; }

MICROVIEW_INLINE result<void> view_writer::text(string_view key, string_view value) noexcept {
  if (!object().try_set(key, value)) {
    return fail(key, error::allocation_failed);
  }
  return {};
}

MICROVIEW_INLINE result<void> view_writer::integer(string_view key, std::int64_t value) noexcept {
  return put(key, reloco::json(value));
}

MICROVIEW_INLINE result<void> view_writer::flag(string_view key, bool value) noexcept {
  return put(key, reloco::json(value));
}

MICROVIEW_INLINE result<void> view_writer::pick(string_view key, reloco::span<const string_view> names,
                                                std::size_t index) noexcept {
  if (index >= names.size()) {
    return fail(key, "no name for the choice");
  }
  return text(key, names[index]);
}

MICROVIEW_INLINE result<void> view_writer::texts(string_view key, reloco::span<const string_view> values) noexcept {
  reloco::json list = reloco::json::array(allocator());
  for (const string_view v : values) {
    if (!list.try_push_back(v)) {
      return fail(key, error::allocation_failed);
    }
  }
  return put(key, std::move(list));
}

MICROVIEW_INLINE result<void> view_writer::integers(string_view key, reloco::span<const std::int64_t> values) noexcept {
  reloco::json list = reloco::json::array(allocator());
  for (const std::int64_t v : values) {
    if (!list.try_push_back(v)) {
      return fail(key, error::allocation_failed);
    }
  }
  return put(key, std::move(list));
}

MICROVIEW_INLINE result<void> view_writer::command(string_view key, command_id id) noexcept {
  for (const command_name &c : options_.commands) {
    if (c.id == id) {
      return text(key, c.name);
    }
  }
  for (const command_name &c : detail::view_json::standard_commands) {
    if (c.id == id) {
      return text(key, c.name);
    }
  }
  return put(key, reloco::json(id));
}

MICROVIEW_INLINE string_view view_writer::id_of(const view &v) const noexcept { return set_.id_of(v); }

MICROVIEW_INLINE result<void> view_writer::link(string_view key, const view &target) noexcept {
  const string_view id = id_of(target);
  if (id.empty()) {
    return fail(key, "the view it links to has no id");
  }
  return text(key, id);
}

MICROVIEW_INLINE result<void> view_writer::push(reloco::value_ptr<reloco::json> object, string_view key,
                                                std::size_t index, bool indexed) noexcept {
  if (!scopes_.try_push_back(scope{object, key, index, indexed})) {
    return fail(key, error::allocation_failed);
  }
  return {};
}

MICROVIEW_INLINE result<void> view_writer::enter(string_view key) noexcept {
  reloco::json made = reloco::json::object(allocator()); // first: object() lends the writer until o is done
  const result<reloco::json &> o = object().try_set(key, std::move(made));
  if (!o) {
    return fail(key, error::allocation_failed);
  }
  const reloco::value_ptr<reloco::json> entered{reloco::ptr::from_mut(*o)}; // o ends here
  return push(entered, key, 0, false);
}

MICROVIEW_INLINE result<void> view_writer::enter_item(string_view key) noexcept {
  // Made first: object() lends the writer until list and item are done with.
  reloco::json empty_list = reloco::json::array(allocator());
  reloco::json made = reloco::json::object(allocator());
  reloco::value_ptr<reloco::json> entered{};
  std::size_t index = 0;
  {
    result<reloco::json &> list = object().try_at(key);
    if (!list) {
      list = object().try_set(key, std::move(empty_list));
    }
    if (list && list->is_array()) {
      if (const result<reloco::json &> item = list->try_push_back(std::move(made))) {
        entered = reloco::ptr::from_mut(*item);
        index = list->size() - 1;
      }
    }
  }
  if (!entered) {
    return fail(key, error::allocation_failed);
  }
  return push(entered, key, index, true);
}

MICROVIEW_INLINE void view_writer::leave() noexcept { (void)scopes_.try_pop_back(); }

MICROVIEW_INLINE result<void> view_writer::save_common(const view &v) noexcept {
  const rect b = v.bounds();
  const reloco::array<std::int64_t, 4> bounds{{b.x, b.y, b.width, b.height}};
  reloco::array<string_view, 4> anchors{};
  std::size_t n = 0;
  if (v.anchors() != (anchor::left | anchor::top)) {
    for (std::size_t k = 0; k < detail::view_json::anchor_bits.size(); ++k) {
      if (has(v.anchors(), detail::view_json::anchor_bits[k])) {
        anchors[n++] = detail::view_json::anchor_names[k];
      }
    }
  }
  const string_view bound = set_.binding_of(v);
  const bool ok = integers("bounds", bounds) && (v.layout_size() == 0 || integer("size", v.layout_size())) &&
                  (bound.empty() || text("bind", bound)) &&
                  (v.layout_weight() == 0 || integer("weight", v.layout_weight())) &&
                  (v.visible() || flag("visible", false)) && flag("shadow", v.has_shadow()) &&
                  (v.tooltip().empty() || text("tooltip", v.tooltip())) &&
                  (v.help_context() == 0 || integer("help", v.help_context())) &&
                  (v.anchors() == (anchor::left | anchor::top) ||
                   texts("anchors", reloco::span<const string_view>(anchors).first(n))) &&
                  save_theme(v);
  return ok ? result<void>{} : result<void>(reloco::unexpected(code_));
}

MICROVIEW_INLINE result<void> view_writer::save_theme(const view &v) noexcept {
  const reloco::optional<const theme &> own = v.own_theme();
  if (!own) {
    return {};
  }
  for (const theme_name &t : options_.themes) {
    if (t.colors.as_ptr() == own.as_ptr()) {
      return text("theme", t.name);
    }
  }
  for (const named_theme &t : builtin_themes) {
    if (t.colors == *own) { // by value: a program and a shared microview each have their own builtin_themes
      return text("theme", t.name);
    }
  }
  // Another: the styles it changes from the base, which a load starts from.
  const theme &base = options_.base_theme.value_or(default_theme);
  const result<reloco::json> mine = detail::view_json::theme_as_json(*own, allocator());
  const result<reloco::json> theirs = detail::view_json::theme_as_json(base, allocator());
  if (!mine || !theirs) {
    return fail("theme", error::allocation_failed);
  }
  reloco::json changed = reloco::json::object(allocator());
  for (const auto &item : mine->items()) {
    const result<const reloco::json &> was = theirs->try_at(item.key());
    if (was && *was == item.value()) {
      continue;
    }
    result<reloco::json> copy = item.value().try_clone(allocator());
    if (!copy || !changed.try_set(item.key(), std::move(*copy))) {
      return fail("theme", error::allocation_failed);
    }
  }
  if (!object().try_set("theme", std::move(changed))) {
    return fail("theme", error::allocation_failed);
  }
  return {};
}

MICROVIEW_INLINE result<const view_type &> view_writer::save_node(const view &v) noexcept {
  // A view the set made keeps the name it was made by; another is saved by the type that makes its class.
  const reloco::optional<std::size_t> at = set_.views_.index_of(v);
  reloco::optional<const view_type &> type{};
  string_view name{};
  string_view id{};
  if (at) {
    const view_set::entry &e = set_.entries_[*at];
    if (e.type_name.empty()) {
      return fail({}, "a view a type made besides its own: the type makes it again");
    }
    type = detail::view_json::find_type(options_, e.type_name);
    name = e.type_name;
    id = e.id;
  } else {
    type = detail::view_json::find_type_of(options_, v.type());
    if (!type) {
      return fail({}, "a view of a class no view type makes (MICROVIEW_OBJECT, view_type_registration)");
    }
    name = type->name;
  }
  if (!type || (type->type && type->type != v.type())) {
    return fail("type", "no type of the name it was made by makes it now");
  }
  if (!text("type", name) || (!id.empty() && !text("id", id)) || !save_common(v)) {
    return reloco::unexpected(code_);
  }
  if (type->save != nullptr) {
    if (const result<void> r = type->save(*this, v); !r) {
      return reloco::unexpected(failed_ ? code_ : r.error());
    }
  }
  return *type;
}

MICROVIEW_INLINE result<void> view_writer::run(const view &root, reloco::json &doc) noexcept {
  struct frame {
    reloco::value_ptr<reloco::json> list{}; // its "children"
    std::size_t base{0};                    // where its children start in `kids`
    std::size_t count{0};
    std::size_t next{0};
  };
  reloco::vector<frame> frames(set_.alloc_);
  reloco::vector<reloco::optional<const view &>> kids(set_.alloc_);
  if (!push(reloco::ptr::from_mut(doc), {}, 0, false)) {
    return reloco::unexpected(code_);
  }
  // Each view: its object, then its children's (depth first, without recursion).
  reloco::optional<const view &> v = root;
  while (true) {
    const result<const view_type &> type = save_node(*v);
    if (!type) {
      return reloco::unexpected(type.error());
    }
    bool opened = false;
    if (type->adopt != nullptr) {
      const reloco::optional<const group &> g = v->as_group();
      if (!g) {
        return fail({}, "a type that takes views made a view that is not a group");
      }
      const std::size_t base = kids.size();
      bool ok = true;
      g->for_each([&kids, &ok](const view &child) noexcept { ok = ok && kids.try_push_back(child); });
      if (!ok) {
        return fail("children", error::allocation_failed);
      }
      if (kids.size() > base) {
        const result<reloco::json &> list = object().try_set("children", reloco::json::array(allocator()));
        if (!list || !frames.try_push_back(frame{reloco::ptr::from_mut(list.value()), base, kids.size() - base, 0})) {
          return fail("children", error::allocation_failed);
        }
        opened = true;
      }
    }
    if (!opened) {
      leave();
    }
    // The next view to save: the next child of the innermost container with children left.
    v = reloco::nullopt;
    while (!frames.empty() && !v) {
      frame &f = frames.back();
      if (f.next == f.count) {
        kids.truncate(f.base);
        (void)frames.try_pop_back();
        leave();
        continue;
      }
      const std::size_t i = f.next++;
      // the frames nest as the scopes do: an array grows only once the scopes of its items are left.
      result<reloco::json &> item = reloco::unexpected(error::allocation_failed);
      RELOCO_UNSAFE("an array grows only once the scopes inside its items are left, so f.list is live and no scope "
                    "refers into it") {
        item = f.list->try_push_back(reloco::json::object(f.list->get_allocator()));
      }
      if (!item || !push(reloco::ptr::from_mut(*item), "children", i, true)) {
        return fail("children", error::allocation_failed);
      }
      v = kids[f.base + i];
    }
    if (!v) {
      return {};
    }
  }
}

MICROVIEW_INLINE result<reloco::json> view_set::save(const view &root, view_load_error &error,
                                                     const view_load_options &options) const noexcept {
  error.where.clear();
  error.message.clear();
  reloco::json doc = reloco::json::object(alloc_); // first: the writer keeps its address until it is gone
  {
    view_writer w(*this, error, options);
    if (const result<void> r = w.run(root, doc); !r) {
      return reloco::unexpected(w.failed_ ? w.code_ : r.error());
    }
  }
  return doc;
}

} // namespace microview
