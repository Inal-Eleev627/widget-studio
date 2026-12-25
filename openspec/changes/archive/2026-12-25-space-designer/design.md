## Decisions

Retain the last painted frame during native sizing, then render the final client size. Share geometry between rendering, hit testing and preview. Store the collapsed center independently of the current visual center. Save only from Apply. Preserve external file and position changes by stable space ID.

## Risks

Verify small work areas, reverse animation, cross-monitor DPI, malformed profiles and inactive timers. Distinguish the resize microbenchmark from end-to-end frame timing.
