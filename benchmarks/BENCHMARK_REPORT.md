# Benchmark report: orchard vs JSON vs TOML

![benchmark chart](results.png)

Chart: `results.png` (lower is better). Generated from benchmark JSON on william, 2026-12-04T02:26:21-05:00.

## Results (sorted, fastest first)

| benchmark | cpu µs | backend | group |
|---|---|---|---|
| `BM_ParseString` | 4.0 | orchard | in-memory-parse |
| `BM_JsonParse` | 4.9 | json | in-memory-parse |
| `BM_JsonTyped` | 5.7 | json | in-memory-parse |
| `BM_JsonParseFile` | 8.8 | json | file-load |
| `BM_JsonTypedFile` | 9.7 | json | file-load |
| `BM_TomlParseString` | 9.7 | toml | in-memory-parse |
| `BM_TomlParse` | 14.3 | toml | file-load |
| `BM_TomlTyped` | 15.1 | toml | file-load |
| `BM_ScaleOrchardParseS` | 29.5 | orchard | scaling |
| `BM_LoadValidated` | 32.5 | orchard | file-load |
| `BM_LoadModel` | 34.4 | orchard | file-load |
| `BM_LoadGeneratedModel` | 34.9 | orchard | file-load |
| `BM_ScaleJsonParseS` | 41.3 | json | scaling |
| `BM_ScaleTomlParseS` | 91.4 | toml | scaling |
| `BM_ScaleOrchardParseOnly` | 761.3 | orchard | scaling |
| `BM_ScaleJsonParseM` | 957.6 | json | scaling |
| `BM_ScaleJsonTypedChecked` | 1060.1 | json | scaling |
| `BM_ScaleOrchardParseM` | 1445.8 | orchard | scaling |
| `BM_ScaleOrchardValidated` | 1651.3 | orchard | scaling |
| `BM_ScaleOrchardLoadThreads` | 1658.4 | orchard | scaling |
| `BM_ScaleOrchardModel` | 1823.6 | orchard | scaling |
| `BM_ScaleTomlParseM` | 2298.5 | toml | scaling |
| `BM_ScaleTomlTypedChecked` | 2397.4 | toml | scaling |
| `BM_ScaleOrchardParseL` | 7848.2 | orchard | scaling |
| `BM_ScaleJsonParseL` | 9776.6 | json | scaling |
| `BM_ScaleTomlParseL` | 23740.6 | toml | scaling |

## Machine context

From the benchmark JSON `context` block:

```
host:     william
date:     2026-12-04T02:26:21-05:00
cpus:     12 @ 3544 MHz (scaling: False)
load_avg: 0.72, 0.73, 0.58
gbench:   v1.9.2
```

## Groups

### in-memory-parse

text loaded once, loop measures parse only -- the fair cross-backend fight.

- `BM_ParseString`: 4.0 µs (orchard)
- `BM_JsonParse`: 4.9 µs (json)
- `BM_JsonTyped`: 5.7 µs (json)
- `BM_TomlParseString`: 9.7 µs (toml)

### file-load

each iteration re-reads from disk, so I/O is included; orchard `Load*` additionally resolves + validates against `config.schema.orchard` while JSON/TOML parse without schema validation.

- `BM_JsonParseFile`: 8.8 µs (json)
- `BM_JsonTypedFile`: 9.7 µs (json)
- `BM_TomlParse`: 14.3 µs (toml)
- `BM_TomlTyped`: 15.1 µs (toml)
- `BM_LoadValidated`: 32.5 µs (orchard)
- `BM_LoadModel`: 34.4 µs (orchard)
- `BM_LoadGeneratedModel`: 34.9 µs (orchard)

### scaling

throughput-vs-size series -- compare the slope, not single points.

- `BM_ScaleOrchardParseS`: 29.5 µs (orchard)
- `BM_ScaleJsonParseS`: 41.3 µs (json)
- `BM_ScaleTomlParseS`: 91.4 µs (toml)
- `BM_ScaleOrchardParseOnly`: 761.3 µs (orchard)
- `BM_ScaleJsonParseM`: 957.6 µs (json)
- `BM_ScaleJsonTypedChecked`: 1060.1 µs (json)
- `BM_ScaleOrchardParseM`: 1445.8 µs (orchard)
- `BM_ScaleOrchardValidated`: 1651.3 µs (orchard)
- `BM_ScaleOrchardLoadThreads`: 1658.4 µs (orchard)
- `BM_ScaleOrchardModel`: 1823.6 µs (orchard)
- `BM_ScaleTomlParseM`: 2298.5 µs (toml)
- `BM_ScaleTomlTypedChecked`: 2397.4 µs (toml)
- `BM_ScaleOrchardParseL`: 7848.2 µs (orchard)
- `BM_ScaleJsonParseL`: 9776.6 µs (json)
- `BM_ScaleTomlParseL`: 23740.6 µs (toml)

## What to look for (low-latency lens)

- Read within a group, not across: compare the in-memory-parse benches against each other, and the file-load benches against each other. Cross-group gaps are dominated by disk I/O, not parser speed.
- Validation share: `BM_LoadValidated` (32.5 µs) vs `BM_ParseString` (4.0 µs) -- the file bench costs ~8.2x the in-memory parse; the delta is file I/O + resolve + schema validation, not parsing.
- Handwritten vs generated model: `BM_LoadModel` (34.4 µs) vs `BM_LoadGeneratedModel` (34.9 µs), a +1.3% delta -- the cost of the schema-generated `from_value` path vs hand-written.
- Throughput (`bytes_per_second`, where the bench reports it):
  - `BM_ParseString`: 734 B/s
  - `BM_JsonParse`: 864 B/s
  - `BM_JsonTyped`: 867 B/s
  - `BM_JsonParseFile`: 868 B/s
  - `BM_JsonTypedFile`: 864 B/s
  - `BM_TomlParseString`: 629 B/s
  - `BM_TomlParse`: 636 B/s
  - `BM_TomlTyped`: 630 B/s
  - `BM_ScaleOrchardParseS`: 5.74 kB/s
  - `BM_ScaleJsonParseS`: 7.72 kB/s
  - `BM_ScaleTomlParseS`: 5.59 kB/s
  - `BM_ScaleOrchardParseOnly`: 140.18 kB/s
  - `BM_ScaleJsonParseM`: 196.07 kB/s
  - `BM_ScaleJsonTypedChecked`: 193.63 kB/s
  - `BM_ScaleOrchardParseM`: 141.17 kB/s
  - `BM_ScaleOrchardValidated`: 139.92 kB/s
  - `BM_ScaleOrchardLoadThreads`: 141.32 kB/s
  - `BM_ScaleOrchardModel`: 139.18 kB/s
  - `BM_ScaleTomlParseM`: 139.38 kB/s
  - `BM_ScaleTomlTypedChecked`: 139.13 kB/s
  - `BM_ScaleOrchardParseL`: 1.47 MB/s
  - `BM_ScaleJsonParseL`: 2.01 MB/s
  - `BM_ScaleTomlParseL`: 1.42 MB/s
- Reproduce: `make plot` (full suite + chart), `make bench-filter FILTER='BM_Json.*'` for a subset, or pass `--benchmark_repetitions=N` / `--benchmark_min_time=X` via `make bench EXTRA_ARGS=...` for tighter numbers.

## Honest caveats

- Single machine, single run: these numbers describe william on 2026-12-04T02:26:21-05:00, not your hardware.
- File-load benches include disk I/O; warm page cache flatters them. Cold-cache runs would look worse.
- Orchard `Load*` validates against the schema; the JSON/TOML benches do no validation, so the file-load comparison favors JSON/TOML on work performed.
- No `bytes_per_second` from `BM_LoadValidated`, `BM_LoadModel`, `BM_LoadGeneratedModel` -- do not compare throughput against those.
