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
#include <locale>
#include <string>

namespace dbgroup::benchmark::component
{
/*############################################################################*
 * Numeric formats for outputs in text
 *############################################################################*/

/**
 * @brief A numeric facet to separate every three digits by commas.
 *
 * This facet only changes thousands separators, so the other formats (e.g.,
 * the decimal point) follow the classic "C" locale.
 */
class ThousandsSeparator : public std::numpunct<char>
{
 protected:
  /*##########################################################################*
   * Internal utilities
   *##########################################################################*/

  /**
   * @return A comma as thousands separators.
   */
  [[nodiscard]]
  auto
  do_thousands_sep() const  //
      -> char override
  {
    return ',';
  }

  /**
   * @return Groups of three digits.
   */
  [[nodiscard]]
  auto
  do_grouping() const  //
      -> std::string override
  {
    return "\3";
  }
};

/**
 * @return A locale to use thousands separators in `std::format` with the `L`
 * option (e.g., `{:L}` formats `1234567` as `1,234,567`).
 * @note Unlike `setlocale`, this locale does not depend on locales installed
 * in the system and does not change the global locale.
 */
inline auto
GetNumericLocale()  //
    -> const std::locale&
{
  // a locale takes the ownership of the facet
  static const std::locale loc{
      std::locale::classic(), new ThousandsSeparator{},  // NOLINT(cppcoreguidelines-owning-memory)
  };
  return loc;
}

}  // namespace dbgroup::benchmark::component

#endif  // DBGROUP_BENCHMARK_COMPONENT_NUMERIC_LOCALE_HPP_
