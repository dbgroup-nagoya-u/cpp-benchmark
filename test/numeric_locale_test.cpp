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

// the corresponding header
#include "dbgroup/benchmark/component/numeric_locale.hpp"

// C++ standard libraries
#include <clocale>
#include <string>

// external libraries
#include <gtest/gtest.h>

namespace dbgroup::benchmark::component::test
{
/*############################################################################*
 * Global utilities
 *############################################################################*/

/**
 * @return The current numeric locale.
 */
auto
CurrentLocale()  //
    -> std::string
{
  return setlocale(LC_NUMERIC, nullptr);  // NOLINT(concurrency-mt-unsafe)
}

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TEST(NumericLocaleTest, LocaleIsSwitchedAndRestoredIfEnabled)
{
  const auto orig = CurrentLocale();
  {
    const NumericLocale locale{true};
    if (CurrentLocale() == orig) {
      GTEST_SKIP() << "en_US.UTF-8 is not available.";
    }
    EXPECT_EQ(CurrentLocale(), "en_US.UTF-8");
  }
  EXPECT_EQ(CurrentLocale(), orig);
}

TEST(NumericLocaleTest, LocaleIsNotSwitchedIfDisabled)
{
  const auto orig = CurrentLocale();
  {
    const NumericLocale locale{false};
    EXPECT_EQ(CurrentLocale(), orig);
  }
  EXPECT_EQ(CurrentLocale(), orig);
}

}  // namespace dbgroup::benchmark::component::test
