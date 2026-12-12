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
#include <algorithm>
#include <cstddef>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

// external libraries
#include <gtest/gtest.h>
#ifdef __linux__
#include <sched.h>
#endif

// our libraries
#include <dbgroup/thread/affinity.hpp>

// local sources
#include "dbgroup/benchmark/benchmarker.hpp"
#include "dbgroup/benchmark/parallel.hpp"
#include "operation_engine.hpp"

namespace dbgroup::benchmark::test
{
/*############################################################################*
 * Global constants and utilities
 *############################################################################*/

using ::dbgroup::thread::AffinityPolicy;
using ::dbgroup::thread::CPUTopology;

/// @brief The number of threads for testing without pinning.
constexpr size_t kThreadNum = DBGROUP_TEST_THREAD_NUM;

/// @brief The number of operations for testing `ExecuteInParallel`.
constexpr size_t kOpNum = 10'000;

/**
 * @return The number of logical CPUs allowed for the current thread (zero if
 * unavailable, e.g., on macOS).
 */
auto
CountAllowedCPUs()  //
    -> size_t
{
#ifdef __linux__
  cpu_set_t set{};
  if (sched_getaffinity(0, sizeof(set), &set) != 0) return 0;
  return static_cast<size_t>(CPU_COUNT(&set));
#else
  return 0;
#endif
}

/**
 * @return The ID of the logical CPU running the current thread (negative if
 * unavailable, e.g., on macOS).
 */
auto
CurrentCPU()  //
    -> int
{
#ifdef __linux__
  return sched_getcpu();
#else
  return -1;
#endif
}

/**
 * @param placement The IDs of logical CPUs for pinning threads.
 * @param thread_num The number of threads.
 * @return The sorted IDs of logical CPUs that threads should be pinned to.
 */
auto
ExpectedCPUs(  //
    const std::vector<size_t>& placement,
    const size_t thread_num)  //
    -> std::vector<size_t>
{
  std::vector<size_t> cpus{};
  cpus.reserve(thread_num);
  for (size_t i = 0; i < thread_num; ++i) {
    cpus.emplace_back(placement[i % placement.size()]);
  }
  std::ranges::sort(cpus);
  return cpus;
}

/*############################################################################*
 * Mock classes
 *############################################################################*/

/**
 * @brief A target that records the CPU affinity of each worker in setup.
 */
class AffinityRecorder
{
 public:
  /*##########################################################################*
   * Public types
   *##########################################################################*/

  using OPType = ::dbgroup::example::OperationEngine::OPType;
  using Operation = ::dbgroup::example::OperationEngine::Operation;

  /*##########################################################################*
   * Public constructors and assignment operators
   *##########################################################################*/

  AffinityRecorder() = default;

  AffinityRecorder(const AffinityRecorder&) = delete;
  AffinityRecorder(AffinityRecorder&&) = delete;

  auto operator=(const AffinityRecorder& obj) -> AffinityRecorder& = delete;
  auto operator=(AffinityRecorder&&) -> AffinityRecorder& = delete;

  /*##########################################################################*
   * Public destructors
   *##########################################################################*/

  ~AffinityRecorder() = default;

  /*##########################################################################*
   * Public APIs
   *##########################################################################*/

  void
  SetUpForWorker()
  {
    const auto allowed_num = CountAllowedCPUs();
    const auto cpu = CurrentCPU();
    const std::lock_guard lock{mtx_};
    allowed_nums_.emplace_back(allowed_num);
    if (cpu >= 0) {
      cpus_.emplace_back(static_cast<size_t>(cpu));
    }
  }

  void
  PreProcess()
  {
  }

  static auto
  Execute(  //
      [[maybe_unused]] const OPType type,
      [[maybe_unused]] const Operation op)  //
      -> size_t
  {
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

  /*##########################################################################*
   * Public APIs for verification
   *##########################################################################*/

  /**
   * @return The sorted IDs of logical CPUs where workers were set up.
   */
  [[nodiscard]]
  auto
  GetCPUs()  //
      -> std::vector<size_t>
  {
    const std::lock_guard lock{mtx_};
    auto cpus = cpus_;
    std::ranges::sort(cpus);
    return cpus;
  }

  /**
   * @return The numbers of logical CPUs allowed for workers.
   */
  [[nodiscard]]
  auto
  GetAllowedNums()  //
      -> std::vector<size_t>
  {
    const std::lock_guard lock{mtx_};
    return allowed_nums_;
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief A mutex for recording.
  std::mutex mtx_{};

  /// @brief The IDs of logical CPUs where workers were set up.
  std::vector<size_t> cpus_{};

  /// @brief The numbers of logical CPUs allowed for workers.
  std::vector<size_t> allowed_nums_{};
};

/*############################################################################*
 * Fixture definitions
 *############################################################################*/

class AffinityFixture : public ::testing::TestWithParam<AffinityPolicy>
{
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker_t = Benchmarker<AffinityRecorder, OperationEngine>;
  using Builder = typename Benchmarker_t::Builder;

 protected:
  /*##########################################################################*
   * Constants
   *##########################################################################*/

  static constexpr size_t kRandomSeed = 0;

  /// @brief Seconds to timeout for shortening tests.
  static constexpr size_t kTimeOut = 1;

  /*##########################################################################*
   * Functions for verification
   *##########################################################################*/

  /**
   * @param policy An affinity policy.
   * @param thread_num The number of worker threads.
   * @return Outputs to stdout.
   */
  auto
  RunBenchmark(  //
      const AffinityPolicy policy,
      const size_t thread_num)  //
      -> std::string
  {
    Builder builder{target_, "Bench for testing affinity", op_engine_};
    builder.SetThreadNum(thread_num);
    builder.SetRandomSeed(kRandomSeed);
    builder.SetTimeOut(kTimeOut);
    builder.SetAffinity(policy);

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
   * @return A target for recording CPU affinity.
   */
  [[nodiscard]]
  auto
  GetTarget() noexcept  //
      -> AffinityRecorder&
  {
    return target_;
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  AffinityRecorder target_{};

  OperationEngine op_engine_{};
};

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

INSTANTIATE_TEST_SUITE_P(Policy,
                         AffinityFixture,
                         ::testing::Values(AffinityPolicy::kCompact, AffinityPolicy::kScatter));

TEST_P(AffinityFixture, BenchmarkerPinsOversubscribedWorkersInPlacementOrder)
{
  const auto& placement = CPUTopology::Load().GetPlacement(GetParam());
  if (placement.empty()) GTEST_SKIP() << "CPU topology is unavailable.";
  const auto thread_num = 2 * placement.size();

  const auto& out = RunBenchmark(GetParam(), thread_num);

  const auto& name = std::string{::dbgroup::thread::ToString(GetParam())};
  EXPECT_NE(out.find("...Pin workers (" + name + ")."), std::string::npos);
  EXPECT_EQ(GetTarget().GetCPUs(), ExpectedCPUs(placement, thread_num));
  EXPECT_EQ(GetTarget().GetAllowedNums(), std::vector<size_t>(thread_num, 1));
}

TEST_P(AffinityFixture, ExecuteInParallelPinsOversubscribedThreadsInPlacementOrder)
{
  const auto& placement = CPUTopology::Load().GetPlacement(GetParam());
  if (placement.empty()) GTEST_SKIP() << "CPU topology is unavailable.";
  const auto thread_num = 2 * placement.size();

  const auto cnt = ExecuteInParallel(
      GetTarget(), kOpNum, thread_num,
      [](const size_t i) {
        return std::pair{AffinityRecorder::OPType::kRead,
                         static_cast<AffinityRecorder::Operation>(i)};
      },
      GetParam());

  EXPECT_EQ(cnt, kOpNum);
  EXPECT_EQ(GetTarget().GetCPUs(), ExpectedCPUs(placement, thread_num));
  EXPECT_EQ(GetTarget().GetAllowedNums(), std::vector<size_t>(thread_num, 1));
}

TEST_F(AffinityFixture, BenchmarkerDoesNotPinWorkersByDefault)
{
  const auto& out = RunBenchmark(AffinityPolicy::kNone, kThreadNum);

  EXPECT_EQ(out.find("Pin"), std::string::npos);
  EXPECT_EQ(GetTarget().GetAllowedNums(), std::vector<size_t>(kThreadNum, CountAllowedCPUs()));
}

TEST_F(AffinityFixture, ExecuteInParallelDoesNotPinThreadsByDefault)
{
  ExecuteInParallel(GetTarget(), kOpNum, kThreadNum, [](const size_t i) {
    return std::pair{AffinityRecorder::OPType::kRead, static_cast<AffinityRecorder::Operation>(i)};
  });

  EXPECT_EQ(GetTarget().GetAllowedNums(), std::vector<size_t>(kThreadNum, CountAllowedCPUs()));
}

}  // namespace dbgroup::benchmark::test
