// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

// A log that `&self` listeners append to (Rust: a `RefCell<String>`), compared as text.

#include <reloco/cell.hpp>

#include <ostream>
#include <string>
#include <string_view>

namespace microview_test {

class text_log {
public:
  void operator+=(std::string_view s) const {
    const auto text = text_.borrow_mut();
    text->append(s);
  }
  void clear() const {
    const auto text = text_.borrow_mut();
    text->clear();
  }
  [[nodiscard]] std::string str() const {
    const auto text = text_.borrow();
    return *text;
  }
  friend bool operator==(const text_log &log, std::string_view s) { return log.str() == s; }
  friend void PrintTo(const text_log &log, std::ostream *out) {
    RELOCO_UNSAFE("GoogleTest passes the stream it prints to") { *out << '"' << log.str() << '"'; }
  }

private:
  reloco::ref_cell<std::string> text_{};
};

} // namespace microview_test
