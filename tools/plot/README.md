# cpp-benchmark-plot

`cpp-benchmark-plot` converts results of benchmarks with cpp-benchmark in CSV format into SVG or PDF figures for slides and papers, and outputs their statistics as tables in CSV and Markdown formats and a summary of the environment of measurement.

- [Installation](#installation)
- [Input CSV Files](#input-csv-files)
- [Profiles for Benchmarks](#profiles-for-benchmarks)
- [Basic Usage](#basic-usage)
    - [Throughput](#throughput)
    - [Latency](#latency)
    - [Timelines and Phases](#timelines-and-phases)
    - [Metrics on Both Axes](#metrics-on-both-axes)
    - [Stacked Bars](#stacked-bars)
    - [Sharing Legends among Figures](#sharing-legends-among-figures)
- [Tables of Statistics](#tables-of-statistics)
- [Environment of Measurement](#environment-of-measurement)
- [Outputting Figures at Once](#outputting-figures-at-once)
- [Display Names](#display-names)
- [Figure Styles](#figure-styles)
- [Development](#development)

## Installation

Install this directory as a Python package (Python 3.12 or later), fixing the version by a commit hash as `GIT_TAG` in CMake. For example, list it in `pyproject.toml` of scripts of a benchmark for [uv](https://docs.astral.sh/uv/).

```toml
[project]
name = "<benchmark>-scripts"
version = "0.0.0"
requires-python = ">=3.12"
dependencies = ["cpp-benchmark-plot"]

[tool.uv]
package = false  # the scripts are run as they are

[tool.uv.sources]
cpp-benchmark-plot = { git = "https://github.com/dbgroup-nagoya-u/cpp-benchmark.git", rev = "<commit_hash>", subdirectory = "tools/plot" }
```

The package provides the `cpp-benchmark-plot` command and the `cpp_benchmark_plot` module, whose `main` runs the command with settings specific to a benchmark (see [Profiles for Benchmarks](#profiles-for-benchmarks)).

```bash
# in the directory of `pyproject.toml` (installing the package into `.venv` at the first run)
uv run cpp-benchmark-plot --help
```

Scripts beside `pyproject.toml` can be run directly in the same environment with a shebang `#!/usr/bin/env -S uv run`, because `uv run` finds `pyproject.toml` from the directory of a script. pip can also install the package by `pip install "cpp-benchmark-plot @ git+https://github.com/dbgroup-nagoya-u/cpp-benchmark.git@<commit_hash>#subdirectory=tools/plot"`.

## Input CSV Files

Each row of input CSV files ends with four columns output by cpp-benchmark with `--csv`, to which benchmark scripts may prepend their own columns (e.g., implementations and the number of threads). [cpp-benchmark-measure](../measure) outputs such CSV files with headers. A `datetime` column (the date and time of each run output by cpp-benchmark-measure) is ignored.

Files compressed by Zstandard (`.zst`) are read as they are. If a given file does not exist, the one with (or without) `.zst` is read instead, so that the same path (e.g., `results.csv`) can be used before and after cpp-benchmark-measure compresses it.

| `metric`                      | `op`                                   | `stat`                        | `value` |
| ----------------------------- | -------------------------------------- | ----------------------------- | ------- |
| `Throughput`                  | an operation (e.g., `Read`) or `Total` | `Avg`                         | ops/s   |
| `Latency`                     | an operation (e.g., `Read`) or `Total` | a quantile (e.g., `0.99`)     | ns      |
| `ThroughputTimeline`          | an operation (e.g., `Read`) or `Total` | the end of an interval [s]    | ops/s   |
| `LatencyTimeline(<quantile>)` | an operation (e.g., `Read`) or `Total` | the end of an interval [s]    | ns      |
| `MemoryTimeline`              | `RSS`                                  | the time of a sample [s]      | byte    |
| `FirstWorkerEnd`              | `Total`                                | `Time`                        | s       |
| `PhaseThroughput`             | an operation (e.g., `Read`) or `Total` | the ID of a phase             | ops/s   |
| `PhaseLatency(<quantile>)`    | an operation (e.g., `Read`) or `Total` | the ID of a phase             | ns      |
| others                        | given by `Builder::AddMetric`          | given by `Builder::AddMetric` | any     |

Rows of timelines are output with `Builder::SetTimelineInterval` (`MemoryTimeline` also with `Builder::SetMemoryBaseline`), and those of phases with `OPIter::GetPhase`; they are plotted with `-x time` and `-x phase`, respectively (see [Timelines and Phases](#timelines-and-phases)).

Additional metrics output by `Builder::AddMetric` (e.g., memory usage) can be plotted by defining them in a profile (see below).

Names of the columns are given by one of the following (in order of precedence). Results without prepended columns are accepted as they are.

- `--columns` gives names of the prepended columns (e.g., `--columns impl,thread,skew`) or all the columns.
- A header of a CSV file gives names of all the columns, if its first row ends with `metric,op,stat,value` (e.g., `impl,thread,skew,metric,op,stat,value`). Files with and without headers can be given together if their columns match.
- A profile gives layouts of the prepended columns, one of which is chosen by the number of columns.

## Profiles for Benchmarks

A wrapper script of each benchmark gives a profile to `main` to define its columns, axis labels, and additional metrics, so that users need not specify them for each figure.

```python
import sys

from cpp_benchmark_plot import Metric, Profile, main

PROFILE = Profile(
    description=__doc__,  # the help of the wrapper script (`%(prog)s` gives its name)
    column_prefixes=[  # chosen by the number of columns in CSV files
        ["impl", "thread"],
        ["skew", "impl", "thread"],
    ],
    series="impl",  # the default of `--series`
    axis_labels={"impl": "Implementation", "thread": "Number of threads", "skew": "Skew"},
    op_labels={"ReadModifyWrite": "RMW"},  # display names of operations in figures and tables
    metrics=[  # metrics output by the benchmark in addition to throughput and latency
        Metric(
            "Memory",  # a value in the `metric` column (`-y memory` in lowercase)
            "Total",  # a value in the `stat` column
            "bytes",  # units: ops, time, or bytes
            default_op="Used",  # an operation if `-y` omits it (default: Total)
            op_hint="Used|Allocated",  # operations in the help
            labels={None: "Memory", "Used": "Memory usage"},  # axis labels for operations
        ),
    ],
)

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:], PROFILE))
```

- `column_prefixes` lists layouts of the prepended columns for CSV files without headers, which must differ in the number of columns.
- `op_labels` renames operations only in axis labels, ticks, legends, and Markdown tables. The original names are used in the other places such as `-y`, `--where`, output paths, and CSV tables.
- An axis label of a metric is `labels[OP]` if given, the name of the metric if `OP` is `Total` or used as a key column (`None`), and `<OP> <name in lowercase>` otherwise (e.g., `Allocated memory`), where `<OP>` is replaced by `op_labels` if given.

## Basic Usage

The following examples assume that columns `impl`, `thread`, and `skew` are prepended to results and named by a profile (or `--columns`).

Specify a metric (`-y`), an x-axis (`-x`), and conditions (`--where`) for the other columns. Each value of `--series` (default: `impl`) is drawn as a line, bar, or box. A legend of another column (e.g., `--series page_size --where impl=b_tree`) is titled by its axis label, which `--legend-title` overrides (`''` for none). Repeated results are averaged (see `--agg`).

```bash
# throughput over the number of threads
cpp-benchmark-plot results.csv -o throughput \
  -y throughput -x thread \
  --where skew=1.0
```

Metrics for `-y`:

- `throughput[:OP]`: throughput of `OP` (default: `Total`).
- `latency[:OP]:QUANTILE`: latency at a quantile (e.g., `latency:0.999`).
- `latency[:OP]`: latency distribution with `-x percentile` or `--kind box`.
- `throughput[:OP]` and `latency[:OP]:QUANTILE` with `-x time` or `-x phase`: timelines or results of each phase (see [Timelines and Phases](#timelines-and-phases)).
- `rss` with `-x time`: memory usage over time (see [Timelines and Phases](#timelines-and-phases)).
- Metrics defined by a profile (e.g., `memory[:Used|Allocated]`).

Figures are output as SVG files by default; use `--format pdf` for PDF files. The extension of the format is appended to `-o` unless it already has one (e.g., `-o throughput` gives `throughput.svg`), and an output path with the extension of another format is reported as an error.

If some columns other than `-x` and `--series` still have multiple values, the command reports them; fix them by `--where` (e.g., `--where impl=b_tree,bw_tree thread=8`).

Conditions have the following operators, and rows must satisfy all the conditions. Quote conditions with `!`, `<`, `>`, or `$` in shells.

- `COL=VAL[,VAL...]` selects rows having any of the values (e.g., `impl=b_tree,bw_tree`).
- `COL!=VAL[,VAL...]` excludes rows having any of the values (e.g., `'op!=Total'`).
- `COL<VAL`, `COL<=VAL`, `COL>VAL`, and `COL>=VAL` compare values of a numeric column with a value (e.g., `'thread>=8'`).

Values of conditions can also be the following, which do not depend on machines or results:

- `$COL` refers to the value of another column `COL` in each row (e.g., `'thread=$cpus'` for results with as many threads as CPUs recorded by [cpp-benchmark-measure](../measure), and `'thread<=$cpus'` for those without oversubscription). `$COL*N/M` multiplies the value by a positive integer `N` and then divides it by a positive integer `M` rounding down, and either of them can be omitted (e.g., `'thread=$cpus/2'` for results with a half of CPUs and `'thread=$cpus*7/8'`, which match values of `{divide_cpus: 8}` of cpp-benchmark-measure in the same rounding).
- `max()` and `min()` are the maximum and minimum values of a numeric column among rows satisfying the other conditions (e.g., `'thread=max()'`), which are applied after the other conditions.
- An empty value matches empty cells, such as those of options omitted in some runs (e.g., `retry=` and `retry!=`, or `retry: ""` in config files). A column is numeric if its values other than empty cells are numbers.

Empty cells of `--series` and `--along` are also drawn as a value of the column, which is the last one and named `none` by default (`--labels` renames series, e.g., `"": No fallback`). Those of `-x` have no positions on the axis, so they are not drawn and a note is output to the standard error; use `--series-hline` to draw them as horizontal lines (see [Relative Values and Reference Lines](#relative-values-and-reference-lines)).

Values of `-x` and `--along` are in ascending order if they are numbers. Texts and operations are in the order listed by `COL=VAL[,VAL...]` in `--where` (e.g., `dataset=uniform,normal`), and texts not listed follow in ascending order, where numbers precede the others (e.g., `4`, `16`, and `max`). The order of `--series` is fixed by `--labels` (see [Display Names](#display-names)).

### Throughput

```bash
# throughput over the number of threads on a log2-scale x-axis
cpp-benchmark-plot results.csv -o throughput_logx \
  -y throughput -x thread --logx \
  --where skew=1.0

# update throughput over the number of threads
cpp-benchmark-plot results.csv -o throughput_update \
  -y throughput:Update -x thread \
  --where skew=1.0

# throughput over skew parameters
cpp-benchmark-plot results.csv -o throughput_skew \
  -y throughput -x skew \
  --where thread=8
```

Numeric x values are placed by their values, and `--logx` uses a log2-scale x-axis (give a base to change it, e.g., `--logx 10`). `--logx` supports only line plots with numeric x values. `--categorical-x` places them at regular intervals in ascending order instead, like line charts of spreadsheets, which suits values including zero such as the number of retries (e.g., `0, 1, 2, 4`). Bar and box plots always place x values at regular intervals, regardless of `--categorical-x`.

### Latency

```bash
# P99 latency of read operations over skew parameters
cpp-benchmark-plot results.csv -o p99_read \
  -y latency:Read:0.99 -x skew \
  --where thread=8

# latency distribution of update operations
cpp-benchmark-plot results.csv -o latency_dist \
  -y latency:Update -x percentile \
  --where thread=8 skew=1.0
```

Percentiles from P90 to below P100 (i.e., P90, P95, P99, P99.9, and P99.99 of the default percentiles) are drawn by default; `--where` with conditions of `percentile` selects others instead (e.g., `--where percentile<1` for all the percentiles except P100). Percentiles are placed on a "nines" scale (i.e., P90, P99, and P99.9 at regular intervals) with ticks of P50, P90, P99, ... within the range of the given percentiles, so that the scale cannot place P100 (i.e., `1.0`, the maximum). Values of `percentile` are quantiles in [0, 1] as in `-y latency:OP:QUANTILE` and `--box-quantiles`, though ticks show them in percent. `--categorical-x` places the percentiles at regular intervals with their own ticks instead.

#### Box Plots

Box plots show P1/P99 as whiskers, P25/P75 as boxes, and P50 as lines by default (see `--box-quantiles`, which is ignored by the other plot types so that config files can give it to all figures). They do not support `--error-bar`.

```bash
# box plots of update latency
cpp-benchmark-plot results.csv -o latency_box \
  --kind box -y latency:Update -x impl --series none \
  --where thread=8 skew=1.0
```

To compare operations in one figure, use `op` as `-x` or `--series` and omit `OP` in `-y` (e.g., `--kind box -y latency -x op`). Select operations by `--where op=...`, which also fixes their order on the x-axis; otherwise, they appear in order of the input files (including `Total`).

```bash
# latency box plots for each operation (listed in order of `--where op=...`)
cpp-benchmark-plot results.csv -o latency_box_op \
  --kind box -y latency -x op \
  --where thread=8 skew=1.0 op=Read,Update
```

### Timelines and Phases

Results with timelines (measured with `Builder::SetTimelineInterval`) are plotted over time by `-x time`, a pseudo column of the end of each interval in seconds. `-y` accepts `throughput[:OP]` and `latency[:OP]:QUANTILE` (quantiles given by `Builder::SetTargetLatency`).

```bash
# throughput of each implementation over time
cpp-benchmark-plot results.csv -o throughput_time \
  -y throughput -x time \
  --where thread=8 skew=1.0

# throughput of each operation over time
cpp-benchmark-plot results.csv -o throughput_time_op \
  -y throughput -x time --series op \
  --where impl=b_tree thread=8 skew=1.0
```

- Timelines support only line plots, and markers are thinned out so that each line has at most 6 markers (`MAX_TIMELINE_MARKERS`), shifted among series so as not to overlap.
- Repeated results are aggregated for each interval. The last intervals of runs may end at different times (e.g., when operations run out), so they are drawn as separate points.
- The x-axis starts at zero, and CSV files must not have a column named `time`.
- `--trim-tail` removes intervals that end after the first worker finished (given by `FirstWorkerEnd` rows), because the remaining workers run with lower contention and their throughput may rise. The time is matched by columns in `--columns` (e.g., `impl` and `thread`), and the earliest one is used for repeated results.

```bash
# throughput over time while all the workers are running
cpp-benchmark-plot results.csv -o throughput_time_trimmed \
  -y throughput -x time --trim-tail \
  --where thread=8 skew=1.0
```

Memory usage (measured with `Builder::SetMemoryBaseline` or `--memory_timeline` of cpp-benchmark) is plotted over time by `-y rss -x time`. Its rows have samples at the start of measurement (i.e., zero seconds) and the end of each interval, and `--trim-tail` also applies to them.

```bash
# memory usage of each implementation over time
cpp-benchmark-plot results.csv -o memory_time \
  -y rss -x time \
  --where thread=8 skew=1.0
```

- `rss` takes neither operations nor stats, and is available only with `-x time`. Profiles cannot define metrics named `rss` (or `latency`).
- Values are memory usage without a baseline given by benchmarks, so they may be negative (e.g., when memory used before constructing a target is released). The y-axis starts at zero unless some values are negative, and units are chosen by the largest absolute value.

Results of each phase (output if `OPIter` has `GetPhase`) are plotted by `-x phase`, a pseudo column of the ID of each phase, in the same way as timelines. They support line and bar plots, and CSV files must not have a column named `phase`.

```bash
# throughput of each operation in each phase
cpp-benchmark-plot results.csv -o throughput_phase \
  -y throughput -x phase --series op --kind bar \
  --where impl=b_tree thread=8 skew=1.0
```

### Metrics on Both Axes

To compare two metrics like recall/latency curves of approximate nearest neighbor search, specify metrics for both `-x` and `-y` in the same format, and give a column to `--along`. Points of each series are connected in ascending order of the `--along` column, and `--annotate` writes its values (renamed by `values` of `--labels`) around the points so that they do not overlap if possible. With `--along`, `--logx` uses a log10-scale x-axis (give a base to change it, e.g., `--logx 2`). Missing throughput (i.e., operations not executed) is regarded as zero.

```bash
# read/update throughput of each implementation over the number of threads
cpp-benchmark-plot results.csv -o rw_throughput \
  -x throughput:Read -y throughput:Update --along thread --annotate \
  --where skew=1.0
```

### Relative Values and Reference Lines

`--normalize COL=VAL` divides values by those of a baseline with the same values of the other keys. The baseline is a value of `--series` (e.g., `impl=std_mutex` divides each series by `std_mutex` at the same x value for speedups) or `-x` (e.g., `thread=1` divides each x value by the result with one thread in the same series for scalability). Values and error bars are divided after aggregation (`--agg`), so the baseline itself is drawn at 1. An empty value selects results with empty cells as the baseline (e.g., `max_retry=` divides results by those without the option), which are not drawn if the column is `-x` because empty values have no positions on the axis. It does not support `--along` and box plots.

`--vline` and `--hline` draw dashed reference lines at values in the units of the axes (e.g., `--hline 1` for relative values) or at `$COL`, a value of a column among results to plot (e.g., `$cpus` recorded by [cpp-benchmark-measure](../measure)), which must be unique among them. Units of metrics are chosen automatically, so fix them to give values of metrics (e.g., `--hline 10 --yunit Mops/s`). On x-axes at regular intervals, a value between x values is placed between them in proportion (e.g., 24 at the middle of 16 and 32). They are thin and gray to be inconspicuous, but horizontal ones in bar charts are black with white edges to be visible over fills and hatches of bars.

```bash
# speedups over std_mutex with lines at 1x and the number of CPUs
cpp-benchmark-plot results.csv -o speedup \
  -y throughput -x thread --logx \
  --normalize impl=std_mutex --hline 1 --vline '$cpus' \
  --where skew=1.0

# scalability (i.e., throughput relative to that with one thread)
cpp-benchmark-plot results.csv -o scalability \
  -y throughput -x thread --logx \
  --normalize thread=1 \
  --where skew=1.0
```

`--series-hline COL=VAL` draws results with a value of `-x` as a horizontal line of each series in its color and line style (without markers) instead of points on the x-axis (e.g., `max_retry=` draws results without the option as baselines of those with each `max_retry`). Each series with other results requires one baseline, and series only with baselines are not drawn. It supports only line plots and conflicts with `--normalize`.

```bash
# throughput over the maximum retries with lines of results without the option
cpp-benchmark-plot results.csv -o fallback \
  -y throughput -x max_retry --categorical-x \
  --series-hline max_retry= \
  --where impl!=std_mutex
```

### Stacked Bars

`--stack OP[,OP...]` splits bars (`--kind bar`) into operations that are parts of the metric of `-y`, which are stacked from the bottom in the given order. The rest of the metric is stacked at the top if any, and `--stack-rest` gives its name in legends (default: `Others`).

```bash
# allocated memory split into used and unused space (with a metric defined by a profile)
cpp-benchmark-plot results.csv -o memory \
  --kind bar -y memory:Allocated -x thread \
  --stack Used --stack-rest Unused \
  --where skew=1.0

# total throughput split into operations
cpp-benchmark-plot results.csv -o throughput_ops \
  --kind bar -y throughput -x thread \
  --stack Read,Update \
  --where skew=1.0

# percentages of used and unused space
cpp-benchmark-plot results.csv -o memory_percent \
  --kind bar -y memory:Allocated -x thread \
  --stack Used --stack-rest Unused --stack-percent \
  --where skew=1.0
```

- The heights of bars and error bars are those of `-y`, and also relative to baselines with `--normalize`. The sum of the operations must not exceed the metric of `-y`, so `--agg` other than `mean` may result in errors for repeated results.
- All the segments have the hatch of each series, so that series are distinguished even in grayscale printing. The first operation is drawn in the same style as bars without `--stack`, and the others are filled with lighter colors, which are fixed by their positions in `--stack` to be consistent among figures. The rest is white, and has no hatches in series whose bars are also white (e.g., some variants of `--ablation`). Legends show the segments in gray after the series.
- With `--series none`, segments have different colors and hatches instead, unless `-x` is the default column of `--series` (e.g., `-x impl`), whose values have their own styles as series. Shades of four or more segments are hard to distinguish, so split figures by series (e.g., `--series none --where impl=b_tree`) to show many operations.
- `--stack-percent` draws segments as percentages of the metric of `-y`. Tables still have its values, and percentages of the segments are in Markdown files. It does not support `--error-bar`, `--normalize`, and `--yunit`.
- `--stack` does not support latency (which is not additive), log-scale y-axes, and `op` as `-x` or `--series`.

### Sharing Legends among Figures

Output figures without legends and a legend separately, and then arrange them in a paper or slides. The legend is in one row if it fits in the width where figures are put side by side: 316 mm in slides (SVG), and the text width (506 pt) or one column (241 pt) with `--per-row 2` or `col2` in papers (PDF). Otherwise, it is wrapped into as few rows as possible with a note to the standard error, and `--legend-ncol` fixes the number of columns. SVG figures have no legends by default, so `--legend none` is needed only for PDF figures.

```bash
# figures without legends
cpp-benchmark-plot results.csv -o throughput \
  -y throughput -x thread --legend none \
  --where skew=1.0

# only a legend
cpp-benchmark-plot results.csv -o legend \
  -y throughput -x thread --legend-only \
  --where skew=1.0
```

## Tables of Statistics

Statistics drawn in each figure are also output as tables in two formats, whose rows and series are in the same order as in the figure. Figures only with legends (`--legend-only`) have no tables.

- `tab/csv` has CSV files to be processed by other software. Each row has a point (or a quantile of a box) with names in the input files, `mean`, `median`, `std`, `min`, `max`, and `count` of repeated results, and `unit`. Values are always in the base units (i.e., ops/s, ns, and B), and `unit` is empty for relative values (`--normalize`). Stacked bars have additional columns of their segments (`stack:<op>` and `stack:(rest)`).
- `tab/md` has Markdown files to be read by people. Values (chosen by `--agg`) are rounded to four significant digits in the unit of the figure with display names, and always have their errors regardless of error bars in the figure: standard deviations (e.g., `12.18 ± 0.25`), or minimum and maximum values with `--error-bar minmax`. Each row has an x value with a column for each series, or a box with a column for each quantile. Stacked bars have additional columns of their segments without errors.

With `--along`, both formats have a row for each point, and columns of CSV files are `x`, `x_std`, `x_min`, `x_max`, `x_count`, `y`, `y_std`, `y_min`, `y_max`, `y_count`, `x_unit`, and `y_unit`.

Standard deviations of single runs are undefined, so they are empty in CSV files and `-` in Markdown files.

The last directory named `fig` in an output path is replaced by `tab/csv` or `tab/md`. If there is no such directory, they are created beside the figure.

| Figure                        | Tables                                                                |
| :---------------------------- | :-------------------------------------------------------------------- |
| `out/fig/zipf/throughput.svg` | `out/tab/csv/zipf/throughput.csv` and `out/tab/md/zipf/throughput.md` |
| `throughput.svg`              | `tab/csv/throughput.csv` and `tab/md/throughput.md`                   |

SVG and PDF figures with the same name share their tables, so the latter output overwrites the former.

## Environment of Measurement

The environment recorded by [cpp-benchmark-measure](../measure/README.md#environment-of-measurement) is summarized in a Markdown file for each input CSV file, which is found in the log beside it (e.g., `results.csv.log`, or `results.csv.log.zst` if compressed, for both `results.csv` and `results.csv.zst`). The file is created in `env` at the same level as `fig` (e.g., `out/env/results.md` for `out/fig/zipf/throughput.svg`), or beside the figure if there is no such directory.

- The first line describes the CPU, memory, and OS like experimental settings in papers. The following sections have the date, arguments, hardware, settings that affect performance (e.g., frequency scaling), and ranges of states before and after runs.
- `unknown` shows items not recorded, which differ from disabled ones (`off`).
- `Changes` lists items that differ among measurement added by `--append` or resumed by `--resume`.
- Load averages include loads of the previous runs themselves. `Throttled runs` is the number of runs during which cores were throttled because of heat.
- Host names, boot options, and environment variables are not output, because the file may be shared with figures, but the arguments are output as they are. See the log for all the items.
- If the log does not exist or has no environment (e.g., measured by old versions), a note is output to the standard error, and figures and tables are output as usual. If input files in different directories have the same name, the later ones have the names of their directories (e.g., `<directory>_results.md`).

## Outputting Figures at Once

A YAML file given by `--config` lists figures to output them at once (e.g., after measuring performance again). Each key is an option name without leading hyphens (`-` replaced by `_`), and top-level options are shared among figures.

```yaml
# figures.yaml (paths are relative to this file)
csv: results.csv  # a list for multiple files
labels: labels.yaml
legend: none
format: pdf  # svg (default) or pdf
where: {skew: 1.0}
svg:  # options only for SVG figures (e.g., with `--format svg`)
  legend: top
  abbreviate: true

figures:
  - output: fig/throughput
    y: throughput
    x: thread
    logx: true
  - output: fig/p99_{op}
    y: latency:{op}:0.99
    x: thread
    foreach:
      op: [Read, Update]
  - output: fig/latency_box_op
    kind: box
    y: latency
    x: op
    where: {thread: 8, op: [Read, Update]}
    pdf: {height: 4cm}  # options of this figure only for PDF
  - output: fig/legend
    y: throughput
    x: thread
    legend_only: true
```

```bash
# output all figures
cpp-benchmark-plot --config figures.yaml

# output only figures whose output paths contain any of given texts
cpp-benchmark-plot --config figures.yaml --only p99 legend

# output all figures in SVG for slides, overriding `format` in the file
cpp-benchmark-plot --config figures.yaml --format svg
```

- Options of each figure override top-level ones, except that conditions of `where` are concatenated.
- Output paths can omit extensions, which are appended according to `format` (e.g., `format: pdf` for all figures). `--format` overrides formats in the file, which is the only option usable with `--config` other than `--only`.
- `svg` and `pdf` give options only for figures of the format at the top level and in each figure, overriding the other options at the same level (i.e., top-level options, those of `svg`/`pdf`, options of each figure, and those of its `svg`/`pdf` in this order). They cannot have `format`, `output`, and `foreach`, and their `where` is concatenated as well.
- `where` is a list of conditions (e.g., `[thread=8, "op=Read,Update", "thread<=$cpus"]`) or a mapping from columns to values (e.g., `{thread: $cpus, op: [Read, Update]}`). Quote conditions with commas in a flow sequence, because YAML splits them. In a mapping, keys can end with an operator other than `=` (e.g., `{op!=: Total, thread<=: $cpus}`).
- `true` gives a flag (e.g., `logx: true`), and `false` disables it (e.g., `logy: false` for `--no-logy`). A number gives a value of the option, such as a base of a log-scale axis (e.g., `logx: 2` for `--logx 2`).
- `foreach` maps columns to values, and a figure is output for each combination of them. The output path must embed all the columns (e.g., `{skew}`).
- Values of `foreach` are also embedded in `x` and `y` if they have placeholders (e.g., `latency:{op}:0.99` for `op`); otherwise, they are added to `where` as conditions. Placeholders in `xlabel` and `ylabel` are also replaced (e.g., `ylabel: "{op} throughput"`), which does not affect the conditions.
- `definitions` at the top level is ignored, so that values shared by some figures can be defined in it with anchors of YAML (e.g., `definitions: {variants: &variants [a, b]}`) and referred to by aliases (e.g., `where: {impl: *variants}`).
- All figures are output again for each run. Failed figures are reported at the end without stopping the others.

## Display Names

A YAML file given by `--labels` renames series values and axes. The order of series in this file also fixes their order and styles (colors, markers, line styles, and hatches) among figures. Up to 16 series (or groups, see below) have distinct styles (see [Figure Styles](#figure-styles)), so those 16 positions apart share a style and should not be compared in the same figures. Series not in this file follow them in order of appearance (numbers in ascending order), and start from the first style if none of the series are in this file (e.g., `--series page_size`). Axis labels in this file override those of a profile.

Related series can be grouped under a heading in `series` (e.g., variants of an implementation). A heading is not a series value, and groups cannot be nested. A group counts as a single entry for styles, so the example below uses four styles for five series, and adding variants to a group does not change styles of the others. The same file is used for two kinds of figures:

- Comparison among groups (default): each series has the style of its group, so only one series in each group (e.g., the best variant selected by `--where`) can be drawn in a figure. Drawing two or more results in an error.
- Ablation studies (`--ablation`, or `ablation: true` for each figure in a config file): series in a group share the color and the marker of the group, and differ in filling, line styles, and hatches. The last series in each group is the most emphasized (e.g., a proposed method with all the optimizations), so list the others before it. Up to five series in a group have distinct styles.

Styles start from the first entry in this file by default. `first` in `styles` makes the group of another series (or a group given by its heading) have the first style (i.e., blue with circles) without changing the order of series in legends and drawing (later series are drawn over earlier ones), e.g., to emphasize a proposed method drawn last. The other groups keep their order from the head (e.g., the first group other than that of `first` has the second style).

`series` in `styles` gives styles to individual series (or all the series in a group by its heading, where styles given to each series precede those of the heading). Only the given items are replaced, and the others (including filling of markers and bars) are still chosen by the order of series. Series must be listed in `series` of this file, and names of colors and symbols are those of matplotlib. Quote symbols, because some of them have other meanings in YAML (e.g., `#`).

| Item | Used in | Values |
| :-- | :-- | :-- |
| `color` | all figures | an opaque [color](https://matplotlib.org/stable/users/explain/colors/colors.html) (e.g., `"#D55E00"` and `tab:blue`) |
| `marker` | line plots | a [marker](https://matplotlib.org/stable/api/markers_api.html) (e.g., `"s"` and `[4, 1, 0]`) |
| `line` | line plots | `"-"`, `"--"`, `"-."`, `":"`, their names (e.g., `dashed`), or a pattern (e.g., `[0, [4, 1.5]]`, an offset and lengths of dashes and gaps relative to the line width) |
| `hatch` | bars and boxes | a [hatch](https://matplotlib.org/stable/gallery/shapes_and_collections/hatch_style_reference.html) (e.g., `"//"`, denser with more characters), or `""` for no hatches |

Given styles do not change those of the other series, so a series can have the same style as another one. A warning is output if such series are drawn in the same figure.

```yaml
series:
  b_tree: B$^+$-tree
  skip_list: Skip list
  hash_table: Hash table
  bw_tree:  # a group of variants (the heading is not drawn), where the last one is emphasized
    bw_tree_base: Bw-tree (Base)
    bw_tree_opt: Bw-tree (Opt.)
axis:
  thread: Number of threads
  x: Read throughput  # the x-axis label of a metric with `--along` (without units)
  y: Throughput  # the y-axis label without units
values:  # names of values on `-x` and `--along`
  max_retry: {0: Immediate, "": No fallback}  # an empty string for empty cells
abbreviations:  # words replaced in axis labels longer than the axes
  latency: lat.
  throughput: thr.
styles:
  first: bw_tree_opt  # a series whose group has the first style (default: the first entry)
  series:  # styles of individual series (only the given items are replaced)
    hash_table: {color: "#E69F00", marker: "v", line: ":", hatch: ".."}
```

Abbreviations replace words in axis labels case-insensitively (capitalized as the words, e.g., `Latency` to `Lat.`) only if the labels are longer than the axes, and a note is output to the standard error. To keep labels consistent among figures, `--abbreviate` always uses them (e.g., `abbreviate: true` at the top level of a config file). If a label is still longer than the axes, it is wrapped onto two lines at the space making it the shortest (spaces in brackets and parentheses, such as units, are kept), and a note is output only for PDF figures (fix it by `--xlabel` or `--ylabel`), because labels are often wrapped in SVG figures with large fonts. A warning is output if a label is still longer than the axes after that. Labels of the y-axis can also use the space beside tick labels of the x-axis: those longer than the axes are aligned with the top of the axes and extended to the bottom of the tick labels, and only those longer than that are abbreviated and wrapped.

## Figure Styles

- SVG figures are styled for slides (e.g., PowerPoint), and PDF figures for papers. SVG figures use a sans-serif font, larger fonts (16 pt for labels and 14 pt for ticks and legends), and thicker lines (including edges of markers). Their texts are converted into paths, so they look the same without the fonts but cannot be edited as texts.
- `--font-size` changes the font size of labels (default: 16 pt for SVG and 8 pt for PDF), and those of ticks and legends are scaled in the same ratio and rounded to 0.5 pt (e.g., `--font-size 9` gives 8 pt ticks and legends). Annotations by `--annotate` are also scaled.
- `--per-row` gives the size of figures by the number of them put side by side in a 16:9 slide (SVG) or the text width of two-column papers (PDF). Config files can switch it for all figures (e.g., `per_row: 3`) or each format (e.g., `svg: {per_row: 3}`). `col2` puts two figures side by side in one column and is only for PDF figures, so give it as `pdf: {per_row: col2}` in config files used for both formats.

  | `--per-row` | SVG (slides) | PDF (papers) |
  | :-- | --: | --: |
  | 4 (default) | 78 mm x 60 mm | 42.5 mm x 25.5 mm |
  | 3 | 105 mm x 60 mm | 57 mm x 31.4 mm |
  | 2 | 158 mm x 80 mm | 84.8 mm x 42.4 mm (one column of ACM formats) |
  | col2 | - | 41.5 mm x 31.1 mm (a half of the column) |

- `--width` overrides the width by a length (e.g., `--width 80mm`) or a preset (`acm` and `ieee` for one column of two-column formats, and `slide` for 10.5 cm). The height is then `--aspect` (default: `6 / 10.5` for SVG and `0.5` for PDF) times the width. `--aspect` and `--height` can also be used with `--per-row` to change only the height.
- Legends in narrow figures may be wider than them, so output legends separately (see [Sharing Legends among Figures](#sharing-legends-among-figures)) or reduce `--legend-ncol`.
- SVG figures are output in just the size, in which labels and legends are fitted (axes shrink instead), so that they are easily aligned in slides. Axis labels longer than the axes are abbreviated and wrapped onto two lines as in PDF figures (see [Display Names](#display-names)); shorten labels (e.g., by `--ylabel` or `--labels`) or enlarge `--height` if they are still cut off. Figures too small to fit labels and legends in them result in errors.
- Figures of the same size have axes of the same height (SVG) or the same margin above their axes (PDF) unless they have legends or x-axis labels on two lines, because the top of the y-axis is raised a little to keep its tick label inside of the axes (`--ymax` fixes the top and lowers the label instead). The widths of axes vary by labels.
- PDF figures are cropped to their contents, so their sizes vary by labels and legends outside axes.
- SVG figures have no legends by default (`--legend none`) to share a legend output by `--legend-only` (which ignores `--legend`) among figures; `--legend top` puts a legend in the figure, and `--legend-ncol` wraps it if it is wider than the figure. PDF figures have legends above axes by default (`--legend top`).
- Ticks are put at all x values (or percentiles), and those of numbers are thinned out if their labels overlap: the labels remain every two or more values (e.g., `0, 0.5, 1` among skew parameters in steps of 0.25, `5, 10, 15` for timelines in steps of 0.1 seconds, and `1, 4, 16` for the number of threads on a log2-scale x-axis), and the others become unlabeled minor ticks. A note is output to the standard error, and `--xtick-stride` fixes the stride to keep ticks consistent among figures. Labels of other values (e.g., names of implementations) are not thinned out, and a warning is output if they overlap.
- `--xmin` and `--xmax` limit the x-axis to a range of values of `-x` (e.g., `--xmax 0.99` for percentiles up to P99), or numbers in the unit of the axis with `--along`. They only hide results out of the range, so the y-axis is still scaled for all the results; use `--where` to exclude them (e.g., `--where 'thread<=8'`).
- `--xticks` and `--yticks` label ticks only at given values instead (e.g., `--xticks 1 28 56 --yticks 0 50 100`, or `xticks: [1, 28, 56]` in config files).
  - `--xticks` takes values of `-x` as written in results (e.g., `0.99` for P99, and names before being renamed by `--labels`), and the other x values become unlabeled minor ticks. Numbers other than x values can also be given for line plots without `--categorical-x`.
  - `--yticks`, and `--xticks` with `--along`, take numbers in the unit of the axis. Units of metrics are chosen automatically, so fix them by `--yunit` and `--xunit` (e.g., `--yticks 0 50 100 --yunit Mops/s`).
  - Axes are extended to have all the given values. Values out of limits given by `--xmin`, `--xmax`, `--ymin`, and `--ymax` result in an error.
- Linear y-axes have unlabeled minor ticks, and their tops are extended to the next labeled ticks if the last ones are far from the tops (at least a half of the interval of ticks). `--ymax` fixes the top.
- Units of the y-axis are chosen automatically (e.g., Mops/s, µs); fix them by `--yunit` (and `--xunit` for metrics on the x-axis with `--along`).
- Bars exceeding `--ymax` are clipped with their values written at the top of the axes, so that a much faster implementation does not squash the others.
- `--logy` uses a log10-scale y-axis (give a base to change it, e.g., `--logy 2`), which is the default for latency distribution and box plots; disable it by `--no-logy`. Narrow axes with less than two powers of 10 also have labels at 2 and 5 times powers of 10, and at the other multiples (e.g., 0.6 and 0.7) if they have less than two labels. Those at the other multiples are thinned out at regular intervals if there are more than five labels (e.g., 0.5, 0.7, and 0.9 among 0.4, 0.5, ..., 0.9). Axes too narrow to have two of these multiples are widened to them (e.g., 1.1-1.4 to 1-2) instead of having finer labels, so that small differences are not exaggerated; use `--no-logy` to show the differences. Limits given by `--ymin` and `--ymax` are kept, and a note is output to the standard error if the axis has less than two labels.
- Series are colored by the Okabe-Ito palette (with gray instead of yellow) and also distinguished by markers, line styles, and hatches for grayscale printing. Bars and boxes are filled with 80% of the colors (`FILL_RATIO`) and markers with 70% (`MARKER_FILL_RATIO`) to lighten them, so that shapes of markers are visible on lines.
- Up to 16 series (or groups, see below) have distinct styles. The first eight series use the eight colors, and the next eight series reuse them with other markers, the opposite filling of markers (filled or hollow), shifted line styles, and other hatches, where their bars and boxes are white and hatched in the colors. Further series repeat the 16 styles.
- Variants in a group of `--labels` are drawn by `--ablation` (see [Display Names](#display-names)) with the color and the marker of the group and the following styles (`VARIANT_STYLES`). Edges and hatches of bars and boxes are also in the color, and the hatches are coarser in SVG figures (`VARIANT_HATCH_DENSITIES`). Bars and boxes in different groups differ only in colors, so split figures by groups for grayscale printing, and groups in the second round of colors are not distinguished from those in the first round.

  | Position in a group | Filling | Line | Hatch |
  | :-- | --: | :-- | :-- |
  | last (emphasized) | 70% | solid | none |
  | 1st | 0% | dotted | dots |
  | 2nd | 30% | dashed | slashes |
  | 3rd | 0% | dashed | slashes |
  | 4th | 30% | dotted | dots |

- Fonts and other settings are defined in `SLIDE_STYLE` and `PAPER_STYLE` at the head of [`plot.py`](src/cpp_benchmark_plot/plot.py). The font of slides is Inter (e.g., `sudo apt install fonts-inter`); DejaVu Sans bundled with matplotlib is used if it is not installed. The font of papers is Linux Libertine O (or Libertinus Serif), the body font of ACM formats such as PACMMOD (e.g., `sudo apt install fonts-linuxlibertine`); STIX, a Times-like font bundled with matplotlib, is used if neither is installed.
- Fonts with CFF outlines are converted into TrueType ones and cached in the matplotlib cache directory (e.g., `~/.cache/matplotlib`), because matplotlib embeds them into PDF files incorrectly. Remove the cache directory if installed fonts are not found.

## Development

Refer to a local clone of this repository in the editable mode to try changes with a benchmark, and check them by [ruff](https://docs.astral.sh/ruff/) (configured in `pyproject.toml`).

```toml
# in `pyproject.toml` of a benchmark (a relative path is resolved from the file)
[tool.uv.sources]
cpp-benchmark-plot = { path = "<path_to_cpp-benchmark>/tools/plot", editable = true }
```

```bash
# in this directory
uvx ruff format && uvx ruff check
```
