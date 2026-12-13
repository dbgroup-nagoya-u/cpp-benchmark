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
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <thread>
#include <vector>

// external libraries
#include <gtest/gtest.h>

// our libraries
#include <dbgroup/constants.hpp>
#include <dbgroup/thread/affinity.hpp>
#include <dbgroup/thread/id_manager.hpp>

// local sources
#include "dbgroup/benchmark/utility.hpp"

namespace dbgroup::benchmark::test
{
/*############################################################################*
 * Global constants
 *############################################################################*/

using ::dbgroup::thread::AffinityPolicy;
using ::dbgroup::thread::IDManager;

/// @brief The name of a flag for testing.
constexpr auto kFlagName = "test";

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

TEST(ValidatorTest, ValidateStr2UIntAcceptsUnsignedIntegers)
{
  EXPECT_TRUE(ValidateStr2UInt(kFlagName, ""));
  EXPECT_TRUE(ValidateStr2UInt(kFlagName, "0"));
  EXPECT_TRUE(ValidateStr2UInt(kFlagName, "42"));
  EXPECT_TRUE(ValidateStr2UInt(kFlagName, std::to_string(std::numeric_limits<size_t>::max())));
}

TEST(ValidatorTest, ValidateStr2UIntRejectsInvalidStrings)
{
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "abc"));
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "-1"));
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "+1"));
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "12abc"));
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "1e3"));
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, " 7"));
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "7 "));
}

TEST(ValidatorTest, ValidateStr2UIntRejectsOutOfRangeValues)
{
  // the maximum value of 64-bit integers plus one
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "18446744073709551616"));
  EXPECT_FALSE(ValidateStr2UInt(kFlagName, "99999999999999999999999"));
}

TEST(ValidatorTest, GenerateRandomSeedGivesDifferentSeeds)
{
  // all the seeds are equal only with a negligible probability
  constexpr size_t kTrialNum = 4;
  const auto first = GenerateRandomSeed();
  auto all_equal = true;
  for (size_t i = 1; i < kTrialNum; ++i) {
    all_equal &= GenerateRandomSeed() == first;
  }
  EXPECT_FALSE(all_equal);
}

TEST(ValidatorTest, GetDefaultThreadNumGivesHalfOfLogicalCores)
{
  const size_t expected = std::max<size_t>(std::thread::hardware_concurrency() / 2, 1);
  EXPECT_EQ(GetDefaultThreadNum(), expected);
}

TEST(ValidatorTest, ReserveThreadIDsExtendsMaxThreadNumWithSpares)
{
  constexpr size_t kInitMax = 16;
  constexpr size_t kThreadNum = 100;
  IDManager::SetMaxThreadNum(kInitMax);

  EXPECT_TRUE(ReserveThreadIDs(kThreadNum));
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kThreadNum + kSpareThreadNum);

  // the maximum is never shrunk
  EXPECT_TRUE(ReserveThreadIDs(1));
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kThreadNum + kSpareThreadNum);

  IDManager::SetMaxThreadNum(kDefaultMaxThreadNum);
}

TEST(ValidatorTest, ReserveThreadIDsRejectsNumbersExceedingCapacity)
{
  constexpr size_t kMaxNum = kMaxThreadCapacity - kSpareThreadNum;
  IDManager::SetMaxThreadNum(kDefaultMaxThreadNum);

  EXPECT_FALSE(ReserveThreadIDs(kMaxNum + 1));
  EXPECT_FALSE(ReserveThreadIDs(std::numeric_limits<size_t>::max()));
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kDefaultMaxThreadNum);

  EXPECT_TRUE(ReserveThreadIDs(kMaxNum));
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kMaxThreadCapacity);

  IDManager::SetMaxThreadNum(kDefaultMaxThreadNum);
}

TEST(ValidatorTest, ParseRandomSeedConvertsGivenSeeds)
{
  constexpr auto kMax = std::numeric_limits<size_t>::max();
  EXPECT_EQ(ParseRandomSeed("0"), 0);
  EXPECT_EQ(ParseRandomSeed("42"), 42);
  EXPECT_EQ(ParseRandomSeed(std::to_string(kMax)), kMax);
}

TEST(ValidatorTest, ParseRandomSeedGeneratesSeedsForEmptyStrings)
{
  EXPECT_TRUE(ParseRandomSeed(""));
}

TEST(ValidatorTest, ParseRandomSeedRejectsInvalidStrings)
{
  EXPECT_FALSE(ParseRandomSeed("abc"));
  EXPECT_FALSE(ParseRandomSeed("-1"));
  EXPECT_FALSE(ParseRandomSeed("12abc"));
  EXPECT_FALSE(ParseRandomSeed(" 7"));
  EXPECT_FALSE(ParseRandomSeed("18446744073709551616"));
}

TEST(ValidatorTest, ValidateRandomSeedChecksSeeds)
{
  EXPECT_TRUE(ValidateRandomSeed(kFlagName, ""));
  EXPECT_TRUE(ValidateRandomSeed(kFlagName, "42"));
  EXPECT_FALSE(ValidateRandomSeed(kFlagName, "-1"));
  EXPECT_FALSE(ValidateRandomSeed(kFlagName, "18446744073709551616"));
}

TEST(ValidatorTest, ParseStr2UIntConvertsOnlyDecimalDigits)
{
  EXPECT_EQ(ParseStr2UInt("0"), 0);
  EXPECT_EQ(ParseStr2UInt("42"), 42);
  EXPECT_FALSE(ParseStr2UInt(""));
  EXPECT_FALSE(ParseStr2UInt("-1"));
  EXPECT_FALSE(ParseStr2UInt("12abc"));
  EXPECT_FALSE(ParseStr2UInt("18446744073709551616"));
}

TEST(ValidatorTest, ParseNumberConvertsWholeStrings)
{
  EXPECT_EQ(ParseNumber<int>("-3"), -3);
  EXPECT_EQ(ParseNumber<size_t>("42"), 42);
  EXPECT_EQ(ParseNumber<double>("0.25"), 0.25);
  EXPECT_EQ(ParseNumber<double>("1e3"), 1000.0);
  EXPECT_FALSE(ParseNumber<int>(""));
  EXPECT_FALSE(ParseNumber<int>("+1"));
  EXPECT_FALSE(ParseNumber<int>("1.5"));
  EXPECT_FALSE(ParseNumber<double>("0.5x"));
  EXPECT_FALSE(ParseNumber<double>(" 0.5"));
  EXPECT_FALSE(ParseNumber<uint8_t>("256"));
}

TEST(ValidatorTest, ParsePositiveValueAcceptsOnlyPositiveValues)
{
  EXPECT_EQ(ParsePositiveValue<size_t>("1"), 1);
  EXPECT_EQ(ParsePositiveValue<double>("0.5"), 0.5);
  EXPECT_FALSE(ParsePositiveValue<size_t>("0"));
  EXPECT_FALSE(ParsePositiveValue<size_t>("-1"));
  EXPECT_FALSE(ParsePositiveValue<int>("-1"));
  EXPECT_FALSE(ParsePositiveValue<double>("0"));
  EXPECT_FALSE(ParsePositiveValue<double>("-0.5"));
  EXPECT_FALSE(ParsePositiveValue<double>("nan"));
}

TEST(ValidatorTest, ParseSkewParameterAcceptsNonNegativeValues)
{
  EXPECT_EQ(ParseSkewParameter("0"), 0.0);
  EXPECT_EQ(ParseSkewParameter("0.99"), 0.99);
  EXPECT_EQ(ParseSkewParameter("1.5"), 1.5);
  EXPECT_FALSE(ParseSkewParameter("-0.1"));
  EXPECT_FALSE(ParseSkewParameter("nan"));
  EXPECT_FALSE(ParseSkewParameter("abc"));
}

TEST(ValidatorTest, ParseProbabilityAcceptsValuesInUnitInterval)
{
  EXPECT_EQ(ParseProbability("0"), 0.0);
  EXPECT_EQ(ParseProbability("0.5"), 0.5);
  EXPECT_EQ(ParseProbability("1"), 1.0);
  EXPECT_FALSE(ParseProbability("-0.1"));
  EXPECT_FALSE(ParseProbability("1.01"));
  EXPECT_FALSE(ParseProbability("nan"));
  EXPECT_FALSE(ParseProbability(""));
}

TEST(ValidatorTest, ParseTargetLatencyConvertsCommaSeparatedLists)
{
  using Percentiles = std::vector<double>;
  EXPECT_EQ(ParseTargetLatency("0.5"), Percentiles{0.5});
  EXPECT_EQ(ParseTargetLatency("0.5,0.99"), (Percentiles{0.5, 0.99}));
  EXPECT_EQ(ParseTargetLatency("0.99,0,1"), (Percentiles{0.99, 0.0, 1.0}));
}

TEST(ValidatorTest, ParseTargetLatencyUsesDefaultsForEmptyStrings)
{
  const std::vector<double> expected{kDefaultTargetLatency.begin(), kDefaultTargetLatency.end()};
  EXPECT_EQ(ParseTargetLatency(""), expected);
}

TEST(ValidatorTest, ParseTargetLatencyRejectsInvalidLists)
{
  EXPECT_FALSE(ParseTargetLatency(","));
  EXPECT_FALSE(ParseTargetLatency("0.5,"));
  EXPECT_FALSE(ParseTargetLatency(",0.5"));
  EXPECT_FALSE(ParseTargetLatency("0.5,,0.99"));
  EXPECT_FALSE(ParseTargetLatency("0.5, 0.99"));
  EXPECT_FALSE(ParseTargetLatency("0.5,1.5"));
  EXPECT_FALSE(ParseTargetLatency("0.5;0.99"));
}

TEST(ValidatorTest, ValidateTargetLatencyChecksLists)
{
  EXPECT_TRUE(ValidateTargetLatency(kFlagName, ""));
  EXPECT_TRUE(ValidateTargetLatency(kFlagName, "0.5,0.99"));
  EXPECT_FALSE(ValidateTargetLatency(kFlagName, "0.5,"));
  EXPECT_FALSE(ValidateTargetLatency(kFlagName, "-0.5"));
}

TEST(ValidatorTest, ParseThreadNumConvertsGivenNumbers)
{
  EXPECT_EQ(ParseThreadNum("1"), 1);
  EXPECT_EQ(ParseThreadNum("128"), 128);
}

TEST(ValidatorTest, ParseThreadNumUsesHalfOfLogicalCoresForEmptyStrings)
{
  EXPECT_EQ(ParseThreadNum(""), GetDefaultThreadNum());
}

TEST(ValidatorTest, ParseThreadNumExtendsMaxThreadNumWithSpares)
{
  constexpr size_t kInitMax = 16;
  constexpr size_t kThreadNum = 100;
  IDManager::SetMaxThreadNum(kInitMax);

  EXPECT_EQ(ParseThreadNum(std::to_string(kThreadNum)), kThreadNum);
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kThreadNum + kSpareThreadNum);

  // the maximum is never shrunk
  EXPECT_EQ(ParseThreadNum("1"), 1);
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kThreadNum + kSpareThreadNum);

  // an empty string does not change the maximum
  EXPECT_TRUE(ParseThreadNum(""));
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kThreadNum + kSpareThreadNum);

  IDManager::SetMaxThreadNum(kDefaultMaxThreadNum);
}

TEST(ValidatorTest, ParseThreadNumRejectsNumbersExceedingCapacity)
{
  constexpr size_t kMaxNum = kMaxThreadCapacity - kSpareThreadNum;
  IDManager::SetMaxThreadNum(kDefaultMaxThreadNum);

  EXPECT_FALSE(ParseThreadNum(std::to_string(kMaxNum + 1)));
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kDefaultMaxThreadNum);

  EXPECT_EQ(ParseThreadNum(std::to_string(kMaxNum)), kMaxNum);
  EXPECT_EQ(IDManager::GetMaxThreadNum(), kMaxThreadCapacity);

  IDManager::SetMaxThreadNum(kDefaultMaxThreadNum);
}

TEST(ValidatorTest, ParseThreadNumRejectsInvalidStrings)
{
  EXPECT_FALSE(ParseThreadNum("0"));
  EXPECT_FALSE(ParseThreadNum("-1"));
  EXPECT_FALSE(ParseThreadNum("4 "));
  EXPECT_FALSE(ParseThreadNum("18446744073709551616"));
}

TEST(ValidatorTest, ValidateThreadNumStrChecksNumbers)
{
  EXPECT_TRUE(ValidateThreadNumStr(kFlagName, ""));
  EXPECT_TRUE(ValidateThreadNumStr(kFlagName, "8"));
  EXPECT_FALSE(ValidateThreadNumStr(kFlagName, "0"));
  EXPECT_FALSE(ValidateThreadNumStr(kFlagName, "abc"));
}

}  // namespace dbgroup::benchmark::test
