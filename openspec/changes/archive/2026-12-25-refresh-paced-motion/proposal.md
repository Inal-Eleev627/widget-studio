## Why
Fixed 16 ms window timers cap motion near 60 FPS and quantized preview timing creates uneven movement on high-refresh displays.

## What Changes
- Pace active runtime and Studio preview transitions using the current monitor's configured refresh rate.
- Preserve elapsed-time motion, reversals, final frames and zero frame scheduling at rest.
- Use one-shot high-resolution Windows timers, with a compatible fallback when unavailable.

## Impact
Shared platform frame scheduler, runtime animation, Studio simulation, motion and hidden-window tests, performance verification.
