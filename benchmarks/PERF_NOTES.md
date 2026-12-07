# PERF_NOTES.md — sanitizers, memory, binary size, regression baseline

Date: 2026-12-04. Machine: fedora, 12 CPUs. Binary: `build/bench`
(Release, benchmarks v1.9.2 / json v3.11.3 / tomlplusplus v3.4.0).
All `bench` runs below were executed from `build/` (config files are
copied next to the binary by a POST_BUILD step; running from the repo
root fails to find them). Fair comparisons are in-memory vs in-memory
(`BM_ParseString` / `BM_JsonParse` / `BM_TomlParseString`) and file vs
file (orchard `Load*` vs `*File` / TOML file benches). Orchard `Load*`
includes schema validation; JSON/TOML parse without validation, so that
column is parse cost vs parse+validate cost.

## 0. At a glance — charts (committed single-run numbers, william 2026-12-04)

Source: `results.json` / `BENCHMARK_REPORT.md`. Rendered by GitHub from
these `mermaid` blocks; no generated images to keep in sync. Read §6
before quoting any chart: file-load bars compare parse cost (JSON/TOML)
against parse+validate cost (orchard).

Small config, in-memory parse — the fair cross-backend fight:

```mermaid
xychart-beta
    title "In-memory parse, small config (us per iter, lower is better)"
    x-axis ["orchard", "json", "json typed", "toml"]
    y-axis "us" 0 --> 12
    bar [4.0, 4.9, 5.7, 9.7]
```

Small config, file load — orchard bars do strictly more work
(I/O + schema resolve + validation; JSON/TOML parse only):

```mermaid
xychart-beta
    title "File load, small config (us per iter; orchard bars include validation)"
    x-axis ["json parse", "json typed", "toml parse", "toml typed", "orch valid", "orch model", "orch gen"]
    y-axis "us" 0 --> 40
    bar [8.8, 9.7, 14.3, 15.1, 32.5, 34.4, 34.9]
```

Scaling, in-memory parse per size (S ~4 KB, M ~100 KB, L ~1 MB).
Orchard leads at S and L; JSON leads at M; TOML trails everywhere,
~3x orchard at L:

```mermaid
xychart-beta
    title "Scale-S parse, in-memory (us per iter)"
    x-axis ["orchard", "json", "toml"]
    y-axis "us" 0 --> 100
    bar [29.5, 41.3, 91.4]
```

```mermaid
xychart-beta
    title "Scale-M parse, in-memory (us per iter)"
    x-axis ["orchard", "json", "toml"]
    y-axis "us" 0 --> 2500
    bar [1445.8, 957.6, 2298.5]
```

```mermaid
xychart-beta
    title "Scale-L parse, in-memory (us per iter)"
    x-axis ["orchard", "json", "toml"]
    y-axis "us" 0 --> 25000
    bar [7848.2, 9776.6, 23740.6]
```

Orchard scale-M cost breakdown (file re-read every iteration, so the
deltas isolate work stages): parse+IO 761.3 µs → validated 1651.3 µs
(+890.0 schema resolve + validation) → model 1823.6 µs (+172.3 conversion).
Hand-written vs generated model differs ~1% on the small config
(34.4 vs 34.9 µs), so codegen costs nothing measurable:

```mermaid
xychart-beta
    title "Orchard scale-M: parse vs validated vs model (us, file re-read each iter)"
    x-axis ["parse only", "validated", "model"]
    y-axis "us" 0 --> 2000
    bar [761.3, 1651.3, 1823.6]
```

```mermaid
pie title Orchard scale-M validated cost share (from bench deltas)
    "Parse + file IO" : 761.3
    "Schema resolve + validation" : 890
    "Model conversion" : 172.3
```

## 1. ASan/UBSan verdict: PASS (no findings)

- Build: `build-asan/` (repo-local; existing `build/` untouched),
  configured with exactly
  `-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"`
  plus matching `CMAKE_EXE_LINKER_FLAGS`, `RelWithDebInfo`.
- One build hiccup, third-party only: Google Benchmark v1.9.2's own
  `benchmark_register.cc` fails to compile under GCC 16 + sanitizers
  because benchmark builds itself with `-Werror` and GCC's
  `-Werror=maybe-uninitialized` fires a false positive inside
  `<regex>` (`std_function.h:252 ... may be used uninitialized`,
  inlined through `regex_automaton.h`). Retried once with
  `-DBENCHMARK_ENABLE_WERROR=OFF` (FetchContent dep flag only; no
  shipped code touched) — build then succeeded. If the coordinator
  wants sanitizer CI, that flag (or newer benchmark/GCC) is required.
- Smoke subset
  `--benchmark_filter='BM_ParseString|BM_JsonParse|BM_TomlParseString'`
  (also matched `BM_JsonParseFile` by prefix): PASS, no ASan/UBSan
  output, exit 0.
- FULL suite, one run under ASan/UBSan: PASS, exit 0, all 11 benches
  completed, zero sanitizer reports. Slowdown vs normal build is
  ~10–25x (e.g. `BM_ParseString` 4001 ns → 101020 ns,
  `BM_LoadValidated` 35925 ns → 545446 ns), which is normal
  ASan-instrumented overhead, not a product regression.
- Implication for the flagged spots: the unchecked toml
  `*value<T>()` derefs in `src/compare.cpp` and the unchecked
  `ifstream` opens did NOT fire under UBSan/ASan — confirming they
  are latent (fixtures are well-formed), not live bugs. The review
  notes from the draft stand as future-proofing advice, not defects.

Pre-run code review of the risky spots named in the task:

- `src/compare.cpp` `BM_TomlTyped`: every typed access dereferences
  `*tbl[...][...].value<T>()` unchecked (also
  `*tbl["database"]["options"].as_array()` and
  `*tbl["features"].as_array()`). Against the committed `config.toml`
  this is safe — every key exists with the expected type, so no
  null-deref occurs in practice. The hazard is latent, not live: a
  future edit to `config.toml` that renames a key or changes a type
  turns any of these into undefined behavior (dereferencing an empty
  `std::optional` / null node) instead of a clean benchmark failure.
  A cheap hardening (not applied — analysis only) would be a helper
  that throws on empty optional before dereferencing.
- File-read paths (`read_text_file` in `compare.cpp`, `read_file` in
  `main.cpp`): no stream-open check; a missing file yields an empty
  string, which then fails to parse. For orchard benches that becomes
  `SkipWithError`, for JSON/TOML it would throw inside the benchmark
  loop. Again latent with the current fixtures (files are always
  present via POST_BUILD copy), but a missing-file run crashes the
  TOML/JSON benches rather than reporting skip.

## 2. Peak RSS per backend (normal `build/bench`, `/usr/bin/time -v`)

| Filter (backend) | Benches | Max RSS (kB) | Elapsed (wall) | User+Sys (s) |
|---|---|---|---|---|
| `BM_ParseString\|BM_LoadValidated\|BM_LoadModel\|BM_LoadGeneratedModel` (orchard) | 4 | 5068 | 0:04.53 | 3.65+0.85 |
| `BM_Json` (json) | 4 | 4888 | 0:03.10 | 2.56+0.51 |
| `BM_Toml` (toml) | 3 | 4848 | 0:02.59 | 2.22+0.36 |

Notes: single-threaded runs, one backend filter at a time, so each RSS
is that backend's steady-state peak including the ~4.8 MB harness
baseline (Google Benchmark + binary text). Inter-backend deltas are
~100–200 KB — noise-scale relative to the fixture size (config files
are ~0.5 KB) — i.e. no backend shows a memory-footprint red flag on
this tiny document. RSS on a larger (MB-scale) document would be the
discriminating measurement; currently unmeasured.

Representative timings from the same runs (ns/iter, from bench output):

- orchard: `BM_ParseString` 4001, `BM_LoadValidated` 35925,
  `BM_LoadModel` 39725, `BM_LoadGeneratedModel` 40110.
- json: `BM_JsonParse` 5114, `BM_JsonParseFile` 10305,
  `BM_JsonTyped` 6025, `BM_JsonTypedFile` 11111.
- toml: `BM_TomlParseString` 10339, `BM_TomlParse` 16042,
  `BM_TomlTyped` 17105.

## 3. Binary size (`build/bench`)

- `ls -la`: 1385104 bytes (1.3 MB).
- `size`: text 1187036 + data 3468 + bss 1856 = 1192360 dec.
- Section split (`size -A`): `.text` 1023982 (~1 MB), `.rodata` 44136,
  `.eh_frame`+`.eh_frame_hdr` ~75 KB, `.gcc_except_table` 22070.
- Interpretation: a 1.3 MB static binary for an 11-bench harness is
  dominated by template-heavy headers (nlohmann/json, tomlplusplus,
  orchard model code) plus the benchmark framework itself — expected
  for header-only parsers, not a deployment concern for a benchmark
  binary. No attempt to attribute bytes per parser; with heavy
  inlining, per-TU attribution via `nm` misleads more than it informs.
- Largest symbols (`nm -C --print-size`, top of list) are orchard
  validator/parser internals (`build_fields` 0x5300,
  `validate_number_range` 0x4978, `schema_parser::_parse_member_block`
  0x2495), `benchmark::ComputeBigO/ComputeStats`, and
  nlohmann `sax_parse_internal` — consistent with "validation lives in
  orchard; JSON/TOML do parse-only".

## 4. Allocator / heap profiling

Neither `heaptrack` nor `valgrind` is installed on this machine
(`which heaptrack valgrind` → both absent), so no massif/heaptrack run
was performed (per task constraints, nothing was installed). This is
the biggest remaining blind spot: allocation rate per parse is the
metric most likely to separate the backends (DOM builders allocate per
node), and it is currently unmeasured. Cheapest next step on a machine
with tools: `valgrind --tool=massif --massif-out-file=massif.out
./bench --benchmark_filter='BM_LoadModel'` plus
`--pages-as-heap=yes` for RSS attribution, or one `heaptrack` run per
backend filter.

## 5. Regression gating with `compare.py` + `benchmarks/baseline.json`

- Baseline: `benchmarks/baseline.json` — copy of the root `results.json`
  from the repetitions run (10 reps, aggregates-only; 29 benches).
- Tool path (verified to exist):
  `build/_deps/google_benchmark-src/tools/compare.py`, subcommand
  `benchmarks` (baseline JSON + contender JSON). Producing a contender
  file: `cd build && ./bench --benchmark_out=new.json
  --benchmark_out_format=json` (optionally with a filter; when both
  inputs are JSON only `--benchmark_filter` is meaningful — any other
  `--benchmark_*` flag passed through is warned about and ignored).
- EXACT invocation for gating:

```sh
python3 build/_deps/google_benchmark-src/tools/compare.py benchmarks benchmarks/baseline.json build/new.json
```

- Dry-run status 2026-12-04: the tool imports `scipy.stats`
  (`gmean`, `mannwhitneyu`) and **scipy is not installed** in the
  default python3 (3.14.10; numpy 2.4.6 present, scipy absent), so the
  invocation currently fails with
  `ModuleNotFoundError: No module named 'scipy'` before any comparison.
  The command above is correct once scipy is available in the
  environment (or the compare is run on a machine/container that has
  it); no flags need changing.
- Suggested fail threshold: fail the gate when any bench regresses by
  more than **+10% cpu_time** (U-test p-value < 0.05 as reported by
  compare.py). 10% sits above the observed run-to-run noise on this
  box (spot re-runs varied ~1–6%) while catching real parse-path
  regressions; tighten to +5% only after repetitions-based runs (see
  §6) establish per-bench variance. Improvements (negative deltas)
  never fail.
- Proposed `Makefile` `regress` target (TEXT for the coordinator to
  apply — not applied here):

```make
# make regress — fail if any bench regresses >10% vs benchmarks/baseline.json
.PHONY: regress
regress: build
	cd $(BUILD_DIR) && ./bench --benchmark_out=new.json --benchmark_out_format=json
	python3 build/_deps/google_benchmark-src/tools/compare.py benchmarks benchmarks/baseline.json $(BUILD_DIR)/new.json
```

(Gating on the exit code / parsed output of compare.py — e.g. grepping
for regressions above the threshold — is left to the coordinator; raw
compare.py prints a table and exits 0 either way unless given
statistical-failure flags.)

## 6. What to look for (low-latency reader's guide)

- **p50 vs p99, not the single mean.** The committed `results.json`
  and the runs above are single-repetition means. For latency work,
  rerun with `--benchmark_repetitions=10 --benchmark_report_aggregates_only=true`
  and watch the `*_stddev` / p99 spread: file benches (`Load*`,
  `*File`) include disk I/O and will show fatter tails than the
  in-memory parse benches. A backend that wins the mean but has 3x the
  variance is the worse choice for tail-sensitive serving.
- **Allocation rate, not just ns/iter.** Parse time on a 0.5 KB config
  is dominated by constant factors; at MB scale the allocator becomes
  the story. `bytes_per_second` (already set on the parse benches) is
  the throughput lens; heap-churn (massif/heaptrack, §4) is the
  missing companion metric — prefer the backend with fewer allocs/byte.
- **Validation share.** `BM_ParseString` (~4.0 µs) vs `BM_LoadValidated`
  (~35.9 µs): the ~9x gap is file I/O + schema resolution/validation,
  not parsing. `BM_LoadModel` vs `BM_LoadGeneratedModel` differ by
  <1% — the generated model costs nothing measurable. When comparing
  against JSON/TOML file benches, remember orchard is doing strictly
  more work (validation); the honest orchard-vs-orchard number is
  `BM_ParseString` vs `BM_JsonParse` vs `BM_TomlParseString`.
- **RSS (§2).** Currently flat across backends (~5 MB peak, tiny
  fixtures). Revisit with realistic document sizes before claiming
  parity.
- **What remains unmeasured:** (a) threaded scaling — all runs here
  are `--threads=1`-equivalent single-threaded; multi-threaded bench
  runs (`--benchmark_threads=N`) would expose shared-state contention,
  if any; (b) LTO/PGO builds — header-heavy parsers are exactly what
  LTO helps, so Release-vs-LTO deltas could reorder close backends
  (orchard vs json in-memory differ by only ~25%); (c) other CPUs —
  these numbers are one x86-64 box, one frequency governor state;
  branch-predictor-sensitive parser loops do not portably rank; (d)
  heap behavior at scale (§4); (e) cold-start / first-parse cost vs
  steady state (benchmark loops measure hot path only).
