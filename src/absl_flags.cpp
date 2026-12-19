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
#include "dbgroup/benchmark/absl_flags.hpp"

// C++ standard libraries
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// external libraries
#include <absl/flags/flag.h>
#include <absl/flags/marshalling.h>
#include <absl/flags/usage_config.h>
#include <absl/time/time.h>

// our libraries
#include <dbgroup/thread/affinity.hpp>

// local sources
#include "dbgroup/benchmark/utility.hpp"
#include "dbgroup/benchmark/validator.hpp"

/*############################################################################*
 * Definitions of command line options
 *############################################################################*/

// NOLINTBEGIN(cert-err58-cpp,cppcoreguidelines-avoid-non-const-global-variables,modernize-use-trailing-return-type)
ABSL_FLAG(  //
    ::dbgroup::benchmark::flags::ThreadNum,
    num_thread,
    {},
    "The number of worker threads (default: half of logical cores).");

ABSL_FLAG(  //
    ::dbgroup::benchmark::flags::TimeOut,
    timeout,
    {},
    "Timeout of benchmarks rounded up to seconds (e.g., 10m).");

ABSL_FLAG(  //
    ::dbgroup::benchmark::flags::RandomSeed,
    seed,
    {},
    "A random seed to control reproducibility (default: a generated one).");

ABSL_FLAG(  //
    ::dbgroup::thread::AffinityPolicy,
    affinity,
    ::dbgroup::thread::AffinityPolicy::kNone,
    "A policy to pin worker threads to logical CPUs: none/compact/scatter.");

ABSL_FLAG(  //
    ::dbgroup::benchmark::flags::TimelineInterval,
    timeline_interval,
    {},
    "The interval of timelines truncated to milliseconds (e.g., 100ms; disabled if zero).");

ABSL_FLAG(  //
    ::dbgroup::benchmark::flags::TargetLatency,
    target_latency,
    {},
    "A comma-separated list of percentiles for measuring latency.");

ABSL_FLAG(  //
    bool,
    csv,
    false,
    "Output benchmark results in CSV format.");

ABSL_FLAG(  //
    bool,
    memory_timeline,
    false,
    "Output memory usage for each interval of timelines (requires --timeline_interval).");
// NOLINTEND(cert-err58-cpp,cppcoreguidelines-avoid-non-const-global-variables,modernize-use-trailing-return-type)

namespace
{
/*############################################################################*
 * Local constants
 *############################################################################*/

/// @brief The source file that defines the command line options.
constexpr std::string_view kFlagFile = __FILE__;

}  // namespace

namespace dbgroup::thread
{
/*############################################################################*
 * Marshalling of affinity policies for Abseil Flags
 *############################################################################*/

auto
AbslParseFlag(  //
    const std::string_view text,
    AffinityPolicy* policy,
    std::string* error)  //
    -> bool
{
  const auto parsed = ::dbgroup::benchmark::ParseAffinityPolicy(text);
  if (!parsed) {
    *error = "an affinity policy must be none, compact, or scatter";
    return false;
  }
  *policy = *parsed;
  return true;
}

auto
AbslUnparseFlag(                  //
    const AffinityPolicy policy)  //
    -> std::string
{
  return std::string{ToString(policy)};
}

}  // namespace dbgroup::thread

namespace dbgroup::benchmark::flags
{
/*############################################################################*
 * Marshalling for Abseil Flags
 *############################################################################*/

auto
AbslParseFlag(  //
    const std::string_view text,
    ThreadNum* thread_num,
    std::string* error)  //
    -> bool
{
  const auto parsed = ParseThreadNum(text);
  if (!parsed) {
    *error =
        "the number of threads must be a positive integer, and its sum with "
        "CPP_BENCH_SPARE_THREAD_NUM must not exceed the capacity of thread IDs";
    return false;
  }
  thread_num->value = *parsed;
  return true;
}

auto
AbslUnparseFlag(                  //
    const ThreadNum& thread_num)  //
    -> std::string
{
  return std::to_string(thread_num.value);
}

auto
AbslParseFlag(  //
    const std::string_view text,
    TimeOut* timeout,
    std::string* error)  //
    -> bool
{
  absl::Duration duration{};
  if (!absl::ParseFlag(text, &duration, error)) return false;
  if (duration <= absl::ZeroDuration() || duration == absl::InfiniteDuration()) {
    *error = "timeout must be positive and finite";
    return false;
  }
  timeout->value = duration;
  return true;
}

auto
AbslUnparseFlag(             //
    const TimeOut& timeout)  //
    -> std::string
{
  return absl::FormatDuration(timeout.value);
}

auto
AbslParseFlag(  //
    const std::string_view text,
    RandomSeed* seed,
    std::string* error)  //
    -> bool
{
  if (text.empty()) {
    seed->value = std::nullopt;
    return true;
  }
  const auto parsed = ParseStr2UInt(text);
  if (!parsed) {
    *error = "a random seed must be an unsigned integer within the range of size_t";
    return false;
  }
  seed->value = parsed;
  return true;
}

auto
AbslUnparseFlag(             //
    const RandomSeed& seed)  //
    -> std::string
{
  return seed.value ? std::to_string(*seed.value) : std::string{};
}

auto
AbslParseFlag(  //
    const std::string_view text,
    TimelineInterval* interval,
    std::string* error)  //
    -> bool
{
  absl::Duration duration{};
  if (!absl::ParseFlag(text, &duration, error)) return false;
  if (duration != absl::ZeroDuration()
      && (duration < absl::Milliseconds(1) || duration == absl::InfiniteDuration())) {
    *error = "the interval of timelines must be zero, or finite and one millisecond or longer";
    return false;
  }
  interval->value = duration;
  return true;
}

auto
AbslUnparseFlag(                       //
    const TimelineInterval& interval)  //
    -> std::string
{
  return absl::FormatDuration(interval.value);
}

auto
AbslParseFlag(  //
    const std::string_view text,
    TargetLatency* percentiles,
    std::string* error)  //
    -> bool
{
  auto parsed = ParseTargetLatency(text);
  if (!parsed) {
    *error = "percentiles must be a comma-separated list of values in [0, 1.0]";
    return false;
  }
  percentiles->value = std::move(*parsed);
  return true;
}

auto
AbslUnparseFlag(                       //
    const TargetLatency& percentiles)  //
    -> std::string
{
  constexpr size_t kBufSize = 32;  // enough for the shortest form of doubles

  std::string out{};
  std::array<char, kBufSize> buf{};
  for (const auto percentile : percentiles.value) {
    if (!out.empty()) out += ',';
    const auto [ptr, ec] =
        std::to_chars(buf.data(), buf.data() + buf.size(), percentile, std::chars_format::general);
    if (ec != std::errc{}) throw std::runtime_error{"Failed to format a percentile."};
    out.append(buf.data(), ptr);
  }
  return out;
}

/*############################################################################*
 * Accessors of command line options
 *############################################################################*/

auto
GetThreadNum()  //
    -> size_t
{
  const auto thread_num = absl::GetFlag(FLAGS_num_thread).value;
  if (!ReserveThreadIDs(thread_num)) {
    throw std::out_of_range{"Thread IDs cannot be reserved for the number of worker threads."};
  }
  return thread_num;
}

auto
GetTimeOut()  //
    -> size_t
{
  const auto timeout = absl::GetFlag(FLAGS_timeout).value;
  return static_cast<size_t>(absl::ToInt64Seconds(absl::Ceil(timeout, absl::Seconds(1))));
}

auto
GetRandomSeed()  //
    -> size_t
{
  if (const auto seed = absl::GetFlag(FLAGS_seed).value; seed) return *seed;

  static const size_t generated = GenerateRandomSeed();
  return generated;
}

auto
GetAffinityPolicy()  //
    -> ::dbgroup::thread::AffinityPolicy
{
  return absl::GetFlag(FLAGS_affinity);
}

auto
GetTimelineInterval()  //
    -> std::chrono::milliseconds
{
  return absl::ToChronoMilliseconds(absl::GetFlag(FLAGS_timeline_interval).value);
}

auto
GetTargetLatency()  //
    -> std::vector<double>
{
  return absl::GetFlag(FLAGS_target_latency).value;
}

auto
OutputsAsCSV()  //
    -> bool
{
  return absl::GetFlag(FLAGS_csv);
}

auto
OutputsMemoryTimeline()  //
    -> bool
{
  return absl::GetFlag(FLAGS_memory_timeline);
}

auto
ReadMemoryBaseline()  //
    -> std::optional<uint64_t>
{
  if (!OutputsMemoryTimeline()) return std::nullopt;
  return ReadMemoryUsage();
}

void
ValidateFlags()
{
  if (OutputsMemoryTimeline() && GetTimelineInterval().count() == 0) {
    std::cerr << "ERROR: --memory_timeline requires a positive --timeline_interval.\n";
    std::exit(EXIT_FAILURE);  // NOLINT(concurrency-mt-unsafe): called before benchmarks
  }
}

void
AddFlagsToHelp()
{
  // Abseil has no public API to get the current settings, so use the internal
  // one to keep the settings of users (e.g., a version string)
  auto config = absl::flags_internal::GetUsageConfig();

  // flags have normalized filenames in usage outputs
  const auto flag_file = config.normalize_filename(kFlagFile);
  const auto add_file = [&flag_file](absl::flags_internal::FlagKindFilter filter) {
    return [flag_file, filter = std::move(filter)](const std::string_view filename) {
      return filename == flag_file || filter(filename);
    };
  };
  config.contains_help_flags = add_file(std::move(config.contains_help_flags));
  config.contains_helpshort_flags = add_file(std::move(config.contains_helpshort_flags));
  absl::SetFlagsUsageConfig(std::move(config));
}

}  // namespace dbgroup::benchmark::flags
