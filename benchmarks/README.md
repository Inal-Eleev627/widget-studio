# Performance tests

## View reports

Reports stay local. On a fresh checkout, [run the benchmarks](#run-benchmarks) first. Then open the charts from the repository root in PowerShell 7.

```powershell
.\benchmarks\view.ps1 -Open
```

The script generates `benchmarks/results/index.html`. This self-contained file works offline. You can also open [viewer.html](viewer.html) directly and select one or more files with **Open JSON**. Use **EN** or **RU** to switch languages. Files imported in the browser stay in memory until you refresh the page.

Choose a baseline and a build to compare, or select **No comparison** to inspect one build. Switch between **Standard**, **Stress** and **Idle**. Each pair of bars shares a linear scale within its row. The percentage is the change relative to the baseline. Lower times are better. A dash indicates missing data or an undefined percentage. Hover over the numbers to inspect the individual UI runs.

## Run benchmarks

Use PowerShell in an interactive Windows x64 session with the [build tools](../README.md#build-from-source) installed. Run from a Git checkout and close other benchmarks first.

```powershell
.\benchmarks\run.ps1
.\benchmarks\run.ps1 -CompareBaseline -Stress -Idle -Open
```

| Switch | Workload |
| --- | --- |
| None | Build the manual `studio_bench` target and run the current Release build |
| `-CompareBaseline` | Export commit `14ac4c7` (0.6.1) from local Git and compile it with the same harness. The older writer can take several minutes. |
| `-Stress` | Add 10,000 files, a 100,000-item in-memory list and 48 hidden windows on the current build |
| `-Idle` | Measure two stationary widgets for 60 seconds per build |
| `-Open` | Open the updated chart page after saving |
| `-Reports <directory>` | Use a separate directory for an isolated test |

### Report files

The default folder is `benchmarks/results/`. Each measured build has one UTF-8 file named `<version>-<full-commit>.json`. A successful rerun replaces that entire file, including any optional sections. For example, a standard run after a stress run clears the old stress data. Use all desired switches together. Uncommitted edits use the current HEAD key. The archived baseline uses its own revision. The script publishes only after all requested probes pass. The separate build files stay under `out/benchmarks/`.

Schema version 1 records `version`, `commit`, `measuredAt` and the selected workloads. New reports use UTC.

| Section | Contents |
| --- | --- |
| `standard` | Full run, with metric names, units, sample counts, median and p95 |
| `stress` | The same fields for the larger workloads, plus cache and window counts |
| `ui` | UI timings and, for paired runs, the individual values in `runs` in execution order |
| `idle` | Duration, CPU time, memory, graphics path and additional draws |

The native executable prints JSON and replaces the same build's report with the selected workload. Use `--stdout` for a probe that leaves saved reports untouched. After a direct executable run, refresh the page with `view.ps1`. The PowerShell runner refreshes it automatically.

```powershell
$bin = ".\out\windows-x64\bin\Release"
& "$bin\studio_bench.exe" --stdout
& "$bin\studio_bench.exe" --ui-only --stdout
& "$bin\studio_bench.exe" --stress --stdout
& "$bin\WidgetRuntime.exe" --idle-test | Out-String
```

## Method

The comparison alternates which build runs first across five UI pairs. For each timing, the report stores the median of the five medians and the median of the five p95 values. The viewer and console comparison use these values for UI metrics when available. The two full runs supply storage results. A console speedup above 1 means a lower median time.

The harness warms up each operation once. It reports the median and nearest-rank p95 of elapsed time per operation in microseconds. The JSON includes sample counts. Very short operations use batches of 25, 50 or 500. With fewer than 20 samples the p95 is the slowest sample. Counts are single observations.

- **Storage** uses 16 spaces, one with 1,024 small numbered text files. Discovery starts with an empty model on a warm filesystem. The unchanged refresh keeps the list. Size sorting reuses the same directory. The manual-order test explicitly saves a slot for every item. The load checks include a comparison with the expected model. Fixture creation and cleanup are outside the timings.
- **Viewport** uses an 800-pixel canvas with 52 visible cells. Each iteration configures the grid, scrolls and hit-tests the first visible item. Select all includes counting the result.
- **Editor** checks eight status labels with 1,024 items each. The merge combines 256 in-memory spaces with an outstanding draft.
- **Runtime** uses the actual hidden test host. The unchanged reload measures window reconciliation, excluding disk I/O. Frame measurements time CPU-side submission for nine sample icons, including any driver waits. The transition advances in fixed 1/60-second simulation steps. These timings do not measure displayed FPS or GPU time.
- **Resources** count composition surface pixels across 16 collapsed drops. The baseline uses the full square per window. The new build reports actual allocated surface dimensions. Driver allocations, the shared render target and other graphics memory are outside this count.
- **Stress** scrolls 14 viewports of real files and checks cache eviction, request bounds and release on detach. The 100,000-item navigation test uses an independent synthetic list.
- **Idle** uses one open and one closed drop with nine samples each. Windows process counters report CPU time, working set and private bytes. CPU time has finite resolution.

## Results for 0.7.0

Compared `17bc336` with 0.6.1 (`14ac4c7`) on 2026-12-25. The tables below summarize five UI pairs, both full runs, the stress run and the idle reports. If you have the original JSON files locally, you can reproduce the comparison without rebuilding.

```powershell
.\benchmarks\summarize.ps1 -Before 14ac4c7 -After 17bc336 | Format-Table -AutoSize
```

Release x64, MSVC 19.51.36260.0, Windows SDK 10.0.26100.0, Windows build 26300, Balanced power plan. Intel Core Ultra 9 275HX, Intel Graphics 32.0.101.8860 and NVIDIA GeForce RTX 5060 Laptop GPU 32.0.16.1656. The display ran at 2560 × 1600, 165 Hz, 150% scaling. Both versions used hardware Direct3D 11 and DirectComposition in hidden windows.

### Storage

Elapsed time in milliseconds for 1,024 local text files. Files with custom Shell names, shortcuts, folders and network storage can have different costs.

| Operation | 0.6.1 median | 0.7.0 median | 0.6.1 p95 | 0.7.0 p95 |
| --- | ---: | ---: | ---: | ---: |
| Discover files | 872.802 | 2.090 | 881.925 | 2.175 |
| Refresh unchanged folder | 18.559 | 0.876 | 21.086 | 0.901 |
| Refresh and sort by size | 33.041 | 1.274 | 34.325 | 1.320 |
| Save 16 spaces | 553.161 | 1.612 | 567.945 | 2.614 |
| Load 16 spaces and contents | 870.640 | 2.346 | 877.640 | 2.403 |
| Save every manual position | 29,328.607 | 2.109 | 32,553.931 | 2.383 |
| Reload every manual position | 1,497.053 | 4.142 | 1,557.242 | 4.378 |

The manual-order case exercises a separate saved position for every file. The old writer updated the profile one field at a time. The new writer assembles the file in memory, flushes it once and replaces the previous file. Ordinary folder contents are discovered from disk on load.

### Interaction and rendering

Elapsed time in microseconds, aggregated across the five pairs.

| Operation | 0.6.1 median | 0.7.0 median | 0.6.1 p95 | 0.7.0 p95 |
| --- | ---: | ---: | ---: | ---: |
| Scroll and hit-test | 0.178 | 0.153 | 0.179 | 0.153 |
| Select and count 1,024 items | 1.008 | 0.012 | 1.020 | 0.012 |
| Compute eight status labels | 56.900 | 1.106 | 65.638 | 1.110 |
| Merge 256 spaces | 456.7 | 199.4 | 507.1 | 250.5 |
| Reconcile 16 unchanged windows | 66,382.0 | 8.3 | 70,724.2 | 26.6 |
| Submit an open frame | 590.0 | 466.0 | 1,074.8 | 802.6 |
| Advance the transition one step | 323.0 | 306.4 | 694.7 | 677.6 |

Frame timings varied. One of the five transition pairs was slower in 0.7.0, as were both frame measurements in the individual full run. The unchanged-window result isolates the cost of retaining existing windows instead of recreating them. Loading settings and checking folders take additional time.

### Resources and large collections

- Sixteen collapsed drops on 590-pixel canvases used 763,680 composition pixels, down from 5,569,600 (86.3% smaller). Hiding all spaces released all 16 layers.
- Both idle runs recorded zero additional draws and zero measurable CPU time over 60 seconds. Working set went from 75.82 to 76.02 MiB in 0.6.1 and from 76.06 to 76.15 MiB in 0.7.0. Private memory ended at 57.62 MiB in both runs.
- With 10,000 files, discovery took 23.40 ms and unchanged refresh took 17.12 ms at the median. Saving all positions produced a 1,424,186-byte profile. Reloading it took 36.60 ms.
- The 14-page scroll reached 512 cached icons, 52 pending requests and 216 evictions. Detaching the final window released the cache and pending requests.
- The separate 100,000-item list displayed 52 cells. Scrolling and hit testing took 0.121 µs at the median. The runtime created 48 hidden test windows and applied a change to one space.
- Five hardware-rendered frames matched 0.6.1 byte for byte, covering the closed, intermediate, open, square and triangle states.
