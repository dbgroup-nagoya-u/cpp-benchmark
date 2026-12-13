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
#include <cstddef>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

// our libraries
#include <dbgroup/thread/affinity.hpp>
#include <dbgroup/thread/id_manager.hpp>

namespace dbgroup::benchmark
{
/*############################################################################*
 * Parsers for command line arguments
 *############################################################################*/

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

/*############################################################################*
 * Validators for gflags
 *############################################################################*/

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

inline auto
ValidateStr2UInt(  //
    [[maybe_unused]] const char* const flagname,
    const std::string& str)  //
    -> bool
{
  if (str.empty()) return true;

  try {
    std::stoul(str);
  } catch (const std::invalid_argument&) {
    std::cerr << "ERROR: A string must be unsigned integers\n";
    return false;
  }
  return true;
}

}  // namespace dbgroup::benchmark

#endif  // DBGROUP_BENCHMARK_VALIDATOR_HPP_
