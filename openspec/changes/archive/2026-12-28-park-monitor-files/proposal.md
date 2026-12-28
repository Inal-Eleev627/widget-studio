## Why
Explorer cannot reliably omit individual icons. Temporary Drops must keep originals accessible through disconnects and restarts.

## What Changes
- Journal reversible same-volume moves with individual slots.
- Reconcile renamed and replaced objects before restoring positions.
- Avoid redundant snapshot writes and polling.

## Impact
Monitor profiles, Windows runtime, Studio guidance and tests. Existing snapshots remain readable.
