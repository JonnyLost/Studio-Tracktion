# Native host benchmark summary

All cases use eight held stereo notes per instrument, 32 warmup blocks and 256 timed blocks. Each matrix covers 44.1/48/96 kHz, 64/128/256/512/1024 frames and 1/4/8/16/32 instruments. Calls are synchronous hosted-device processBlock invocations; physical audio scheduling is not measured. RSS is cumulative process high-water, not per-instrument RAM.

## Shared Linux workspace

75 cases / 19,200 timed blocks; 45 nominal misses; worst 35.974 ms; highest normalized callback load 2045.6%; RSS high-water 138.3 MiB.

Selected cases at 48 kHz / 256 frames (5.333 ms deadline):

| Instruments | Sample voices | p95 µs | p99 µs | Worst µs | Misses / 256 | Process RSS MiB |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 16 | 69.3 | 144.7 | 363.3 | 0 | 58.4 |
| 4 | 64 | 145.6 | 304.4 | 1039.6 | 0 | 68.6 |
| 8 | 128 | 181.8 | 247.8 | 278.8 | 0 | 82.6 |
| 16 | 256 | 262.7 | 323.8 | 450.0 | 0 | 99.3 |
| 32 | 512 | 546.0 | 831.1 | 27692.3 | 1 | 137.4 |

[Full matrix](linux-application-bench.csv)

## Ubuntu 24.04 CI

75 cases / 19,200 timed blocks; 0 nominal misses; worst 1.433 ms; highest normalized callback load 23.3%; RSS high-water 157.9 MiB.

Selected cases at 48 kHz / 256 frames (5.333 ms deadline):

| Instruments | Sample voices | p95 µs | p99 µs | Worst µs | Misses / 256 | Process RSS MiB |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 16 | 45.5 | 56.1 | 65.8 | 0 | 66.4 |
| 4 | 64 | 55.7 | 59.2 | 60.4 | 0 | 76.9 |
| 8 | 128 | 98.0 | 102.5 | 102.9 | 0 | 91.0 |
| 16 | 256 | 183.5 | 193.2 | 195.9 | 0 | 107.9 |
| 32 | 512 | 363.3 | 408.3 | 420.6 | 0 | 156.4 |

[Full matrix](linux-ci-application-bench.csv)

## Intel macOS 15.7.9 CI

75 cases / 19,200 timed blocks; 0 nominal misses; worst 4.026 ms; highest normalized callback load 56.9%; RSS high-water 135.8 MiB.

Selected cases at 48 kHz / 256 frames (5.333 ms deadline):

| Instruments | Sample voices | p95 µs | p99 µs | Worst µs | Misses / 256 | Process RSS MiB |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 16 | 92.2 | 118.5 | 130.9 | 0 | 63.3 |
| 4 | 64 | 120.1 | 152.0 | 187.4 | 0 | 63.3 |
| 8 | 128 | 215.0 | 258.6 | 287.9 | 0 | 80.2 |
| 16 | 256 | 322.6 | 339.3 | 356.5 | 0 | 97.0 |
| 32 | 512 | 555.7 | 578.7 | 601.7 | 0 | 135.8 |

[Full matrix](macos-intel-application-bench.csv)

The local Linux worker had a shared two-core quota. Intel CI reported i7-8700B at 3.20 GHz, four CPU cores and 14 GiB RAM. These short synthetic-bank tests are not acceptance of a physical Intel MacBook, large orchestral banks or long sessions. Phase-aligned tracks reached 5.67547 full scale at 32 instruments: no limiter or normalization is applied.
