/*
 * Copyright 2021 Database Group, Nagoya University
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
#include "dbgroup/benchmark/benchmarker.hpp"

// C++ standard libraries
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <vector>

// external libraries
#include <gtest/gtest.h>

// local sources
#include "constants.hpp"
#include "dbgroup/benchmark/utility.hpp"
#include "operation_engine.hpp"
#include "target.hpp"

namespace dbgroup::benchmark::test
{
template <class Competitor>
class BenchmarkerFixture : public ::testing::Test
{
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using Target = ::dbgroup::example::Target<Competitor>;
  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker_t = Benchmarker<Target, OperationEngine>;
  using Builder = typename Benchmarker_t::Builder;

 protected:
  /*##########################################################################*
   * Constants
   *##########################################################################*/

  static constexpr size_t kRandomSeed = 0;
  static constexpr bool kThroughput = true;
  static constexpr bool kLatency = false;
  static constexpr size_t kThreadNum = DBGROUP_TEST_THREAD_NUM;

  /*##########################################################################*
   * Setup/Teardown
   *##########################################################################*/

  void
  SetUp() override
  {
  }

  void
  TearDown() override
  {
  }

  /*##########################################################################*
   * Functions for verification
   *##########################################################################*/

  void
  VerifyRunBench(  //
      const size_t thread_num)
  {
    Builder builder{target_, "Bench for testing", op_engine_};
    builder.SetThreadNum(thread_num);
    builder.SetRandomSeed(kRandomSeed);

    benchmarker_ = builder.Build();
    benchmarker_->Run();

    EXPECT_EQ(target_.GetWriteNum(), thread_num * (::dbgroup::example::kMaxExecNum / 2));
    EXPECT_TRUE(target_.IsConsistent());
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  Target target_{};

  OperationEngine op_engine_{};

  std::unique_ptr<Benchmarker_t> benchmarker_{};
};

/*############################################################################*
 * Preparation for typed testing
 *############################################################################*/

using Competitors = ::testing::Types<  //
    std::shared_mutex,                 //
    example::BackOffLock,              //
    example::MCSLock,                  //
    example::OptimisticLock>;
TYPED_TEST_SUITE(BenchmarkerFixture, Competitors);

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TYPED_TEST(BenchmarkerFixture, RunBenchWithSingleWorkerSucceed)
{  //
  TestFixture::VerifyRunBench(1);
}

TYPED_TEST(BenchmarkerFixture, RunBenchWithMultiWorkersSucceed)
{
  TestFixture::VerifyRunBench(TestFixture::kThreadNum);
}

/*############################################################################*
 * Targets for testing exception handling
 *############################################################################*/

/**
 * @brief A position where a faulty target throws an exception.
 *
 */
enum class FaultPoint : uint8_t {
  kSetUpForWorker,
  kPreProcess,
  kExecute,
  kPostProcess,
};

/**
 * @brief A target that throws an exception at a given position.
 *
 */
class FaultyTarget
{
 public:
  /*##########################################################################*
   * Public types
   *##########################################################################*/

  using OPType = ::dbgroup::example::OperationEngine::OPType;
  using Operation = ::dbgroup::example::OperationEngine::Operation;

  /*##########################################################################*
   * Public constants
   *##########################################################################*/

  /// @brief The number of executions before throwing an exception in `Execute`.
  static constexpr size_t kFaultExecNum = 1000;

  /*##########################################################################*
   * Public constructors and assignment operators
   *##########################################################################*/

  /**
   * @param fault_point A position where this target throws an exception.
   */
  explicit FaultyTarget(  //
      const FaultPoint fault_point) noexcept
      : fault_point_{fault_point}
  {
  }

  FaultyTarget(const FaultyTarget&) = delete;
  FaultyTarget(FaultyTarget&&) = delete;

  auto operator=(const FaultyTarget& obj) -> FaultyTarget& = delete;
  auto operator=(FaultyTarget&&) -> FaultyTarget& = delete;

  /*##########################################################################*
   * Public destructors
   *##########################################################################*/

  ~FaultyTarget() = default;

  /*##########################################################################*
   * Public APIs
   *##########################################################################*/

  void
  SetUpForWorker()
  {
    if (fault_point_ == FaultPoint::kSetUpForWorker && !is_thrown_.exchange(true)) {
      throw std::runtime_error{"SetUpForWorker failed."};
    }
    set_up_num_.fetch_add(1);
  }

  void
  PreProcess()
  {
    if (fault_point_ == FaultPoint::kPreProcess) {
      throw std::runtime_error{"PreProcess failed."};
    }
  }

  auto
  Execute(  //
      [[maybe_unused]] const OPType type,
      [[maybe_unused]] const Operation op)  //
      -> size_t
  {
    const auto cnt = exec_num_.fetch_add(1, std::memory_order_relaxed) + 1;
    if (fault_point_ == FaultPoint::kExecute && cnt == kFaultExecNum) {
      throw std::runtime_error{"Execute failed."};
    }
    return 1;
  }

  void
  PostProcess()
  {
    post_process_num_.fetch_add(1);
    if (fault_point_ == FaultPoint::kPostProcess) {
      throw std::runtime_error{"PostProcess failed."};
    }
  }

  void
  TearDownForWorker() noexcept
  {
    tear_down_num_.fetch_add(1);
  }

  /*##########################################################################*
   * Public APIs for verification
   *##########################################################################*/

  [[nodiscard]]
  auto
  GetSetUpNum() const noexcept  //
      -> size_t
  {
    return set_up_num_.load();
  }

  [[nodiscard]]
  auto
  GetTearDownNum() const noexcept  //
      -> size_t
  {
    return tear_down_num_.load();
  }

  [[nodiscard]]
  auto
  GetExecNum() const noexcept  //
      -> size_t
  {
    return exec_num_.load();
  }

  [[nodiscard]]
  auto
  GetPostProcessNum() const noexcept  //
      -> size_t
  {
    return post_process_num_.load();
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief A position where this target throws an exception.
  const FaultPoint fault_point_{};

  /// @brief A flag for throwing an exception in `SetUpForWorker` only once.
  std::atomic_bool is_thrown_{false};

  /// @brief The number of workers that have been set up.
  std::atomic_size_t set_up_num_{0};

  /// @brief The number of workers that have been torn down.
  std::atomic_size_t tear_down_num_{0};

  /// @brief The number of executed operations.
  std::atomic_size_t exec_num_{0};

  /// @brief The number of calls of `PostProcess`.
  std::atomic_size_t post_process_num_{0};
};

/*############################################################################*
 * Fixture for testing exception handling
 *############################################################################*/

class BenchmarkerExceptionFixture : public ::testing::TestWithParam<size_t>
{
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker_t = Benchmarker<FaultyTarget, OperationEngine>;
  using Builder = typename Benchmarker_t::Builder;

 protected:
  /*##########################################################################*
   * Constants
   *##########################################################################*/

  static constexpr size_t kRandomSeed = 0;

  /*##########################################################################*
   * Functions for verification
   *##########################################################################*/

  /**
   * @brief Run a benchmark with a faulty target and check that it throws.
   *
   * @param target A faulty target.
   * @param expected_msg The message of an expected exception.
   */
  void
  VerifyRunBenchThrows(  //
      FaultyTarget& target,
      const std::string& expected_msg)
  {
    Builder builder{target, "Bench for testing exceptions", op_engine_};
    builder.SetThreadNum(GetParam());
    builder.SetRandomSeed(kRandomSeed);
    builder.OutputAsCSV();  // suppress logs

    const auto benchmarker = builder.Build();
    std::string msg{};
    try {
      benchmarker->Run();
    } catch (const std::runtime_error& e) {
      msg = e.what();
    }
    EXPECT_EQ(msg, expected_msg);

    // every worker set up successfully must be torn down
    EXPECT_EQ(target.GetSetUpNum(), target.GetTearDownNum());
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  OperationEngine op_engine_{};
};

/*############################################################################*
 * Unit test definitions for exception handling
 *############################################################################*/

INSTANTIATE_TEST_SUITE_P(ThreadNum,
                         BenchmarkerExceptionFixture,
                         ::testing::Values(1, static_cast<size_t>(DBGROUP_TEST_THREAD_NUM)));

TEST_P(BenchmarkerExceptionFixture, RunBenchWithFaultySetUpThrowsException)
{
  FaultyTarget target{FaultPoint::kSetUpForWorker};
  VerifyRunBenchThrows(target, "SetUpForWorker failed.");

  EXPECT_EQ(target.GetSetUpNum(), GetParam() - 1);
  EXPECT_EQ(target.GetExecNum(), 0UL);
}

TEST_P(BenchmarkerExceptionFixture, RunBenchWithFaultyPreProcessThrowsException)
{
  FaultyTarget target{FaultPoint::kPreProcess};
  VerifyRunBenchThrows(target, "PreProcess failed.");

  EXPECT_EQ(target.GetSetUpNum(), GetParam());
  EXPECT_EQ(target.GetExecNum(), 0UL);
  EXPECT_EQ(target.GetPostProcessNum(), 0UL);
}

TEST_P(BenchmarkerExceptionFixture, RunBenchWithFaultyExecuteThrowsException)
{
  FaultyTarget target{FaultPoint::kExecute};
  VerifyRunBenchThrows(target, "Execute failed.");

  // the other workers must be interrupted
  EXPECT_EQ(target.GetSetUpNum(), GetParam());
  EXPECT_GE(target.GetExecNum(), FaultyTarget::kFaultExecNum);
  EXPECT_LT(target.GetExecNum(), GetParam() * ::dbgroup::example::kMaxExecNum);
  EXPECT_EQ(target.GetPostProcessNum(), 1UL);
}

TEST_P(BenchmarkerExceptionFixture, RunBenchWithFaultyPostProcessThrowsException)
{
  FaultyTarget target{FaultPoint::kPostProcess};
  VerifyRunBenchThrows(target, "PostProcess failed.");

  EXPECT_EQ(target.GetSetUpNum(), GetParam());
  EXPECT_EQ(target.GetExecNum(), GetParam() * ::dbgroup::example::kMaxExecNum);
  EXPECT_EQ(target.GetPostProcessNum(), 1UL);
}

/*############################################################################*
 * Fixture for testing additional metrics
 *############################################################################*/

class BenchmarkerMetricFixture : public ::testing::Test
{
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using Target = ::dbgroup::example::Target<std::shared_mutex>;
  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker_t = Benchmarker<Target, OperationEngine>;

 protected:
  using Builder = typename Benchmarker_t::Builder;

  /*##########################################################################*
   * Constants
   *##########################################################################*/

  static constexpr size_t kRandomSeed = 0;

  /// @brief An integer measurement for testing.
  static constexpr uint64_t kUsed = 123'456'789;

  /// @brief A floating-point measurement for testing.
  static constexpr double kRecall = 0.95;

  /*##########################################################################*
   * Functions for verification
   *##########################################################################*/

  /**
   * @param as_csv A flag for outputting results as CSV.
   * @return A builder with additional metrics for testing.
   */
  [[nodiscard]]
  auto
  CreateBuilder(          //
      const bool as_csv)  //
      -> std::unique_ptr<Builder>
  {
    auto builder = std::make_unique<Builder>(target_, "Bench for testing metrics", op_engine_);
    builder->SetRandomSeed(kRandomSeed);
    if (as_csv) {
      builder->OutputAsCSV();
    }
    builder->AddMetric("Memory", "byte", [this] {
      ++call_num_;
      return std::vector<Measurement>{{"Used", "Total", kUsed}, {"Allocated", "Total", 2 * kUsed}};
    });
    builder->AddMetric("Recall", "", [] {
      return std::vector<Measurement>{{"Read", "Avg", kRecall}, {"Read", "Min", uint64_t{0}}};
    });
    builder->AddMetric("Empty", "", [] { return std::vector<Measurement>{}; });
    return builder;
  }

  /**
   * @param builder A builder of a benchmark.
   * @return Outputs to stdout.
   */
  static auto
  RunAndCapture(               //
      const Builder& builder)  //
      -> std::string
  {
    const auto benchmarker = builder.Build();
    ::testing::internal::CaptureStdout();
    try {
      benchmarker->Run();
    } catch (...) {
      ::testing::internal::GetCapturedStdout();
      throw;
    }
    return ::testing::internal::GetCapturedStdout();
  }

  /**
   * @return The number of calls of a metric function.
   */
  [[nodiscard]]
  auto
  GetCallNum() const noexcept  //
      -> size_t
  {
    return call_num_;
  }

  /**
   * @throw std::runtime_error always.
   */
  [[noreturn]]
  static auto
  ThrowInMetric()  //
      -> std::vector<Measurement>
  {
    throw std::runtime_error{"Metric failed."};
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief The number of calls of a metric function.
  size_t call_num_{0};

  Target target_{};

  OperationEngine op_engine_{};
};

/*############################################################################*
 * Unit test definitions for additional metrics
 *############################################################################*/

TEST_F(BenchmarkerMetricFixture, AdditionalMetricsAreOutputAfterLatencyInCSV)
{
  const auto& out = RunAndCapture(*CreateBuilder(true));

  EXPECT_EQ(GetCallNum(), 1UL);
  const auto latency = out.rfind("Latency,");
  const auto used = out.find("Memory,Used,Total,123456789\n");
  ASSERT_NE(latency, std::string::npos);
  ASSERT_NE(used, std::string::npos);
  EXPECT_LT(latency, used);
  EXPECT_NE(out.find("Memory,Allocated,Total,246913578\n"), std::string::npos);
  EXPECT_NE(out.find("Recall,Read,Avg,0.95\n"), std::string::npos);
  EXPECT_NE(out.find("Recall,Read,Min,0\n"), std::string::npos);
  EXPECT_EQ(out.find("Empty"), std::string::npos);
}

TEST_F(BenchmarkerMetricFixture, AdditionalMetricsAreOutputBeforeFinishInText)
{
  const auto& out = RunAndCapture(*CreateBuilder(false));

  EXPECT_EQ(GetCallNum(), 1UL);
  const auto latency = out.find("Percentile Latency [ns]:");
  const auto memory = out.find("\nMemory [byte]:\n  Used      : ");
  const auto recall = out.find("\nRecall:\n  Read (Avg): ");
  const auto finish = out.find("*** FINISH ***");
  ASSERT_NE(latency, std::string::npos);
  ASSERT_NE(memory, std::string::npos);
  ASSERT_NE(recall, std::string::npos);
  ASSERT_NE(finish, std::string::npos);
  EXPECT_LT(latency, memory);
  EXPECT_LT(memory, recall);
  EXPECT_LT(recall, finish);
  EXPECT_NE(out.find("  Read (Min): "), std::string::npos);
  EXPECT_EQ(out.find("Empty"), std::string::npos);
}

TEST_F(BenchmarkerMetricFixture, ExceptionInMetricIsRethrownWithoutOutputs)
{
  auto builder = CreateBuilder(true);
  builder->AddMetric("Faulty", "", ThrowInMetric);

  const auto benchmarker = builder->Build();
  ::testing::internal::CaptureStdout();
  EXPECT_THROW(benchmarker->Run(), std::runtime_error);
  const auto& out = ::testing::internal::GetCapturedStdout();
  EXPECT_TRUE(out.empty()) << out;
}

TEST_F(BenchmarkerMetricFixture, EmptyMetricFunctionIsRejected)
{
  auto builder = CreateBuilder(true);
  EXPECT_THROW(builder->AddMetric("Empty", "", nullptr), std::invalid_argument);
}

}  // namespace dbgroup::benchmark::test
