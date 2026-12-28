/*
 * Copyright 2025 Database Group, Nagoya University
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

#ifndef DBGROUP_BENCHMARK_UTILITY_HPP_
#define DBGROUP_BENCHMARK_UTILITY_HPP_

// C++ standard libraries
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

// local sources
#include "dbgroup/benchmark/component/memory.hpp"

namespace dbgroup::benchmark
{
/*############################################################################*
 * Global constants
 *############################################################################*/

/// @brief Default percentiles for measuring latency.
inline constexpr std::array kDefaultTargetLatency  //
    = {0.01, 0.25, 0.50, 0.75, 0.90, 0.95, 0.99, 0.999, 0.9999};

/*############################################################################*
 * Concepts for benchmark implementations
 *############################################################################*/

/**
 * @brief A concept for representing operation types.
 *
 * @tparam T A target class.
 */
template <class T>
concept OPTypeEnum = requires(T& x) {
  // public types
  requires T::kTotalNum > 0;
};

/**
 * @brief A concept for representing operation iterators.
 *
 * @tparam T A target class.
 * @tparam OPType A class for representing operation iterators.
 */
template <class T, class OPType, class Operation>
concept OPIterClass = requires(T& x) {
  // public APIs
  { static_cast<bool>(x) } -> std::convertible_to<bool>;
  { *x } -> std::convertible_to<std::pair<OPType, Operation>>;
  { ++x } -> std::convertible_to<T&>;
};

/**
 * @brief A concept for representing operation iterators with phases.
 *
 * `GetPhase` returns the phase of the next operation (i.e., `*x`). It is called
 * for each operation, so it should be lightweight (e.g., returning a cached
 * phase updated in `operator++`).
 *
 * @tparam T A class for representing operation iterators.
 */
template <class T>
concept PhasedOPIter = requires(T& x) {
  // public APIs
  { x.GetPhase() } -> std::convertible_to<size_t>;
};

/**
 * @brief A concept for representing operation generators.
 *
 * @tparam T A target class.
 */
template <class T>
concept OPEngineClass = requires(T& x, size_t thread_id, size_t rand_seed) {
  // public types
  requires OPTypeEnum<typename T::OPType>;
  typename T::Operation;
  requires OPIterClass<typename T::OPIter, typename T::OPType, typename T::Operation>;

  // public APIs
  { x.GetOPIter(thread_id, rand_seed) } -> std::convertible_to<typename T::OPIter>;
};

/**
 * @brief A concept for representing benchmark targets.
 *
 * @tparam T A target class.
 */
template <class T>
concept TargetClass = requires(T& x, typename T::OPType type, typename T::Operation ops) {
  // public types
  requires OPTypeEnum<typename T::OPType>;
  typename T::Operation;

  // public types
  { x.SetUpForWorker() };
  { x.PreProcess() };
  { x.Execute(type, ops) } -> std::convertible_to<size_t>;
  { x.PostProcess() };
  { x.TearDownForWorker() };
};

/*############################################################################*
 * Additional metrics
 *############################################################################*/

/**
 * @brief A measured value of an additional metric.
 *
 * Each measurement is output as a row of `metric,op,stat,value` in CSV format.
 * Integers are output without decimals, and floating-point numbers are output
 * with two decimals in text format.
 */
struct Measurement {
  /// @brief The name of a target (e.g., `Used` of memory usage).
  std::string op{};

  /// @brief The name of a statistic (e.g., `Total`).
  std::string stat{};

  /// @brief A measured value.
  std::variant<uint64_t, double> value{};
};

/// @brief A function that returns measurements of an additional metric.
using MetricFunc = std::function<std::vector<Measurement>()>;

/*############################################################################*
 * Utility functions
 *############################################################################*/

/**
 * @brief Prevent compilers from optimizing away a given value.
 *
 * Compilers may remove computations whose results are never used (e.g., the sum
 * of read values), and then benchmarks measure nothing. Passing such a result to
 * this function forces compilers to compute it.
 *
 * @tparam T The type of a given value.
 * @param value A value to be retained.
 * @note This implementation is based on `benchmark::DoNotOptimize` in Google
 * Benchmark (https://github.com/google/benchmark), which is licensed under the
 * Apache License 2.0.
 * @note This function also works as a compiler-level memory barrier (i.e., the
 * "memory" clobber), so it may suppress some optimizations around a call site.
 */
template <class T>
[[gnu::always_inline]] inline void
DoNotOptimize(  //
    T& value) noexcept
{
  if constexpr (std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(T*)) {
#if defined(__clang__)
    asm volatile("" : "+r,m"(value) : : "memory");
#else
    asm volatile("" : "+m,r"(value) : : "memory");
#endif
  } else {
    asm volatile("" : "+m"(value) : : "memory");
  }
}

/**
 * @brief Prevent compilers from optimizing away a given value.
 *
 * @tparam T The type of a given value.
 * @param value A value to be retained.
 * @note This implementation is based on `benchmark::DoNotOptimize` in Google
 * Benchmark (https://github.com/google/benchmark), which is licensed under the
 * Apache License 2.0.
 */
template <class T>
[[gnu::always_inline]] inline void
DoNotOptimize(  //
    const T& value) noexcept
{
  asm volatile("" : : "r,m"(value) : "memory");
}

/**
 * @brief Read the resident set size (RSS) of this process as a baseline of
 * memory timelines.
 *
 * Read it before constructing a benchmark target and give it to
 * `Builder::SetMemoryBaseline`, so that memory timelines exclude memory used
 * before the construction (e.g., datasets). This returns freed memory to the
 * OS before reading the RSS (i.e., `malloc_trim` with glibc) as the benchmarker
 * does before measurement, so that both are read in the same condition.
 *
 * @return The RSS in bytes (zero if it is unavailable, e.g., other than Linux).
 */
[[nodiscard]]
inline auto
ReadMemoryUsage()  //
    -> uint64_t
{
  component::ReleaseFreeMemory();
  return component::ReadResidentSize();
}

}  // namespace dbgroup::benchmark

#endif  // DBGROUP_BENCHMARK_UTILITY_HPP_
