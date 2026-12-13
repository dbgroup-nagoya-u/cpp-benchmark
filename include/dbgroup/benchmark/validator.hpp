/*
 * Copyright 2024 Database Group, Nagoya University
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

#ifndef DBGROUP_BENCHMARK_VALIDATOR_HPP_
#define DBGROUP_BENCHMARK_VALIDATOR_HPP_

// C++ standard libraries
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>

// our libraries
#include <dbgroup/constants.hpp>
#include <dbgroup/thread/affinity.hpp>
#include <dbgroup/thread/id_manager.hpp>

namespace dbgroup::benchmark
{
/*############################################################################*
 * Global constants
 *############################################################################*/

/// @brief The number of thread IDs reserved in addition to worker threads
/// (e.g., for the main thread and background threads such as garbage
/// collectors).
constexpr size_t kSpareThreadNum = static_cast<size_t>(CPP_BENCH_SPARE_THREAD_NUM);

static_assert(kSpareThreadNum < kMaxThreadCapacity,
              "CPP_BENCH_SPARE_THREAD_NUM must be less than the capacity of thread IDs.");

/*############################################################################*
 * Parsers for command line arguments
 *############################################################################*/

/**
 * @tparam Number An arithmetic type.
 * @param str A string to be converted into `Number`.
 * @return The value if the whole string represents a value of `Number` in the
 * format of `std::from_chars` (i.e., decimal integers or floating-point
 * numbers in the general format).
 * @retval std::nullopt otherwise (e.g., empty strings, `+1`, `12abc`, ` 7`, or
 * out-of-range values).
 */
template <class Number>
  requires std::is_arithmetic_v<Number> && (!std::is_same_v<Number, bool>)
inline auto ParseNumber(         //
    const std::string_view str)  //
    -> std::optional<Number>
{
  Number value{};
  const auto* end = std::to_address(str.cend());
  const auto [ptr, ec] = std::from_chars(str.data(), end, value);
  if (str.empty() || ec != std::errc{} || ptr != end) return std::nullopt;
  return value;
}

/**
 * @param str A string to be converted into `size_t`.
 * @return The value if the string consists of only decimal digits that
 * represent a value of `size_t`.
 * @retval std::nullopt otherwise (e.g., empty strings, `-1`, `12abc`, or
 * out-of-range values).
 */
inline auto
ParseStr2UInt(                   //
    const std::string_view str)  //
    -> std::optional<size_t>
{
  return ParseNumber<size_t>(str);
}

/**
 * @tparam Number An arithmetic type.
 * @param str A string to be converted into `Number`.
 * @return The value if `ParseNumber` accepts the string and the value is
 * positive.
 * @retval std::nullopt otherwise (including zero and NaN).
 */
template <class Number>
inline auto
ParsePositiveValue(              //
    const std::string_view str)  //
    -> std::optional<Number>
{
  const auto value = ParseNumber<Number>(str);
  if (value && *value > 0) return value;
  return std::nullopt;
}

/**
 * @param str A string of a skew parameter of Zipf distributions.
 * @return The parameter if `ParseNumber` accepts the string and the parameter
 * is larger than or equal to zero.
 * @retval std::nullopt otherwise (including NaN).
 */
inline auto
ParseSkewParameter(              //
    const std::string_view str)  //
    -> std::optional<double>
{
  const auto skew = ParseNumber<double>(str);
  if (skew && *skew >= 0) return skew;
  return std::nullopt;
}

/**
 * @param str A string of a probability.
 * @return The probability if `ParseNumber` accepts the string and the
 * probability is in [0, 1.0].
 * @retval std::nullopt otherwise (including NaN).
 */
inline auto
ParseProbability(                //
    const std::string_view str)  //
    -> std::optional<double>
{
  const auto prob = ParseNumber<double>(str);
  if (prob && 0 <= *prob && *prob <= 1.0) return prob;
  return std::nullopt;
}

/**
 * @param name The name of an affinity policy (i.e., `none`, `compact`, or
 * `scatter`).
 * @return The policy with the given name if it exists.
 */
inline auto
ParseAffinityPolicy(              //
    const std::string_view name)  //
    -> std::optional<::dbgroup::thread::AffinityPolicy>
{
  using ::dbgroup::thread::AffinityPolicy;
  for (const auto policy :
       {AffinityPolicy::kNone, AffinityPolicy::kCompact, AffinityPolicy::kScatter}) {
    if (::dbgroup::thread::ToString(policy) == name) return policy;
  }
  return std::nullopt;
}

/**
 * @param str A string of a random seed (empty if not specified).
 * @return The given seed if the string consists of only decimal digits that
 * represent a value of `size_t`, or a seed generated by `std::random_device`
 * if the string is empty.
 * @retval std::nullopt otherwise (e.g., `-1`, `12abc`, or out-of-range values).
 */
inline auto
ParseRandomSeed(                 //
    const std::string_view str)  //
    -> std::optional<size_t>
{
  if (str.empty()) {
    std::random_device rand_dev{};
    return std::uniform_int_distribution<size_t>{}(rand_dev);
  }
  return ParseStr2UInt(str);
}

/**
 * @brief Parse the number of threads and reserve thread IDs for them.
 *
 * If a number is given, this function extends the maximum number of threads in
 * `IDManager` to the number plus `kSpareThreadNum` if needed (i.e., it never
 * shrinks the maximum).
 *
 * @param str A string of the number of threads (empty if not specified).
 * @return The given number if the string represents a positive value of
 * `size_t`, or half the number of logical cores (at least one) if the string
 * is empty.
 * @retval std::nullopt otherwise (e.g., `0`, `-1`, `12abc`, or a number whose
 * sum with `kSpareThreadNum` exceeds the capacity of thread IDs).
 * @note Call this function during process initialization (e.g., parsing
 * command line arguments) because indexes may allocate thread-local fields
 * according to the maximum number of threads at their construction.
 */
inline auto
ParseThreadNum(                  //
    const std::string_view str)  //
    -> std::optional<size_t>
{
  if (str.empty()) {
    return std::max<size_t>(std::thread::hardware_concurrency() / 2, 1);
  }
  const auto thread_num = ParseStr2UInt(str);
  if (!thread_num          //
      || *thread_num == 0  //
      || *thread_num > kMaxThreadCapacity - kSpareThreadNum) {
    return std::nullopt;
  }

  const auto required = *thread_num + kSpareThreadNum;
  if (required > ::dbgroup::thread::IDManager::GetMaxThreadNum()) {
    ::dbgroup::thread::IDManager::SetMaxThreadNum(required);
  }
  return thread_num;
}

/*############################################################################*
 * Validators for gflags
 *############################################################################*/

/**
 * @tparam Number A numeric type of a flag.
 * @param flagname The name of a flag.
 * @param value A value given to the flag.
 * @retval true if the value is positive.
 * @retval false otherwise (including NaN).
 */
template <class Number>
inline auto
ValidatePositiveValue(  //
    const char* const flagname,
    const Number value)  //
    -> bool
{
  if (value > 0) return true;

  std::cerr << "ERROR: A value must be positive for " << flagname << "\n";
  return false;
}

/**
 * @param flagname The name of a flag.
 * @param thread_num The number of worker threads given to the flag.
 * @retval true if the number is in [1, `IDManager::GetMaxThreadNum()`].
 * @retval false otherwise.
 * @note This function compares the number with the maximum number of threads
 * at validation. Use `ValidateThreadNumStr` instead to extend the maximum
 * according to the given number.
 */
inline auto
ValidateThreadNum(  //
    [[maybe_unused]] const char* const flagname,
    const size_t thread_num)  //
    -> bool
{
  const auto max_thd_num = dbgroup::thread::IDManager::GetMaxThreadNum();
  if (0 < thread_num && thread_num <= max_thd_num) return true;

  std::cerr << "ERROR: The number of worker threads must be in [1, DBGROUP_MAX_THREAD_NUM].\n";
  return false;
}

/**
 * @param flagname The name of a flag.
 * @param str A string of the number of threads (empty if not specified).
 * @retval true if `ParseThreadNum` accepts the string.
 * @retval false otherwise.
 * @note This function extends the maximum number of threads in `IDManager` as
 * `ParseThreadNum` does. Call `ParseThreadNum` after parsing command line
 * arguments to obtain the number of threads.
 */
inline auto
ValidateThreadNumStr(  //
    [[maybe_unused]] const char* const flagname,
    const std::string& str)  //
    -> bool
{
  if (ParseThreadNum(str)) return true;

  std::cerr << "ERROR: The number of threads must be a positive integer, and its sum with "
               "CPP_BENCH_SPARE_THREAD_NUM must not exceed the capacity of thread IDs.\n";
  return false;
}

/**
 * @param flagname The name of a flag.
 * @param skew A skew parameter of Zipf distributions given to the flag.
 * @retval true if the parameter is larger than or equal to zero.
 * @retval false otherwise (including NaN).
 */
inline auto
ValidateSkewParameter(  //
    [[maybe_unused]] const char* const flagname,
    const double skew)  //
    -> bool
{
  if (skew >= 0) return true;

  std::cerr << "ERROR: A skew parameter must be larger than or equal to zero.\n";
  return false;
}

/**
 * @param flagname The name of a flag.
 * @param prob A probability given to the flag.
 * @retval true if the probability is in [0, 1.0].
 * @retval false otherwise (including NaN).
 */
inline auto
ValidateProbability(  //
    [[maybe_unused]] const char* const flagname,
    const double prob)  //
    -> bool
{
  if (0 <= prob && prob <= 1.0) return true;

  std::cerr << "ERROR: A probability must be in [0, 1.0].\n";
  return false;
}

/**
 * @param flagname The name of a flag.
 * @param name The name of an affinity policy given to the flag.
 * @retval true if `ParseAffinityPolicy` accepts the name (i.e., `none`,
 * `compact`, or `scatter`).
 * @retval false otherwise.
 */
inline auto
ValidateAffinityPolicy(  //
    [[maybe_unused]] const char* const flagname,
    const std::string& name)  //
    -> bool
{
  if (ParseAffinityPolicy(name)) return true;

  std::cerr << "ERROR: An affinity policy must be none, compact, or scatter.\n";
  return false;
}

/**
 * @param flagname The name of a flag.
 * @param str A string of a random seed (empty if not specified).
 * @retval true if `ParseRandomSeed` accepts the string.
 * @retval false otherwise.
 * @note This function does not generate a seed for an empty string, so call
 * `ParseRandomSeed` after parsing command line arguments to obtain the seed.
 */
inline auto
ValidateRandomSeed(  //
    [[maybe_unused]] const char* const flagname,
    const std::string& str)  //
    -> bool
{
  if (str.empty() || ParseRandomSeed(str)) return true;

  std::cerr << "ERROR: A random seed must be an unsigned integer within the range of size_t.\n";
  return false;
}

/**
 * @param flagname The name of a flag.
 * @param str A string to be converted into `size_t` (empty if not specified).
 * @retval true if the string is empty or consists of only decimal digits that
 * represent a value of `size_t`.
 * @retval false otherwise (e.g., `-1`, `12abc`, or out-of-range values).
 */
inline auto
ValidateStr2UInt(  //
    [[maybe_unused]] const char* const flagname,
    const std::string& str)  //
    -> bool
{
  if (str.empty() || ParseStr2UInt(str)) return true;

  std::cerr << "ERROR: A string must be an unsigned integer within the range of size_t.\n";
  return false;
}

}  // namespace dbgroup::benchmark

#endif  // DBGROUP_BENCHMARK_VALIDATOR_HPP_
