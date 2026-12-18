# Kapoy Sticky experimental Rust core

The Windows build opts in with `KAPOY_RUST_CORE` and links a single object compiled from `rust/lib.rs`. The default build uses C++. The experiment has no publishing step. See [Windows build commands](../.github/workflows/rust-reminders.yml).

Rust decides reminder timing, startup eligibility, hidden-note fallback ranking and dashboard status filters. C++ decodes JSON, resolves workspace names, collects note indices, applies text and category filters, and handles Windows UI, persistence and updates. The interface exchanges only scalar values. No note text, pointers or file paths cross it.

Run the portable tests with `rustc --edition 2021 --test rust/lib.rs -o core-tests` and invoke the resulting executable. On Windows, the hybrid EXE's `--self-test` also compares the decisions with the C++ reference. Keep both paths covered when changing note behavior.

## [Windows run 3](https://github.com/ny0r/Kapoy-Sticky/actions/runs/50191918889)

All 8 Rust tests, 50,118 note comparisons, 10,083 reminder comparisons and 79 UI checks passed. The runner recorded 3,527 responsiveness probes, 179 stress cycles, no save failures and 70 GDI handles at both endpoints.

| Build | Launch | MiB at 75 s | MiB at 180 s | CPU 15–75 s | CPU 120–180 s |
| --- | --- | ---: | ---: | ---: | ---: |
| C++ | First | 29.07 | 16.25 | 0.000% | 0.026% |
| C++ | Repeat | 19.73 | 16.26 | 0.000% | 0.000% |
| Hybrid | First | 28.50 | 16.27 | 0.000% | 0.000% |
| Hybrid | Repeat | 19.71 | 16.24 | 0.000% | 0.000% |

The hybrid test executable was 1,414,144 bytes, including C++ reference tests. The C++ executable was 1,395,200 bytes. Both first launches exceeded the 20 MiB working set target at 75 seconds. Each row represents one launch on the same runner with automatic update checks disabled. CPU is measured against one logical core. These samples cannot establish a speed improvement.
