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

#ifndef DBGROUP_BENCHMARK_COMPONENT_WORKER_HPP_
#define DBGROUP_BENCHMARK_COMPONENT_WORKER_HPP_

// C++ standard libraries
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <deque>
#include <utility>

// our libraries
#include <dbgroup/benchmark/stop_watch.hpp>
#include <dbgroup/constants.hpp>

namespace dbgroup::benchmark::component
{
/**
 * @brief A class of a worker thread for benchmarking.
 *
 * This class acts as a utility wrapper for benchmarking. Actual processing is
 * performed by the `Target` class.
 *
 * @tparam Target An actual target implementation.
 * @tparam Operation A struct to perform each operation.
 */
template <class Target, class OperationEngine>
class Worker
{
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using OPType = OperationEngine::OPType;
  using Clock_t = StopWatch::Clock_t;

 public:
  /*##########################################################################*
   * Public types
   *##########################################################################*/

  /// @brief Stopwatches for each operation type.
  using StopWatches = std::array<StopWatch, OPType::kTotalNum>;

  /**
   * @brief Measurement results of a worker.
   */
  struct Result {
    /// @brief Stopwatches for each interval (only one if timelines are disabled).
    std::deque<StopWatches> timeline{};

    /// @brief The end time of the last operation (the epoch if none).
    Clock_t::time_point end{};
  };

  /*##########################################################################*
   * Public constructors and assignment operators
   *##########################################################################*/

  /**
   * @brief Construct a new Worker object.
   *
   * @param target A reference to a target implementation.
   * @param operations Operation data to be performed by this worker.
   * @param is_running A flag for monitoring benchmarker's status.
   */
  Worker(  //
      Target& target,
      OperationEngine& ops_engine,
      const std::atomic_bool& is_running,
      const size_t thread_id,
      const size_t rand_seed)
      : is_running_{is_running}
      , target_{target}
      , op_engine_{ops_engine}
      , iter_{op_engine_.GetOPIter(thread_id, rand_seed)}
  {
    target_.SetUpForWorker();
  }

  // forbid copying/moving
  Worker(Worker&&) = delete;
  Worker(const Worker&) = delete;
  auto operator=(Worker&&) -> Worker& = delete;
  auto operator=(const Worker& obj) -> Worker& = delete;

  /*##########################################################################*
   * Public destructors
   *##########################################################################*/

  /**
   * @brief Destroy the Worker object.
   *
   */
  ~Worker() { target_.TearDownForWorker(); }

  /*##########################################################################*
   * Public utility functions
   *##########################################################################*/

  /**
   * @brief Measure and store execution time for each operation.
   *
   * If `interval` is positive, results are recorded for each interval of
   * [`base` + k * `interval`, `base` + (k + 1) * `interval`). Each operation is
   * recorded in the interval where the previous operation of this worker ended
   * (i.e., where the operation started).
   *
   * @param base The start time of the first interval.
   * @param interval The length of intervals (disabled if zero).
   */
  void
  Measure(  //
      const Clock_t::time_point base = {},
      const std::chrono::nanoseconds interval = {})
  {
    interval_ = interval;
    next_boundary_ = (interval_.count() > 0) ? base + interval_ : Clock_t::time_point::max();

    auto* cur = &result_.timeline.back();
    for (; iter_ && is_running_.load(kRelaxed); ++iter_) [[likely]] {
      const auto& [type, op] = *iter_;
      auto& sw = (*cur)[type];
      sw.Start();
      const auto cnt = target_.Execute(type, op);
      result_.end = sw.Stop(cnt);
      if (result_.end >= next_boundary_) [[unlikely]] {
        cur = AdvanceInterval();
      }
    }
  }

  /**
   * @return Measurement results summed over all the intervals.
   */
  [[nodiscard]]
  auto
  GetMeasurements() const  //
      -> StopWatches
  {
    StopWatches sum{};
    for (const auto& sws : result_.timeline) {
      for (size_t i = 0; i < OPType::kTotalNum; ++i) {
        sum[i] += sws[i];
      }
    }
    return sum;
  }

  /**
   * @return Measurement results for each interval (moved from this worker).
   */
  [[nodiscard]]
  auto
  MoveResult()  //
      -> Result
  {
    return std::move(result_);
  }

 private:
  /*##########################################################################*
   * Internal utilities
   *##########################################################################*/

  /**
   * @brief Append intervals until the last end time is in the last one.
   *
   * @return Stopwatches for the last interval.
   */
  auto
  AdvanceInterval()  //
      -> StopWatches*
  {
    while (result_.end >= next_boundary_) {
      result_.timeline.emplace_back();
      next_boundary_ += interval_;
    }
    return &result_.timeline.back();
  }

  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief A reference for monitoring a running state.
  const std::atomic_bool& is_running_{};

  /// @brief A benchmark target.
  Target& target_{};

  /// @brief Operation data to be executed by this worker.
  OperationEngine& op_engine_{};

  /// @brief The iterator of an operation queue.
  OperationEngine::OPIter iter_{};

  /// @brief Measurement results.
  Result result_{std::deque<StopWatches>(1), {}};

  /// @brief The length of intervals (zero if timelines are disabled).
  std::chrono::nanoseconds interval_{};

  /// @brief The end of the current interval.
  Clock_t::time_point next_boundary_{Clock_t::time_point::max()};
};

}  // namespace dbgroup::benchmark::component

#endif  // DBGROUP_BENCHMARK_COMPONENT_WORKER_HPP_
