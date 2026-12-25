## Decisions
Use the version compiled into the benchmark and the commit of the measured source. Supply the archived commit explicitly for the baseline. Collect metrics in memory and publish via same-directory replacement only after the requested workloads succeed. The viewer embeds escaped report data and works over file URLs.

## Compatibility
Use microseconds for timings and preserve the original samples, p95, counts and repeated measurements. Missing workloads remain absent. Older CSV snapshots move to the versioned JSON format once.
