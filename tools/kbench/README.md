<!-- Vmax -->
# kbench

Kernel microbenchmarks for joan, for A/B testing kernel changes on the device without extra tooling.
`kbench` is a static aarch64 binary using raw syscalls (no libc), so userspace cost stays constant and
only the kernel moves between runs.

| test | measures (ns per op) |
| --- | --- |
| `syscall` | `getppid`: syscall entry/exit |
| `yield` | `sched_yield` |
| `pipe` | 1-byte pipe round trip between two processes on one CPU: wakeup + context switch |
| `futex` | futex wait/wake round trip on shared memory |
| `hackbench` | 2 groups × 20 senders/receivers over unix sockets, whole cluster (ns per run) |
| `pagefault` | anon 4K write fault + zeroing + munmap |
| `mmap` | 64K anon mmap + munmap, no touch |
| `open` | `openat` + `fstat` + 64-byte `read` + `close` of `/system/build.prop` |
| `stat` | `fstatat` of a cached path |
| `fork` | fork + exit + wait of a tiny static process |
| `pipebw` | 64K pipe copies, per KB. Control: hand-written `copy_user` asm, so compiler flags should not move it |

## Use

```bash
./run.sh <label> [-r reps=7] [-l little_khz=1555200] [-b big_khz=1958400] [-t "tests"] [-p]
./compare.py ~/android/kbench-results/<baseline> ~/android/kbench-results/<new> [...]
```

`run.sh` builds `kbench` if needed, pushes it over `adb.exe`, then on the device: takes a wakelock, raises
big-cluster `core_ctl` `min_cpus` to 4, caps both clusters at the given clocks under the `performance`
governor, runs every test on cpu0 (little) and cpu4 (big), and restores everything on exit.
`-p` adds one `simpleperf` pass (kernel cycles and instructions; there are only 3 PMU counters, so more
events would multiplex). Results land in `~/android/kbench-results/<date>-<label>/` (`KBENCH_RESULTS`
overrides): `results.csv`, `freq.csv` (clocks and max tsens per rep; warns on throttling), `perf.csv`, `meta.txt`.

Keep the device idle and on the charger. Reboot-to-run deltas are about 1%, so rerun the baseline
when a change is that small. In `compare.py`, `~` means the delta is within max(1%, IQR of either run).
