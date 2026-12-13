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
#include "dbgroup/benchmark/validator.hpp"

// C++ standard libraries
#include <string>

// external libraries
#include <gtest/gtest.h>

// our libraries
#include <dbgroup/thread/affinity.hpp>

namespace dbgroup::benchmark::test
{
/*############################################################################*
 * Global constants
 *############################################################################*/

using ::dbgroup::thread::AffinityPolicy;

/// @brief The name of a flag for testing.
constexpr auto kFlagName = "affinity";

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TEST(ValidatorTest, ParseAffinityPolicyAcceptsPolicyNames)
{
  for (const auto policy :
       {AffinityPolicy::kNone, AffinityPolicy::kCompact, AffinityPolicy::kScatter}) {
    EXPECT_EQ(ParseAffinityPolicy(::dbgroup::thread::ToString(policy)), policy);
  }
  EXPECT_EQ(ParseAffinityPolicy("none"), AffinityPolicy::kNone);
  EXPECT_EQ(ParseAffinityPolicy("compact"), AffinityPolicy::kCompact);
  EXPECT_EQ(ParseAffinityPolicy("scatter"), AffinityPolicy::kScatter);
}

TEST(ValidatorTest, ParseAffinityPolicyRejectsUnknownNames)
{
  EXPECT_FALSE(ParseAffinityPolicy(""));
  EXPECT_FALSE(ParseAffinityPolicy("Compact"));
  EXPECT_FALSE(ParseAffinityPolicy("kCompact"));
  EXPECT_FALSE(ParseAffinityPolicy("compact "));
}

TEST(ValidatorTest, ValidateAffinityPolicyChecksNames)
{
  EXPECT_TRUE(ValidateAffinityPolicy(kFlagName, std::string{"none"}));
  EXPECT_TRUE(ValidateAffinityPolicy(kFlagName, std::string{"compact"}));
  EXPECT_TRUE(ValidateAffinityPolicy(kFlagName, std::string{"scatter"}));
  EXPECT_FALSE(ValidateAffinityPolicy(kFlagName, std::string{"foo"}));
}

}  // namespace dbgroup::benchmark::test
