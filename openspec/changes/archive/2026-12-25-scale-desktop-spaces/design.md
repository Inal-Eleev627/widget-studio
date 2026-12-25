## Decisions
Keep the version 1 UTF-16 settings format and atomic replace. Read each section once, index identities, and validate counts against actual input. Enumerate folder metadata in batches. Derive icon requests from the visible interval, keep selection independent of the viewport, and release inactive resources. Reuse unchanged windows by ID on reload.

## Trade-offs
The full file list and selected paths still require memory. Visible desktop spaces require Windows resources. Benchmarks report application timings separately from physical display refresh. Older builds cannot load counts above their own limits.
