/*
 * Copyright 2026 Database Group, Nagoya University
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef DBGROUP_BENCHMARK_COMPONENT_NUMERIC_LOCALE_HPP_
#define DBGROUP_BENCHMARK_COMPONENT_NUMERIC_LOCALE_HPP_

// C++ standard libraries
#include <clocale>
#include <string>

namespace dbgroup::benchmark::component
{
/**
 * @brief A class for switching the numeric locale in a scope.
 *
 * This class switches `LC_NUMERIC` to use thousands separators in `printf`
 * (e.g., `%'.2f`) and restores the original locale when destroyed. Note that
 * `setlocale` affects the whole process, so this class must be used only while
 * no other threads use locales (e.g., in outputs after measurement).
 */
class NumericLocale
{
 public:
  /*##########################################################################*
   * Public constructors and assignment operators
   *##########################################################################*/

  /**
   * @brief Switch the numeric locale if enabled.
   *
   * @param enabled A flag for switching the locale (e.g., only in text).
   */
  explicit NumericLocale(  //
      const bool enabled)
  {
    if (!enabled) return;

    // NOLINTBEGIN(concurrency-mt-unsafe,cert-err33-c)
    if (const auto* cur = setlocale(LC_NUMERIC, nullptr); cur) {
      orig_locale_ = cur;
    }
    setlocale(LC_NUMERIC, kLocale);
    // NOLINTEND(concurrency-mt-unsafe,cert-err33-c)
  }

  // forbid copying/moving
  NumericLocale(NumericLocale&&) = delete;
  NumericLocale(const NumericLocale&) = delete;
  auto operator=(NumericLocale&&) -> NumericLocale& = delete;
  auto operator=(const NumericLocale&) -> NumericLocale& = delete;

  /*##########################################################################*
   * Public destructors
   *##########################################################################*/

  /**
   * @brief Restore the original numeric locale.
   *
   */
  ~NumericLocale()
  {
    if (orig_locale_.empty()) return;

    setlocale(LC_NUMERIC, orig_locale_.c_str());  // NOLINT(concurrency-mt-unsafe,cert-err33-c)
  }

 private:
  /*##########################################################################*
   * Internal constants
   *##########################################################################*/

  /// @brief A locale with thousands separators.
  static constexpr auto* kLocale = "en_US.UTF-8";

  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief The original numeric locale (empty if not switched).
  std::string orig_locale_{};
};

}  // namespace dbgroup::benchmark::component

#endif  // DBGROUP_BENCHMARK_COMPONENT_NUMERIC_LOCALE_HPP_
