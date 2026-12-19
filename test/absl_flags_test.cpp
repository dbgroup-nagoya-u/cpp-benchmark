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
#include "dbgroup/benchmark/absl_flags.hpp"

// C++ standard libraries
#include <chrono>
#include <cstdlib>
#include <memory>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// external libraries
#include <absl/flags/commandlineflag.h>  // NOLINT(llvm-include-order): clang-format sorts gtest last
#include <absl/flags/flag.h>
#include <absl/flags/reflection.h>
#include <absl/flags/usage_config.h>
#include <gtest/gtest.h>

// our libraries
#include <dbgroup/constants.hpp>
#include <dbgroup/thread/affinity.hpp>
#include <dbgroup/thread/id_manager.hpp>

// local sources
#include "constants.hpp"
#include "dbgroup/benchmark/benchmarker.hpp"
#include "dbgroup/benchmark/utility.hpp"
#include "dbgroup/benchmark/validator.hpp"
#include "operation_engine.hpp"
#include "target.hpp"

namespace dbgroup::benchmark::flags::test
{
/*############################################################################*
 * Global constants
 *############################################################################*/

using ::dbgroup::thread::AffinityPolicy;

/*############################################################################*
 * Utility functions
 *############################################################################*/

/**
 * @param name The name of a registered flag.
 * @param value A string to be parsed.
 * @retval true if the flag accepts the string.
 * @retval false otherwise.
 */
auto
ParseFlag(  //
    const std::string_view name,
    const std::string_view value)  //
    -> bool
{
  if (auto* flag = absl::FindCommandLineFlag(name); flag) {
    std::string error{};
    return flag->ParseFrom(value, &error);
  }
  throw std::invalid_argument{"The flag is not registered."};
}

/*############################################################################*
 * Fixture class definition
 *############################################################################*/

class AbslFlagsFixture : public ::testing::Test
{
 protected:
  /*##########################################################################*
   * Setup/Teardown
   *##########################################################################*/

  void
  SetUp() override
  {
    saver_ = std::make_unique<absl::FlagSaver>();
  }

  void
  TearDown() override
  {
    saver_.reset();  // restore the flags modified in a test
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief Saved values of flags.
  std::unique_ptr<absl::FlagSaver> saver_{};
};

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TEST_F(AbslFlagsFixture, DefaultValuesFollowBuilderDefaults)
{
  EXPECT_EQ(GetThreadNum(), GetDefaultThreadNum());
  EXPECT_EQ(GetTimeOut(), 3600);
  EXPECT_EQ(GetAffinityPolicy(), AffinityPolicy::kNone);
  EXPECT_EQ(GetTimelineInterval(), std::chrono::milliseconds{0});
  EXPECT_EQ(GetTargetLatency(),
            std::vector<double>(kDefaultTargetLatency.begin(), kDefaultTargetLatency.end()));
  EXPECT_FALSE(OutputsAsCSV());
}

TEST_F(AbslFlagsFixture, NumThreadAcceptsPositiveNumbers)
{
  EXPECT_TRUE(ParseFlag("num_thread", "4"));
  EXPECT_EQ(GetThreadNum(), 4);
  EXPECT_GE(::dbgroup::thread::IDManager::GetMaxThreadNum(), 4 + kSpareThreadNum);

  EXPECT_FALSE(ParseFlag("num_thread", "0"));
  EXPECT_FALSE(ParseFlag("num_thread", "-1"));
  EXPECT_FALSE(ParseFlag("num_thread", "4x"));
  EXPECT_FALSE(ParseFlag("num_thread", std::to_string(kMaxThreadCapacity)));
  EXPECT_EQ(GetThreadNum(), 4);
}

TEST_F(AbslFlagsFixture, GetThreadNumRejectsTooManyThreads)
{
  absl::SetFlag(&FLAGS_num_thread, ThreadNum{kMaxThreadCapacity});
  EXPECT_THROW(GetThreadNum(), std::out_of_range);
}

TEST_F(AbslFlagsFixture, TimeoutAcceptsPositiveDurations)
{
  EXPECT_TRUE(ParseFlag("timeout", "10m"));
  EXPECT_EQ(GetTimeOut(), 600);
  EXPECT_TRUE(ParseFlag("timeout", "1.5s"));
  EXPECT_EQ(GetTimeOut(), 2);  // rounded up

  EXPECT_FALSE(ParseFlag("timeout", "0s"));
  EXPECT_FALSE(ParseFlag("timeout", "-1s"));
  EXPECT_FALSE(ParseFlag("timeout", "inf"));
  EXPECT_FALSE(ParseFlag("timeout", "10"));
}

TEST_F(AbslFlagsFixture, SeedAcceptsUnsignedIntegers)
{
  EXPECT_TRUE(ParseFlag("seed", "42"));
  EXPECT_EQ(GetRandomSeed(), 42);

  EXPECT_FALSE(ParseFlag("seed", "-1"));
  EXPECT_FALSE(ParseFlag("seed", "1e3"));
  EXPECT_FALSE(ParseFlag("seed", "18446744073709551616"));
}

TEST_F(AbslFlagsFixture, SeedIsGeneratedOnceIfNotSpecified)
{
  EXPECT_TRUE(ParseFlag("seed", ""));
  EXPECT_EQ(GetRandomSeed(), GetRandomSeed());
}

TEST_F(AbslFlagsFixture, AffinityAcceptsPolicyNames)
{
  EXPECT_TRUE(ParseFlag("affinity", "scatter"));
  EXPECT_EQ(GetAffinityPolicy(), AffinityPolicy::kScatter);
  EXPECT_TRUE(ParseFlag("affinity", "compact"));
  EXPECT_EQ(GetAffinityPolicy(), AffinityPolicy::kCompact);

  EXPECT_FALSE(ParseFlag("affinity", "Compact"));
  EXPECT_FALSE(ParseFlag("affinity", ""));
}

TEST_F(AbslFlagsFixture, TimelineIntervalAcceptsZeroOrMilliseconds)
{
  EXPECT_TRUE(ParseFlag("timeline_interval", "100ms"));
  EXPECT_EQ(GetTimelineInterval(), std::chrono::milliseconds{100});
  EXPECT_TRUE(ParseFlag("timeline_interval", "1.9ms"));
  EXPECT_EQ(GetTimelineInterval(), std::chrono::milliseconds{1});  // truncated
  EXPECT_TRUE(ParseFlag("timeline_interval", "0"));
  EXPECT_EQ(GetTimelineInterval(), std::chrono::milliseconds{0});

  EXPECT_FALSE(ParseFlag("timeline_interval", "500us"));
  EXPECT_FALSE(ParseFlag("timeline_interval", "-1s"));
  EXPECT_FALSE(ParseFlag("timeline_interval", "inf"));
}

TEST_F(AbslFlagsFixture, TargetLatencyAcceptsPercentileLists)
{
  EXPECT_TRUE(ParseFlag("target_latency", "0.5,0.99"));
  EXPECT_EQ(GetTargetLatency(), (std::vector<double>{0.5, 0.99}));

  EXPECT_FALSE(ParseFlag("target_latency", "0.5,"));
  EXPECT_FALSE(ParseFlag("target_latency", "1.5"));
}

TEST_F(AbslFlagsFixture, CsvAcceptsBooleans)
{
  EXPECT_TRUE(ParseFlag("csv", "true"));
  EXPECT_TRUE(OutputsAsCSV());
}

TEST_F(AbslFlagsFixture, MemoryBaselineIsReadOnlyWithMemoryTimeline)
{
  EXPECT_FALSE(OutputsMemoryTimeline());
  EXPECT_FALSE(ReadMemoryBaseline());

  ASSERT_TRUE(ParseFlag("memory_timeline", "true"));
  EXPECT_TRUE(OutputsMemoryTimeline());
  EXPECT_TRUE(ReadMemoryBaseline());
}

TEST_F(AbslFlagsFixture, ValidateFlagsAcceptsMemoryTimelineWithIntervals)
{
  ValidateFlags();  // the defaults are valid

  ASSERT_TRUE(ParseFlag("memory_timeline", "true"));
  ASSERT_TRUE(ParseFlag("timeline_interval", "100ms"));
  ValidateFlags();
}

TEST_F(AbslFlagsFixture, ValidateFlagsRejectsMemoryTimelineWithoutIntervals)
{
  ASSERT_TRUE(ParseFlag("memory_timeline", "true"));
  EXPECT_EXIT(ValidateFlags(), ::testing::ExitedWithCode(EXIT_FAILURE),
              "--memory_timeline requires a positive --timeline_interval");
}

TEST_F(AbslFlagsFixture, UnparsedValuesCanBeParsedAgain)
{
  for (const auto* name : {"num_thread", "timeout", "seed", "affinity", "timeline_interval",
                           "target_latency", "csv", "memory_timeline"}) {
    const auto* flag = absl::FindCommandLineFlag(name);
    ASSERT_TRUE(flag) << name;
    EXPECT_TRUE(ParseFlag(name, flag->DefaultValue())) << name << ": " << flag->DefaultValue();
  }
  EXPECT_TRUE(ParseFlag("target_latency", "0.0001,0.9999"));
  EXPECT_EQ(absl::FindCommandLineFlag("target_latency")->CurrentValue(), "0.0001,0.9999");
}

TEST_F(AbslFlagsFixture, AddFlagsToHelpShowsLibraryFlags)
{
  const auto filename = absl::FindCommandLineFlag("num_thread")->Filename();
  EXPECT_FALSE(absl::flags_internal::GetUsageConfig().contains_help_flags(filename));

  AddFlagsToHelp();
  const auto config = absl::flags_internal::GetUsageConfig();
  EXPECT_TRUE(config.contains_help_flags(filename));
  EXPECT_TRUE(config.contains_helpshort_flags(filename));
  EXPECT_FALSE(config.contains_help_flags("other.cpp"));
}

TEST_F(AbslFlagsFixture, ApplyFlagsConfiguresBuilders)
{
  using Target = ::dbgroup::example::Target<std::shared_mutex>;
  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker_t = Benchmarker<Target, OperationEngine>;

  ASSERT_TRUE(ParseFlag("num_thread", "2"));
  ASSERT_TRUE(ParseFlag("seed", "0"));
  ASSERT_TRUE(ParseFlag("csv", "true"));

  Target target{};
  OperationEngine op_engine{};
  typename Benchmarker_t::Builder builder{target, "Bench for testing", op_engine};
  ApplyFlags(builder);

  ::testing::internal::CaptureStdout();
  builder.Build()->Run();
  const auto& out = ::testing::internal::GetCapturedStdout();
  EXPECT_EQ(target.GetWriteNum(), 2 * (::dbgroup::example::kMaxExecNum / 2));
  EXPECT_EQ(out.find("***"), std::string::npos) << out;  // no logs in CSV format
}

TEST_F(AbslFlagsFixture, ApplyFlagsSetsMemoryBaselines)
{
  using Target = ::dbgroup::example::Target<std::shared_mutex>;
  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker_t = Benchmarker<Target, OperationEngine>;

  ASSERT_TRUE(ParseFlag("num_thread", "1"));
  ASSERT_TRUE(ParseFlag("csv", "true"));
  ASSERT_TRUE(ParseFlag("timeline_interval", "10ms"));
  ASSERT_TRUE(ParseFlag("memory_timeline", "true"));

  const auto baseline = ReadMemoryBaseline();
  Target target{};
  OperationEngine op_engine{};
  typename Benchmarker_t::Builder builder{target, "Bench for testing", op_engine};
  EXPECT_THROW(ApplyFlags(builder), std::invalid_argument);  // without a baseline
  ApplyFlags(builder, baseline);

  ::testing::internal::CaptureStdout();
  builder.Build()->Run();
  const auto& out = ::testing::internal::GetCapturedStdout();
  EXPECT_NE(out.find("MemoryTimeline,RSS,0.000,"), std::string::npos) << out;
}

}  // namespace dbgroup::benchmark::flags::test
