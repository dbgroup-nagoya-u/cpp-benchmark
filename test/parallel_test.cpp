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
#include "dbgroup/benchmark/parallel.hpp"

// C++ standard libraries
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

// external libraries
#include <gtest/gtest.h>

namespace dbgroup::benchmark::test
{
/*############################################################################*
 * Global constants
 *############################################################################*/

/// @brief The number of threads for testing.
constexpr size_t kThreadNum = std::max<size_t>(DBGROUP_TEST_THREAD_NUM, 4);

/// @brief The number of operations for testing.
constexpr size_t kOpNum = 100'000;

/// @brief A sentinel for representing no failures.
constexpr size_t kNoFailure = kOpNum;

/*############################################################################*
 * Mock classes
 *############################################################################*/

/**
 * @brief A class for recording calls from threads.
 */
class MockTarget
{
 public:
  /*##########################################################################*
   * Public types
   *##########################################################################*/

  enum OPType : uint8_t {
    kRead,
    kWrite,
    kTotalNum,
  };

  using Operation = size_t;

  /*##########################################################################*
   * Public constructors and assignment operators
   *##########################################################################*/

  /**
   * @param op_num The number of operations to be recorded.
   * @param fail_pos The position of an operation that throws an exception.
   * @param fail_in_setup A flag for throwing an exception in setup.
   */
  explicit MockTarget(  //
      const size_t op_num,
      const size_t fail_pos = kNoFailure,
      const bool fail_in_setup = false)
      : execs_(op_num)
      , owners_(op_num)
      , fail_pos_{fail_pos}
      , fail_in_setup_{fail_in_setup}
  {
  }

  MockTarget(const MockTarget&) = delete;
  MockTarget(MockTarget&&) = delete;

  auto operator=(const MockTarget& obj) -> MockTarget& = delete;
  auto operator=(MockTarget&&) -> MockTarget& = delete;

  /*##########################################################################*
   * Public destructors
   *##########################################################################*/

  ~MockTarget() = default;

  /*##########################################################################*
   * Public APIs
   *##########################################################################*/

  void
  SetUpForWorker()
  {
    const auto id = setup_cnt_.fetch_add(1);
    if (fail_in_setup_ && id == 0) {
      throw std::runtime_error{"failed in setup"};
    }
    tls_id_ = id;
    tls_in_worker_ = true;
  }

  void
  PreProcess()
  {
    ++process_cnt_;
  }

  auto
  Execute(  //
      const OPType type,
      const Operation pos)  //
      -> size_t
  {
    if (!tls_in_worker_) {
      ++outside_cnt_;
    }
    if (pos == fail_pos_) {
      throw std::runtime_error{"failed in execution"};
    }
    ++execs_.at(pos);
    owners_.at(pos) = tls_id_;
    return (type == kWrite) ? 2 : 1;
  }

  void
  PostProcess()
  {
    ++process_cnt_;
  }

  void
  TearDownForWorker()
  {
    tls_in_worker_ = false;
    ++teardown_cnt_;
  }

  /*##########################################################################*
   * Public utilities for testing
   *##########################################################################*/

  /**
   * @return The number of operations executed `n` times.
   */
  [[nodiscard]]
  auto
  CountExecutedTimes(        //
      const size_t n) const  //
      -> size_t
  {
    return std::ranges::count_if(execs_, [n](const auto& e) { return e.load() == n; });
  }

  /**
   * @return The number of times the executing thread changes in the order of
   * positions.
   */
  [[nodiscard]]
  auto
  CountOwnerChanges() const  //
      -> size_t
  {
    size_t cnt = 0;
    for (size_t i = 1; i < owners_.size(); ++i) {
      if (owners_[i].load() != owners_[i - 1].load()) {
        ++cnt;
      }
    }
    return cnt;
  }

  [[nodiscard]]
  auto
  GetSetUpCount() const  //
      -> size_t
  {
    return setup_cnt_.load();
  }

  [[nodiscard]]
  auto
  GetTearDownCount() const  //
      -> size_t
  {
    return teardown_cnt_.load();
  }

  [[nodiscard]]
  auto
  GetProcessCount() const  //
      -> size_t
  {
    return process_cnt_.load();
  }

  [[nodiscard]]
  auto
  GetOutsideCount() const  //
      -> size_t
  {
    return outside_cnt_.load();
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief The ID of the current thread given in setup.
  static inline thread_local size_t tls_id_ = 0;

  /// @brief A flag for indicating the current thread has been set up.
  static inline thread_local bool tls_in_worker_ = false;

  /// @brief The number of executions for each position.
  std::vector<std::atomic_size_t> execs_;

  /// @brief The thread that executed each position.
  std::vector<std::atomic_size_t> owners_;

  /// @brief The position of an operation that throws an exception.
  size_t fail_pos_{};

  /// @brief A flag for throwing an exception in setup.
  bool fail_in_setup_{};

  /// @brief The number of calls of setup.
  std::atomic_size_t setup_cnt_{0};

  /// @brief The number of calls of teardown.
  std::atomic_size_t teardown_cnt_{0};

  /// @brief The number of calls of pre/post processes.
  std::atomic_size_t process_cnt_{0};

  /// @brief The number of executions outside setup/teardown.
  std::atomic_size_t outside_cnt_{0};
};

/*############################################################################*
 * Global utilities
 *############################################################################*/

/**
 * @param i A position.
 * @return An operation for the position (writes at even positions).
 */
auto
Generate(            //
    const size_t i)  //
    -> std::pair<MockTarget::OPType, MockTarget::Operation>
{
  return {(i % 2 == 0) ? MockTarget::kWrite : MockTarget::kRead, i};
}

/**
 * @param i A position.
 * @return An operation for the position.
 * @throw std::out_of_range at the middle position.
 */
auto
GenerateOrThrow(     //
    const size_t i)  //
    -> std::pair<MockTarget::OPType, MockTarget::Operation>
{
  if (i == kOpNum / 2) {
    throw std::out_of_range{"failed in generation"};
  }
  return Generate(i);
}

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TEST(ParallelTest, EachOperationIsExecutedOnceInContiguousRanges)
{
  MockTarget target{kOpNum};
  const auto cnt = ExecuteInParallel(target, kOpNum, kThreadNum, Generate);

  EXPECT_EQ(cnt, kOpNum + (kOpNum + 1) / 2);  // writes return two
  EXPECT_EQ(target.CountExecutedTimes(1), kOpNum);
  EXPECT_EQ(target.CountOwnerChanges(), kThreadNum - 1);
  EXPECT_EQ(target.GetSetUpCount(), kThreadNum);
  EXPECT_EQ(target.GetTearDownCount(), kThreadNum);
  EXPECT_EQ(target.GetProcessCount(), 0);
  EXPECT_EQ(target.GetOutsideCount(), 0);
}

TEST(ParallelTest, FewerOperationsThanThreadsAreExecuted)
{
  for (size_t op_num = 0; op_num < kThreadNum; ++op_num) {
    MockTarget target{op_num};
    const auto cnt = ExecuteInParallel(
        target, op_num, kThreadNum, [](const size_t i) { return std::pair{MockTarget::kRead, i}; });
    EXPECT_EQ(cnt, op_num);
    EXPECT_EQ(target.CountExecutedTimes(1), op_num);
    EXPECT_EQ(target.GetSetUpCount(), kThreadNum);
    EXPECT_EQ(target.GetTearDownCount(), kThreadNum);
  }
}

TEST(ParallelTest, ExceptionInExecutionIsRethrown)
{
  MockTarget target{kOpNum, kOpNum / 2};
  EXPECT_THROW(ExecuteInParallel(target, kOpNum, kThreadNum, Generate), std::runtime_error);
  EXPECT_EQ(target.GetTearDownCount(), kThreadNum);
  EXPECT_EQ(target.CountExecutedTimes(2), 0);
}

TEST(ParallelTest, ExceptionInGeneratorIsRethrown)
{
  MockTarget target{kOpNum};
  EXPECT_THROW(ExecuteInParallel(target, kOpNum, kThreadNum, GenerateOrThrow), std::out_of_range);
  EXPECT_EQ(target.GetTearDownCount(), kThreadNum);
}

TEST(ParallelTest, ExceptionInSetUpIsRethrown)
{
  MockTarget target{kOpNum, kNoFailure, true};
  EXPECT_THROW(ExecuteInParallel(target, kOpNum, kThreadNum, Generate), std::runtime_error);
  EXPECT_EQ(target.GetSetUpCount(), kThreadNum);
  EXPECT_EQ(target.GetTearDownCount(), kThreadNum - 1);  // skip the failed one
  EXPECT_EQ(target.GetOutsideCount(), 0);
}

TEST(ParallelTest, ZeroThreadsAreRejected)
{
  MockTarget target{kOpNum};
  EXPECT_THROW(ExecuteInParallel(target, kOpNum, 0, Generate), std::invalid_argument);
  EXPECT_EQ(target.GetSetUpCount(), 0);
}

}  // namespace dbgroup::benchmark::test
