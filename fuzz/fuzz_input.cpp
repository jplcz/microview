// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// What a terminal sends: keys, the mouse, pasted text and its answers.
//
// Input: one byte of settings, then what the terminal sends.
// Checks beyond "no crash": a quiet period ends what was begun; every event has a sensible key; pasted text has a
// limit.

#include "fuzz_common.hpp"

#include <microview/backends/ansi_backend.hpp>

namespace {

using namespace microview;
using microview_fuzz::check;

void drain(input_queue &q) {
  event e;
  while (q.pop(e)) {
    check(e.ch <= 0x10FFFF, "a character is one of Unicode");
  }
}

void run(reloco::span<const std::byte> data) {
  microview_fuzz::input in(data);
  const unsigned how = in.byte();
  static ansi_input_decoder decoder; // goes on where the last input left it, after a flush
  input_queue q;
  decoder.flush(q);
  drain(q);
  decoder.expect_apc((how & 1U) != 0);
  if ((how & 2U) != 0) {
    decoder.expect_cursor_report();
  }
  for (const std::byte b : in.rest()) {
    decoder.feed(static_cast<char>(b), q);
    drain(q);
    if (decoder.take_paste() || decoder.take_clipboard()) {
      check(decoder.text().size() <= ansi_input_decoder::text_limit, "there is no more text than the limit");
      microview_fuzz::touch(decoder.text());
    }
    point at{};
    if (decoder.take_cursor_report(at)) {
      check(at.x >= 0 && at.y >= 0, "a cursor is on the screen");
    }
    terminal_reply reply;
    if (decoder.take_device_attributes(reply)) {
      check(reply.cell_pixels.width >= 0 && reply.cell_pixels.height >= 0, "a cell has a size");
    }
    (void)decoder.take_focus_gained();
  }
  decoder.flush(q);
  drain(q);
  check(!decoder.pending(), "a quiet period ends what was begun");
}

} // namespace

MICROVIEW_FUZZ_TARGET(run)
