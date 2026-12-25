[CmdletBinding()]
param([Parameter(Mandatory)][string]$Baseline, [ValidateRange(1, 100)][int]$Runs = 5)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$relative = 'out\windows-x64\bin\Release\studio_bench.exe'
$reports = Join-Path $root 'out\benchmarks'
$executables = @{
    baseline = Join-Path $Baseline $relative
    current = Join-Path $root $relative
}
# Alternate which build runs first to distribute warm-up and power-state effects.
$rows = foreach ($run in 1..$Runs) {
    $labels = if ($run % 2) { 'baseline', 'current' } else { 'current', 'baseline' }
    foreach ($label in $labels) {
        $measurements = & $executables[$label] --ui-only | ConvertFrom-Csv
        if ($LASTEXITCODE) { throw "UI benchmark failed for $label" }
        foreach ($row in $measurements) {
            if ($row.unit -ne 'us') { continue }
            [pscustomobject]@{
                build = $label
                run = $run
                metric = $row.metric
                median_us = $row.median
                p95_us = $row.p95
            }
        }
    }
}
$csvOptions = @{}
if ($PSVersionTable.PSVersion.Major -lt 6) { $csvOptions.NoTypeInformation = $true }
$rows | Export-Csv (Join-Path $reports 'ui-runs.csv') -Encoding UTF8 @csvOptions
