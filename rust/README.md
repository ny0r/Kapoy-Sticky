# Kapoy Sticky experimental Rust core

The Windows build opts in with `KAPOY_RUST_CORE` and links a single object compiled from `rust/lib.rs`. The default build uses C++. The experiment has no publishing step. See [Windows build commands](../.github/workflows/rust-reminders.yml).

Rust decides reminder timing, startup eligibility, hidden-note fallback ranking and dashboard status filters. C++ decodes JSON, resolves workspace names, collects note indices, applies text and category filters, and hosts the main windows, persistence and updates. Rust also validates note identity metadata, frames the JSON array, evaluates pending-save eligibility, selects the alternate save target during recovery and calculates daily backup retention. The serializer passes an opaque context back to a synchronous C++ callback. Only C++ accesses the context, encodes each object and opens files. Exceptions stay inside the callback. The storage code leaves JSON payloads and file paths in C++. Dashboard search and sorting borrow read-only Windows UTF-16 buffers during each call. Rust fingerprints canonical title, text and task bytes for duplicate grouping. C++ verifies complete signatures to resolve collisions. No borrowed dashboard buffer is retained.

Both builds validate the entire array before opening a temporary file. Daily snapshots require a valid YYYY-MM-DD.json date. Future dates are excluded from pruning. Files with invalid dates no longer appear as automatic recovery sources. The existing JSON schema and backup directory are unchanged.

Run the portable tests with `rustc --edition 2021 --test rust/lib.rs -o core-tests` and invoke the resulting executable. On Windows, the hybrid EXE's `--self-test` also compares the decisions with the C++ reference. Keep both paths covered when changing note behavior.

## [Windows run 9](https://github.com/ny0r/Kapoy-Sticky/actions/runs/50215004235)

Rust creates each toolbar label on demand, handles Win32 messages, positions the popup, manages its rounded region and provides nine colors for each built-in theme. C++ registers the class, measures and paints text with the existing font and GDI+ helpers, applies custom colors and destroys the label with its owner.

The runner passed 20 Rust tests, 1,728 label geometry comparisons and 82 UI checks. These covered all 11 buttons, deferred creation, window reuse, input transparency, painting and synthetic DPI changes. All six palettes and both invalid-ID fallbacks matched the original. There were 3,525 responsiveness probes, 179 stress cycles, no save failures and 70 GDI handles at each endpoint.

| Hybrid launch | MiB at 75 s | MiB at 180 s | One-core CPU 15–75 s | One-core CPU 120–180 s |
| --- | ---: | ---: | ---: | ---: |
| First | 28.51 | 16.28 | 0.078% | 0.000% |
| Repeat | 19.65 | 16.32 | 0.026% | 0.026% |

First launch exceeded both the 20 MiB and 0.03% targets in the early sample. The dashboard fixture does not measure multi-note memory savings. Physical mixed-DPI checks are still pending.

## [Windows run 7](https://github.com/ny0r/Kapoy-Sticky/actions/runs/50210264882)

All 17 Rust tests and 79 UI checks passed. The runner recorded 3,518 responsiveness probes, 179 stress cycles, no save failures and 70 GDI handles at both endpoints. Tests compared ordered IDs across 768 dashboard queries, checked search normalization with separate caches and forced duplicate hash collisions.

Each timing is the median of five alternating trials over 10,000 synthetic notes on one Windows runner. The comparison measures result construction with a cleared search cache, excluding rendering. The hybrid path includes C++ changes to text preparation and key caching. Results do not isolate the effect of the language.

| Operation | Matches | Reference ms | Hybrid ms |
| --- | ---: | ---: | ---: |
| Search for project and review | 1,749 | 23.678 | 17.276 |
| Sort by title | 8,744 | 27.580 | 12.637 |
| Sort by last edit | 8,744 | 28.855 | 6.781 |
| Sort by category then title | 8,744 | 31.671 | 17.042 |
| Find duplicates | 3,782 | 53.586 | 26.361 |

The hybrid EXE was 1,480,192 bytes. First-launch working set was 28.53 MiB at 75 seconds, above the 20 MiB target. It reached 16.32 MiB at 180 seconds. Idle CPU measured 0.026% and 0.000% of one logical core in the respective windows.

## [Windows run 4](https://github.com/ny0r/Kapoy-Sticky/actions/runs/50200014813)

All 14 Rust tests and 79 UI checks passed. The Windows self-test checked byte compatibility, malformed records and UTF-8, retention boundaries, recovery ordering, corrupted files and a 10,000-note round trip. The UI run recorded 3,543 responsiveness probes and 179 stress cycles with no save failures. GDI handle counts started and ended at 70.

| Build | Launch | MiB at 75 s | MiB at 180 s | CPU 15–75 s | CPU 120–180 s |
| --- | --- | ---: | ---: | ---: | ---: |
| C++ | First | 29.06 | 16.29 | 0.000% | 0.026% |
| C++ | Repeat | 19.68 | 16.34 | 0.026% | 0.000% |
| Hybrid | First | 28.53 | 16.29 | 0.000% | 0.000% |
| Hybrid | Repeat | 19.69 | 16.37 | 0.000% | 0.000% |

The hybrid EXE was 1,434,112 bytes. Both builds exceeded 20 MiB on first launch at 75 seconds. These single samples measure idle resources and do not establish serialization speed.

## [Windows run 3](https://github.com/ny0r/Kapoy-Sticky/actions/runs/50191918889)

All 8 Rust tests, 50,118 note comparisons, 10,083 reminder comparisons and 79 UI checks passed. The runner recorded 3,527 responsiveness probes, 179 stress cycles, no save failures and 70 GDI handles at both endpoints.

| Build | Launch | MiB at 75 s | MiB at 180 s | CPU 15–75 s | CPU 120–180 s |
| --- | --- | ---: | ---: | ---: | ---: |
| C++ | First | 29.07 | 16.25 | 0.000% | 0.026% |
| C++ | Repeat | 19.73 | 16.26 | 0.000% | 0.000% |
| Hybrid | First | 28.50 | 16.27 | 0.000% | 0.000% |
| Hybrid | Repeat | 19.71 | 16.24 | 0.000% | 0.000% |

The hybrid test executable was 1,414,144 bytes, including C++ reference tests. The C++ executable was 1,395,200 bytes. Both first launches exceeded the 20 MiB working set target at 75 seconds. Each row represents one launch on the same runner with automatic update checks disabled. CPU is measured against one logical core. These samples cannot establish a speed improvement.
