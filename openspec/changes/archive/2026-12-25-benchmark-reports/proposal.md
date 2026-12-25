## Why
Comparing two builds currently requires six separate files. The collection needs a stable key and an offline viewer.

## What Changes
- Publish one JSON report per product version and full Git commit. A successful rerun replaces that key.
- Convert the recorded 0.6.1 and 0.7.0 measurements and make them available in the same folder.
- Compare timings, counts and idle data in a standalone HTML file.

## Impact
The manual benchmark harness, PowerShell tools, test suite and documentation change. Desktop behavior remains unchanged.
