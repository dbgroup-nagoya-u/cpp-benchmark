# cpp-benchmark-measure

`cpp-benchmark-measure` runs a benchmark with cpp-benchmark for every combination of parameters in a config file, and outputs the results in CSV format with a header, which [cpp-benchmark-plot](../plot) converts into figures.

- [Installation](#installation)
- [Basic Usage](#basic-usage)
- [Resuming Measurement](#resuming-measurement)
- [Environment of Measurement](#environment-of-measurement)
- [Config Files](#config-files)
- [Values of CLI Options](#values-of-cli-options)
- [Parameters of Input Files](#parameters-of-input-files)
- [Varying Parameters One at a Time](#varying-parameters-one-at-a-time)
- [Output CSV Files](#output-csv-files)
- [Profiles for Benchmarks](#profiles-for-benchmarks)
- [Development](#development)

## Installation

Install this directory as a Python package (Python 3.12 or later), fixing the version by a commit hash as `GIT_TAG` in CMake. For example, list it in `pyproject.toml` of scripts of a benchmark for [uv](https://docs.astral.sh/uv/).

```toml
[project]
name = "<benchmark>-scripts"
version = "0.0.0"
requires-python = ">=3.12"
dependencies = ["cpp-benchmark-measure"]

[tool.uv]
package = false  # the scripts are run as they are

[tool.uv.sources]
cpp-benchmark-measure = { git = "https://github.com/dbgroup-nagoya-u/cpp-benchmark.git", rev = "<commit_hash>", subdirectory = "tools/measure" }
```

The package provides the `cpp-benchmark-measure` command and the `cpp_benchmark_measure` module, whose `main` runs the command with settings specific to a benchmark (see [Profiles for Benchmarks](#profiles-for-benchmarks)).

```bash
# in the directory of `pyproject.toml` (installing the package into `.venv` at the first run)
uv run cpp-benchmark-measure --help
```

Scripts beside `pyproject.toml` can be run directly in the same environment with a shebang `#!/usr/bin/env -S uv run`, because `uv run` finds `pyproject.toml` from the directory of a script. pip can also install the package by `pip install "cpp-benchmark-measure @ git+https://github.com/dbgroup-nagoya-u/cpp-benchmark.git@<commit_hash>#subdirectory=tools/measure"`.

## Basic Usage

Give a benchmark binary and a config file. Progress and errors are output to stderr.

```bash
# measure with a config file and output results to out/raw/config.csv beside it
cpp-benchmark-measure ./build/release/bench config.yaml

# output results to a given CSV file
cpp-benchmark-measure ./build/release/bench config.yaml -o results.csv

# add results to an existing CSV file (its header must match)
cpp-benchmark-measure ./build/release/bench config.yaml -o results.csv --append

# resume interrupted measurement (see below)
cpp-benchmark-measure ./build/release/bench config.yaml -o results.csv --resume

# show combinations and generated input files without running benchmarks
cpp-benchmark-measure ./build/release/bench config.yaml --dry-run

# vary only some of parameters with defaults (see below)
cpp-benchmark-measure ./build/release/bench config.yaml -o results.csv --vary skew num_thread

# override values in the config file (e.g., a trial run with a small input)
cpp-benchmark-measure ./build/release/bench config.yaml -o trial.csv \
  --set repeat=1 size=1e6 duration=1 'num_thread=[1, 2]'
```

- Results are output to `out/raw/<name>.csv` in the directory of the config file `<name>.yaml` by default (e.g., `bin/out/raw/sample.csv` for `bin/sample.yaml`), regardless of the working directory. `--append` and `--resume` also use this file unless `-o` is given.
- `-o -` outputs results to the standard output, in which case neither logs nor compressed files are output.
- The directory of the output file is created if it does not exist.
- An existing output file is not overwritten: `--append` adds results without a header if the header of the file matches, and the command fails before measurement otherwise.
- Results are output after each run. If a run fails, the command reports it and continues the others, and finally exits with an error.
- The output file and its log are compressed by Zstandard after all the runs are completed (see [Output CSV Files](#output-csv-files)).
- `--dry-run` shows the total number of runs and that of each input file with its range in the progress (e.g., `[1-135]`), which helps to estimate the total time of measurement. It also shows the number of runs for each parameter varied one at a time.
- `--set NAME=VALUE` overrides a value in the config file without editing it, where `VALUE` is in YAML (e.g., `'num_thread=[1, 2]'` for a list and `retry=` for an empty string). `NAME` is a parameter in `params`, a CLI option, or another top-level key (e.g., `repeat`). Values of a parameter with `path` are replaced, and those of the other parameters (e.g., templates) are selected by their names (e.g., `workload=[a, c]`). Parameters and CLI options with `default` are fixed to the given values.
- Benchmark processes inherit policies of `numactl` and other tools that run the command (e.g., `numactl -N 0 -m 0 cpp-benchmark-measure ...`).

## Resuming Measurement

Measurement with `-o` outputs a log beside the output file (e.g., `results.csv.log`). If measurement is interrupted (e.g., by `Ctrl+C` or a reboot), add `--resume` to the same command (replacing `--append` if given) to measure only the remaining runs. `--resume --dry-run` shows the number of them.

- Completed runs are skipped, and interrupted and failed ones run again from the beginning. Results of the interrupted run in the output file are removed if any.
- Measurement is not resumed if the parameters (including templates, `--vary`, and `--set`), the number of available CPUs, or the benchmark binary was changed, or if the output file was edited after the interruption. Changes in other files (e.g., shared libraries and datasets read by the binary) are not detected.
- The log has a JSON object in each line: `plan` (the settings and arguments), `start`, `done`, and `failed` (each run with its number in the progress), `resume`, and `environment` (see [Environment of Measurement](#environment-of-measurement)). It is compressed with the output file after all the runs are completed (e.g., `results.csv.log.zst`), and `--append` restores it and adds another `plan`, after which only the added measurement can be resumed.
- The log is locked during measurement, so that the same measurement does not run twice.

## Environment of Measurement

The log beside the output file also has the environment of measurement, which is collected without root privileges. Items not available (e.g., in virtual machines or OSs other than Linux) are omitted.

An `environment` record is output when measurement is started, added (`--append`), and resumed (`--resume`), and has the following items. If some of them were changed before resuming measurement (e.g., the kernel was updated), a note is output to stderr, but measurement is resumed.

| Item | Contents |
| :-- | :-- |
| `host`, `machine` | the host name, and the vendor, product, board, and BIOS of the machine |
| `os` | the distribution, the kernel, and its boot options |
| `cpu` | fields of `lscpu` (e.g., the model, topology, caches, and mitigations of vulnerabilities), the microcode, SMT, turbo boost, isolated CPUs, and frequency scaling (e.g., governors) |
| `memory`, `numa` | the memory size, huge pages, and CPUs, memory, and distances of each NUMA node |
| `kernel` | NUMA balancing, address space randomization, swappiness, and the clock source |
| `process` | CPUs and NUMA nodes allowed by `numactl` and `taskset`, the memory policy, the nice value, and environment variables that may affect performance (`LD_PRELOAD`, `LD_LIBRARY_PATH`, and those of memory allocators and OpenMP) |
| `tool` | versions of this package and Python |

The `start`, `done`, and `failed` records of each run have the state of the machine just before or after the run in `state`: load averages, available memory, used swap, and, if available, the maximum temperature of CPUs in degrees Celsius and the total number of times that cores were throttled. They help to find runs disturbed by other processes or heat.

[cpp-benchmark-plot](../plot/README.md#environment-of-measurement) summarizes the log in Markdown for reading. Use `jq` to see all the items (with `zstdcat results.csv.log.zst | jq ...` after the log is compressed).

```bash
# show the environment
jq 'select(.event == "environment").environment' results.csv.log

# show load averages (1, 5, and 15 minutes) and temperature before each run
jq -c 'select(.event == "start") | [.run, .state.load, .state.cpu_temperature]' results.csv.log
```

Sizes are in bytes, and frequencies are in kHz. Note that the log has the host name, paths in arguments, and the above environment variables, when publishing it with results.

## Config Files

A config file gives CLI options of a benchmark binary and, for benchmarks reading a YAML file given as the last argument, a template of the input file and parameters overriding it. Paths are relative to the config file.

```yaml
template: input.yaml  # an input YAML file used as a template (optional)
repeat: 5             # repeat each benchmark (default: 1)

params:  # parameters overriding the template (see below)
  skew:
    path: workload.skew
    values: [0.0, 1.0, 2.0]

# the other keys are CLI options of the benchmark binary (a list is swept)
num_thread: { divide_cpus: 8 }
affinity: compact
seed: null  # omitted (i.e., the default value)
timeout: 1h
```

The command runs the benchmark binary with `--csv` for every combination of the values of `params` and CLI options, `repeat` times each.

- CLI options are given as `--<name>=<value>` (or `--<name>` for `true`) and checked with `--helpfull` of the binary (Abseil or gflags) before measurement. `--csv` is given by the command, and flags defined by Abseil (e.g., `--flagfile`) cannot be given.
- Give options that affect performance (e.g., `num_thread`) even if they are default ones, so that the results show them.
- The command overrides fields of the template with parameters, and gives the generated input files to the binary as temporary files. Without `template` (and parameters switching templates), the binary runs without input files.

## Values of CLI Options

Each CLI option is one of the following forms.

```yaml
seed: 1                                            # a fixed value
affinity: [compact, scatter]                       # a list of values to be swept
page_size: { start: 512, stop: 65536, factor: 2 }  # values at regular intervals (see below)
num_init_thread: { max_cpus: true }                # the number of available logical CPUs
num_thread: { divide_cpus: 8 }                     # available CPUs divided into eight parts
```

- Write a comma-separated list as a string (e.g., `target_latency: "0.5,0.99"`), because a list is swept.
- An empty string gives an option without a value (e.g., `--retry=`), which leaves an optional flag of Abseil unset, and is output as an empty cell.
- `{start: <a>, stop: <b>, step: <c>}` generates values from `a` to `b` (inclusive) at regular intervals. Use `divide: <n>` (the number of equal parts) or `factor: <r>` (a ratio, e.g., 2 for powers of two) instead of `step` as needed.
- `{divide_cpus: <n>}` divides the number of available logical CPUs into `n` equal parts, rounding them down, replacing zero with one, and removing duplicates (e.g., `[1, 2, 4, ..., 14, 16]` for `n = 8` with 16 CPUs). `min: <m>` replaces values less than `m` with `m` instead (e.g., `{divide_cpus: 8, min: 2}` gives `[2, 4, ..., 14, 16]` for benchmarks needing two or more threads). `select: [<i>, ...]` keeps only `i` parts of them in the order (e.g., `{divide_cpus: 2, select: [1, 2]}` gives `[8, 16]`, a half of CPUs and all of them, and `{divide_cpus: 8, select: [4, 7, 8]}` gives `[8, 14, 16]`), which `$cpus*i/n` of cpp-benchmark-plot selects among results.
- Available CPUs are those of the command, so they reflect `numactl` and `taskset`.

Generated values are integers if `start`, `stop`, and `step` (or `factor`) are integers (or `divide` gives integral steps), and floating-point numbers otherwise. They are computed in decimal, so they are output as written (e.g., `0.3` instead of `0.30000000000000004`).

## Parameters of Input Files

Each parameter in `params` is one of the following forms. Its values are given as a list or as values at regular intervals as CLI options.

```yaml
params:
  # set a value to a field of the template (indices select elements of lists, e.g., `phases.1.duration`)
  index_size:
    path: dataset.num
    values: [1e7, 1e8]

  # values at regular intervals
  skew:
    path: workload.skew
    values: { start: 0.0, stop: 2.0, step: 0.25 }

  # set the same values to multiple fields with lists
  scan_size:
    path: [workload.scan_size.min, workload.scan_size.max]
    values: { start: 1, stop: 1024, factor: 2 }

  # also set one minus each value to another field (e.g., read ratios for write ratios)
  write_ratio:
    path: workload.ratios.update
    complement: workload.ratios.read
    values: { start: 0.0, stop: 1.0, step: 0.1 }

  # divide one minus each value in proportion to weights (e.g., read and scan ratios of 3:1)
  insert_ratio:
    path: workload.ratios.insert
    complement: { workload.ratios.read: 3, workload.ratios.scan: 1 }
    values: [0.0, 0.2]

  # set fields for each value (e.g., operation ratios for each label)
  operations:
    values:
      read_update: { workload.ratios: { read: 0.95, update: 0.05 } }
      scan_insert: { workload.ratios: { scan: 0.95, insert: 0.05 } }

  # switch templates instead of `template` (only one parameter)
  input:
    template: { a: input_a.yaml, b: input_b.yaml }
```

- Paths are dot-separated keys of mappings and indices of lists. The last key of a path may be new, but the others must exist in the template.
- A list of `complement` sets one minus each value to each field (e.g., ratios of phases), and a mapping divides it in proportion to the weights. Values of `complement` are also computed in decimal.

## Varying Parameters One at a Time

Parameters and CLI options with `default` are varied one at a time, while the others are fixed to their defaults, instead of all the combinations of their values. This measures performance over each of them in one config file and outputs the results to the same CSV file.

```yaml
num_thread: { values: { divide_cpus: 8 }, default: { max_cpus: true } }

params:
  write_ratio:
    path: workload.ratios.update
    complement: workload.ratios.read
    values: { start: 0.0, stop: 1.0, step: 0.1 }
    default: [0.05, 0.5]  # a value or a list (a range is also allowed)
  skew:
    path: workload.skew
    values: { start: 0.0, stop: 2.0, step: 0.25 }
    default: 1.0
  operations:  # without `default`, all the values are combined with each of the others
    values:
      read_update: { workload.ratios.read: 0.95 }
      scan_update: { workload.ratios.scan: 0.95 }
```

The above config file varies `num_thread` with `write_ratio` of 0.05 and 0.5 and `skew` of 1.0, then `write_ratio` with the number of available CPUs and `skew` of 1.0, and finally `skew` with the others' defaults, for each value of `operations`.

- They are varied in the order of the config file (`params` at its position), and combinations measured before are skipped (e.g., those with all the defaults), so that each combination is measured once.
- A CLI option with `default` is a mapping of `values` and `default`, whose values are given in the same forms as CLI options.
- Defaults of a parameter with `path` are given in the same forms as `values`, and those of the other parameters are some of their values (e.g., `default: read_update` or names of templates).
- `--vary` selects parameters and CLI options to be varied (e.g., `--vary skew` to measure performance over skew parameters again, and `--vary skew num_thread` for both of them).
- Parameters and CLI options with `default` can list competitors measured while they are varied with the key of competitors (e.g., `competitors: [b_tree]` for an option used only by some of them). Results of each competitor are skipped only if they were measured before. If all the varied parameters and CLI options list competitors, all the competitors are measured with the defaults first, so that the others are also measured (except with `--vary`, which measures only the listed ones).

## Output CSV Files

Results are output to a CSV file as it is during measurement, and it is replaced with a compressed file (e.g., `results.csv` with `results.csv.zst`) after all the runs are completed, so that raw data can be kept in small files. The log beside it is also compressed (e.g., `results.csv.log` into `results.csv.log.zst`). Each compressed file is checked to have the same content before the original one is removed.

- Files are not compressed if some runs failed or measurement was interrupted. `--resume` compresses them after completing the remaining runs.
- `--append` restores the CSV file and its log from the compressed ones, which are kept until they are replaced after the added measurement.
- cpp-benchmark-plot reads both of them. Use `zstd -dc results.csv.zst` (or `zstdcat`) to see results with other tools.

Each row consists of `datetime`, the parameters, CLI options, and `cpus` in lexicographical order of their names, and the four columns output by cpp-benchmark with `--csv` (e.g., `datetime,cpus,num_thread,skew,write_ratio,metric,op,stat,value`). The order does not depend on config files, so that results of equivalent config files can be added to the same CSV file with `--append`.

`datetime` is the local date and time when each run starts (e.g., `2026-01-23T12:34:56`), which is also output in the progress to match results with other logs. cpp-benchmark-plot ignores this column.

`cpus` is the number of logical CPUs available in measurement, which `max_cpus` and `divide_cpus` also use (`--dry-run` shows it). Conditions of cpp-benchmark-plot can compare it with the number of threads (e.g., `--where 'num_thread=$cpus'`), which selects results with as many threads as CPUs even if other results oversubscribe CPUs or come from other machines.

CLI options that do not affect performance (`memory_timeline`, `target_latency`, `timeline_interval`, and `timeout`) and those omitted by `null` are not output as columns.

## Profiles for Benchmarks

A wrapper script of each benchmark gives a profile to `main` to define how to select competitors, options not affecting performance, and how to load templates.

```python
import sys
from pathlib import Path

from cpp_benchmark_measure import Competitors, ConfigError, Profile, main


def load_template(path: Path):
    """Load a template, raising ConfigError for invalid files."""
    ...


PROFILE = Profile(
    description=__doc__,  # the help of the wrapper script (`%(prog)s` gives its name)
    competitors=Competitors(  # competitors selected by boolean flags (e.g., `--b_tree`)
        key="competitors",  # a key in config files (e.g., `competitors: [b_tree, bw_tree]`)
        column="impl",  # a CSV column of competitors
        list_flag="list_competitors",  # a flag listing available competitors (optional)
    ),
    non_column_options=["mem_usage"],  # options not output as columns
    load_template=load_template,  # a loader of templates (default: `yaml.safe_load`)
    temp_prefix="bench-",  # a prefix of temporary directories of input files
)

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:], PROFILE))
```

- Each competitor is run separately with `--<name>`, and a config file must list at least one of them. Without `list_flag`, their names are checked as flags of the binary.
- `load_template` can expand custom tags of the benchmark (e.g., including other YAML files).

## Development

Refer to a local clone of this repository in the editable mode to try changes with a benchmark, and check them by [ruff](https://docs.astral.sh/ruff/) (configured in `pyproject.toml`).

```toml
# in `pyproject.toml` of a benchmark (a relative path is resolved from the file)
[tool.uv.sources]
cpp-benchmark-measure = { path = "<path_to_cpp-benchmark>/tools/measure", editable = true }
```

```bash
# in this directory
uvx ruff format && uvx ruff check
```
