# Benchmarks

Condensed record of the `.orchard` vs JSON vs TOML benchmark runs. The full
runnable harness (Google Benchmark suite, plot scripts, scale-M/L fixtures,
regression baseline) lives in a separate private repository and is not
duplicated here — only what the docs need to reference.

## Where the test suite took place

- Machine: `william`, 2026-12-04 — AMD Ryzen 5 5600 (12 threads,
  `performance` governor), 15 GiB RAM, GCC 16.2.1, Release `-O3`,
  Google Benchmark v1.9.2, `nlohmann/json` v3.11.3, `tomlplusplus` v3.4.0.
- Correctness gate passed on the same build: cross-backend agreement +
  11 negative fixtures; ASan/UBSan clean.
- Full results table: [BENCHMARK_REPORT.md](BENCHMARK_REPORT.md)
  ([chart](results.png)). Documentation-ready numbers and bottom line:
  [PERF_BRIEF.md](PERF_BRIEF.md). Sanitizers, memory, binary size,
  regression gating, and the low-latency reader's guide:
  [PERF_NOTES.md](PERF_NOTES.md).

## What was compared

Same document, same operations — compare within a group, not across:

| Group | Benches |
|---|---|
| Parse, in-memory (no I/O) | `BM_ParseString`, `BM_JsonParse`, `BM_TomlParseString`, `BM_JsonTyped` |
| Load from file (includes I/O) | `BM_LoadValidated`, `BM_LoadModel`, `BM_LoadGeneratedModel` vs `BM_JsonParseFile`, `BM_JsonTypedFile`, `BM_TomlParse`, `BM_TomlTyped` |
| Scaling (S ~4 KB / M ~100 KB / L ~1 MB) | `BM_Scale{Orchard,Json,Toml}Parse{S,M,L}`, orchard cost breakdown, checked typed access, threaded loads |

Orchard `Load*` benches resolve and validate against the schema; the
JSON/TOML benches parse without validation, so file-load comparisons mix
work performed with parser speed.

## Headline results

- In-memory parse, small config: orchard 4.0 µs, JSON 4.9 µs, TOML 9.7 µs.
- Loaded cost is validation cost: ~half parse+I/O, ~half schema
  resolve+validation, <10% model conversion.
- Generated models within ~2% of hand-written (noise) — codegen is free.
- Thread-safe load path, linear scaling to core count.
- `.orchard` tracks TOML's document size (~28% smaller than JSON at scale).

## Fixtures

`fixtures/` holds the small-tier inputs the headline numbers were measured
on (`config.*`, `scale-s.*`, plus both schemas). Scale-M/L fixtures stay in
the private harness only.

> **Historical note:** these inputs are the exact December-2026 snapshots
> the runs measured. Their schemas use the removed `fields { ... }` wrapper
> syntax, which the current loader rejects — they are evidence of what was
> measured, not current-format examples. See the repo-root `examples/` and
> `tests/` directories for the current format.

## Reproduce

The committed `fixtures/` are the public record for the config and S rows.
The scale-M/L fixtures and the full multi-backend harness are kept in a
separate private repository, so those runs cannot be reproduced from this
checkout alone. If you have access to the harness:

```sh
cd ../dotorchard-benchmark
make build && make verify   # configure + compile + correctness gate
make plot                   # full suite + results.png/results.json report
```
