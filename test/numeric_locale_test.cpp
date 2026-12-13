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
#include <cstdint>
#include <format>
#include <locale>

// external libraries
#include <gtest/gtest.h>

namespace dbgroup::benchmark::component::test
{
/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TEST(NumericLocaleTest, IntegersAreSeparatedByCommas)
{
  const auto& loc = GetNumericLocale();
  EXPECT_EQ(std::format(loc, "{:L}", 0), "0");
  EXPECT_EQ(std::format(loc, "{:L}", 999), "999");
  EXPECT_EQ(std::format(loc, "{:L}", 1000), "1,000");
  EXPECT_EQ(std::format(loc, "{:L}", uint64_t{1234567}), "1,234,567");
  EXPECT_EQ(std::format(loc, "{:L}", -1234567), "-1,234,567");
  EXPECT_EQ(std::format(loc, "{:12L}", 1234567), "   1,234,567");
}

TEST(NumericLocaleTest, FloatsUseCommasOnlyInIntegerParts)
{
  const auto& loc = GetNumericLocale();
  EXPECT_EQ(std::format(loc, "{:.2Lf}", 1234567.891), "1,234,567.89");
  EXPECT_EQ(std::format(loc, "{:.2Lf}", 0.5), "0.50");
  EXPECT_EQ(std::format(loc, "{:14.2Lf}", 1234.5), "      1,234.50");
}

TEST(NumericLocaleTest, FormatsWithoutLOptionAreNotChanged)
{
  const auto& loc = GetNumericLocale();
  EXPECT_EQ(std::format(loc, "{}", 1234567), "1234567");
  EXPECT_EQ(std::format(loc, "{:f}", 1234.5), "1234.500000");
  EXPECT_EQ(std::format(loc, "{:g}", 0.0001), "0.0001");
}

TEST(NumericLocaleTest, GlobalLocaleIsNotChanged)
{
  const auto orig = std::locale{}.name();
  [[maybe_unused]] const auto& loc = GetNumericLocale();
  EXPECT_EQ(std::locale{}.name(), orig);
  EXPECT_EQ(std::format("{:L}", 1234567), "1234567");
}

}  // namespace dbgroup::benchmark::component::test
