[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Baseline,
    [ValidateRange(1, 100)][int]$Runs = 5,
    [string]$Reports = (Join-Path $PSScriptRoot 'results'),
    [switch]$Collect
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'reports.ps1')
$root = Split-Path -Parent $PSScriptRoot
$relative = 'out\windows-x64\bin\Release\studio_bench.exe'
$executables = @{
    baseline = Join-Path $Baseline $relative
    current = Join-Path $root $relative
}
$builds = @{}
$rows = @{ baseline = @(); current = @() }
# Alternate which build runs first to distribute warm-up and power-state effects.
foreach ($run in 1..$Runs) {
    $labels = if ($run % 2) { 'baseline', 'current' } else { 'current', 'baseline' }
    foreach ($label in $labels) {
        $entry = Invoke-NativeReport $executables[$label] @('--stdout', '--ui-only')
        Assert-BenchmarkReport $entry
        if (!$entry.ui -or ($builds[$label] -and (Get-ReportKey $entry) -ne (Get-ReportKey $builds[$label]))) {
            throw "UI build changed during run $run"
        }
        $builds[$label] = $entry
        $rows[$label] += $entry.ui
    }
}
foreach ($label in 'current','baseline') {
    $builds[$label].ui = @(Get-PairedTimings $rows[$label] $Runs)
    Assert-BenchmarkReport $builds[$label]
}
if ($Collect) { return $builds }
foreach ($entry in $builds.Values) { Save-BenchmarkReport $entry $Reports }
& (Join-Path $PSScriptRoot 'view.ps1') -Reports $Reports
