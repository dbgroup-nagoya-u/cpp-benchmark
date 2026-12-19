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
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <deque>
#include <utility>

// our libraries
#include <dbgroup/benchmark/stop_watch.hpp>
#include <dbgroup/constants.hpp>

// local sources
#include "dbgroup/benchmark/utility.hpp"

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
  using OPIter = OperationEngine::OPIter;
  using Clock_t = StopWatch::Clock_t;

 public:
  /*##########################################################################*
   * Public types
   *##########################################################################*/

  /// @brief Stopwatches for each operation type.
  using StopWatches = std::array<StopWatch, OPType::kTotalNum>;

  /**
   * @brief Measurement results in an interval and a phase.
   */
  struct Segment {
    /// @brief The ID of an interval (always zero if timelines are disabled).
    size_t interval{};

    /// @brief The ID of a phase (always zero without `OPIter::GetPhase`).
    size_t phase{};

    /// @brief Stopwatches for each operation type.
    StopWatches sws{};
  };

  /**
   * @brief Measurement results of a worker.
   */
  struct Result {
    /// @brief Results in ascending order of intervals, which are split when
    /// phases change.
    std::deque<Segment> segments{};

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
   * @param thread_id A unique thread ID.
   * @param rand_seed A random seed.
   * @param segment_cnt A counter of segments allocated by workers (ignored if
   * null), which is shared among workers for estimating their memory usage.
   */
  Worker(  //
      Target& target,
      OperationEngine& ops_engine,
      const std::atomic_bool& is_running,
      const size_t thread_id,
      const size_t rand_seed,
      std::atomic_size_t* segment_cnt = nullptr)
      : is_running_{is_running}
      , target_{target}
      , op_engine_{ops_engine}
      , iter_{op_engine_.GetOPIter(thread_id, rand_seed)}
      , segment_cnt_{segment_cnt}
  {
    CountSegment();  // the first segment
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
   * (i.e., where the operation started). If `OPIter` has `GetPhase`, results
   * are also split by phases.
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

    auto* cur = &result_.segments.back().sws;
    for (; iter_ && is_running_.load(kRelaxed); ++iter_) [[likely]] {
      if constexpr (PhasedOPIter<OPIter>) {
        if (const size_t phase = iter_.GetPhase(); phase != phase_) [[unlikely]] {
          phase_ = phase;
          cur = AddSegment();
        }
      }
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
    for (const auto& seg : result_.segments) {
      for (size_t i = 0; i < OPType::kTotalNum; ++i) {
        sum[i] += seg.sws[i];
      }
    }
    return sum;
  }

  /**
   * @return Measurement results for each interval and phase (moved from this
   * worker).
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
      result_.segments.emplace_back(++interval_id_, phase_);
      CountSegment();
      next_boundary_ += interval_;
    }
    return &result_.segments.back().sws;
  }

  /**
   * @brief Start a segment for the current phase in the current interval.
   *
   * @return Stopwatches for the new segment.
   */
  auto
  AddSegment()  //
      -> StopWatches*
  {
    auto& last = result_.segments.back();
    if (std::ranges::none_of(last.sws, [](const StopWatch& sw) { return static_cast<bool>(sw); })) {
      last.phase = phase_;  // reuse an empty segment
    } else {
      result_.segments.emplace_back(interval_id_, phase_);
      CountSegment();
    }
    return &result_.segments.back().sws;
  }

  /**
   * @brief Count a new segment if a counter is given.
   */
  void
  CountSegment() noexcept
  {
    if (segment_cnt_) {
      segment_cnt_->fetch_add(1, kRelaxed);
    }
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
  Result result_{std::deque<Segment>(1), {}};

  /// @brief The ID of the current interval.
  size_t interval_id_{};

  /// @brief The ID of the current phase.
  size_t phase_{};

  /// @brief The length of intervals (zero if timelines are disabled).
  std::chrono::nanoseconds interval_{};

  /// @brief The end of the current interval.
  Clock_t::time_point next_boundary_{Clock_t::time_point::max()};

  /// @brief A counter of segments shared among workers (null if not counted).
  std::atomic_size_t* segment_cnt_{};
};

}  // namespace dbgroup::benchmark::component

#endif  // DBGROUP_BENCHMARK_COMPONENT_WORKER_HPP_
