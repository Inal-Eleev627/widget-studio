## Decisions
The platform queries the active display path for the HWND's monitor and retains its rational refresh rate. EnumDisplaySettingsEx and 60 Hz provide fallbacks. Each transition starts a monotonic deadline sequence. A high-resolution, auto-reset waitable timer wakes a thread-pool wait that only posts a message. The UI thread samples steady_clock, renders and arms the next deadline. Missed deadlines are skipped rather than queued. Monitor changes are checked during active scheduling; display-change events refresh the configured rate.

Both applications share FramePacer and FrameCadence. Motion remains independent of Windows and receives elapsed time. Stop cancels waits, drains callbacks and removes a queued frame notification, including before restart or window destruction. Each HWND owns its pacing and inactive instances do not wake. No system timer-resolution setting is changed.

## Compatibility and limits
If high-resolution timers are unsupported, use ordinary waitable timers. If waitable timers or thread-pool waits fail, retain a conventional 16 ms window-timer fallback. This final fallback cannot deliver high-refresh precision. Configured refresh is a target, not a measured FPS guarantee: GPU, GDI readback, composition and scheduling can miss deadlines. This change does not add a swap chain or a hardware vblank fence. VRR uses the configured nominal rate.

## Verification
tests/drop_motion_tests.cpp exercises 60, 120, 165 and 60000/1001 Hz, long-run fractional cadence, late-frame skipping, fallback and monitor-rate replacement. tests/windows/frame_pacer_tests.cpp verifies real callbacks, cancellation, restart, idle silence and independent hidden HWNDs. Existing runtime and editor tests exercise transition reversal and final-frame stopping. Visible multi-monitor pacing and hardware frame-time measurements remain manual.
