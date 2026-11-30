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

// C++ standard libraries
#include <cstdlib>
#include <exception>
#include <iostream>
#include <shared_mutex>

// external C++ libraries
#include <dbgroup/benchmark/benchmarker.hpp>

// local sources
#include "operation_engine.hpp"
#include "target.hpp"

auto
main(  //
    [[maybe_unused]] const int argc,
    [[maybe_unused]] const char* const argv[])  //
    -> int
{
  using Target = ::dbgroup::example::Target<std::shared_mutex>;
  using OperationEngine = ::dbgroup::example::OperationEngine;
  using Benchmarker = ::dbgroup::benchmark::Benchmarker<Target, OperationEngine>;
  using Builder = typename Benchmarker::Builder;

  try {
    Target target{};
    OperationEngine op_engine{};
    // keep the builder mutable to configure it with the setters below
    Builder builder{target, "std::shared_mutex", op_engine};  // NOLINT(misc-const-correctness)
    // builder.SetThreadNum(...);
    // builder.SetTargetLatency(...);
    // builder.SetTimeOut(...);
    // builder.SetRandomSeed(...);
    // builder.OutputAsCSV(...);
    const auto bench = builder.Build();
    bench->Run();
  } catch (const std::exception& e) {
    std::cerr << "Benchmark failed: " << e.what() << "\n";
    return EXIT_FAILURE;
  } catch (...) {
    std::cerr << "Benchmark failed due to an unknown exception.\n";
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}
