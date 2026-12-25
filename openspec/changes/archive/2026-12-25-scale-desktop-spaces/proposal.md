## Why
A fixed count hides files, blocks conversion and limits the editor. Repeated profile calls and full folder scans also make simple operations expensive.

## What Changes
- Remove fixed space and item counts while retaining file operations, contour layout and configuration compatibility.
- Bound work for rendering, Shell icon requests, inactive widgets and reloads.
- Ship manual Release benchmarks for identical workloads before and after the change.

## Impact
- Affected specs: desktop-spaces
- Affected code: core, Studio, runtime, renderer, tests and documentation.
