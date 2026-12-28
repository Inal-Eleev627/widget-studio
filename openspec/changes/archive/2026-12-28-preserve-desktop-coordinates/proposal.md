## Why

Removing a display left of or above the primary can move Explorer's desktop host after the runtime has already placed its windows.

## What Changes

Preserve screen positions and input targets on the unchanged primary monitor. Keep the existing policy for spaces on removed displays.

## Impact

Windows runtime and its native window tests. No profile migration.
