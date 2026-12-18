# Kapoy Sticky experimental Rust core

The Windows build opts in with `KAPOY_RUST_CORE` and links a single object compiled from `rust/lib.rs`. The default build uses C++. The experiment has no publishing step. See [Windows build commands](../.github/workflows/rust-reminders.yml).

Rust decides reminder timing, startup eligibility, hidden-note fallback ranking and dashboard status filters. C++ decodes JSON, resolves workspace names, collects note indices, applies text and category filters, and handles Windows UI, persistence and updates. Rust also validates note identity metadata, frames the JSON array, evaluates pending-save eligibility, selects the alternate save target during recovery and calculates daily backup retention. The serializer passes an opaque context back to a synchronous C++ callback. Only C++ accesses the context, encodes each object and opens files. Exceptions stay inside the callback. No note text or file paths are decoded in Rust.

Both builds validate the entire array before opening a temporary file. Daily snapshots require a valid YYYY-MM-DD.json date. Future dates are excluded from pruning. Files with invalid dates no longer appear as automatic recovery sources. The existing JSON schema and backup directory are unchanged.

Run the portable tests with `rustc --edition 2021 --test rust/lib.rs -o core-tests` and invoke the resulting executable. On Windows, the hybrid EXE's `--self-test` also compares the decisions with the C++ reference. Keep both paths covered when changing note behavior.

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
