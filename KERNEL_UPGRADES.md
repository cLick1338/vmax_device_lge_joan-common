<!-- Vmax -->
# Kernel upgrades: performance patches worth taking from other msm8998 kernels

Handoff document, started 2026-11-28. Goal: find performance work in other msm8998 4.4 kernels
that our `kernel/lge/msm8998` (LineageOS + Vmax, 4.4.302) lacks, and port the parts that suit joan.

Status: investigation only. Nothing is ported, built or flashed. One source reviewed so far:
[celtare21/kernel_essential_msm8998-1](https://github.com/celtare21/kernel_essential_msm8998-1)
(Essential PH-1, "mata"). Scope set by the user: **performance only**.

## Verdict in short

- About 15 small Sultan Alsawaf patches (2019, his wahoo/msm8998 work) are worth porting: MDSS
  cmd-mode IRQ, pm_qos/cpuidle locking, UFS pm_qos, kgsl fence/alloc hot path, ashmem, binder.
- Our kernel is built with `-Os` (`CONFIG_CC_OPTIMIZE_FOR_SIZE=y`). celtare uses `-O2`. This is the
  cheapest change with a likely measurable gain.
- Their main scheduler work does not fit our kernel and isn't worth porting: a 4.14-era
  PELT/WALT scheduler with the schedutil governor. We use SCHED_HMP with the interactive governor.
- The repo is dead: its last commit is from 2020-03-26, on 4.4.213.

## Source and method

- Default branch `master_2` (tip `a6fd76c42fae`). Merge base with ours: `d6ccbff9be43` (Linux 4.4.213).
- Commits on their side since the merge base: 35,771. Commits celtare21 applied: 2,190. Of those,
  1,995 have no subject match in our tree, so stable-backported fixes are already excluded.
- Each candidate was then checked by code: grep of our tree and our built
  `out/target/product/joan/obj/KERNEL_OBJ/.config`, and grep of the `master_2` tip to confirm it
  survived. Their history merges several branches, and some patches were reverted and reapplied.
- Device context (checked 2026-11-28 over ADB):
  - lmkd runs in in-kernel LMK mode; there is no `/proc/pressure` and no PSI.
  - `/data` is ext4, not f2fs.
  - Running kernel: `4.4.302-perf-vmax+`.

To recreate the comparison (scratch bare repo that borrows our objects; our tree is untouched):

```bash
git init --bare celt.git && echo ~/android/lineage/kernel/lge/msm8998/.git/objects > celt.git/objects/info/alternates
git -C celt.git fetch https://github.com/celtare21/kernel_essential_msm8998-1 master_2:refs/heads/master_2
git -C celt.git fetch ~/android/lineage/kernel/lge/msm8998 HEAD:refs/heads/ours
```

## Port queue

Hashes are in celtare's tree. "Tip" means the change is still present at the `master_2` tip.
Cherry-picks won't apply cleanly: port by hand against LGE/CAF code, one commit each.

| ID | Patch | Hash | Tip | Why for joan |
|---|---|---|---|---|
| KU-1 | `msm: mdss: Speed up MDP interrupt processing for cmd mode panels` | `276ba9dea62d` | yes | SW43402 is a cmd-mode panel; the pingpong-done path is next to our early-wake fix (`JANK.md`). |
| KU-2 | `msm: mdss: Speed up mdss_mdp_get_format_params for UBWC formats` | `d2ea3c54679f` | yes | Runs on every commit. |
| KU-3 | `msm: kgsl: Remove sync debug name generation from hot path` + mdss equivalent | `a1fdf26f5fd3`, `833291960365` | yes | Drops an `snprintf` from each fence on the submit path. |
| KU-4 | `staging: sync: Add a function to check if a fence has been signaled` + `msm: kgsl: Don't try to wait for fences that have been signaled` | `8ea8d6889b0d`, `dbe2d14489c0` | yes (`kgsl_sync.c:382`) | Skips the waiter setup when a fence has already signaled. |
| KU-5 | `msm: kgsl: Avoid dynamically allocating small command buffers` + `Don't allocate memory dynamically for temp command buffers` | `e16e25e8af17`, `8772da549de4` | reapplied 2019-07-30 after the "Treewide: Revert dynamic memory allocation" `bf337c09016e` | Removes kmalloc from the ioctl path. Check stack use when porting. |
| KU-6 | `qos: Don't disable interrupts while holding pm_qos_lock` + `qos: Execute notifier callbacks atomically` | `b2024d0907a1`, `f664cd22fdf8` | partial: tip still has 2 `irqsave` (ours 7) and still uses the blocking notifier | Port what the tip has, not the original commits. pm_qos fires constantly (touch, UFS, GPU). |
| KU-7 | `cpuidle: Optimize pm_qos notifier callback` + its FIXUP | `966538b02427`, `f3d68a45332d` | verify | Ours wakes every idle CPU on each QoS change (`cpuidle.c:305`). |
| KU-8 | `scsi: ufs: Only apply pm_qos to the CPU servicing UFS interrupts` | `1b7b4b52e192` | yes | Today storage I/O blocks deep idle on a whole CPU group. |
| KU-9 | `scsi: ufs: Remove 10 ms CPU idle latency unvote timeout` + dts latency 70 → 100 us | `d6e916ccb238`, `d17781eb66fb` | yes (`<100 100>`) | Ours: `msm8998.dtsi:1870` `<70 70>`. Power win; check for I/O latency regressions. |
| KU-10 | `staging: android: ashmem: Get rid of the big mutex lock` | `c8cfd9f40b9c` | yes (0 `ashmem_mutex` locks vs our 9) | A16 still uses ashmem on some paths. |
| KU-11 | `binder: Reserve caches for small, high-frequency memory allocations` | `06d9ae6cb68b` | yes | Our binder has no `kmem_cache`. Check against our newer binder (4.4.302 + Lineage). |
| KU-12 | `-Os` → `-O2` (unset `CONFIG_CC_OPTIMIZE_FOR_SIZE` in `lineageos_joan_defconfig`) | n/a | n/a | Biggest cheap win. Kernel size grows; boot-test and watch for new warnings. |
| KU-13 | Unset `CONFIG_SCHED_DEBUG` | n/a | n/a | Small. Keep `DEBUG_FS`, which our debug tooling uses. |

Only needed if we leave the in-kernel LMK: `mm: vmpressure:` ×4 (`908f8639c07b`, `05f7cc029c5b`,
`20087c1b6b2b`, `017711eaadf5`, 2020-02-28).

### Skipped from this group

- `msm: kgsl: Dispatch commands using a master kthread` (`8b2514f22eed`): reverted twice, last
  time by `7e0f146e9ef7` (2019-11-05); not at the tip.
- `msm: mdss: Reduce display commit latency caused by deep CPU idle` (`e073c0215a69`): Sultan
  reverted it himself (`e309f80c69a0`). It also overlaps our MDSS early-wake work.
- `msm: kgsl: Don't allocate memory dynamically for drawobj sync structs`: reverted
  (`54224303b7ce`) and later swept up by `bf337c09016e`. The tip state is unclear; skip it.
- `msm: mdss: Power on display asynchronously` and `msm: kgsl: Only wake GPU upon ioctl receipt`:
  these change our display and touch wake behaviour. Retest them against `JANK.md` before
  considering.

## Not worth taking (and why)

- **Scheduler, locking, RCU and cpufreq backports** (~300 sched, ~250 locking, ~75 RCU, ~124
  cpufreq commits): a 4.14-era scheduler and schedutil port, plus fixes for celtare's own
  mismerges. It assumes PELT/WALT plus schedutil, and we use HMP plus interactive. Taking it would
  be a scheduler rewrite.
- **Sultan's boost and "perf-critical" set**: `cpu_input_boost`, `devfreq_boost`, zygote-fork
  boost, top-app stune boost hard-coded to 1, IRQ/kthread pinning. It overlaps CAF `CPU_BOOST`
  and the power HAL. It pairs with patches that block userspace from setting max frequency and
  CPU idle QoS (`cpufreq: Don't let userspace set the max freq`, `qos: Don't allow userspace to
  impose restrictions on CPU idle levels`), which would break the power HAL and thermal control.
- **Simple LMK**: replaces lmkd. If we ever leave the in-kernel LMK, the modern route is a PSI
  backport, which this repo doesn't have.
- **f2fs GC tuning**: our `/data` is ext4.
- **The rest**: log silencing, mata-only device code, `proc: kill Google Camera in background`,
  the WireGuard importer, `random.c` backports (security, not speed). The readahead change is
  already 128 KB here.
- **"sound: Downgrade stack to Oreo"** (`5d011a82afca`): this was not a performance change. It
  worked around Essential's Oreo DSP firmware crashing against Pie kernel audio (log flood →
  softlock). It was reverted and reapplied in 2019-09, then replaced on 2019-10-08 by a reset to
  the newer `LA.UM.8.4.r1-04200-8x98.0` (`56592b2e6d73`). Nothing for joan, where a rollback would
  undo the Quad DAC / hi-fi work (`QUAD_DAC.md`, `HIFI_PLAYBACK.md`).

## How to continue

1. Port KU-12 alone first: build with `m bootimage`, boot-test, and compare jank on the same
   test runs as `JANK.md`. That gives a baseline before the code patches.
2. Port KU-1 to KU-11 as separate commits on `vmax-22.2` in `kernel/lge/msm8998`, building after
   each.
3. Full build and flash only with the user's go-ahead, via `device/lge/joan/build-release.sh`.
4. Other msm8998 kernels could be checked the same way later (Sultan's own wahoo trees, other
   joan/judyln kernels). Add each source as its own section.
