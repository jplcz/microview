// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file validator.hpp
 * @brief Validators: what an input line accepts while typing, and whether its text is complete.
 *
 * @code
 * microview::range_validator age(0, 150);
 * microview::input_line field({10, 2, 6, 1}, storage);
 * field.set_validator(age); // digits only; a dialog will not end with `ok` until the value is in range
 * @endcode
 */

#include "../event.hpp"
#include "../object.hpp"

#include <reloco/expected.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief Decides what text an input line may hold. Validators are stateless and may be shared by many lines. */
class MICROVIEW_API validator : public object {
public:
  MICROVIEW_ABSTRACT(validator, object);
  /** @brief Whether @p candidate, the text after an edit, may stand while typing; a refused edit does not happen. */
  [[nodiscard]] virtual bool accepts(string_view candidate) const noexcept;
  /** @brief Whether @p text is complete and correct, asked before a dialog ends with `ok`; `invalid_argument` if not.
   */
  [[nodiscard]] virtual result<void> check(string_view text) const noexcept;
  /** @brief A character the line adds by itself once the text is @p offset bytes long (0: none), as a picture's `-`. */
  [[nodiscard]] virtual char next_literal(std::size_t offset) const noexcept;

protected:
  validator() noexcept = default;
  validator(const validator &) = default;
  validator &operator=(const validator &) = default;
  validator(validator &&) = default;
  validator &operator=(validator &&) = default;
  ~validator() = default;
};

/** @brief Accepts only the characters in a set, as `"0123456789abcdefABCDEF"` for a hexadecimal field. */
class RELOCO_POINTER MICROVIEW_API filter_validator final : public validator {
public:
  /** @brief @p allowed (ASCII) must outlive the validator. */
  explicit filter_validator(string_view allowed RELOCO_LIFETIMEBOUND) noexcept : allowed_(allowed) {}

  MICROVIEW_OBJECT(filter_validator, validator);
  [[nodiscard]] string_view allowed() const noexcept { return allowed_; }

  [[nodiscard]] bool accepts(string_view candidate) const noexcept override;

private:
  string_view allowed_;
};

/** @brief A whole number between two bounds: digits (and a leading `-` when the minimum is negative) while typing. */
class RELOCO_COPYABLE MICROVIEW_API range_validator final : public validator {
public:
  range_validator(std::int64_t minimum, std::int64_t maximum) noexcept : min_(minimum), max_(maximum) {}

  MICROVIEW_OBJECT(range_validator, validator);
  [[nodiscard]] std::int64_t minimum() const noexcept { return min_; }
  [[nodiscard]] std::int64_t maximum() const noexcept { return max_; }

  [[nodiscard]] bool accepts(string_view candidate) const noexcept override;

  [[nodiscard]] result<void> check(string_view text) const noexcept override;

  /** @brief @p text as a number; empty when it is not a whole number that fits. */
  [[nodiscard]] static reloco::optional<std::int64_t> parse(string_view text) noexcept;

private:
  std::int64_t min_{0};
  std::int64_t max_{0};
};

/**
 * @brief Text that follows a picture: `#` a digit, `@` a letter, `?` any character, anything else itself (as the
 * `-` in `"##-###"`). Typing may stop anywhere; `check` wants the whole picture.
 */
class RELOCO_POINTER MICROVIEW_API picture_validator final : public validator {
public:
  /** @brief @p picture (ASCII) must outlive the validator. */
  explicit picture_validator(string_view picture RELOCO_LIFETIMEBOUND) noexcept : picture_(picture) {}

  MICROVIEW_OBJECT(picture_validator, validator);
  [[nodiscard]] string_view picture() const noexcept { return picture_; }

  [[nodiscard]] bool accepts(string_view candidate) const noexcept override;

  [[nodiscard]] result<void> check(string_view text) const noexcept override;

  /** @brief The literal the picture wants at @p offset, or 0 when it wants a typed character there. */
  [[nodiscard]] char next_literal(std::size_t offset) const noexcept override;

private:
  [[nodiscard]] static bool fits(char p, char ch) noexcept;

  string_view picture_;
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::filter_validator, "microview::filter_validator");
RELOCO_TYPE_ID_NAME(microview::range_validator, "microview::range_validator");
RELOCO_TYPE_ID_NAME(microview::picture_validator, "microview::picture_validator");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "validator.ipp"
#endif
