[CmdletBinding()]
param([string]$Reports = (Join-Path $PSScriptRoot '..\out\benchmarks'))

$ErrorActionPreference = 'Stop'

function Get-WidgetMedian([double[]]$Values) {
    $sorted = @($Values | Sort-Object)
    $middle = [int][math]::Floor($sorted.Count / 2)
    if ($sorted.Count % 2) { return $sorted[$middle] }
    return ($sorted[$middle - 1] + $sorted[$middle]) / 2
}

$paired = @{}
foreach ($group in (Import-Csv (Join-Path $Reports 'ui-runs.csv') | Group-Object metric, build)) {
    $sample = $group.Group
    $key = $sample[0].metric + '/' + $sample[0].build
    $paired[$key] = [pscustomobject]@{
        median = Get-WidgetMedian $sample.median_us
        p95 = Get-WidgetMedian $sample.p95_us
        count = $sample.Count
    }
}
$old = @{}
foreach ($row in Import-Csv (Join-Path $Reports 'baseline.csv')) { $old[$row.metric] = $row }
foreach ($row in Import-Csv (Join-Path $Reports 'current.csv')) {
    if ($row.unit -ne 'us') { continue }
    $metric = $row.metric
    $before = $old[$metric]
    $after = $row
    $runs = 1
    if ($paired.ContainsKey("$metric/current") -or $paired.ContainsKey("$metric/baseline")) {
        $before = $paired["$metric/baseline"]
        $after = $paired["$metric/current"]
        if (!$before -or !$after -or $before.count -ne $after.count) { throw "Incomplete pairs for $metric" }
        $runs = $before.count
    }
    if (!$before) { throw "Missing baseline for $metric" }
    [pscustomobject]@{
        Metric = $metric
        Runs = $runs
        Before_us = [double]$before.median
        After_us = [double]$after.median
        Before_p95_us = [double]$before.p95
        After_p95_us = [double]$after.p95
        Speedup = if ([double]$after.median -gt 0) { [math]::Round([double]$before.median / [double]$after.median, 2) }
    }
}
