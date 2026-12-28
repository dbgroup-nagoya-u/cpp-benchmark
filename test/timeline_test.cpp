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
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

// external libraries
#include <gtest/gtest.h>

// our libraries
#include <dbgroup/benchmark/stop_watch.hpp>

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

using ::std::chrono::milliseconds;

/// @brief The number of threads for testing.
constexpr size_t kThreadNum = DBGROUP_TEST_THREAD_NUM;

/// @brief A flag for ThreadSanitizer, whose shadow memory inflates the RSS.
#if defined(__SANITIZE_THREAD__)
constexpr bool kUseThreadSanitizer = true;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
constexpr bool kUseThreadSanitizer = true;
#else
constexpr bool kUseThreadSanitizer = false;
#endif
#else
constexpr bool kUseThreadSanitizer = false;
#endif

/**
 * @brief A row of CSV outputs.
 */
struct Row {
  /// @brief The first column (e.g., `ThroughputTimeline`).
  std::string metric{};

  /// @brief The second column (e.g., `Total`).
  std::string op{};

  /// @brief The third column (e.g., `0.010`).
  std::string stat{};

  /// @brief The fourth column.
  double value{};
};

/**
 * @param out Outputs in CSV format.
 * @param metric A metric to be extracted.
 * @param op An operation to be extracted.
 * @return Rows of the given metric and operation.
 */
auto
ExtractRows(  //
    const std::string& out,
    const std::string& metric,
    const std::string& op)  //
    -> std::vector<Row>
{
  std::vector<Row> rows{};
  std::istringstream in{out};
  for (std::string line{}; std::getline(in, line);) {
    std::istringstream cols{line};
    Row row{};
    std::string value{};
    std::getline(cols, row.metric, ',');
    std::getline(cols, row.op, ',');
    std::getline(cols, row.stat, ',');
    std::getline(cols, value, ',');
    if (row.metric == metric && row.op == op) {
      row.value = std::stod(value);
      rows.emplace_back(std::move(row));
    }
  }
  return rows;
}

/**
 * @brief Check that intervals end at multiples of their length except for the
 * last one.
 *
 * @param rows Rows of throughput timelines.
 * @param interval The length of intervals.
 * @return The number of executions computed from throughput.
 */
auto
VerifyIntervalEnds(  //
    const std::vector<Row>& rows,
    const milliseconds interval)  //
    -> double
{
  const auto sec = std::chrono::duration<double>{interval}.count();
  double prev = 0.0;
  double exec_num = 0.0;
  for (size_t k = 0; k < rows.size(); ++k) {
    const auto end = std::stod(rows[k].stat);
    if (k + 1 < rows.size()) {
      EXPECT_DOUBLE_EQ(end, sec * static_cast<double>(k + 1));
    } else {
      EXPECT_GE(end, prev);
    }
    exec_num += rows[k].value * (end - prev);
    prev = end;
  }
  return exec_num;
}

/*############################################################################*
 * Mock classes
 *############################################################################*/

/**
 * @brief A target that counts executions and optionally sleeps in each.
 */
class CountingTarget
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

  /**
   * @param sleep_time The duration of sleep in each execution.
   * @param memory_size The size of memory allocated in preprocessing.
   */
  explicit CountingTarget(  //
      const milliseconds sleep_time = milliseconds{0},
      const size_t memory_size = 0)
      : sleep_time_{sleep_time}
      , memory_size_{memory_size}
  {
  }

  CountingTarget(const CountingTarget&) = delete;
  CountingTarget(CountingTarget&&) = delete;

  auto operator=(const CountingTarget& obj) -> CountingTarget& = delete;
  auto operator=(CountingTarget&&) -> CountingTarget& = delete;

  /*##########################################################################*
   * Public destructors
   *##########################################################################*/

  ~CountingTarget() = default;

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
    memory_.assign(memory_size_, 1);  // touch all the pages
  }

  auto
  Execute(  //
      [[maybe_unused]] const OPType type,
      [[maybe_unused]] const Operation op)  //
      -> size_t
  {
    if (sleep_time_.count() > 0) {
      std::this_thread::sleep_for(sleep_time_);
    }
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

  /*##########################################################################*
   * Public APIs for verification
   *##########################################################################*/

  /**
   * @return The number of executions.
   */
  [[nodiscard]]
  auto
  GetExecNum() const noexcept  //
      -> size_t
  {
    return exec_num_.load();
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  /// @brief The duration of sleep in each execution.
  milliseconds sleep_time_{};

  /// @brief The size of memory allocated in preprocessing.
  size_t memory_size_{};

  /// @brief Memory allocated in preprocessing.
  std::vector<char> memory_{};

  /// @brief The number of executions.
  std::atomic_size_t exec_num_{};
};

/*############################################################################*
 * Fixture definitions
 *############################################################################*/

class TimelineFixture : public ::testing::Test
{
  /*##########################################################################*
   * Type aliases
   *##########################################################################*/

  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker_t = Benchmarker<CountingTarget, OperationEngine>;
  using Builder = typename Benchmarker_t::Builder;

 protected:
  using Worker = component::Worker<CountingTarget, OperationEngine>;
  using Segment = typename Worker::Segment;

  /*##########################################################################*
   * Constants
   *##########################################################################*/

  static constexpr size_t kRandomSeed = 0;

  /// @brief Seconds to timeout for shortening tests.
  static constexpr size_t kTimeOut = 1;

  /// @brief The length of intervals for testing.
  static constexpr milliseconds kInterval{10};

  /*##########################################################################*
   * Functions for verification
   *##########################################################################*/

  /**
   * @param target A benchmark target.
   * @param interval The length of intervals.
   * @param as_csv A flag for outputting results as CSV.
   * @param thread_num The number of worker threads.
   * @param memory_baseline The RSS before preprocessing (memory timelines are
   * disabled if empty).
   * @return Outputs to stdout.
   */
  auto
  RunAndCapture(  //
      CountingTarget& target,
      const milliseconds interval,
      const bool as_csv,
      const size_t thread_num = kThreadNum,
      const std::optional<uint64_t> memory_baseline = std::nullopt)  //
      -> std::string
  {
    Builder builder{target, "Bench for testing timelines", op_engine_};
    builder.SetThreadNum(thread_num);
    builder.SetRandomSeed(kRandomSeed);
    builder.SetTimeOut(kTimeOut);
    builder.SetTargetLatency({0.5, 0.99});
    builder.SetTimelineInterval(interval);
    if (memory_baseline) {
      builder.SetMemoryBaseline(*memory_baseline);
    }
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
   * @param target A benchmark target.
   * @param interval The length of intervals.
   * @param memory_baseline The RSS before preprocessing (memory timelines are
   * disabled if empty).
   * @return A builder.
   */
  auto
  BuildWithInterval(  //
      CountingTarget& target,
      const milliseconds interval,
      const std::optional<uint64_t> memory_baseline = std::nullopt)  //
      -> std::unique_ptr<Benchmarker_t>
  {
    Builder builder{target, "Bench for testing timelines", op_engine_};
    builder.SetTimelineInterval(interval);
    if (memory_baseline) {
      builder.SetMemoryBaseline(*memory_baseline);
    }
    return builder.Build();
  }

  /**
   * @return An operation engine.
   */
  [[nodiscard]]
  auto
  GetOPEngine() noexcept  //
      -> OperationEngine&
  {
    return op_engine_;
  }

 private:
  /*##########################################################################*
   * Internal member variables
   *##########################################################################*/

  OperationEngine op_engine_{};
};

/*############################################################################*
 * Unit test definitions
 *############################################################################*/

TEST_F(TimelineFixture, WorkerRecordsOperationsInEachInterval)
{
  CountingTarget target{};
  std::atomic_bool is_running{true};
  Worker::Result result{};
  {
    Worker worker{target, GetOPEngine(), is_running, 0, kRandomSeed};
    const auto base = StopWatch::Clock_t::now();
    std::thread stopper{[&] {
      std::this_thread::sleep_for(10 * kInterval);
      is_running.store(false);
    }};
    worker.Measure(base, kInterval);
    stopper.join();

    const auto& sum = worker.GetMeasurements();
    result = worker.MoveResult();
    const auto read_num = sum[::dbgroup::example::OperationEngine::kRead].GetExecNum();
    const auto write_num = sum[::dbgroup::example::OperationEngine::kWrite].GetExecNum();
    EXPECT_EQ(read_num + write_num, target.GetExecNum());

    ASSERT_GE(result.segments.size(), 2UL);
    const auto last = static_cast<int64_t>(result.segments.back().interval);
    EXPECT_GE(result.end, base + last * kInterval);
    EXPECT_LT(result.end, base + (last + 1) * kInterval);
  }

  size_t exec_num = 0;
  for (const auto& seg : result.segments) {
    for (const auto& sw : seg.sws) {
      exec_num += sw.GetExecNum();
    }
  }
  EXPECT_EQ(exec_num, target.GetExecNum());
}

TEST_F(TimelineFixture, TimelineIsNotOutputByDefault)
{
  CountingTarget target{};
  const auto& out = RunAndCapture(target, milliseconds{0}, true);

  EXPECT_NE(out.find("Throughput,Total,Avg,"), std::string::npos);
  EXPECT_EQ(out.find("Timeline"), std::string::npos);
}

TEST_F(TimelineFixture, ThroughputTimelineCoversWholeExecutionsInCSV)
{
  CountingTarget target{};
  const auto& out = RunAndCapture(target, kInterval, true);

  const auto& totals = ExtractRows(out, "ThroughputTimeline", "Total");
  ASSERT_GE(totals.size(), 2UL);
  EXPECT_EQ(ExtractRows(out, "ThroughputTimeline", "Read").size(), totals.size());
  EXPECT_EQ(ExtractRows(out, "ThroughputTimeline", "Write").size(), totals.size());

  const auto exec_num = VerifyIntervalEnds(totals, kInterval);
  const auto expected = static_cast<double>(target.GetExecNum());
  EXPECT_NEAR(exec_num, expected, expected * 0.01);  // rounded ends of the last interval

  // latency is output only for intervals with executions (e.g., the last one
  // may contain only the ends of operations)
  const auto active_num = std::ranges::count_if(totals, [](const Row& r) { return r.value > 0.0; });
  EXPECT_EQ(ExtractRows(out, "LatencyTimeline(0.99)", "Total").size(),
            static_cast<size_t>(active_num));
}

TEST_F(TimelineFixture, FirstWorkerEndIsOutputInCSV)
{
  CountingTarget target{};
  const auto& out = RunAndCapture(target, kInterval, true);

  const auto& totals = ExtractRows(out, "ThroughputTimeline", "Total");
  const auto& ends = ExtractRows(out, "FirstWorkerEnd", "Total");
  ASSERT_FALSE(totals.empty());
  ASSERT_EQ(ends.size(), 1UL);
  EXPECT_EQ(ends.front().stat, "Time");
  EXPECT_GT(ends.front().value, 0.0);
  EXPECT_LE(ends.front().value, std::stod(totals.back().stat));
}

TEST_F(TimelineFixture, FirstWorkerEndIsLastEndWithSingleWorker)
{
  CountingTarget target{};
  const auto& out = RunAndCapture(target, kInterval, true, 1);

  const auto& totals = ExtractRows(out, "ThroughputTimeline", "Total");
  const auto& ends = ExtractRows(out, "FirstWorkerEnd", "Total");
  ASSERT_FALSE(totals.empty());
  ASSERT_EQ(ends.size(), 1UL);
  EXPECT_DOUBLE_EQ(ends.front().value, std::stod(totals.back().stat));
}

TEST_F(TimelineFixture, ShortLastIntervalIsMergedIntoPreviousOne)
{
  // the timeout is a multiple of the interval, so only a fraction remains
  CountingTarget target{};
  const auto interval = milliseconds{100};
  const auto& out = RunAndCapture(target, interval, true);

  const auto& totals = ExtractRows(out, "ThroughputTimeline", "Total");
  ASSERT_GE(totals.size(), 2UL);
  const auto prev = std::stod(totals[totals.size() - 2].stat);
  const auto last = std::stod(totals.back().stat);
  const auto min_len = 0.1 * std::chrono::duration<double>{interval}.count();
  EXPECT_GE(last - prev, min_len - 0.0005);  // ends are rounded to milliseconds
}

TEST_F(TimelineFixture, EmptyIntervalsAreOutputAsZeroThroughput)
{
  CountingTarget target{3 * kInterval};  // each execution spans several intervals
  const auto& out = RunAndCapture(target, kInterval, true, 1);

  const auto& totals = ExtractRows(out, "ThroughputTimeline", "Total");
  size_t zero_num = 0;
  for (const auto& row : totals) {
    zero_num += (row.value == 0.0) ? 1 : 0;
  }
  EXPECT_GT(zero_num, 0UL);
  EXPECT_EQ(ExtractRows(out, "LatencyTimeline(0.5)", "Total").size(), totals.size() - zero_num);
}

TEST_F(TimelineFixture, TotalThroughputTimelineIsOutputBeforeFinishInText)
{
  CountingTarget target{};
  const auto& out = RunAndCapture(target, kInterval, false);

  const auto latency = out.find("Percentile Latency [ns]:");
  const auto timeline = out.find("\nThroughput Timeline [OPS/s]:\n     0.010 s: ");
  const auto finish = out.find("*** FINISH ***");
  ASSERT_NE(latency, std::string::npos);
  ASSERT_NE(timeline, std::string::npos);
  ASSERT_NE(finish, std::string::npos);
  EXPECT_LT(latency, timeline);
  EXPECT_LT(timeline, finish);
  EXPECT_NE(out.find("  (the first worker finished at "), std::string::npos);
}

TEST_F(TimelineFixture, NegativeIntervalIsRejected)
{
  CountingTarget target{};
  EXPECT_THROW(std::ignore = BuildWithInterval(target, milliseconds{-1}), std::invalid_argument);
}

TEST_F(TimelineFixture, MemoryTimelineIsNotOutputByDefault)
{
  CountingTarget target{};
  const auto& out = RunAndCapture(target, kInterval, true);

  EXPECT_EQ(out.find("MemoryTimeline"), std::string::npos);
}

TEST_F(TimelineFixture, MemoryTimelineWithoutTimelinesIsRejected)
{
  CountingTarget target{};
  EXPECT_THROW(std::ignore = BuildWithInterval(target, milliseconds{0}, ReadMemoryUsage()),
               std::invalid_argument);
}

TEST_F(TimelineFixture, MemoryTimelineIncludesMemoryOfTargetInCSV)
{
  constexpr size_t kMemorySize = 64UL << 20U;  // 64 MiB
  const auto baseline = ReadMemoryUsage();
  if (baseline == 0) {
    GTEST_SKIP() << "The RSS is unavailable on this platform.";
  }

  CountingTarget target{milliseconds{0}, kMemorySize};
  const auto& out = RunAndCapture(target, kInterval, true, kThreadNum, baseline);

  const auto& rows = ExtractRows(out, "MemoryTimeline", "RSS");
  ASSERT_GE(rows.size(), 2UL);
  const auto sec = std::chrono::duration<double>{kInterval}.count();
  for (size_t k = 0; k < rows.size(); ++k) {
    EXPECT_NEAR(std::stod(rows[k].stat), sec * static_cast<double>(k), 1e-9);
    EXPECT_GE(rows[k].value, static_cast<double>(kMemorySize) * 0.95);
  }
}

TEST_F(TimelineFixture, MemoryTimelineExcludesStopwatchesOfWorkers)
{
  constexpr milliseconds kShortInterval{1};
  if (kUseThreadSanitizer) {
    GTEST_SKIP() << "The shadow memory of ThreadSanitizer is not excluded.";
  }
  const auto baseline = ReadMemoryUsage();
  if (baseline == 0) {
    GTEST_SKIP() << "The RSS is unavailable on this platform.";
  }

  // each worker sleeps in each operation, so it allocates a segment for each
  // interval until the timeout
  CountingTarget target{milliseconds{1}};
  const auto& out = RunAndCapture(target, kShortInterval, true, kThreadNum, baseline);

  const auto& rows = ExtractRows(out, "MemoryTimeline", "RSS");
  ASSERT_GE(rows.size(), 2UL);
  const auto segment_num = static_cast<double>(kThreadNum * (rows.size() - 1));
  const auto stopwatches = segment_num * static_cast<double>(sizeof(Segment));
  EXPECT_LT(rows.back().value - rows.front().value, stopwatches / 2);
}

TEST_F(TimelineFixture, MemoryTimelineIsOutputInText)
{
  CountingTarget target{};
  const auto& out = RunAndCapture(target, kInterval, false, kThreadNum, ReadMemoryUsage());

  EXPECT_NE(out.find("Memory Timeline [byte]:"), std::string::npos);
}

}  // namespace dbgroup::benchmark::test
