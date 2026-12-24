# C++ Benchmarker

[![Ubuntu 26.04](https://github.com/dbgroup-nagoya-u/cpp-benchmark/actions/workflows/ubuntu_26.yaml/badge.svg?branch=main)](https://github.com/dbgroup-nagoya-u/cpp-benchmark/actions/workflows/ubuntu_26.yaml) [![Ubuntu 24.04](https://github.com/dbgroup-nagoya-u/cpp-benchmark/actions/workflows/ubuntu_24.yaml/badge.svg?branch=main)](https://github.com/dbgroup-nagoya-u/cpp-benchmark/actions/workflows/ubuntu_24.yaml) [![macOS](https://github.com/dbgroup-nagoya-u/cpp-benchmark/actions/workflows/mac.yaml/badge.svg?branch=main)](https://github.com/dbgroup-nagoya-u/cpp-benchmark/actions/workflows/mac.yaml)

- [Build](#build)
    - [Supported Platforms](#supported-platforms)
    - [Prerequisites](#prerequisites)
    - [Build Options](#build-options)
    - [Build and Run Unit Tests](#build-and-run-unit-tests)
- [Usage](#usage)
    - [Linking by CMake](#linking-by-cmake)
    - [Defining Common Command Line Options by Abseil Flags](#defining-common-command-line-options-by-abseil-flags)
    - [Preventing Compiler Optimizations](#preventing-compiler-optimizations)
    - [Outputting Additional Metrics](#outputting-additional-metrics)
    - [Outputting Timelines](#outputting-timelines)
    - [Outputting Memory Timelines](#outputting-memory-timelines)
    - [Excluding Warm-up Phases](#excluding-warm-up-phases)
    - [Pinning Worker Threads](#pinning-worker-threads)
    - [Executing Operations in Parallel without Measurement](#executing-operations-in-parallel-without-measurement)
    - [Flowchart of User-defined Functions in RunBench](#flowchart-of-user-defined-functions-in-runbench)
    - [Definitions of Measured Values](#definitions-of-measured-values)
- [Measuring over Parameters](#measuring-over-parameters)
- [Plotting Results](#plotting-results)
- [Acknowledgments](#acknowledgments)

## Build

### Supported Platforms

This library primarily targets Linux (Ubuntu 24.04 and later), on which all the features are available. It also builds and runs on macOS, but Linux-specific features are disabled there instead of causing errors:

- [Pinning worker threads](#pinning-worker-threads): workers are not pinned because the CPU topology is unavailable.
- [Outputting memory timelines](#outputting-memory-timelines): the RSS is regarded as zero, and freed memory is not returned to the OS before reading it.

New features may also be Linux-specific in the same manner.

### Prerequisites

```bash
sudo apt update && sudo apt install -y \
  build-essential \
  cmake
cd <path_to_your_workspace>
git clone https://github.com/dbgroup-nagoya-u/cpp-benchmark.git
```

CMake fetches the other dependencies during the configuration: [cpp-utility](https://github.com/dbgroup-nagoya-u/cpp-utility), [Abseil](https://abseil.io/) if `CPP_BENCH_BUILD_ABSL_FLAGS` is `ON`, and [GoogleTest](https://github.com/google/googletest) for unit tests.

### Build Options

#### Parameters for Benchmarks

- `CPP_BENCH_SPARE_THREAD_NUM`: the number of thread IDs reserved in addition to worker threads for the main and background threads (default: `8`).
    - `dbgroup::benchmark::ParseThreadNum` extends the maximum number of threads in `IDManager` of [cpp-utility](https://github.com/dbgroup-nagoya-u/cpp-utility) to a given number of threads plus this value if needed.
- `CPP_BENCH_BUILD_ABSL_FLAGS`: build `dbgroup::cpp_bench_absl`, which defines common command line options by [Abseil Flags](https://abseil.io/docs/cpp/guides/flags), if `ON` (default: `OFF`).
    - If a parent project does not provide `absl::flags`, Abseil LTS is fetched.

#### Parameters for Unit Testing

- `CPP_BENCH_BUILD_TESTS`: build unit tests for this repository if `ON` (default: `OFF`).
- `DBGROUP_TEST_THREAD_NUM`: the maximum number of threads to perform unit tests (default `2`).
- `CPP_BENCH_TEST_SANITIZER`: sanitizers for unit tests and their dependencies (default: `none`).
    - `thread`: use ThreadSanitizer.
    - `address`: use AddressSanitizer and UndefinedBehaviorSanitizer.

### Build and Run Unit Tests

```bash
cmake -S . -B build/release \
  -DCMAKE_BUILD_TYPE=Release \
  -DCPP_BENCH_BUILD_TESTS=ON
cmake --build build/release --parallel
ctest --test-dir build/release
```

## Usage

### Linking by CMake

Add this library to your build in `CMakeLists.txt`.

```cmake
FetchContent_Declare(
    cpp-benchmark
    GIT_REPOSITORY "https://github.com/dbgroup-nagoya-u/cpp-benchmark.git"
    GIT_TAG "<commit_tag_you_want_to_use>"
)
FetchContent_MakeAvailable(cpp-benchmark)

add_executable(
  <target_bin_name>
  [<source> ...]
)
target_link_libraries(<target_bin_name> PRIVATE
  dbgroup::cpp_bench
)
```

### Defining Common Command Line Options by Abseil Flags

If `CPP_BENCH_BUILD_ABSL_FLAGS` is `ON`, `dbgroup::cpp_bench_absl` (declared in `dbgroup/benchmark/absl_flags.hpp`) defines the following command line options for settings of `Benchmarker::Builder`. Do not define options with the same names in your programs.

| Option | Default | Setting |
|---|---|---|
| `--num_thread` | half the number of logical cores | `SetThreadNum` |
| `--timeout` | `1h` (rounded up to seconds) | `SetTimeOut` |
| `--seed` | a seed generated once in a process | `SetRandomSeed` |
| `--affinity` | `none` (`compact` or `scatter`) | `SetAffinity` |
| `--timeline_interval` | `0` (disabled; truncated to milliseconds) | `SetTimelineInterval` |
| `--target_latency` | `kDefaultTargetLatency` | `SetTargetLatency` |
| `--csv` | `false` | `OutputAsCSV` |
| `--memory_timeline` | `false` (requires `--timeline_interval`) | `SetMemoryBaseline` |

```cmake
set(CPP_BENCH_BUILD_ABSL_FLAGS ON)
FetchContent_MakeAvailable(cpp-benchmark)
target_link_libraries(<target_bin_name> PRIVATE
  dbgroup::cpp_bench_absl  # also links absl::flags_parse
)
```

```cpp
#include <absl/flags/parse.h>
#include <dbgroup/benchmark/absl_flags.hpp>

auto
main(int argc, char *argv[])  //
    -> int
{
  ::dbgroup::benchmark::flags::AddFlagsToHelp();  // show the options with --help
  absl::ParseCommandLine(argc, argv);
  ::dbgroup::benchmark::flags::ValidateFlags();  // check combinations of the options

  const auto baseline = ::dbgroup::benchmark::flags::ReadMemoryBaseline();  // before construction
  Target target{};
  Builder builder{target, "Bench name", op_engine};
  ::dbgroup::benchmark::flags::ApplyFlags(builder, baseline);  // set all the options
  builder.Build()->Run();
  return 0;
}
```

- Accessors such as `GetThreadNum` and `GetRandomSeed` return each option for other uses (e.g., `GetThreadNum` for `ExecuteInParallel`). `GetThreadNum` and `ApplyFlags` extend the maximum number of threads in `IDManager` as `ParseThreadNum` does, because Abseil Flags does not parse default values.
- Abseil Flags shows only the options defined in the main source file with `--help` by default. `AddFlagsToHelp` adds those of this library while keeping the other settings of `absl::FlagsUsageConfig`.
- Abseil Flags checks each option separately. `ValidateFlags` checks combinations of the options (e.g., `--memory_timeline` without `--timeline_interval`), and outputs an error message and exits with `EXIT_FAILURE` if any is invalid, as Abseil Flags does for invalid values.
- `ReadMemoryBaseline` reads a baseline of [memory timelines](#outputting-memory-timelines) only if `--memory_timeline` is given (otherwise, it returns `std::nullopt`), so call it before constructing a target and give the result to `ApplyFlags`. `ApplyFlags` throws `std::invalid_argument` if `--memory_timeline` is given without a baseline.

### Preventing Compiler Optimizations

Compilers may remove computations whose results are never used (e.g., the sum of read values in `Target::Execute`), and then benchmarks measure nothing. Pass such results to `dbgroup::benchmark::DoNotOptimize` (defined in `dbgroup/benchmark/utility.hpp`) to retain them. This function is based on `benchmark::DoNotOptimize` in [Google Benchmark](https://github.com/google/benchmark).

```cpp
size_t sum = 0;
for (size_t i = 0; i < kElementNum; ++i) {
  sum += page.values[i];
}
::dbgroup::benchmark::DoNotOptimize(sum);
```

### Outputting Additional Metrics

`Builder::AddMetric` adds a metric output in addition to throughput and latency (e.g., memory usage). A given function returns measurements (`dbgroup::benchmark::Measurement` defined in `dbgroup/benchmark/utility.hpp`), each of which is output as a row of `metric,op,stat,value` in CSV format.

```cpp
builder.AddMetric("Memory", "byte", [&] {
  const auto &[used, allocated] = target.MemoryUsage();
  return std::vector<::dbgroup::benchmark::Measurement>{
      {"Used", "Total", used},
      {"Allocated", "Total", allocated},
  };
});
```

```text
Memory [byte]:
  Used      :       123,456,789
  Allocated :     2,345,678,901
```

```csv
Memory,Used,Total,123456789
Memory,Allocated,Total,2345678901
```

- Functions are called after measurement (i.e., after all the workers have finished and `Target::PostProcess` has been called) in the main thread, so they can take time without affecting measured values. Their metrics are output after latency in the order of their addition.
- A value is `uint64_t` or `double`. Integers are output without decimals, and floating-point numbers are output with two decimals in text format and with up to 15 significant digits in CSV format.
- In text format, statistics are shown beside operations (e.g., `Read (Avg)`) only if they differ in a metric. Metrics without measurements are not output.
- If a function throws an exception, `Benchmarker::Run` rethrows it without outputting any results.

### Outputting Timelines

`Builder::SetTimelineInterval` outputs throughput and latency for each interval in addition to overall results, which is useful for observing changes in performance during a benchmark (e.g., in workloads with phases). Timelines are disabled by default (i.e., an interval of zero).

```cpp
builder.SetTimelineInterval(std::chrono::milliseconds{100});
```

```text
Throughput Timeline [OPS/s]:
     0.100 s:      9,511,800.00
     0.200 s:      9,468,900.00
  ...
  (the first worker finished at 10.001 s)
```

```csv
ThroughputTimeline,Read,0.100,4765640.000000
ThroughputTimeline,Total,0.100,9531270.000000
LatencyTimeline(0.99),Read,0.100,933
LatencyTimeline(0.99),Total,0.100,1073
FirstWorkerEnd,Total,Time,10.001
```

- The third column in CSV format is the end of each interval in seconds from the start of measurement. The last interval ends at the end of the last operation, so it may be shorter or longer than the others: if it is shorter than 10% of the interval (e.g., a fraction after a timeout that is a multiple of the interval), it is merged into the previous one because its throughput is unstable.
- In CSV format, throughput is output for each operation (with executions in the whole benchmark) and `Total` in all the intervals, where intervals without executions have zero throughput. Latency is output for each percentile given by `Builder::SetTargetLatency` only in intervals with executions.
- In text format, only total throughput is output.
- The time when the first worker finished (i.e., ran out of operations or stopped by a timeout) is also output in seconds from the start of measurement. After that, the remaining workers run with lower contention, so throughput may rise at the end of timelines (see `Termination` in [Definitions of Measured Values](#definitions-of-measured-values)). Workers without operations are ignored.
- Timelines in CSV format can be plotted over time by [`tools/plot`](tools/plot) with `-x time` (and results for each phase with `-x phase`), where `--trim-tail` removes intervals after the first worker finished.
- Each worker keeps stopwatches (about 16 KiB each) for each operation type and interval, so memory usage grows with the length of benchmarks (e.g., about 100 MiB per worker for 11 operation types and 600 intervals).

### Outputting Memory Timelines

`Builder::SetMemoryBaseline` outputs memory usage of a benchmark target for each interval of timelines, which is useful for observing its growth during a benchmark (e.g., in workloads with inserts). Read the resident set size (RSS) of the process by `dbgroup::benchmark::ReadMemoryUsage` (declared in `dbgroup/benchmark/utility.hpp`) before constructing a target, and give it as a baseline to exclude memory used before the construction (e.g., datasets and operations).

```cpp
const auto baseline = ::dbgroup::benchmark::ReadMemoryUsage();  // before construction
Target target{};
target.Construct(...);  // e.g., loading records in bulk

Builder builder{target, "Target", op_engine};
builder.SetTimelineInterval(std::chrono::milliseconds{100});  // required
builder.SetMemoryBaseline(baseline);
builder.Build()->Run();
```

```text
Memory Timeline [byte]:
     0.000 s:     1,610,612,736
     0.100 s:     1,611,137,024
  ...
```

```csv
MemoryTimeline,RSS,0.000,1610612736
MemoryTimeline,RSS,0.100,1611137024
```

- The main thread reads the RSS at the start of measurement and the end of each interval until all the workers finish or the timeout, and outputs it in bytes after subtracting the baseline and the stopwatches allocated by workers for each interval (see above). The third column in CSV format is the time in seconds from the start of measurement.
- Values are approximate: the RSS includes memory allocated by workers other than stopwatches (e.g., their stacks and thread-local data of targets) and that kept by allocators for reuse. To reduce the latter, both `ReadMemoryUsage` and the benchmarker before measurement return freed memory to the OS if possible (i.e., `malloc_trim` with glibc), so that temporary memory for the construction is excluded. Values may be negative if memory used before the construction is released.
- `Builder::Build` throws `std::invalid_argument` if timelines are disabled. On platforms without `/proc/self/statm` (e.g., macOS), the RSS is regarded as zero.
- With [Abseil Flags](#defining-common-command-line-options-by-abseil-flags), `--memory_timeline` enables memory timelines through `ReadMemoryBaseline` and `ApplyFlags`.
- [cpp-benchmark-plot](tools/plot) draws memory timelines in CSV format by `-y rss -x time`.

### Excluding Warm-up Phases

If `OperationEngine::OPIter` has `GetPhase()`, which returns the phase of the next operation (i.e., `*iter`) as `size_t`, results are also output for each phase, and `Builder::SetWarmUpPhaseNum` excludes warm-up phases from overall results. `GetPhase` is called for each operation, so it should be lightweight (e.g., returning a phase cached in `operator++`, such as one given by `dbgroup::benchmark::PhaseTracker` of cpp-utility).

```cpp
class OPIter
{
  ...
  auto GetPhase() const noexcept -> size_t { return phase_; }  // optional
};

builder.SetWarmUpPhaseNum(1);  // exclude phase 0 from overall results
```

```text
Throughput by Phase [OPS/s]:
  0 (warm-up)   :        129,598.83
  1             :        542,108.88
```

```csv
PhaseThroughput,Read,1,542108.884551
PhaseThroughput,Total,1,542108.884551
PhaseLatency(0.99),Read,1,4176
PhaseLatency(0.99),Total,1,4176
```

- Phases [0, n) given by `Builder::SetWarmUpPhaseNum(n)` are excluded from overall throughput and latency, but results for each phase and timelines include them. `Builder::Build` throws `std::invalid_argument` if warm-up phases are given but `OPIter` has no `GetPhase`.
- The third column in CSV format is the ID of each phase. Throughput of each phase is computed in the same way as overall throughput (see [Definitions of Measured Values](#definitions-of-measured-values)). In CSV format, throughput is output for each operation (with executions in any phase) and `Total` in all the phases, and latency is output only in phases with executions. In text format, only total throughput is output.
- Without `GetPhase`, outputs are the same as before, and measurement has no additional overheads.

### Pinning Worker Threads

`Builder::SetAffinity` pins worker threads to logical CPUs according to `dbgroup::thread::AffinityPolicy` of [cpp-utility](https://github.com/dbgroup-nagoya-u/cpp-utility) (defined in `dbgroup/thread/affinity.hpp`). Workers are not pinned by default (`kNone`).

```cpp
builder.SetAffinity(::dbgroup::thread::AffinityPolicy::kCompact);
```

- `kCompact` fills a last-level cache (LLC) group, then the next one in the same NUMA node, and then the next NUMA node. `kScatter` uses LLC groups in a round-robin manner, alternating NUMA nodes. In both policies, SMT siblings (and efficient cores of hybrid CPUs) are used last.
- Logical CPUs are restricted to those allowed for the process (e.g., by `numactl` or `taskset`). If there are more workers than logical CPUs, the remaining workers are pinned in the same order again, which is useful for testing oversubscription.
- Each worker pins itself before `Target::SetUpForWorker`, so its thread-local data are allocated on its NUMA node. The main thread is not pinned.
- If the CPU topology is unavailable (e.g., on platforms other than Linux), workers are not pinned, and `...Skip pinning workers: CPU topology is unavailable.` is output in text format.
- `dbgroup::benchmark::ParseAffinityPolicy` (`dbgroup::thread::ParseAffinityPolicy` of cpp-utility, exported by `dbgroup/benchmark/validator.hpp`) converts the name of a policy (`none`, `compact`, or `scatter`) into `AffinityPolicy`, and `dbgroup::benchmark::ValidateAffinityPolicy` checks such a name given as a command line argument by [gflags](https://github.com/gflags/gflags) (e.g., `DEFINE_validator(affinity, &::dbgroup::benchmark::ValidateAffinityPolicy)`).

### Executing Operations in Parallel without Measurement

`dbgroup::benchmark::ExecuteInParallel` (defined in `dbgroup/benchmark/parallel.hpp`) executes operations on a target in parallel without measurement, which is useful for preparing a target before benchmarking (e.g., inserting initial records into an index). The i-th operation is generated by `gen(i)` for i in [0, `op_num`), and each thread executes a contiguous range of operations in ascending order. Note that threads call `gen` concurrently, so it must be thread-safe.

```cpp
const auto cnt = ::dbgroup::benchmark::ExecuteInParallel(
    target, entries.size(), thread_num, [&](const size_t i) {
      const auto &[key, payload] = entries[i];
      return std::pair{OPType::kInsert, Operation{key, payload}};
    });
if (cnt != entries.size()) {
  // some insertions have failed
}
```

- Each thread calls `Target::SetUpForWorker` before and `Target::TearDownForWorker` after its operations, but `Target::PreProcess` and `Target::PostProcess` are not called.
- This function returns the sum of values returned by `Target::Execute`, so it can be used to check failed operations.
- If any thread throws an exception, the other threads stop before their next operations, and this function rethrows the first exception after joining all the threads. Even in this case, each thread calls `Target::TearDownForWorker` if its `Target::SetUpForWorker` has succeeded.
- An optional fifth argument pins threads in the same manner as `Builder::SetAffinity` (e.g., `ExecuteInParallel(target, op_num, thread_num, gen, AffinityPolicy::kCompact)`). Passing the same policy as a benchmark lets the same logical CPUs prepare and access a target.

### Flowchart of User-defined Functions in RunBench

```mermaid
flowchart TD
    setup_worker["`Target::SetUpForWorker
    (called from each worker)`"]
    execute["`Target::Execute
    (called from each worker)`"]
    teardown_worker["`Target::TearDownForWorker
    (called from each worker)`"]

    setup_worker --> Target::PreProcess
    Target::PreProcess --> execute
    execute --> Target::PostProcess
    Target::PostProcess --> teardown_worker
    
```

### Definitions of Measured Values

This benchmarker is designed to compare the relative performance of operations whose latency ranges from hundreds of nanoseconds to several microseconds.

- **Latency**: Each worker measures only the duration of each `Target::Execute` call. Preparation for each operation (i.e., generating it with `OperationEngine::OPIter`) is excluded from measurements because it depends on workloads. If `Target::Execute` returns `n > 1` (e.g., the number of records read by a scan), the measured duration divided by `n` is recorded as the latency of `n` executions.
- **Percentile latency**: Latency is recorded in a fixed-size sketch based on DDSketch, so percentiles are approximate with a relative error of about 0.7%. Percentiles are given by `Builder::SetTargetLatency` (default: `dbgroup::benchmark::kDefaultTargetLatency`, i.e., `0.01,0.25,0.5,0.75,0.9,0.95,0.99,0.999,0.9999`), where `0` and `1.0` give the exact minimum and maximum. `dbgroup::benchmark::ParseTargetLatency` (defined in `dbgroup/benchmark/validator.hpp`) converts such a comma-separated list given as a command line argument.
- **Throughput**: The total number of executions is divided by the average measured duration per worker (i.e., the sum of measured durations divided by the number of workers). Thus, throughput is another view of average latency rather than wall-clock throughput, and it is intended for relative comparisons. Throughput of each operation type is computed only from the measured durations of that type, so the sum of them does not necessarily equal the total throughput.
- **Timeline**: Intervals start when workers start measurement, and each operation is counted in the interval where it starts (i.e., where the previous operation of the same worker ended). Throughput in each interval is the number of executions divided by the length of the interval (i.e., wall-clock throughput), unlike overall throughput. Thus, overall throughput is not equal to the average of throughput in intervals.
- **Termination**: Each worker stops when its `OperationEngine::OPIter` runs out of operations (e.g., in workloads that build or destroy an index) or when a timeout expires (see `Builder::SetTimeOut`), whichever comes first. When the timeout expires, each worker stops after completing its current operation. Note that if some workers finish earlier than others, the remaining workers run with lower contention. Thus, in workloads measured until a timeout, let `OperationEngine::OPIter` generate enough operations so that no worker runs out of them before the timeout.
- **Overheads**: Each measured duration includes the overhead of reading a clock (typically tens of nanoseconds), which is not negligible for operations shorter than hundreds of nanoseconds.

## Measuring over Parameters

[`tools/measure`](tools/measure) provides a Python package to run a benchmark for every combination of CLI options and parameters of input YAML files in a config file, and to output the results in CSV format with a header. See [its README](tools/measure/README.md) for details.

## Plotting Results

[`tools/plot`](tools/plot) provides a Python package to convert results in CSV format (`--csv`) into SVG or PDF figures for slides and papers with tables of their statistics (CSV and Markdown). See [its README](tools/plot/README.md) for details.

## Acknowledgments

<!-- cSpell:disable -->
This work is based on results from project JPNP16007 commissioned by the New Energy and Industrial Technology Development Organization (NEDO), and it was supported partially by KAKENHI (JP16H01722, JP20K19804, JP22H03594, and JP25K21206).

We used Claude, an AI model developed by Anthropic, to assist with development tasks such as debugging.
