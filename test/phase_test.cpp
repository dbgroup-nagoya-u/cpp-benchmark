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

// C++ standard libraries
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// external libraries
#include <gtest/gtest.h>

// local sources
#include "dbgroup/benchmark/benchmarker.hpp"
#include "dbgroup/benchmark/component/worker.hpp"
#include "dbgroup/benchmark/utility.hpp"
#include "operation_engine.hpp"

namespace dbgroup::benchmark::test
{
/*############################################################################*
 * Global constants and utilities
 *############################################################################*/

/// @brief The number of threads for testing.
constexpr size_t kThreadNum = DBGROUP_TEST_THREAD_NUM;

/// @brief The number of operations in each phase.
constexpr size_t kOpNumPerPhase = 1000;

/// @brief The number of phases.
constexpr size_t kPhaseNum = 3;

/**
 * @param out Outputs in CSV format.
 * @param prefix The prefix of rows to be counted.
 * @return The number of rows with the prefix.
 */
auto
CountRows(  //
    const std::string& out,
    const std::string& prefix)  //
    -> size_t
{
  size_t cnt = 0;
  std::istringstream in{out};
  for (std::string line{}; std::getline(in, line);) {
    if (line.starts_with(prefix)) {
      ++cnt;
    }
  }
  return cnt;
}

/*############################################################################*
 * Mock classes
 *############################################################################*/

/**
 * @brief An operation engine whose iterators have phases.
 *
 * Phase 0 executes only insertions (i.e., warm-up), phase 1 only reads, and
 * phase 2 only writes.
 */
class PhasedEngine
{
 public:
  /*##########################################################################*
   * Public types
   *##########################################################################*/

  enum OPType : uint8_t {
    kInsert,
    kRead,
    kWrite,
    kTotalNum,
  };

  using Operation = size_t;

  /**
   * @brief An iterator of operations with phases.
   */
  class OPIter
  {
   public:
    /*########################################################################*
     * Public APIs
     *########################################################################*/

    [[nodiscard]]
    explicit
    operator bool() const noexcept
    {
      return cnt_ < kOpNumPerPhase * kPhaseNum;
    }

    [[nodiscard]]
    auto
    operator*() const noexcept  //
        -> std::pair<OPType, Operation>
    {
      return {static_cast<OPType>(GetPhase()), cnt_};
    }

    auto
    operator++() noexcept  //
        -> OPIter&
    {
      ++cnt_;
      return *this;
    }

    /**
     * @return The phase of the next operation.
     */
    [[nodiscard]]
    auto
    GetPhase() const noexcept  //
        -> size_t
    {
      return cnt_ / kOpNumPerPhase;
    }

   private:
    /*########################################################################*
     * Internal member variables
     *########################################################################*/

    /// @brief The number of generated operations.
    size_t cnt_{};
  };

  /*##########################################################################*
   * Public APIs
   *##########################################################################*/

  [[nodiscard]]
  static auto
  GetOPIter(  //
      [[maybe_unused]] const size_t thread_id,
      [[maybe_unused]] const size_t rand_seed)  //
      -> OPIter
  {
    return OPIter{};
  }

  [[nodiscard]]
  static constexpr auto
  EnumToString(        //
      const OPType e)  //
      -> std::string_view
  {
    switch (e) {
      case kInsert:
        return "Insert";
      case kRead:
        return "Read";
      case kWrite:
        return "Write";
      case kTotalNum:
      default:
        return "Unknown";
    }
  }
};

/**
 * @brief A target that only counts executions.
 *
 * @tparam Engine A class of an operation engine.
 */
template <class Engine>
class SimpleTarget
{
 public:
  /*##########################################################################*
   * Public types
   *##########################################################################*/

  using OPType = Engine::OPType;
  using Operation = Engine::Operation;

  /*##########################################################################*
   * Public APIs
   *##########################################################################*/

  void
  SetUpForWorker()
  {
  }

  void
  PreProcess()
  {
  }

  auto
  Execute(  //
      [[maybe_unused]] const OPType type,
      [[maybe_unused]] const Operation op)  //
      -> size_t
  {
    exec_num_.fetch_add(1, std::memory_order_relaxed);
    return 1;
  }

  void
  PostProcess()
  {
  }

  void
  TearDownForWorker()
  {
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief The number of executions.
  std::atomic_size_t exec_num_{};
};

/*############################################################################*
 * Fixture definitions
 *############################################################################*/

class PhaseFixture : public ::testing::Test
{
 protected:
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using Target = SimpleTarget<PhasedEngine>;
  using Worker = component::Worker<Target, PhasedEngine>;
  using Builder = typename Benchmarker<Target, PhasedEngine>::Builder;

  /*##########################################################################*
   * Constants
   *##########################################################################*/

  static constexpr size_t kRandomSeed = 0;

  /*##########################################################################*
   * Functions for verification
   *##########################################################################*/

  /**
   * @param warm_up_phase_num The number of warm-up phases.
   * @param as_csv A flag for outputting results as CSV.
   * @param interval The length of intervals for timelines.
   * @return Outputs to stdout.
   */
  auto
  RunAndCapture(  //
      const size_t warm_up_phase_num,
      const bool as_csv,
      const std::chrono::milliseconds interval = std::chrono::milliseconds{0})  //
      -> std::string
  {
    Builder builder{target_, "Bench for testing phases", engine_};
    builder.SetThreadNum(kThreadNum);
    builder.SetRandomSeed(kRandomSeed);
    builder.SetTargetLatency({0.5, 0.99});
    builder.SetWarmUpPhaseNum(warm_up_phase_num);
    builder.SetTimelineInterval(interval);
    if (as_csv) {
      builder.OutputAsCSV();
    }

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
   * @brief Check that only the operation of a given phase is executed.
   *
   * @param sws Stopwatches of a segment.
   * @param phase The phase of the segment.
   */
  static void
  VerifyExecNums(  //
      const Worker::StopWatches& sws,
      const size_t phase)
  {
    for (size_t op_id = 0; op_id < PhasedEngine::kTotalNum; ++op_id) {
      EXPECT_EQ(sws[op_id].GetExecNum(), (op_id == phase) ? kOpNumPerPhase : 0UL);
    }
  }

  /**
   * @return A target.
   */
  [[nodiscard]]
  auto
  GetTarget() noexcept  //
      -> Target&
  {
    return target_;
  }

  /**
   * @return An operation engine.
   */
  [[nodiscard]]
  auto
  GetEngine() noexcept  //
      -> PhasedEngine&
  {
    return engine_;
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  Target target_{};

  PhasedEngine engine_{};
};

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TEST_F(PhaseFixture, WorkerSplitsResultsByPhases)
{
  const std::atomic_bool is_running{true};
  Worker worker{GetTarget(), GetEngine(), is_running, 0, kRandomSeed};
  worker.Measure();

  const auto& [segments, end] = worker.MoveResult();
  ASSERT_EQ(segments.size(), kPhaseNum);
  for (size_t phase = 0; phase < kPhaseNum; ++phase) {
    const auto& seg = segments[phase];
    EXPECT_EQ(seg.interval, 0UL);
    EXPECT_EQ(seg.phase, phase);
    VerifyExecNums(seg.sws, phase);
  }
}

TEST_F(PhaseFixture, WarmUpPhasesAreExcludedOnlyFromOverallResults)
{
  const auto& out = RunAndCapture(1, true, std::chrono::milliseconds{1000});

  // overall results exclude insertions in the warm-up phase
  EXPECT_EQ(CountRows(out, "Throughput,Insert,"), 0UL);
  EXPECT_EQ(CountRows(out, "Throughput,Read,"), 1UL);
  EXPECT_EQ(CountRows(out, "Throughput,Write,"), 1UL);
  EXPECT_EQ(CountRows(out, "Latency,Insert,"), 0UL);

  // results for each phase include all the phases
  EXPECT_EQ(CountRows(out, "PhaseThroughput,Total,"), kPhaseNum);
  EXPECT_EQ(CountRows(out, "PhaseThroughput,Insert,"), kPhaseNum);  // with zeros
  EXPECT_EQ(CountRows(out, "PhaseThroughput,Insert,1,0.000000"), 1UL);
  EXPECT_EQ(CountRows(out, "PhaseLatency(0.99),Total,"), kPhaseNum);
  EXPECT_EQ(CountRows(out, "PhaseLatency(0.99),Insert,"), 1UL);  // only in phase 0

  // timelines include the warm-up phase
  EXPECT_GT(CountRows(out, "ThroughputTimeline,Insert,"), 0UL);
}

TEST_F(PhaseFixture, AllPhasesAreIncludedWithoutWarmUp)
{
  const auto& out = RunAndCapture(0, true);

  EXPECT_EQ(CountRows(out, "Throughput,Insert,"), 1UL);
  EXPECT_EQ(CountRows(out, "PhaseThroughput,Total,"), kPhaseNum);
}

TEST_F(PhaseFixture, ThroughputByPhaseIsOutputInText)
{
  const auto& out = RunAndCapture(1, false);

  const auto latency = out.find("Percentile Latency [ns]:");
  const auto phase = out.find("\nThroughput by Phase [OPS/s]:\n  0 (warm-up)   : ");
  ASSERT_NE(latency, std::string::npos);
  ASSERT_NE(phase, std::string::npos);
  EXPECT_LT(latency, phase);
  EXPECT_NE(out.find("...Exclude warm-up phases [0, 1)."), std::string::npos);
  EXPECT_NE(out.find("\n  2             : "), std::string::npos);
}

TEST_F(PhaseFixture, WarmUpPhasesWithoutGetPhaseAreRejected)
{
  using Engine = ::dbgroup::example::OperationEngine;
  SimpleTarget<Engine> target{};
  Engine engine{};
  typename Benchmarker<SimpleTarget<Engine>, Engine>::Builder builder{
      target, "Bench without phases", engine};
  builder.SetWarmUpPhaseNum(1);
  EXPECT_THROW(std::ignore = builder.Build(), std::invalid_argument);

  // results for each phase are not output without `GetPhase`
  static_assert(!PhasedOPIter<Engine::OPIter>);
  static_assert(PhasedOPIter<PhasedEngine::OPIter>);
}

}  // namespace dbgroup::benchmark::test
