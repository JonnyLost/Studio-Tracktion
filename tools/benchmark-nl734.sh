#!/usr/bin/env bash
# Compare identical common synthetic workloads using the same optimized
# compiler on a single host; does not need JUCE, Tracktion, or private media.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "${1:-$root/nl734-benchmark}"
out="$(cd "${1:-$root/nl734-benchmark}" && pwd)"
baseline=6bb2854f2b2ce1b7a25bc1dcfff9963d9e6e270d
tmp="$(mktemp -d "${TMPDIR:-/tmp}/studio-nl734.XXXXXX")"
cleanup() {
  git -C "$root" worktree remove --force "$tmp/baseline" >/dev/null 2>&1 || true
  rm -rf "$tmp"
}
trap cleanup EXIT
git -C "$root" worktree add --detach "$tmp/baseline" "$baseline"
compiler="${CXX:-c++}"
{
  printf 'baseline=%s\ncandidate=%s\n' "$baseline" "$(git -C "$root" rev-parse HEAD)"
  printf 'compile_flags=-std=c++20 -O3 -pthread\n'
  printf 'warmup_blocks=32\nmeasured_blocks=384\n'
  uname -a
  if command -v sysctl >/dev/null; then sysctl -n machdep.cpu.brand_string 2>/dev/null || true; fi
  if command -v lscpu >/dev/null; then lscpu; fi
  "$compiler" --version
  git -C "$root" status --porcelain
} > "$out/environment.txt"
"$compiler" -std=c++20 -O3 -pthread -I "$tmp/baseline" "$root/tests/NL734SamplerBench.cpp" "$tmp/baseline/SamplerEngine.cpp" -o "$tmp/old"
"$compiler" -std=c++20 -O3 -pthread -DSTUDIO_NL734_EXTENDED -I "$root" "$root/tests/NL734SamplerBench.cpp" "$root/SamplerEngine.cpp" -o "$tmp/new"
"$tmp/old" baseline > "$out/baseline.tsv"
"$tmp/new" candidate > "$out/candidate.tsv"
python3 - "$out" <<'PY'
import csv, pathlib, sys
p = pathlib.Path(sys.argv[1])
def read(name):
    with (p / name).open() as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    result = {(r["workload"], r["rate"], r["frames"]): r for r in rows}
    if len(result) != len(rows):
        raise SystemExit("duplicate benchmark rows")
    return result
old, new = read("baseline.tsv"), read("candidate.tsv")
if len(old) != 12 or len(new) != 24 or not old.keys() <= new.keys():
    raise SystemExit("incomplete benchmark matrix")
fields = ["workload", "rate", "frames", "baseline_p99_us", "candidate_p99_us",
          "p99_change_percent", "baseline_deadline_misses", "candidate_deadline_misses",
          "baseline_stream_misses", "candidate_stream_misses", "candidate_request_drops"]
with (p / "comparison.tsv").open("w", newline="") as f:
    w = csv.DictWriter(f, fields, delimiter="\t")
    w.writeheader()
    for key, a in old.items():
        b = new[key]
        for k in ["regions","groups","samples","resident_bytes","cache_bytes"]:
            if a[k] != b[k]:
                raise SystemExit(f"fixture mismatch {key}: {k}")
        before, after = float(a["p99_us"]), float(b["p99_us"])
        w.writerow(dict(zip(fields, [*key, before, after,
            round(100*(after/before-1), 2) if before else "NA",
            a["deadline_misses"], b["deadline_misses"],
            a["stream_misses"], b["stream_misses"], b["request_drops"]])))
print("Benchmark matrix complete; inspect results, no wall-clock pass threshold.")
PY
cat "$out/comparison.tsv"
