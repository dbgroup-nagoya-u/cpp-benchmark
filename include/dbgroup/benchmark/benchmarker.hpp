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

#ifndef DBGROUP_BENCHMARK_BENCHMARKER_HPP_
#define DBGROUP_BENCHMARK_BENCHMARKER_HPP_

// C++ standard libraries
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <format>
#include <functional>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

// our libraries
#include <dbgroup/benchmark/stop_watch.hpp>
#include <dbgroup/constants.hpp>
#include <dbgroup/lock/utility.hpp>
#include <dbgroup/thread/affinity.hpp>

// local sources
#include "dbgroup/benchmark/component/memory.hpp"
#include "dbgroup/benchmark/component/numeric_locale.hpp"
#include "dbgroup/benchmark/component/worker.hpp"
#include "dbgroup/benchmark/utility.hpp"

namespace dbgroup::benchmark
{
/**
 * @brief A class to run benchmark.
 *
 * @tparam Target An actual target implementation.
 * @tparam OperationEngine A class to generate operations.
 */
template <TargetClass Target, OPEngineClass OperationEngine>
class Benchmarker
{
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using OPType = OperationEngine::OPType;
  using Worker = component::Worker<Target, OperationEngine>;
  using StopWatches = typename Worker::StopWatches;
  using WorkerResult = typename Worker::Result;
  using Segment = typename Worker::Segment;
  using Clock_t = StopWatch::Clock_t;
  using AffinityPolicy = ::dbgroup::thread::AffinityPolicy;

  /// @brief An additional metric registered by a builder (defined below).
  struct Metric;

 public:
  /*##########################################################################*
   * Builder
   *##########################################################################*/

  class Builder
  {
   public:
    /*########################################################################*
     * Public constructors and assignment operators
     *########################################################################*/

    /**
     * @param target A reference to an actual target implementation.
     * @param target_name The name of a benchmarking target.
     * @param op_engine A reference to a operation generator.
     */
    Builder(  //
        Target& target,
        std::string target_name,
        OperationEngine& op_engine)
        : target_{target}
        , target_name_{std::move(target_name)}
        , op_engine_{op_engine}
    {
    }

    Builder(const Builder&) = delete;
    Builder(Builder&&) = delete;

    auto operator=(const Builder& obj) -> Builder& = delete;
    auto operator=(Builder&&) -> Builder& = delete;

    /*########################################################################*
     * Public destructors
     *########################################################################*/

    ~Builder() = default;

    /*########################################################################*
     * Public APIs
     *########################################################################*/

    /**
     * @return A benchmarker.
     * @throws std::invalid_argument if the number of worker threads is zero.
     * @throws std::invalid_argument if the interval of timelines is negative.
     * @throws std::invalid_argument if warm-up phases are given but `OPIter`
     * does not have `GetPhase`.
     * @throws std::invalid_argument if a memory baseline is given but
     * timelines are disabled.
     */
    [[nodiscard]]
    auto
    Build() const  //
        -> std::unique_ptr<Benchmarker>
    {
      if (thread_num_ == 0) {
        throw std::invalid_argument{"The number of worker threads must be positive."};
      }
      if (timeline_interval_.count() < 0) {
        throw std::invalid_argument{"The interval of timelines must not be negative."};
      }
      if (warm_up_phase_num_ > 0 && !PhasedOPIter<typename OperationEngine::OPIter>) {
        throw std::invalid_argument{"Warm-up phases require OPIter::GetPhase."};
      }
      if (memory_baseline_ && timeline_interval_.count() == 0) {
        throw std::invalid_argument{"Memory timelines require a positive timeline interval."};
      }
      return std::unique_ptr<Benchmarker>{
          new Benchmarker{target_, target_name_, op_engine_, thread_num_, target_latency_,
                          timeout_in_sec_, rand_seed_, affinity_, timeline_interval_,
                          memory_baseline_, warm_up_phase_num_, output_as_csv_, metrics_}};
    }

    /**
     * @param thread_num The number of worker threads.
     * @return Oneself.
     */
    constexpr auto
    SetThreadNum(                          //
        const size_t thread_num) noexcept  //
        -> Builder&
    {
      thread_num_ = thread_num;
      return *this;
    }

    /**
     * @param target_latency A set of percentiles for measuring latency.
     * @return Oneself.
     */
    constexpr auto
    SetTargetLatency(                                 //
        std::vector<double> target_latency) noexcept  //
        -> Builder&
    {
      target_latency_ = std::move(target_latency);
      return *this;
    }

    /**
     * @param timeout_in_sec Seconds to timeout.
     * @return Oneself.
     */
    constexpr auto
    SetTimeOut(                                //
        const size_t timeout_in_sec) noexcept  //
        -> Builder&
    {
      timeout_in_sec_ = timeout_in_sec;
      return *this;
    }

    /**
     * @param rand_seed A base random seed.
     * @return Oneself.
     */
    constexpr auto
    SetRandomSeed(                        //
        const size_t rand_seed) noexcept  //
        -> Builder&
    {
      rand_seed_ = rand_seed;
      return *this;
    }

    /**
     * @brief Pin worker threads to logical CPUs.
     *
     * Each worker pins itself before `Target::SetUpForWorker`, so its
     * thread-local data are allocated on its NUMA node. If there are more
     * workers than logical CPUs, the remaining workers are pinned in the same
     * order again. On platforms without CPU topology (e.g., other than Linux),
     * workers are not pinned.
     *
     * @param policy An affinity policy (`kNone` by default).
     * @return Oneself.
     */
    constexpr auto
    SetAffinity(                               //
        const AffinityPolicy policy) noexcept  //
        -> Builder&
    {
      affinity_ = policy;
      return *this;
    }

    /**
     * @brief Output throughput and latency for each interval in addition to
     * overall results.
     *
     * Intervals start when workers start measurement, and each operation is
     * counted in the interval where it starts. Throughput in each interval is
     * the number of executions divided by the length of the interval (i.e.,
     * wall-clock throughput). The time when the first worker finished is also
     * output because the remaining workers run with lower contention after it.
     *
     * @param interval The length of intervals (disabled if zero, by default).
     * @return Oneself.
     */
    constexpr auto
    SetTimelineInterval(                                    //
        const std::chrono::milliseconds interval) noexcept  //
        -> Builder&
    {
      timeline_interval_ = interval;
      return *this;
    }

    /**
     * @brief Output memory usage for each interval of timelines.
     *
     * The main thread reads the resident set size (RSS) of this process at the
     * start of measurement and the end of each interval, and outputs it after
     * subtracting a given baseline and the memory of stopwatches allocated by
     * workers for each interval. Before measurement, freed memory is returned
     * to the OS if possible (i.e., `malloc_trim` with glibc), so that the RSS
     * excludes memory released during the construction of a target.
     *
     * @param baseline The RSS before constructing a target, which is given by
     * `ReadMemoryUsage`.
     * @return Oneself.
     * @note This requires timelines (i.e., `SetTimelineInterval`).
     */
    constexpr auto
    SetMemoryBaseline(                     //
        const uint64_t baseline) noexcept  //
        -> Builder&
    {
      memory_baseline_ = baseline;
      return *this;
    }

    /**
     * @brief Exclude warm-up phases from overall results.
     *
     * Phases [0, `phase_num`) given by `OPIter::GetPhase` are regarded as
     * warm-up and excluded from overall throughput and latency, while results
     * for each phase and timelines include them.
     *
     * @param phase_num The number of warm-up phases (zero by default).
     * @return Oneself.
     */
    constexpr auto
    SetWarmUpPhaseNum(                    //
        const size_t phase_num) noexcept  //
        -> Builder&
    {
      warm_up_phase_num_ = phase_num;
      return *this;
    }

    /**
     * @return Oneself.
     */
    constexpr auto
    OutputAsCSV() noexcept  //
        -> Builder&
    {
      output_as_csv_ = true;
      return *this;
    }

    /**
     * @brief Add a metric output in addition to throughput and latency.
     *
     * A given function is called after measurement (i.e., after all the
     * workers have finished and `Target::PostProcess` has been called) in the
     * main thread, and its measurements are output after latency. Metrics are
     * output in the order of their addition.
     *
     * @param metric The name of a metric (e.g., `Memory`).
     * @param unit The unit of a metric for text outputs (e.g., `byte`).
     * @param func A function that returns measurements of a metric.
     * @return Oneself.
     * @throws std::invalid_argument if `func` is empty.
     */
    auto
    AddMetric(  //
        std::string metric,
        std::string unit,
        MetricFunc func)  //
        -> Builder&
    {
      if (func == nullptr) {
        throw std::invalid_argument{"A function for a metric must not be empty."};
      }
      metrics_.push_back(Metric{std::move(metric), std::move(unit), std::move(func)});
      return *this;
    }

   private:
    /*########################################################################*
     * Internal member variables
     *########################################################################*/

    /// @brief A benchmark target.
    Target& target_{};

    /// @brief The name of a benchmarking target.
    std::string target_name_{};

    /// @brief An target operation generator.
    OperationEngine& op_engine_{};

    /// @brief The number of worker threads.
    size_t thread_num_{1};

    /// @brief Targets for calculating percentile latency.
    std::vector<double> target_latency_{kDefaultTargetLatency.begin(), kDefaultTargetLatency.end()};

    /// @brief Seconds to timeout.
    size_t timeout_in_sec_{3600};

    /// @brief A base random seed.
    size_t rand_seed_{std::random_device{}()};

    /// @brief An affinity policy for pinning worker threads.
    AffinityPolicy affinity_{AffinityPolicy::kNone};

    /// @brief A flat to output measured results as CSV or TXT.
    bool output_as_csv_{false};

    /// @brief The length of intervals for timelines (disabled if zero).
    std::chrono::milliseconds timeline_interval_{};

    /// @brief The RSS before constructing a target (memory timelines are
    /// disabled if empty).
    std::optional<uint64_t> memory_baseline_{};

    /// @brief The number of warm-up phases.
    size_t warm_up_phase_num_{};

    /// @brief Additional metrics.
    std::vector<Metric> metrics_{};
  };

  /*##########################################################################*
   * Public constructors and assignment operators
   *##########################################################################*/

  Benchmarker(const Benchmarker&) = delete;
  Benchmarker(Benchmarker&&) = delete;

  auto operator=(const Benchmarker& obj) -> Benchmarker& = delete;
  auto operator=(Benchmarker&&) -> Benchmarker& = delete;

  /*##########################################################################*
   * Public destructors
   *##########################################################################*/

  ~Benchmarker() = default;

  /*##########################################################################*
   * Public utility functions
   *##########################################################################*/

  /**
   * @brief Run benchmark and output results to stdout.
   *
   * @throws std::runtime_error if the CPU topology has an invalid format.
   * @throws Any exception thrown in worker threads (including pinning them) or
   * the target's pre/post processing. If several exceptions occur, the first one detected is
   * rethrown after all the worker threads have been joined.
   * @throws Any exception thrown by functions of additional metrics. In this
   * case, no results are output.
   */
  void
  Run()
  {
    Log("*** START " + target_name_ + " ***");
    /*------------------------------------------------------------------------*
     * Preparation of benchmark workers
     *------------------------------------------------------------------------*/
    Log("...Prepare workers for benchmarking.");
    const auto& placement = PreparePlacement();
    if (warm_up_phase_num_ > 0) {
      Log("...Exclude warm-up phases [0, " + std::to_string(warm_up_phase_num_) + ").");
    }
    is_running_.store(true, kRelaxed);
    ready_for_benchmarking_.store(false, kRelaxed);
    worker_cnt_.store(0, kRelaxed);
    segment_cnt_.store(0, kRelaxed);

    std::exception_ptr err{};
    auto keep_first_error = [&]() {
      if (!err) {
        err = std::current_exception();
      }
      is_running_.store(false, kRelaxed);  // interrupt the other workers
    };

    std::vector<std::future<WorkerResult>> result_futures{};
    result_futures.reserve(thread_num_);
    std::vector<std::thread> workers{};
    workers.reserve(thread_num_);

    // create workers in each thread
    std::mt19937_64 rand{rand_seed_};
    try {
      for (size_t thd_id = 0; thd_id < thread_num_; ++thd_id) {
        std::promise<WorkerResult> res_p{};
        auto future = res_p.get_future();
        workers.emplace_back(&Benchmarker::RunWorker, this,  //
                             std::move(res_p), thd_id, rand(), std::cref(placement));
        result_futures.emplace_back(std::move(future));
      }
    } catch (...) {
      keep_first_error();  // e.g., failed to create a thread
    }
    while (worker_cnt_.load(kAcquire) < workers.size()) {
      // wait for all workers to be created
      std::this_thread::yield();
    }

    /*------------------------------------------------------------------------*
     * Measuring throughput/latency
     *------------------------------------------------------------------------*/
    auto preprocessed = false;
    if (is_running_.load(kRelaxed)) {  // no worker has failed in preparation
      try {
        target_.PreProcess();
        preprocessed = true;
      } catch (...) {
        keep_first_error();
      }
    }

    std::vector<WorkerResult> results{};
    results.reserve(thread_num_);

    auto memory_timeline = StartMemoryTimeline();

    Log("...Run workers.");
    start_time_ = Clock_t::now();  // published to workers with the flag below
    ready_for_benchmarking_.store(true, kRelease);
    const auto wake_up = start_time_ + timeout_in_sec_;

    SampleMemoryUsage(result_futures, wake_up, memory_timeline);
    for (auto& future : result_futures) {
      const auto status = future.wait_until(wake_up);
      if (status != std::future_status::ready && is_running_.load(kRelaxed)) {
        Log("...Interrupting workers.");
        is_running_.store(false, kRelaxed);
      }
      try {
        results.emplace_back(future.get());  // rethrow an exception in the worker
      } catch (...) {
        keep_first_error();
      }
    }

    if (preprocessed) {
      try {
        target_.PostProcess();
      } catch (...) {
        keep_first_error();
      }
    }
    ready_for_benchmarking_.store(false, kRelease);
    for (auto& t : workers) {
      t.join();
    }
    if (err) {
      Log("...Abort running due to an exception.");
      std::rethrow_exception(err);
    }

    /*------------------------------------------------------------------------*
     * Output benchmark results
     *------------------------------------------------------------------------*/
    Log("...Finish running.");

    // measure additional metrics before outputs to avoid partial results
    std::vector<std::vector<Measurement>> measurements{};
    measurements.reserve(metrics_.size());
    for (const auto& metric : metrics_) {
      measurements.emplace_back(metric.func());
    }

    auto [timeline, phases, end, first_end] = MergeResults(results);
    const auto& stop_watches = SumMeasuredPhases(phases);

    Log("");
    LogThroughput(stop_watches);
    Log("");
    LogLatency(stop_watches);
    if constexpr (PhasedOPIter<typename OperationEngine::OPIter>) {
      Log("");
      LogPhaseThroughput(phases);
      LogPhaseLatency(phases);
    }
    if (timeline_interval_.count() > 0) {
      const auto& ends = ComputeIntervalEnds(timeline, end);
      Log("");
      LogThroughputTimeline(timeline, ends, first_end);
      LogLatencyTimeline(timeline, ends);
    }
    LogMemoryTimeline(memory_timeline);
    LogMetrics(measurements);
    Log("\n*** FINISH ***\n");
  }

 private:
  /*##########################################################################*
   * Internal constants
   *##########################################################################*/

  /// @brief The ratio of a short last interval to be merged into the previous
  /// one (e.g., a fraction after a timeout that is a multiple of intervals).
  static constexpr double kShortIntervalRatio = 0.1;

  /*##########################################################################*
   * Internal types
   *##########################################################################*/

  /**
   * @brief Results of all the workers.
   */
  struct MergedResults {
    /// @brief Stopwatches for each interval (including all the phases).
    std::deque<StopWatches> timeline{};

    /// @brief Stopwatches for each phase.
    std::map<size_t, StopWatches> phases{};

    /// @brief The end time of the last operation.
    Clock_t::time_point end{};

    /// @brief The time when the first worker finished (the maximum if none).
    Clock_t::time_point first_end{Clock_t::time_point::max()};
  };

  /**
   * @brief Memory usage at a time during measurement.
   */
  struct MemorySample {
    /// @brief Seconds from the start of measurement.
    double time{};

    /// @brief The RSS without the baseline and stopwatches of workers, which
    /// may be negative if memory used before the construction is released.
    int64_t bytes{};
  };

  /**
   * @brief An additional metric registered by a builder.
   */
  struct Metric {
    /// @brief The name of this metric (e.g., `Memory`).
    std::string name{};

    /// @brief The unit of this metric for text outputs (e.g., `byte`).
    std::string unit{};

    /// @brief A function that returns measurements of this metric.
    MetricFunc func{};
  };

  /*##########################################################################*
   * Internal constructors
   *##########################################################################*/

  /**
   * @brief Construct a new Benchmarker object.
   *
   * @param target A reference to an actual target implementation.
   * @param target_name The name of a benchmarking target.
   * @param op_engine A reference to a operation generator.
   * @param thread_num The number of worker threads.
   * @param target_latency A set of percentiles for measuring latency.
   * @param timeout_in_sec Seconds to timeout.
   * @param rand_seed A base random seed.
   * @param affinity An affinity policy for pinning worker threads.
   * @param timeline_interval The length of intervals for timelines.
   * @param memory_baseline The RSS before constructing a target (memory
   * timelines are disabled if empty).
   * @param warm_up_phase_num The number of warm-up phases.
   * @param output_as_csv A flag to output benchmarking results as CSV or TEXT.
   * @param metrics Additional metrics.
   */
  Benchmarker(  //
      Target& target,
      std::string target_name,
      OperationEngine& op_engine,
      const size_t thread_num,
      std::vector<double> target_latency,
      const size_t timeout_in_sec,
      const size_t rand_seed,
      const AffinityPolicy affinity,
      const std::chrono::milliseconds timeline_interval,
      const std::optional<uint64_t> memory_baseline,
      const size_t warm_up_phase_num,
      const bool output_as_csv,
      std::vector<Metric> metrics)
      : target_{target}
      , target_name_{std::move(target_name)}
      , op_engine_{op_engine}
      , thread_num_{thread_num}
      , target_latency_{std::move(target_latency)}
      , rand_seed_{rand_seed}
      , timeout_in_sec_{timeout_in_sec}
      , affinity_{affinity}
      , timeline_interval_{timeline_interval}
      , memory_baseline_{memory_baseline}
      , warm_up_phase_num_{warm_up_phase_num}
      , output_as_csv_{output_as_csv}
      , metrics_{std::move(metrics)}
  {
  }

  /*##########################################################################*
   * Internal utility functions
   *##########################################################################*/

  /**
   * @param sw A measurement summary.
   * @return Throughput [Ops/s].
   */
  [[nodiscard]]
  constexpr auto
  GetThroughput(                           //
      const StopWatch& sw) const noexcept  //
      -> double
  {
    const auto exec_num = static_cast<double>(sw.GetExecNum());
    const auto avg_sec = (static_cast<double>(sw.GetExecTime()) / thread_num_) / 1E9;
    return exec_num / avg_sec;
  }

  /**
   * @brief Compute logical CPUs for pinning workers and log the decision.
   *
   * @return The IDs of logical CPUs (empty if workers are not pinned).
   */
  [[nodiscard]]
  auto
  PreparePlacement() const  //
      -> std::vector<size_t>
  {
    if (affinity_ == AffinityPolicy::kNone) return {};

    auto placement = ::dbgroup::thread::CPUTopology::Load().GetPlacement(affinity_);
    if (placement.empty()) {
      Log("...Skip pinning workers: CPU topology is unavailable.");
    } else {
      Log("...Pin workers (" + std::string{::dbgroup::thread::ToString(affinity_)} + ").");
    }
    return placement;
  }

  /**
   * @brief Run a worker thread to measure throughput or latency.
   *
   * @param result_p A promise of a worker pointer that holds benchmarking results.
   * @param thread_id A unique thread ID.
   * @param rand_seed A random seed.
   * @param placement The IDs of logical CPUs for pinning workers (empty if
   * workers are not pinned).
   * @note If this worker throws an exception, it is stored in `result_p` and
   * interrupts the other workers.
   */
  void
  RunWorker(  //
      std::promise<WorkerResult> result_p,
      const size_t thread_id,
      const size_t rand_seed,
      const std::vector<size_t>& placement)
  {
    auto is_counted = false;
    try {
      if (!placement.empty()) {
        // pin this thread before preparation for NUMA-local allocation
        ::dbgroup::thread::PinCurrentThread(placement[thread_id % placement.size()]);
      }
      auto* segment_cnt = memory_baseline_ ? &segment_cnt_ : nullptr;
      Worker worker{target_, op_engine_, is_running_, thread_id, rand_seed, segment_cnt};
      worker_cnt_.fetch_add(1, kRelease);
      is_counted = true;
      while (!ready_for_benchmarking_.load(kAcquire)) {
        // the preparation has finished, so wait other workers
        CPP_UTILITY_SPINLOCK_HINT
      }

      worker.Measure(start_time_, timeline_interval_);
      result_p.set_value(worker.MoveResult());
    } catch (...) {
      is_running_.store(false, kRelaxed);  // interrupt the other workers
      if (!is_counted) {
        worker_cnt_.fetch_add(1, kRelease);  // release the main thread
      }
      result_p.set_exception(std::current_exception());
    }

    while (ready_for_benchmarking_.load(kAcquire)) {
      // the measurement has finished, so wait the main thread
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
  }

  /**
   * @return The RSS without the baseline and stopwatches allocated by workers.
   */
  [[nodiscard]]
  auto
  ReadNetMemoryUsage() const  //
      -> int64_t
  {
    const auto rss = static_cast<int64_t>(component::ReadResidentSize());
    const auto stopwatches = static_cast<int64_t>(segment_cnt_.load(kRelaxed) * sizeof(Segment));
    return rss - static_cast<int64_t>(memory_baseline_.value_or(0)) - stopwatches;
  }

  /**
   * @brief Return freed memory to the OS and read memory usage at the start of
   * measurement if memory timelines are enabled.
   *
   * @return Memory usage at the start (empty if memory timelines are disabled).
   */
  [[nodiscard]]
  auto
  StartMemoryTimeline() const  //
      -> std::vector<MemorySample>
  {
    if (!memory_baseline_) return {};

    component::ReleaseFreeMemory();
    return {MemorySample{0.0, ReadNetMemoryUsage()}};
  }

  /**
   * @brief Read memory usage at the end of each interval until all the workers
   * finish or the timeout if memory timelines are enabled.
   *
   * @param futures Results of workers.
   * @param wake_up The time of the timeout.
   * @param samples Memory usage to which samples are appended.
   */
  void
  SampleMemoryUsage(  //
      const std::vector<std::future<WorkerResult>>& futures,
      const Clock_t::time_point wake_up,
      std::vector<MemorySample>& samples) const
  {
    if (!memory_baseline_) return;

    using Sec = std::chrono::duration<double>;
    auto finished = [&futures] {
      return std::ranges::all_of(futures, [](const auto& f) {
        return f.wait_for(std::chrono::seconds{0}) == std::future_status::ready;
      });
    };

    for (auto next = start_time_ + timeline_interval_; next <= wake_up;
         next += timeline_interval_) {
      std::this_thread::sleep_until(next);
      if (finished()) break;
      const auto time = std::chrono::duration_cast<Sec>(next - start_time_).count();
      samples.emplace_back(time, ReadNetMemoryUsage());
    }
  }

  /**
   * @brief Merge results of workers for each interval and phase.
   *
   * @param results Results of workers (cleared to release memory).
   * @return Merged results.
   */
  [[nodiscard]]
  static auto
  MergeResults(                            //
      std::vector<WorkerResult>& results)  //
      -> MergedResults
  {
    MergedResults merged{};
    for (auto& [segments, end] : results) {
      for (const auto& [interval, phase, sws] : segments) {
        if (merged.timeline.size() <= interval) {
          merged.timeline.resize(interval + 1);
        }
        auto& timeline_sws = merged.timeline[interval];
        auto& phase_sws = merged.phases[phase];
        for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
          timeline_sws[op_id] += sws[op_id];
          phase_sws[op_id] += sws[op_id];
        }
      }
      merged.end = std::max(merged.end, end);
      if (end != Clock_t::time_point{}) {  // ignore workers without operations
        merged.first_end = std::min(merged.first_end, end);
      }
      segments = {};  // release memory
    }
    return merged;
  }

  /**
   * @param phases Stopwatches for each phase.
   * @return Stopwatches summed over phases other than warm-up ones.
   */
  [[nodiscard]]
  auto
  SumMeasuredPhases(                                      //
      const std::map<size_t, StopWatches>& phases) const  //
      -> StopWatches
  {
    StopWatches sum{};
    for (const auto& [phase, sws] : phases) {
      if (phase < warm_up_phase_num_) continue;
      for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
        sum[op_id] += sws[op_id];
      }
    }
    return sum;
  }

  /**
   * @brief Compute the end of each interval in seconds from the start.
   *
   * The last interval ends at the end of the last operation. If it has no
   * length, it is removed from a given timeline. If it is shorter than 10% of
   * the interval, it is merged into the previous one because its throughput is
   * unstable (e.g., only some workers remain after a timeout).
   *
   * @param timeline Stopwatches for each interval.
   * @param end The end time of the last operation.
   * @return The end of each interval.
   */
  [[nodiscard]]
  auto
  ComputeIntervalEnds(  //
      std::deque<StopWatches>& timeline,
      const Clock_t::time_point end) const  //
      -> std::vector<double>
  {
    using Sec = std::chrono::duration<double>;
    const auto interval = std::chrono::duration_cast<Sec>(timeline_interval_).count();
    const auto last = std::chrono::duration_cast<Sec>(end - start_time_).count();
    while (!timeline.empty() && last <= interval * static_cast<double>(timeline.size() - 1)) {
      timeline.pop_back();  // no operations start in empty intervals at the end
    }
    const auto size = static_cast<double>(timeline.size());
    if (timeline.size() >= 2 && last < interval * (size - 1 + kShortIntervalRatio)) {
      auto& prev = timeline[timeline.size() - 2];
      for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
        prev[op_id] += timeline.back()[op_id];
      }
      timeline.pop_back();
    }

    std::vector<double> ends{};
    ends.reserve(timeline.size());
    for (size_t k = 1; k < timeline.size(); ++k) {
      ends.emplace_back(interval * static_cast<double>(k));
    }
    if (!timeline.empty()) {
      ends.emplace_back(last);
    }
    return ends;
  }

  /**
   * @param results Stopwatches for each phase or interval.
   * @return The IDs of operations executed in any phase or interval.
   */
  [[nodiscard]]
  static auto
  ExecutedOPs(                                       //
      const std::ranges::input_range auto& results)  //
      -> std::vector<size_t>
  {
    std::vector<size_t> ops{};
    for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
      if (std::ranges::any_of(
              results, [op_id](const StopWatches& sws) { return static_cast<bool>(sws[op_id]); })) {
        ops.emplace_back(op_id);
      }
    }
    return ops;
  }

  /**
   * @brief Compute a throughput score and output it to stdout.
   *
   * @param results benchmarking results.
   */
  void
  LogThroughput(  //
      const StopWatches& stop_watches) const
  {
    auto output = [&](const StopWatch& sw, const std::string_view type_name) {
      const auto throughput = GetThroughput(sw);
      if (output_as_csv_) {
        Print("Throughput,{},Avg,{:f}\n", type_name, throughput);
      } else {
        Print("  {:10}: {:17.2Lf}\n", type_name, throughput);
      }
    };

    Log("Throughput [OPS/s]:");
    StopWatch total{};
    for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
      const auto& sw = stop_watches[op_id];
      if (!sw) continue;

      const auto type_name = OperationEngine::EnumToString(static_cast<OPType>(op_id));
      output(sw, type_name);
      total += sw;
    }
    if (total) {
      output(total, "Total");
    }
  }

  /**
   * @brief Compute percentile latency and output it to stdout.
   *
   * @param results benchmarking results.
   */
  void
  LogLatency(  //
      const StopWatches& stop_watches) const
  {
    constexpr size_t kPercent = 100;

    auto output = [&](const StopWatch& sw, const std::string_view type_name) {
      Log(std::format("  {}:", type_name));
      for (const auto q : target_latency_) {
        if (output_as_csv_) {
          Print("Latency,{},{:g},{}\n", type_name, q, sw.Quantile(q));
        } else {
          Print("    {:6.2f}: {:15L}\n", kPercent * q, sw.Quantile(q));
        }
      }
    };

    Log("Percentile Latency [ns]:");
    StopWatch total{};
    for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
      const auto& sw = stop_watches[op_id];
      if (!sw) continue;

      const auto type_name = OperationEngine::EnumToString(static_cast<OPType>(op_id));
      output(sw, type_name);
      total += sw;
    }
    if (total) {
      output(total, "Total");
    }
  }

  /**
   * @brief Output throughput for each phase to stdout.
   *
   * In text format, only total throughput is output.
   *
   * @param phases Stopwatches for each phase.
   */
  void
  LogPhaseThroughput(  //
      const std::map<size_t, StopWatches>& phases) const
  {
    constexpr auto* kCsvFormat = "PhaseThroughput,{},{},{:f}\n";

    const auto& executed = ExecutedOPs(std::views::values(phases));
    Log("Throughput by Phase [OPS/s]:");
    for (const auto& [phase, sws] : phases) {
      StopWatch total{};
      for (const auto op_id : executed) {
        total += sws[op_id];
        if (output_as_csv_) {
          const auto type_name = OperationEngine::EnumToString(static_cast<OPType>(op_id));
          Print(kCsvFormat, type_name, phase, sws[op_id] ? GetThroughput(sws[op_id]) : 0.0);
        }
      }
      const auto throughput = total ? GetThroughput(total) : 0.0;
      if (output_as_csv_) {
        Print(kCsvFormat, "Total", phase, throughput);
      } else {
        const auto label = std::to_string(phase) + (phase < warm_up_phase_num_ ? " (warm-up)" : "");
        Print("  {:14}: {:17.2Lf}\n", label, throughput);
      }
    }
  }

  /**
   * @brief Output percentile latency for each phase to stdout in CSV.
   *
   * Phases without executions of an operation are skipped.
   *
   * @param phases Stopwatches for each phase.
   */
  void
  LogPhaseLatency(  //
      const std::map<size_t, StopWatches>& phases) const
  {
    if (!output_as_csv_) return;

    auto output = [&](const StopWatch& sw, const std::string_view type_name, const size_t phase) {
      for (const auto q : target_latency_) {
        Print("PhaseLatency({:g}),{},{},{}\n", q, type_name, phase, sw.Quantile(q));
      }
    };

    for (const auto& [phase, sws] : phases) {
      StopWatch total{};
      for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
        const auto& sw = sws[op_id];
        if (!sw) continue;

        output(sw, OperationEngine::EnumToString(static_cast<OPType>(op_id)), phase);
        total += sw;
      }
      if (total) {
        output(total, "Total", phase);
      }
    }
  }

  /**
   * @brief Output throughput for each interval to stdout.
   *
   * In text format, only total throughput is output.
   *
   * @param timeline Stopwatches for each interval.
   * @param ends The end of each interval in seconds from the start.
   * @param first_end The time when the first worker finished.
   */
  void
  LogThroughputTimeline(  //
      const std::deque<StopWatches>& timeline,
      const std::vector<double>& ends,
      const Clock_t::time_point first_end) const
  {
    constexpr auto* kCsvFormat = "ThroughputTimeline,{},{:.3f},{:f}\n";

    const auto& executed = ExecutedOPs(timeline);
    Log("Throughput Timeline [OPS/s]:");
    double prev = 0.0;
    for (size_t k = 0; k < timeline.size(); ++k) {
      const auto len = ends[k] - prev;
      prev = ends[k];
      size_t total = 0;
      for (const auto op_id : executed) {
        const auto exec_num = timeline[k][op_id].GetExecNum();
        total += exec_num;
        if (output_as_csv_) {
          const auto type_name = OperationEngine::EnumToString(static_cast<OPType>(op_id));
          Print(kCsvFormat, type_name, ends[k], static_cast<double>(exec_num) / len);
        }
      }
      const auto throughput = static_cast<double>(total) / len;
      if (output_as_csv_) {
        Print(kCsvFormat, "Total", ends[k], throughput);
      } else {
        Print("  {:8.3f} s: {:17.2Lf}\n", ends[k], throughput);
      }
    }

    // the end of intervals where all the workers were running
    if (first_end != Clock_t::time_point::max()) {
      using Sec = std::chrono::duration<double>;
      const auto sec = std::chrono::duration_cast<Sec>(first_end - start_time_).count();
      if (output_as_csv_) {
        Print("FirstWorkerEnd,Total,Time,{:.3f}\n", sec);
      } else {
        Print("  (the first worker finished at {:.3f} s)\n", sec);
      }
    }
  }

  /**
   * @brief Output percentile latency for each interval to stdout in CSV.
   *
   * Intervals without executions of an operation are skipped.
   *
   * @param timeline Stopwatches for each interval.
   * @param ends The end of each interval in seconds from the start.
   */
  void
  LogLatencyTimeline(  //
      const std::deque<StopWatches>& timeline,
      const std::vector<double>& ends) const
  {
    if (!output_as_csv_) return;

    auto output = [&](const StopWatch& sw, const std::string_view type_name, const double end) {
      for (const auto q : target_latency_) {
        Print("LatencyTimeline({:g}),{},{:.3f},{}\n", q, type_name, end, sw.Quantile(q));
      }
    };

    for (size_t k = 0; k < timeline.size(); ++k) {
      StopWatch total{};
      for (size_t op_id = 0; op_id < OPType::kTotalNum; ++op_id) {
        const auto& sw = timeline[k][op_id];
        if (!sw) continue;

        output(sw, OperationEngine::EnumToString(static_cast<OPType>(op_id)), ends[k]);
        total += sw;
      }
      if (total) {
        output(total, "Total", ends[k]);
      }
    }
  }

  /**
   * @brief Output memory usage for each interval to stdout if memory timelines
   * are enabled.
   *
   * @param samples Memory usage at the start and the end of each interval.
   */
  void
  LogMemoryTimeline(  //
      const std::vector<MemorySample>& samples) const
  {
    if (!memory_baseline_) return;

    Log("");
    Log("Memory Timeline [byte]:");
    for (const auto& [time, bytes] : samples) {
      if (output_as_csv_) {
        Print("MemoryTimeline,RSS,{:.3f},{}\n", time, bytes);
      } else {
        Print("  {:8.3f} s: {:17L}\n", time, bytes);
      }
    }
  }

  /**
   * @brief Output measurements of additional metrics to stdout.
   *
   * @param measurements Measurements of each metric.
   */
  void
  LogMetrics(  //
      const std::vector<std::vector<Measurement>>& measurements) const
  {
    auto output = [&](const std::string& name, const std::string& label, const Measurement& m) {
      if (const auto* val = std::get_if<uint64_t>(&m.value)) {
        if (output_as_csv_) {
          Print("{},{},{},{}\n", name, m.op, m.stat, *val);
        } else {
          Print("  {:10}: {:17L}\n", label, *val);
        }
      } else {
        const auto fval = std::get<double>(m.value);
        if (output_as_csv_) {
          Print("{},{},{},{:.15g}\n", name, m.op, m.stat, fval);
        } else {
          Print("  {:10}: {:17.2Lf}\n", label, fval);
        }
      }
    };

    for (size_t i = 0; i < metrics_.size(); ++i) {
      const auto& [name, unit, func] = metrics_[i];
      const auto& ms = measurements[i];
      if (ms.empty()) continue;

      // show statistics in text only if they differ in a metric
      const auto show_stat =
          std::ranges::any_of(ms, [&](const auto& m) { return m.stat != ms.front().stat; });
      std::string header{name};
      if (!unit.empty()) {
        header.append(" [").append(unit).append("]");
      }
      Log("");
      Log(header.append(":"));
      for (const auto& m : ms) {
        std::string label{m.op};
        if (show_stat) {
          label.append(" (").append(m.stat).append(")");
        }
        output(name, label, m);
      }
    }
  }

  /**
   * @brief Log a message to stdout if the output mode is `text`.
   *
   * @param message An output message.
   */
  void
  Log(  //
      const std::string& message) const
  {
    if (!output_as_csv_) {
      std::cout << message << "\n";
    }
  }

  /**
   * @brief Output formatted values to stdout.
   *
   * The `L` option in replacement fields (e.g., `{:17.2Lf}`) separates every
   * three digits by commas regardless of the global locale.
   *
   * @tparam Args Types of values.
   * @param fmt A format string.
   * @param args Values to be formatted.
   */
  template <class... Args>
  static void
  Print(  //
      const std::format_string<Args...> fmt,
      Args&&... args)
  {
    std::cout << std::format(component::GetNumericLocale(), fmt, std::forward<Args>(args)...);
  }

  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief A benchmark target.
  Target& target_{};

  /// @brief The name of a benchmarking target.
  std::string target_name_{};

  /// @brief An target operation generator.
  OperationEngine& op_engine_{};

  /// @brief The number of worker threads.
  const size_t thread_num_{};

  /// @brief Targets for calculating percentile latency.
  const std::vector<double> target_latency_{};

  /// @brief A base random seed.
  const size_t rand_seed_{};

  /// @brief The number of benchmark-ready workers.
  std::atomic_size_t worker_cnt_{};

  /// @brief The number of segments allocated by workers (counted only for
  /// memory timelines).
  std::atomic_size_t segment_cnt_{};

  /// @brief A flag for waking up worker threads.
  std::atomic_bool ready_for_benchmarking_{};

  /// @brief A flag for interrupting workers.
  std::atomic_bool is_running_{};

  /// @brief Seconds to timeout.
  const std::chrono::seconds timeout_in_sec_{};

  /// @brief An affinity policy for pinning worker threads.
  const AffinityPolicy affinity_{};

  /// @brief The length of intervals for timelines (disabled if zero).
  const std::chrono::nanoseconds timeline_interval_{};

  /// @brief The RSS before constructing a target (memory timelines are
  /// disabled if empty).
  const std::optional<uint64_t> memory_baseline_{};

  /// @brief The number of warm-up phases.
  const size_t warm_up_phase_num_{};

  /// @brief The start time of measurement.
  Clock_t::time_point start_time_{};

  /// @brief A flat to output measured results as CSV or TXT.
  const bool output_as_csv_{};

  /// @brief Additional metrics.
  const std::vector<Metric> metrics_{};
};

}  // namespace dbgroup::benchmark

#endif  // DBGROUP_BENCHMARK_BENCHMARKER_HPP_
