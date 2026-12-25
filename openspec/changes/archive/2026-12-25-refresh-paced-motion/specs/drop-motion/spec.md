## ADDED Requirements

### Requirement: Refresh-paced active motion
The Windows runtime and Studio hover preview SHALL target the current window monitor's configured refresh rate while a transition is active. Motion SHALL use monotonic elapsed time and retain the existing duration and reversal behavior.

#### Scenario: High-refresh monitor
- **WHEN** a transition runs on a monitor configured for 165 Hz
- **THEN** frame deadlines are separated by 1/165 second, subject to rendering and scheduling capacity

#### Scenario: Fractional or changed refresh
- **WHEN** the display uses a fractional refresh rate or the active window changes monitor
- **THEN** subsequent deadlines use the current rate without accumulated integer-millisecond drift

#### Scenario: Delayed rendering
- **WHEN** rendering misses one or more deadlines
- **THEN** the scheduler skips missed deadlines and advances motion from elapsed time without queuing catch-up frames

#### Scenario: Idle and independent windows
- **WHEN** a transition reaches its final frame
- **THEN** the window cancels frame wake-ups and leaves other windows' scheduling unchanged

#### Scenario: Unavailable display information or timer
- **WHEN** current display information or high-resolution timing is unavailable
- **THEN** the scheduler falls back to a safe refresh estimate or compatible timer without preventing completion and cancellation
