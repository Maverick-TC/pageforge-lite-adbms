# PageForge Lite

PageForge Lite is a C++17 simulator for studying how database indexes and buffer
replacement policies affect page reads and dirty write-backs. Replay a page trace
with `sim`, or use `index_sim` to see which pages an extendible hash table or a
B+ tree accesses while processing the same keys.

[Project report](report/PageForge_Lite_Report.pdf) | [Experiment results](results/experiments.csv) | [Sample outputs](results/tiny_checks.csv)

## Quick start

Use a C++17 compiler, CMake and a build tool such as Make. CMake 3.24 or newer
is recommended for automatic GoogleTest downloads. The simulator itself uses
only the C++ standard library. Python 3 is needed only for experiments and reports.

### Linux or WSL

```bash
git clone https://github.com/Maverick-TC/pageforge-lite-adbms.git
cd pageforge-lite-adbms
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/sim traces/tiny.trace 3 lru
```

The last command runs LRU with three buffer frames. The expected output is

```text
lru,3,4,20,17,4,0.1667
```

Of 24 page requests, 4 were hits and 20 were misses. The first three misses
filled the empty frames. The remaining 17 caused evictions, including four
dirty pages that required write-backs. The hit ratio was 4/24, or 16.67%.

### Windows with MinGW

From the project root in PowerShell, with MinGW and CMake on your PATH, run

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
.\build\sim.exe traces/tiny.trace 3 lru
```

CMake looks for an installed GoogleTest package first. If none is available,
it downloads GoogleTest 1.15.2 during configuration. For an offline build,
pass `-DPAGEFORGE_GTEST_SOURCE_DIR=/path/to/googletest` or disable the
GoogleTest suite with `-DPAGEFORGE_BUILD_TESTS=OFF`.

## Run a simulation

Run the examples from the project root. Both programs accept the same four
replacement policies and a positive number of frames.

| Policy | How it selects a victim |
| --- | --- |
| `lru` | Evicts the least recently accessed page. |
| `clock` | Scans the frames, giving recently referenced pages a second chance. |
| `lru2` | Evicts pages seen only once first, then uses the oldest second-most-recent access. |
| `arc` | Adjusts the balance between recent and frequent pages using records of evicted pages. |

### Replay page requests

```bash
./build/sim traces/scan_pollution.trace 128 arc
```

Each trace line contains a page ID followed by `R` for a read or `W` for a
write. For example, `42 W` marks page 42 dirty. The program prints one CSV row
with these fields in order.

```text
policy,frames,hits,misses,evictions,writebacks,hit_ratio
```

### Run index operations

```bash
./build/index_sim traces/idx_tiny_hash.ops hash 3 lru
./build/index_sim traces/idx_tiny_btree.ops btree 3 lru --dump
```

| Operation | Meaning | Supported indexes |
| --- | --- | --- |
| `I 9` | Insert key 9 | Both |
| `G 9` | Look up key 9 | Both |
| `D 9` | Delete key 9 | Both |
| `S 5 12` | Scan keys 5 through 12, inclusive | B+ tree only |

The first command produces two lines.

```text
hash,3,4,2,2,1,30
lru,3,24,6,3,3,0.8000
```

The first line describes the index. The second uses the same buffer statistics
as `sim`. In this example, the hash index generated 30 page accesses, of which
24 were buffer hits.

```text
hash,global_depth,buckets,splits,doublings,gets_found,accesses
btree,height,nodes,leaf_splits,internal_splits,gets_found,range_keys,accesses
```

Use `--dump` to print each page access before the summaries, or
`--op-stats=stats.csv` to save per-operation counts. Invalid arguments,
malformed input and range scans on a hash table produce an error on standard
error and a nonzero exit status.

## Run the tests

The default suite contains 59 GoogleTest cases and 48 command-line checks.
Run the first command for the full suite or select a group by label.

```bash
ctest --test-dir build --output-on-failure
ctest --test-dir build -L unit --output-on-failure
ctest --test-dir build -L cli --output-on-failure
```

To check memory safety with GCC or Clang on Linux or WSL, use a separate build.

```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DPAGEFORGE_ENABLE_ASAN=ON
cmake --build build-asan --parallel
ASAN_OPTIONS=detect_leaks=1 ctest --test-dir build-asan --output-on-failure
```

## Reproduce the experiments

The experiment runner evaluates six workload and index combinations at 32 and
128 frames with all four policies, for 48 configurations. It repeats the runs
to check that the output is deterministic.

```bash
python3 scripts/run_experiments.py --bin-dir build --out build/results
```

Compare `build/results/experiments.csv` with the [published results](results/experiments.csv).
Using a separate output directory preserves the supplied results.

| Workload | Simulator or index |
| --- | --- |
| `zipf_reads`, `scan_pollution`, `mixed` | Direct page replay |
| `idx_point` | Extendible hash and B+ tree |
| `idx_range` | B+ tree |

To rebuild the report from the CSV files in `results/` and the analysis
summaries in `results/logs/`, run `python3 scripts/make_report.py`. Open
`report/report.html` and print to PDF with browser headers and footers disabled.
On Windows, `.\scripts\make_pdf.ps1` automates printing with Edge or Chrome.

## Simulation limits

Each frame holds one page ID. Each bucket, tree node and the entire hash
directory count as one page apiece. Dirty pages count as write-backs only when
evicted. Pages remaining in memory at the end are left unflushed.

The simulator counts page accesses and misses. It does not model disk latency,
physical record layouts, concurrent requests or background flushing. A higher
hit ratio alone does not establish a faster real-world execution time.
