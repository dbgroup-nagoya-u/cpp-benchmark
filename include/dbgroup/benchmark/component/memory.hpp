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

#ifndef DBGROUP_BENCHMARK_COMPONENT_MEMORY_HPP_
#define DBGROUP_BENCHMARK_COMPONENT_MEMORY_HPP_

// C++ standard libraries
#include <cstdint>
#include <fstream>

// external libraries
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#if defined(__linux__)
#include <unistd.h>
#endif

namespace dbgroup::benchmark::component
{
/**
 * @brief Read the resident set size (RSS) of this process.
 *
 * This only reads `/proc/self/statm`, so it can be called during measurement.
 *
 * @return The RSS in bytes (zero if it is unavailable, e.g., other than Linux).
 */
[[nodiscard]]
inline auto
ReadResidentSize()  //
    -> uint64_t
{
#if defined(__linux__)
  std::ifstream statm{"/proc/self/statm"};
  uint64_t size = 0;
  uint64_t resident = 0;
  if (!(statm >> size >> resident)) return 0;
  const auto page_size = ::sysconf(_SC_PAGESIZE);
  return page_size > 0 ? resident * static_cast<uint64_t>(page_size) : 0;
#else
  return 0;
#endif
}

/**
 * @brief Return freed memory to the OS if possible (i.e., with glibc).
 *
 * Allocators may keep freed memory for reuse, which inflates the RSS (e.g.,
 * after temporary buffers for constructing a target are freed). This locks
 * allocators, so it must not be called during measurement.
 */
inline void
ReleaseFreeMemory()
{
#if defined(__GLIBC__)
  ::malloc_trim(0);
#endif
}

}  // namespace dbgroup::benchmark::component

#endif  // DBGROUP_BENCHMARK_COMPONENT_MEMORY_HPP_
