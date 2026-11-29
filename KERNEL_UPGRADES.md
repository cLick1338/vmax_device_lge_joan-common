<!-- Vmax -->
# Kernel upgrades: performance patches worth taking from other msm8998 kernels

Handoff document, started 2026-11-28. Goal: find performance work in other msm8998 4.4 kernels
that our `kernel/lge/msm8998` (LineageOS + Vmax, 4.4.302) lacks, and port the parts that suit joan.

Status: two sources reviewed so far,
[celtare21/kernel_essential_msm8998-1](https://github.com/celtare21/kernel_essential_msm8998-1)
(Essential PH-1, "mata") and
[TelegramAt25/android_kernel_lge_msm8998](https://github.com/TelegramAt25/android_kernel_lge_msm8998)
branch `msg` (see [TelegramAt25](#telegramat25-msg-checked-2026-11-29)). Scope set by the user:
**performance only**. KU-2, KU-3 (mdss half), KU-14 and KU-15 are ported on kernel branch
`display-ports`:

| ID | Commit |
|---|---|
| KU-2 | `26cb8ba761e8` |
| KU-14 | `ffde512c61e3` |
| KU-3 (mdss half) | `c7c99fd931a8` |
| KU-15 | `1ce7b7fd3569` |

The branch is in worktree `kernel/lge/msm8998/.claude/worktrees/display-ports`. It is not on
`vmax-22.2`. It has run on the device since release build `20261128235955` (kernel #64), with no
targeted test yet.

KU-12 is done on kernel branch `compile-opts`, on top of `display-ports` (both pushed to the vmax
remote as `compile-opts`): `2a0d2775fe35` (-O2) and `28efe3e95233` (clang `-mcpu=cortex-a53`). Its
signed `boot.img` (kernel #65, from OTA `20261129003144`) was fastboot-flashed on 2026-11-29 and
benchmarked; see [KU-12 result](#ku-12-result-2026-11-29). Nothing else is ported.

## Next focus

These four came out of the display tracing (details in
[Display side](#display-side-checked-2026-11-28)). Each one affects the whole SoC, not just the
display.

1. **GICv3 effective affinity.** Our GICv3 driver doesn't report the single CPU that services
   an IRQ. So every `PM_QOS_REQ_AFFINE_IRQ` request (kgsl, venus, dwc3, DSI, and KU-8/KU-1 if
   ported) covers the whole 0-3 affinity mask. Every traced IRQ was serviced on CPU0.
   - Fix: upstream `9d52d37eab3c` plus `genirq: Add IRQD_SINGLE_TARGET`, about 10 lines.
     `f31078b5825f`, the effective-mask core, is already in.
   - This is the biggest non-display lever found, and a trade: CPUs 1-3 regain C2 during GPU
     activity (power), but RenderThread on little cores pays C2 exit latency (jank).
   - Test it alone: `JANK.md` evdev swipes plus a battery comparison.
   - Check whether KU-8's gain depends on it before porting KU-8.
2. **KU-7 first among the pm_qos patches.** kgsl moves its vote between 101 µs (wakeup), 501 µs
   (active) and default on every GPU wake and idle. Each aggregate change runs
   `cpuidle_latency_notify` → a synchronous `smp_call_function_many` to the whole mask
   (`cpuidle.c:639`), which today is CPUs 0-3 because of item 1. KU-7 removes that IPI storm.
   Port it before KU-1–KU-5 and alongside KU-6.
3. **kgsl `qcom,pm-qos-active-latency` as a battery knob.** While the GPU is awake, CPUs 0-3 make
   0 C2 entries; while it is in SLUMBER, 97–99 % of their idle time is C2. Joan's dts doesn't set
   the property, so the CAF default of 501 µs applies, which is below C2's 612 µs. Raising it
   above 612 lets the little cluster power-collapse during rendering. Plausibly this vote is what
   keeps little-core RenderThread responsive today (`joan-settings-scroll-perf`), so treat it as
   a measured experiment, not a default change. Do it after item 1, which changes the vote's
   scope.
4. **Function tracing doesn't work on this kernel.** The `function` and `function_graph` tracers
   record nothing for functions that demonstrably ran (`mdss_dsi_on`, `mdss_fb_blank_sub`).
   Tracepoints work: `msm_low_power`, `irq`, `kgsl`, `mdss` and its atrace markers. The cause was
   not investigated (clang 19 or `DYNAMIC_FTRACE`/mcount setup are candidates; not rechecked on
   the -O2 kernel). Fixing it unblocks kernel-function timing for every later perf investigation.
   Until then, `tools/kbench` (joan-common branch `kbench`) measures whole kernel paths.

## Verdict in short

- About 15 small Sultan Alsawaf patches (2019, his wahoo/msm8998 work) are worth porting:
  pm_qos/cpuidle locking, UFS pm_qos, kgsl fence/alloc hot path, ashmem, binder, plus small
  mdss/sync hot-path fixes. The MDSS cmd-mode IRQ patch (KU-1) turned out redundant on joan
  (see [Display side](#display-side-checked-2026-11-28)).
- Our kernel was built with `-Os` (`CONFIG_CC_OPTIMIZE_FOR_SIZE=y`). celtare uses `-O2`. KU-12
  switched ours to `-O2` + `-mcpu=cortex-a53`: scheduler and IPC paths got 6–8 % faster on the
  little cores and 3–5 % on the big cores (measured, see [KU-12 result](#ku-12-result-2026-11-29)).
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
| KU-1 | `msm: mdss: Speed up MDP interrupt processing for cmd mode panels` | `276ba9dea62d` | yes | **Demoted, see [Display side](#display-side-checked-2026-11-28).** Measured: the kgsl GPU-active vote already keeps CPU0 out of C2 whenever frames are in flight. |
| KU-2 | `msm: mdss: Speed up mdss_mdp_get_format_params for UBWC formats` | `d2ea3c54679f` | yes | Joan's layers are `RGBA_8888_UBWC`; today each lookup scans all 66 linear formats first. The two tables share no IDs, so swapping the order is safe. |
| KU-3 | `msm: kgsl: Remove sync debug name generation from hot path` + mdss equivalent | `a1fdf26f5fd3`, `833291960365` | yes | Drops an `snprintf` from each fence on the submit path. The mdss half is 2–3 `snprintf`s per commit: tiny, but free. |
| KU-14 | `msm: mdss: Fix uninitialized vsync_time in mdss_mdp_cmd_pingpong_done` | `6d7b61caf0da` | yes | The bug is present in ours (`mdss_mdp_intf_cmd.c:1401`). Harmless today, because the only `cmd_post_flush` handler (AD) ignores `t`. One-line hygiene fix. |
| KU-15 | `staging: sync: Use an on-stack allocation for fence info ioctl` | `3e700c53586b` | yes | SurfaceFlinger makes ~1 legacy `SYNC_IOC_FENCE_INFO` call per frame (measured: 220 in 4 s), and each one does a 4 KB `kzalloc`. Don't copy the 4 KB stack buffer. Use plain `kmalloc` (no zeroing), or size the buffer to the fence count. |
| KU-4 | `staging: sync: Add a function to check if a fence has been signaled` + `msm: kgsl: Don't try to wait for fences that have been signaled` | `8ea8d6889b0d`, `dbe2d14489c0` | yes (`kgsl_sync.c:382`) | Skips the waiter setup when a fence has already signaled. |
| KU-5 | `msm: kgsl: Avoid dynamically allocating small command buffers` + `Don't allocate memory dynamically for temp command buffers` | `e16e25e8af17`, `8772da549de4` | reapplied 2019-07-30 after the "Treewide: Revert dynamic memory allocation" `bf337c09016e` | Removes kmalloc from the ioctl path. Check frame sizes when porting: 16 KB stack, no `VMAP_STACK`, `FRAME_WARN=2048` (see the mdss layer-buffer skip). |
| KU-6 | `qos: Don't disable interrupts while holding pm_qos_lock` + `qos: Execute notifier callbacks atomically` | `b2024d0907a1`, `f664cd22fdf8` | partial: tip still has 2 `irqsave` (ours 7) and still uses the blocking notifier | Port what the tip has, not the original commits. pm_qos fires constantly (touch, UFS, GPU). |
| KU-7 | `cpuidle: Optimize pm_qos notifier callback` + its FIXUP | `966538b02427`, `f3d68a45332d` | verify | **Next focus #2.** On each aggregate QoS change, ours sends a synchronous IPI to every CPU in the request mask (`cpuidle.c:639`). kgsl alone changes its vote on every GPU wake and idle. |
| KU-8 | `scsi: ufs: Only apply pm_qos to the CPU servicing UFS interrupts` | `1b7b4b52e192` | yes | Today storage I/O blocks deep idle on a whole CPU group. |
| KU-9 | `scsi: ufs: Remove 10 ms CPU idle latency unvote timeout` + dts latency 70 → 100 us | `d6e916ccb238`, `d17781eb66fb` | yes (`<100 100>`) | Ours: `msm8998.dtsi:1870` `<70 70>`. Power win; check for I/O latency regressions. |
| KU-10 | `staging: android: ashmem: Get rid of the big mutex lock` | `c8cfd9f40b9c` | yes (0 `ashmem_mutex` locks vs our 9) | A16 still uses ashmem on some paths. |
| KU-11 | `binder: Reserve caches for small, high-frequency memory allocations` | `06d9ae6cb68b` | yes | Our binder has no `kmem_cache`. Check against our newer binder (4.4.302 + Lineage). |
| KU-12 | `-Os` → `-O2` (unset `CONFIG_CC_OPTIMIZE_FOR_SIZE` in `lineageos_joan_defconfig`) + clang `-mcpu=cortex-a53` | n/a | n/a | **Done** (`compile-opts`, on device as kernel #65). Kernel 17.8 → 19.8 MB, `boot.img` 21.6 MB of 40 MiB. See [KU-12 result](#ku-12-result-2026-11-29). |
| KU-13 | Unset `CONFIG_SCHED_DEBUG` | n/a | n/a | Small. Keep `DEBUG_FS`, which our debug tooling uses. |
| KU-16 | lz4 1.9 decompressor with `FAST_DEC_LOOP` (TelegramAt25) | `6420cad1cfe`, `7f513b91655`, `72a91a91de5` + fixes `9129b7ef46b`, `e2b30700bca`, `2aeedb6b4bf` | yes | zram uses lz4 (`[lz4]` on device), so every zram page-in gets faster. Take the fixes with it. kbench has no zram test yet. |
| KU-17 | `FORCE_NR_CPUS` (TelegramAt25) | not identified; defconfig sets it | yes | `nr_cpu_ids` becomes a compile-time 8. Needs the Kconfig/cpumask patch, not just the defconfig line. |
| KU-18 | `mm: speed up mremap by 20x on large regions` + `arm64: select HAVE_MOVE_PMD` (TelegramAt25) | `cecd29e0c23`, `6cf2fdf8f45` | yes | Helps large remaps (ART heaps). Port upstream's later TLB-flush and rmap fixes with it. |
| KU-19 | Debug config trims (TelegramAt25) | `87ec4486fcd` (sdfat), `7950d777122` (mdss xlog), `b5fcb5d29e8` (rotator evtlog) | yes | sdfat debug/stats, `FB_MSM_MDSS_XLOG_DEBUG` and `MSM_SDE_ROTATOR_EVTLOG_DEBUG` sit in hot paths. Also `IOMMU_DEBUG`/`TESTS`, `MMC_TEST`, `LGE_PM_DEBUG`. Disabling mdss xlog loses a debug tool. |
| KU-20 | Cheaper suspend/resume cycle (investigate) | n/a | n/a | Measured 2026-11-29 (see BATTERY_DRAIN.md on branch `qcrild2-dsds-only`): one cycle is 300–520 ms wall and ~0.2 s kernel CPU in `android.system.suspend-service`. The largest piece is `disable_nonboot_cpus` at ~131 ms (7 CPUs, ~19 ms each; dmesg is spammed with `update max cpu_capacity`), plus ~41 ms online. Over 43 h that was 2711 s of kernel CPU from ~13.6k cycles. Cut the cycle count first (qcrild2 fix). Then profile the hotplug path with `pm_print_times` on an unplugged run. |

Only needed if we leave the in-kernel LMK: `mm: vmpressure:` ×4 (`908f8639c07b`, `05f7cc029c5b`,
`20087c1b6b2b`, `017711eaadf5`, 2020-02-28).

### Skipped from this group

- `msm: kgsl: Dispatch commands using a master kthread` (`8b2514f22eed`): reverted twice, last
  time by `7e0f146e9ef7` (2019-11-05); not at the tip.
- `msm: mdss: Reduce display commit latency caused by deep CPU idle` (`e073c0215a69`): Sultan
  reverted it himself (`e309f80c69a0`). It also overlaps our MDSS early-wake work.
- `msm: kgsl: Don't allocate memory dynamically for drawobj sync structs`: reverted
  (`54224303b7ce`) and later swept up by `bf337c09016e`. The tip state is unclear; skip it.
- `msm: mdss: Power on display asynchronously as early as possible` (`7fa6bff3929f`): at most
  ~10 ms of a ~373 ms wake, and it rewrites the DSI event handler that LG AOD and our resolution
  switch depend on. See [Display side](#display-side-checked-2026-11-28).
- `msm: kgsl: Wake GPU upon receiving an ioctl rather than upon touch input` (`da59537f1142`) and
  `Only wake GPU upon ioctl receipt when it isn't awake` (`322bbe0ee3d6`): ours wakes the GPU
  from SLUMBER on touch-down and holds it for `wake_timeout` 100 ms. The ioctl wake throws
  that head start away, which is the opposite of our early-wake work.
- `msm: mdss: Don't allocate memory dynamically for small layer buffers` (`3c09250f9e10`) and
  `… for destination scaler` (`1951fd350c28`): both are live at the tip, after two reverts. They
  put ~3.7 KB on the atomic-commit ioctl stack: `layer_list[13]` is 2,496 B and `scale_data[2]`
  is 992 B. That's over `FRAME_WARN=2048`, on a 16 KB stack without `VMAP_STACK`, at the top of a
  deep call chain. All that to save three small `kzalloc`s per frame.
- `msm: mdss: Boost CPU and DDR bus when committing a new frame` (`43bf88c8d2f8`), `Mark IRQ and
  important kthreads as performance critical` (`2d34121bb7e4`): these need Sultan's boost and
  IRQ-pinning infrastructure, which is not ported.
- `mdss: move to async probe` (`03b749440972`): affects boot time only and risks probe ordering
  with the LGE panel code.

## Display side (checked 2026-11-28)

The display/mdss/sync work was traced on the device during a notification-shade
expand/collapse over the keyguard: ftrace `msm_low_power`, `irq`, `kgsl` and `mdss` events, plus
strace of SurfaceFlinger. Each MDP and GPU IRQ has affinity 0-3 and is serviced on CPU0
(`MDSS` IRQ 316, `kgsl` IRQ 161). Little-cluster C-states: C0 WFI 43 µs, C1 86 µs (never used),
C2 power collapse 612 µs.

**KU-1 is redundant here.** All 101 MDSS IRQs that woke CPU0 woke it from WFI, and none from C2.
The other 10 arrived while CPU0 was busy. kgsl already votes
`PM_QOS_CPU_DMA_LATENCY`: 501 µs while ACTIVE, 101 µs on wakeup (CAF defaults, no dts override),
both below C2's 612 µs. While the GPU was awake, CPUs 0-3 had 0 C2 entries; while it was in
SLUMBER, 97–99 % of their idle time was C2. KU-1 would only help overlay-only commits with the GPU
asleep (video playback), and those aren't latency-bound.

**Hidden prerequisite, and a trade-off.** Our GICv3 driver doesn't report effective affinity
(`GENERIC_IRQ_EFFECTIVE_AFF_MASK` is off), so every `PM_QOS_REQ_AFFINE_IRQ` request (kgsl, DSI,
venus, dwc3, and KU-1/KU-8 if ported) covers the whole 0-3 mask instead of the one target CPU.
The cpuidle notifier IPIs that whole mask synchronously on every change (`cpuidle.c:639`).
celtare's tree fixes this with upstream `irqchip/gic-v3: Report that effective affinity is a
single target` (`9d52d37eab3c`, 4 lines). It also needs `genirq: Add IRQD_SINGLE_TARGET`, which
we lack (`f31078b5825f`, the effective-mask core, is already in). Porting it saves power: CPUs 1-3
may power-collapse during animations. It could also cost jank, because RenderThread runs on
little cores (`joan-settings-scroll-perf`) and would then pay C2 exit latency. Test it on its
own, before KU-8 and before any KU-1 port, with the `JANK.md` evdev swipes plus a battery
comparison.

**Wake latency.** Atrace from `fb0 blank 0` to the end of the first kickoff is ~373 ms:

| Phase (composer thread) | ms |
|---|---|
| unblank ioctl → first kickoff | 4 |
| frame programming | 6 |
| DSI on + panel power + reset (inside `flush_kickoff`) | 30 |
| `dsi_panel_on`: LG on-command | 250 |
| post-on waits (CAF vsync + LG 60 ms, intentional per `JANK.md`) | 83 |

Panel power-on already runs inside the first kickoff, so the async-power patch could start it
only ~10 ms earlier. The 250 ms is mostly declared waits in
`qcom,mdss_dsi_sw43402_dsc_qhd_cmd_dv4_0` (qhd timing) `qcom,mdss-dsi-on-command`, 221 ms in
total: 60 ms after sleep-out (`0x11`), 90 ms after `CE …`, 70 ms after the repeated `E7 …`.
Trimming them is a panel-timing question for LG's sequence, not a kernel port, and needs
screen-on testing for flicker or init failures. Treat it as a separate lead.

**Display port order:** KU-2, KU-14, KU-3 (mdss), KU-15. They are independent, each one commit;
build with `m bootimage`. The GICv3 effective-affinity patch is its own experiment (above).

## KU-12 result (2026-11-29)

Measured with `tools/kbench` (joan-common branch `kbench`): 11 raw-syscall microbenchmarks on cpu0
and cpu4, clocks pinned at 1.5552 / 1.9584 GHz, 7 reps, plus a simpleperf kernel-cycles pass.
Baselines: two -Os runs on kernel #64 (`os-final`, `os-rerun`); -O2 run `o2-mcpu` on kernel #65 at
similar uptime. Results are in `~/android/kbench-results/`.

| Test | -Os vs -Os | -O2 vs -Os | Kernel cycles/op |
|---|---|---|---|
| yield, little | +1.0 % | **−7.7 %** | −6.4 % |
| pipe round trip, little | +0.3 % | **−7.0 %** | −8.3 % |
| futex round trip, little | −0.4 % | **−6.3 %** | −6.6 % |
| mmap+munmap, little | −0.8 % | **−5.2 %** | −4.6 % |
| pipe, big | +1.5 % | −2.7 % | −10.8 % |
| futex, big | +0.2 % | −3.2 % | −5.2 % |

- No change in syscall entry (±0.4 %), page faults, or the pipe-copy control: those are dominated
  by hand-written assembly and page zeroing.
- `open`/`stat` drift up to ~6 % between identical -Os runs and `hackbench` 10–40 %, so their
  -O2 deltas are inconclusive.
- Little cores gain more than big ones, which fits `-mcpu=cortex-a53` tuning for the in-order
  little cores. The run doesn't separate -O2 from `-mcpu`, and reboot-to-reboot noise isn't
  measured.
- The fork's other compile commits don't apply to our clang build: assembler `-mcpu`, dropping
  `-fconserve-stack` (GCC-only), `-pipe`, `STRIP_ASM_SYMS`. Don't copy "Disable some force-enabled
  debug options"; it dropped BUG's default-on, which the fork later had to restore.

## TelegramAt25 `msg` (checked 2026-11-29)

LG msm8998 4.4.302 like ours: LineageOS `lineage-22.2` plus 512 commits, including a merge of the
LineageOS msm8998 common kernel (`los8998/lineage-20`). It already carries many of our vmax commits
(es9218p TDM, mdss, ftm4). Its changelog, checked against our tree and built `.config`:

- **Take:** -O2 + `-mcpu` (KU-12, done), lz4 FAST_DEC_LOOP (KU-16), `FORCE_NR_CPUS` (KU-17),
  mremap `HAVE_MOVE_PMD` (KU-18), debug config trims (KU-19), the kgsl half of KU-3 (`c9ebab476df`).
- **Skip:**
  - kgsl POPP removal: `/sys/class/kgsl/kgsl-3d0/popp` is already 0 on joan.
  - exfat: sdfat already handles exFAT (`SDFAT_USE_FOR_EXFAT`).
  - Underclocking the big cores to 1.958 GHz: a userspace `scaling_max_freq` cap does the same.
  - The 5.2 vmalloc backport: large and risky, little gain on Android.
  - The los8998 merge as a whole: too big to review; its useful parts are itemised here.
  - Errata, UID16, EDAC/RAS, `HAVE_HW_BREAKPOINT`, IPA v2, LGE bootloader log/preself/SMPL:
    near-zero runtime cost either way. Keep erratum 843419.
- **The user's call:** SW TTBR0 PAN, hardened usercopy and `HARDEN_BRANCH_PREDICTOR` (Spectre v2;
  the big cores are A73-derived). PAN is the only one with a likely measurable syscall cost.
  Default: keep all three.
- **Also in the fork, not in its changelog:** zram dedup/writeback stack, `mm: Do not reserve
  memory for users/admins`, and Sultan ion/kgsl/mdss allocation patches that overlap KU-5/KU-15.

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
- **CPU retention idle (C1, `ret`)**: `init.qcom.post_boot.sh` disables it on all 8 CPUs,
  following CAF practice. The dts gives it `ss-power` 449 against WFI's 454, so re-enabling it
  under the kgsl vote would save almost nothing.
- **`SYNC_IOC_MERGE` allocation**: SurfaceFlinger makes about 25 calls/s. Each one costs less
  than the fence-info path that KU-15 already fixed.
- **The rest**: log silencing, mata-only device code, `proc: kill Google Camera in background`,
  the WireGuard importer, `random.c` backports (security, not speed). The readahead change is
  already 128 KB here.
- **"sound: Downgrade stack to Oreo"** (`5d011a82afca`): this was not a performance change. It
  worked around Essential's Oreo DSP firmware crashing against Pie kernel audio (log flood →
  softlock). It was reverted and reapplied in 2019-09, then replaced on 2019-10-08 by a reset to
  the newer `LA.UM.8.4.r1-04200-8x98.0` (`56592b2e6d73`). Nothing for joan, where a rollback would
  undo the Quad DAC / hi-fi work (`QUAD_DAC.md`, `HIFI_PLAYBACK.md`).

## How to continue

1. KU-12 is done and measured. Land `compile-opts` (with `display-ports` under it) on
   `vmax-22.2`. Optionally split it once: build with only one of -O2 or `-mcpu` to see which flag
   does the work.
2. Benchmark each later kernel change with `tools/kbench` (`run.sh <label> -p`, then `compare.py`
   against the latest baseline). Rerun the baseline after a reboot when the expected effect is
   under ~5 %.
3. Work the [Next focus](#next-focus) items. KU-7 (with KU-6) and the GICv3 effective-affinity
   patch each get their own commit and their own jank and battery runs.
4. Port the remaining KU-3 (kgsl half) to KU-11 as separate commits on `vmax-22.2` in
   `kernel/lge/msm8998`, building after each. Port KU-8 only after the GICv3 decision.
5. Full build and flash only with the user's go-ahead, via `device/lge/joan/build-release.sh`.
   The bootloader is unlocked; a boot-only fastboot flash of the signed OTA's `boot.img` is fine
   when the user asks for it.
6. Other msm8998 kernels could be checked the same way later (Sultan's own wahoo trees, other
   joan/judyln kernels). Add each source as its own section.
