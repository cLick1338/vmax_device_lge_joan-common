# Gamma refresh handoff (2026-11-29)

Pick-up notes for the "gamma calibration stuck after brightness change" bug and the framedrop regression its fix appears to cause.

## Status
- Bug root cause found and verified on the device.
- Fix `16ac3ac` (branch `gamma-refresh`, pushed to the `vmax` remote; **not** merged into `vmax-22.2`, not in any build). Worktree: `~/android/worktrees-joan-common-gamma-refresh` (outside the source tree on purpose; Soong scans `.claude/worktrees/` and sees duplicate modules).
- **Open:** the user reports framedrops on brightness change with this fix and says this issue was dealt with long ago. No record of that earlier discussion was found in transcripts, commits or JANK.md; ask the user what was concluded then.
- Device at end of session: build 20261128 (Nov 28 23:27), original `vmaxdisplay` (27056 bytes, no bind mount), SELinux enforcing, auto-brightness on, timeout 30 s. The new binary only ran ~00:36–00:45 on 2026-11-29. If drops are seen on the current device state, they are **not** from 16ac3ac. Check this first.

## Root cause (verified)
- `MSMFB_MDP_PP` PGC writes are only cached: `pp_pgc_lut_cache_params` sets `PP_FLAGS_DIRTY_PGC`. The DSPP is programmed in `mdss_mdp_pp_setup_locked` during a frame commit (`kernel/lge/msm8998/drivers/video/fbdev/msm/mdss_mdp_ctl.c:5915`). The backlight goes over DCS immediately.
- So with a static screen (auto-brightness, wake into a new level), the old curve stays until something redraws. A ramp can also freeze on a mid-ramp curve. Slider drags hide it because they redraw.
- The 3f0dccb theory ("writes while blanked are lost") was wrong: they're held, not lost. 3f0dccb's re-write at `bl_event` is harmless but doesn't force a frame.
- Evidence: hardware LUT readback stayed at the sysfs-64 curve (lift 87/1023) across sysfs 240 and 26 on a still screen; a swipe made it correct instantly.

## Fix 16ac3ac (what it does)
- `vmax/vmaxdisplay.c`: after a real (non-skipped) curve write, arm a 100 ms settle timer (`REFRESH_SETTLE_MS`), restarted by every further write. When it expires, call `vmaxdisplay_request_refresh()` once.
- `vmax/vmaxdisplay_refresh.cpp`: cached `display.qservice` (vndbinder, `checkService`), `IQService::SCREEN_REFRESH`, one re-lookup on `DEAD_OBJECT`. The service only accepts system/graphics/root/media uids; the daemon runs as `system`.
- `vmax/Android.bp`: libbinder, libutils, `//hardware/qcom-caf/msm8998:libqservice`, `//hardware/qcom-caf/msm8998:display_headers` (namespace-qualified).
- `sepolicy/vendor/vmaxdisplay.te`: `vndbinder_use`, `find qdisplay_service`, `binder_call(vmaxdisplay, hal_graphics_composer_server)`. These were verified present in the built `vendor_sepolicy.cil` and cover every denial seen in the permissive run.
- Device test (bind mount + permissive) passed: still-screen steps, wake into a brighter level (3/3 correct within 0.5 s), auto ramp settles to the right curve (sysfs 92 → lift 63, calibration predicts ~61).

## Framedrop suspects (not investigated)
1. `HWCSession::refreshScreen()` (`hardware/qcom-caf/msm8998/display/sdm/libs/hwc2/hwc_session_services.cpp:329`) takes `SEQUENCE_WAIT_SCOPE_LOCK(locker_[PRIMARY])`, which waits for the in-flight validate/present sequence. It then calls `callbacks_.Refresh`, which ends in `SurfaceFlinger::onComposerHalRefresh` taking `mStateLock` and `scheduleComposite(kNone)`. Either could stall a frame in progress.
2. The forced composite may reset SF's idle/refresh-rate state or force GPU composition for a frame. Compare `dumpsys SurfaceFlinger` composition type and the active refresh rate around a refresh.
3. Interaction with the earlier jank fixes (MDSS early-wake, FTM4/touch_wq; see JANK.md and memory "Jank root cause"). Use evdev swipes, not `input swipe`, when measuring.
4. It may not be the fix at all: the PGC ioctl itself (holds `mdss_pp_mutex`) and frequent writes during ramps existed before. A/B with the old binary.

## Alternatives if the refresh must go
- Request the refresh only when the screen is truly idle: e.g. skip it if a commit happened since the write. That needs a cheap commit signal the daemon can read; it must not use the LUT readback (see pitfalls).
- Issue the refresh off the critical path: longer settle, or only for the worst cases (wake, auto-brightness changes on a still screen).
- Kernel: when PGC is dirty and no kickoff follows within N ms, trigger one. Rejected for now; the user asked to avoid kernel changes unless they're more performant. The kernel has no frame of its own, so it would still need a userspace commit or a cmd-mode autorefresh trick.

## Test recipe
- LUT readback tool: `/data/local/tmp/pgcread` (source + binary in `~/android/gamma-refresh-tools/`; include `vmax/msm_mdp.h`). It prints c0 entries 0..60 step 4. Index 4 ≈ lift×4. Only valid with the screen on (sysfs ≠ 0); with the panel off it returns garbage. **Never** read back from the daemon: the kernel read path resets the LUT index registers (`writel_relaxed(0, c0 + 4)`) and can race a commit.
- Commit counter: `grep DMA0.0 /sys/kernel/debug/mdp/stat` (read-only; never write mdp xlog).
- Bind-mount test: push to `/data/local/tmp`, `chcon u:object_r:vmaxdisplay_exec:s0`, `stop vmaxdisplay`, `mount -o bind … /vendor/bin/vmaxdisplay`, then `mount -o remount,bind,suid /vendor/bin/vmaxdisplay`, because /data is nosuid and init's domain transition fails without suid. Then `setenforce 0` (old policy on the device) and `start vmaxdisplay`. Undo: stop, umount, `setenforce 1`, start.
- Build: `m vmaxdisplay selinux_policy` with the branch commit checked out (detached) in the main `device/lge/joan-common`, then switch back to `vmax-22.2`.
- `pgcread` core: `MSMFB_MDP_PP`, `mdp_op_lut_cfg`, `mdp_lut_pgc`, `mdp_pgc_v1_7`, block `MDP_LOGICAL_BLOCK_DISP_0|MDSS_PP_DSPP_CFG`, flags `MDP_PP_OPS_READ`, 1024-entry c0/c1/c2. Link against `out/soong/ndk/sysroot` API 30 with the arm64 `crtbegin_dynamic.o`/`crtend_android.o` from `out/soong/.intermediates/bionic/libc`.
